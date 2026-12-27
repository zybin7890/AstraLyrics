#include "searchview.h"

#include "document.h"

#include <algorithm>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>

namespace Lyrics
{
namespace
{
enum class Layout
{
    Hero,
    Song,
    Artist,
    Album,
    Playlist
};

QString subtitle ( const SpotifyItem& item, Layout layout )
{
    const bool artist   = item.uri.startsWith ( "spotify:artist:" );
    const bool album    = item.uri.startsWith ( "spotify:album:" );
    const bool playlist = item.uri.startsWith ( "spotify:playlist:" );
    if ( artist )
        return QStringLiteral ( "艺人" );
    if ( layout == Layout::Song )
        return item.artist;
    QStringList parts;
    if ( playlist && ( layout == Layout::Hero || item.artist.isEmpty () ) )
        parts << QStringLiteral ( "歌单" );
    else if ( layout == Layout::Hero )
        parts << ( album ? QStringLiteral ( "专辑" ) : QStringLiteral ( "歌曲" ) );
    else if ( !item.releaseDate.isEmpty () )
        parts << item.releaseDate.left ( 4 );
    if ( !item.artist.isEmpty () )
        parts << item.artist;
    if ( playlist && item.trackCount >= 0 )
        parts << QStringLiteral ( "%1 项" ).arg ( item.trackCount );
    return parts.join ( QStringLiteral ( "  ·  " ) );
}
} // namespace

class SearchTile final : public QAbstractButton
{
public:
    SearchTile ( const SpotifyItem& entry, Layout style, Style& theme, QWidget* parent )
        : QAbstractButton ( parent )
        , item ( entry )
        , layout ( style )
        , look ( theme )
    {
        setCursor ( Qt::PointingHandCursor );
        setFocusPolicy ( Qt::StrongFocus );
        setContextMenuPolicy ( Qt::CustomContextMenu );
        const auto description = subtitle ( item, layout );
        setAccessibleName ( item.title + " " + description );
        setToolTip ( item.title + "\n" + description + ( item.album.isEmpty () ? QString () : "\n" + item.album ) );
        if ( style == Layout::Song )
        {
            menu = new QToolButton ( this );
            menu->setAccessibleName ( QStringLiteral ( "更多操作 · " ) + item.title );
            menu->setToolTip ( QStringLiteral ( "更多操作    Shift+F10" ) );
            menu->setCursor ( Qt::PointingHandCursor );
            menu->setFocusPolicy ( Qt::NoFocus );
            menu->setIconSize ( { 18, 18 } );
            menu->setStyleSheet (
                "QToolButton{background:transparent;border:0;border-radius:15px;}"
                "QToolButton:hover{background:rgba(127,146,138,70);}"
            );
            connect (
                menu,
                &QToolButton::clicked,
                this,
                [ this ]
                {
                    emit customContextMenuRequested ( menu->geometry ().bottomLeft () );
                }
            );
            if ( !item.artists.isEmpty () )
            {
                credit = new QToolButton ( this );
                credit->setFont ( textFont ( 13 ) );
                credit->setCursor ( Qt::PointingHandCursor );
                credit->setFocusPolicy ( Qt::NoFocus );
                credit->setToolButtonStyle ( Qt::ToolButtonTextOnly );
                credit->setAccessibleName ( QStringLiteral ( "查看艺人 · " ) + item.artist );
                credit->setToolTip ( credit->accessibleName () );
            }
        }
    }
    SpotifyItem  item;
    QImage       image;
    Layout       layout;
    Style&       look;
    QToolButton *menu = nullptr, *credit = nullptr;
    void         restyle ()
    {
        if ( menu )
        {
            QPixmap icon ( 36, 36 );
            icon.fill ( Qt::transparent );
            QPainter p ( &icon );
            drawGlyph ( p, "ellipsis", icon.rect (), look.light ? QColor ( "#253b34" ) : white ( .8 ) );
            p.end ();
            icon.setDevicePixelRatio ( 2 );
            menu->setIcon ( QIcon ( icon ) );
        }
        if ( credit )
            credit->setStyleSheet ( QStringLiteral (
                "QToolButton{color:%1;background:transparent;border:0;padding:0;}"
                "QToolButton:hover{color:%2;text-decoration:underline;}"
            )
                    .arg ( look.light ? "#42554d" : "#b4c2bb", look.light ? "#046536" : "#9affcf" ) );
        update ();
    }

protected:
    void resizeEvent ( QResizeEvent* event ) override
    {
        QAbstractButton::resizeEvent ( event );
        if ( menu )
            menu->setGeometry ( width () - 34, ( height () - 30 ) / 2, 30, 30 );
        if ( credit )
        {
            const auto label =
                credit->fontMetrics ().elidedText ( item.artist, Qt::ElideRight, qMax ( 0, width () - 157 ) );
            credit->setGeometry ( 59, 27, credit->fontMetrics ().horizontalAdvance ( label ) + 4, 22 );
            credit->setText ( QString ( label ).replace ( "&", "&&" ) );
        }
    }
    void enterEvent ( QEnterEvent* event ) override
    {
        QAbstractButton::enterEvent ( event );
        update ();
    }
    void leaveEvent ( QEvent* event ) override
    {
        QAbstractButton::leaveEvent ( event );
        update ();
    }
    void paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHints ( QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing );
        const auto ink    = look.light ? QColor ( "#11291e" ) : QColor ( "#fcfffd" );
        const auto muted  = alpha ( ink, look.light ? .74 : .70 );
        const bool focus  = hasFocus () && window ()->testAttribute ( Qt::WA_KeyboardFocusChange );
        const bool active = underMouse () || focus;
        const bool song = layout == Layout::Song, hero = layout == Layout::Hero;
        const bool artist     = item.uri.startsWith ( "spotify:artist:" );
        const bool track      = item.uri.startsWith ( "spotify:track:" );
        const bool horizontal = hero && height () < 160;
        const auto box        = QRectF ( rect () ).adjusted ( 1, 1, -1, -1 );
        p.setPen ( focus ? QPen ( look.light ? QColor ( "#05633c" ) : QColor ( "#99f2ca" ), 2 ) : Qt::NoPen );
        if ( hero )
        {
            QLinearGradient shade ( 0, 0, width (), height () );
            shade.setColorAt ( 0, look.light ? QColor ( "#eafff5" ) : QColor ( "#28483e" ) );
            shade.setColorAt ( 1, look.light ? QColor ( "#b9e8d1" ) : QColor ( "#172a25" ) );
            p.setBrush ( shade );
            p.drawRoundedRect ( box, 15, 15 );
            p.setPen ( Qt::NoPen );
        }
        if ( active )
        {
            p.setBrush ( alpha ( ink, isDown () ? .16 : .085 ) );
            p.drawRoundedRect ( box, hero ? 15 : 9, hero ? 15 : 9 );
        }
        if ( !item.playable && track )
            p.setOpacity ( .6 );
        const int   side  = song ? 42 : horizontal ? 76 : hero ? 108 : width () - 18;
        const int   inset = song ? 7 : horizontal ? 14 : hero ? 22 : 9;
        const QRect cover (
            inset,
            song         ? ( height () - side ) / 2
            : horizontal ? ( height () - side ) / 2
                         : inset,
            side,
            side
        );
        if ( !image.isNull () )
        {
            // Fit artwork intact. Text and transport buttons live outside it.
            const auto fit = image.size ().scaled ( cover.size (), Qt::KeepAspectRatio );
            QRect      target ( QPoint (), fit );
            target.moveCenter ( cover.center () );
            drawCover ( p, target, image, song ? 4 : 8, false );
        }
        else
        {
            p.setPen ( Qt::NoPen );
            p.setBrush ( alpha ( ink, .085 ) );
            p.drawRoundedRect ( cover, 8, 8 );
            const int gap = side / 3;
            drawGlyph (
                p,
                artist                                        ? "mic"
                : track                                       ? "music"
                : item.uri.startsWith ( "spotify:playlist:" ) ? "list-music"
                                                              : "disc-3",
                cover.adjusted ( gap, gap, -gap, -gap ),
                muted
            );
        }
        auto label = [ & ] (
                         const QString& text,
                         int            x,
                         int            y,
                         int            room,
                         int            px,
                         QFont::Weight  weight,
                         QColor         color,
                         bool           end = false
                     )
        {
            if ( room < 8 )
                return;
            p.setFont ( textFont ( px, weight ) );
            p.setPen ( color );
            p.drawText (
                QRect ( x, y, room, px + 9 ),
                Qt::AlignVCenter | ( end ? Qt::AlignRight : Qt::AlignLeft ),
                p.fontMetrics ().elidedText ( text, Qt::ElideRight, room )
            );
        };
        const auto detail = subtitle ( item, layout );
        if ( hero )
        {
            const int x         = horizontal ? cover.right () + 14 : inset;
            const int y         = horizontal ? height () / 2 - 24 : height () - 78;
            const int room      = width () - x - ( horizontal ? 65 : 78 );
            const int titleSize = horizontal ? 19 : room < 211 ? 23 : 27;
            label ( item.title, x, y, room, titleSize, QFont::Bold, ink );
            label ( detail, x, y + titleSize + 9, room, 13, QFont::Medium, muted );
            const auto center =
                QPointF ( width () - ( horizontal ? 34 : 42 ), horizontal ? height () / 2. : height () - 43. );
            const int radius = ( horizontal ? 19 : 22 ) + ( active ? 1 : 0 );
            p.setPen ( Qt::NoPen );
            p.setBrush ( QColor ( "#38e58b" ) );
            p.drawEllipse ( center, qreal ( radius ), qreal ( radius ) );
            drawGlyph (
                p,
                track ? "play" : "chevron-right",
                QRectF ( center.x () - 10, center.y () - 10, 20, 20 ),
                QColor ( "#082619" )
            );
        }
        else if ( song )
        {
            const int  x    = cover.right () + 12;
            const auto time = item.playable ? ( item.duration > 0 ? clockText ( item.duration ) : QString () )
                                            : QStringLiteral ( "不可用" );
            const int  room = width () - x - ( time.isEmpty () ? 43 : 94 );
            label ( item.title, x, 5, room, 14, QFont::DemiBold, ink );
            if ( !credit )
                label ( detail, x, 27, room, 13, QFont::Normal, muted );
            label ( time, width () - 90, 16, 48, 13, QFont::Normal, muted, true );
        }
        else
        {
            label ( item.title, inset, cover.bottom () + 10, side, 15, QFont::DemiBold, ink );
            label ( detail, inset, cover.bottom () + 34, side, 13, QFont::Normal, muted );
        }
    }
};

