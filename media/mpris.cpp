#include "mediabackend.h"
#include "spotifydata.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QVariantMap>

namespace media
{
namespace
{
constexpr auto prefix = "org.mpris.MediaPlayer2.spotify";
constexpr auto object = "/org/mpris/MediaPlayer2";
constexpr auto player = "org.mpris.MediaPlayer2.Player";
constexpr auto props  = "org.freedesktop.DBus.Properties";

QVariant unbox ( const QVariant& value )
{
    return value.metaType ().id () == qMetaTypeId<QDBusVariant> () ? value.value<QDBusVariant> ().variant () : value;
}
QVariantMap properties ( const QVariant& value )
{
    const auto v = unbox ( value );
    if ( v.metaType ().id () == qMetaTypeId<QDBusArgument> () )
        return qdbus_cast<QVariantMap> ( v.value<QDBusArgument> () );
    return v.toMap ();
}

class Mpris final : public Backend
{
    QDBusConnection bus = QDBusConnection::sessionBus ();
    QString         service, currentId;
    MediaTrack      last;
    qint64          reported = -1;
    QElapsedTimer   clock;
    double          rate = 1;

    QDBusMessage call ( const QString& iface, const QString& method, const QVariantList& args = {} )
    {
        auto req = QDBusMessage::createMethodCall ( service, object, iface, method );
        req.setArguments ( args );
        req.setAutoStartService ( false );
        return bus.call ( req, QDBus::Block, 650 );
    }
    QString findSpotify ()
    {
        auto req = QDBusMessage::createMethodCall (
            "org.freedesktop.DBus",
            "/org/freedesktop/DBus",
            "org.freedesktop.DBus",
            "ListNames"
        );
        QDBusReply<QStringList> reply = bus.call ( req, QDBus::Block, 450 );
        if ( !reply.isValid () )
            return {};
        QString    candidate;
        const auto names = reply.value ();
        for ( const auto& name : names )
        {
            if ( name == prefix )
                return name;
            if ( name.startsWith ( QString ( prefix ) + '.' ) || name.startsWith ( QString ( prefix ) + '_' ) )
                candidate = name;
        }
        return candidate;
    }

public:
    MediaTrack sample ( QString& error ) override
    {
        if ( !bus.isConnected () )
        {
            error = QStringLiteral ( "无法连接桌面 D-Bus 会话" );
            return {};
        }
        if ( service.isEmpty () )
            service = findSpotify ();
        if ( service.isEmpty () )
            return {};
        const auto response = call ( props, "GetAll", { QString ( player ) } );
        if ( response.type () != QDBusMessage::ReplyMessage || response.arguments ().isEmpty () )
        {
            service.clear ();
            last = {};
            currentId.clear ();
            reported = -1;
            return {};
        }
        const auto    p      = properties ( response.arguments ().first () );
        const auto    meta   = properties ( p.value ( "Metadata" ) );
        const QString status = p.value ( "PlaybackStatus" ).toString ();
        MediaTrack    t;
        t.title = meta.value ( "xesam:title" ).toString ();
        if ( t.title.isEmpty () || status == "Stopped" )
        {
            currentId.clear ();
            last     = {};
            reported = -1;
            return {};
        }
        const auto artist = meta.value ( "xesam:artist" );
        t.artist          = artist.toStringList ().join ( ", " );
        if ( t.artist.isEmpty () )
            t.artist = artist.toString ();
        t.album            = meta.value ( "xesam:album" ).toString ();
        t.source           = QStringLiteral ( "Spotify" );
        t.duration         = qMax<qint64> ( 0, meta.value ( "mpris:length" ).toLongLong () / 1000 );
        t.playing          = status == "Playing";
        t.available        = true;
        const auto    id   = meta.value ( "mpris:trackid" );
        const auto    path = id.value<QDBusObjectPath> ().path ();
        const QString uri  = "spotify:track:" + path.section ( '/', -1 );
        if ( spotify_data::validUri ( uri, "track" ) )
            t.uri = uri;
        else if ( spotify_data::validUri ( id.toString (), "track" ) )
            t.uri = id.toString ();
        t.coverUrl              = meta.value ( "mpris:artUrl" ).toString ();
        const bool controllable = p.value ( "CanControl", true ).toBool ();
        t.canSeek               = controllable && p.value ( "CanSeek" ).toBool () && t.duration > 0 && !path.isEmpty ();
        t.canPrevious           = controllable && p.value ( "CanGoPrevious" ).toBool ();
        t.canNext               = controllable && p.value ( "CanGoNext" ).toBool ();
        t.canToggle             = controllable && p.value ( t.playing ? "CanPause" : "CanPlay" ).toBool ();
        auto pos                = p.value ( "Position" );
        if ( !pos.isValid () )
        {
            const auto reply = call ( props, "Get", { QString ( player ), QStringLiteral ( "Position" ) } );
            if ( reply.type () == QDBusMessage::ReplyMessage )
                pos = unbox ( reply.arguments ().value ( 0 ) );
        }
        const bool   changed  = currentId != path || t.title != last.title || t.artist != last.artist;
        const qint64 position = pos.isValid () ? qMax<qint64> ( 0, pos.toLongLong () / 1000 ) : changed ? 0 : reported;
        const double newRate  = p.value ( "Rate", 1.0 ).toDouble ();
        if ( changed || !clock.isValid () || reported != position || last.playing != t.playing || rate != newRate )
        {
            clock.start ();
            reported  = position;
            rate      = newRate;
            currentId = path;
        }
        t.position = astra_media_clock ( reported, t.duration, clock.elapsed (), rate, t.playing );
        last       = t;
        return t;
    }
    bool send ( Request command ) override
    {
        if ( !last.available || service.isEmpty () )
            return false;
        QString      method;
        QVariantList args;
        switch ( command.action )
        {
        case Action::Seek:
            if ( !last.canSeek )
                return false;
            method = "SetPosition";
            args   = {
                QVariant::fromValue ( QDBusObjectPath ( currentId ) ),
                QVariant::fromValue<qlonglong> ( qBound<qint64> ( 0, command.position, last.duration ) * 1000 )
            };
            break;
        case Action::Toggle:
            if ( !last.canToggle )
                return false;
            method = "PlayPause";
            break;
        case Action::Previous:
            if ( !last.canPrevious )
                return false;
            method = "Previous";
            break;
        case Action::Next:
            if ( !last.canNext )
                return false;
            method = "Next";
            break;
        }
        return call ( player, method, args ).type () == QDBusMessage::ReplyMessage;
    }
};
} // namespace
std::unique_ptr<Backend> makeBackend ()
{
    return std::make_unique<Mpris> ();
}
} // namespace media
