#include "spotifydata.h"

#include <climits>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>

namespace spotify_data
{
QString encoded ( const QString& text )
{
    return QString::fromLatin1 ( QUrl::toPercentEncoding ( text ) );
}

QByteArray form ( const QList<QPair<QString, QString>>& fields )
{
    QByteArray data;
    for ( const auto& [ key, value ] : fields )
    {
        if ( !data.isEmpty () )
            data += '&';
        data += QUrl::toPercentEncoding ( key ) + '=' + QUrl::toPercentEncoding ( value );
    }
    return data;
}

QByteArray challenge ( const QByteArray& verifier )
{
    return QCryptographicHash::hash ( verifier, QCryptographicHash::Sha256 )
        .toBase64 ( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals );
}

bool validUri ( const QString& uri, const QString& type )
{
    static const QRegularExpression id ( QStringLiteral ( "^[0-9A-Za-z]{22}\\z" ) );
    return uri.startsWith ( "spotify:" + type + ":" ) && uri.count ( ':' ) == 2
        && id.match ( uri.section ( ':', 2 ) ).hasMatch ();
}

QString coverUrl ( const QJsonObject& item )
{
    const auto album = item.contains ( "album" ) ? item.value ( "album" ).toObject () : item;
    for ( const auto& im : album.value ( "images" ).toArray () )
    {
        const QUrl u ( im.toObject ().value ( "url" ).toString () );
        if ( u.scheme () == "https" && u.userInfo ().isEmpty ()
             && ( u.host ().endsWith ( ".scdn.co" ) || u.host ().endsWith ( ".spotifycdn.com" ) ) )
            return u.toString ();
    }
    return {};
}
static QString artists ( const QJsonObject& item, QList<SpotifyArtist>& links )
{
    QStringList names;
    for ( const auto& artist : item.value ( "artists" ).toArray () )
    {
        const auto o    = artist.toObject ();
        const auto name = o.value ( "name" ).toString ().trimmed (), uri = o.value ( "uri" ).toString ();
        if ( name.isEmpty () )
            continue;
        names.append ( name );
        if ( validUri ( uri, "artist" ) )
            links.append ( { name, uri } );
    }
    return names.join ( ", " );
}
SpotifyItem artistProfile ( const QJsonObject& item )
{
    const auto uri = item.value ( "uri" ).toString (), name = item.value ( "name" ).toString ().trimmed ();
    if ( !validUri ( uri, "artist" ) || name.isEmpty () )
        return {};
    return { name, {}, {}, uri, coverUrl ( item ) };
}
static SpotifyItem parseItem ( QJsonObject item )
{
    if ( item.contains ( "item" ) )
        item = item.value ( "item" ).toObject ();
    else if ( item.contains ( "track" ) )
        item = item.value ( "track" ).toObject ();
    else if ( !item.contains ( "uri" ) && item.contains ( "album" ) )
        item = item.value ( "album" ).toObject ();
    const auto uri = item.value ( "uri" ).toString ();
    if ( validUri ( uri, "artist" ) )
        return artistProfile ( item );
    const bool playlist = validUri ( uri, "playlist" ), album = validUri ( uri, "album" ),
               episode = validUri ( uri, "episode" );
    if ( !playlist && !album && !episode && !validUri ( uri, "track" ) )
        return {};
    SpotifyItem t;
    t.title  = item.value ( "name" ).toString ();
    t.uri    = uri;
    t.artist = playlist ? item.value ( "owner" ).toObject ().value ( "display_name" ).toString ()
                        : artists ( item, t.artists );
    if ( episode )
        t.artist = item.value ( "show" ).toObject ().value ( "name" ).toString ();
    const auto record   = item.value ( "album" ).toObject ();
    t.album             = record.value ( "name" ).toString ();
    const auto albumUri = record.value ( "uri" ).toString ();
    if ( validUri ( albumUri, "album" ) )
        t.albumUri = albumUri;
    if ( album )
    {
        t.albumType   = item.value ( "album_type" ).toString ();
        t.releaseDate = item.value ( "release_date" ).toString ();
        t.trackCount  = item.value ( "total_tracks" ).toInt ( -1 );
    }
    else if ( playlist )
        t.trackCount = item.value ( "items" ).toObject ().value ( "total" ).toInt ( -1 );
    t.imageUrl = coverUrl ( item );
    t.duration = item.value ( "duration_ms" ).toInteger ();
    t.playable = item.value ( "is_playable" ).toBool ( true ) && !item.value ( "is_local" ).toBool ()
              && item.value ( "restrictions" ).toObject ().isEmpty ();
    return t;
}
SpotifyPage catalogPage ( const QJsonObject& response )
{
    SpotifyPage result;
    const bool  queue = response.value ( "queue" ).isArray ();
    if ( queue )
        result.current = parseItem ( response.value ( "currently_playing" ).toObject () );
    const bool playlists = response.value ( "playlists" ).isObject ();
    const auto page      = playlists                                ? response.value ( "playlists" ).toObject ()
                         : response.contains ( "tracks" )           ? response.value ( "tracks" ).toObject ()
                         : response.contains ( "albums" )           ? response.value ( "albums" ).toObject ()
                         : response.value ( "artists" ).isObject () ? response.value ( "artists" ).toObject ()
                                                                    : response;
    const auto entries   = page.value ( queue ? "queue" : "items" ).toArray ();
    const int  offset    = qMax ( 0, page.value ( "offset" ).toInt () );
    result.total         = queue ? int ( entries.size () ) : page.value ( "total" ).toInt ( -1 );
    const auto step      = page.value ( "limit" ).toInt ( int ( entries.size () ) );
    if ( !queue && step > 0 && offset <= INT_MAX - step && !page.value ( "next" ).toString ().isEmpty () )
        result.nextOffset = offset + step;
    if ( playlists && result.nextOffset > 990 )
        result.nextOffset = -1;
    // Preserve duplicates and absolute indices. Some playlist slots contain null or local items.
    for ( int i = 0; i < entries.size (); ++i )
    {
        auto t = parseItem ( entries.at ( i ).toObject () );
        if ( t.uri.isEmpty () || ( playlists && ( t.title.trimmed ().isEmpty () || !validUri ( t.uri, "playlist" ) ) ) )
            continue;
        if ( offset <= INT_MAX - i )
            t.position = offset + i;
        result.items.append ( t );
    }
    return result;
}
QList<SpotifyItem> catalog ( const QJsonObject& response )
{
    return catalogPage ( response ).items;
}
QString searchPath ( const QString& term, SpotifySearch type, int offset )
{
    const auto query = term.trimmed ();
    if ( query.isEmpty () || ( query.size () > 250 && query.toUcs4 ().size () > 250 ) || offset < 0 || offset > 990 )
        return {};
    if ( type == SpotifySearch::All )
    {
        if ( offset )
            return {};
        return QStringLiteral ( "/search?type=track,artist,album,playlist&best_match=true&limit=10&offset=0&q=" )
             + encoded ( query );
    }
    const auto key = type == SpotifySearch::Artist   ? "artist"
                   : type == SpotifySearch::Album    ? "album"
                   : type == SpotifySearch::Playlist ? "playlist"
                                                     : "track";
    return QStringLiteral ( "/search?type=%1&limit=10&offset=%2&q=" ).arg ( key ).arg ( offset ) + encoded ( query );
}
std::optional<SpotifyOverview> searchOverview ( const QJsonObject& response )
{
    // A combined search is a set of independently paginated results, not one
    // flattened list. Never mix an artist into the playable tracks section.
    SpotifyOverview result;
    bool            readable = false;
    auto            read     = [ & ] ( const QString& type )
    {
        const auto section = response.value ( type + 's' ).toObject ();
        if ( !section.value ( "items" ).isArray () )
            return SpotifyPage{};
        readable  = true;
        auto page = catalogPage ( section );
        page.items.removeIf (
            [ & ] ( const SpotifyItem& entry )
            {
                return entry.title.trimmed ().isEmpty () || !validUri ( entry.uri, type );
            }
        );
        if ( page.nextOffset > 990 )
            page.nextOffset = -1;
        return page;
    };
    result.tracks      = read ( "track" );
    result.artists     = read ( "artist" );
    result.albums      = read ( "album" );
    result.playlists   = read ( "playlist" );
    const auto matches = response.value ( "best_match" ).toObject ().value ( "items" ).toArray ();
    if ( !matches.isEmpty () )
    {
        auto item = parseItem ( matches.first ().toObject () );
        if ( !item.title.trimmed ().isEmpty ()
             && ( validUri ( item.uri, "artist" ) || validUri ( item.uri, "track" ) || validUri ( item.uri, "album" )
                  || validUri ( item.uri, "playlist" ) ) )
            result.best = std::move ( item );
    }
    if ( !readable && result.best.uri.isEmpty () )
        return std::nullopt;
    return result;
}
QString artistAlbumsPath ( const QString& uri, SpotifyReleases group, int offset )
{
    if ( !validUri ( uri, "artist" ) || offset < 0 )
        return {};
    QString path = "/artists/" + uri.section ( ':', 2 ) + "/albums?limit=10&offset=" + QString::number ( offset );
    switch ( group )
    {
    case SpotifyReleases::All:
        break;
    case SpotifyReleases::Albums:
        path += "&include_groups=album";
        break;
    case SpotifyReleases::Singles:
        path += "&include_groups=single";
        break;
    case SpotifyReleases::Compilations:
        path += "&include_groups=compilation";
        break;
    case SpotifyReleases::Features:
        path += "&include_groups=appears_on";
        break;
    }
    return path;
}
QString spotifyLink ( const QString& uri )
{
    const auto type = uri.section ( ':', 1, 1 );
    if ( type != "track" && type != "artist" && type != "album" && type != "episode" && type != "playlist" )
        return {};
    if ( !validUri ( uri, type ) )
        return {};
    return "https://open.spotify.com/" + type + "/" + uri.section ( ':', 2 );
}
std::optional<QString> sharedUri ( const QString& text )
{
    const auto input = text.trimmed ();
    // Match the original text. No redirects, decoding, authority rewriting, query data or fragment
    // can supply an API path. Spotify short links deliberately require expansion outside this app.
    static const QRegularExpression link ( QStringLiteral (
        R"(\A(?i:(?:https?://)?open\.spotify\.com)/(?:intl-[a-zA-Z]{2,3}(?:-[a-zA-Z]{2,4}){0,2}/)?)"
        R"((track|artist|album|playlist)/([A-Za-z0-9]{22})/?(?:[?#][^\s]*)?\z)"
    ) );
    const auto                      match = link.match ( input );
    if ( match.hasMatch () )
        return "spotify:" + match.captured ( 1 ) + ":" + match.captured ( 2 );
    if ( input.startsWith ( "spotify:", Qt::CaseInsensitive ) )
    {
        const auto uri = "spotify:" + input.sliced ( 8 );
        return sharedPath ( uri ).isEmpty () ? QString () : uri;
    }
    // Preserve dotted artist names and field searches. A bare host plus a path is still a link.
    static const QRegularExpression address ( QStringLiteral (
        R"((?i)(?:://|(?:^|\s)(?:spotify:|https?:|www\.|//|open\.spotify\.com|spotify\.link|(?:[\w-]+\.)+[\w-]+[:/?#])))"
    ) );
    if ( address.match ( input ).hasMatch () )
        return QString ();
    return std::nullopt;
}
QString sharedPath ( const QString& uri )
{
    const auto type = uri.section ( ':', 1, 1 );
    if ( ( type != "track" && type != "album" && type != "artist" && type != "playlist" ) || !validUri ( uri, type ) )
        return {};
    auto path = "/" + type + "s/" + uri.section ( ':', 2 );
    if ( type == "playlist" )
        path += "?fields=uri,name,owner(display_name),images(url)";
    return path;
}
SpotifyItem sharedItem ( const QString& uri, const QJsonObject& response )
{
    if ( sharedPath ( uri ).isEmpty () || response.value ( "uri" ).toString () != uri )
        return {};
    auto item  = parseItem ( response );
    item.title = item.title.trimmed ();
    if ( item.uri != uri || item.title.isEmpty () )
        return {};
    return item;
}
QString enqueuePath ( const QString& uri )
{
    if ( !validUri ( uri, "track" ) && !validUri ( uri, "episode" ) )
        return {};
    return "/me/player/queue?uri=" + encoded ( uri );
}
QString albumLibraryPath ( const QStringList& uris, bool check )
{
    if ( uris.isEmpty () || uris.size () > ( check ? 40 : 1 ) )
        return {};
    for ( const auto& uri : uris )
        if ( !validUri ( uri, "album" ) )
            return {};
    return ( check ? QStringLiteral ( "/me/library/contains?uris=" ) : QStringLiteral ( "/me/library?uris=" ) )
         + encoded ( uris.join ( ',' ) );
}
QHash<QString, bool> albumStates ( const QStringList& uris, const QJsonObject& response )
{
    const auto values = response.value ( "items" ).toArray ();
    if ( values.size () != uris.size () )
        return {};
    QHash<QString, bool> states;
    for ( int i = 0; i < uris.size (); ++i )
    {
        if ( !values.at ( i ).isBool () )
            return {};
        states.insert ( uris.at ( i ), values.at ( i ).toBool () );
    }
    return states;
}
QJsonObject playbackBody ( const QString& uri, int position )
{
    if ( validUri ( uri, "track" ) )
        return { { "uris", QJsonArray{ uri } } };
    if ( !validUri ( uri, "playlist" ) && !validUri ( uri, "album" ) )
        return {};
    QJsonObject body{ { "context_uri", uri } };
    if ( position >= 0 )
        body.insert ( "offset", QJsonObject{ { "position", position } } );
    return body;
}

QList<SpotifyDevice> devices ( const QJsonObject& response )
{
    QList<SpotifyDevice> items;
    for ( const auto& e : response.value ( "devices" ).toArray () )
    {
        auto d = e.toObject ();
        if ( d.value ( "id" ).toString ().isEmpty () || d.value ( "is_restricted" ).toBool () )
            continue;
        items.push_back (
            { d.value ( "id" ).toString (),
                d.value ( "name" ).toString (),
                d.value ( "type" ).toString (),
                d.value ( "volume_percent" ).toInt ( -1 ),
                d.value ( "is_active" ).toBool () }
        );
    }
    return items;
}

MediaTrack playback ( const QJsonObject& response )
{
    const auto item = response.value ( "item" ).toObject ();
    if ( item.isEmpty () || item.value ( "name" ).toString ().isEmpty () )
        return {};
    MediaTrack track;
    track.source   = QStringLiteral ( "Spotify Connect" );
    track.title    = item.value ( "name" ).toString ();
    const auto uri = item.value ( "uri" ).toString ();
    if ( validUri ( uri, "track" ) )
        track.uri = uri;
    track.artist       = artists ( item, track.artists );
    track.album        = item.value ( "album" ).toObject ().value ( "name" ).toString ();
    track.duration     = item.value ( "duration_ms" ).toInteger ();
    track.position     = response.value ( "progress_ms" ).toInteger ();
    track.playing      = response.value ( "is_playing" ).toBool ();
    track.available    = true;
    const auto blocked = response.value ( "actions" ).toObject ().value ( "disallows" ).toObject ();
    const bool allow   = !response.value ( "device" ).toObject ().value ( "is_restricted" ).toBool ();
    track.canSeek      = allow && track.duration > 0 && !blocked.value ( "seeking" ).toBool ();
    track.canToggle    = allow && !blocked.value ( track.playing ? "pausing" : "resuming" ).toBool ();
    track.canNext      = allow && !blocked.value ( "skipping_next" ).toBool ();
    track.canPrevious  = allow && !blocked.value ( "skipping_prev" ).toBool ();
    return track;
}
} // namespace spotify_data
