#pragma once
#include "playback.h"
#include "sources.h"
#include "surface.h"

#include <lyricslookup.h>
#include <memory>
#include <playlistwriter.h>
#include <QMap>
#include <spotifyclient.h>

class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
namespace Lyrics
{
class SearchView;

class Library final : public QWidget
{
    Q_OBJECT
public:
    enum class Page
    {
        Home,
        Search,
        Playlists,
        Liked,
        Playlist,
        Recent,
        Queue,
        Album,
        Artist,
        SavedAlbums,
        Shared
    };
    Library ( Playback& player, QSettings& settings, Style& style, QWidget* parent );
    Page page () const
    {
        return active;
    }
    void        go ( Page page, const QString& query = {}, bool lyrics = false );
    void        goBack ();
    void        focusSearch ();
    void        openSearchDraft ( int index, const QLineEdit& from );
    bool        focusPlaylistSearch ();
    bool        clearPlaylistSearch ();
    void        refresh ();
    QWidget*    homeLyrics ( bool sidebar );
    void        searchSpotify ( const QString& term );
    void        editPlaylist ( const SpotifyItem& item = {} );
    void        openArtists ( const QList<SpotifyArtist>& artists, const QString& fallback, const QPoint& where );
    void        openPinned ( int index );
    void        removePin ( int index );
    QStringList pins () const;
signals:
    void showSong ( bool immersive );
    void importRequested ();
    void searchRequested ();
    void pinsChanged ();
    void notice ( const QString& message );
    void requestSettings ();
    void sampleRequested ( bool startClock );
    void floatingRequested ( int mode );
    void pageChanged ();
    void sidebarRequested ();

protected:
    void resizeEvent ( QResizeEvent* ) override;
    void paintEvent ( QPaintEvent* ) override;

private:
    Playback&             play;
    QSettings&            prefs;
    Style&                look;
    SpotifyClient*        service;
    LyricsLookup          lookup;
    QStackedWidget*       stack;
    QWidget *             welcome, *browser, *lyricHost, *topRule, *bottomRule;
    QLabel*               homeTitle;
    QLabel *              recentHeader, *collectionHeader;
    QLabel *              heading, *status, *songTitle, *songArtist;
    QLabel*               collectionArt;
    QIcon                 collectionImage;
    QPushButton *         cover, *activate, *account, *next, *back;
    QPushButton *         importLyrics, *findLyrics, *browseRecent, *browseCollection, *reload;
    QPushButton *         playAll, *reloadList, *addToQueue, *showAlbum, *showArtist, *openResult, *external;
    QWidget*              filters;
    QList<QPushButton*>   groups;
    SpotifyReleases       group = SpotifyReleases::All;
    QLineEdit*            search;
    QComboBox*            scope;
    Sources*              sources;
    QListWidget*          results;
    QVector<QPushButton*> lyricTools;
    bool                  embedded   = false;
    qint64                artworkKey = -1;
    QVector<QToolButton*> recentCards, collectionCards;
    QList<SpotifyItem>    recentItems, collectionItems;
    Page                  active    = Page::Home;
    int                   offset    = 0;
    bool                  searching = false, linked = false;
    SpotifyItem           collection;
    SpotifyPage           listing;
    struct Playlist
    {
        QMap<int, SpotifyPage> pages;
        QString                term, error;
        int                    row = -1, scroll = 0;
        int                    focusPosition = -1, focusScroll = 0;
        int                    nextMissing () const;
        int                    loaded () const;
        bool                   filtering () const
        {
            return !term.isEmpty ();
        }
    } playlist;
    struct SearchSession
    {
        struct Position
        {
            int     offset = 0, row = 0, scroll = 0;
            QString key;
        };
        QString                term;
        SpotifyOverview        overview;
        quint64                revision = 0;
        QMap<int, SpotifyPage> pages;
        QHash<int, Position>   positions;
    };
    struct Location
    {
        Page                           page;
        int                            scope, offset, row, scroll;
        QString                        term;
        SpotifyItem                    collection;
        SpotifyPage                    listing;
        bool                           pending;
        SpotifyReleases                group;
        Playlist                       playlist;
        std::shared_ptr<SearchSession> music;
    };
    std::shared_ptr<SearchSession> music;
    std::unique_ptr<Location>      lastSearch;
    SearchView*                    overview      = nullptr;
    QWidget*                       searchTabs    = nullptr;
    QWidget*                       searchWelcome = nullptr;
    QLabel*                        searchBrand   = nullptr;
    QList<QPushButton*>            searchChoices;
    int                            currentScope = 0, waitingScope = -1, waitingOffset = 0;
    quint64                        searchRevision  = 0;
    bool                           showingOverview = false;
    QString                        searchHint;
    void                           setupSearch ();
    void                           layoutSearch ();
    void                           switchScope ( int mode );
    void                           rememberSearch ();
    void                           receiveOverview ( const SpotifyOverview& result );
    bool                           restoreSearch ( bool focus );
    void                           focusResults ();
    QHBoxLayout *                  collectionActions, *resultActions;
    QLineEdit*                     playlistSearch = nullptr;
    QPushButton*                   retryScan      = nullptr;
    QLabel*                        matchCount     = nullptr;
    QWidget*                       findBar        = nullptr;
    QTimer                         scanDelay;
    int                            scanOffset = -1;
    int                            resumeRow = -1, resumeScroll = 0;
    enum class AlbumState
    {
        Unknown,
        Checking,
        Absent,
        Saved,
        Adding,
        Removing,
        Retry
    };
    QHash<QString, AlbumState>  albumStates;
    QHash<QString, SpotifyItem> pendingAlbums;
    QPushButton *               saveCollection = nullptr, *saveSelection = nullptr;
    QPushButton *               newPlaylist = nullptr, *addPlaylist = nullptr;
    QPushButton *               editDetails = nullptr, *moveTrack = nullptr;
    void                        updatePlaylistActions ( const SpotifyItem& song );
    using ItemAction = PlaylistWriter::ItemAction;
    void managePlaylist (
        SpotifyItem target,
        SpotifyItem song   = {},
        int         step   = 0,
        ItemAction  action = ItemAction::Move
    );
    void renamePlaylist ( const SpotifyItem& target );
    struct AlbumAction
    {
        QString icon, label, hint;
        bool    enabled;
    };
    AlbumAction       albumAction ( const QString& uri ) const;
    void              updateAlbumButtons ();
    void              ensureAlbumControls ();
    void              checkAlbums ( const QList<SpotifyItem>& albums, bool force = false );
    void              toggleAlbum ( const SpotifyItem& album );
    void              finishAlbumSave ( const QString& uri, bool saved, const QString& error );
    void              markAlbums ();
    void              setupPlaylistSearch ();
    void              filterPlaylist ( const QString& text );
    void              renderFilter ( int newPage = -1 );
    void              scanNext ();
    void              stopScan ();
    void              restoreRow ( int row, int scroll );
    QList<Location>   history;
    QTimer            queueRefresh;
    QTimer            coverDelay;
    QSet<QString>     requestedCovers;
    QList<LyricMatch> candidates;
    void              query ( bool refresh = false );
    void              refreshSearch ();
    bool              openShare ( const QString& term );
    void              receiveShare ( const SpotifyItem& item, const SpotifyPage& tracks );
    void              navigate (
        Page               page,
        const QString&     term,
        int                mode,
        const SpotifyItem& target    = {},
        const Location*    restore   = nullptr,
        const SpotifyPage* fromShare = nullptr
    );
    void    viewTracks ( const SpotifyPage& page );
    void    renderTracks ( int first = 0 );
    void    refreshSelection ();
    QString releaseSummary ( bool compact ) const;
    void    updateHeader ();
    void    playContext ( const SpotifyItem& item, int position = -1 );
    void    openAlbum ( const SpotifyItem& song );
    void    enqueue ( const SpotifyItem& song );
    void    viewMatches ( const QList<LyricMatch>& items, const QString& error );
    void    activateRow ( int row );
    void    viewMenu ( const QPoint& pos );
    void    layoutHome ();
    void    adjustBrowser ();
    void    showInfo ( const QString& text );
    void    receiveCover ( const QString& url, const QImage& image );
    void    loadCovers ();
    void    displayShelf ( bool recent, const QList<SpotifyItem>& items );
    void    playItem ( const SpotifyItem& item );
    void    itemActions ( const SpotifyItem& item, const QPoint& where );
};
} // namespace Lyrics