SearchView::SearchView ( Style& style, SpotifyClient* client, QWidget* parent )
    : QScrollArea ( parent )
    , look ( style )
    , service ( client )
{
    setObjectName ( "searchOverview" );
    setAccessibleName ( QStringLiteral ( "Spotify 综合搜索结果" ) );
    setFrameShape ( QFrame::NoFrame );
    setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
    setWidget ( new QWidget );
    setAutoFillBackground ( false );
    viewport ()->setAutoFillBackground ( false );
    widget ()->setAutoFillBackground ( false );
    setFocusPolicy ( Qt::NoFocus );
    auto section = [ this ] ( const QString& name, int scope, const QString& id )
    {
        auto* heading = new QLabel ( name, widget () );
        heading->setFont ( textFont ( 21, QFont::Bold ) );
        auto* link = new QPushButton ( QStringLiteral ( "查看全部" ), widget () );
        link->setObjectName ( id );
        link->setCursor ( Qt::PointingHandCursor );
        link->setAccessibleName ( QStringLiteral ( "查看全部" ) + name );
        connect (
            link,
            &QPushButton::clicked,
            this,
            [ this, scope ]
            {
                emit more ( scope );
            }
        );
        return Section{ heading, link, {} };
    };
    best      = section ( QStringLiteral ( "最佳匹配" ), AllMusic, "" );
    tracks    = section ( QStringLiteral ( "歌曲" ), Songs, "moreSongs" );
    artists   = section ( QStringLiteral ( "艺人" ), Artists, "moreArtists" );
    albums    = section ( QStringLiteral ( "专辑" ), Albums, "moreAlbums" );
    playlists = section ( QStringLiteral ( "歌单" ), PlaylistSearch, "morePlaylists" );
    delay.setSingleShot ( true );
    delay.setInterval ( 55 );
    connect ( &delay, &QTimer::timeout, this, &SearchView::loadArt );
    connect (
        verticalScrollBar (),
        &QScrollBar::valueChanged,
        this,
        [ this ]
        {
            delay.start ();
        }
    );
}

