#include "window.h"

#include <algorithm>
#include <QAbstractItemView>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSignalBlocker>
#include <QUrl>
#include <QWindow>
#include <spotifydata.h>
#ifdef Q_OS_WIN
// clang-format off
#  include <windows.h>
#  include <dwmapi.h>
// clang-format on
#endif

namespace Lyrics
{
namespace
{
QString matchKey ( const QString& s )
{
    static const QRegularExpression marks ( QStringLiteral ( R"([\s\p{P}\p{Z}])" ) );
    return s.normalized ( QString::NormalizationForm_KC ).toCaseFolded ().remove ( marks );
}
const QStringList defaultKeys{ "Alt+Shift+W", "Alt+Shift+D", "Ctrl+Shift+R", "Alt+Shift+T" };
#ifdef Q_OS_WIN
// A parentless, non-modal QWidget still owns a taskbar window. On Qt 6.9
// this avoids the synchronous D3D9 adapter scan for Qt::Window.
constexpr auto mainWindowType = Qt::Dialog;
#else
constexpr auto mainWindowType = Qt::Window;
#endif
} // namespace

Window::Window ( const QString& path )
    : QWidget (
          nullptr,
          mainWindowType | Qt::FramelessWindowHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint
              | Qt::WindowCloseButtonHint
      )
    , prefs ( path, QSettings::IniFormat )
    , look ( Style::read ( prefs ) )
    , play ( prefs )
    , service ( play.connection ().spotify () )
    , online ( this )
{
    setWindowTitle ( "Astra Lyrics" );
    showSidebar = prefs.value ( "mode/sidebar", false ).toBool ();
    setObjectName ( "AstraLyrics" );
    setMinimumSize ( 390, 460 );
    setAcceptDrops ( true );
    setMouseTracking ( true );
    setAttribute ( Qt::WA_OpaquePaintEvent );
    resize ( 1150, 754 );
    if ( prefs.contains ( "geometry" ) )
        restoreGeometry ( prefs.value ( "geometry" ).toByteArray () );
    else
    {
        auto available = screen ()->availableGeometry ();
        resize ( qMin ( width (), available.width () - 34 ), qMin ( height (), available.height () - 52 ) );
        move ( available.center () - rect ().center () );
    }
    library       = new Library ( play, prefs, look, this );
    canvas        = new Canvas ( play, look, this );
    restoreScroll = new QPushButton ( actionIcon ( "audio-lines" ), QStringLiteral ( "回到当前行" ), this );
    restoreScroll->setObjectName ( "returnToSong" );
    restoreScroll->setCursor ( Qt::PointingHandCursor );
    restoreScroll->hide ();
    connect ( restoreScroll, &QPushButton::clicked, canvas, &Canvas::returnToSong );
    connect (
        canvas,
        &Canvas::browseChanged,
        this,
        [ this ] ( bool browsing )
        {
            restoreScroll->setVisible ( canvas->isVisible () && browsing && play.document ().timed );
        }
    );
    connect ( canvas, &Canvas::resizeLyrics, this, &Window::setLyricSize );
    connect (
        canvas,
        &Canvas::menuRequested,
        this,
        [ this ] ( int i, const QPoint& pt )
        {
            showMenu ( pt, i, true );
        }
    );
    connect (
        canvas,
        &Canvas::importRequested,
        this,
        [ this ]
        {
            chooseLyrics ();
        }
    );
    connect ( canvas, &Canvas::searchRequested, this, &Window::searchLyrics );
    connect (
        canvas,
        &Canvas::sampleRequested,
        this,
        [ this ]
        {
            openSample ( view != View::Spotify, true );
        }
    );
    connect (
        canvas,
        &Canvas::accountRequested,
        this,
        [ this ]
        {
            play.connection ().showSpotifySettings ( this );
        }
    );
    connect ( library, &Library::sidebarRequested, this, &Window::toggleSidebar );
    connect ( library, &Library::searchRequested, this, &Window::searchLyrics );
    connect ( library, &Library::showSong, this, &Window::showSong );
    connect (
        library,
        &Library::importRequested,
        this,
        [ this ]
        {
            chooseLyrics ();
        }
    );
    connect ( library, &Library::notice, this, &Window::toastText );
    connect (
        library,
        &Library::sampleRequested,
        this,
        [ this ] ( bool startClock )
        {
            openSample ( true, startClock );
        }
    );
    connect (
        library,
        &Library::requestSettings,
        this,
        [ this ]
        {
            showPreferences ( 2 );
        }
    );
    connect ( library, &Library::floatingRequested, this, &Window::toggleFloating );
    connect ( library, &Library::pinsChanged, this, &Window::refreshPins );
    connect (
        library,
        &Library::pageChanged,
        this,
        [ this ]
        {
            // Alt+number transfers the draft into the search page. On opening a
            // pasted link, discard the toolbar copy and its tracking parameters too.
            if ( library->page () == Library::Page::Shared && !globalSearch->text ().isEmpty ()
                 && spotify_data::sharedUri ( globalSearch->text () ) )
                globalSearch->setText ( {} );
            if ( view == View::Home )
                refresh ();
        }
    );
    setupControls ();
    setupShortcuts ();
    toast = new QLabel ( this );
    toast->setObjectName ( "timingNotice" );
    toast->setTextFormat ( Qt::PlainText );
    toast->setAlignment ( Qt::AlignCenter );
    toast->setAttribute ( Qt::WA_TransparentForMouseEvents );
    toast->setFont ( textFont ( 14, QFont::Medium ) );
    toast->setStyleSheet (
        "color:#f4f7f4; background:rgba(12,17,19,235); border:1px solid rgba(255,255,255,44); border-radius:10px; "
        "padding:10px 18px;"
    );
    toast->hide ();
    refreshPins ();
    fadeInfo.setSingleShot ( true );
    connect ( &fadeInfo, &QTimer::timeout, toast, &QWidget::hide );
    idle.setSingleShot ( true );
    idle.setInterval ( 2800 );
    stripFade.setEasingCurve ( QEasingCurve::InOutSine );
    stripFade.setStartValue ( 0. );
    stripFade.setEndValue ( 1. );
    stripFade.setDuration ( 200 );
    connect (
        &stripFade,
        &QVariantAnimation::valueChanged,
        this,
        [ this ] ( const QVariant& v )
        {
            setStripOpacity ( v.toReal () );
        }
    );
    connect (
        &idle,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( view != View::Apple )
                return;
            if ( nearStrip || QApplication::activePopupWidget () || QApplication::activeModalWidget ()
                 || std::any_of (
                     stripTools.cbegin (),
                     stripTools.cend (),
                     [ this ] ( auto* b )
                     {
                         return b == focusWidget () || b->isDown ();
                     }
                 ) )
            {
                idle.start ();
                return;
            }
            if ( play.playing () && !stripRect.isEmpty () )
                fadeStrip ( false );
            if ( isFullScreen () && !hideTools )
            {
                hideTools = true;
                layoutUi ();
            }
        }
    );
    connect ( &play, &Playback::changed, this, &Window::refresh );
    connect ( &play, &Playback::notice, this, &Window::toastText );
    connect ( &play, &Playback::positionReset, this, &Window::tick );
    connect (
        &play,
        &Playback::lyricsChanged,
        this,
        [ this ]
        {
            if ( !play.document ().lines.isEmpty () )
            {
                online.cancel ();
                lookupDelay.stop ();
                requestedSong.clear ();
            }
            refresh ();
        }
    );
    connect ( &play, &Playback::coverChanged, this, &Window::refreshCover );
    connect (
        &play,
        &Playback::trackChanged,
        this,
        [ this ]
        {
            if ( play.track ().available )
            {
                if ( view == View::Home && !holdingHome && library->page () == Library::Page::Home )
                {
                    if ( width () < 965 || prefs.value ( "mode/immersive", false ).toBool () )
                        showSong ( prefs.value ( "mode/immersive", false ).toBool () );
                    else
                        refresh ();
                }
            }
            else if ( view != View::Home || library->page () == Library::Page::Home )
            {
                holdingHome = false;
                showHome ();
            }
            scheduleLookup ();
        }
    );
    lookupDelay.setInterval ( 650 );
    online.setObjectName ( "automaticLookup" );
    lookupDelay.setSingleShot ( true );
    connect (
        &lookupDelay,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( play.identity () != requestedSong || !play.document ().lines.isEmpty ()
                 || play.mode () != Playback::Mode::Follow || !play.track ().available )
                return;
            const auto sources = Sources::read ( prefs, true );
            if ( !sources.isEmpty () )
                online.search ( play.title (), play.artist (), play.duration (), sources );
        }
    );
    connect ( &online, &LyricsLookup::finished, this, &Window::updateOnline );
    connect (
        service,
        &SpotifyClient::playbackOptions,
        this,
        [ this ] ( int v, bool s, const QString& r )
        {
            if ( !changeVolume.isActive () && !loudness->isSliderDown () )
                volume = v;
            shuffle = s;
            repeat  = r;
            refresh ();
        }
    );
    connect (
        service,
        &SpotifyClient::savedChanged,
        this,
        [ this ] ( const QString& uri, bool state )
        {
            const bool acknowledgment = uri != currentUri || savedKnown;
            if ( currentUri == uri )
            {
                savedKnown = true;
                saved      = state;
                refresh ();
            }
            if ( acknowledgment )
                toastText (
                    state ? QStringLiteral ( "已保存到已点赞的歌曲" ) : QStringLiteral ( "已从已点赞的歌曲移除" )
                );
        }
    );
    connect (
        service,
        &SpotifyClient::connectionChanged,
        this,
        [ this ] ( bool connected )
        {
            if ( !connected && !service->soloistActive () )
            {
                volume  = -1;
                shuffle = false;
                repeat  = "off";
            }
            if ( connected && play.mode () != Playback::Mode::Follow )
                play.setFollow ( true );
            refresh ();
        }
    );
    connect (
        service,
        &SpotifyClient::soloistChanged,
        this,
        [ this ] ( bool )
        {
            changeVolume.stop ();
            volume  = -1;
            shuffle = false;
            repeat  = "off";
            refresh ();
        }
    );
    connect ( service, &SpotifyClient::errorOccurred, this, &Window::toastText );
    connect (
        service,
        &SpotifyClient::devicesReady,
        this,
        [ this ] ( const QList<SpotifyDevice>& devices )
        {
            if ( !deviceMenu || !deviceMenu->isVisible () )
                return;
            deviceMenu->clear ();
            if ( devices.isEmpty () )
                deviceMenu->addAction ( QStringLiteral ( "没有在线设备" ) )->setEnabled ( false );
            for ( const auto& device : devices )
            {
                QString label = device.name + "   ·   " + device.type;
                if ( device.active )
                    label += QStringLiteral ( "   ·   当前" );
                auto* item = deviceMenu->addAction (
                    actionIcon ( device.active ? "check" : "laptop" ),
                    label,
                    this,
                    [ this, id = device.id ]
                    {
                        service->transfer ( id );
                    }
                );
                item->setEnabled ( !device.id.isEmpty () && !device.active );
            }
        }
    );
    frames.setInterval ( qBound ( 8, qRound ( 1000. / qMax ( 60., screen ()->refreshRate () ) ), 17 ) );
    frames.setTimerType ( Qt::PreciseTimer );
    connect ( &frames, &QTimer::timeout, this, &Window::animate );
    elapsed.start ();
    qApp->installEventFilter ( this );
    refreshCover ();
    refresh ();
}

