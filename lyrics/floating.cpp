#include "floating.h"

#include "timecode.h"

#include <cmath>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWindow>

namespace Lyrics
{
Floating::Floating ( Kind kind, Playback& player, QSettings& settings, Style& s, QWidget* owner )
    : QWidget ( nullptr, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus )
    , type ( kind )
    , play ( player )
    , prefs ( settings )
    , look ( s )
    , opening ( this, "expansion" )
{
    Q_UNUSED ( owner )
    setAttribute ( Qt::WA_TranslucentBackground );
    setAttribute ( Qt::WA_ShowWithoutActivating );
    setMouseTracking ( true );
    setCursor ( Qt::SizeAllCursor );
    setObjectName ( key () );
    setWindowTitle (
        type == Kind::Desktop  ? QStringLiteral ( "桌面歌词" )
        : type == Kind::Island ? QStringLiteral ( "灵动词岛" )
                               : QStringLiteral ( "任务栏歌词" )
    );
    setAccessibleName ( windowTitle () );
    opening.setDuration ( 235 );
    opening.setEasingCurve ( QEasingCurve::OutCubic );
    auto make = [ & ] ( const QString& glyph, const QString& hint, auto callback )
    {
        auto b     = new Tool ( this, glyph, {}, hint, 16 );
        b->compact = true;
        b->setFocusPolicy ( Qt::NoFocus );
        connect ( b, &QAbstractButton::clicked, this, callback );
        actions << b;
        return b;
    };
    make (
        "monitor",
        QStringLiteral ( "回到主窗口" ),
        [ this ]
        {
            emit restoreRequested ();
        }
    );
    previous = make (
        "skip-back",
        QStringLiteral ( "上一首" ),
        [ this ]
        {
            play.step ( -1 );
        }
    );
    togglePlay = make (
        "play",
        QStringLiteral ( "播放或暂停" ),
        [ this ]
        {
            play.toggle ();
        }
    );
    next = make (
        "skip-forward",
        QStringLiteral ( "下一首" ),
        [ this ]
        {
            play.step ( 1 );
        }
    );
    make (
        "settings",
        QStringLiteral ( "歌词样式" ),
        [ this ]
        {
            emit configureRequested ();
        }
    );
    make (
        "lock",
        QStringLiteral ( "锁定并穿透鼠标，可从主菜单解锁" ),
        [ this ]
        {
            lock ( true );
        }
    );
    make (
        "x",
        QStringLiteral ( "关闭" ),
        [ this ]
        {
            close ();
        }
    );
    connect ( &play, &Playback::changed, this, &Floating::refresh );
    connect ( &play, &Playback::lyricsChanged, this, &Floating::refresh );
    connect ( &play, &Playback::positionReset, this, &Floating::refresh );
    connect (
        &play,
        &Playback::coverChanged,
        this,
        [ this ]
        {
            thumb = coverSquare ( play.cover (), 128 );
            update ();
        }
    );
    thumb = coverSquare ( play.cover (), 128 );
    relocate ();
}

QString Floating::key () const
{
    if ( type == Kind::Desktop )
        return "desktop";
    if ( type == Kind::Island )
        return "island";
    return "dock";
}

void Floating::toggle ()
{
    if ( isVisible () )
        close ();
    else
    {
        relocate ();
        show ();
        refresh ();
        raise ();
    }
}

void Floating::relocate ( bool reset )
{
    const auto last    = prefs.value ( "float/" + key () + "/position" ).toPoint ();
    auto*      monitor = !reset && !last.isNull () ? QGuiApplication::screenAt ( last ) : nullptr;
    if ( !monitor )
        monitor = QGuiApplication::primaryScreen ();
    const auto screen = monitor->availableGeometry ();
    int defaultWidth  = type == Kind::Desktop ? qMin ( 1040, screen.width () - 60 ) : type == Kind::Island ? 406 : 428;
    compactWidth      = qBound (
        270,
        reset ? defaultWidth : prefs.value ( "float/" + key () + "/width", defaultWidth ).toInt (),
        qMax ( 270, screen.width () - 16 )
    );
    if ( reset )
        prefs.remove ( "float/" + key () );
    setExpansion ( 0. );
    QPoint target = last;
    if ( reset || last.isNull () || !QGuiApplication::screenAt ( last ) )
    {
        target = QPoint ( screen.center ().x () - width () / 2, screen.bottom () - height () - 48 );
        if ( type == Kind::Island )
            target.setY ( screen.top () + 9 );
        else if ( type == Kind::Dock )
            target = QPoint ( screen.right () - width () - 8, screen.bottom () - height () - 5 );
    }
    target.setX ( qBound ( screen.left (), target.x (), qMax ( screen.left (), screen.right () + 1 - width () ) ) );
    target.setY ( qBound ( screen.top (), target.y (), qMax ( screen.top (), screen.bottom () + 1 - height () ) ) );
    move ( target );
}

void Floating::savePosition ()
{
    const QPoint anchor (
        pos ().x () + ( width () - compactWidth ) / 2,
        pos ().y () + ( type == Kind::Dock ? height () - 42 : 0 )
    );
    prefs.setValue ( "float/" + key () + "/position", anchor );
    prefs.setValue ( "float/" + key () + "/width", compactWidth );
}

void Floating::lock ( bool enable )
{
    if ( locked == enable )
        return;
    const bool visible = isVisible ();
    locked             = enable;
    hovered            = false;
    opening.stop ();
    setExpansion ( 0 );
    const auto old = geometry ();
    setWindowFlag ( Qt::WindowTransparentForInput, enable );
    setAttribute ( Qt::WA_TransparentForMouseEvents, enable );
    setGeometry ( old );
    if ( visible )
        show ();
    emit lockChanged ( enable );
    if ( enable )
        emit message ( QStringLiteral ( "已锁定，可在主菜单或托盘中解锁" ) );
}

QString Floating::activeText () const
{
    const auto& list = play.document ().lines;
    int         i    = play.currentLine ();
    if ( i < 0 && !list.isEmpty () && !play.document ().timed )
        i = 0;
    if ( i < 0 )
        return play.title ().isEmpty () ? QStringLiteral ( "等待 Spotify 播放" ) : play.title ();
    return list[ i ].text.isEmpty () ? QStringLiteral ( "•   •   •" ) : list[ i ].text;
}

QString Floating::secondaryText () const
{
    const auto& list = play.document ().lines;
    const int   i    = play.currentLine ();
    if ( i >= 0 && look.translate && !list[ i ].translation.isEmpty () )
        return list[ i ].translation;
    if ( i >= 0 && look.phonetic && !list[ i ].phonetic.isEmpty () )
        return list[ i ].phonetic;
    if ( i + 1 < list.size () )
        return list.at ( i + 1 ).text;
    return play.artist ();
}

void Floating::refresh ()
{
    if ( !isVisible () )
        return;
    previous->setEnabled ( play.canPrevious () );
    next->setEnabled ( play.canNext () );
    togglePlay->setGlyph ( play.playing () ? "pause" : "play" );
    togglePlay->setEnabled ( play.canPlay () );
    current = play.currentLine ();
    setAccessibleDescription ( activeText () );
    update ();
}

void Floating::advance ()
{
    if ( current != play.currentLine () )
        refresh ();
    else if ( movingCaption || ( type != Kind::Desktop && look.animate ) || !play.playing () )
        update ();
}

void Floating::animate ( bool expand )
{
    if ( locked )
        return;
    opening.stop ();
    if ( !look.animate || type == Kind::Desktop )
        setExpansion ( expand ? 1. : 0. );
    else
    {
        opening.setStartValue ( progress );
        opening.setEndValue ( expand ? 1. : 0. );
        opening.start ();
    }
}

void Floating::setExpansion ( qreal amount )
{
    progress           = qBound ( 0., amount, 1. );
    const int oldWidth = width (), oldHeight = height ();
    const int wide = type == Kind::Island ? qRound ( 76 * progress ) : 0;
    const int h    = type == Kind::Desktop ? 54 + qRound ( look.floatingSize * 2.45 )
                   : type == Kind::Island  ? qRound ( 52 + 67 * progress )
                                           : qRound ( 42 + 39 * progress );
    resize ( compactWidth + wide, h );
    if ( isVisible () && type != Kind::Desktop )
    {
        const int  newY   = pos ().y () + ( type == Kind::Dock ? oldHeight - h : 0 );
        const auto screen = QWidget::screen ()->availableGeometry ();
        const int  newX   = qBound (
            screen.left (),
            pos ().x () + ( oldWidth - width () ) / 2,
            qMax ( screen.left (), screen.right () + 1 - width () )
        );
        move ( newX, qBound ( screen.top (), newY, qMax ( screen.top (), screen.bottom () + 1 - h ) ) );
    }
    int       x = width () / 2 - actions.size () * 17;
    const int y = type == Kind::Desktop || type == Kind::Dock ? 4 : h - 39;
    for ( auto* b : actions )
    {
        b->setGeometry ( x, y, 33, 31 );
        b->setVisible ( progress > .65 && !locked );
        x += 34;
    }
    update ();
}

void Floating::Caption::prepare ( const QString& text, QFont face, int space, bool allowScroll, bool fit )
{
    if ( width == space && font == face && source == text && scroll == allowScroll )
        return;
    width  = space;
    font   = face;
    source = text;
    scroll = allowScroll;
    // Reuse the shaped glyphs for the highlight, shadow passes and subsequent frames.
    QString display = text;
    display.replace ( '\n', ' ' ).replace ( '\r', ' ' );
    if ( fit )
    {
        const auto span = QFontMetricsF ( face ).horizontalAdvance ( display );
        if ( span > space )
        {
            const int floor = scroll ? qMax ( 16, qRound ( face.pixelSize () * .8 ) ) : 16;
            face.setPixelSize ( qMax ( floor, qFloor ( face.pixelSize () * space / span ) ) );
        }
    }
    if ( !scroll )
        display = QFontMetricsF ( face ).elidedText ( display, Qt::ElideRight, space );
    layout.setText ( display );
    layout.setFont ( face );
    QTextOption options ( Qt::AlignLeft | Qt::AlignAbsolute );
    options.setWrapMode ( QTextOption::NoWrap );
    layout.setTextOption ( options );
    layout.setCacheEnabled ( true );
    layout.beginLayout ();
    auto row = layout.createLine ();
    if ( row.isValid () )
        row.setNumColumns ( display.size () );
    layout.endLayout ();
}

void Floating::paintCaption ( QPainter& p, const QRectF& rect, int size, bool subtitle )
{
    const bool  desktop   = type == Kind::Desktop;
    const int   index     = play.currentLine ();
    const auto* line      = index >= 0 ? &play.document ().lines.at ( index ) : nullptr;
    const bool  timed     = line && !subtitle && look.words && !line->words.isEmpty ();
    const bool  scrolling = timed || ( line && look.animate );
    auto&       cache     = subtitle ? secondary : primary;
    const auto  font      = textFont ( size, subtitle ? QFont::DemiBold : QFont::Bold, look.family );
    cache.prepare (
        subtitle ? secondaryText () : activeText (),
        font,
        qFloor ( rect.width () ),
        scrolling,
        desktop && !subtitle
    );
    if ( !cache.layout.lineCount () )
        return;
    const auto  row      = cache.layout.lineAt ( 0 );
    const qreal span     = row.naturalTextWidth ();
    const qreal overflow = span - rect.width ();
    const auto  now      = play.lyricPosition ();
    const bool  rtl      = cache.layout.text ().isRightToLeft ();
    qreal       cursor   = 0;
    if ( timed )
    {
        // Interpolate across complete cursor boundaries, including surrogate pairs and combining marks.
        const auto pos = line->progress ( now );
        const int  first =
            cache.layout.previousCursorPosition ( qMin ( qFloor ( pos ) + 1, int ( line->text.size () ) ) );
        const int   last     = cache.layout.nextCursorPosition ( first );
        const qreal fraction = qBound ( 0., ( pos - first ) / qMax ( 1, last - first ), 1. );
        cursor = row.cursorToX ( first ) + ( row.cursorToX ( last ) - row.cursorToX ( first ) ) * fraction;
    }
    qreal x = rect.center ().x () - span / 2;
    if ( scrolling && overflow > 0 )
    {
        // LRC timestamps describe an interval, not word timing. Pan the full text without claiming syllable sync.
        const auto hold   = qMin<qint64> ( 520, ( line->end - line->start ) / 8 );
        const auto amount = lyric_fraction ( now, line->start + hold, line->end - hold );
        const auto offset =
            timed ? qBound ( 0., cursor - rect.width () * .52, overflow ) : overflow * ( rtl ? 1. - amount : amount );
        x = rect.left () - offset;
    }
    movingCaption |= line && now < line->end && ( timed || ( scrolling && overflow > 0 ) );
    p.save ();
    p.setClipRect ( rect );
    const QPointF origin ( x, rect.center ().y () - row.height () * .5 );
    const bool    left  = x < rect.left () - .5;
    const bool    right = x + span > rect.right () + .5;
    auto          ink   = [ & ] ( QColor before, QColor after )
    {
        if ( !left && !right && before == after )
            return QPen ( before );
        if ( rtl )
            std::swap ( before, after );
        const qreal low = left ? .05 : 0., high = right ? .95 : 1.;
        const qreal at    = ( x + cursor - rect.left () ) / rect.width ();
        const qreal blend = 5. / rect.width ();
        if ( at <= low )
            before = after;
        else if ( at >= high )
            after = before;
        QLinearGradient gradient ( rect.topLeft (), rect.topRight () );
        if ( left )
            gradient.setColorAt ( 0., alpha ( before, 0 ) );
        gradient.setColorAt ( low, before );
        if ( before != after )
        {
            gradient.setColorAt ( qMax ( low, at - blend ), before );
            gradient.setColorAt ( qMin ( high, at + blend ), after );
        }
        gradient.setColorAt ( high, after );
        if ( right )
            gradient.setColorAt ( 1., alpha ( after, 0 ) );
        return QPen ( QBrush ( gradient ), 1 );
    };
    if ( desktop )
    {
        const auto shadow = alpha ( Qt::black, subtitle ? .85 : .64 );
        p.setPen ( ink ( shadow, shadow ) );
        if ( subtitle )
        {
            for ( int i = -1; i <= 1; ++i )
                row.draw ( &p, origin + QPointF ( i, 1 ) );
        }
        else
            for ( int i = 0; i < 12; ++i )
            {
                const double angle = i * 3.14159265 / 6;
                row.draw ( &p, origin + QPointF ( std::sin ( angle ) * 1.5, std::cos ( angle ) * 1.5 + 1 ) );
            }
    }
    const auto active = subtitle ? white ( .96 ) : desktop ? look.desktopColor : Qt::white;
    p.setPen ( ink ( active, timed ? white ( desktop ? .9 : .50 ) : active ) );
    row.draw ( &p, origin );
    p.restore ();
}

void Floating::paintEvent ( QPaintEvent* )
{
    movingCaption = false;
    QPainter p ( this );
    p.setRenderHints ( QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform );
    p.setCompositionMode ( QPainter::CompositionMode_Source );
    p.fillRect ( rect (), Qt::transparent );
    p.setCompositionMode ( QPainter::CompositionMode_SourceOver );
    const auto area = QRectF ( rect () ).adjusted ( .5, .5, -.5, -.5 );
    if ( type == Kind::Desktop )
    {
        p.setPen ( white ( hovered ? .18 : 0 ) );
        p.setBrush ( alpha ( QColor ( "#080d13" ), hovered ? .70 : ( 100 - look.transparency ) / 165. ) );
        p.drawRoundedRect ( area, 16, 16 );
        paintCaption ( p, QRectF ( 12, 36, width () - 24, look.floatingSize * 1.46 ), look.floatingSize );
        const QRectF r ( 10, 35 + look.floatingSize * 1.46, width () - 20, look.floatingSize * .95 );
        paintCaption ( p, r, qRound ( look.floatingSize * .62 ), true );
        return;
    }
    const bool island = type == Kind::Island;
    const auto radius = island ? 26. : 10.;
    p.setPen ( white ( .10 ) );
    p.setBrush ( island ? QColor ( "#060709" ) : QColor ( 17, 21, 25, 238 ) );
    p.drawRoundedRect ( area, radius, radius );
    const int y    = island ? 9 : height () - 36;
    const int side = island ? 34 : 30;
    drawCover ( p, QRectF ( 10, y, side, side ), thumb, island ? 12 : 5, false );
    const auto middle = y + side * .5;
    paintCaption ( p, QRectF ( side + 20, y - 3, width () - side - 66, side + 6 ), island ? 17 : 15 );
    for ( int i = 0; i < 5; ++i )
    {
        double       wave = play.playing () && look.animate ? std::sin ( play.position () * .010 + i * 1.35 ) * .5 + .5
                                                            : ( i % 2 ? .33 : .09 );
        const double amp  = 2. + wave * 8;
        p.setBrush ( look.desktopColor );
        p.setPen ( Qt::NoPen );
        p.drawRoundedRect ( QRectF ( width () - 36 + i * 4, middle - amp, 2.7, amp * 2. ), 1.4, 1.4 );
    }
    if ( island && progress > .4 )
    {
        p.setOpacity ( .78 * progress );
        paintCaption ( p, QRectF ( 18, 48, width () - 36, 24 ), 13, true );
    }
}

void Floating::enterEvent ( QEnterEvent* e )
{
    hovered = true;
    animate ( true );
    QWidget::enterEvent ( e );
}
void Floating::leaveEvent ( QEvent* e )
{
    hovered = false;
    if ( !moved )
        animate ( false );
    QWidget::leaveEvent ( e );
}
void Floating::mousePressEvent ( QMouseEvent* e )
{
    if ( e->button () == Qt::LeftButton )
    {
        down       = e->globalPosition ().toPoint ();
        dragOffset = down - pos ();
        moved      = false;
    }
}
void Floating::mouseMoveEvent ( QMouseEvent* e )
{
    if ( locked || !e->buttons ().testFlag ( Qt::LeftButton ) )
        return;
    const auto point = e->globalPosition ().toPoint ();
    if ( !moved && ( point - down ).manhattanLength () < QApplication::startDragDistance () )
        return;
    moved = true;
    opening.stop ();
    auto top = point - dragOffset;
    if ( auto* screen = QGuiApplication::screenAt ( point ) )
    {
        const auto bounds = screen->availableGeometry ();
        top.setX ( qBound ( bounds.left (), top.x (), qMax ( bounds.left (), bounds.right () + 1 - width () ) ) );
        top.setY ( qBound ( bounds.top (), top.y (), qMax ( bounds.top (), bounds.bottom () + 1 - height () ) ) );
        if ( type == Kind::Dock && bounds.bottom () - height () - top.y () < 24 )
            top.setY ( bounds.bottom () - height () + 1 );
    }
    move ( top );
}
void Floating::mouseReleaseEvent ( QMouseEvent* e )
{
    if ( e->button () != Qt::LeftButton )
        return;
    if ( moved )
        savePosition ();
    moved = false;
    if ( !hovered )
        animate ( false );
}
void Floating::mouseDoubleClickEvent ( QMouseEvent* e )
{
    if ( e->button () == Qt::LeftButton )
        emit restoreRequested ();
}
void Floating::wheelEvent ( QWheelEvent* e )
{
    const int step = e->angleDelta ().y () > 0 ? 1 : -1;
    if ( type == Kind::Desktop && !e->modifiers ().testFlag ( Qt::ControlModifier ) )
    {
        look.floatingSize = qBound ( 16, look.floatingSize + step * 2, 80 );
        emit styleChanged ();
    }
    else
    {
        compactWidth =
            qBound ( 270, compactWidth + step * 24, qMax ( 270, screen ()->availableGeometry ().width () - 85 ) );
    }
    setExpansion ( progress );
    savePosition ();
    e->accept ();
}
void Floating::contextMenuEvent ( QContextMenuEvent* e )
{
    QMenu menu;
    menu.addAction (
        actionIcon ( "monitor" ),
        QStringLiteral ( "显示主窗口" ),
        this,
        [ this ]
        {
            emit restoreRequested ();
        }
    );
    menu.addAction (
        actionIcon ( "copy" ),
        QStringLiteral ( "复制当前歌词" ),
        this,
        [ this ]
        {
            QApplication::clipboard ()->setText ( activeText () );
        }
    );
    menu.addAction (
        actionIcon ( "settings" ),
        QStringLiteral ( "设置" ),
        this,
        [ this ]
        {
            emit configureRequested ();
        }
    );
    menu.addSeparator ();
    menu.addAction (
        actionIcon ( "lock" ),
        QStringLiteral ( "锁定并穿透鼠标" ),
        this,
        [ this ]
        {
            lock ( true );
        }
    );
    menu.addAction (
        actionIcon ( "rotate-ccw" ),
        QStringLiteral ( "重置位置与宽度" ),
        this,
        [ this ]
        {
            relocate ( true );
        }
    );
    menu.addAction (
        actionIcon ( "x" ),
        QStringLiteral ( "关闭" ),
        this,
        [ this ]
        {
            close ();
        }
    );
    menu.exec ( e->globalPos () );
}
void Floating::closeEvent ( QCloseEvent* e )
{
    savePosition ();
    opening.stop ();
    hovered = false;
    setExpansion ( 0 );
    if ( locked )
        lock ( false );
    e->accept ();
    emit closed ();
}
} // namespace Lyrics