void SearchView::discard ()
{
    delay.stop ();
    requested.clear ();
    selected.clear ();
    visible.clear ();
    revision    = 0;
    paletteMode = -1;
    for ( auto* section : { &best, &tracks, &artists, &albums, &playlists } )
    {
        qDeleteAll ( section->cards );
        section->cards.clear ();
        section->heading->hide ();
        section->link->hide ();
    }
}

void SearchView::display ( const SpotifyOverview& data, quint64 id )
{
    if ( revision == id )
        return;
    discard ();
    revision = id;
    auto add = [ & ] ( Section& section, const SpotifyPage& page, Layout layout, const QString& name )
    {
        section.hasNext = page.nextOffset > 0;
        for ( const auto& item : page.items )
        {
            auto* card = new SearchTile ( item, layout, look, widget () );
            card->setObjectName ( name + QString::number ( section.cards.size () ) );
            card->installEventFilter ( this );
            if ( card->credit )
            {
                card->credit->setObjectName ( card->objectName () + "Artist" );
                connect (
                    card->credit,
                    &QToolButton::clicked,
                    this,
                    [ this, card ]
                    {
                        card->setFocus ( Qt::MouseFocusReason );
                        emit artistRequested (
                            card->item.artists,
                            card->item.artist,
                            card->mapToGlobal ( card->credit->geometry ().bottomLeft () )
                        );
                    }
                );
            }
            connect (
                card,
                &QAbstractButton::clicked,
                this,
                [ this, card ]
                {
                    emit activated ( card->item );
                }
            );
            connect (
                card,
                &QWidget::customContextMenuRequested,
                this,
                [ this, card ] ( const QPoint& point )
                {
                    emit options ( card->item, card->mapToGlobal ( point ) );
                }
            );
            section.cards.append ( card );
        }
    };
    if ( !data.best.uri.isEmpty () )
        add ( best, { { data.best } }, Layout::Hero, "searchBest" );
    add ( tracks, data.tracks, Layout::Song, "searchSong" );
    add ( artists, data.artists, Layout::Artist, "searchArtist" );
    add ( albums, data.albums, Layout::Album, "searchAlbum" );
    add ( playlists, data.playlists, Layout::Playlist, "searchPlaylist" );
    refreshStyle ();
    layoutResults ();
    verticalScrollBar ()->setValue ( 0 );
}

