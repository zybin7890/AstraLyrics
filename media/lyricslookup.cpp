#include "lyricslookup.h"

#include "chineselyrics.h"

#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QUrlQuery>

namespace
{
QString key ( QString str )
{
    static const QRegularExpression extras ( QStringLiteral ( "[^\\p{L}\\p{N}]+" ) );
    return str.normalized ( QString::NormalizationForm_KC ).toCaseFolded ().remove ( extras );
}
} // namespace

namespace lyric_data
{
QList<LyricMatch> candidates ( const QJsonArray& records, const QString& title, const QString& artist, qint64 duration )
{
    QList<LyricMatch> out;
    for ( const QJsonValue& record : records )
    {
        const auto obj = record.toObject ();
        if ( obj.value ( "instrumental" ).toBool () )
            continue;
        const auto timed  = obj.value ( "syncedLyrics" ).toString ().trimmed ();
        const auto lyrics = timed.isEmpty () ? obj.value ( "plainLyrics" ).toString ().trimmed () : timed;
        const auto name   = obj.value ( "trackName" ).toString ( obj.value ( "name" ).toString () );
        if ( lyrics.isEmpty () || name.isEmpty () )
            continue;
        out.push_back (
            { name,
                obj.value ( "artistName" ).toString (),
                obj.value ( "albumName" ).toString (),
                lyrics,
                QStringLiteral ( "LRCLIB" ),
                qRound64 ( qBound ( 0.0, obj.value ( "duration" ).toDouble (), 86400.0 ) * 1000.0 ),
                !timed.isEmpty () }
        );
    }
    const auto queryTitle = key ( title ), queryArtist = key ( artist );
    const auto score = [ & ] ( const LyricMatch& m )
    {
        int value = ( key ( m.title ) == queryTitle ? 40 : 0 )
                  + ( !queryArtist.isEmpty () && key ( m.artist ) == queryArtist ? 34 : 0 );
        if ( duration && m.duration )
            value += std::max<qint64> ( 0, 20 - qAbs ( duration - m.duration ) / 300 );
        return value + ( m.synced ? 9 : 0 );
    };
    std::stable_sort (
        out.begin (),
        out.end (),
        [ & ] ( const auto& a, const auto& b )
        {
            return score ( a ) > score ( b );
        }
    );
    return out;
}
} // namespace lyric_data

struct LyricsLookup::Impl
{
    QNetworkAccessManager   network;
    QPointer<QNetworkReply> current;
    ChineseLyrics           chinese;
    QString                 title, artist;
    qint64                  duration = 0;
    QStringList             providers, errors;
    QList<LyricMatch>       matches;
    unsigned                generation = 0;
    int                     pending    = 0;

