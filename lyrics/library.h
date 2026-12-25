#pragma once
#include "playback.h"
#include "sources.h"
#include "surface.h"
#include <spotifyclient.h>
#include <lyricslookup.h>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
namespace Lyrics {

class Library final : public QWidget {
    Q_OBJECT
public:
    enum class Page { Home, Search, Playlists, Liked, Playlist, Recent, Queue, Album, Artist, SavedAlbums };
    Library(Playback &player, QSettings &settings, Style &style, QWidget *parent);
    Page page() const { return active; }
    void go(Page page, const QString &query = {}, bool lyrics = false);
    void goBack();
    void focusSearch();
    void refresh();
    void searchSpotify(const QString &term);
    void openArtists(const QList<SpotifyArtist> &artists,const QString &fallback,const QPoint &where);
    void openPinned(int index);
    void removePin(int index);
    QStringList pins() const;
signals:
    void showSong(bool immersive);
    void importRequested();
    void pinsChanged();
    void notice(const QString &message);
    void requestSettings();
    void sampleRequested();
    void floatingRequested(int mode);
    void pageChanged();
    void sidebarRequested();
protected:
    void resizeEvent(QResizeEvent *) override;
    void paintEvent(QPaintEvent *) override;
private:
    Playback &play;
    QSettings &prefs;
    Style &look;
    SpotifyClient *service;
    LyricsLookup lookup;
    QStackedWidget *stack;
    QWidget *welcome, *browser, *banner;
    QLabel *quickHeader, *welcomeHint;
    QLabel *recentHeader,*collectionHeader;
    QLabel *greeting, *heading, *status, *heroTitle,*heroArtist,*heroLabel;
    QLabel *collectionArt;
    QIcon collectionImage;
    QPushButton *cover, *activate, *account, *next, *back;
    QPushButton *openApp,*browseRecent,*browseCollection,*reload;
    QPushButton *playAll,*reloadList,*addToQueue,*showAlbum,*showArtist,*openResult,*external;
    QWidget *filters;
    QList<QPushButton *> groups;
    SpotifyReleases group=SpotifyReleases::All;
    QLineEdit *search;
    QComboBox *scope;
    Sources *sources;
    QListWidget *results;
    QVector<QToolButton *> cards;
    QVector<QToolButton *> recentCards,collectionCards;
    QList<SpotifyItem> recentItems,collectionItems;
    Page active = Page::Home;
    int offset = 0;
    bool searching = false, linked = false;
    SpotifyItem collection;
    SpotifyPage listing;
    struct Location {
        Page page;
        int scope,offset,row,scroll;
        QString term;
        SpotifyItem collection;
        SpotifyPage listing;
        bool pending;
        SpotifyReleases group;
    };
    QList<Location> history;
    QTimer queueRefresh;
    QTimer coverDelay;
    QSet<QString> requestedCovers;
    QList<LyricMatch> candidates;
    void query();
    void refreshSearch();
    void navigate(Page page, const QString &term, int mode, const SpotifyItem &target={}, const Location *restore=nullptr);
    void viewTracks(const SpotifyPage &page);
    void refreshSelection();
    void updateHeader();
    void playContext(const SpotifyItem &item,int position=-1);
    void openAlbum(const SpotifyItem &song);
    void enqueue(const SpotifyItem &song);
    void viewMatches(const QList<LyricMatch> &items,const QString &error);
    void activateRow(int row);
    void viewMenu(const QPoint &pos);
    void layoutHome();
    void adjustBrowser();
    void showInfo(const QString &text);
    void receiveCover(const QString &url,const QImage &image);
    void loadCovers();
    void displayShelf(bool recent, const QList<SpotifyItem> &items);
    void playItem(const SpotifyItem &item);
    void itemActions(const SpotifyItem &item,const QPoint &where);
};
} // namespace Lyrics