void SearchView::refreshStyle ()
{
    if ( paletteMode == int ( look.light ) )
        return;
    paletteMode       = int ( look.light );
    const QString fg  = look.light ? "#173228" : "#fafcfb";
    const QString sub = look.light ? "#304d40" : "#bdcbc6";
    for ( auto* s : { &best, &tracks, &artists, &albums, &playlists } )
    {
        s->heading->setStyleSheet ( "color:" + fg + ";background:transparent;" );
        s->link->setStyleSheet (
            "QPushButton{padding:0;font-size:13px;font-weight:600;border-radius:12px;outline:0;"
            "border:1px solid transparent;background:transparent;color:"
            + sub
            + ";}"
              "QPushButton:hover{background:rgba(116,156,139,46);color:"
            + fg
            + ";}"
              "QPushButton:focus{border-color:#5eca97;}"
        );
        for ( auto* card : s->cards )
            card->restyle ();
    }
}

void SearchView::layoutResults ()
{
    const int width = viewport ()->width () - 4;
    if ( width < 190 )
        return;
    int y = 0;
    visible.clear ();
    const bool split  = width >= 650 && !best.cards.isEmpty () && !tracks.cards.isEmpty ();
    const int  column = split ? qBound ( 276, width * 40 / 100, 410 ) : width;
    auto       place  = [ & ] ( Section& s, int x, int w, int count, int height )
    {
        if ( s.cards.isEmpty () && !( &s == &playlists && s.hasNext ) )
            return 0;
        s.heading->setGeometry ( x + 4, y, w - 90, 32 );
        s.heading->show ();
        s.link->setGeometry ( x + w - 72, y + 1, 72, 30 );
        s.link->setVisible ( s.hasNext || s.cards.size () > count );
        if ( s.cards.isEmpty () )
            return 38;
        const bool shelf = &s == &albums || &s == &artists || &s == &playlists;
        const int  span  = shelf ? w / count : w;
        for ( int i = 0; i < s.cards.size (); ++i )
        {
            auto* card = s.cards[ i ];
            if ( i >= count )
            {
                card->hide ();
                continue;
            }
            card->setGeometry ( x + ( shelf ? i * span : 0 ), y + 38 + ( shelf ? 0 : i * height ), span, height );
            card->show ();
            visible.append ( card );
        }
        return 38 + height * ( shelf ? 1 : qMin ( count, int ( s.cards.size () ) ) );
    };
    const int hero = place ( best, 0, column, 1, split ? 224 : 106 );
    if ( !split && hero )
        y += hero + 18;
    const int start = split ? column + 20 : 0;
    const int songs = place ( tracks, start, width - start, 4, 56 );
    if ( songs )
        y += qMax ( songs, split ? hero : 0 ) + 19;
    for ( auto* s : { &artists, &albums, &playlists } )
    {
        const int columns = qBound ( 2, ( width + 12 ) / 150, 8 );
        const int h       = place ( *s, 0, width, columns, width / columns + 52 );
        if ( h )
            y += h + 15;
    }
    widget ()->resize ( width, qMax ( y, viewport ()->height () ) );
    if ( isVisible () )
        delay.start ();
}