Window::~Window ()
{
    qApp->removeEventFilter ( this );
    clearHotkeys ();
    if ( tray )
        tray->hide ();
    play.stop ();
}

void Window::begin ( const QStringList& files, bool demo )
{
    previousSong = prefs.value ( "mode/immersive", false ).toBool () ? View::Apple : View::Spotify;
    startPending = true;
    if ( demo )
        openSample ();
    else if ( !files.isEmpty () )
        openFiles ( files );
    show ();
}

void Window::afterFirstPaint ()
{
    prepareTray ();
    configureGlobalKeys ();
    if ( play.mode () == Playback::Mode::Follow )
    {
        static const QStringList modes = { "desktop", "island", "dock" };
        for ( int i = 0; i < 3; ++i )
            if ( prefs.value ( "float/" + modes.at ( i ) + "/startup", false ).toBool () )
                showFloating ( i );
        play.setFollow ( true );
        service->loadHome ();
    }
}

Floating* Window::ensureFloating ( int i )
{
    if ( floating[ i ] )
        return floating[ i ].get ();
    floating[ i ] = std::make_unique<Floating> ( Floating::Kind ( i ), play, prefs, look, this );
    auto* f       = floating[ i ].get ();
    connect ( f, &Floating::restoreRequested, this, &Window::restore );
    connect (
        f,
        &Floating::configureRequested,
        this,
        [ this ]
        {
            restore ();
            showPreferences ( 1 );
        }
    );
    connect (
        f,
        &Floating::closed,
        this,
        [ this ]
        {
            QTimer::singleShot ( 0, this, &Window::refresh );
        }
    );
    connect ( f, &Floating::message, this, &Window::toastText );
    connect (
        f,
        &Floating::styleChanged,
        this,
        [ this ]
        {
            look.save ( prefs );
        }
    );
    return f;
}

void Window::openSample ( bool immersive, bool startClock )
{
    online.cancel ();
    lookupDelay.stop ();
    play.sample ();
    showSong ( immersive );
    if ( startClock && play.mode () == Playback::Mode::Sample && !play.playing () )
        play.toggle ();
}

void Window::openFiles ( const QStringList& files )
{
    play.openFiles ( files );
    if ( !play.document ().lines.isEmpty () )
        showSong ( previousSong == View::Apple );
    else if ( play.mode () == Playback::Mode::Follow && !play.connection ().isEnabled () )
        play.setFollow ( true );
}

