#include "spotifydesktop.h"
#include "spotifyanchor.h"
#include "canvas.h"
#include "sources.h"
#include <lyricslookup.h>

#include <QApplication>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <utility>
#include <QShortcut>
#include <QSystemTrayIcon>
#include <QThread>
#include <QUrl>
#include <windows.h>

namespace Lyrics
{
namespace
{
constexpr auto layer = Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint;

void prepare ( QWidget& widget, const QString& title )
{
    widget.setWindowTitle ( title );
    widget.setAttribute ( Qt::WA_ShowWithoutActivating );
    widget.setAttribute ( Qt::WA_TranslucentBackground );
}

// UIA and SetWindowPos both use physical pixels. Never scale an absolute
// desktop coordinate with the DPI of the primary screen.
void place ( QWidget& widget, const QRect& area, HWND owner )
{
    if ( area.isEmpty () )
    {
        widget.hide ();
        return;
    }
    const HWND h = reinterpret_cast<HWND> ( widget.winId () );
    // Only our popup is owned. Spotify keeps its own top-level window, focus,
    // original transport and its normal stacking order with other apps.
    if ( GetWindow ( h, GW_OWNER ) != owner )
        SetWindowLongPtrW ( h, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR> ( owner ) );
    RECT prior{};
    GetWindowRect ( h, &prior );
    if ( !widget.isVisible () || prior.left != area.left () || prior.top != area.top ()
         || prior.right - prior.left != area.width () || prior.bottom - prior.top != area.height () )
    {
        SetWindowPos ( h, HWND_TOP, area.x (), area.y (), area.width (), area.height (), SWP_NOACTIVATE );
        widget.show ();
    }
}

class LyricIcon final : public QAbstractButton
{
public:
    LyricIcon ()
    {
        setWindowFlags ( layer | Qt::WindowDoesNotAcceptFocus );
        prepare ( *this, QStringLiteral ( "AstraLyrics · 歌词图标" ) );
        setAccessibleName ( QStringLiteral ( "Astra 同步歌词" ) );
        setToolTip ( QStringLiteral ( "Astra 歌词 · 优先读取本地歌词，未命中时搜索歌词源" ) );
        setCursor ( Qt::PointingHandCursor );
    }
    void highlight ( bool selected, bool mouse )
    {
        if ( active == selected && hover == mouse )
            return;
        active = selected;
        hover = mouse;
        update ();
    }

private:
    bool active = false, hover = false;
    void paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHint ( QPainter::Antialiasing );
        p.fillRect ( rect (), Qt::black );
        const QColor ink ( active ? "#1ed760" : hover ? "#ffffff" : "#b3b3b3" );
        const qreal side = qMin ( width (), height () ) * ( hover ? .61 : .56 );
        const QPointF c ( width () * .5, height () * .5 );
        drawGlyph ( p, "lyrics", QRectF ( c.x () - side / 2, c.y () - side / 2, side, side ), ink );
        if ( active )
        {
            p.setPen ( Qt::NoPen );
            p.setBrush ( ink );
            p.drawEllipse ( QPointF ( c.x (), height () * .92 ), 1.8, 1.8 );
        }
    }
};

class Sheet final : public QWidget
{
    QSettings prefs;
    Style look;
    Playback play;
    Canvas canvas;
    LyricsLookup lookup;
    QString query, attempted;
    bool automatic = false;
    QTimer settle;
    QTimer clock;
    QLabel status;
    QPushButton back, load, search, translate, follow;
    QMenu results;
    Atmosphere background;

    void refresh ()
    {
        const bool ready = play.track ().available;
        const bool lyrics = !play.document ().lines.isEmpty ();
        canvas.setVisible ( ready && ( lyrics || query.isEmpty () || !automatic ) );
        load.setVisible ( ready && lyrics );
        search.setVisible ( ready && lyrics );
        translate.setVisible ( lyrics && play.document ().hasTranslation () );
        follow.setVisible ( lyrics && canvas.browsing () );
        status.setVisible ( !status.text ().isEmpty () );
        if ( isVisible () && play.playing () && lyrics )
            clock.start ();
        else
            clock.stop ();
        update ();
    }

