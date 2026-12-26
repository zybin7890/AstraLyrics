#include "spotifycache.h"

#include "spotifydata.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFutureWatcher>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <QTimer>

namespace
{
QString location ()
{
    const auto base = QStandardPaths::writableLocation ( QStandardPaths::CacheLocation );
    if ( base.isEmpty () )
        return {};
    return QDir ( base ).filePath ( "spotify" );
}
QString snapshot ( SpotifyCache::Shelf key )
{
    const QString base = location ();
    if ( base.isEmpty () )
        return {};
    return QDir ( base ).filePath ( key == SpotifyCache::Shelf::Recent ? "recent.json" : "playlists.json" );
}
bool allowed ( const QUrl& url )
{
    return url.scheme () == "https" && url.userInfo ().isEmpty () && url.port ( 443 ) == 443
        && ( url.host ().endsWith ( ".scdn.co" ) || url.host ().endsWith ( ".spotifycdn.com" ) );
}
QImage decode ( QByteArray bytes, int pixels )
{
    QBuffer buffer ( &bytes );
    buffer.open ( QIODevice::ReadOnly );
    QImageReader decoder ( &buffer );
    const auto   size = decoder.size ();
    if ( !size.isValid () || size.width () > 4096 || size.height () > 4096 )
        return {};
    if ( qMax ( size.width (), size.height () ) > pixels )
        decoder.setScaledSize ( size.scaled ( pixels, pixels, Qt::KeepAspectRatio ) );
    return decoder.read ();
}
} // namespace

