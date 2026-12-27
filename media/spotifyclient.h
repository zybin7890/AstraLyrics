#pragma once
#include "mediafollow.h"

#include <memory>
#include <QHash>
#include <QList>

enum class SpotifySearch
{
    Track,
    Album,
    Artist,
    All,
    Playlist
};
enum class SpotifyReleases
{
    All,
    Albums,
    Singles,
    Compilations,
    Features
};
class PlaylistWriter;

struct SpotifyItem
{
    QString              title, artist, album, uri, imageUrl;
    qint64               duration = 0;
    QString              albumUri;
    int                  position = -1; // Original position in a collection, including skipped entries.
    bool                 playable = true;
    QList<SpotifyArtist> artists;
    QString              releaseDate, albumType;
    int                  trackCount = -1;
};
struct SpotifyPage
{
    QList<SpotifyItem> items;
    int                nextOffset = -1, total = -1;
    SpotifyItem        current; // Populated only for the playback queue.
};
struct SpotifyOverview
{
    SpotifyItem best;
    SpotifyPage tracks, artists, albums, playlists;
    bool        empty () const
    {
        return best.uri.isEmpty () && tracks.items.isEmpty () && artists.items.isEmpty () && albums.items.isEmpty ()
            && playlists.items.isEmpty () && playlists.nextOffset < 0;
    }
};
struct SpotifyDevice
{
    QString id, name, type;
    int     volume = -1;
    bool    active = false;
};
class SpotifyClient final : public QObject
{
    Q_OBJECT
public:
    explicit SpotifyClient ( QObject* parent = nullptr );
    ~SpotifyClient () override;
    bool            connected () const;
    bool            soloistActive () const;
    void            showSettings ( QWidget* parent );
    void            launchSpotify ();
    void            loadHome ( bool refresh = false );
    void            requestCover ( const QString& url, int size = 256 );
    void            saveTrack ( const QString& uri, bool save );
    void            checkSaved ( const QString& uri );
    void            checkAlbums ( const QStringList& uris );
    void            saveAlbum ( const QString& uri, bool save );
    void            search ( const QString& query, SpotifySearch type = SpotifySearch::Track, int offset = 0 );
    void            resolveShare ( const QString& uri );
    void            artistAlbums ( const QString& uri, SpotifyReleases group, int offset = 0 );
    void            artistProfile ( const QString& uri );
    void            savedAlbums ( int offset = 0 );
    void            likedTracks ( int offset = 0 );
    void            playlists ( int offset = 0 );
    PlaylistWriter* playlistWriter ( QObject* parent );
    void            playlistTracks ( const QString& uri, int offset = 0 );
    void            albumTracks ( const QString& uri, int offset = 0 );
    void            queue ();
    void            enqueue ( const QString& uri );
    void            cancelList ();
    void            play ( const QString& uri, int position = -1 );
    void            devices ();
    void            transfer ( const QString& deviceId );
    void            setVolume ( int percent );
    void            setShuffle ( bool enable );
    void            setRepeat ( const QString& mode );
    void            setEnabled ( bool enabled );
    void            togglePlayback ();
    void            previous ();
    void            next ();
    void            seek ( qint64 milliseconds );
signals:
    void connectionChanged ( bool connected );
    void soloistChanged ( bool active );
    void queueChanged ();
    void pageReady ( const SpotifyPage& page );
    void overviewReady ( const SpotifyOverview& overview );
    void shareReady ( const SpotifyItem& item, const SpotifyPage& tracks );
    void artistReady ( const SpotifyItem& artist );
    void pageFailed ( const QString& message );
    void enqueued ( const QString& uri );
    void recentReady ( const QList<SpotifyItem>& items );
    void playlistsReady ( const QList<SpotifyItem>& items );
    void coverReady ( const QString& url, const QImage& image );
    void savedChanged ( const QString& uri, bool saved );
    void albumStatesReady ( const QHash<QString, bool>& states );
    void albumStatesFailed ( const QStringList& uris, const QString& message );
    void albumSaveFinished ( const QString& uri, bool saved, const QString& error );
    void devicesReady ( const QList<SpotifyDevice>& items );
    void updated ( const MediaTrack& track );
    void playbackOptions ( int volume, bool shuffle, const QString& repeatMode );
    void errorOccurred ( const QString& message );

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
