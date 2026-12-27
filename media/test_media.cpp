#include "appstorage.h"
#include "lyricslookup.h"
#include "mediabackend.h"
#include "spotifycache.h"
#include "spotifydata.h"

#include <limits>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QTest>

namespace lyric_data
{
QList<LyricMatch> candidates ( const QJsonArray&, const QString&, const QString&, qint64 );
}

class MediaTest : public QObject
{
    Q_OBJECT
private slots:
    void clock ()
    {
        QCOMPARE ( astra_media_clock ( 1000, 10000, 1750, 1, 1 ), 2750 );
        QCOMPARE ( astra_media_clock ( 1000, 10000, 1750, 1, 0 ), 1000 );
        QCOMPARE ( astra_media_clock ( 1000, 10000, 1750, 1.5, 1 ), 3625 );
        QCOMPARE ( astra_media_clock ( 9900, 10000, 1750, 1, 1 ), 10000 );
        QCOMPARE ( astra_media_clock ( -5, 10000, -1, 1, 1 ), 0 );
        QCOMPARE ( astra_media_clock ( 2345, 0, 86400001, 2, 1 ), 2345 );
        QCOMPARE ( astra_media_clock ( 750, 0, 250, std::numeric_limits<double>::infinity (), 1 ), 750 );
        QCOMPARE ( astra_media_clock ( INT64_MAX - 1, 0, 100, 2, 1 ), INT64_MAX );
    }
    void spotify ()
    {
        using namespace spotify_data;
        // RFC 7636 Appendix B, plus URL escaping of application-owned query fields.
        QCOMPARE (
            challenge ( "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk" ),
            QByteArray ( "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM" )
        );
        QCOMPARE ( form ( { { "name", "A+B & 你好" } } ), QByteArray ( "name=A%2BB%20%26%20%E4%BD%A0%E5%A5%BD" ) );
        const QString id = "spotify:track:abcABC0123456789abcdef";
        QVERIFY ( validUri ( id, "track" ) );
        QVERIFY ( !validUri ( id + "\n", "track" ) );
        QVERIFY ( !validUri ( id, "playlist" ) );
        const QJsonObject item{
            { "uri", id },
            { "name", "AstraFixture" },
            { "duration_ms", 90000 },
            { "artists", QJsonArray{ QJsonObject{ { "name", "Test A" } }, QJsonObject{ { "name", "Test B" } } } },
            { "album",
                QJsonObject{
                    { "name", "Demo" },
                    { "images",
                        QJsonArray{
                            QJsonObject{ { "url", "https://untrusted.example/media" } },
                            QJsonObject{ { "url", "https://i.scdn.co/image/1" } }
                        } }
                } }
        };
        QCOMPARE ( coverUrl ( item ), QString ( "https://i.scdn.co/image/1" ) );
        auto page = catalog (
            { { "tracks",
                QJsonObject{
                    { "items",
                        QJsonArray{
                            item,
                            QJsonObject{ { "item", item } },
                            QJsonObject{ { "track", item } },
                            QJsonObject{ { "track", QJsonValue::Null } }
                        } }
                } } }
        );
        QCOMPARE ( page.size (), 3 );
        QCOMPARE ( page.first ().artist, QString ( "Test A, Test B" ) );
        QCOMPARE ( page.last ().duration, 90000 );
        QCOMPARE ( page[ 1 ].album, QString ( "Demo" ) );
        auto event = QJsonObject{
            { "item", item },
            { "progress_ms", 2500 },
            { "is_playing", true },
            { "actions", QJsonObject{ { "disallows", QJsonObject{ { "pausing", true }, { "skipping_next", true } } } } }
        };
        auto track = playback ( event );
        QVERIFY (
            track.available && track.playing && !track.canToggle && !track.canNext && track.canPrevious && track.canSeek
        );
        QCOMPARE ( track.position, 2500 );
        event.insert ( "device", QJsonObject{ { "is_restricted", true } } );
        track = playback ( event );
        QVERIFY ( !track.canSeek && !track.canPrevious );
        QVERIFY ( !playback ( {} ).available );
        auto players = devices (
            { { "devices",
                QJsonArray{
                    QJsonObject{ { "id", "1" }, { "is_active", true } },
                    QJsonObject{ { "id", "2" }, { "is_restricted", true } },
                    QJsonObject{}
                } } }
        );
        QCOMPARE ( players.size (), 1 );
        QVERIFY ( players.front ().active );
    }
    void shareLinks ()
    {
        using namespace spotify_data;
        const QString id = "abcABC0123456789abcdef";
        for ( const QString kind : { "track", "album", "artist", "playlist" } )
        {
            const QString uri  = "spotify:" + kind + ":" + id;
            const QString path = kind + "/" + id;
            for (
                const auto& link : QStringList{
                    uri,
                    spotifyLink ( uri ),
                    "open.spotify.com/" + path + "/",
                    " https://OPEN.SPOTIFY.COM/intl-zh-Hant-TW/" + path + "?si=tracking&utm_campaign=share#frag ",
                    "https://open.spotify.com/intl-ja/" + path + "/?si=x&next=https://invalid.example/"
                }
            )
            {
                const auto parsed = sharedUri ( link );
                QVERIFY2 ( parsed.has_value (), qPrintable ( link ) );
                QCOMPARE ( *parsed, uri );
                QCOMPARE ( sharedPath ( *parsed ).section ( '?', 0, 0 ), "/" + kind + "s/" + id );
                QVERIFY ( !sharedPath ( *parsed ).contains ( "tracking" ) );
            }
            QJsonObject data{ { "name", "灯塔" }, { "uri", uri }, { "duration_ms", 214000 }, { "is_playable", false } };
            const auto  entry = sharedItem ( uri, data );
            QCOMPARE ( entry.uri, uri );
            QCOMPARE ( entry.title, "灯塔" );
            if ( kind == "track" )
                QVERIFY ( !entry.playable );
            data.insert ( "uri", "spotify:" + kind + ":" + QString ( 22, 'X' ) );
            QVERIFY ( sharedItem ( uri, data ).uri.isEmpty () );
            data.insert ( "uri", uri );
            data.insert ( "name", "   " );
            QVERIFY ( sharedItem ( uri, data ).uri.isEmpty () );
        }
        const QString end = "/track/" + id;
        for (
            const auto& input : QStringList{
                "https://open.spotify.com.example.org" + end,
                "https://open.spotify.com@other.example" + end,
                "https://other.example@open.spotify.com" + end,
                "https://open.spotify.com:443" + end,
                "https://example.org/?u=https://open.spotify.com" + end,
                "https://open.spotify.com/track/xyz",
                "https://open.spotify.com" + end + "/extra",
                "https://open.spotify.com" + end + "%2f..",
                "spotify:track:" + id + "%3F",
                "https://open.spotify.com/episode/" + id,
                "spotify:episode:" + id,
                "spotify:playlist:" + id + "/bad",
                "spotify:track:" + id + " extra",
                "ftp://open.spotify.com" + end,
                "分享 https://open.spotify.com" + end,
                "spotify.link/short",
                "www.example.org",
                "https://open.spotify.com/intl-x" + end,
                "file:///C:/test",
                "spotify:local:invalid"
            }
        )
        {
            const auto blocked = sharedUri ( input );
            QVERIFY2 ( blocked && blocked->isEmpty (), qPrintable ( input ) );
            QVERIFY ( sharedPath ( input ).isEmpty () );
        }
        for (
            const auto& input :
            QStringList{ "海风 / 北岸", "AC/DC", "雨后：回忆", "Day 1.2", "track:light", "风的名字", "will.i.am" }
        )
            QVERIFY2 ( !sharedUri ( input ), qPrintable ( input ) );
    }
    void browse ()
    {
        using namespace spotify_data;
        const QString     id   = "abcABC0123456789abcdef";
        const QString     song = "spotify:track:" + id, album = "spotify:album:" + id;
        const QString     list = "spotify:playlist:" + id, episode = "spotify:episode:" + id;
        const QJsonObject record{
            { "name", "Tide" },
            { "uri", album },
            { "artists", QJsonArray{ QJsonObject{ { "name", "Astra" } } } }
        };
        const QJsonObject item{ { "name", "Lighthouse" }, { "uri", song }, { "album", record } };
        const QJsonObject talk{
            { "name", "Field notes" },
            { "uri", episode },
            { "show", QJsonObject{ { "name", "Letters" } } }
        };
        const QJsonObject blocked{ { "name", "Unavailable" }, { "uri", song }, { "is_playable", false } };
        const auto        albums = catalogPage (
            { { "albums",
                QJsonObject{
                    { "items", QJsonArray{ record } },
                    { "limit", 10 },
                    { "offset", 10 },
                    { "total", 22 },
                    { "next", "https://example.invalid/" }
                } } }
        );
        QCOMPARE ( albums.items.size (), 1 );
        QCOMPARE ( albums.items.constFirst ().artist, QString ( "Astra" ) );
        QCOMPARE ( albums.items.constFirst ().uri, album );
        QCOMPARE ( albums.total, 22 );
        QCOMPARE ( albums.nextOffset, 20 );
        const auto playlist = catalogPage (
            { { "offset", 50 },
                { "limit", 50 },
                { "next", QJsonValue::Null },
                { "items",
                    QJsonArray{
                        QJsonObject{ { "item", QJsonValue::Null } },
                        QJsonObject{ { "item", blocked } },
                        QJsonObject{ { "track", item } },
                        QJsonObject{ { "item", item } }
                    } } }
        );
        QCOMPARE ( playlist.items.size (), 3 );
        QVERIFY ( !playlist.items[ 0 ].playable );
        QCOMPARE ( playlist.items[ 1 ].albumUri, album );
        QCOMPARE ( playlist.items[ 2 ].position, 53 );
        QCOMPARE ( playlist.nextOffset, -1 );
        const auto queue =
            catalogPage ( { { "currently_playing", item }, { "queue", QJsonArray{ talk, item, item } } } );
        QCOMPARE ( queue.current.uri, song );
        QCOMPARE ( queue.items.size (), 3 );
        QCOMPARE ( queue.items.constFirst ().artist, QString ( "Letters" ) );
        QCOMPARE ( queue.items[ 1 ].uri, queue.items[ 2 ].uri );
        const auto empty = catalogPage ( { { "currently_playing", QJsonValue::Null }, { "queue", QJsonArray{} } } );
        QVERIFY ( empty.current.uri.isEmpty () && empty.items.isEmpty () );
        QCOMPARE (
            playbackBody ( list, playlist.items[ 2 ].position ),
            QJsonObject ( { { "context_uri", list }, { "offset", QJsonObject{ { "position", 53 } } } } )
        );
        QCOMPARE ( playbackBody ( album ), QJsonObject ( { { "context_uri", album } } ) );
        QCOMPARE ( playbackBody ( album, 0 ).value ( "offset" ).toObject ().value ( "position" ).toInt ( -1 ), 0 );
        QCOMPARE ( playbackBody ( song ), QJsonObject ( { { "uris", QJsonArray{ song } } } ) );
        QVERIFY ( playbackBody ( episode ).isEmpty () );
        QCOMPARE ( enqueuePath ( song ), "/me/player/queue?uri=spotify%3Atrack%3A" + id );
        QCOMPARE ( enqueuePath ( episode ), "/me/player/queue?uri=spotify%3Aepisode%3A" + id );
        QVERIFY ( enqueuePath ( album ).isEmpty () );
        QVERIFY ( enqueuePath ( song + "&next=1" ).isEmpty () );
        QVERIFY ( playbackBody ( list + "/" ).isEmpty () );
        QCOMPARE (
            searchPath ( "  潮 +& ", SpotifySearch::Album, 20 ),
            QString ( "/search?type=album&limit=10&offset=20&q=%E6%BD%AE%20%2B%26" )
        );
        QVERIFY ( searchPath ( "A", SpotifySearch::Track, 990 ).contains ( "type=track" ) );
        QVERIFY ( searchPath ( "A", SpotifySearch::Album, 1000 ).isEmpty () );
        QCOMPARE (
            searchPath ( "  潮 +& ", SpotifySearch::All, 0 ),
            "/search?type=track,artist,album,playlist&best_match=true&limit=10&offset=0&q=%E6%BD%AE%20%2B%26"
        );
        QVERIFY ( searchPath ( "A", SpotifySearch::All, 10 ).isEmpty () );
        QVERIFY ( searchPath ( QString ( 251, 'x' ), SpotifySearch::Track, 0 ).isEmpty () );
        QVERIFY ( !searchPath ( QString ( 249, 'x' ) + QStringLiteral ( "🌙" ), SpotifySearch::All, 0 ).isEmpty () );
        const QJsonObject person{ { "name", "北 岬" }, { "uri", "spotify:artist:" + id } };
        const auto        mixed = searchOverview (
            { { "best_match", QJsonObject{ { "items", QJsonArray{ person } } } },
                { "tracks",
                    QJsonObject{
                        { "items", QJsonArray{ QJsonValue::Null, item, person } },
                        { "next", "page2" },
                        { "limit", 10 },
                        { "total", 21 }
                    } },
                { "artists", QJsonObject{ { "items", QJsonArray{ person } } } },
                { "albums", QJsonObject{ { "items", QJsonArray{ record } }, { "total", 1 } } } }
        );
        QVERIFY ( mixed && !mixed->empty () );
        QCOMPARE ( mixed->best.title, "北 岬" );
        QCOMPARE ( mixed->tracks.items.size (), 1 );
        QCOMPARE ( mixed->tracks.items.first ().albumUri, album );
        QCOMPARE ( mixed->tracks.nextOffset, 10 );
        QCOMPARE ( mixed->tracks.total, 21 );
        QCOMPARE ( mixed->albums.items.first ().uri, album );
        QCOMPARE ( mixed->albums.nextOffset, -1 );
        QCOMPARE ( mixed->artists.items.first ().title, "北 岬" );
        QCOMPARE (
            searchPath ( "  潮 +& ", SpotifySearch::Playlist, 10 ),
            "/search?type=playlist&limit=10&offset=10&q=%E6%BD%AE%20%2B%26"
        );
        const QJsonObject collection{
            { "uri", list },
            { "name", "山谷慢车" },
            { "owner", QJsonObject{ { "display_name", "青柠" } } },
            { "items", QJsonObject{ { "total", 64 } } }
        };
        const QJsonObject lists{
            { "items", QJsonArray{ QJsonValue::Null, item, collection, QJsonObject{ { "uri", list } } } },
            { "limit", 10 },
            { "total", 22 },
            { "offset", 10 },
            { "next", "ignored" }
        };
        const auto page = catalogPage ( { { "playlists", lists } } );
        QCOMPARE ( page.nextOffset, 20 );
        QCOMPARE ( page.items.size (), 1 );
        QCOMPARE ( page.items.first ().position, 12 );
        QCOMPARE ( page.items.first ().artist, "青柠" );
        QCOMPARE ( page.items.first ().trackCount, 64 );
        const auto found = searchOverview (
            { { "playlists", lists }, { "best_match", QJsonObject{ { "items", QJsonArray{ collection } } } } }
        );
        QVERIFY ( found && !found->empty () );
        QCOMPARE ( found->best.uri, list );
        QCOMPARE ( found->playlists.items.size (), 1 );
        QCOMPARE ( found->playlists.items.first ().title, "山谷慢车" );
        const auto unavailable =
            searchOverview ( { { "playlists", QJsonObject{ { "items", QJsonArray{ QJsonValue::Null } } } } } );
        QVERIFY ( unavailable && unavailable->empty () );
        auto boundary        = lists;
        boundary[ "offset" ] = 990;
        QCOMPARE ( catalogPage ( { { "playlists", boundary } } ).nextOffset, -1 );
        QVERIFY ( !searchOverview ( {} ) );
        const auto none = searchOverview ( { { "tracks", QJsonObject{ { "items", QJsonArray{} } } } } );
        QVERIFY ( none && none->empty () );
        const auto partial = searchOverview (
            { { "best_match", QJsonObject{ { "items", QJsonArray{ talk } } } },
                { "albums", QJsonObject{ { "items", QJsonArray{ record } } } } }
        );
        QVERIFY ( partial && partial->best.uri.isEmpty () && partial->albums.items.size () == 1 );
        SpotifyClient client;
        QSignalSpy    rejected ( &client, &SpotifyClient::pageFailed ), added ( &client, &SpotifyClient::enqueued );
        QSignalSpy    failed ( &client, &SpotifyClient::errorOccurred );
        client.albumTracks ( song );
        client.queue ();
        client.enqueue ( album );
        client.enqueue ( song );
        QCOMPARE ( rejected.count (), 2 );
        QCOMPARE ( added.count (), 0 );
        QCOMPARE ( failed.count (), 2 );
    }
    void artists ()
    {
        using namespace spotify_data;
        const QString     id = "abcABC0123456789abcdef", key = "spotify:artist:" + id;
        const QJsonObject band{
            { "name", "Ocean & Sky" },
            { "uri", key },
            { "images", QJsonArray{ QJsonObject{ { "url", "https://i.scdn.co/image/31" } } } }
        };
        QJsonObject       other{ { "name", "North" }, { "uri", key + "/invalid" } };
        const QJsonObject record{
            { "name", "Harbour" },
            { "uri", "spotify:album:" + id },
            { "artists", QJsonArray{ band, other } },
            { "album_type", "single" },
            { "release_date", "2025-08" },
            { "total_tracks", 4 }
        };
        const QJsonObject item{
            { "name", "Shore" },
            { "uri", "spotify:track:" + id },
            { "album", record },
            { "artists", QJsonArray{ band, other } }
        };
        const auto found = catalogPage (
            { { "artists",
                QJsonObject{
                    { "items", QJsonArray{ band, other } },
                    { "limit", 10 },
                    { "offset", 10 },
                    { "total", 22 },
                    { "next", "https://example.invalid/" }
                } } }
        );
        QCOMPARE ( found.items.size (), 1 );
        QCOMPARE ( found.items.first ().uri, key );
        QCOMPARE ( found.items.first ().title, QString ( "Ocean & Sky" ) );
        QCOMPARE ( found.items.first ().imageUrl, QString ( "https://i.scdn.co/image/31" ) );
        QCOMPARE ( found.nextOffset, 20 );
        const auto saved = catalogPage (
            { { "items",
                QJsonArray{
                    QJsonObject{ { "album", QJsonValue::Null } },
                    QJsonObject{ { "added_at", "2026-12-01" }, { "album", record } }
                } } }
        );
        QCOMPARE ( saved.items.size (), 1 );
        const auto        album      = saved.items.first ();
        const QString     otherAlbum = "spotify:album:" + QString ( 22, 'B' );
        const QStringList ids{ album.uri, otherAlbum };
        QCOMPARE (
            albumLibraryPath ( ids, true ),
            "/me/library/contains?uris=spotify%3Aalbum%3A" + id + "%2Cspotify%3Aalbum%3A" + QString ( 22, 'B' )
        );
        QCOMPARE ( albumLibraryPath ( { album.uri }, false ), "/me/library?uris=spotify%3Aalbum%3A" + id );
        QVERIFY ( albumLibraryPath ( ids, false ).isEmpty () );
        QVERIFY ( albumLibraryPath ( { key }, true ).isEmpty () );
        QVERIFY ( albumLibraryPath ( { album.uri + "&invalid=1" }, false ).isEmpty () );
        QVERIFY ( albumLibraryPath ( QStringList ( 41, album.uri ), true ).isEmpty () );
        const auto flags = albumStates ( ids, { { "items", QJsonArray{ true, false } } } );
        QCOMPARE ( flags.size (), 2 );
        QVERIFY ( flags.value ( album.uri ) && !flags.value ( otherAlbum ) );
        QVERIFY ( albumStates ( ids, { { "items", QJsonArray{ true } } } ).isEmpty () );
        QVERIFY ( albumStates ( ids, { { "items", QJsonArray{ false, "true" } } } ).isEmpty () );
        QCOMPARE ( album.title, QString ( "Harbour" ) );
        QCOMPARE ( album.position, 1 );
        QCOMPARE ( album.albumType, QString ( "single" ) );
        QCOMPARE ( album.releaseDate, QString ( "2025-08" ) );
        QCOMPARE ( album.trackCount, 4 );
        QCOMPARE ( album.artist, QString ( "Ocean & Sky, North" ) );
        QCOMPARE ( album.artists.size (), 1 );
        QCOMPARE ( album.artists.first ().uri, key );
        const auto song = catalog ( { { "items", QJsonArray{ item } } } ).value ( 0 );
        QCOMPARE ( song.title, QString ( "Shore" ) );
        QCOMPARE ( song.artists.size (), 1 );
        QCOMPARE ( playback ( { { "item", item } } ).artists.value ( 0 ).uri, key );
        QCOMPARE ( spotifyLink ( key ), "https://open.spotify.com/artist/" + id );
        QVERIFY ( spotifyLink ( key + "/bad" ).isEmpty () );
        QCOMPARE (
            searchPath ( "A&B", SpotifySearch::Artist, 10 ),
            QString ( "/search?type=artist&limit=10&offset=10&q=A%26B" )
        );
        QCOMPARE ( artistAlbumsPath ( key, SpotifyReleases::All, 0 ), "/artists/" + id + "/albums?limit=10&offset=0" );
        QCOMPARE (
            artistAlbumsPath ( key, SpotifyReleases::Features, 20 ),
            "/artists/" + id + "/albums?limit=10&offset=20&include_groups=appears_on"
        );
        QVERIFY ( artistAlbumsPath ( key, SpotifyReleases::Albums, 0 ).endsWith ( "include_groups=album" ) );
        QVERIFY ( artistAlbumsPath ( key, SpotifyReleases::Singles, 0 ).endsWith ( "include_groups=single" ) );
        QVERIFY (
            artistAlbumsPath ( key, SpotifyReleases::Compilations, 0 ).endsWith ( "include_groups=compilation" )
        );
        QVERIFY ( artistAlbumsPath ( key + "#extra", SpotifyReleases::All, 0 ).isEmpty () );
        QVERIFY ( artistAlbumsPath ( key, SpotifyReleases::All, -1 ).isEmpty () );
        SpotifyClient client;
        QSignalSpy    failed ( &client, &SpotifyClient::pageFailed );
        QSignalSpy    readFailed ( &client, &SpotifyClient::albumStatesFailed );
        QSignalSpy    savedReply ( &client, &SpotifyClient::albumSaveFinished );
        client.checkAlbums ( ids );
        client.saveAlbum ( album.uri, true );
        client.saveAlbum ( album.uri, false );
        client.saveAlbum ( key, true );
        QCOMPARE ( readFailed.count (), 1 );
        QCOMPARE ( savedReply.count (), 3 );
        QVERIFY ( savedReply.at ( 0 ).at ( 1 ).toBool () && !savedReply.at ( 1 ).at ( 1 ).toBool () );
        for ( const auto& args : savedReply )
            QVERIFY ( !args.at ( 2 ).toString ().isEmpty () );
        client.search ( "A&B", SpotifySearch::Artist );
        client.artistAlbums ( song.uri, SpotifyReleases::All );
        client.savedAlbums ();
        QCOMPARE ( failed.count (), 3 );
    }
    void shelves ()
    {
        QStandardPaths::setTestModeEnabled ( true );
        using Shelf = SpotifyCache::Shelf;
        SpotifyCache  cache;
        const QString id = "abcABC0123456789abcdef";
        SpotifyItem   track{ "Demo", "Test", "Album", "spotify:track:" + id, "https://i.scdn.co/image/1", 90123 };
        track.artists = { { "Test", "spotify:artist:" + id }, { "Invalid", "spotify:track:" + id } };
        const SpotifyItem list{ "List", "Test", {}, "spotify:playlist:" + id, "https://unknown.example/img" };
        SpotifyCache::write ( Shelf::Recent, { track, list } );
        SpotifyCache::write ( Shelf::Playlists, { list, track } );
        const auto tracks    = SpotifyCache::read ( Shelf::Recent );
        const auto playlists = SpotifyCache::read ( Shelf::Playlists );
        QCOMPARE ( tracks.size (), 1 );
        QCOMPARE ( tracks.front ().duration, track.duration );
        QCOMPARE ( tracks.front ().artists.size (), 1 );
        QCOMPARE ( tracks.front ().artists.first ().uri, "spotify:artist:" + id );
        QCOMPARE ( tracks.front ().imageUrl, track.imageUrl );
        QCOMPARE ( playlists.size (), 1 );
        QCOMPARE ( playlists.front ().title, list.title );
        QVERIFY ( playlists.front ().imageUrl.isEmpty () );
        const QDir root ( QStandardPaths::writableLocation ( QStandardPaths::CacheLocation ) );
        QFile      file ( root.filePath ( "spotify/recent.json" ) );
        QVERIFY ( file.open ( QIODevice::ReadOnly ) );
        auto object = QJsonDocument::fromJson ( file.readAll () ).object ();
        file.close ();
        object[ "created" ] = QDateTime::currentSecsSinceEpoch () - 86400;
        QVERIFY ( file.open ( QIODevice::WriteOnly | QIODevice::Truncate ) );
        QVERIFY ( file.write ( QJsonDocument ( object ).toJson () ) > 0 );
        file.close ();
        QVERIFY ( SpotifyCache::read ( Shelf::Recent ).isEmpty () );
        cache.clear ();
        QVERIFY ( !file.exists () );
        QVERIFY ( SpotifyCache::read ( Shelf::Playlists ).isEmpty () );
        QStandardPaths::setTestModeEnabled ( false );
    }
    void lyrics ()
    {
        QJsonArray candidates{
            QJsonObject{ { "trackName", "Demo" }, { "plainLyrics", "alternate" }, { "artistName", "A" } },
            QJsonObject{
                { "trackName", "ＤＥＭＯ！" },
                { "syncedLyrics", "[00:00.00]test" },
                { "artistName", "A" },
                { "duration", 12.5 }
            },
            QJsonObject{ { "trackName", "Demo" }, { "plainLyrics", "skip" }, { "instrumental", true } }
        };
        auto list = lyric_data::candidates ( candidates, "Demo", "A", 12500 );
        QCOMPARE ( list.size (), 2 );
        QVERIFY ( list.front ().synced );
        QCOMPARE ( list.front ().duration, 12500 );
        LyricsLookup lookup;
        int          count = 0;
        connect (
            &lookup,
            &LyricsLookup::finished,
            this,
            [ & ] ( const auto& rows, const QString& err )
            {
                ++count;
                QVERIFY ( rows.empty () );
                QVERIFY ( !err.isEmpty () );
            }
        );
        lookup.search ( " ", "", 0, { "lrclib" } );
        lookup.search ( "Test", "", 0, {} );
        QCOMPARE ( count, 2 );
    }
    void online ()
    {
        if ( !qEnvironmentVariableIsSet ( "ASTRA_PROVIDER_SMOKE" ) )
            QSKIP ( "Optional public search check" );
        LyricsLookup lookup;
        bool         done = false;
        QString      error;
        connect (
            &lookup,
            &LyricsLookup::finished,
            this,
            [ & ] ( const auto& rows, const QString& err )
            {
                done  = true;
                error = err;
                QCOMPARE ( rows.size (), 0 );
            }
        );
        QStringList failures;
        for ( const QString& name : { "lrclib", "qq", "netease" } )
        {
            done = false;
            lookup.search ( "AstraLocalFixture3917326998", "", 0, { name } );
            QTRY_VERIFY_WITH_TIMEOUT ( done, 14000 );
            qInfo ().noquote () << name << ( error.isEmpty () ? QString ( "OK" ) : error );
            if ( !error.isEmpty () )
                failures.append ( error );
        }
        QVERIFY2 ( failures.isEmpty (), qPrintable ( failures.join ( " / " ) ) );
    }
    void session ()
    {
        if ( !qEnvironmentVariableIsSet ( "ASTRA_MEDIA_FIXTURE" ) )
            QSKIP ( "Requires a local, synthetic AstraFixture session" );
        MediaFollow follow;
        MediaTrack  track;
        int         count = 0;
        connect (
            &follow,
            &MediaFollow::updated,
            this,
            [ & ] ( const MediaTrack& t )
            {
                track = t;
                ++count;
            }
        );
        connect (
            &follow,
            &MediaFollow::errorOccurred,
            this,
            [] ( const QString& e )
            {
                qWarning () << e;
            }
        );
        QVERIFY ( !follow.isEnabled () );
        follow.setEnabled ( true );
        QTRY_VERIFY_WITH_TIMEOUT ( track.available && track.title == "AstraFixture", 6000 );
        QCOMPARE ( track.artist, QString ( "Test source" ) );
        QVERIFY ( track.playing );
        QCOMPARE ( track.duration, 60000 );
        qInfo () << "capabilities" << track.canSeek << track.canToggle << track.canPrevious << track.canNext;
        const qint64 start = track.position;
        QTRY_VERIFY_WITH_TIMEOUT ( track.position - start >= 350, 2000 );
        QVERIFY ( track.canToggle );
        QCOMPARE ( track.title, QString ( "AstraFixture" ) );
        follow.togglePlayback ();
        QTRY_VERIFY_WITH_TIMEOUT ( !track.playing && track.available, 3000 );
        QVERIFY ( track.canSeek );
        QCOMPARE ( track.title, QString ( "AstraFixture" ) );
        follow.seek ( 26000 );
        QTRY_VERIFY_WITH_TIMEOUT ( qAbs ( track.position - 26000 ) < 100, 3000 );
        QVERIFY ( track.canNext && track.canPrevious );
        QCOMPARE ( track.title, QString ( "AstraFixture" ) );
        follow.next ();
        QTRY_COMPARE_WITH_TIMEOUT ( track.title, QString ( "AstraFixture2" ), 3000 );
        follow.previous ();
        QTRY_COMPARE_WITH_TIMEOUT ( track.title, QString ( "AstraFixture" ), 3000 );
        follow.setEnabled ( false );
        const int frozen = count;
        QTest::qWait ( 350 );
        QCOMPARE ( count, frozen );
    }
#ifdef Q_OS_WIN
    void portable ()
    {
        QTemporaryDir tmp;
        QVERIFY ( tmp.isValid () );
        QCoreApplication::setOrganizationName ( "AstraSuiteTest" );
        QCoreApplication::setApplicationName ( "LyricsPortableTest" );
        QStandardPaths::setTestModeEnabled ( true );
        const auto original = QSettings::defaultFormat ();
        const auto dir      = tmp.filePath ( "便携 版" );
        QVERIFY ( QDir ().mkpath ( dir + "/portable.flag" ) );
        QCOMPARE (
            AppStorage::configure ( dir ),
            QStandardPaths::writableLocation ( QStandardPaths::AppConfigLocation )
        );
        QCOMPARE ( QSettings::defaultFormat (), original );
        QVERIFY ( !AppStorage::portable () );

        // A simulated machine-wide fallback must not leak into portable QSettings.
        QSettings::setPath ( QSettings::IniFormat, QSettings::SystemScope, tmp.filePath ( "machine" ) );
        QSettings machine (
            QSettings::IniFormat,
            QSettings::SystemScope,
            QCoreApplication::organizationName (),
            QCoreApplication::applicationName ()
        );
        machine.setValue ( "Soloist/enabled", true );
        machine.sync ();
        QCOMPARE ( machine.status (), QSettings::NoError );
        QVERIFY ( QDir ( dir ).rmdir ( "portable.flag" ) );
        QFile flag ( dir + "/portable.flag" );
        QVERIFY ( flag.open ( QIODevice::WriteOnly ) );
        flag.close ();
        const auto data = AppStorage::configure ( dir );
        QCOMPARE ( data, dir + "/Data" );
        QVERIFY ( AppStorage::portable () );
        QVERIFY ( flag.remove () );
        QSettings settings;
        QCOMPARE ( settings.format (), QSettings::IniFormat );
        QVERIFY ( settings.fileName ().startsWith ( data + "/" ) );
        QVERIFY ( !settings.contains ( "Soloist/enabled" ) );
        settings.setValue ( "Soloist/enabled", false );
        settings.setValue ( "Spotify/remembered", true );
        settings.sync ();
        QCOMPARE ( settings.status (), QSettings::NoError );
        QVERIFY ( machine.value ( "Soloist/enabled" ).toBool () );

        using Shelf = SpotifyCache::Shelf;
        const SpotifyItem song{ "Test", "Fixture", {}, "spotify:track:abcABC0123456789abcdef" };
        SpotifyCache::write ( Shelf::Recent, { song } );
        const QString file = data + "/Cache/spotify/recent.json";
        QVERIFY ( QFileInfo::exists ( file ) );
        QCOMPARE ( SpotifyCache::read ( Shelf::Recent ).size (), 1 );
        SpotifyClient client;
        QSignalSpy    recent ( &client, &SpotifyClient::recentReady );
        client.loadHome ();
        QCOMPARE ( recent.count (), 0 );
        SpotifyCache cache;
        cache.clear ();
        QVERIFY ( !QFileInfo::exists ( file ) );
    }
#endif
};
QTEST_GUILESS_MAIN ( MediaTest )
#include "test_media.moc"