    void receive ( LyricsLookup& owner, QList<LyricMatch> items, const QString& error )
    {
        if ( !pending )
            return;
        if ( !error.isEmpty () )
            errors.append ( error );
        matches.append ( std::move ( items ) );
        if ( --pending )
            return;
        const QString t = key ( title ), a = key ( artist );
        const auto    rank = [ & ] ( const LyricMatch& m )
        {
            const QString source = m.source == "QQ音乐" ? "qq" : m.source == "网易云音乐" ? "netease" : "lrclib";
            int           value  = key ( m.title ) == t ? 80 : 0;
            if ( !a.isEmpty () && key ( m.artist ) == a )
                value += 50;
            if ( duration > 0 && m.duration > 0 )
                value += 25 - int ( qMin<qint64> ( 40, qAbs ( duration - m.duration ) / 500 ) );
            if ( m.synced )
                value += 16;
            return value - 5 * providers.indexOf ( source );
        };
        std::stable_sort (
            matches.begin (),
            matches.end (),
            [ & ] ( const auto& x, const auto& y )
            {
                return rank ( x ) > rank ( y );
            }
        );
        const auto message = matches.isEmpty () ? errors.join ( " · " ) : QString{};
        const auto result  = std::move ( matches );
        emit       owner.finished ( result, message );
    }
};
LyricsLookup::LyricsLookup ( QObject* parent )
    : QObject ( parent )
    , d ( std::make_unique<Impl> () )
{
    connect (
        &d->chinese,
        &ChineseLyrics::finished,
        this,
        [ this ] ( const auto& items, const auto& error )
        {
            d->receive ( *this, items, error );
        }
    );
}
LyricsLookup::~LyricsLookup ()
{
    cancel ();
}
void LyricsLookup::cancel ()
{
    ++d->generation;
    d->pending = 0;
    d->chinese.cancel ();
    d->matches.clear ();
    d->errors.clear ();
    if ( auto reply = d->current.data () )
    {
        d->current.clear ();
        reply->abort ();
        reply->deleteLater ();
    }
}
void LyricsLookup::search ( const QString& title, const QString& artist, qint64 duration, const QStringList& sources )
{
    cancel ();
    const auto serial = d->generation;
    d->title          = title.trimmed ().left ( 512 );
    d->artist         = artist.trimmed ().left ( 512 );
    d->duration       = qMax<qint64> ( 0, duration );
    d->providers      = sources;
    const bool cn     = sources.contains ( "qq" ) || sources.contains ( "netease" );
    const bool lrc    = sources.contains ( "lrclib" );
    if ( d->title.isEmpty () || ( !cn && !lrc ) )
    {
        emit finished ( {}, d->title.isEmpty () ? QStringLiteral ( "请输入歌名" ) : QStringLiteral ( "请选择歌词源" ) );
        return;
    }
    d->pending = int ( cn ) + int ( lrc );
    if ( cn )
        d->chinese.search ( d->title, d->artist, d->duration, sources );
    if ( !lrc )
        return;
    QUrl      url ( "https://lrclib.net/api/search" );
    QUrlQuery query;
    query.addQueryItem ( d->artist.isEmpty () ? "q" : "track_name", d->title );
    if ( !d->artist.isEmpty () )
        query.addQueryItem ( "artist_name", d->artist );
    url.setQuery ( query.toString ( QUrl::FullyEncoded ).replace ( "+", "%2B" ), QUrl::StrictMode );
    QNetworkRequest request ( url );
    request.setRawHeader ( "User-Agent", "AstraLyrics/1.0 (Qt desktop client)" );
    request.setRawHeader ( "Lrclib-Client", "AstraLyrics/1.0" );
    request.setAttribute ( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy );
    request.setAttribute ( QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual );
    request.setAttribute ( QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual );
    request.setTransferTimeout ( 10000 );
    auto* reply            = d->network.get ( request );
    d->current             = reply;
    constexpr qint64 limit = 12 * 1024 * 1024;
    reply->setReadBufferSize ( limit + 1 );
    connect (
        reply,
        &QIODevice::readyRead,
        reply,
        [ reply ]
        {
            if ( reply->bytesAvailable () > limit )
                reply->abort ();
        }
    );
    QTimer::singleShot (
        11000,
        reply,
        [ reply ]
        {
            if ( reply->isRunning () )
                reply->abort ();
        }
    );
    connect (
        reply,
        &QNetworkReply::finished,
        this,
        [ this, reply, serial ]
        {
            reply->deleteLater ();
            if ( serial != d->generation )
                return;
            d->current.clear ();
            if ( reply->error () != QNetworkReply::NoError )
            {
                d->receive ( *this, {}, QStringLiteral ( "LRCLIB · " ) + reply->errorString () );
                return;
            }
            const auto doc = QJsonDocument::fromJson ( reply->readAll () );
            if ( !doc.isArray () )
            {
                d->receive ( *this, {}, QStringLiteral ( "LRCLIB 返回了无法识别的数据" ) );
                return;
            }
            d->receive ( *this, lyric_data::candidates ( doc.array (), d->title, d->artist, d->duration ), {} );
        }
    );
}