void Window::setupControls ()
{
    auto tool = [ this ] (
                    const QString& id,
                    const QString& glyph,
                    const QString& caption,
                    const QString& hint,
                    auto           slot,
                    int            px = 19
                )
    {
        auto* button = new Tool ( this, glyph, caption, hint, px );
        button->setObjectName ( id );
        connect ( button, &QAbstractButton::clicked, this, slot );
        controls << button;
        return button;
    };
    globalSearch = new QLineEdit ( this );
    globalSearch->setObjectName ( "globalSearch" );
    globalSearch->setAccessibleName ( QStringLiteral ( "全局搜索 Spotify" ) );
    enableSearchClear ( globalSearch );
    globalSearch->setFont ( textFont ( 14, QFont::Medium ) );
    globalSearch->setPlaceholderText ( QStringLiteral ( "搜索音乐或粘贴 Spotify 链接" ) );
    globalSearch->setToolTip (
        QStringLiteral ( "Ctrl+K 搜索音乐或粘贴 Spotify 链接\nAlt+1 至 Alt+6 选择分类，回车搜索" )
    );
    auto* searchAction = globalSearch->addAction ( actionIcon ( "search" ), QLineEdit::LeadingPosition );
    connect ( searchAction, &QAction::triggered, this, &Window::focusSearch );
    globalSearch->setStyleSheet (
        "QLineEdit { color:#fff; background:#202020; border:1px solid #202020; border-radius:18px; padding:2px "
        "9px; } QLineEdit:hover { background:#282a2b; border-color:#525555; } QLineEdit:focus { border-color:#82bda9; }"
    );
    connect (
        globalSearch,
        &QLineEdit::returnPressed,
        this,
        [ this ]
        {
            const auto query = globalSearch->text ().trimmed ();
            if ( view != View::Home )
                showHome ();
            holdingHome = true;
            library->searchSpotify ( query );
            if ( library->page () == Library::Page::Shared )
                globalSearch->setText ( {} );
        }
    );
    menuTool = tool (
        "menu",
        "ellipsis",
        {},
        QStringLiteral ( "主菜单" ),
        [ this ]
        {
            showMenu ( menuTool->mapToGlobal ( QPoint{ 0, menuTool->height () } ) );
        },
        23
    );
    closeTool = tool (
        "close",
        "x",
        {},
        QStringLiteral ( "关闭" ),
        [ this ]
        {
            close ();
        },
        16
    );
    closeTool->danger = true;
    maximize          = tool (
        "maximize",
        "square",
        {},
        QStringLiteral ( "最大化或还原" ),
        [ this ]
        {
            toggleMaximized ();
        },
        14
    );
    minimize = tool (
        "minimize",
        "minus",
        {},
        QStringLiteral ( "最小化" ),
        [ this ]
        {
            showMinimized ();
        },
        16
    );
    back = tool (
        "back",
        "chevron-left",
        {},
        QStringLiteral ( "返回\tAlt+←" ),
        [ this ]
        {
            navigateBack ();
        },
        22
    );
    home = tool (
        "home",
        "house",
        {},
        QStringLiteral ( "主页" ),
        [ this ]
        {
            showHome ();
        },
        19
    );
    account = tool (
        "account",
        "headphones",
        QStringLiteral ( "连接 Spotify" ),
        QStringLiteral ( "Spotify 账户与设置" ),
        [ this ]
        {
            if ( service->connected () )
                showProfile ();
            else
                play.connection ().showSpotifySettings ( this );
        },
        16
    );
    recent = tool (
        "recent",
        "clock-3",
        QStringLiteral ( "最近播放" ),
        QStringLiteral ( "最近播放" ),
        [ this ]
        {
            if ( view != View::Home )
                showHome ();
            holdingHome = true;
            library->go ( Library::Page::Recent );
        },
        20
    );
    recent->setCheckable ( true );
    recent->leftAlign = true;
    recent->setFont ( textFont ( 14, QFont::Medium ) );
    savedAlbums = tool (
        "savedAlbums",
        "disc-3",
        QStringLiteral ( "收藏的专辑" ),
        QStringLiteral ( "收藏的专辑" ),
        [ this ]
        {
            if ( view != View::Home )
                showHome ();
            holdingHome = true;
            library->go ( Library::Page::SavedAlbums );
        },
        20
    );
    savedAlbums->setCheckable ( true );
    savedAlbums->leftAlign = true;
    savedAlbums->setFont ( recent->font () );
    libraryToggle = tool (
        "railToggle",
        "books",
        {},
        QStringLiteral ( "展开或收起音乐库" ),
        [ this ]
        {
            prefs.setValue ( "mode/compactRail", !prefs.value ( "mode/compactRail", false ).toBool () );
            layoutUi ();
        },
        21
    );
    nowTool = tool (
        "nowPanel",
        "picture-in-picture-2",
        {},
        QStringLiteral ( "正在播放与同步歌词\tCtrl+4" ),
        [ this ]
        {
            toggleSidebar ();
        },
        19
    );
    queueTool = tool (
        "queue",
        "list-ordered",
        {},
        QStringLiteral ( "播放队列\tCtrl+J" ),
        [ this ]
        {
            showQueue ();
        },
        19
    );
    hidePanel = tool (
        "closePanel",
        "x",
        {},
        QStringLiteral ( "收起正在播放" ),
        [ this ]
        {
            toggleSidebar ();
        },
        17
    );
    expandPanel = tool (
        "expandPanel",
        "expand",
        {},
        QStringLiteral ( "展开歌词" ),
        [ this ]
        {
            showSong ( false );
        },
        16
    );
    heart = tool (
        "saveTrack",
        "heart",
        {},
        QStringLiteral ( "添加到已点赞的歌曲" ),
        [ this ]
        {
            if ( !currentUri.isEmpty () )
                service->saveTrack ( currentUri, !saved );
        },
        19
    );
    for ( auto* button : { nowTool, queueTool, heart } )
    {
        button->green = true;
        button->setCheckable ( true );
    }
    const QStringList icons  = { "house", "search", "list-music", "heart" };
    const QStringList labels = {
        QStringLiteral ( "主页" ),
        QStringLiteral ( "搜索" ),
        QStringLiteral ( "歌单" ),
        QStringLiteral ( "已点赞的歌曲" )
    };
    for ( int i = 0; i < 4; ++i )
    {
        navigation[ i ] = tool (
            "nav" + QString::number ( i ),
            icons[ i ],
            labels[ i ],
            labels[ i ],
            [ this, i ]
            {
                holdingHome = true;
                if ( view != View::Home )
                    showHome ();
                library->go ( Library::Page ( i ) );
            },
            21
        );
        navigation[ i ]->leftAlign = true;
        navigation[ i ]->setFont ( recent->font () );
        navigation[ i ]->setCheckable ( true );
    }
    prev = tool (
        "previous",
        "skip-back",
        {},
        QStringLiteral ( "上一首" ),
        [ this ]
        {
            play.step ( -1 );
        },
        24
    );
    toggle = tool (
        "play",
        "play",
        {},
        QStringLiteral ( "播放或暂停\t空格" ),
        [ this ]
        {
            play.toggle ();
        },
        23
    );
    toggle->primary = true;
    next            = tool (
        "next",
        "skip-forward",
        {},
        QStringLiteral ( "下一首" ),
        [ this ]
        {
            play.step ( 1 );
        },
        24
    );
    mixTool = tool (
        "shuffle",
        "shuffle",
        {},
        QStringLiteral ( "Spotify 随机播放" ),
        [ this ]
        {
            service->setShuffle ( !shuffle );
        },
        17
    );
    repeatTool = tool (
        "repeat",
        "repeat",
        {},
        QStringLiteral ( "Spotify 循环模式" ),
        [ this ]
        {
            service->setRepeat ( repeat == "off" ? "context" : repeat == "context" ? "track" : "off" );
        },
        17
    );
    mute = tool (
        "mute",
        "volume-2",
        {},
        QStringLiteral ( "Spotify 静音或恢复音量" ),
        [ this ]
        {
            if ( volume > 0 )
            {
                priorVolume = volume;
                volume      = 0;
            }
            else
                volume = priorVolume;
            resetMediaVolume ();
        },
        18
    );
    connectTool = tool (
        "devices",
        "laptop",
        {},
        QStringLiteral ( "Spotify Connect 设备" ),
        [ this ]
        {
            showDevices ();
        }
    );
    caption = tool (
        "spotifyLyrics",
        "lyrics",
        {},
        QStringLiteral ( "显示或隐藏歌词\tCtrl+1" ),
        [ this ]
        {
            if ( view == View::Spotify )
                showHome ();
            else
                showSong ( false );
        },
        18
    );
    apple = tool (
        "appleLyrics",
        "audio-lines",
        {},
        QStringLiteral ( "Apple Music 歌词\tCtrl+2" ),
        [ this ]
        {
            showSong ( view != View::Apple );
        },
        20
    );
    fullscreen = tool (
        "fullscreen",
        "expand",
        {},
        QStringLiteral ( "全屏\tF11" ),
        [ this ]
        {
            enterFullscreen ();
        },
        18
    );
    dots = tool (
        "trackMenu",
        "ellipsis",
        {},
        QStringLiteral ( "曲目菜单" ),
        [ this ]
        {
            showMenu ( dots->mapToGlobal ( QPoint ( 0, dots->height () ) ), play.currentLine (), true );
        },
        23
    );
    desktop = tool (
        "desktop",
        "monitor",
        {},
        QStringLiteral ( "桌面歌词\tAlt+Shift+W" ),
        [ this ]
        {
            toggleFloating ( 0 );
        },
        19
    );
    island = tool (
        "island",
        "rectangle-horizontal",
        {},
        QStringLiteral ( "灵动词岛\tAlt+Shift+D" ),
        [ this ]
        {
            toggleFloating ( 1 );
        },
        19
    );
    translate = tool (
        "translate",
        "languages",
        {},
        QStringLiteral ( "显示或隐藏翻译\tCtrl+T" ),
        [ this ]
        {
            look.translate = !look.translate;
            applyLook ();
            if ( !play.document ().hasTranslation () && look.translate )
                toastText ( QStringLiteral ( "本曲暂无翻译，可在曲目管理中添加" ) );
        },
        19
    );
    offset = tool (
        "offset",
        "clock-3",
        {},
        QStringLiteral ( "校准歌词时间\tCtrl+Shift+T" ),
        [ this ]
        {
            showTiming ();
        },
        19
    );
    edit = tool (
        "edit",
        "pencil-line",
        {},
        QStringLiteral ( "曲目管理\tCtrl+E" ),
        [ this ]
        {
            showEditor ();
        },
        18
    );
    share = tool (
        "share",
        "upload",
        {},
        QStringLiteral ( "分享歌词" ),
        [ this ]
        {
            showShare ();
        },
        18
    );
    customize = tool (
        "appearance",
        "settings",
        QStringLiteral ( "设置" ),
        QStringLiteral ( "设置\tCtrl+," ),
        [ this ]
        {
            showPreferences ();
        },
        18
    );
    import = tool (
        "open",
        "folder-open",
        {},
        QStringLiteral ( "导入歌词\tCtrl+O" ),
        [ this ]
        {
            chooseLyrics ();
        },
        18
    );
    for ( auto* b : { caption, desktop, island, translate, apple, mixTool, repeatTool } )
    {
        b->setCheckable ( true );
        b->green = true;
    }
    seek = new TrackBar ( QStringLiteral ( "播放进度" ), this );
    seek->setObjectName ( "seek" );
    seek->seek = true;
    seek->setMaximum ( 100000 );
    seek->setSingleStep ( 1000 );
    connect (
        seek,
        &TrackBar::committed,
        this,
        [ this ] ( int value )
        {
            play.seek ( play.duration () * value / seek->maximum () );
        }
    );
    connect (
        seek,
        &TrackBar::valueChanged,
        this,
        [ this ]
        {
            update ( elapsedRect );
        }
    );
    loudness = new TrackBar ( QStringLiteral ( "Spotify 音量" ), this );
    loudness->setObjectName ( "volume" );
    changeVolume.setInterval ( 160 );
    changeVolume.setSingleShot ( true );
    connect (
        &changeVolume,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( volume >= 0 && ( service->connected () || service->soloistActive () ) )
                service->setVolume ( volume );
        }
    );
    connect (
        loudness,
        &TrackBar::committed,
        this,
        [ this ] ( int v )
        {
            volume = v;
            resetMediaVolume ();
        }
    );
}