void SearchView::loadArt ()
{
    if ( !isVisible () )
        return;
    const QRect viewportRect (
        QPoint ( 0, verticalScrollBar ()->value () - 80 ),
        QSize ( viewport ()->width (), viewport ()->height () + 160 )
    );
    for ( auto* card : std::as_const ( visible ) )
    {
        const auto& url = card->item.imageUrl;
        if ( url.isEmpty () || requested.contains ( url ) || !card->image.isNull ()
             || !viewportRect.intersects ( card->geometry () ) )
            continue;
        requested.insert ( url );
        service->requestCover ( url, card->layout == Layout::Song ? 128 : 384 );
    }
}

void SearchView::receiveCover ( const QString& url, const QImage& image )
{
    for ( auto* s : { &best, &tracks, &artists, &albums, &playlists } )
        for ( auto* card : s->cards )
        {
            if ( card->item.imageUrl == url )
            {
                card->image = image;
                card->update ();
            }
        }
}

void SearchView::resizeEvent ( QResizeEvent* event )
{
    QScrollArea::resizeEvent ( event );
    layoutResults ();
}
void SearchView::showEvent ( QShowEvent* event )
{
    QScrollArea::showEvent ( event );
    layoutResults ();
}

void SearchView::focusResults ( const QString& key )
{
    if ( visible.isEmpty () )
        return;
    for ( auto* card : std::as_const ( visible ) )
        if ( card->objectName () == key )
        {
            card->setFocus ( Qt::TabFocusReason );
            return;
        }
    visible.first ()->setFocus ( Qt::TabFocusReason );
}

bool SearchView::eventFilter ( QObject* watched, QEvent* event )
{
    auto* card = dynamic_cast<SearchTile*> ( watched );
    if ( !card )
        return QScrollArea::eventFilter ( watched, event );
    if ( event->type () == QEvent::FocusIn )
    {
        selected = card->objectName ();
        ensureWidgetVisible ( card, 0, 10 );
    }
    if ( event->type () != QEvent::KeyPress )
        return false;
    const auto* key  = static_cast<QKeyEvent*> ( event );
    const auto  code = key->key ();
    if ( code == Qt::Key_Return || code == Qt::Key_Enter )
    {
        if ( key->modifiers () & Qt::ControlModifier )
        {
            if ( card->item.uri.startsWith ( "spotify:track:" ) )
                emit queued ( card->item );
        }
        else
            card->click ();
        return true;
    }
    if ( code == Qt::Key_Menu || ( code == Qt::Key_F10 && key->modifiers () == Qt::ShiftModifier ) )
    {
        emit options ( card->item, card->mapToGlobal ( card->rect ().center () ) );
        return true;
    }
    if ( key->modifiers () != Qt::NoModifier || visible.isEmpty () )
        return false;
    if ( code == Qt::Key_Home || code == Qt::Key_End )
    {
        ( code == Qt::Key_Home ? visible.first () : visible.last () )->setFocus ( Qt::TabFocusReason );
        return true;
    }
    const bool vertical = code == Qt::Key_Up || code == Qt::Key_Down;
    if ( !vertical && code != Qt::Key_Left && code != Qt::Key_Right )
        return false;
    if ( !best.cards.empty () && !tracks.cards.empty () && best.cards.first ()->height () >= 160 )
    {
        if ( code == Qt::Key_Right && card->layout == Layout::Hero )
        {
            tracks.cards.first ()->setFocus ( Qt::TabFocusReason );
            return true;
        }
        if ( code == Qt::Key_Left && card->layout == Layout::Song )
        {
            best.cards.first ()->setFocus ( Qt::TabFocusReason );
            return true;
        }
    }
    const auto  origin       = card->geometry ().center ();
    SearchTile* candidate    = nullptr;
    int         bestDistance = INT_MAX;
    for ( auto* other : std::as_const ( visible ) )
    {
        const auto area  = other->geometry ();
        const auto diff  = area.center () - origin;
        const int  along = vertical ? diff.y () : diff.x ();
        if ( ( code == Qt::Key_Up || code == Qt::Key_Left ) ? along >= 0 : along <= 0 )
            continue;
        if ( vertical && area.top () <= origin.y () && area.bottom () >= origin.y () )
            continue;
        if ( !vertical && ( area.top () > origin.y () || area.bottom () < origin.y () ) )
            continue;
        const int distance = qAbs ( along ) + ( vertical ? qAbs ( diff.x () ) : qAbs ( diff.y () ) ) * 2;
        if ( distance < bestDistance )
        {
            candidate    = other;
            bestDistance = distance;
        }
    }
    if ( candidate )
        candidate->setFocus ( Qt::TabFocusReason );
    else if ( code == Qt::Key_Up )
        emit focusField ();
    return true;
}
} // namespace Lyrics