    void message ( const QString& text )
    {
        status.setText ( text );
        status.setVisible ( !text.isEmpty () );
        status.raise ();
    }

    void openFile ()
    {
        const auto id = play.identity ();
        const auto path = QFileDialog::getOpenFileName (
            this, QStringLiteral ( "选择同步歌词" ), prefs.value ( "lyrics/folder" ).toString (),
            QStringLiteral ( "歌词文件 (*.%1)" ).arg ( lyricExtensions ().join ( " *." ) )
        );
        if ( !path.isEmpty () && !id.isEmpty () && id == play.identity () )
            play.openLyrics ( path );
    }

    void searchLyrics ()
    {
        findLyrics ( false );
    }

    void findLyrics ( bool exact )
    {
        if ( !play.track ().available || !query.isEmpty () )
            return;
        const auto sources = Sources::read ( prefs, exact && prefs.value ( "lyrics/online", false ).toBool () );
        if ( sources.isEmpty () )
        {
            message ( QStringLiteral ( "没有可用歌词源，请导入本地歌词" ) );
            return;
        }
        automatic = exact;
        query = play.identity ();
        if ( !exact )
            message ( QStringLiteral ( "正在搜索同步歌词…" ) );
        refresh ();
        lookup.search ( play.title (), play.artist (), play.duration (), sources );
    }