void Window::resetMediaVolume ()
{
    loudness->setValue ( volume );
    mute->setGlyph ( volume == 0 ? "volume-x" : volume < 50 ? "volume-1" : "volume-2" );
    changeVolume.start ();
}

void Window::setupShortcuts ()
{
    auto command = [ this ] ( QKeySequence keys, auto callback )
    {
        auto* s = new QShortcut ( keys, this );
        connect ( s, &QShortcut::activated, this, callback );
    };
    command (
        QKeySequence::Open,
        [ this ]
        {
            chooseLyrics ();
        }
    );
    command (
        QKeySequence::Save,
        [ this ]
        {
            saveLyrics ();
        }
    );
    command (
        QKeySequence ( "Ctrl+Shift+O" ),
        [ this ]
        {
            chooseLyrics ( 3 );
        }
    );
    command (
        QKeySequence ( "Ctrl+E" ),
        [ this ]
        {
            showEditor ();
        }
    );
    command (
        QKeySequence ( "Ctrl+," ),
        [ this ]
        {
            showPreferences ();
        }
    );
    command (
        QKeySequence ( "Ctrl+1" ),
        [ this ]
        {
            showSong ( false );
        }
    );
    command (
        QKeySequence ( "Ctrl+2" ),
        [ this ]
        {
            showSong ( true );
        }
    );
    command (
        QKeySequence ( "Ctrl+4" ),
        [ this ]
        {
            toggleSidebar ();
        }
    );
    command (
        QKeySequence ( "Ctrl+K" ),
        [ this ]
        {
            focusSearch ();
        }
    );
    command (
        QKeySequence ( "Ctrl+J" ),
        [ this ]
        {
            showQueue ();
        }
    );
    command (
        QKeySequence ( "Alt+Left" ),
        [ this ]
        {
            navigateBack ();
        }
    );
    command (
        QKeySequence ( "Ctrl+3" ),
        [ this ]
        {
            showHome ();
        }
    );
    command (
        QKeySequence ( "Ctrl+T" ),
        [ this ]
        {
            translate->click ();
        }
    );
    command (
        QKeySequence ( "Ctrl+Shift+T" ),
        [ this ]
        {
            showTiming ();
        }
    );
    command (
        QKeySequence ( "Ctrl+F" ),
        [ this ]
        {
            if ( view != View::Home
                 || ( library->page () == Library::Page::Home && canvas->isVisible ()
                      && !play.document ().lines.isEmpty () ) )
                showFind ();
            else if ( !library->focusPlaylistSearch () )
                focusSearch ();
        }
    );
    command (
        QKeySequence ( "Ctrl+L" ),
        [ this ]
        {
            searchLyrics ();
        }
    );
    command (
        QKeySequence ( "Ctrl+Shift+S" ),
        [ this ]
        {
            showShare ();
        }
    );
    command (
        QKeySequence ( Qt::Key_F11 ),
        [ this ]
        {
            enterFullscreen ();
        }
    );
    command (
        QKeySequence ( Qt::Key_Escape ),
        [ this ]
        {
            if ( view == View::Home && library->clearPlaylistSearch () )
                return;
            if ( isFullScreen () )
                enterFullscreen ();
            else if ( canvas->browsing () )
                canvas->returnToSong ();
            else
                navigateBack ();
        }
    );
    command (
        QKeySequence ( "Ctrl++" ),
        [ this ]
        {
            setLyricSize ( 2 );
        }
    );
    command (
        QKeySequence ( "Ctrl+=" ),
        [ this ]
        {
            setLyricSize ( 2 );
        }
    );
    command (
        QKeySequence ( "Ctrl+-" ),
        [ this ]
        {
            setLyricSize ( -2 );
        }
    );
    command (
        QKeySequence ( "Ctrl+Right" ),
        [ this ]
        {
            play.step ( 1 );
        }
    );
    command (
        QKeySequence ( "Ctrl+Left" ),
        [ this ]
        {
            play.step ( -1 );
        }
    );
    for ( int i = 0; i < defaultKeys.size (); ++i )
    {
        auto* shortcut = new QShortcut ( QKeySequence ( defaultKeys[ i ] ), this );
        shortcuts.append ( shortcut );
        connect (
            shortcut,
            &QShortcut::activated,
            this,
            [ this, i ]
            {
                runCommand ( i );
            }
        );
    }
}

