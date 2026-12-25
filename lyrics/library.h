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
    enum class Page { Home, Search, Playlists, Liked, Playlist, Recent };
    Library(Playback &player, QSettings &settings, Style &style, QWidget *parent);
    Page page() const { return active; }
    void go(Page page, const QString &query = {}, bool lyrics = false);
    void refresh();
    void searchSpotify(const QString &term);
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
    QPushButton *cover, *activate, *account, *next, *back;
    QPushButton *openApp,*browseRecent,*browseCollection,*reload;
    QLineEdit *search;
    QComboBox *scope;
    Sources *sources;
    QListWidget *results;
    QVector<QToolButton *> cards;
    QVector<QToolButton *> recentCards,collectionCards;
    QList<SpotifyItem> recentItems,collectionItems;
    Page active = Page::Home;
    int offset = 0;
    bool searching = false;
    QString playlist, playlistName;
    QList<SpotifyItem> songs;
    QList<LyricMatch> candidates;
    void query();
    void refreshSearch();
    void viewTracks(const QList<SpotifyItem> &items);
    void viewMatches(const QList<LyricMatch> &items,const QString &error);
    void activateRow(int row);
    void openPlaylist(const QString &uri, const QString &name);
    void viewMenu(const QPoint &pos);
    void layoutHome();
    void adjustBrowser();
    void showInfo(const QString &text);
    void receiveCover(const QString &url,const QImage &image);
    void displayShelf(bool recent, const QList<SpotifyItem> &items);
    void playItem(const SpotifyItem &item);
    void itemActions(const SpotifyItem &item,const QPoint &where);
};
} // namespace Lyrics
