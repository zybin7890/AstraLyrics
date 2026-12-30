#include "window.h"

#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QSet>

namespace Lyrics
{
static int panelCoverSize ( const QRect& panel )
{
    const int side = qMin ( panel.width () - 32, panel.height () - 326 );
    return side >= 116 ? side : 0;
}

static QRect panelCard ( const QRect& panel )
{
    const int side = panelCoverSize ( panel );
    return panel.adjusted ( 12, side ? side + 120 : 48, -12, -12 );
}

void Window::layoutUi ()
{
    const int  w = width (), h = height ();
    const bool compact      = w < 805;
    const bool narrow       = w < 635;
    const bool immersive    = view == View::Apple;
    const bool dashboard    = view == View::Home;
    const bool front        = dashboard && library->page () == Library::Page::Home;
    const bool wideArt      = w >= 790 && h >= 525;
    const bool slim         = h < 644;
    const bool full         = isFullScreen ();
    const bool titleVisible = !full || !hideTools;
    toggle->primary         = !immersive;
    toggle->iconPixels      = immersive ? 37 : 18;
    prev->iconPixels = next->iconPixels = immersive ? 30 : 24;
    translate->green                    = !immersive;
    const int  head                     = full && immersive ? 30 : dashboard ? 62 : 48;
    const int  bottom                   = immersive ? 0 : ( compact ? 103 : 91 );
    const bool sidebarOpen              = dashboard && w >= 965 && !full
        && ( showSidebar || ( !prefs.contains ( "mode/sidebar" ) && w >= 1200 && play.track ().available ) );
    const int  rail                     = immersive || full || narrow ? 0
                                        : ( w < ( sidebarOpen ? 1110 : 910 ) || prefs.value ( "mode/compactRail", false ).toBool () ) ? 72
                                                                                                                                      : 225;
    const int  panelWidth               = sidebarOpen ? qBound ( 292, qRound ( w * .267 ), 398 ) : 0;
    lyricsPanel = sidebarOpen ? QRect ( w - panelWidth - 8, head, panelWidth, h - bottom - head ) : QRect ();
    nowTool->setChecked ( sidebarOpen );
    globalSearch->setVisible ( dashboard && library->page () != Library::Page::Search && w >= 720 );
    auto* sheet = dashboard ? library->homeLyrics ( sidebarOpen ) : nullptr;
    // Reuse the scrolling renderer, its accessibility state and its timing in all four views.
    QWidget* host = sheet ? sheet : this;
    if ( canvas->parentWidget () != host )
    {
        canvas->setParent ( host );
        restoreScroll->setParent ( host );
    }
    canvas->setDocked ( sidebarOpen || sheet );
    frameBar = QRect ( 0, 0, w, head );
    sidebar  = QRect ( 0, 0, rail, h - bottom );
    footer   = QRect ( 0, h - bottom, w, bottom );
    for ( auto* b : stripTools )
        b->inkOpacity = 1.;
    stripTools.clear ();
    if ( !immersive || !wideArt || !play.playing () )
    {
        stripFade.stop ();
        stripOpacity = 1.;
        nearStrip    = false;
        if ( !full || !immersive )
            idle.stop ();
    }
    stripRect   = {};
    elapsedRect = {};
    totalRect   = {};
    recent->setShort ( rail < 100 );
    savedAlbums->setShort ( rail < 100 );
    customize->setShort ( !front || rail < 100 );
    customize->leftAlign = front && rail > 100;
    artRect              = {};
    trackRect            = {};
    artistRect           = {};
    QSet<Tool*> shown;
    auto        put = [ & ] ( Tool* control, int x, int y, int width = 36, int height = 36 )
    {
        control->setGeometry ( x, y, width, height );
        shown.insert ( control );
    };
    for ( auto* n : navigation )
        n->setShort ( rail < 100 );
    if ( titleVisible )
    {
        if ( !full )
        {
            put ( closeTool, w - 46, 1, 45, 35 );
            put ( maximize, w - 92, 1, 45, 35 );
            put ( minimize, w - 138, 1, 45, 35 );
        }
        if ( immersive )
        {
            put ( back, 12, 7, 36, 36 );
            put ( menuTool, 52, 7, 36, 36 );
            if ( w > 640 )
                put ( home, 92, 7, 36, 36 );
        }
        else
        {
            put ( menuTool, 11, dashboard ? 12 : 6, 42, 36 );
            if ( dashboard )
            {
                if ( w >= 720 )
                {
                    const int left  = rail > 100 ? rail + 20 : 74;
                    const int bound = w - ( full ? 178 : 316 );
                    if ( library->page () != Library::Page::Home )
                        put ( back, left, 10, 42, 42 );
                    const int homeX = qMax ( library->page () == Library::Page::Home ? left : left + 46, w / 2 - 242 );
                    if ( !rail || w >= 965 )
                        put ( home, homeX, 10, 42, 42 );
                    const int inputX = homeX + ( rail && w < 965 ? 0 : 51 );
                    globalSearch->setGeometry ( inputX, 13, qMin ( 433, bound - inputX ), 36 );
                }
                else if ( library->page () != Library::Page::Home )
                    put ( back, 58, 12, 36, 36 );
            }
            else
                put ( back, qMax ( 58, rail + 15 ), 6, 36, 36 );
            if ( !dashboard && w > 730 )
            {
                int x = qMax ( 100, rail + 58 );
                for ( auto* button : { translate, offset, edit, share, desktop, island } )
                {
                    put ( button, x, 6, 35, 35 );
                    x += 38;
                }
            }
            if ( dashboard )
            {
                const int right = w - ( full ? 14 : 151 );
                const int room  = right - ( library->page () == Library::Page::Home ? 61 : 102 );
                const int span  = qMin ( 153, qMin ( room, account->sizeHint ().width () + 8 ) );
                put ( account, right - span, 11, span, 40 );
            }
            if ( !dashboard && w < 731 )
            {
                put ( translate, 100, 6, 35, 35 );
                put ( edit, 140, 6, 35, 35 );
            }
        }
    }
    if ( rail > 0 )
    {
        const int left = rail > 100 ? 14 : 16, rowH = 43;
        const int railTop = head + 8;
        put ( libraryToggle, left, railTop, 40, 39 );
        const int first = railTop + 54;
        for ( int i = 0; i < 4; ++i )
            put ( navigation[ i ], left, first + i * rowH, rail - left - 7, 40 );
        if ( first + 4 * rowH + 41 <= h - bottom - 5 )
            put ( recent, left, first + 4 * rowH, rail - left - 7, 40 );
        if ( first + 5 * rowH + 41 <= h - bottom - 5 )
            put ( savedAlbums, left, first + 5 * rowH, rail - left - 7, 40 );
        const int links = first + 6 * rowH + 57;
        if ( rail > 100 )
            for ( int i = 0; i < pins.size () && links + i * 39 + 38 < h - bottom - 60; ++i )
                put ( pins[ i ], 16, links + i * 39, rail - 24, 38 );
        if ( h - bottom > first + 6 * rowH + 54 )
        {
            if ( front && rail > 100 )
                put ( customize, left, h - bottom - 49, rail - left - 7, 38 );
            else
                put ( customize, 18, h - bottom - 47 );
            if ( !front && rail > 100 )
            {
                put ( import, 67, h - bottom - 47 );
                put ( desktop, 116, h - bottom - 47 );
                put ( island, 165, h - bottom - 47 );
            }
        }
    }
    else if ( narrow && dashboard )
    {
        for ( int i = 0; i < 4; ++i )
            put ( navigation[ i ], ( w - 270 ) / 2 + i * 46, 51, 40, 35 );
        put ( recent, ( w - 270 ) / 2 + 184, 51, 40, 35 );
        put ( savedAlbums, ( w - 270 ) / 2 + 230, 51, 40, 35 );
    }

    if ( immersive && wideArt )
    {
        const int  pane   = qRound ( w * .47 );
        const bool volume = ( service->connected () || service->soloistActive () )
                         && play.mode () == Playback::Mode::Follow && h >= 705;
        const int  below  = ( slim ? 179 : 212 ) + ( volume ? 46 : 0 );
        const int  side =
            qMax ( 160, qMin ( qMin ( pane - qRound ( w * .115 ), h - below - ( full ? 60 : 88 ) ), 610 ) );
        const int cx         = qRound ( w * .246 );
        const int top        = ( h - side - below ) / 2 + ( full ? 0 : 7 );
        artRect              = QRect ( cx - side / 2, top, side, side );
        const int afterCover = artRect.bottom () + ( slim ? 13 : 21 );
        trackRect            = QRect ( artRect.x (), afterCover, side - 46, slim ? 29 : 35 );
        artistRect           = QRect ( artRect.x (), trackRect.bottom () + 1, side - 46, slim ? 24 : 28 );
        put ( dots, artRect.right () - 33, afterCover + 9, 35, 35 );
        const int barY = artistRect.bottom () + ( slim ? 6 : 13 );
        seek->setGeometry ( artRect.x () - 5, barY, side + 10, 21 );
        elapsedRect = QRect ( artRect.x (), barY + 17, 75, 21 );
        totalRect   = QRect ( artRect.right () - 73, barY + 17, 74, 21 );
        int buttonY = barY + ( slim ? 39 : 46 );
        put ( prev, cx - 100, buttonY + 5, 44, 44 );
        put ( toggle, cx - 27, buttonY, 54, 54 );
        put ( next, cx + 56, buttonY + 5, 44, 44 );
        if ( volume )
        {
            put ( mute, artRect.x () - 5, buttonY + 67, 34, 34 );
            loudness->setGeometry ( artRect.x () + 35, buttonY + 73, side - 76, 22 );
            put ( connectTool, artRect.right () - 31, buttonY + 67, 34, 34 );
        }
        loudness->setVisible ( volume );
        const int x      = pane;
        const int margin = qRound ( w * .044 );
        const int y      = full ? 12 : 37;
        canvas->setGeometry ( x, y, w - x - margin, h - y - 74 );
        const int count = canvas->width () >= 385 ? 8 : 6;
        const int span  = 37 * count + 14;
        stripRect       = QRect ( canvas->geometry ().center ().x () - span / 2, h - ( full ? 74 : 67 ), span, 44 );
        int toolX       = stripRect.x () + 8;
        for ( auto* b : { translate, offset, edit, desktop, island, share, customize, fullscreen } )
        {
            if ( count == 6 && ( b == island || b == share ) )
                continue;
            stripTools.append ( b );
            b->inkOpacity = stripOpacity;
            put ( b, toolX, stripRect.y () + 4, 35, 35 );
            toolX += 37;
        }
        if ( play.playing () && !idle.isActive () && stripOpacity == 1.
             && stripFade.state () != QAbstractAnimation::Running )
            idle.start ();
    }
    else if ( immersive )
    {
        const int margin = qBound ( 18, w / 17, 48 );
        const int tile   = slim ? 46 : 66;
        const int top    = full ? 39 : 49;
        artRect          = QRect ( margin, top, tile, tile );
        trackRect        = QRect ( artRect.right () + 15, top + tile / 2 - 25, w - artRect.right () - margin - 55, 28 );
        artistRect       = QRect ( trackRect.left (), trackRect.bottom (), trackRect.width (), 23 );
        put ( dots, w - margin - 36, top + tile / 2 - 18 );
        canvas->setGeometry ( margin - 12, artRect.bottom () + 11, w - margin * 2 + 24, h - artRect.bottom () - 130 );
        seek->setGeometry ( margin, h - 120, w - margin * 2, 23 );
        elapsedRect = QRect ( margin + 6, h - 100, 68, 19 );
        totalRect   = QRect ( w - margin - 75, h - 100, 68, 19 );
        put ( prev, w / 2 - 84, h - 72, 36, 40 );
        put ( toggle, w / 2 - 24, h - 76, 48, 48 );
        put ( next, w / 2 + 48, h - 72, 36, 40 );
        put ( translate, margin, h - 70 );
        put ( fullscreen, w - margin - 36, h - 70 );
        if ( w >= 510 )
        {
            put ( desktop, margin + 42, h - 70 );
            put ( offset, w - margin - 79, h - 70 );
        }
        loudness->hide ();
    }
    else
    {
        const int y         = h - bottom;
        const int navHeight = narrow && dashboard ? 94 : head;
        if ( dashboard )
        {
            const int x   = rail + 8;
            const int end = sidebarOpen ? lyricsPanel.left () - 8 : w - 8;
            library->setGeometry ( x, navHeight, end - x, h - bottom - navHeight );
            library->show ();
            if ( sheet )
            {
                // Keep a comfortable reading column on wide desktop displays.
                const int inset = qMax ( 0, qMax ( ( sheet->width () - 490 ) / 4, ( sheet->width () - 780 ) / 2 ) );
                canvas->setGeometry ( sheet->rect ().adjusted ( inset, 0, -inset, 0 ) );
            }
            if ( sidebarOpen )
            {
                const auto r = lyricsPanel;
                put ( hidePanel, r.right () - 39, r.top () + 7, 33, 33 );
                put ( expandPanel, r.right () - 73, r.top () + 7, 33, 33 );
                put ( translate, r.right () - 107, r.top () + 7, 33, 33 );
                canvas->setGeometry ( panelCard ( r ).adjusted ( 3, 36, -3, -5 ) );
            }
        }
        else
        {
            const int area = w - rail, space = qMax ( 0, ( area - 920 ) / 2 );
            int       x     = rail + space + qRound ( area * .04 );
            int       width = area - space * 2 - qRound ( area * .08 );
            canvas->setGeometry ( x, head + 3, width, h - bottom - head - 6 );
        }
        if ( !compact )
        {
            const int tile      = 57;
            const int center    = w / 2;
            const int timeline  = qBound ( 238, qRound ( w * .352 ), 660 );
            const int left      = center - timeline / 2;
            artRect             = QRect ( 17, y + ( bottom - tile ) / 2, tile, tile );
            const int  room     = left - 150;
            const bool favorite = !currentUri.isEmpty () && room >= 122;
            trackRect           = QRect ( 88, y + 22, qMax ( 70, room - ( favorite ? 36 : 0 ) ), 25 );
            if ( favorite )
                put ( heart, trackRect.right () + 4, y + 28, 32, 34 );
            artistRect = QRect ( 88, y + 47, trackRect.width (), 22 );
            seek->setGeometry ( left, y + 51, timeline, 22 );
            elapsedRect = QRect ( left - 55, y + 50, 50, 24 );
            totalRect   = QRect ( left + timeline + 5, y + 50, 50, 24 );
            put ( mixTool, center - 121, y + 10, 34, 34 );
            put ( prev, center - 70, y + 10, 34, 34 );
            put ( toggle, center - 18, y + 9, 36, 36 );
            put ( next, center + 36, y + 10, 34, 34 );
            put ( repeatTool, center + 87, y + 10, 34, 34 );
            int x = w - 47;
            put ( fullscreen, x, y + 28, 34, 34 );
            const int gap    = x - totalRect.right () - 15;
            const int volume = qMin ( 103, gap - 219 );
            if ( volume >= 43 )
            {
                x -= volume + 6;
                loudness->setGeometry ( x, y + 34, volume, 22 );
                put ( mute, x - 34, y + 28, 33, 34 );
                x -= 36;
            }
            loudness->setVisible ( volume >= 43 );
            for ( auto* button : { apple, connectTool, queueTool, caption, nowTool } )
            {
                if ( button == nowTool && w < 965 )
                    continue;
                x -= 35;
                put ( button, x, y + 28, 33, 34 );
            }
        }
        else
        {
            artRect                = QRect ( 16, y + 12, 45, 45 );
            const int right        = w - 13;
            const int controlsLeft = right - ( w >= 490 ? 255 : 187 );
            trackRect              = QRect ( 74, y + 12, qMax ( 80, controlsLeft - 85 ), 24 );
            artistRect             = QRect ( trackRect.left (), trackRect.bottom (), trackRect.width (), 22 );
            put ( fullscreen, right - 30, y + 16, 30, 35 );
            put ( apple, right - 64, y + 16, 32, 35 );
            put ( caption, right - 132, y + 16, 32, 35 );
            put ( queueTool, right - 98, y + 16, 32, 35 );
            put ( toggle, controlsLeft + ( w >= 490 ? 37 : 0 ), y + 16, 36, 36 );
            if ( w >= 490 )
            {
                put ( prev, controlsLeft, y + 16, 32, 36 );
                put ( next, controlsLeft + 77, y + 16, 31, 36 );
            }
            seek->setGeometry ( 67, y + 68, w - 134, 21 );
            elapsedRect = QRect ( 7, y + 67, 57, 24 );
            totalRect   = QRect ( w - 64, y + 67, 57, 24 );
            loudness->hide ();
        }
    }
    seek->show ();
    canvas->setVisible ( !dashboard || sidebarOpen || sheet );
    library->setVisible ( dashboard );
    for ( auto* b : controls )
        b->setVisible ( shown.contains ( b ) && b->inkOpacity > 0. );
    for ( auto* b : pins )
        b->setVisible ( shown.contains ( b ) );
    if ( restoreScroll )
    {
        const auto lyricRect = canvas->geometry ();
        restoreScroll->setGeometry ( lyricRect.center ().x () - 75, lyricRect.bottom () - 41, 150, 38 );
        restoreScroll->setVisible ( canvas->isVisible () && canvas->browsing () && play.document ().timed );
    }
    if ( toast && toast->isVisible () )
        toast->move ( ( w - toast->width () ) / 2, toast->y () );
    update ();
}

void Window::paintEvent ( QPaintEvent* event )
{
    if ( startPending )
    {
        startPending = false;
        QTimer::singleShot ( 0, this, &Window::afterFirstPaint );
    }
    QPainter p ( this );
    p.setRenderHints ( QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform );
    const bool immersive = view == View::Apple;
    const bool dashboard = view == View::Home;
    const bool compact   = width () < 805;
    if ( immersive )
    {
        sky.paint ( p, rect (), look.animate ? phase : 0, false );
        if ( !stripRect.isEmpty () && stripOpacity > 0. )
        {
            p.save ();
            p.setOpacity ( stripOpacity );
            p.setPen ( QPen ( white ( .10 ), 1 ) );
            p.setBrush ( white ( .055 ) );
            p.drawRoundedRect ( stripRect, 22, 22 );
            p.restore ();
        }
    }
    else
    {
        p.fillRect ( rect (), Qt::black );
        if ( !dashboard )
            sky.paint (
                p,
                QRect ( sidebar.width (), 0, width () - sidebar.width (), height () - footer.height () ),
                0,
                true
            );
        if ( !sidebar.isEmpty () )
        {
            p.setPen ( Qt::NoPen );
            p.setBrush ( QColor ( "#121212" ) );
            const int start = frameBar.height ();
            p.drawRoundedRect ( QRect ( 8, start, sidebar.width () - 8, sidebar.height () - start ), 10, 10 );
            if ( sidebar.width () > 120 )
            {
                p.setFont ( textFont ( 15, QFont::DemiBold ) );
                p.setPen ( white ( .92 ) );
                p.drawText (
                    QRect ( 61, start + 8, 148, 39 ),
                    Qt::AlignLeft | Qt::AlignVCenter,
                    QStringLiteral ( "音乐库" )
                );
                if ( ( !pins.isEmpty () || service->connected () ) && sidebar.height () > start + 414 )
                {
                    p.fillRect ( QRect ( 26, start + 332, sidebar.width () - 46, 1 ), white ( .12 ) );
                    p.setFont ( textFont ( 13, QFont::DemiBold ) );
                    p.setPen ( white ( .66 ) );
                    p.drawText (
                        QRect ( 26, start + 348, 166, 24 ),
                        Qt::AlignLeft | Qt::AlignVCenter,
                        QStringLiteral ( "固定的歌单" )
                    );
                    if ( pins.isEmpty () && sidebar.height () > start + 469 )
                    {
                        p.setFont ( textFont ( 13 ) );
                        p.setPen ( white ( .56 ) );
                        p.drawText (
                            QRect ( 26, start + 376, 180, 51 ),
                            Qt::AlignLeft | Qt::TextWordWrap,
                            QStringLiteral ( "右键点击歌单可固定到这里" )
                        );
                    }
                }
                if ( !windowIcon ().isNull () )
                    windowIcon ().paint ( &p, QRect ( 58, start / 2 - 13, 26, 26 ) );
                p.setPen ( white ( .96 ) );
                p.setFont ( textFont ( 16, QFont::Bold ) );
                p.drawText ( QRect ( 94, 0, 130, start ), Qt::AlignLeft | Qt::AlignVCenter, "Astra Lyrics" );
            }
        }
        if ( !lyricsPanel.isEmpty () )
        {
            const auto r = lyricsPanel;
            p.setPen ( Qt::NoPen );
            p.setBrush ( QColor ( "#121212" ) );
            p.drawRoundedRect ( r, 9, 9 );
            p.setPen ( white ( .96 ) );
            p.setFont ( textFont ( 15, QFont::Bold ) );
            const bool waiting = play.mode () == Playback::Mode::Follow && !play.track ().available;
            const int side = panelCoverSize ( r );
            const QRect heading ( r.left () + 16, r.top (), r.width () - 128, 48 );
            p.drawText ( heading, Qt::AlignVCenter, waiting ? QStringLiteral ( "同步歌词" )
                                                           : QStringLiteral ( "正在播放" ) );
            if ( side )
            {
                drawCover ( p, QRect ( r.center ().x () - side / 2, r.top () + 48, side, side ), album, 8, false );
                const QRect title ( r.left () + 16, r.top () + side + 58, r.width () - 32, 26 );
                p.setFont ( textFont ( 19, QFont::Bold ) );
                p.drawText ( title, Qt::AlignVCenter, p.fontMetrics ().elidedText ( play.title (), Qt::ElideRight, title.width () ) );
                p.setFont ( textFont ( 13 ) );
                p.setPen ( white ( .68 ) );
                p.drawText ( title.translated ( 0, 24 ), Qt::AlignVCenter, p.fontMetrics ().elidedText ( play.artist (), Qt::ElideRight, title.width () ) );
            }
            const auto card = panelCard ( r );
            p.setPen ( Qt::NoPen );
            p.setBrush ( QColor ( waiting ? "#202020" : "#681714" ) );
            p.drawRoundedRect ( card, 8, 8 );
            p.setPen ( white ( .96 ) );
            p.setFont ( textFont ( 14, QFont::Bold ) );
            p.drawText ( QRect ( card.x () + 14, card.y (), card.width () - 28, 40 ),
                         Qt::AlignVCenter, QStringLiteral ( "歌词预览" ) );
        }
        if ( !dashboard && width () > 770 )
        {
            p.setPen ( white ( .65 ) );
            p.setFont ( textFont ( 13, QFont::DemiBold ) );
            const auto status = play.sourceText ();
            p.drawText (
                QRect ( width () - 352, 9, 187, 30 ),
                Qt::AlignRight | Qt::AlignVCenter,
                p.fontMetrics ().elidedText ( status, Qt::ElideMiddle, 180 )
            );
        }
        p.fillRect ( footer, Qt::black );

    }
    if ( !artRect.isEmpty () )
    {
        const bool large = immersive && artRect.width () > 90;
        const auto frame = artRect.adjusted ( -22, -12, 22, 34 );
        if ( event->region ().intersects ( frame ) )
        {
            const auto radius = artRect.width () > 90 ? qBound ( 9., artRect.width () * .04, 20. ) : 5.;
            const auto dpr    = devicePixelRatioF ();
            const auto pixels = QTransform::fromScale ( dpr, dpr ).mapRect ( QRectF ( frame ) ).toAlignedRect ();
            if ( large && qint64 ( pixels.width () ) * pixels.height () <= 4 * 1024 * 1024 )
            {
                // The cover, rounded clip and soft shadow stay fixed as the sky
                // moves. Preserve the original subpixel offset on scaled displays.
                const auto origin = QPointF ( pixels.topLeft () ) / dpr;
                if ( coverLayer.isNull () || coverBounds != frame || coverLayer.devicePixelRatio () != dpr )
                {
                    coverLayer = QImage ( pixels.size (), QImage::Format_ARGB32_Premultiplied );
                    coverLayer.setDevicePixelRatio ( dpr );
                    coverLayer.fill ( Qt::transparent );
                    QPainter art ( &coverLayer );
                    drawCover ( art, QRectF ( artRect ).translated ( -origin ), album, radius );
                    coverBounds = frame;
                }
                p.drawImage ( origin, coverLayer );
            }
            else if ( dashboard && play.identity ().isEmpty () )
            {
                p.setPen ( Qt::NoPen );
                p.setBrush ( white ( .07 ) );
                p.drawRoundedRect ( artRect, 5, 5 );
                const int pad = artRect.width () / 4;
                drawGlyph ( p, "music", artRect.adjusted ( pad, pad, -pad, -pad ), white ( .56 ) );
            }
            else
                drawCover ( p, artRect, album, radius, artRect.width () > 90 );
        }
        auto draw = [ & ] ( const QRect& r, QString text, int px, QFont::Weight wt, double opacity )
        {
            p.setPen ( white ( opacity ) );
            p.setFont ( textFont ( px, wt ) );
            p.drawText (
                r,
                Qt::AlignVCenter | Qt::AlignLeft,
                p.fontMetrics ().elidedText ( text, Qt::ElideRight, r.width () )
            );
        };
        draw (
            trackRect,
            play.title (),
            large       ? ( height () < 644 ? 20 : 24 )
            : immersive ? 18
                        : 14,
            QFont::DemiBold,
            .99
        );
        QString artist = play.artist ();
        if ( play.mode () != Playback::Mode::Follow )
            artist += ( artist.isEmpty () ? "" : "   ·   " ) + play.sourceText ();
        if ( play.mode () != Playback::Mode::Follow && !immersive
             && QFontMetrics ( textFont ( 12, QFont::Medium ) ).horizontalAdvance ( artist ) > artistRect.width () )
            artist = play.sourceText ();
        draw ( artistRect, artist, large ? ( height () < 644 ? 15 : 17 ) : immersive ? 14 : 12, QFont::Medium, .69 );
    }
    auto duration = play.duration ();
    auto position = seek->isSliderDown () ? duration * seek->value () / seek->maximum () : play.position ();
    p.setFont ( textFont ( immersive ? 13 : 12, QFont::Medium ) );
    p.setPen ( white ( .72 ) );
    auto left  = immersive ? Qt::AlignLeft : compact ? Qt::AlignHCenter : Qt::AlignRight;
    auto right = immersive ? Qt::AlignRight : compact ? Qt::AlignHCenter : Qt::AlignLeft;
    p.drawText ( elapsedRect, left | Qt::AlignVCenter, clockText ( position ) );
    const auto remaining = QStringLiteral ( "−" ) + clockText ( qMax<qint64> ( 0, duration - position ) );
    p.drawText (
        totalRect,
        right | Qt::AlignVCenter,
        duration > 0 ? ( immersive ? remaining : clockText ( duration ) ) : QStringLiteral ( "–:––" )
    );
    if ( !isFullScreen () && !isMaximized () )
    {
        p.setPen ( QPen ( white ( .11 ), 1 ) );
        p.setBrush ( Qt::NoBrush );
        p.drawRect ( rect ().adjusted ( 0, 0, -1, -1 ) );
    }
}
} // namespace Lyrics