void Window::clearHotkeys ()
{
#ifdef Q_OS_WIN
    for ( int i : registered )
        UnregisterHotKey ( reinterpret_cast<HWND> ( winId () ), 0x48a0 + i );
#endif
    registered.clear ();
}

void Window::configureGlobalKeys ()
{
    clearHotkeys ();
    for ( int i = 0; i < shortcuts.size (); ++i )
    {
        auto binding =
            QKeySequence::fromString ( prefs.value ( QString ( "keys/%1" ).arg ( i ), defaultKeys[ i ] ).toString () );
        shortcuts[ i ]->setKey ( binding );
        shortcuts[ i ]->setEnabled ( !binding.isEmpty () );
#ifdef Q_OS_WIN
        if ( !look.globalKeys || binding.isEmpty () )
            continue;
        const auto combo = binding[ 0 ];
        auto       mod   = combo.keyboardModifiers ();
        const int  key   = combo.key ();
        UINT       vk    = 0;
        if ( ( key >= Qt::Key_A && key <= Qt::Key_Z ) || ( key >= Qt::Key_0 && key <= Qt::Key_9 ) )
            vk = key;
        else if ( key >= Qt::Key_F1 && key <= Qt::Key_F24 )
            vk = VK_F1 + ( key - Qt::Key_F1 );
        UINT flags = MOD_NOREPEAT;
        if ( mod.testFlag ( Qt::ShiftModifier ) )
            flags |= MOD_SHIFT;
        if ( mod.testFlag ( Qt::ControlModifier ) )
            flags |= MOD_CONTROL;
        if ( mod.testFlag ( Qt::AltModifier ) )
            flags |= MOD_ALT;
        if ( mod.testFlag ( Qt::MetaModifier ) )
            flags |= MOD_WIN;
        if ( vk && ( mod != Qt::NoModifier || key >= Qt::Key_F1 )
             && RegisterHotKey ( reinterpret_cast<HWND> ( winId () ), 0x48a0 + i, flags, vk ) )
        {
            registered.append ( i );
            shortcuts[ i ]->setEnabled ( false );
        }
        else
            toastText ( binding.toString () + QStringLiteral ( " 仅在窗口内生效，键位不支持或已被占用" ) );
#endif
    }
}
void Window::runCommand ( int command )
{
    if ( command == 2 )
        resetWindows ();
    else
        toggleFloating ( command == 3 ? 2 : command );
}

void Window::prepareTray ()
{
    if ( !QSystemTrayIcon::isSystemTrayAvailable () || tray || windowIcon ().isNull () )
        return;
    tray     = new QSystemTrayIcon ( windowIcon (), this );
    trayMenu = new QMenu ( this );
    tray->setContextMenu ( trayMenu );
    connect ( trayMenu, &QMenu::aboutToShow, this, &Window::updateTray );
    connect (
        tray,
        &QSystemTrayIcon::activated,
        this,
        [ this ] ( QSystemTrayIcon::ActivationReason reason )
        {
            if ( reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick )
                restore ();
        }
    );
    tray->setToolTip ( "Astra Lyrics" );
    tray->show ();
}

void Window::updateTray ()
{
    if ( !trayMenu )
        return;
    trayMenu->clear ();
    trayMenu->addAction ( QStringLiteral ( "显示主窗口" ), this, &Window::restore );
    trayMenu->addSeparator ();
    for ( int i = 0; i < 3; ++i )
    {
        auto* f    = ensureFloating ( i );
        auto* item = trayMenu->addAction (
            f->windowTitle (),
            this,
            [ this, i ]
            {
                toggleFloating ( i );
            }
        );
        item->setCheckable ( true );
        item->setChecked ( f->isVisible () );
        if ( f->isLocked () )
            trayMenu->addAction (
                QStringLiteral ( "解锁" ) + f->windowTitle (),
                this,
                [ f ]
                {
                    f->lock ( false );
                }
            );
    }
    trayMenu->addSeparator ();
    trayMenu->addAction ( QStringLiteral ( "退出" ), this, &Window::close );
}

void Window::refreshPins ()
{
    qDeleteAll ( pins );
    pins.clear ();
    const auto entries = library->pins ();
    for ( int i = 0; i < entries.size (); ++i )
    {
        auto* b      = new Tool ( this, "list-music", entries[ i ], entries[ i ], 16 );
        b->leftAlign = true;
        b->setContextMenuPolicy ( Qt::CustomContextMenu );
        connect (
            b,
            &QAbstractButton::clicked,
            this,
            [ this, i ]
            {
                library->openPinned ( i );
            }
        );
        connect (
            b,
            &QWidget::customContextMenuRequested,
            this,
            [ this, i, b ] ( const QPoint& pt )
            {
                QMenu menu;
                auto* remove = menu.addAction ( QStringLiteral ( "取消固定" ) );
                if ( menu.exec ( b->mapToGlobal ( pt ) ) == remove )
                    QTimer::singleShot (
                        0,
                        this,
                        [ this, i ]
                        {
                            library->removePin ( i );
                        }
                    );
            }
        );
        pins << b;
    }
    if ( !controls.isEmpty () )
        layoutUi ();
}

void Window::scheduleLookup ()
{
    online.cancel ();
    lookupDelay.stop ();
    requestedSong.clear ();
    if ( !prefs.value ( "lyrics/online", false ).toBool () || Sources::read ( prefs, true ).isEmpty ()
         || play.mode () != Playback::Mode::Follow || !play.track ().available || play.artist ().trimmed ().isEmpty ()
         || play.title ().trimmed ().isEmpty () || !play.document ().lines.isEmpty () )
        return;
    requestedSong = play.identity ();
    lookupDelay.start ();
}
void Window::updateOnline ( const QList<LyricMatch>& items, const QString& error )
{
    if ( requestedSong.isEmpty () || play.identity () != requestedSong || !play.document ().lines.isEmpty () )
        return;
    lookupDelay.stop ();
    requestedSong.clear ();
    if ( !error.isEmpty () && items.isEmpty () )
    {
        toastText ( error );
        return;
    }
    for ( const auto& item : items )
    {
        if ( matchKey ( item.title ) != matchKey ( play.title () )
             || matchKey ( item.artist ) != matchKey ( play.artist () ) )
            continue;
        if ( item.duration > 0 && play.duration () > 0 && qAbs ( item.duration - play.duration () ) > 4000 )
            continue;
        auto doc = Document::parse ( item.text );
        if ( !doc.timed || doc.lines.isEmpty () )
            continue;
        play.useMatch ( std::move ( doc ), item.title, item.artist, item.duration, item.source );
        toastText ( QStringLiteral ( "已匹配同步歌词 · " ) + item.source );
        return;
    }
    toastText ( QStringLiteral ( "未找到准确的同步歌词，按 Ctrl+L 手动选择" ) );
}
void Window::searchLyrics ()
{
    QString term;
    if ( play.mode () == Playback::Mode::Follow && play.track ().available )
    {
        term = play.title ();
        if ( !play.artist ().isEmpty () )
            term += " / " + play.artist ();
    }
    showHome ();
    library->go ( Library::Page::Search, term, true );
}

void Window::focusSearch ()
{
    if ( view != View::Home )
        showHome ();
    if ( globalSearch->isVisible () )
    {
        globalSearch->setFocus ( Qt::ShortcutFocusReason );
        globalSearch->selectAll ();
    }
    else
        library->focusSearch ();
}