    void matches ( const QList<LyricMatch>& items, const QString& error )
    {
        const auto id = std::exchange ( query, {} );
        if ( id.isEmpty () || id != play.identity () || !isVisible () )
            return;
        refresh ();
        if ( automatic )
        {
            auto key = [] ( const QString& value )
            {
                static const QRegularExpression marks ( QStringLiteral ( R"([\s\p{P}\p{Z}])" ) );
                return value.normalized ( QString::NormalizationForm_KC ).toCaseFolded ().remove ( marks );
            };
            const auto title = key ( play.title () ), artist = key ( play.artist () );
            for ( const auto& item : items )
            {
                if ( key ( item.title ) != title || key ( item.artist ) != artist
                     || ( play.duration () && item.duration && qAbs ( play.duration () - item.duration ) > 4000 ) )
                    continue;
                auto document = Document::parse ( item.text );
                if ( !document.timed || document.lines.isEmpty () )
                    continue;
                play.useMatch ( std::move ( document ), item.title, item.artist, item.duration, item.source );
                return;
            }
            message ( items.isEmpty () ? QStringLiteral ( "未匹配到同步歌词，可手动搜索或导入" )
                                        : QStringLiteral ( "找到相近版本，请点搜索歌词选择" ) );
            return;
        }
        results.clear ();
        for ( const auto& item : items )
        {
            const auto title = ( item.title + "  ·  " + item.artist + "   " + item.source ).replace ( '&', "&&" );
            results.addAction ( title, this, [ this, id, item ]
            {
                if ( play.identity () != id )
                    return;
                auto document = Document::parse ( item.text );
                if ( document.lines.isEmpty () )
                    message ( QStringLiteral ( "未能读取歌词" ) );
                else
                    play.useMatch ( std::move ( document ), item.title, item.artist, item.duration, item.source );
            } );
            if ( results.actions ().size () == 12 )
                break;
        }
        if ( results.isEmpty () )
        {
            message ( error.isEmpty () ? QStringLiteral ( "没有匹配结果，可拖入本地歌词" ) : error );
            return;
        }
        message ( {} );
        results.popup ( mapToGlobal ( QPoint ( ( width () - results.sizeHint ().width () ) / 2, 80 ) ) );
    }

public:
    explicit Sheet ( const QString& path )
        : QWidget ( nullptr, layer )
        , prefs ( path, QSettings::IniFormat )
        , look ( Style::read ( prefs ) )
        , play ( prefs )
        , canvas ( play, look, this )
        , status ( this )
        , back ( actionIcon ( "chevron-down" ), QStringLiteral ( "收起歌词" ), this )
        , load ( QStringLiteral ( "导入歌词" ), this )
        , search ( QStringLiteral ( "搜索歌词" ), this )
        , translate ( QStringLiteral ( "译文" ), this )
        , follow ( QStringLiteral ( "回到当前行" ), this )
        , results ( this )
    {
        prepare ( *this, QStringLiteral ( "AstraLyrics · 同步歌词" ) );
        setAcceptDrops ( true );
        background.setSource ( {}, look.theme ? look.theme : 1, true );
        settle.setSingleShot ( true );
        settle.setInterval ( 360 );
        connect ( &settle, &QTimer::timeout, this, [ this ]
        {
            if ( isVisible () && play.track ().available && !play.artist ().isEmpty ()
                 && play.document ().lines.isEmpty () && query.isEmpty () )
            {
                attempted = play.identity ();
                findLyrics ( true );
            }
        } );
        clock.setInterval ( 16 );
        clock.setTimerType ( Qt::PreciseTimer );
        connect ( &clock, &QTimer::timeout, &canvas, &Canvas::tick );
        for ( auto* b : { &back, &load, &search, &translate, &follow } )
        {
            b->setCursor ( Qt::PointingHandCursor );
            b->setFont ( textFont ( 13, QFont::DemiBold ) );
            b->setStyleSheet ( "QPushButton { color:white; background:rgba(0,0,0,92); border:0; border-radius:17px; }"
                               "QPushButton:hover { background:rgba(0,0,0,155); }"
                               "QPushButton:checked { color:#161616; background:white; }" );
        }
        translate.setCheckable ( true );
        translate.setChecked ( look.translate );
        status.setTextFormat ( Qt::PlainText );
        status.setAlignment ( Qt::AlignCenter );
        status.setAttribute ( Qt::WA_TransparentForMouseEvents );
        status.setStyleSheet ( "color:white;background:rgba(0,0,0,155);border-radius:15px;" );
        connect ( &back, &QPushButton::clicked, this, [ this ] { dismiss (); } );
        connect ( new QShortcut ( QKeySequence ( Qt::Key_Escape ), this ), &QShortcut::activated, this, [ this ] { dismiss (); } );
        connect ( &load, &QPushButton::clicked, this, &Sheet::openFile );
        connect ( &search, &QPushButton::clicked, this, &Sheet::searchLyrics );
        connect ( &follow, &QPushButton::clicked, &canvas, &Canvas::returnToSong );
        connect ( &translate, &QPushButton::toggled, this, [ this ] ( bool on )
        {
            look.translate = on;
            canvas.resetLayout ();
        } );
        connect ( &canvas, &Canvas::browseChanged, &follow, &QWidget::setVisible );
        connect ( &canvas, &Canvas::searchRequested, this, &Sheet::searchLyrics );
        connect ( &canvas, &Canvas::importRequested, this, &Sheet::openFile );
        connect ( &canvas, &Canvas::resizeLyrics, this, [ this ] ( int delta )
        {
            look.size = qBound ( 18, look.size + delta, 72 );
            canvas.resetLayout ();
        } );
        connect ( &lookup, &LyricsLookup::finished, this, &Sheet::matches );
        connect ( &play, &Playback::notice, this, &Sheet::message );
        connect ( &play, &Playback::changed, this, &Sheet::refresh );
        connect ( &play, &Playback::trackChanged, this, [ this ]
        {
            attempted.clear ();
            settle.stop ();
        } );
        connect ( &play, &Playback::lyricsChanged, this, [ this ]
        {
            query.clear ();
            lookup.cancel ();
            results.hide ();
            message ( {} );
            refresh ();
        } );
        refresh ();
    }