SpotifyCache::SpotifyCache ( QObject* parent )
    : QObject ( parent )
{
}
void SpotifyCache::request ( const QString& url, int pixels )
{
    const QUrl remote ( url );
    if ( !allowed ( remote ) )
        return;
    const unsigned version = generation;
    pixels                 = qBound ( 96, pixels, 1024 );
    if ( const QImage* image = covers.object ( url ); image && qMax ( image->width (), image->height () ) >= pixels )
    {
        QTimer::singleShot (
            0,
            this,
            [ this, url, version, img = *image ]
            {
                if ( generation == version )
                    emit ready ( url, img );
            }
        );
        return;
    }
    if ( pending.contains ( url ) )
    {
        pending[ url ] = qMax ( pending.value ( url ), pixels );
        return;
    }
    if ( !network )
    {
        network            = new QNetworkAccessManager ( this );
        const QString base = location ();
        if ( !base.isEmpty () )
        {
            storage = new QNetworkDiskCache ( network );
            storage->setCacheDirectory ( QDir ( base ).filePath ( "images" ) );
            storage->setMaximumCacheSize ( 50LL * 1024 * 1024 );
            network->setCache ( storage );
        }
    }
    pending.insert ( url, pixels );
    QNetworkRequest req ( remote );
    req.setTransferTimeout ( 8000 );
    req.setAttribute ( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy );
    req.setAttribute ( QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache );
    req.setAttribute ( QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual );
    req.setAttribute ( QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual );
    auto             reply = network->get ( req );
    constexpr qint64 limit = 4 * 1024 * 1024;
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
    connect (
        reply,
        &QNetworkReply::finished,
        this,
        [ this, reply, url, version ]
        {
            reply->deleteLater ();
            if ( version != generation )
                return;
            if ( reply->error () != QNetworkReply::NoError || reply->bytesAvailable () > limit )
            {
                pending.remove ( url );
                return;
            }
            auto watcher = new QFutureWatcher<QImage> ( this );
            connect (
                watcher,
                &QFutureWatcher<QImage>::finished,
                this,
                [ this, watcher, url, version ]
                {
                    watcher->deleteLater ();
                    if ( version != generation )
                        return;
                    pending.remove ( url );
                    const auto image = watcher->result ();
                    if ( image.isNull () )
                        return;
                    covers.insert ( url, new QImage ( image ), int ( image.sizeInBytes () / 1024 ) + 1 );
                    emit ready ( url, image );
                }
            );
            watcher->setFuture ( QtConcurrent::run ( decode, reply->readAll (), qMax ( 384, pending.value ( url ) ) ) );
        }
    );
}
void SpotifyCache::clear ()
{
    ++generation;
    pending.clear ();
    covers.clear ();
    if ( network )
    {
        for ( auto* reply : network->findChildren<QNetworkReply*> () )
            if ( reply->isRunning () )
                reply->abort ();
    }
    if ( storage )
        storage->clear ();
    else if ( !location ().isEmpty () )
    {
        QNetworkDiskCache cache;
        cache.setCacheDirectory ( QDir ( location () ).filePath ( "images" ) );
        cache.clear ();
    }
    for ( Shelf k : { Shelf::Recent, Shelf::Playlists } )
    {
        auto file = snapshot ( k );
        if ( !file.isEmpty () )
            QFile::remove ( file );
    }
}
QList<SpotifyItem> SpotifyCache::read ( Shelf key )
{
    const QString name = snapshot ( key );
    if ( name.isEmpty () )
        return {};
    QFile f ( name );
    if ( !f.open ( QIODevice::ReadOnly ) || f.size () > 512 * 1024 )
        return {};
    const auto root = QJsonDocument::fromJson ( f.readAll () ).object ();
    qint64     age  = QDateTime::currentSecsSinceEpoch () - root.value ( "created" ).toInteger ();
    if ( age < 0 || age >= 86400 )
        return {};
    QList<SpotifyItem> result;
    for ( auto v : root.value ( "items" ).toArray () )
    {
        const auto    item = v.toObject ();
        const QString uri  = item.value ( "uri" ).toString ();
        if ( !spotify_data::validUri ( uri, key == Shelf::Recent ? "track" : "playlist" ) )
            continue;
        const auto image = item.value ( "image" ).toString ();
        result.append (
            { item.value ( "title" ).toString (),
                item.value ( "artist" ).toString (),
                item.value ( "album" ).toString (),
                uri,
                allowed ( QUrl ( image ) ) ? image : QString (),
                item.value ( "duration" ).toInteger () }
        );
        const auto albumUri = item.value ( "albumUri" ).toString ();
        if ( spotify_data::validUri ( albumUri, "album" ) )
            result.last ().albumUri = albumUri;
        for ( const auto& entry : item.value ( "artists" ).toArray () )
        {
            const auto artist = entry.toObject ();
            const auto name = artist.value ( "name" ).toString (), uri = artist.value ( "uri" ).toString ();
            if ( !name.isEmpty () && spotify_data::validUri ( uri, "artist" ) )
                result.last ().artists.append ( { name, uri } );
        }
        result.last ().playable = item.value ( "playable" ).toBool ( true );
        if ( result.size () >= 20 )
            break;
    }
    return result;
}
void SpotifyCache::write ( Shelf key, const QList<SpotifyItem>& items )
{
    const QString name = snapshot ( key );
    if ( name.isEmpty () || !QDir ().mkpath ( location () ) )
        return;
    QJsonArray array;
    for ( const auto& item : items )
    {
        QJsonArray artists;
        for ( const auto& artist : item.artists )
            artists.append ( QJsonObject{ { "name", artist.name }, { "uri", artist.uri } } );
        array.append (
            QJsonObject{
                { "uri", item.uri },
                { "title", item.title },
                { "artist", item.artist },
                { "artists", artists },
                { "album", item.album },
                { "image", item.imageUrl },
                { "duration", item.duration },
                { "albumUri", item.albumUri },
                { "playable", item.playable }
            }
        );
        if ( array.size () >= 20 )
            break;
    }
    QSaveFile out ( name );
    if ( !out.open ( QIODevice::WriteOnly ) )
        return;
    out.setPermissions ( QFileDevice::ReadOwner | QFileDevice::WriteOwner );
    const auto data = QJsonDocument (
        QJsonObject{ { "items", array }, { "created", QDateTime::currentSecsSinceEpoch () } }
    ).toJson ( QJsonDocument::Compact );
    if ( out.write ( data ) == data.size () )
        out.commit ();
}