void Window::showQueue ()
{
    if ( view != View::Home )
        showHome ();
    holdingHome = true;
    if ( library->page () == Library::Page::Queue )
        library->goBack ();
    else
        library->go ( Library::Page::Queue );
}

void Window::navigateBack ()
{
    if ( isFullScreen () )
        enterFullscreen ();
    else if ( view == View::Apple )
        showSong ( false );
    else if ( view != View::Home )
    {
        holdingHome  = true;
        view         = View::Home;
        look.theater = false;
        hideTools    = false;
        refresh ();
    }
    else if ( library->page () != Library::Page::Home )
        library->goBack ();
}

void Window::toggleSidebar ()
{
    if ( width () < 965 || isFullScreen () )
    {
        if ( view == View::Home )
            showSong ( false );
        else
            showHome ();
        return;
    }
    showSidebar = view != View::Home || lyricsPanel.isEmpty ();
    prefs.setValue ( "mode/sidebar", showSidebar );
    if ( view != View::Home )
        showHome ();
    else
        refresh ();
}

void Window::showHome ()
{
    holdingHome  = true;
    view         = View::Home;
    look.theater = false;
    hideTools    = false;
    library->go ( Library::Page::Home );
    refresh ();
    if ( canvas->isVisible () && library->isAncestorOf ( canvas ) )
        canvas->setFocus ( Qt::OtherFocusReason );
}
void Window::showSong ( bool immersive )
{
    holdingHome = false;
    view = previousSong = immersive ? View::Apple : View::Spotify;
    look.theater        = !immersive;
    hideTools           = false;
    prefs.setValue ( "mode/immersive", immersive );
    canvas->resetLayout ();
    refresh ();
    canvas->setFocus ( Qt::OtherFocusReason );
}
void Window::toggleFloating ( int i )
{
    if ( i < 0 || i > 2 )
        return;
    ensureFloating ( i )->toggle ();
    refresh ();
}
void Window::showFloating ( int i )
{
    if ( i >= 0 && i < 3 && ( !floating[ i ] || !floating[ i ]->isVisible () ) )
        toggleFloating ( i );
}
void Window::refreshCover ()
{
    sky.setSource ( play.cover (), look.theme, true );
    album      = coverSquare ( play.cover (), 1000 );
    coverLayer = {};
    update ();
}
void Window::applyLook ()
{
    look.save ( prefs );
    canvas->resetLayout ();
    library->refresh ();
    for ( const auto& f : floating )
        if ( f && f->isVisible () )
        {
            f->setExpansion ( f->expansion () );
            f->refresh ();
        }
    refreshCover ();
    refresh ();
}
void Window::setLyricSize ( int delta )
{
    look.size = qBound ( 20, look.size + delta, 74 );
    applyLook ();
    toastText ( QStringLiteral ( "歌词字号 %1 px" ).arg ( look.size ) );
}

void Window::setStripOpacity ( qreal opacity )
{
    stripOpacity = opacity;
    for ( auto* b : stripTools )
    {
        b->inkOpacity = opacity;
        b->setVisible ( opacity > 0. );
    }
    update ( stripRect.adjusted ( -2, -2, 2, 2 ) );
}

void Window::fadeStrip ( bool show )
{
    const double target = show ? 1. : 0.;
    if ( !look.animate )
    {
        stripFade.stop ();
        if ( stripOpacity != target )
            setStripOpacity ( target );
        return;
    }
    stripFade.setDirection ( show ? QAbstractAnimation::Forward : QAbstractAnimation::Backward );
    if ( stripFade.state () != QAbstractAnimation::Running && stripOpacity != target )
        stripFade.start ();
}

void Window::refresh ()
{
    const bool remote    = play.mode () == Playback::Mode::Follow;
    const bool linked    = ( service->connected () || service->soloistActive () ) && remote;
    const bool immersion = view == View::Apple;
    if ( !immersion )
    {
        sky.releaseFrames ();
        coverLayer = {};
    }
    const auto uri = service->connected () && remote && play.track ().uri.startsWith ( "spotify:track:" )
                       ? play.track ().uri
                       : QString ();
    if ( currentUri != uri )
    {
        currentUri = uri;
        saved      = false;
        savedKnown = false;
        if ( !currentUri.isEmpty () )
            service->checkSaved ( currentUri );
    }
    heart->setChecked ( savedKnown && saved );
    heart->setEnabled ( !currentUri.isEmpty () );
    heart->setGlyph ( saved ? "circle-check" : "heart" );
    heart->setHint ( saved ? QStringLiteral ( "从已点赞的歌曲移除" ) : QStringLiteral ( "添加到已点赞的歌曲" ) );
    recent->setChecked ( view == View::Home && library->page () == Library::Page::Recent );
    savedAlbums->setChecked ( view == View::Home && library->page () == Library::Page::SavedAlbums );
    queueTool->setChecked ( view == View::Home && library->page () == Library::Page::Queue );
    prev->setEnabled ( play.canPrevious () );
    next->setEnabled ( play.canNext () );
    prev->setHint ( remote ? QStringLiteral ( "上一首" ) : QStringLiteral ( "上一行" ) );
    next->setHint ( remote ? QStringLiteral ( "下一首" ) : QStringLiteral ( "下一行" ) );
    toggle->setEnabled ( play.canPlay () );
    toggle->setGlyph ( play.playing () ? "pause" : "play" );
    toggle->iconPixels = immersion ? 26 : 18;
    repeatTool->setEnabled ( linked );
    repeatTool->setChecked ( repeat != "off" );
    repeatTool->setGlyph ( repeat == "track" ? "repeat-1" : "repeat" );
    mixTool->setEnabled ( linked );
    mixTool->setChecked ( shuffle );
    mute->setEnabled ( linked && volume >= 0 );
    loudness->setEnabled ( mute->isEnabled () );
    mute->setGlyph ( volume <= 0 ? "volume-x" : volume < 50 ? "volume-1" : "volume-2" );
    mute->setHint (
        linked && volume >= 0 ? QStringLiteral ( "切换静音" ) : QStringLiteral ( "Spotify 设备未提供音量控制" )
    );
    if ( !loudness->isSliderDown () )
        loudness->setValue ( qMax ( 0, volume ) );
    caption->setChecked ( view == View::Spotify );
    apple->setChecked ( immersion );
    desktop->setChecked ( floating[ 0 ] && floating[ 0 ]->isVisible () );
    island->setChecked ( floating[ 1 ] && floating[ 1 ]->isVisible () );
    translate->setChecked ( look.translate );
    fullscreen->setGlyph ( isFullScreen () ? "shrink" : "expand" );
    maximize->setGlyph ( isMaximized () ? "copy" : "square" );
    share->setEnabled ( !play.document ().lines.isEmpty () );
    account->setText (
        service->soloistActive ()           ? QStringLiteral ( "Soloist 已连接" )
        : service->connected ()             ? QStringLiteral ( "Spotify 已连接" )
        : remote && play.track ().available ? QStringLiteral ( "本机媒体" )
                                            : QStringLiteral ( "连接 Spotify" )
    );
    for ( int i = 0; i < 4; ++i )
        navigation[ i ]->setChecked (
            view == View::Home
            && ( int ( library->page () ) == i || ( library->page () == Library::Page::Playlist && i == 2 ) )
        );
    const auto title = play.identity ().isEmpty () ? QStringLiteral ( "Astra Lyrics" )
                                                   : play.title () + QStringLiteral ( " · Astra Lyrics" );
    if ( title != windowTitle () )
        setWindowTitle ( title );
    if ( tray )
        tray->setToolTip ( title );
    if ( play.playing () )
    {
        if ( !frames.isActive () )
        {
            elapsed.restart ();
            frames.start ();
        }
    }
    else
        frames.stop ();
    layoutUi ();
    tick ();
}