    std::function<void ()> dismiss;

    void sync ( const MediaTrack& track )
    {
        // Playback's existing view model receives the public player position.
        // Never enable the standalone Web API, login or transport in this mode.
        play.connection ().updated ( track );
        if ( isVisible () && track.available && !track.artist.isEmpty () && play.document ().lines.isEmpty ()
             && attempted != play.identity () && !settle.isActive () && query.isEmpty () )
            settle.start ();
        if ( !play.playing () )
            canvas.tick ();
    }

private:
    void showEvent ( QShowEvent* ) override
    {
        refresh ();
        canvas.returnToSong ();
        canvas.tick ();
    }
    void hideEvent ( QHideEvent* ) override
    {
        clock.stop ();
        settle.stop ();
        if ( !query.isEmpty () )
            attempted.clear ();
        results.hide ();
        lookup.cancel ();
        query.clear ();
        message ( {} );
    }
    void closeEvent ( QCloseEvent* event ) override
    {
        event->ignore ();
        dismiss ();
    }
    void dragEnterEvent ( QDragEnterEvent* event ) override
    {
        if ( play.track ().available && event->mimeData ()->hasUrls () )
            for ( const auto& url : event->mimeData ()->urls () )
                if ( url.isLocalFile () && lyricExtensions ().contains ( QFileInfo ( url.toLocalFile () ).suffix ().toLower () ) )
                {
                    event->acceptProposedAction ();
                    break;
                }
    }
    void dropEvent ( QDropEvent* event ) override
    {
        if ( !play.track ().available )
            return;
        for ( const auto& url : event->mimeData ()->urls () )
            if ( url.isLocalFile () && lyricExtensions ().contains ( QFileInfo ( url.toLocalFile () ).suffix ().toLower () ) )
            {
                play.openLyrics ( url.toLocalFile () );
                event->acceptProposedAction ();
                break;
            }
    }
    void resizeEvent ( QResizeEvent* ) override
    {
        const int margin = qMax ( 16, ( width () - 880 ) / 2 );
        canvas.setGeometry ( margin, 72, width () - 2 * margin, height () - 88 );
        back.setGeometry ( 20, 17, 116, 34 );
        load.setGeometry ( width () - 112, 17, 92, 34 );
        search.setGeometry ( width () - 211, 17, 92, 34 );
        translate.setGeometry ( width () - 280, 17, 62, 34 );
        follow.setGeometry ( width () / 2 - 70, height () - 54, 140, 34 );
        status.setGeometry ( width () / 2 - 195, height () - 48, 390, 32 );
    }
    void paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHint ( QPainter::Antialiasing );
        QPainterPath clip;
        clip.addRoundedRect ( QRectF ( rect () ), 9, 9 );
        p.setClipPath ( clip );
        background.paint ( p, rect (), 0, false );
        p.setPen ( white ( .96 ) );
        if ( !play.track ().available || ( automatic && !query.isEmpty () && play.document ().lines.isEmpty () ) )
        {
            p.setFont ( textFont ( 22, QFont::DemiBold ) );
            p.drawText ( rect (), Qt::AlignCenter, play.track ().available ? QStringLiteral ( "正在匹配同步歌词…" )
                                                                          : QStringLiteral ( "等待 Spotify 播放" ) );
            return;
        }
        const int room = width () - ( play.document ().lines.isEmpty () ? 178 : 438 );
        if ( room > 110 )
        {
            p.setFont ( textFont ( 16, QFont::DemiBold ) );
            p.drawText ( QRect ( 154, 9, room, 26 ), Qt::AlignVCenter | Qt::AlignLeft,
                         p.fontMetrics ().elidedText ( play.title (), Qt::ElideRight, room ) );
            p.setFont ( textFont ( 13 ) );
            p.setPen ( white ( .76 ) );
            const auto source = play.lyricPath ().isEmpty () ? play.lyricSource () : QStringLiteral ( "本地歌词" );
            const auto detail = play.artist () + ( source.isEmpty () ? QString () : "   ·   " + source );
            p.drawText ( QRect ( 154, 36, room, 21 ), Qt::AlignVCenter | Qt::AlignLeft,
                         p.fontMetrics ().elidedText ( detail, Qt::ElideRight, room ) );
        }
    }
};


