#pragma once
#include "canvas.h"
#include "floating.h"
#include "library.h"

#include <array>
#include <memory>
#include <QShortcut>
#include <QSystemTrayIcon>
#include <QVariantAnimation>

class QDialog;
class QLineEdit;
class QMenu;
class QLabel;
class QShowEvent;

namespace Lyrics
{
class Window final : public QWidget
{
    Q_OBJECT
public:
    explicit Window ( const QString& settingsPath );
    ~Window () override;
    void      begin ( const QStringList& files, bool demo = false );
    Playback& transport ()
    {
        return play;
    }
    void showSong ( bool immersive );
    void showHome ();
    void openFiles ( const QStringList& files );
    void toggleFloating ( int mode );
    void showFloating ( int mode );

protected:
    void paintEvent ( QPaintEvent* ) override;
    void resizeEvent ( QResizeEvent* ) override;
    void closeEvent ( QCloseEvent* ) override;
    void changeEvent ( QEvent* ) override;
    void showEvent ( QShowEvent* ) override;
    void mousePressEvent ( QMouseEvent* ) override;
    void mouseDoubleClickEvent ( QMouseEvent* ) override;
    void mouseMoveEvent ( QMouseEvent* ) override;
    void contextMenuEvent ( QContextMenuEvent* ) override;
    void dragEnterEvent ( QDragEnterEvent* ) override;
    void dropEvent ( QDropEvent* ) override;
    bool eventFilter ( QObject* object, QEvent* e ) override;
    bool nativeEvent ( const QByteArray& type, void* message, qintptr* result ) override;

private:
    enum class View
    {
        Home,
        Spotify,
        Apple
    };
    QSettings                                prefs;
    Style                                    look;
    Playback                                 play;
    SpotifyClient*                           service;
    LyricsLookup                             online;
    QTimer                                   lookupDelay;
    QString                                  requestedSong;
    View                                     view         = View::Home;
    View                                     previousSong = View::Spotify;
    Canvas*                                  canvas;
    Library*                                 library;
    QPushButton*                             restoreScroll;
    std::array<std::unique_ptr<Floating>, 3> floating;
    Atmosphere                               sky;
    QImage                                   album, coverLayer;
    QRect                                    coverBounds;
    QTimer                                   frames, fadeInfo, idle;
    QVariantAnimation                        stripFade;
    QList<Tool*>                             stripTools;
    qreal                                    stripOpacity = 1.;
    bool                                     nearStrip    = false;
    QElapsedTimer                            elapsed;
    double                                   phase  = 0.;
    int                                      volume = -1, priorVolume = 55;
    bool                                     shuffle = false, hideTools = false, wasMaximized = false;
    bool                                     holdingHome = false, startPending = false;
    bool                                     showSidebar = false, saved = false, savedKnown = false;
    QString                                  currentUri;
    QLineEdit*                               globalSearch;
    QString                                  repeat = "off";
    QTimer                                   changeVolume;
    QRect                                    artRect, trackRect, artistRect, frameBar, sidebar, stripRect, footer;
    QRect                                    elapsedRect, totalRect, lyricsPanel;
    QSystemTrayIcon*                         tray     = nullptr;
    QMenu*                                   trayMenu = nullptr;
    QList<Tool*>                             controls;
    QList<QShortcut*>                        shortcuts;
    QList<int>                               registered;
    std::array<Tool*, 4>                     navigation;
    QList<Tool*>                             pins;
    Tool *                                   menuTool, *minimize, *maximize, *closeTool, *account, *back, *home;
    Tool *recent, *savedAlbums, *nowTool, *queueTool, *libraryToggle, *hidePanel, *expandPanel, *heart;
    Tool *prev, *toggle, *next, *mixTool, *repeatTool, *mute, *connectTool;
    Tool *caption, *apple, *fullscreen, *dots, *desktop, *island, *translate, *offset, *edit, *customize, *import,
        *share;
    TrackBar *seek, *loudness;
    QLabel*   toast      = nullptr;
    QMenu*    deviceMenu = nullptr;

    void      setupControls ();
    void      toggleSidebar ();
    void      focusSearch ();
    void      showQueue ();
    void      navigateBack ();
    void      setupShortcuts ();
    void      configureGlobalKeys ();
    void      runCommand ( int command );
    void      prepareTray ();
    void      afterFirstPaint ();
    Floating* ensureFloating ( int index );
    void      restore ();
    void      refreshPins ();
    void      layoutUi ();
    void      fadeStrip ( bool show );
    void      setStripOpacity ( qreal opacity );
    void      refresh ();
    void      refreshCover ();
    void      applyLook ();
    void      tick ();
    void      animate ();
    void      scheduleLookup ();
    void      updateOnline ( const QList<LyricMatch>& items, const QString& error );
    void      searchLyrics ();
    void      enterFullscreen ();
    void      toggleMaximized ();
    void      resetWindows ();
    void      toastText ( const QString& message );
    void      noticeOffset ();
    void      setLyricSize ( int delta );
    void      showProfile ();
    void      showMenu ( QPoint position, int selected = -1, bool context = false );
    void      showDevices ();
    void      showTiming ( int selected = -1 );
    void      showPreferences ( int tab = 0 );
    void      showEditor ( int selected = -1 );
    void      showFind ();
    void      showTrackInfo ();
    void      showShare ( int selected = -1 );
    void      chooseLyrics ( int mode = 0 );
    void      saveLyrics ();
    void      openSample ( bool immersive = true, bool startClock = false );
    void      resetMediaVolume ();
    void      updateTray ();
    void      clearHotkeys ();
};
} // namespace Lyrics