void Window::tick ()
{
    const auto duration = play.duration ();
    seek->duration      = duration;
    seek->setEnabled ( duration > 0 && play.canSeek () );
    if ( !seek->isSliderDown () )
        seek->setValue ( duration > 0 ? qRound ( double ( play.position () ) / duration * seek->maximum () ) : 0 );
    canvas->tick ();
    for ( auto& f : floating )
        if ( f && f->isVisible () )
            f->advance ();
    update ( elapsedRect );
    update ( totalRect );
}
void Window::animate ()
{
    const auto prior = Atmosphere::frameAt ( phase );
    phase += qMin<qint64> ( elapsed.nsecsElapsed (), 100000000 ) / 1.e9;
    elapsed.restart ();
    bool visible = !isMinimized () && isVisible ();
    if ( !visible )
    {
        bool floats = false;
        for ( auto& f : floating )
            if ( f && f->isVisible () )
            {
                f->advance ();
                floats = true;
            }
        frames.setInterval ( floats ? 25 : 250 );
        return;
    }
    const int desired = qBound ( 8, qRound ( 1000. / qMax ( 60., screen ()->refreshRate () ) ), 17 );
    if ( frames.interval () != desired )
        frames.setInterval ( desired );
    tick ();
    if ( view == View::Apple && look.animate && prior != Atmosphere::frameAt ( phase ) )
        update ();
}

void Window::toastText ( const QString& message )
{
    if ( message.isEmpty () || !toast )
        return;
    const int maxWidth = qMax ( 210, width () - 65 );
    toast->setText ( toast->fontMetrics ().elidedText ( message, Qt::ElideRight, maxWidth - 40 ) );
    toast->setToolTip ( message );
    toast->adjustSize ();
    toast->move ( ( width () - toast->width () ) / 2, qMin ( 63, height () / 6 ) );
    toast->show ();
    toast->raise ();
    fadeInfo.start ( 3500 );
}

void Window::noticeOffset ()
{
    const int value = play.offset ();
    if ( value == 0 )
        toastText ( QStringLiteral ( "歌词时间已重置" ) );
    else
        toastText ( QStringLiteral ( "歌词%1 %2 秒" )
                .arg ( value > 0 ? QStringLiteral ( "提前" ) : QStringLiteral ( "延后" ) )
                .arg ( qAbs ( value ) * .001, 0, 'f', 2 ) );
}

void Window::enterFullscreen ()
{
    hideTools = false;
    if ( isFullScreen () )
    {
        if ( wasMaximized )
            showMaximized ();
        else
            showNormal ();
        idle.stop ();
    }
    else
    {
        wasMaximized = isMaximized ();
        if ( view == View::Home )
            showSong ( previousSong == View::Apple );
        showFullScreen ();
        idle.start ( 2800 );
    }
    refresh ();
}

void Window::toggleMaximized ()
{
    if ( isFullScreen () )
    {
        enterFullscreen ();
        return;
    }
#ifdef Q_OS_WIN
    // Keep native restore bounds when maximizing a frameless window after taskbar restore.
    const auto hwnd = reinterpret_cast<HWND> ( winId () );
    if ( IsZoomed ( hwnd ) )
        ShowWindow ( hwnd, SW_RESTORE );
    else if ( isMaximized () )
        showNormal ();
    else
        ShowWindow ( hwnd, SW_MAXIMIZE );
#else
    if ( isMaximized () )
        showNormal ();
    else
        showMaximized ();
#endif
}
void Window::restore ()
{
    if ( isMinimized () )
        showNormal ();
    else
        show ();
    raise ();
    activateWindow ();
}
void Window::resetWindows ()
{
    if ( isFullScreen () || isMaximized () )
        showNormal ();
    auto available = QGuiApplication::primaryScreen ()->availableGeometry ();
    resize ( qMin ( 1150, available.width () - 42 ), qMin ( 754, available.height () - 42 ) );
    move ( available.center () - rect ().center () );
    for ( int i = 0; i < 3; ++i )
    {
        auto* f = ensureFloating ( i );
        f->lock ( false );
        f->relocate ( true );
    }
    restore ();
}

void Window::closeEvent ( QCloseEvent* e )
{
    if ( !isFullScreen () )
        prefs.setValue ( "geometry", saveGeometry () );
    look.save ( prefs );
    online.cancel ();
    play.stop ();
    frames.stop ();
    for ( auto& f : floating )
        if ( f && f->isVisible () )
            f->close ();
    if ( tray )
        tray->hide ();
    clearHotkeys ();
    prefs.sync ();
    QWidget::closeEvent ( e );
}
void Window::showEvent ( QShowEvent* e )
{
    QWidget::showEvent ( e );
#ifdef Q_OS_WIN
    const DWORD rounded = 2;
    DwmSetWindowAttribute ( reinterpret_cast<HWND> ( winId () ), 33, &rounded, sizeof ( rounded ) );
#endif
}