bool openOfficial ()
{
    const auto window = reinterpret_cast<HWND> ( spotifyWindow () );
    if ( window && IsWindowVisible ( window ) )
    {
        if ( IsIconic ( window ) )
            ShowWindowAsync ( window, SW_RESTORE );
        SetForegroundWindow ( window );
        return true;
    }
    return QDesktopServices::openUrl ( QUrl ( "spotify:" ) );
}

class MusicRow final : public QWidget
{
    QRect first;
    QColor top, bottom;
    QElapsedTimer sampled;

public:
    MusicRow () : QWidget ( nullptr, layer | Qt::WindowDoesNotAcceptFocus )
    {
        prepare ( *this, QStringLiteral ( "AstraLyrics · 全部音乐" ) );
        setAccessibleName ( QStringLiteral ( "全部音乐" ) );
    }
    void align ( const SpotifyAnchor& anchor )
    {
        const auto box = anchor.allMusic.translated ( -anchor.filters.topLeft () );
        if ( box == first && isVisible () && sampled.isValid () && sampled.elapsed () < 900 )
            return;
        first = box;
        const auto r = anchor.filters;
        // Sample only the two plain background pixels just outside the chips.
        const int x = r.left () - 3;
        POINT pt{ x, r.center ().y () };
        sampled.start ();
        if ( GetAncestor ( WindowFromPoint ( pt ), GA_ROOT ) == reinterpret_cast<HWND> ( anchor.window ) )
        {
            HDC screen = GetDC ( nullptr );
            if ( screen )
            {
                auto color = [ screen, x ] ( int y )
                {
                    const auto rgb = GetPixel ( screen, x, y );
                    return rgb == CLR_INVALID ? QColor ( "#202020" ) : QColor ( GetRValue ( rgb ), GetGValue ( rgb ), GetBValue ( rgb ) );
                };
                top = color ( r.top () );
                bottom = color ( r.bottom () );
                ReleaseDC ( nullptr, screen );
            }
        }
        update ();
    }
private:
    void paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHint ( QPainter::Antialiasing );
        QLinearGradient bg ( 0, 0, 0, height () );
        bg.setColorAt ( 0, top.isValid () ? top : QColor ( "#202020" ) );
        bg.setColorAt ( 1, bottom.isValid () ? bottom : QColor ( "#202020" ) );
        p.fillRect ( rect (), bg );
        const auto d = devicePixelRatioF ();
        const QRectF pill ( first.x () / d, first.y () / d, first.width () / d, first.height () / d );
        p.setPen ( Qt::NoPen );
        p.setBrush ( Qt::white );
        p.drawRoundedRect ( pill, pill.height () / 2, pill.height () / 2 );
        p.setPen ( Qt::black );
        p.setFont ( textFont ( qRound ( pill.height () * .44 ), QFont::Medium ) );
        p.drawText ( pill, Qt::AlignCenter, QStringLiteral ( "全部" ) );
    }
};

class Desktop final : public QObject
{
    SpotifyAnchor anchor;
    LyricIcon icon;
    MusicRow music;
    Sheet sheet;
    std::atomic_bool expanded{ false };
    QTimer position;
    std::unique_ptr<QThread> worker;