void Window::resizeEvent ( QResizeEvent* e )
{
    QWidget::resizeEvent ( e );
    if ( controls.isEmpty () )
        return;
    layoutUi ();
}
void Window::changeEvent ( QEvent* e )
{
    QWidget::changeEvent ( e );
    if ( !controls.isEmpty () && e->type () == QEvent::WindowStateChange )
    {
        maximize->setGlyph ( isMaximized () ? "copy" : "square" );
        layoutUi ();
    }
}
void Window::mousePressEvent ( QMouseEvent* e )
{
    if ( e->button () != Qt::LeftButton )
        return;
#ifndef Q_OS_WIN
    Qt::Edges edges;
    if ( e->pos ().x () <= 5 )
        edges |= Qt::LeftEdge;
    if ( e->pos ().x () >= width () - 5 )
        edges |= Qt::RightEdge;
    if ( e->pos ().y () <= 5 )
        edges |= Qt::TopEdge;
    if ( e->pos ().y () >= height () - 5 )
        edges |= Qt::BottomEdge;
    if ( edges && !isMaximized () && !isFullScreen () )
    {
        windowHandle ()->startSystemResize ( edges );
        return;
    }
#endif
    if ( artRect.contains ( e->pos () ) )
    {
        if ( view == View::Home )
            toggleSidebar ();
        else
            showTrackInfo ();
    }
    else if ( trackRect.contains ( e->pos () ) )
        showMenu ( e->globalPosition ().toPoint (), play.currentLine (), true );
    else if ( artistRect.contains ( e->pos () ) )
    {
        if ( view != View::Home )
            showHome ();
        holdingHome       = true;
        const bool remote = play.mode () == Playback::Mode::Follow && play.track ().available;
        if ( remote )
            library->openArtists ( play.track ().artists, play.artist (), e->globalPosition ().toPoint () );
        else
            library->go ( Library::Page::Search, play.artist () );
    }
    else if ( frameBar.contains ( e->pos () ) && !isFullScreen () )
        windowHandle ()->startSystemMove ();
}
void Window::mouseMoveEvent ( QMouseEvent* e )
{
    if ( artRect.contains ( e->pos () ) || trackRect.contains ( e->pos () ) || artistRect.contains ( e->pos () ) )
        setCursor ( Qt::PointingHandCursor );
    else
        unsetCursor ();
}
void Window::mouseDoubleClickEvent ( QMouseEvent* e )
{
    if ( e->button () == Qt::LeftButton && frameBar.contains ( e->pos () ) )
        toggleMaximized ();
}
void Window::contextMenuEvent ( QContextMenuEvent* e )
{
    showMenu (
        e->globalPos (),
        play.currentLine (),
        artRect.contains ( e->pos () ) || trackRect.contains ( e->pos () )
    );
}
void Window::dragEnterEvent ( QDragEnterEvent* e )
{
    if ( e->mimeData ()->hasUrls () )
        e->acceptProposedAction ();
}
void Window::dropEvent ( QDropEvent* e )
{
    QStringList files;
    for ( const auto& url : e->mimeData ()->urls () )
        if ( url.isLocalFile () )
            files << url.toLocalFile ();
    if ( !files.isEmpty () )
    {
        openFiles ( files );
        e->acceptProposedAction ();
    }
}
bool Window::eventFilter ( QObject* object, QEvent* e )
{
    auto* w = qobject_cast<QWidget*> ( object );
    if ( w && e->type () == QEvent::Polish )
    {
        if ( qobject_cast<QMenu*> ( w ) )
        {
            w->setWindowFlag ( Qt::FramelessWindowHint, true );
            w->setAttribute ( Qt::WA_TranslucentBackground );
        }
        else if ( qobject_cast<QPushButton*> ( w ) )
            w->setCursor ( Qt::PointingHandCursor );
    }
#ifdef Q_OS_WIN
    if ( w && w->isWindow () && ( e->type () == QEvent::Show || e->type () == QEvent::WinIdChange )
         && ( qobject_cast<QDialog*> ( w ) || w->windowType () == Qt::Popup ) )
    {
        const auto wid = w->internalWinId ();
        if ( wid )
        {
            const DWORD    rounded = 2, dark = 1;
            const COLORREF border  = 0x0036302BU; // #2b3036
            const COLORREF caption = 0x001C1917U; // #17191c
            const COLORREF text    = 0x00F9F5F1U; // #f1f5f9
            auto           hwnd    = reinterpret_cast<HWND> ( wid );
            DwmSetWindowAttribute ( hwnd, 33, &rounded, sizeof ( rounded ) );
            DwmSetWindowAttribute ( hwnd, 20, &dark, sizeof ( dark ) );
            DwmSetWindowAttribute ( hwnd, 34, &border, sizeof ( border ) );
            DwmSetWindowAttribute ( hwnd, 35, &caption, sizeof ( caption ) );
            DwmSetWindowAttribute ( hwnd, 36, &text, sizeof ( text ) );
        }
        if ( e->type () == QEvent::Show && qobject_cast<QMessageBox*> ( w ) && w->styleSheet ().isEmpty () )
        {
            w->setStyleSheet ( QStringLiteral (
                "QMessageBox { background:#17191c; color:#f1f5f9; }"
                "QMessageBox QLabel { background:transparent; color:#e2e8f0; }"
                "QMessageBox QPushButton { background:#23272c; color:#f1f5f9; border:1px solid #363c44; "
                "border-radius:7px; padding:6px 16px; min-width:76px; min-height:28px; }"
                "QMessageBox QPushButton:hover { background:#2d333a; border-color:#4b5563; }"
                "QMessageBox QPushButton:pressed { background:#1c2024; }"
                "QMessageBox QPushButton:default { background:#10b981; color:#062319; border-color:#10b981; "
                "font-weight:600; }"
                "QMessageBox QPushButton:default:hover { background:#34d399; }"
                "QMessageBox QPushButton:disabled { background:#1d2126; color:#6b7280; border-color:#2a2f36; }"
            ) );
        }
    }
#endif
    if ( !w || w->window () != this )
        return false;
    if ( w == globalSearch && e->type () == QEvent::KeyPress )
    {
        const auto* key = static_cast<QKeyEvent*> ( e );
        if ( key->modifiers () == Qt::AltModifier && key->key () >= Qt::Key_1 && key->key () <= Qt::Key_6 )
        {
            holdingHome = true;
            library->openSearchDraft ( key->key () - Qt::Key_1, *globalSearch );
            return true;
        }
    }
    if ( view == View::Apple )
    {
        if ( e->type () == QEvent::MouseMove )
        {
            const auto point = w->mapTo ( this, static_cast<QMouseEvent*> ( e )->position ().toPoint () );
            const bool close = !stripRect.isEmpty () && stripRect.adjusted ( -36, -42, 36, 36 ).contains ( point );
            if ( close || nearStrip || isFullScreen () )
                idle.start ();
            nearStrip = close;
            if ( close )
                fadeStrip ( true );
            if ( hideTools )
            {
                hideTools = false;
                layoutUi ();
            }
        }
        else if ( w == this && e->type () == QEvent::Leave )
        {
            nearStrip = false;
        }
        else if ( !stripRect.isEmpty () && e->type () == QEvent::KeyPress )
        {
            const auto key = static_cast<QKeyEvent*> ( e )->key ();
            if ( key == Qt::Key_Tab || key == Qt::Key_Backtab )
            {
                stripFade.stop ();
                setStripOpacity ( 1. );
                idle.start ();
            }
        }
    }
    if ( e->type () == QEvent::KeyPress && !qobject_cast<QLineEdit*> ( w ) && !QApplication::activeModalWidget () )
    {
        if ( view == View::Home && library->isAncestorOf ( w )
             && ( library->page () == Library::Page::Search || qobject_cast<QAbstractItemView*> ( w )
                  || qobject_cast<QComboBox*> ( w )
                  || ( qobject_cast<QAbstractButton*> ( w )
                       && static_cast<QAbstractButton*> ( w )->autoExclusive () ) ) )
            return false;
        const auto* k = static_cast<QKeyEvent*> ( e );
        if ( k->modifiers () == Qt::NoModifier )
        {
            if ( k->key () == Qt::Key_Space && !qobject_cast<QAbstractButton*> ( w ) )
            {
                if ( !k->isAutoRepeat () )
                    play.toggle ();
                return true;
            }
            if ( k->key () == Qt::Key_Left || k->key () == Qt::Key_Right )
            {
                play.seek ( play.position () + ( k->key () == Qt::Key_Left ? -5000 : 5000 ) );
                return true;
            }
            if ( k->key () == Qt::Key_BracketLeft || k->key () == Qt::Key_BracketRight )
            {
                play.setOffset ( play.offset () + ( k->key () == Qt::Key_BracketLeft ? -100 : 100 ) );
                noticeOffset ();
                return true;
            }
        }
    }
    return false;
}

bool Window::nativeEvent ( const QByteArray& type, void* event, qintptr* result )
{
#ifdef Q_OS_WIN
    const auto* msg = static_cast<MSG*> ( event );
    if ( msg->message == WM_HOTKEY && msg->wParam >= 0x48a0 && msg->wParam < 0x48a4 )
    {
        runCommand ( int ( msg->wParam ) - 0x48a0 );
        *result = 0;
        return true;
    }
    if ( msg->message == WM_NCHITTEST && !isMaximized () && !isFullScreen () )
    {
        RECT rect{};
        GetWindowRect ( msg->hwnd, &rect );
        const int  x = short ( LOWORD ( msg->lParam ) ), y = short ( HIWORD ( msg->lParam ) );
        const int  edge = qRound ( 6 * devicePixelRatioF () );
        const bool l = x < rect.left + edge, r = x >= rect.right - edge, t = y < rect.top + edge,
                   b = y >= rect.bottom - edge;
        if ( l || r || b || t )
        {
            *result = t ? l ? HTTOPLEFT
                        : r ? HTTOPRIGHT
                            : HTTOP
                    : b ? l ? HTBOTTOMLEFT
                        : r ? HTBOTTOMRIGHT
                            : HTBOTTOM
                    : l ? HTLEFT
                        : HTRIGHT;
            return true;
        }
    }
#endif
    return QWidget::nativeEvent ( type, event, result );
}
} // namespace Lyrics