    void display ()
    {
        const HWND owner = reinterpret_cast<HWND> ( anchor.window );
        const HWND active = GetForegroundWindow ();
        DWORD pid = 0;
        GetWindowThreadProcessId ( active, &pid );
        RECT bounds{};
        const bool foreground = active == owner || pid == GetCurrentProcessId ();
        const bool visible = owner && IsWindowVisible ( owner ) && !IsIconic ( owner )
            && GetWindowRect ( owner, &bounds )
            && anchor.bounds == QRect ( bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top );
        if ( !visible )
        {
            icon.hide ();
            music.hide ();
            sheet.hide ();
            return;
        }
        // Owned windows naturally follow the Spotify window behind other apps.
        // Never raise a new surface over an unrelated foreground window.
        if ( !foreground )
            return;
        POINT cursor{};
        GetCursorPos ( &cursor );
        icon.highlight ( expanded, anchor.button.contains ( cursor.x, cursor.y ) );
        place ( icon, anchor.button, owner );
        if ( expanded && !anchor.button.isEmpty () )
        {
            music.hide ();
            place ( sheet, anchor.content, owner );
        }
        else
        {
            sheet.hide ();
            if ( !anchor.filters.isEmpty () )
                music.align ( anchor );
            place ( music, anchor.filters, owner );
        }
    }

public:
    explicit Desktop ( const QString& path ) : sheet ( path )
    {
        sheet.dismiss = [ this ]
        {
            expanded = false;
            display ();
            if ( anchor.window )
                SetForegroundWindow ( reinterpret_cast<HWND> ( anchor.window ) );
        };
        connect ( &icon, &QAbstractButton::clicked, this, [ this ]
        {
            if ( expanded )
                sheet.dismiss ();
            else
            {
                SetForegroundWindow ( reinterpret_cast<HWND> ( anchor.window ) );
                expanded = true;
                display ();
            }
        } );
        connect ( &position, &QTimer::timeout, this, &Desktop::display );
        worker.reset ( watchSpotify ( this, expanded, [ this ] ( SpotifyAnchor value )
        {
            if ( value.window != anchor.window )
                expanded = false;
            anchor = std::move ( value );
            if ( expanded && !anchor.content.isEmpty () )
                sheet.sync ( anchor.track );
            display ();
            if ( anchor.button.isEmpty () && anchor.filters.isEmpty () )
                position.stop ();
            else if ( !position.isActive () )
                position.start ( 65 );
        } ) );
        worker->start ();
    }

    ~Desktop () override
    {
        worker->requestInterruption ();
        worker->wait ();
    }
};
} // namespace

int runSpotifyDesktop ( const QString& settingsPath )
{
    if ( !openOfficial () )
    {
        QMessageBox::information ( nullptr, "Astra Lyrics", QStringLiteral ( "请先安装或打开 Spotify 桌面客户端。" ) );
        return 1;
    }
    const HANDLE instance = CreateMutexW ( nullptr, FALSE, L"Local\\AstraLyrics.SpotifyDesktop" );
    if ( !instance )
        return 1;
    if ( GetLastError () == ERROR_ALREADY_EXISTS )
    {
        CloseHandle ( instance );
        return 0;
    }
    qApp->setQuitOnLastWindowClosed ( false );
    QMenu menu;
    menu.addAction ( QStringLiteral ( "打开 Spotify" ), [] { openOfficial (); } );
    menu.addSeparator ();
    menu.addAction ( QStringLiteral ( "退出 AstraLyrics" ), qApp, &QApplication::quit );
    QSystemTrayIcon tray ( QApplication::windowIcon () );
    tray.setToolTip ( QStringLiteral ( "AstraLyrics · Spotify 歌词" ) );
    tray.setContextMenu ( &menu );
    QObject::connect ( &tray, &QSystemTrayIcon::activated, [] ( QSystemTrayIcon::ActivationReason reason )
    {
        if ( reason == QSystemTrayIcon::Trigger )
            openOfficial ();
    } );
    tray.show ();
    Desktop desktop ( settingsPath );
    const auto code = QApplication::exec ();
    CloseHandle ( instance );
    return code;
}
} // namespace Lyrics
