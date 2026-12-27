#include "library.h"

#include "playlistdialog.h"
#include "searchview.h"

#include <algorithm>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <spotifydata.h>
#include <utility>

namespace Lyrics
{
namespace
{
enum ItemRole
{
    SongTitle = Qt::UserRole + 1,
    Artist,
    Album,
    Duration,
    Available,
    Glyph,
    SongOrder,
    ArtistLink,
    Release,
    SavedAlbum,
    PlaylistOrder,
    SharedTrack
};

QString releaseText ( const SpotifyItem& album )
{
    QStringList parts;
    if ( !album.releaseDate.isEmpty () )
        parts << album.releaseDate.left ( 4 );
    parts
        << ( album.albumType == "single"          ? QStringLiteral ( "单曲 / EP" )
               : album.albumType == "compilation" ? QStringLiteral ( "合辑" )
                                                  : QStringLiteral ( "专辑" ) );
    if ( album.trackCount > 0 )
        parts << QStringLiteral ( "%1 首" ).arg ( album.trackCount );
    return parts.join ( QStringLiteral ( " · " ) );
}

SpotifyItem recordFor ( const SpotifyItem& song )
{
    if ( song.uri.startsWith ( "spotify:album:" ) )
        return song;
    SpotifyItem album{ song.album, song.artist, {}, song.albumUri, song.imageUrl };
    album.artists = song.artists;
    return album;
}

void openSpotifyLink ( const QString& uri )
{
    const auto link = spotify_data::spotifyLink ( uri );
    if ( !link.isEmpty () )
        QDesktopServices::openUrl ( QUrl ( link ) );
}

class MusicRows final : public QStyledItemDelegate
{
    struct Detail
    {
        QRect cover, title, artist, album, duration;
        bool  stacked, compact;
        explicit Detail ( const QRect& box )
        {
            stacked       = box.width () < 570 && box.height () >= 282;
            compact       = !stacked && ( box.width () < 535 || box.height () < 172 );
            const int gap = compact ? 10 : 22;
            const int side =
                stacked ? std::min ( { box.height () - 148, box.width () - 40, 242 } )
                        : std::min ( { box.height () - gap * 2, box.width () * ( compact ? 30 : 40 ) / 100, 304 } );
            const int left = box.left () + ( stacked ? ( box.width () - side ) / 2 : gap );
            const int top  = box.top () + ( box.height () - side - ( stacked ? 126 : 0 ) ) / 2;
            cover          = QRect ( left, top, side, side );
            const int x    = stacked ? box.left () + gap : cover.right () + gap;
            const int y    = stacked ? cover.bottom () + 10 : box.center ().y () - ( compact ? 42 : 62 );
            const int w    = box.right () - x - gap;
            title          = QRect ( x, y, w, compact ? 25 : 42 );
            artist         = QRect ( x, title.bottom () + 1, w, compact ? 20 : 29 );
            album          = QRect ( x, artist.bottom () + 1, w, compact ? 19 : 25 );
            duration       = QRect ( x, album.bottom () + ( compact ? 1 : 7 ), w, compact ? 18 : 22 );
        }
    };
    void paintShared ( QPainter& p, const QStyleOptionViewItem& option, const QModelIndex& index ) const
    {
        const auto      box = option.rect.adjusted ( 1, 1, -1, -1 );
        Detail          layout ( box );
        QLinearGradient wash ( box.topLeft (), box.bottomRight () );
        wash.setColorAt ( 0, QColor ( "#254c41" ) );
        wash.setColorAt ( 1, QColor ( "#152422" ) );
        p.setPen ( option.state & QStyle::State_HasFocus ? QPen ( QColor ( "#83dbb4" ), 1 ) : QPen ( Qt::NoPen ) );
        p.setBrush ( wash );
        p.drawRoundedRect ( box, 12, 12 );
        const auto icon = qvariant_cast<QIcon> ( index.data ( Qt::DecorationRole ) );
        if ( icon.isNull () )
        {
            p.setPen ( Qt::NoPen );
            p.setBrush ( white ( .09 ) );
            p.drawRoundedRect ( layout.cover, 8, 8 );
            const int pad = layout.cover.width () / 3;
            drawGlyph ( p, "music", layout.cover.adjusted ( pad, pad, -pad, -pad ), white ( .8 ) );
        }
        else
            icon.paint ( &p, layout.cover );
        auto label = [ & ] ( int role, const QRect& bounds, int size, QColor ink, QFont::Weight weight = QFont::Normal )
        {
            auto font = textFont ( size, weight );
            font.setUnderline ( role == Artist && index == hoverArtist );
            p.setFont ( font );
            p.setPen ( ink );
            const auto value =
                p.fontMetrics ().elidedText ( index.data ( role ).toString (), Qt::ElideRight, bounds.width () );
            p.drawText ( bounds, layout.stacked ? Qt::AlignCenter : Qt::AlignVCenter | Qt::AlignLeft, value );
        };
        label ( SongTitle, layout.title, layout.compact ? 18 : layout.stacked ? 23 : 30, white (), QFont::Bold );
        label ( Artist, layout.artist, layout.compact ? 14 : 18, QColor ( "#9af1c4" ), QFont::DemiBold );
        label ( Album, layout.album, layout.compact ? 13 : 15, white ( .82 ) );
        label ( Duration, layout.duration, layout.compact ? 12 : 14, white ( .68 ) );
    }

public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize                 tile;
    bool                  artistGrid = false;
    QPersistentModelIndex hoverArtist;
    QSize                 sizeHint ( const QStyleOptionViewItem& opt, const QModelIndex& index ) const override
    {
        if ( index.data ( SharedTrack ).toBool () )
            return index.data ( Qt::SizeHintRole ).toSize ();
        if ( tile.isValid () )
            return tile;
        return index.data ( SongTitle ).isValid () ? QSize ( 100, 64 ) : QStyledItemDelegate::sizeHint ( opt, index );
    }
    QRect artistBox ( const QRect& bounds, const QModelIndex& index ) const
    {
        const auto row = bounds.adjusted ( 1, 2, -1, -2 );
        if ( tile.isValid () )
            return QRect ( row.left () + 11, row.bottom () - ( artistGrid ? 24 : 45 ), row.width () - 22, 20 );
        const int room =
            row.width () - 80
            - ( index.data ( Duration ).toString ().isEmpty () && !index.data ( PlaylistOrder ).isValid () ? 0 : 65 );
        const int span = room >= 375 && !index.data ( Album ).toString ().isEmpty () ? room * 59 / 100 : room;
        return QRect ( row.left () + 66, row.top () + 30, span, 22 );
    }
    bool artistAt ( const QRect& bounds, const QModelIndex& index, const QPoint& point ) const
    {
        if ( !index.data ( ArtistLink ).toBool () )
            return false;
        if ( index.data ( SharedTrack ).toBool () )
        {
            const Detail layout ( bounds.adjusted ( 1, 1, -1, -1 ) );
            auto         box = layout.artist;
            box.setWidth ( qMin (
                box.width (),
                QFontMetrics ( textFont ( layout.compact ? 14 : 18, QFont::DemiBold ) )
                        .horizontalAdvance ( index.data ( Artist ).toString () )
                    + 3
            ) );
            if ( layout.stacked )
                box.moveCenter ( layout.artist.center () );
            return box.contains ( point );
        }
        auto box = artistBox ( bounds, index );
        box.setWidth ( qMin (
            box.width (),
            QFontMetrics ( textFont ( 13 ) ).horizontalAdvance ( index.data ( Artist ).toString () ) + 3
        ) );
        return box.contains ( point );
    }
    void paint ( QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index ) const override
    {
        if ( !index.data ( SongTitle ).isValid () )
        {
            QStyledItemDelegate::paint ( p, opt, index );
            return;
        }
        p->save ();
        p->setRenderHints ( QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform );
        if ( index.data ( SharedTrack ).toBool () )
        {
            paintShared ( *p, opt, index );
            p->restore ();
            return;
        }
        const auto row      = opt.rect.adjusted ( 1, 2, -1, -2 );
        const bool selected = opt.state & QStyle::State_Selected, hover = opt.state & QStyle::State_MouseOver;
        const auto green = QColor ( "#78ebb2" );
        if ( selected || hover )
        {
            if ( opt.state & QStyle::State_HasFocus )
                p->setPen ( QPen ( alpha ( green, .70 ), 1 ) );
            else
                p->setPen ( Qt::NoPen );
            p->setBrush ( selected ? QColor ( "#294439" ) : white ( .075 ) );
            p->drawRoundedRect ( row, 9, 9 );
        }
        const bool grid = tile.isValid ();
        if ( !grid && !index.data ( Available ).toBool () )
            p->setOpacity ( .58 );
        const int   side = grid ? qMax ( 1, row.width () - 22 ) : 44;
        const QRect cover ( row.left () + ( grid ? 11 : 10 ), row.top () + ( grid ? 10 : 8 ), side, side );
        const auto  icon = qvariant_cast<QIcon> ( index.data ( Qt::DecorationRole ) );
        if ( index.data ( SongOrder ).isValid () )
        {
            p->setFont ( textFont ( 15, QFont::Medium ) );
            p->setPen ( selected ? green : white ( .60 ) );
            p->drawText ( cover, Qt::AlignCenter, index.data ( SongOrder ).toString () );
        }
        else if ( !icon.isNull () )
        {
            p->save ();
            QPainterPath clip;
            clip.addRoundedRect ( cover, grid ? 8 : 4, grid ? 8 : 4 );
            p->setClipPath ( clip, Qt::IntersectClip );
            icon.paint ( p, cover );
            p->restore ();
        }
        else
        {
            p->setPen ( Qt::NoPen );
            p->setBrush ( white ( .08 ) );
            p->drawRoundedRect ( cover, 6, 6 );
            const int padding = grid ? side / 3 : 11;
            drawGlyph (
                *p,
                index.data ( Glyph ).toString (),
                cover.adjusted ( padding, padding, -padding, -padding ),
                white ( .76 )
            );
        }
        const auto duration = index.data ( Duration ).toString ();
        const auto order    = index.data ( PlaylistOrder );
        const auto album    = index.data ( Album ).toString ();
        const int  x = cover.right () + 13, right = row.right () - 13;
        const int  room = right - x - ( duration.isEmpty () && !order.isValid () ? 0 : 65 );
        const bool wide = room >= 375 && !album.isEmpty ();
        const int  span = wide ? room * 59 / 100 : room;
        auto       text = [ & ] (
                              QString       value,
                              int           left,
                              int           top,
                              int           width,
                              int           size,
                              QFont::Weight weight,
                              QColor        color,
                              bool          end = false
                          )
        {
            if ( width < 10 )
                return;
            p->setPen ( color );
            p->setFont ( textFont ( size, weight ) );
            p->drawText (
                QRect ( left, top, width, 22 ),
                Qt::AlignVCenter | ( end ? Qt::AlignRight : Qt::AlignLeft ),
                p->fontMetrics ().elidedText ( value, Qt::ElideRight, width )
            );
        };
        if ( grid )
        {
            const bool saved = index.data ( SavedAlbum ).toBool ();
            text (
                index.data ( SongTitle ).toString (),
                cover.left (),
                row.bottom () - ( artistGrid ? 46 : 67 ),
                side - ( saved ? 21 : 0 ),
                15,
                QFont::DemiBold,
                selected ? green : white ()
            );
            if ( saved )
                drawGlyph ( *p, "circle-check", QRectF ( cover.right () - 15, row.bottom () - 64, 16, 16 ), green );
            if ( !artistGrid )
                text (
                    index.data ( Release ).toString (),
                    cover.left (),
                    row.bottom () - 26,
                    side,
                    12,
                    QFont::Normal,
                    white ( .63 )
                );
        }
        else
        {
            text (
                index.data ( SongTitle ).toString (),
                x,
                row.top () + 8,
                span,
                15,
                QFont::DemiBold,
                selected ? green : white ()
            );
            if ( wide )
                text ( album, x + span + 18, row.top () + 19, room - span - 18, 13, QFont::Normal, white ( .71 ) );
            text (
                duration,
                right - 63,
                row.top () + ( order.isValid () ? 8 : 19 ),
                63,
                13,
                QFont::Medium,
                white ( .73 ),
                true
            );
            if ( order.isValid () )
                text (
                    "#" + order.toString (),
                    right - 63,
                    row.top () + ( duration.isEmpty () ? 19 : 30 ),
                    63,
                    12,
                    QFont::Medium,
                    selected ? green : white ( .60 ),
                    true
                );
        }
        auto font = textFont ( 13 );
        font.setUnderline ( index == hoverArtist );
        p->setFont ( font );
        p->setPen ( index == hoverArtist ? green : white ( .75 ) );
        const auto box = artistBox ( opt.rect, index );
        p->drawText (
            box,
            Qt::AlignVCenter | Qt::AlignLeft,
            p->fontMetrics ().elidedText ( index.data ( Artist ).toString (), Qt::ElideRight, box.width () )
        );
        p->restore ();
    }
};

class ResultList final : public QListWidget
{
public:
    explicit ResultList ( QWidget* parent )
        : QListWidget ( parent )
        , rows ( new MusicRows ( this ) )
    {
        setItemDelegate ( rows );
        setMouseTracking ( true );
    }
    QString                                    icon, prompt;
    std::function<void ( int, const QPoint& )> visitArtist;
    void                                       setGallery ( bool on, bool artistGrid = false )
    {
        rows->artistGrid = artistGrid;
        if ( on == ( viewMode () == IconMode ) )
        {
            if ( on )
                updateGrid ();
            return;
        }
        setViewMode ( on ? IconMode : ListMode );
        setMovement ( Static );
        setResizeMode ( Adjust );
        setWrapping ( on );
        setSelectionRectVisible ( false );
        if ( on )
            updateGrid ();
        else
        {
            rows->tile = {};
            setGridSize ( {} );
        }
    }

protected:
    void keyPressEvent ( QKeyEvent* event ) override
    {
        // Holding Enter while submitting a link must not play the result when it gains focus.
        if ( event->isAutoRepeat () && ( event->key () == Qt::Key_Return || event->key () == Qt::Key_Enter )
             && currentItem () && currentItem ()->data ( SharedTrack ).toBool () )
            return;
        QListWidget::keyPressEvent ( event );
    }
    void resizeEvent ( QResizeEvent* event ) override
    {
        QListWidget::resizeEvent ( event );
        if ( viewMode () == IconMode )
            updateGrid ();
        else if ( count () == 1 && item ( 0 )->data ( SharedTrack ).toBool () )
            item ( 0 )->setSizeHint ( QSize ( 100, qMax ( 108, viewport ()->height () - 1 ) ) );
    }
    void mouseMoveEvent ( QMouseEvent* event ) override
    {
        QListWidget::mouseMoveEvent ( event );
        const auto pos    = event->position ().toPoint ();
        const auto index  = indexAt ( pos );
        const bool target = rows->artistAt ( visualRect ( index ), index, pos );
        rows->hoverArtist = target ? index : QModelIndex ();
        viewport ()->setCursor ( target ? Qt::PointingHandCursor : Qt::ArrowCursor );
        viewport ()->update ();
    }
    void leaveEvent ( QEvent* event ) override
    {
        rows->hoverArtist = QModelIndex ();
        viewport ()->unsetCursor ();
        viewport ()->update ();
        QListWidget::leaveEvent ( event );
    }
    void mouseReleaseEvent ( QMouseEvent* event ) override
    {
        const auto pos   = event->position ().toPoint ();
        const auto index = indexAt ( pos );
        const bool open  = event->button () == Qt::LeftButton && currentIndex () == index
                        && rows->artistAt ( visualRect ( index ), index, pos );
        QListWidget::mouseReleaseEvent ( event );
        if ( open && visitArtist )
            visitArtist ( index.row (), event->globalPosition ().toPoint () );
    }
    void paintEvent ( QPaintEvent* event ) override
    {
        QListWidget::paintEvent ( event );
        if ( count () || prompt.isEmpty () || viewport ()->height () < 20 )
            return;
        QPainter p ( viewport () );
        p.setRenderHint ( QPainter::Antialiasing );
        const auto c       = viewport ()->rect ().center ();
        const bool compact = viewport ()->height () < 108;
        p.setFont ( textFont ( compact ? 13 : 14, QFont::Medium ) );
        p.setPen ( white ( .73 ) );
        if ( compact )
        {
            const auto area = viewport ()->rect ().adjusted ( 4, 0, -4, 0 );
            p.drawText ( area, Qt::AlignCenter | Qt::TextWordWrap, prompt );
        }
        else
        {
            drawGlyph ( p, icon, QRectF ( c.x () - 20, c.y () - 40, 40, 40 ), white ( .65 ) );
            p.drawText (
                QRect ( 8, c.y () + 13, viewport ()->width () - 16, 42 ),
                Qt::AlignHCenter | Qt::TextWordWrap,
                prompt
            );
        }
    }

private:
    MusicRows* rows;
    void       updateGrid ()
    {
        const int width   = qMax ( 1, viewport ()->width () - 1 );
        int       columns = qBound ( 2, ( width + 22 ) / 164, 7 );
        if ( rows->artistGrid && count () == 10 && columns == 6 )
            columns = 5;
        const int span = qMax ( 1, ( width - 12 ) / columns );
        rows->tile     = QSize ( span, span + ( rows->artistGrid ? 45 : 66 ) );
        if ( gridSize () != rows->tile )
            setGridSize ( rows->tile );
    }
};

class MediaTile final : public QToolButton
{
public:
    MediaTile ( const SpotifyItem& entry, bool compact, QWidget* parent )
        : QToolButton ( parent )
        , item ( entry )
        , horizontal ( compact )
    {
        setToolTip ( item.title + "\n" + item.artist );
        setAccessibleName ( item.title + " " + item.artist );
        setCursor ( Qt::PointingHandCursor );
        setContextMenuPolicy ( Qt::CustomContextMenu );
        setFocusPolicy ( Qt::TabFocus );
    }
    SpotifyItem item;
    bool        horizontal;
    QImage      artwork;
    bool        bright = false;
    void        paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHints ( QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing );
        const auto ink   = bright ? QColor ( "#14241e" ) : QColor ( Qt::white );
        const bool hover = underMouse () || ( hasFocus () && window ()->testAttribute ( Qt::WA_KeyboardFocusChange ) );
        p.setPen ( Qt::NoPen );
        p.setBrush ( alpha ( ink, hover ? .15 : horizontal ? .086 : 0 ) );
        p.drawRoundedRect ( rect (), 9, 9 );
        const int   side = horizontal ? height () : width () - 16;
        const QRect art ( horizontal ? 0 : 8, horizontal ? 0 : 8, side, side );
        drawCover ( p, art, artwork, 6, false );
        const int x     = horizontal ? side + 13 : 8;
        const int y     = horizontal ? height () / 2 - 22 : side + 15;
        const int room  = width () - x - ( horizontal && hover ? 44 : 9 );
        auto      label = [ & ] ( const QString& text, int top, int size, QFont::Weight weight, double opacity )
        {
            p.setFont ( textFont ( size, weight ) );
            p.setPen ( alpha ( ink, opacity ) );
            p.drawText (
                QRect ( x, top, room, 21 ),
                Qt::AlignVCenter,
                p.fontMetrics ().elidedText ( text, Qt::ElideRight, qMax ( 1, room ) )
            );
        };
        label ( item.title, y, 14, QFont::DemiBold, 1. );
        label ( item.artist.isEmpty () ? QStringLiteral ( "歌单" ) : item.artist, y + 22, 12, QFont::Normal, .67 );
        if ( hover )
        {
            const QPointF center (
                width () - ( horizontal ? 23 : 34 ),
                horizontal ? height () / 2. : art.bottom () - 23.
            );
            p.setPen ( Qt::NoPen );
            p.setBrush ( QColor ( "#1ed760" ) );
            p.drawEllipse ( center, 17, 17 );
            drawGlyph (
                p,
                horizontal ? "play" : "chevron-right",
                QRectF ( center.x () - 9, center.y () - 9, 18, 18 ),
                QColor ( "#0e1c13" )
            );
        }
    }
};

// Flat commands keep the same icon and keyboard target when the caption no longer fits.
class HomeCommand final : public QPushButton
{
public:
    HomeCommand ( QWidget* parent, Style& style, const QString& caption, const QString& icon )
        : QPushButton ( caption, parent )
        , look ( style )
        , symbol ( icon )
    {
        setToolTip ( caption );
        setAccessibleName ( caption );
        setCursor ( Qt::PointingHandCursor );
        setFont ( textFont ( 14, QFont::Medium ) );
        setAutoDefault ( false );
    }
    Style&  look;
    QString symbol;
    bool    emphasis = false;
    void    paintEvent ( QPaintEvent* ) override
    {
        QPainter p ( this );
        p.setRenderHints ( QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing );
        const bool focus = hasFocus () && window ()->testAttribute ( Qt::WA_KeyboardFocusChange );
        const bool hover = underMouse () || focus;
        const auto ink   = look.light ? QColor ( "#15211e" ) : QColor ( "#f4f6f5" );
        const auto fg =
            emphasis ? ( look.light ? QColor ( "#f7faf9" ) : QColor ( "#191e1c" ) ) : alpha ( ink, hover ? 1 : .8 );
        const auto box = QRectF ( rect () ).adjusted ( 1, 1, -1, -1 );
        p.setPen ( focus ? QPen ( look.light ? QColor ( "#187150" ) : QColor ( "#77d1ad" ), 2 ) : Qt::NoPen );
        p.setBrush ( alpha (
            ink,
            emphasis    ? ( isDown () ? .7
                              : hover ? 1.
                                      : .91 )
            : isDown () ? .16
            : hover     ? .08
                        : 0
        ) );
        p.drawRoundedRect ( box, 6, 6 );
        const int  labelWidth = fontMetrics ().horizontalAdvance ( text () );
        const bool caption    = width () >= labelWidth + 38;
        const int  x          = ( width () - 18 - ( caption ? labelWidth + 8 : 0 ) ) / 2;
        drawGlyph ( p, symbol, QRectF ( x, height () / 2. - 9, 18, 18 ), fg );
        if ( caption )
        {
            p.setPen ( fg );
            p.drawText ( QRect ( x + 26, 0, labelWidth + 3, height () ), Qt::AlignLeft | Qt::AlignVCenter, text () );
        }
    }
};

QLabel* label ( QWidget* parent, int size, QFont::Weight weight = QFont::Normal )
{
    auto* l = new QLabel ( parent );
    l->setFont ( textFont ( size, weight ) );
    l->setTextFormat ( Qt::PlainText );
    return l;
}
QIcon artIcon ( const QImage& img, int n, qreal radius )
{
    QPixmap pix ( 2 * n, 2 * n );
    pix.fill ( Qt::transparent );
    pix.setDevicePixelRatio ( 2. );
    QPainter p ( &pix );
    drawCover ( p, QRectF ( 0, 0, n, n ), coverSquare ( img, 2 * n ), radius, false );
    return QIcon ( pix );
}
QIcon catalogIcon ( const QImage& img, int size, qreal radius = 0 )
{
    const auto scaled = img.scaled ( size * 2, size * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation );
    if ( radius > 0 && !scaled.isNull () )
    {
        QPixmap pix ( scaled.size () );
        pix.fill ( Qt::transparent );
        QPainter painter ( &pix );
        drawCover ( painter, pix.rect (), scaled, radius * 2, false );
        painter.end ();
        pix.setDevicePixelRatio ( 2 );
        return QIcon ( pix );
    }
    auto pix = QPixmap::fromImage ( scaled );
    pix.setDevicePixelRatio ( 2 );
    return QIcon ( pix );
}
} // namespace

Library::Library ( Playback& player, QSettings& settings, Style& s, QWidget* parent )
    : QWidget ( parent )
    , play ( player )
    , prefs ( settings )
    , look ( s )
    , service ( play.connection ().spotify () )
    , lookup ( this )
{
    setObjectName ( "library" );
    lookup.setObjectName ( "manualLookup" );
    auto* layout = new QVBoxLayout ( this );
    layout->setContentsMargins ( 0, 0, 0, 0 );
    layout->addWidget ( stack = new QStackedWidget );
    stack->setObjectName ( "pages" );
    auto* scroller = new QScrollArea;
    scroller->setFrameShape ( QFrame::NoFrame );
    scroller->setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
    scroller->setWidgetResizable ( true );
    scroller->setAutoFillBackground ( false );
    scroller->viewport ()->setAutoFillBackground ( false );
    scroller->setWidget ( welcome = new QWidget );
    welcome->setAutoFillBackground ( false );
    stack->addWidget ( scroller );
    stack->addWidget ( browser = new QWidget );
    lyricHost = new QWidget ( welcome );
    lyricHost->setObjectName ( "homeLyrics" );
    topRule    = new QWidget ( welcome );
    bottomRule = new QWidget ( welcome );
    homeTitle  = label ( welcome, 19, QFont::DemiBold );
    homeTitle->setText ( QStringLiteral ( "同步歌词" ) );
    songTitle = label ( welcome, 23, QFont::DemiBold );
    songTitle->setObjectName ( "homeTitle" );
    songArtist   = label ( welcome, 14 );
    recentHeader = label ( welcome, 17, QFont::DemiBold );
    recentHeader->setText ( QStringLiteral ( "最近播放" ) );
    collectionHeader = label ( welcome, 17, QFont::DemiBold );
    collectionHeader->setText ( QStringLiteral ( "你的歌单" ) );
    auto link = [ this ] ( const QString& id, const QString& text, auto action )
    {
        auto* button = new QPushButton ( text, welcome );
        button->setObjectName ( id );
        button->setCursor ( Qt::PointingHandCursor );
        button->setStyleSheet (
            "QPushButton {padding:0; background:transparent; border:none; color:#b9c7c3; font-weight:600;} "
            "QPushButton:hover { color:white; text-decoration:underline; }"
        );
        connect ( button, &QPushButton::clicked, this, action );
        return button;
    };
    browseRecent = link (
        "allRecent",
        QStringLiteral ( "显示全部" ),
        [ this ]
        {
            go ( Page::Recent );
        }
    );
    browseCollection = link (
        "allPlaylists",
        QStringLiteral ( "显示全部" ),
        [ this ]
        {
            go ( Page::Playlists );
        }
    );
    reload = link (
        "refreshHome",
        {},
        [ this ]
        {
            service->loadHome ( true );
        }
    );
    reload->setIcon ( actionIcon ( "refresh-cw" ) );
    reload->setToolTip ( QStringLiteral ( "刷新最近播放与歌单" ) );
    reload->setAccessibleName ( reload->toolTip () );

    auto command = [ this ] ( const QString& name, const QString& title, const QString& icon, auto slot )
    {
        auto* button = new HomeCommand ( welcome, look, title, icon );
        button->setObjectName ( name );
        connect ( button, &QPushButton::clicked, this, slot );
        return button;
    };
    cover = new QPushButton ( welcome );
    cover->setObjectName ( "homeCover" );
    cover->setCursor ( Qt::PointingHandCursor );
    cover->setFocusPolicy ( Qt::ClickFocus );
    cover->setFlat ( true );
    cover->setStyleSheet ( "QPushButton { border:none; background:transparent; padding:0; }" );
    importLyrics = command (
        "homeOpen",
        QStringLiteral ( "导入歌词" ),
        "folder-open",
        [ this ]
        {
            emit importRequested ();
        }
    );
    importLyrics->setToolTip ( QStringLiteral ( "导入歌词文件    Ctrl+O" ) );
    activate = command (
        "homeAction",
        {},
        "play",
        [ this ]
        {
            if ( play.mode () == Playback::Mode::Follow && !play.track ().available )
                emit sampleRequested ( true );
            else
                emit showSong ( false );
        }
    );
    connect ( cover, &QPushButton::clicked, activate, &QPushButton::click );
    findLyrics = command (
        "homeSearch",
        QStringLiteral ( "搜索歌词" ),
        "search",
        [ this ]
        {
            emit searchRequested ();
        }
    );
    findLyrics->setToolTip ( QStringLiteral ( "搜索歌词    Ctrl+L" ) );
    account = command (
        "homeAccount",
        {},
        "sliders-horizontal",
        [ this ]
        {
            if ( play.mode () != Playback::Mode::Follow )
                play.setFollow ( true );
            else if ( play.track ().available )
                emit sidebarRequested ();
            else
                emit requestSettings ();
        }
    );
    lyricTools << command (
        "homeApple",
        QStringLiteral ( "沉浸歌词" ),
        "audio-lines",
        [ this ]
        {
            if ( play.mode () == Playback::Mode::Follow && !play.track ().available )
                emit sampleRequested ( false );
            else
                emit showSong ( true );
        }
    );
    lyricTools.first ()->setToolTip ( QStringLiteral ( "Apple Music 风格沉浸歌词    Ctrl+2" ) );
    const QStringList names{ "homeDesktop", "homeIsland", "homeDock" };
    const QStringList captions{
        QStringLiteral ( "桌面歌词" ),
        QStringLiteral ( "灵动词岛" ),
        QStringLiteral ( "任务栏歌词" )
    };
    const QStringList icons{ "monitor", "rectangle-horizontal", "baseline" };
    for ( int i = 0; i < 3; ++i )
        lyricTools << command (
            names[ i ],
            captions[ i ],
            icons[ i ],
            [ this, i ]
            {
                emit floatingRequested ( i );
            }
        );

    auto* v = new QVBoxLayout ( browser );
    v->setContentsMargins ( 30, 15, 30, 18 );
    v->setSpacing ( 14 );
    auto* top = collectionActions = new QHBoxLayout;
    top->setSpacing ( 13 );
    collectionArt = label ( browser, 14 );
    collectionArt->setFixedSize ( 58, 58 );
    top->addWidget ( collectionArt );
    auto* titles = new QVBoxLayout;
    titles->setSpacing ( 3 );
    heading = label ( browser, 29, QFont::Bold );
    heading->setObjectName ( "libraryTitle" );
    heading->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Preferred );
    titles->addWidget ( heading );
    status = label ( browser, 13 );
    status->setObjectName ( "libraryStatus" );
    status->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Preferred );
    status->setWordWrap ( true );
    titles->addWidget ( status );
    top->addLayout ( titles, 1 );
    playAll = new QPushButton ( actionIcon ( "play" ), QStringLiteral ( "全部播放" ), browser );
    playAll->setObjectName ( "playCollection" );
    playAll->setStyleSheet (
        "QPushButton { background:#137747; color:white; border-radius:18px; padding:0 13px; height:36px; "
        "font-weight:600; outline:0; border:1px solid #269160; } QPushButton:hover {background:#18965c;} "
        "QPushButton:focus {border:1px solid #9efad1;} QPushButton:disabled {background:#31473d; color:#9bad9f; "
        "border-color:#4a5d53;}"
    );
    playAll->setAccessibleName ( QStringLiteral ( "全部播放" ) );
    playAll->setToolTip ( QStringLiteral ( "在 Spotify 中从头播放" ) );
    reloadList = new QPushButton ( actionIcon ( "refresh-cw" ), {}, browser );
    reloadList->setObjectName ( "refreshList" );
    reloadList->setToolTip ( QStringLiteral ( "刷新列表    F5" ) );
    reloadList->setAccessibleName ( QStringLiteral ( "刷新列表" ) );
    reloadList->setFixedSize ( 38, 38 );
    reloadList->setStyleSheet (
        "QPushButton { border-radius:19px; padding:0; outline:0; }"
        "QPushButton:focus { border:2px solid #8ce6c5; }"
    );
    external = new QPushButton ( actionIcon ( "external-link" ), {}, browser );
    external->setObjectName ( "collectionLink" );
    external->setFixedSize ( 38, 38 );
    external->setStyleSheet ( reloadList->styleSheet () );
    external->setToolTip ( QStringLiteral ( "在 Spotify 打开" ) );
    external->setAccessibleName ( external->toolTip () );
    connect (
        external,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            openSpotifyLink ( collection.uri );
        }
    );
    top->addWidget ( playAll );
    top->addWidget ( external );
    top->addWidget ( reloadList );
    v->addLayout ( top );
    filters       = new QWidget ( browser );
    auto* choices = new QHBoxLayout ( filters );
    choices->setContentsMargins ( 0, 0, 0, 0 );
    choices->setSpacing ( 7 );
    const QStringList releaseGroups = { "全部", "专辑", "单曲和 EP", "合辑", "参与作品" };
    for ( const auto& title : releaseGroups )
    {
        const int index = int ( groups.size () );
        auto*     chip  = new QPushButton ( title, filters );
        chip->setObjectName ( "releaseGroup" + QString::number ( index ) );
        chip->setAccessibleName ( title );
        chip->setCheckable ( true );
        chip->setAutoExclusive ( true );
        chip->setCursor ( Qt::PointingHandCursor );
        chip->setFixedHeight ( 33 );
        chip->setStyleSheet (
            "QPushButton {background:#293436; border:1px solid #3c4646; padding:0 9px; border-radius:16px; "
            "font-size:13px; outline:0;}"
            "QPushButton:hover {background:#425050;} QPushButton:checked {background:#edf7ef; color:#132019; "
            "border-color:#edf7ef;}"
            "QPushButton:focus {border:2px solid #5ae9a2;}"
        );
        choices->addWidget ( chip );
        connect (
            chip,
            &QPushButton::clicked,
            this,
            [ this, index ]
            {
                if ( group == SpotifyReleases ( index ) )
                    return;
                group  = SpotifyReleases ( index );
                offset = 0;
                query ();
            }
        );
        groups << chip;
    }
    choices->addStretch ();
    v->addWidget ( filters );
    auto* row = new QHBoxLayout;
    scope     = new QComboBox ( browser );
    scope->setObjectName ( "searchScope" );
    scope->addItems (
        { QStringLiteral ( "Spotify 歌曲" ),
            QStringLiteral ( "歌词搜索" ),
            QStringLiteral ( "Spotify 专辑" ),
            QStringLiteral ( "Spotify 艺人" ),
            QStringLiteral ( "全部" ),
            QStringLiteral ( "Spotify 歌单" ) }
    );
    row->addWidget ( scope );
    search = new QLineEdit ( browser );
    search->setObjectName ( "searchQuery" );
    enableSearchClear ( search );
    search->setPlaceholderText ( QStringLiteral ( "输入歌名或艺人，按回车搜索" ) );
    row->addWidget ( search, 1 );
    auto* submit = new QPushButton ( actionIcon ( "search" ), QStringLiteral ( "搜索" ), browser );
    submit->setObjectName ( "searchSubmit" );
    row->addWidget ( submit );
    v->addLayout ( row );
    sources = new Sources ( browser );
    sources->setObjectName ( "searchSources" );
    sources->setOrder ( Sources::read ( prefs, false ) );
    sources->setMaximumWidth ( 460 );
    v->addWidget ( sources );
    results                                           = new ResultList ( browser );
    static_cast<ResultList*> ( results )->visitArtist = [ this ] ( int row, const QPoint& where )
    {
        const auto song = listing.items.value ( row );
        openArtists ( song.artists, song.artist, where );
    };
    results->setStyleSheet (
        "QListWidget {background:rgba(10,14,12,173); border:1px solid rgba(255,255,255,21); border-radius:12px; "
        "padding:9px;} QListWidget::item {min-height:45px; padding:8px; border-radius:7px;} QListWidget::item:selected "
        "{background:#304c40; color:#bdf2d0;} QListWidget::item:hover:!selected {background:#27332c;}"
    );
    results->setObjectName ( "libraryResults" );
    results->setIconSize ( QSize ( 48, 48 ) );
    results->setContextMenuPolicy ( Qt::CustomContextMenu );
    results->setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
    results->setVerticalScrollMode ( QAbstractItemView::ScrollPerPixel );
    results->setTextElideMode ( Qt::ElideRight );
    coverDelay.setSingleShot ( true );
    coverDelay.setInterval ( 55 );
    connect ( &coverDelay, &QTimer::timeout, this, &Library::loadCovers );
    connect (
        results->verticalScrollBar (),
        &QScrollBar::valueChanged,
        this,
        [ this ]
        {
            if ( !listing.items.isEmpty () )
                coverDelay.start ();
        }
    );
    v->addWidget ( results, 1 );
    auto* bottom = resultActions = new QHBoxLayout;
    auto* connectAccount         = new QPushButton ( QStringLiteral ( "连接 Spotify" ), browser );
    connectAccount->setObjectName ( "resultsAccount" );
    connectAccount->setCursor ( Qt::PointingHandCursor );
    connectAccount->setStyleSheet (
        "QPushButton{border:2px solid transparent; outline:0; background:#47e28f; color:#10271c; border-radius:19px; "
        "min-height:34px; padding:0 16px; font-weight:600;} QPushButton:hover{background:#81f4b5;} "
        "QPushButton:focus{border-color:white;}"
    );
    auto* import = new QPushButton ( actionIcon ( "folder-open" ), QStringLiteral ( "本地歌词" ), browser );
    import->setObjectName ( "resultsImport" );
    auto action = [ this ] ( const QString& id, const QString& icon, const QString& name )
    {
        auto* button = new QPushButton ( actionIcon ( icon ), name, browser );
        button->setObjectName ( id );
        button->setToolTip ( name );
        button->setAccessibleName ( name );
        return button;
    };
    addToQueue = action ( "addToQueue", "list-plus", QStringLiteral ( "加入队列" ) );
    addToQueue->setToolTip ( QStringLiteral ( "加入播放队列    Ctrl+Enter" ) );
    showAlbum  = action ( "showAlbum", "disc-3", QStringLiteral ( "查看专辑" ) );
    showArtist = action ( "showArtist", "mic", QStringLiteral ( "查看艺人" ) );
    openResult = action ( "openResult", "check", QStringLiteral ( "打开选中项" ) );
    openResult->setEnabled ( false );
    connect ( results, &QListWidget::currentRowChanged, this, &Library::refreshSelection );
    back = new QPushButton ( actionIcon ( "chevron-left" ), QStringLiteral ( "上一页" ), browser );
    next = new QPushButton ( QStringLiteral ( "下一页" ), browser );
    back->setObjectName ( "previousPage" );
    next->setObjectName ( "nextPage" );
    next->setIcon ( actionIcon ( "chevron-right" ) );
    for ( auto* b : { back, next } )
    {
        b->setAccessibleName ( b->text () );
        b->setToolTip ( b->text () );
    }
    bottom->addWidget ( connectAccount );
    bottom->addWidget ( import );
    bottom->addStretch ();
    bottom->addWidget ( back );
    bottom->addWidget ( next );
    bottom->addWidget ( showArtist );
    bottom->addWidget ( showAlbum );
    bottom->addWidget ( addToQueue );
    bottom->addWidget ( openResult );
    v->addLayout ( bottom );
    connect (
        connectAccount,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            play.connection ().showSpotifySettings ( this );
        }
    );
    connect ( import, &QPushButton::clicked, this, &Library::importRequested );
    auto submitQuery = [ this ]
    {
        offset = 0;
        query ();
    };
    connect ( submit, &QPushButton::clicked, this, submitQuery );
    connect ( search, &QLineEdit::returnPressed, this, submitQuery );
    connect ( search, &QLineEdit::textEdited, this, &Library::refreshSearch );
    connect ( scope, &QComboBox::currentIndexChanged, this, &Library::switchScope );
    connect (
        sources,
        &Sources::changed,
        this,
        [ this ]
        {
            sources->save ( prefs, false );
            refreshSearch ();
        }
    );
    connect (
        openResult,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            activateRow ( results->currentRow () );
        }
    );
    connect (
        showAlbum,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            openAlbum ( listing.items.value ( results->currentRow () ) );
        }
    );
    connect (
        showArtist,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            const auto item = listing.items.value ( results->currentRow () );
            openArtists ( item.artists, item.artist, showArtist->mapToGlobal ( showArtist->rect ().bottomLeft () ) );
        }
    );
    connect (
        addToQueue,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            enqueue ( listing.items.value ( results->currentRow () ) );
        }
    );
    connect (
        playAll,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            playContext ( collection, 0 );
        }
    );
    connect (
        reloadList,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            if ( active == Page::Recent )
                recentItems.clear ();
            if ( active == Page::Playlist )
            {
                stopScan ();
                playlist.pages.clear ();
                playlist.error.clear ();
            }
            if ( active == Page::Album )
                checkAlbums ( { collection }, true );
            query ( true );
        }
    );
    auto* refreshKey = new QShortcut ( QKeySequence ( Qt::Key_F5 ), browser );
    refreshKey->setContext ( Qt::WidgetWithChildrenShortcut );
    connect (
        refreshKey,
        &QShortcut::activated,
        this,
        [ this ]
        {
            if ( active == Page::Search && scope->currentIndex () != LyricSearch && linked && !searching )
                query ( true );
            else if ( reloadList->isVisible () )
                reloadList->click ();
        }
    );
    auto* enqueueKey = new QShortcut ( QKeySequence ( "Ctrl+Return" ), results );
    enqueueKey->setAutoRepeat ( false );
    enqueueKey->setContext ( Qt::WidgetWithChildrenShortcut );
    connect (
        enqueueKey,
        &QShortcut::activated,
        this,
        [ this ]
        {
            if ( addToQueue->isVisible () )
                addToQueue->click ();
        }
    );
    connect (
        results,
        &QListWidget::itemActivated,
        this,
        [ this ] ( QListWidgetItem* item )
        {
            activateRow ( results->row ( item ) );
        }
    );
    connect ( results, &QListWidget::customContextMenuRequested, this, &Library::viewMenu );
    connect (
        back,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            offset = qMax ( 0, offset - ( active == Page::Search || active == Page::Artist ? 10 : 50 ) );
            query ();
        }
    );
    connect (
        next,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            if ( listing.nextOffset > offset )
            {
                offset = listing.nextOffset;
                query ();
            }
        }
    );
    connect (
        this,
        &Library::pageChanged,
        this,
        [ this, submit ]
        {
            const bool visible = active == Page::Search;
            submit->setVisible ( visible );
            search->setVisible ( visible );
            scope->setVisible ( visible );
            sources->setVisible ( visible && scope->currentIndex () == LyricSearch );
            adjustBrowser ();
        }
    );
    connect (
        service,
        &SpotifyClient::recentReady,
        this,
        [ this ] ( const QList<SpotifyItem>& items )
        {
            displayShelf ( true, items );
            if ( active == Page::Recent )
            {
                searching = true;
                viewTracks ( { items } );
            }
        }
    );
    connect (
        service,
        &SpotifyClient::playlistsReady,
        this,
        [ this ] ( const QList<SpotifyItem>& items )
        {
            displayShelf ( false, items );
        }
    );
    connect ( service, &SpotifyClient::coverReady, this, &Library::receiveCover );
    connect (
        service,
        &SpotifyClient::savedChanged,
        this,
        [ this ] ( const QString& uri, bool saved )
        {
            for ( auto& visit : history )
                if ( visit.page == Page::Liked )
                    visit.pending = true;
            if ( active != Page::Liked || saved )
                return;
            auto& songs = listing.items;
            for ( int i = int ( songs.size () ) - 1; i >= 0; --i )
                if ( songs[ i ].uri == uri )
                {
                    songs.removeAt ( i );
                    delete results->takeItem ( i );
                }
            showInfo ( QStringLiteral ( "已移除点赞，当前页共 %1 首" ).arg ( songs.size () ) );
        }
    );
    queueRefresh.setSingleShot ( true );
    queueRefresh.setInterval ( 580 );
    connect (
        &queueRefresh,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( ( linked || service->soloistActive () ) && active == Page::Queue && isVisible () && !searching )
                query ();
        }
    );
    auto invalidateQueue = [ this ]
    {
        for ( auto& visit : history )
            if ( visit.page == Page::Queue )
                visit.pending = true;
        if ( ( linked || service->soloistActive () ) && active == Page::Queue )
            queueRefresh.start ();
    };
    connect ( &play, &Playback::trackChanged, this, invalidateQueue );
    connect ( service, &SpotifyClient::queueChanged, this, invalidateQueue );
    connect (
        service,
        &SpotifyClient::soloistChanged,
        this,
        [ this ] ( bool )
        {
            queueRefresh.stop ();
            for ( auto& entry : history )
                if ( entry.page == Page::Queue )
                    entry.pending = true;
            if ( active == Page::Queue )
                query ();
            else
                adjustBrowser ();
        }
    );
    connect (
        service,
        &SpotifyClient::enqueued,
        this,
        [ this, invalidateQueue ] ( const QString& )
        {
            emit notice ( QStringLiteral ( "已加入 Spotify 播放队列" ) );
            invalidateQueue ();
        }
    );
    connect ( service, &SpotifyClient::pageReady, this, &Library::viewTracks );
    connect ( service, &SpotifyClient::shareReady, this, &Library::receiveShare );
    connect (
        service,
        &SpotifyClient::artistReady,
        this,
        [ this ] ( const SpotifyItem& profile )
        {
            if ( !linked || active != Page::Artist || profile.uri != collection.uri )
                return;
            collection = profile;
            if ( !profile.imageUrl.isEmpty () )
                service->requestCover ( profile.imageUrl, 224 );
            updateHeader ();
        }
    );
    connect (
        service,
        &SpotifyClient::pageFailed,
        this,
        [ this ] ( const QString& error )
        {
            if ( scanOffset >= 0 )
            {
                scanOffset     = -1;
                playlist.error = error;
                renderTracks ( int ( listing.items.size () ) );
                return;
            }
            if ( !searching )
                return;
            searching    = false;
            waitingScope = -1;
            if ( active == Page::Search )
                searchHint = QStringLiteral ( "按 F5 重试，或换个关键词" );
            if ( active == Page::Playlist )
                playlist.error = error;
            showInfo ( error );
            adjustBrowser ();
            auto* list = static_cast<ResultList*> ( results );
            if ( active != Page::Search && active != Page::Playlist )
                list->prompt = QStringLiteral ( "请稍后重试" );
            list->viewport ()->update ();
        }
    );
    connect (
        service,
        &SpotifyClient::errorOccurred,
        this,
        [ this ] ( const QString& error )
        {
            if ( searching && active == Page::Recent )
            {
                showInfo ( error );
                searching = false;
                adjustBrowser ();
            }
        }
    );
    linked = service->connected ();
    connect (
        service,
        &SpotifyClient::connectionChanged,
        this,
        [ this ] ( bool connected )
        {
            linked = connected;
            if ( !linked )
            {
                history.clear ();
                music.reset ();
                lastSearch.reset ();
                waitingScope    = -1;
                showingOverview = false;
                searchHint.clear ();
                if ( overview )
                    overview->discard ();
                stopScan ();
                playlist = {};
                albumStates.clear ();
                pendingAlbums.clear ();
                queueRefresh.stop ();
                service->cancelList ();
            }
            refresh ();
            adjustBrowser ();
            if ( linked )
            {
                service->loadHome ();
                if ( active != Page::Home && active != Page::Search && active != Page::Recent )
                    query ();
                if ( active == Page::Search && scope->currentIndex () != LyricSearch )
                    refreshSearch ();
            }
            if ( !linked && active != Page::Home
                 && !( active == Page::Search && scope->currentIndex () == LyricSearch ) )
            {
                if ( active == Page::Queue && service->soloistActive () )
                {
                    query ();
                    return;
                }
                searching = false;
                listing   = {};
                results->clear ();
                collection      = {};
                collectionImage = {};
                collectionArt->clear ();
                if ( active == Page::Playlist || active == Page::Album || active == Page::Artist )
                {
                    active = active == Page::Playlist ? Page::Playlists : Page::SavedAlbums;
                    emit pageChanged ();
                }
                else if ( active == Page::Shared )
                {
                    go ( Page::Home );
                    return;
                }
                showInfo ( QStringLiteral ( "已断开 Spotify 连接" ) );
                adjustBrowser ();
            }
        }
    );
    connect ( &lookup, &LyricsLookup::finished, this, &Library::viewMatches );
    connect ( &play, &Playback::trackChanged, this, &Library::refresh );
    connect ( &play, &Playback::coverChanged, this, &Library::refresh );
    connect ( &play, &Playback::lyricsChanged, this, &Library::refresh );
    go ( Page::Home );
}

void Library::paintEvent ( QPaintEvent* )
{
    QPainter p ( this );
    if ( active == Page::Home )
    {
        p.fillRect ( rect (), QColor ( look.light ? "#f8faf9" : "#171819" ) );
        return;
    }
    QLinearGradient sky ( 0, 0, 0, qMax ( 270, qRound ( height () * .84 ) ) );
    if ( look.light )
    {
        sky.setColorAt ( 0, QColor ( "#c7eee1" ) );
        sky.setColorAt ( 1, QColor ( "#f8faf9" ) );
    }
    else
    {
        sky.setColorAt (
            0,
            active == Page::Artist        ? QColor ( "#264759" )
            : active == Page::SavedAlbums ? QColor ( "#493648" )
            : active == Page::Liked       ? QColor ( "#3e326f" )
            : active == Page::Album       ? QColor ( "#483550" )
            : active == Page::Queue       ? QColor ( "#1d3e48" )
                                          : QColor ( "#173e36" )
        );
        sky.setColorAt ( .64, QColor ( "#141917" ) );
        sky.setColorAt ( 1, QColor ( "#121212" ) );
    }
    p.setRenderHint ( QPainter::Antialiasing );
    p.setBrush ( sky );
    p.setPen ( Qt::NoPen );
    p.drawRoundedRect ( rect (), 10, 10 );
}

void Library::resizeEvent ( QResizeEvent* e )
{
    QWidget::resizeEvent ( e );
    layoutHome ();
    adjustBrowser ();
    if ( active != Page::Home && !listing.items.isEmpty () )
        coverDelay.start ();
}

void Library::adjustBrowser ()
{
    if ( active == Page::Home )
        return;
    layoutSearch ();
    if ( back->styleSheet ().isEmpty () )
    {
        const auto buttonStyle = QStringLiteral (
            "QPushButton {background:#253033; border:1px solid #415052; border-radius:18px; padding:0 11px; outline:0;}"
            "QPushButton:hover {background:#374849; border-color:#697f7a;}"
            "QPushButton:focus {border:1px solid #95f6cb;} QPushButton:disabled {color:#899b9b; background:#1d2528;}"
        );
        for ( auto* button : { back, next, showArtist, showAlbum, addToQueue, openResult } )
        {
            button->setCursor ( Qt::PointingHandCursor );
            button->setFixedHeight ( 38 );
            button->setStyleSheet ( buttonStyle );
        }
        for ( auto* button : { playAll, reloadList, external } )
            button->setCursor ( Qt::PointingHandCursor );
    }
    const bool compact = width () < 530;
    const bool lyrics  = active == Page::Search && scope->currentIndex () == LyricSearch;
    const bool access  = linked || ( active == Page::Queue && service->soloistActive () );
    const bool pages   = !lyrics && active != Page::Recent && active != Page::Queue && linked && !playlist.filtering ()
                      && ( offset > 0 || listing.nextOffset > offset );
    auto*      list    = static_cast<ResultList*> ( results );
    const bool playlists = active == Page::Search && currentScope == PlaylistSearch;
    const bool grid =
        playlists || active == Page::Artist || active == Page::SavedAlbums
        || ( active == Page::Search && ( scope->currentIndex () == Artists || scope->currentIndex () == Albums ) );
    // On small windows show complete rows instead of a clipped first card.
    list->setGallery ( grid && height () >= 430, active == Page::Search && currentScope == Artists );
    list->icon = lyrics                 ? "captions"
               : active == Page::Search ? "search"
               : active == Page::Liked  ? "heart"
               : active == Page::Queue  ? "list-ordered"
                                        : "list-music";
    if ( grid )
        list->icon = playlists ? "list-music" : active == Page::Search && currentScope == Artists ? "mic" : "disc-3";
    list->prompt = lyrics                      ? QStringLiteral ( "输入歌名，选择要查找的来源" )
                 : !access                     ? QStringLiteral ( "连接 Spotify，查看你的音乐库" )
                 : searching                   ? QStringLiteral ( "正在加载…" )
                 : active == Page::Queue       ? QStringLiteral ( "在歌曲菜单中选择“加入队列”" )
                 : active == Page::SavedAlbums ? QStringLiteral ( "在 Spotify 收藏的专辑会出现在这里" )
                 : active == Page::Artist      ? QStringLiteral ( "暂时没有这类作品" )
                 : playlists                   ? QStringLiteral ( "按名称查找 Spotify 歌单" )
                 : active == Page::Search      ? QStringLiteral ( "搜索歌曲、艺人、专辑或歌单" )
                                               : QStringLiteral ( "这里还没有曲目" );
    if ( active == Page::Search && !lyrics && !searchHint.isEmpty () )
        list->prompt = searchHint;
    const bool failedPlaylist =
        active == Page::Playlist && !searching && playlist.pages.isEmpty () && !playlist.error.isEmpty ();
    const bool emptyPlaylist = active == Page::Playlist && !searching && !playlist.filtering ()
                            && listing.items.isEmpty () && !offset && listing.nextOffset <= 0;
    if ( active == Page::Playlist && linked )
    {
        setupPlaylistSearch ();
        if ( failedPlaylist )
            list->prompt = QStringLiteral ( "可在 Spotify 打开，或按 F5 重试" );
        else if ( emptyPlaylist )
            list->prompt = listing.total == 0 ? QStringLiteral ( "这份歌单还没有曲目" )
                                              : QStringLiteral ( "可在 Spotify 中查看这份歌单" );
        else if ( playlist.filtering () )
        {
            if ( !playlist.error.isEmpty () )
                list->prompt = QStringLiteral ( "未能检索完整歌单，点击重试继续" );
            else if ( playlist.nextMissing () >= 0 )
                list->prompt = QStringLiteral ( "正在检索歌单…" );
            else
                list->prompt = QStringLiteral ( "没有匹配的曲目，试试其他关键词" );
        }
        playlistSearch->setPlaceholderText (
            compact ? QStringLiteral ( "在歌单内搜索" ) : QStringLiteral ( "在歌单内搜索歌曲、艺人或专辑    Ctrl+F" )
        );
        matchCount->setVisible ( playlist.filtering () && playlist.error.isEmpty () && !playlist.pages.isEmpty () );
        retryScan->setVisible ( !playlist.error.isEmpty () && playlist.filtering () );
    }
    if ( findBar )
        findBar->setVisible ( linked && active == Page::Playlist && !failedPlaylist && !emptyPlaylist );
    if ( linked
         && ( active == Page::Album || active == Page::SavedAlbums || active == Page::Artist
              || ( active == Page::Search && scope->currentIndex () == Albums ) ) )
        ensureAlbumControls ();
    list->viewport ()->update ();
    if ( auto* btn = browser->findChild<QPushButton*> ( "resultsAccount" ) )
        btn->setVisible ( !lyrics && !access && active != Page::Search );
    if ( auto* btn = browser->findChild<QPushButton*> ( "resultsImport" ) )
        btn->setVisible ( lyrics );
    if ( auto* btn = browser->findChild<QPushButton*> ( "searchSubmit" ) )
    {
        btn->setText ( compact ? QString () : QStringLiteral ( "搜索" ) );
        btn->setAccessibleName ( QStringLiteral ( "搜索" ) );
    }
    next->setVisible ( pages );
    back->setVisible ( pages );
    for ( auto* button : { next, back, addToQueue, showAlbum, showArtist } )
    {
        button->setText ( width () < 765 ? QString () : button->accessibleName () );
        if ( width () < 470 )
            button->setFixedWidth ( 37 );
        else
        {
            button->setMinimumWidth ( 0 );
            button->setMaximumWidth ( QWIDGETSIZE_MAX );
        }
    }
    next->setEnabled (
        !searching && listing.nextOffset > offset && ( active != Page::Search || listing.nextOffset <= 990 )
    );
    back->setEnabled ( !searching && offset > 0 );
    reloadList->setVisible ( access && active != Page::Search );
    reloadList->setEnabled ( !searching );
    filters->setVisible ( linked && active == Page::Artist );
    if ( active == Page::Artist )
    {
        groups[ int ( group ) ]->setChecked ( true );
        groups[ 2 ]->setText ( width () < 450 ? QStringLiteral ( "单曲" ) : groups[ 2 ]->accessibleName () );
        groups[ 4 ]->setText ( width () < 450 ? QStringLiteral ( "参与" ) : groups[ 4 ]->accessibleName () );
    }
    external->setVisible (
        linked && !collection.uri.isEmpty ()
        && ( !compact || active == Page::Artist || failedPlaylist || emptyPlaylist )
    );
    playAll->setVisible (
        linked && ( active == Page::Playlist || active == Page::Album ) && !failedPlaylist && !emptyPlaylist
    );
    playAll->setEnabled ( collection.playable && !collection.uri.isEmpty () );
    playAll->setText ( compact ? QString () : playAll->accessibleName () );
    playAll->setFixedWidth ( compact ? 38 : 108 );
    scope->setItemText ( Songs, compact ? QStringLiteral ( "歌曲" ) : QStringLiteral ( "Spotify 歌曲" ) );
    scope->setItemText ( LyricSearch, compact ? QStringLiteral ( "歌词" ) : QStringLiteral ( "歌词搜索" ) );
    scope->setItemText ( Albums, compact ? QStringLiteral ( "专辑" ) : QStringLiteral ( "Spotify 专辑" ) );
    scope->setItemText ( Artists, compact ? QStringLiteral ( "艺人" ) : QStringLiteral ( "Spotify 艺人" ) );
    scope->setItemText ( PlaylistSearch, compact ? QStringLiteral ( "歌单" ) : QStringLiteral ( "Spotify 歌单" ) );
    scope->setFixedWidth ( compact ? 114 : 150 );
    browser->layout ()->setContentsMargins ( compact ? 12 : 26, 12, compact ? 12 : 26, 15 );
    browser->layout ()->setSpacing ( height () < 350 ? 6 : active == Page::Search ? 10 : 14 );
    refreshSelection ();
    updateHeader ();
}

QWidget* Library::homeLyrics ( bool sidebar )
{
    // There is only one scrolling canvas. A visible sidebar takes precedence over the home sheet.
    const bool show = !sidebar && active == Page::Home && !play.document ().lines.isEmpty ();
    if ( embedded != show )
    {
        embedded = show;
        layoutHome ();
    }
    return embedded ? lyricHost : nullptr;
}

void Library::layoutHome ()
{
    const bool compact = width () < 620;
    const bool low     = height () < 380;
    const bool empty   = play.mode () == Playback::Mode::Follow && !play.track ().available;
    const bool shelves = !recentCards.isEmpty () || !collectionCards.isEmpty ();
    const int  margin  = compact ? 14 : 27;
    const int  usable  = qMax ( 300, width () - 2 * margin - ( shelves ? 10 : 0 ) );
    const int  right   = margin + usable;
    const int  headerH = embedded ? ( compact ? 62 : 76 ) : low ? 46 : 62;
    const int  toolsH  = low ? 46 : compact ? 53 : 62;
    const int  bodyH   = embedded ? qMax ( 150, height () - headerH - toolsH )
                       : shelves  ? ( low ? 160 : 228 )
                                  : qMax ( 160, height () - headerH - toolsH );
    const int  toolsY  = headerH + bodyH;
    homeTitle->setVisible ( !embedded );
    homeTitle->setGeometry ( margin, 0, 112, headerH );
    topRule->setGeometry ( margin, headerH - 1, usable, 1 );
    bottomRule->setGeometry ( margin, toolsY, usable, 1 );
    reload->setVisible ( linked );
    int  edge      = right;
    auto rightTool = [ & ] ( QPushButton* button, bool label )
    {
        const int span = label ? button->fontMetrics ().horizontalAdvance ( button->text () ) + 48 : 37;
        edge -= span;
        button->setGeometry ( edge, ( headerH - 38 ) / 2, span, 38 );
        edge -= 3;
    };
    if ( linked )
        rightTool ( reload, false );
    const bool full = embedded ? usable >= 802 : usable >= ( linked ? 380 : 337 );
    rightTool ( account, full );
    rightTool ( findLyrics, full );
    auto* open     = static_cast<HomeCommand*> ( importLyrics );
    open->emphasis = !embedded;
    cover->setVisible ( !embedded );
    lyricHost->setVisible ( embedded );
    if ( embedded )
    {
        rightTool ( importLyrics, full );
        rightTool ( activate, full );
        const int x     = margin;
        const int textW = qMax ( 48, edge - x - 7 );
        songTitle->setAlignment ( Qt::AlignVCenter | Qt::AlignLeft );
        songArtist->setAlignment ( Qt::AlignVCenter | Qt::AlignLeft );
        songTitle->setFont ( textFont ( compact ? 15 : 17, QFont::DemiBold ) );
        songArtist->setFont ( textFont ( 12 ) );
        songTitle->setGeometry ( x, headerH / 2 - 23, textW, 23 );
        songArtist->setGeometry ( x, headerH / 2 + 1, textW, 20 );
        lyricHost->setGeometry ( 0, headerH, width (), bodyH );
    }
    else
    {
        const bool small  = bodyH < 240;
        const int  size   = empty ? ( small ? 36 : 54 ) : ( small ? 49 : qBound ( 72, bodyH / 3, 146 ) );
        const int  titleH = small ? 29 : 38, gap = small ? 5 : 15, buttonsH = small ? 35 : 40;
        const int  blockH = size + gap + titleH + 24 + gap + buttonsH;
        int        y      = headerH + ( bodyH - blockH ) / 2;
        cover->setGeometry ( margin + ( usable - size ) / 2, y, size, size );
        y += size + gap;
        songTitle->setAlignment ( Qt::AlignCenter );
        songArtist->setAlignment ( Qt::AlignCenter );
        songTitle->setFont ( textFont ( small ? 19 : 23, QFont::DemiBold ) );
        songArtist->setFont ( textFont ( compact ? 13 : 14 ) );
        songTitle->setGeometry ( margin, y, usable, titleH );
        songArtist->setGeometry ( margin, y + titleH, usable, 24 );
        y += titleH + 24 + gap;
        const int leftW = 117, rightW = empty ? 139 : 117;
        const int x = margin + ( usable - leftW - rightW - 10 ) / 2;
        importLyrics->setGeometry ( x, y, leftW, buttonsH );
        activate->setGeometry ( x + leftW + 10, y, rightW, buttonsH );
    }
    cover->setIconSize ( cover->size () );
    for ( auto* label : { songTitle, songArtist } )
        label->setText ( label->fontMetrics ().elidedText ( label->toolTip (), Qt::ElideRight, label->width () ) );
    const int span = qMin ( 146, usable / int ( lyricTools.size () ) );
    int       x    = margin + ( usable - span * lyricTools.size () ) / 2;
    for ( auto* command : lyricTools )
    {
        command->setGeometry ( x, toolsY + ( toolsH - 38 ) / 2, span, 38 );
        x += span;
    }
    int  rowY  = toolsY + toolsH;
    auto shelf = [ & ] ( QLabel* title, QPushButton* browse, const auto& items, bool recent )
    {
        const bool populated = !items.isEmpty ();
        title->setVisible ( populated );
        browse->setVisible ( populated );
        if ( !populated )
            return;
        title->setGeometry ( margin, rowY, usable - 110, 32 );
        browse->setGeometry ( right - 75, rowY, 75, 32 );
        rowY += 42;
        const int columns = recent ? qBound ( 1, usable / 233, 4 ) : qBound ( 2, usable / 158, 6 );
        const int gap     = recent ? 10 : 5;
        const int span    = ( usable - gap * ( columns - 1 ) ) / columns;
        const int boxH    = recent ? 64 : span + 47;
        const int visible = qMin ( int ( items.size () ), columns * ( recent ? 2 : 1 ) );
        for ( int i = 0; i < items.size (); ++i )
        {
            auto* tile   = static_cast<MediaTile*> ( items[ i ] );
            tile->bright = look.light;
            tile->setVisible ( i < visible );
            if ( i < visible )
                tile->setGeometry (
                    margin + ( i % columns ) * ( span + gap ),
                    rowY + ( i / columns ) * ( boxH + gap ),
                    span,
                    boxH
                );
        }
        rowY += ( ( visible + columns - 1 ) / columns ) * ( boxH + gap ) + 11;
    };
    shelf ( recentHeader, browseRecent, recentCards, true );
    shelf ( collectionHeader, browseCollection, collectionCards, false );
    welcome->setMinimumHeight ( rowY );
}

void Library::refresh ()
{
    if ( overview )
        overview->refreshStyle ();
    const auto manual = Sources::read ( prefs, false );
    if ( manual != sources->order () )
    {
        sources->setOrder ( manual );
        if ( active == Page::Search && scope->currentIndex () == LyricSearch )
            refreshSearch ();
    }
    const bool empty  = play.mode () == Playback::Mode::Follow && !play.track ().available;
    const bool remote = play.mode () == Playback::Mode::Follow;
    const auto detail = play.artist ().isEmpty () ? play.sourceText () : play.artist () + "  ·  " + play.sourceText ();
    homeTitle->setText (
        empty                               ? QStringLiteral ( "同步歌词" )
        : play.document ().lines.isEmpty () ? QStringLiteral ( "暂无歌词" )
                                            : QStringLiteral ( "当前曲目" )
    );
    songTitle->setToolTip ( empty ? QStringLiteral ( "等待播放" ) : play.title () );
    songArtist->setToolTip ( empty ? QStringLiteral ( "在本机播放 Spotify，或拖入歌词文件" ) : detail );
    auto action = [] ( QPushButton* button, const QString& text, const QString& glyph )
    {
        static_cast<HomeCommand*> ( button )->symbol = glyph;
        button->setText ( text );
        button->setAccessibleName ( text );
        button->setToolTip ( text );
    };
    action (
        activate,
        empty ? QStringLiteral ( "播放静音示例" ) : QStringLiteral ( "整页歌词" ),
        empty ? "play" : "captions"
    );
    action (
        account,
        !remote ? QStringLiteral ( "恢复同步" )
        : empty ? QStringLiteral ( "匹配设置" )
                : QStringLiteral ( "同步歌词栏" ),
        !remote ? "headphones"
        : empty ? "sliders-horizontal"
                : "picture-in-picture-2"
    );
    if ( !remote )
        account->setToolTip ( QStringLiteral ( "退出静音预览，恢复跟随 Spotify 播放" ) );
    cover->setAccessibleName ( activate->text () );
    cover->setToolTip ( activate->text () );
    const auto& image = play.cover ();
    const auto  key   = empty ? ( look.light ? -2 : -3 ) : image.cacheKey ();
    if ( artworkKey != key )
    {
        artworkKey = key;
        if ( empty )
        {
            QPixmap icon ( 112, 112 );
            icon.fill ( Qt::transparent );
            icon.setDevicePixelRatio ( 2 );
            QPainter painter ( &icon );
            drawGlyph (
                painter,
                "audio-lines",
                QRectF ( 2, 2, 52, 52 ),
                QColor ( look.light ? "#357260" : "#86b9a8" )
            );
            painter.end ();
            cover->setIcon ( QIcon ( icon ) );
        }
        else
            cover->setIcon ( artIcon ( image, 150, 6 ) );
    }
    const QString color = look.light ? "#121d19" : "#f1f2f3";
    for ( auto* label : { heading, homeTitle, songTitle, status, recentHeader, collectionHeader } )
        label->setStyleSheet ( "QLabel { color:" + color + "; background:transparent; }" );
    songArtist->setStyleSheet ( look.light ? "color:#43564d;" : "color:#a2a7a7;" );
    const auto rule = look.light ? "background:#d9dedc;" : "background:#2d2f30;";
    topRule->setStyleSheet ( rule );
    bottomRule->setStyleSheet ( rule );
    lyricHost->setStyleSheet ( look.light ? "QWidget#homeLyrics {background:#1b2220;}" : "" );
    welcome->update ();
    layoutHome ();
}

void Library::go ( Page page, const QString& queryText, bool lyrics )
{
    if ( page == Page::Search && !lyrics && queryText.isEmpty () )
    {
        if ( active == Page::Search )
        {
            focusSearch ();
            return;
        }
        if ( linked && lastSearch )
        {
            const auto saved = *lastSearch;
            navigate ( page, saved.term, saved.scope, {}, &saved );
            return;
        }
    }
    navigate ( page, queryText, lyrics ? LyricSearch : AllMusic );
}

void Library::focusSearch ()
{
    if ( active != Page::Search )
        go ( Page::Search );
    search->setFocus ( Qt::ShortcutFocusReason );
    search->selectAll ();
}

void Library::goBack ()
{
    if ( active == Page::Search && linked && music && music->revision && currentScope != AllMusic
         && currentScope != LyricSearch && music->term == search->text ().trimmed () )
    {
        scope->setCurrentIndex ( AllMusic );
        return;
    }
    if ( history.isEmpty () )
    {
        go ( Page::Home );
        return;
    }
    const auto last = history.takeLast ();
    navigate ( last.page, last.term, last.scope, last.collection, &last );
}

void Library::navigate (
    Page               page,
    const QString&     term,
    int                mode,
    const SpotifyItem& target,
    const Location*    restore,
    const SpotifyPage* fromShare
)
{
    if ( page == Page::Home )
        history.clear ();
    if ( active != Page::Home )
    {
        rememberSearch ();
        const Location previous{
            active,
            scope->currentIndex (),
            offset,
            results->currentRow (),
            results->verticalScrollBar ()->value (),
            search->text (),
            collection,
            listing,
            searching || ( active == Page::Queue && queueRefresh.isActive () ),
            group,
            playlist,
            active == Page::Search ? music : nullptr
        };
        if ( active == Page::Search && currentScope != LyricSearch && linked && music
             && music->term == previous.term.trimmed () && !searching
             && ( music->revision || !music->pages.isEmpty () ) )
            lastSearch = std::make_unique<Location> ( previous );
        if ( !restore && !fromShare && page != Page::Home
             && ( active != page || collection.uri != target.uri || ( page == Page::Search && mode != currentScope ) ) )
        {
            history.append ( previous );
            if ( history.size () > 12 )
                history.removeFirst ();
        }
    }
    stopScan ();
    playlist        = restore ? restore->playlist : Playlist{};
    resumeRow       = -1;
    active          = page;
    group           = restore ? restore->group : SpotifyReleases::All;
    offset          = restore ? restore->offset : 0;
    collection      = target;
    collectionImage = {};
    collectionArt->clear ();
    heading->clear ();
    lookup.cancel ();
    service->cancelList ();
    queueRefresh.stop ();
    searching       = false;
    showingOverview = false;
    waitingScope    = -1;
    results->clear ();
    listing = {};
    candidates.clear ();
    stack->setCurrentIndex ( page == Page::Home ? 0 : 1 );
    if ( playlistSearch )
        // filterPlaylist ignores the restored term. Keep textChanged available
        // to the embedded clear button when switching directly between lists.
        playlistSearch->setText ( playlist.term );
    if ( page == Page::Home )
        refresh ();
    else if ( page == Page::Search )
    {
        setupSearch ();
        if ( restore )
            music = restore->music;
        const QSignalBlocker block ( scope );
        scope->setCurrentIndex ( mode );
        currentScope = mode;
        search->setText ( term );
        refreshSearch ();
    }
    if ( page != Page::Shared && !collection.imageUrl.isEmpty () )
        service->requestCover ( collection.imageUrl, 224 );
    else if ( active == Page::Artist && linked && !restore && !fromShare )
        service->artistProfile ( collection.uri );
    if ( linked && active == Page::Album )
    {
        ensureAlbumControls ();
        checkAlbums ( { collection } );
    }
    const bool resume =
        restore && page != Page::Search && ( linked || ( page == Page::Queue && service->soloistActive () ) )
        && !restore->pending
        && ( !restore->listing.items.isEmpty () || !playlist.pages.isEmpty () || page == Page::SavedAlbums );
    if ( fromShare && page == Page::Album && ( !fromShare->items.isEmpty () || fromShare->total == 0 ) )
    {
        searching = true;
        viewTracks ( *fromShare );
    }
    else if ( resume )
    {
        offset = restore->offset;
        if ( playlist.filtering () )
            renderFilter ();
        else
        {
            searching = true;
            viewTracks ( restore->listing );
        }
    }
    else if ( page != Page::Search && page != Page::Home )
    {
        if ( restore && page == Page::SavedAlbums )
        {
            resumeRow    = restore->row;
            resumeScroll = restore->scroll;
        }
        query ();
    }
    emit pageChanged ();
    if ( restore && page == Page::Search && mode != LyricSearch && linked )
    {
        offset = restore->offset;
        if ( restoreSearch ( true ) )
            return;
        if ( restore->pending && !term.isEmpty () )
            query ();
    }
    if ( resume )
    {
        restoreRow ( restore->row, restore->scroll );
        results->setFocus ( Qt::BacktabFocusReason );
    }
    else if ( active == Page::Search )
        focusSearch ();
}

QString Library::releaseSummary ( bool compact ) const
{
    QStringList info;
    if ( !compact && active == Page::Artist )
        info << QStringLiteral ( "艺人" ) << groups[ int ( group ) ]->accessibleName ();
    if ( listing.total >= 0 )
        info << QStringLiteral ( "%1 张唱片" ).arg ( listing.total );
    if ( offset > 0 || listing.nextOffset > offset )
        info << QStringLiteral ( "第 %1 页" ).arg ( offset / ( active == Page::Artist ? 10 : 50 ) + 1 );
    return info.join ( compact ? QStringLiteral ( " · " ) : QStringLiteral ( "   ·   " ) );
}

void Library::updateHeader ()
{
    QString title;
    switch ( active )
    {
    case Page::Home:
        return;
    case Page::Search:
        title = QStringLiteral ( "搜索" );
        break;
    case Page::Playlists:
        title = QStringLiteral ( "你的歌单" );
        break;
    case Page::Liked:
        title = QStringLiteral ( "已点赞的歌曲" );
        break;
    case Page::Artist:
        title = collection.title.isEmpty () ? QStringLiteral ( "艺人" ) : collection.title;
        break;
    case Page::SavedAlbums:
        title = QStringLiteral ( "收藏的专辑" );
        break;
    case Page::Recent:
        title = QStringLiteral ( "最近播放" );
        break;
    case Page::Queue:
        title = QStringLiteral ( "播放队列" );
        break;
    case Page::Playlist:
        title = collection.title.isEmpty () ? QStringLiteral ( "歌单" ) : collection.title;
        break;
    case Page::Album:
        title = collection.title.isEmpty () ? QStringLiteral ( "专辑" ) : collection.title;
        break;
    case Page::Shared:
        title = collection.uri.startsWith ( "spotify:album:" )    ? QStringLiteral ( "分享的专辑" )
              : collection.uri.startsWith ( "spotify:artist:" )   ? QStringLiteral ( "分享的艺人" )
              : collection.uri.startsWith ( "spotify:playlist:" ) ? QStringLiteral ( "分享的歌单" )
                                                                  : QStringLiteral ( "分享的歌曲" );
        break;
    }
    const auto& art = active == Page::Queue ? listing.current : collection;
    const bool  image =
        active != Page::Shared && ( width () > 495 || active == Page::Artist ) && !art.imageUrl.isEmpty ();
    const int artSize = active == Page::Artist ? ( width () < 530 ? 54 : 88 ) : 58;
    collectionArt->setFixedSize ( artSize, artSize );
    collectionArt->setAlignment ( Qt::AlignCenter );
    if ( image && !collectionImage.isNull () )
        collectionArt->setPixmap ( collectionImage.pixmap ( collectionArt->size (), devicePixelRatioF () ) );
    collectionArt->setVisible ( image );
    heading->setToolTip ( title );
    heading->setFont ( textFont ( width () < 530 ? 22 : active == Page::Artist ? 35 : 29, QFont::Bold ) );
    const auto margins = browser->layout ()->contentsMargins ();
    int        room    = width () - margins.left () - margins.right () - ( image ? artSize + 13 : 0 );
    if ( !external->isHidden () )
        room -= external->width () + 13;
    if ( !playAll->isHidden () )
        room -= playAll->width () + 13;
    if ( newPlaylist && !newPlaylist->isHidden () )
        room -= newPlaylist->width () + 13;
    if ( editDetails && !editDetails->isHidden () )
        room -= editDetails->width () + 13;
    if ( saveCollection && !saveCollection->isHidden () )
        room -= saveCollection->width () + 13;
    if ( !reloadList->isHidden () )
        room -= reloadList->width () + 13;
    heading->setText ( heading->fontMetrics ().elidedText ( title, Qt::ElideRight, qMax ( 40, room ) ) );
    if ( !status->toolTip ().isEmpty () )
    {
        QString info = status->toolTip ();
        if ( active == Page::Artist && status->fontMetrics ().horizontalAdvance ( info ) > room
             && ( listing.total >= 0 || offset > 0 || listing.nextOffset > offset ) )
            info = releaseSummary ( true );
        if ( active == Page::Playlist && width () < 530 && !playlist.filtering () && !listing.items.isEmpty ()
             && listing.items.first ().position >= 0 && listing.items.last ().position >= 0 && listing.total > 0 )
            info = QStringLiteral ( "第 %1–%2 项  ·  共 %3 项" )
                       .arg ( listing.items.first ().position + 1 )
                       .arg ( listing.items.last ().position + 1 )
                       .arg ( listing.total );
        status->setText ( status->fontMetrics ().elidedText ( info, Qt::ElideRight, qMax ( 40, room ) ) );
    }
}

void Library::refreshSelection ()
{
    updateAlbumButtons ();
    const bool lyrics = active == Page::Search && scope->currentIndex () == LyricSearch;
    const int  i      = results->currentRow ();
    const auto song   = listing.items.value ( i );
    updatePlaylistActions ( song );
    const bool track   = song.uri.startsWith ( "spotify:track:" );
    const bool episode = song.uri.startsWith ( "spotify:episode:" );
    const bool artist  = song.uri.startsWith ( "spotify:artist:" );
    const bool context =
        song.uri.startsWith ( "spotify:album:" ) || song.uri.startsWith ( "spotify:playlist:" ) || artist;
    const bool local = service->soloistActive ();
    addToQueue->setVisible ( ( linked || local ) && ( track || ( episode && !local ) ) );
    addToQueue->setEnabled ( song.playable );
    showAlbum->setVisible ( linked && track && !song.albumUri.isEmpty () && active != Page::Album );
    showArtist->setVisible ( linked && !song.artists.isEmpty () && active != Page::Artist );
    openResult->setVisible (
        lyrics
        || ( ( linked || local ) && ( track || context || ( episode && ( local || active == Page::Playlist ) ) ) )
    );
    openResult->setEnabled ( i >= 0 && ( lyrics || context || song.playable ) );
    const auto style = active == Page::Shared ? playAll->styleSheet () : addToQueue->styleSheet ();
    if ( openResult->styleSheet () != style )
        openResult->setStyleSheet ( style );
    auto text = lyrics  ? QStringLiteral ( "预览歌词" )
              : artist  ? QStringLiteral ( "查看作品" )
              : context ? QStringLiteral ( "打开" )
                        : QStringLiteral ( "播放" );
    openResult->setAccessibleName ( text );
    openResult->setToolTip ( text );
    openResult->setText ( text );
    openResult->setIcon ( actionIcon ( lyrics ? "check" : artist ? "disc-3" : context ? "folder-open" : "play" ) );
}

void Library::showInfo ( const QString& text )
{
    status->setToolTip ( {} );
    status->setText ( text );
    status->setVisible ( !text.isEmpty () );
}

void Library::refreshSearch ()
{
    if ( active != Page::Search )
        return;
    if ( music && music->term != search->text ().trimmed () )
        rememberSearch ();
    showingOverview = false;
    waitingScope    = -1;
    searchHint.clear ();
    offset    = 0;
    searching = false;
    service->cancelList ();
    results->clear ();
    listing = {};
    candidates.clear ();
    lookup.cancel ();
    const bool lyrics  = scope->currentIndex () == LyricSearch;
    const bool albums  = scope->currentIndex () == Albums;
    const bool artists = scope->currentIndex () == Artists;
    search->setPlaceholderText (
        scope->currentIndex () == AllMusic ? QStringLiteral ( "搜索音乐或粘贴 Spotify 链接" )
        : artists                          ? QStringLiteral ( "输入艺人名，按回车搜索" )
        : lyrics                           ? QStringLiteral ( "歌名，或 歌名 / 艺人" )
        : albums                           ? QStringLiteral ( "输入专辑名或艺人，按回车搜索" )
                                           : QStringLiteral ( "输入曲名或艺人，按回车搜索" )
    );
    sources->setVisible ( lyrics );
    adjustBrowser ();
    if ( scope->currentIndex () == AllMusic )
        showInfo ( {} );
    else if ( artists )
        showInfo ( QStringLiteral ( "查找 Spotify 艺人，打开后浏览唱片" ) );
    else if ( scope->currentIndex () == PlaylistSearch )
        showInfo ( {} );
    else if ( !lyrics )
        showInfo (
            albums ? QStringLiteral ( "搜索 Spotify 专辑，打开后查看全部曲目" )
                   : QStringLiteral ( "查找 Spotify 曲目，双击使用 Spotify 播放" )
        );
    else if ( sources->order ().isEmpty () )
        showInfo ( QStringLiteral ( "请至少选择一个歌词来源" ) );
    else
        showInfo ( QStringLiteral ( "回车将歌名和艺人发送到 %1" ).arg ( sources->description () ) );
}

void Library::searchSpotify ( const QString& term )
{
    if ( openShare ( term ) )
        return;
    go ( Page::Search, term, false );
    if ( !term.isEmpty () )
        query ();
}

bool Library::openShare ( const QString& term )
{
    const auto uri = spotify_data::sharedUri ( term );
    if ( !uri )
        return false;
    if ( uri->isEmpty () )
    {
        if ( active != Page::Search )
            navigate ( Page::Search, {}, AllMusic );
        else
            refreshSearch ();
        showInfo (
            QStringLiteral ( "请粘贴完整的 open.spotify.com 链接或 Spotify URI，支持歌曲、专辑、歌单和艺人。" )
        );
        focusSearch ();
        return true;
    }
    if ( active == Page::Search )
    {
        // Restore the search that preceded the paste when Back is pressed. Never retain tracking parameters.
        search->setText ( music && currentScope != LyricSearch ? music->term : QString () );
    }
    if ( collection.uri == *uri && ( searching || !listing.items.isEmpty () ) )
    {
        focusResults ();
        return true;
    }
    SpotifyItem shared;
    shared.uri      = *uri;
    shared.playable = false;
    navigate ( Page::Shared, {}, Songs, shared );
    return true;
}

void Library::receiveShare ( const SpotifyItem& item, const SpotifyPage& tracks )
{
    if ( !linked || active != Page::Shared || !searching || item.uri != collection.uri )
        return;
    if ( spotify_data::validUri ( item.uri, "track" ) )
    {
        collection = item;
        viewTracks ( { { item } } );
        focusResults ();
        return;
    }
    // Replace the transient lookup in-place. Back goes to the prior collection or search, not a loading screen.
    const auto page = item.uri.startsWith ( "spotify:album:" )  ? Page::Album
                    : item.uri.startsWith ( "spotify:artist:" ) ? Page::Artist
                                                                : Page::Playlist;
    navigate ( page, {}, Songs, item, nullptr, &tracks );
}

void Library::query ( bool refresh )
{
    const auto term = search->text ().trimmed ();
    if ( active == Page::Search && openShare ( term ) )
        return;
    const bool catalog = active == Page::Search && scope->currentIndex () != LyricSearch;
    if ( catalog && linked && !term.isEmpty () )
    {
        if ( music && music->term == term )
        {
            if ( searching && waitingOffset == offset && ( waitingScope == currentScope || waitingScope == AllMusic ) )
                return;
            if ( !refresh && restoreSearch ( false ) )
                return;
        }
        else
        {
            music       = std::make_shared<SearchSession> ();
            music->term = term;
        }
    }
    showingOverview = false;
    searchHint.clear ();
    waitingScope = -1;
    service->cancelList ();
    searching = false;
    results->clear ();
    listing = {};
    candidates.clear ();
    adjustBrowser ();
    if ( active == Page::Search && term.isEmpty () )
    {
        showInfo ( QStringLiteral ( "请输入搜索词" ) );
        return;
    }
    if ( active == Page::Search && scope->currentIndex () == LyricSearch )
    {
        if ( sources->order ().isEmpty () )
        {
            showInfo ( QStringLiteral ( "请至少选择一个歌词来源" ) );
            return;
        }
        showInfo ( QStringLiteral ( "正在搜索 %1…" ).arg ( sources->description () ) );
        lookup.search (
            term.section ( " / ", 0, 0 ).trimmed (),
            term.section ( " / ", 1 ).trimmed (),
            0,
            sources->order ()
        );
        return;
    }
    if ( !linked && !( active == Page::Queue && service->soloistActive () ) )
    {
        if ( active == Page::Search )
        {
            showInfo ( {} );
            searchWelcome->findChild<QPushButton*> ( "searchConnect" )->setFocus ( Qt::TabFocusReason );
            return;
        }
        showInfo (
            active == Page::Shared  ? QStringLiteral ( "连接 Spotify 后即可查看分享内容。" )
            : active == Page::Queue ? QStringLiteral ( "连接 Spotify 并播放音乐，即可查看队列。" )
                                    : QStringLiteral ( "仅跟随本机播放时，无需连接账户。" )
        );
        if ( auto* button = browser->findChild<QPushButton*> ( "resultsAccount" ) )
            button->setFocus ( Qt::TabFocusReason );
        return;
    }
    searching = true;
    showInfo ( QStringLiteral ( "正在读取 Spotify…" ) );
    adjustBrowser ();
    if ( active == Page::Shared )
        service->resolveShare ( collection.uri );
    else if ( active == Page::Recent )
    {
        if ( !recentItems.isEmpty () )
            viewTracks ( { recentItems } );
        else
            service->loadHome ( true );
    }
    else if ( active == Page::Search )
    {
        waitingScope  = refresh && music->revision && !offset ? AllMusic : currentScope;
        waitingOffset = offset;
        service->search (
            term,
            waitingScope == AllMusic         ? SpotifySearch::All
            : waitingScope == Artists        ? SpotifySearch::Artist
            : waitingScope == Albums         ? SpotifySearch::Album
            : waitingScope == PlaylistSearch ? SpotifySearch::Playlist
                                             : SpotifySearch::Track,
            offset
        );
    }
    else if ( active == Page::SavedAlbums )
        service->savedAlbums ( offset );
    else if ( active == Page::Artist )
        service->artistAlbums ( collection.uri, group, offset );
    else if ( active == Page::Liked )
        service->likedTracks ( offset );
    else if ( active == Page::Playlists )
        service->playlists ( offset );
    else if ( active == Page::Playlist )
    {
        if ( playlist.pages.contains ( offset ) )
            viewTracks ( playlist.pages.value ( offset ) );
        else
            service->playlistTracks ( collection.uri, offset );
    }
    else if ( active == Page::Album )
        service->albumTracks ( collection.uri, offset );
    else if ( active == Page::Queue )
        service->queue ();
}

void Library::displayShelf ( bool recent, const QList<SpotifyItem>& items )
{
    auto& shelf  = recent ? recentCards : collectionCards;
    auto& stored = recent ? recentItems : collectionItems;
    stored       = items;
    qDeleteAll ( shelf );
    shelf.clear ();
    const int count = qMin ( int ( items.size () ), recent ? 8 : 6 );
    for ( int i = 0; i < count; ++i )
    {
        const auto& song = items[ i ];
        auto*       tile = new MediaTile ( song, recent, welcome );
        tile->setObjectName ( ( recent ? "recentItem" : "playlistItem" ) + QString::number ( i ) );
        connect (
            tile,
            &QAbstractButton::clicked,
            this,
            [ this, tile ]
            {
                playItem ( tile->item );
            }
        );
        connect (
            tile,
            &QWidget::customContextMenuRequested,
            this,
            [ this, tile ] ( const QPoint& pt )
            {
                const auto song = tile->item;
                itemActions ( song, tile->mapToGlobal ( pt ) );
            }
        );
        shelf << tile;
        if ( !song.imageUrl.isEmpty () )
            service->requestCover ( song.imageUrl, recent ? 150 : 384 );
    }
    layoutHome ();
}

void Library::receiveCover ( const QString& url, const QImage& image )
{
    if ( url.isEmpty () || image.isNull () )
        return;
    if ( overview )
        overview->receiveCover ( url, image );
    for ( const auto* items : { &recentCards, &collectionCards } )
    {
        for ( auto* widget : *items )
        {
            auto* tile = static_cast<MediaTile*> ( widget );
            if ( tile->item.imageUrl != url )
                continue;
            tile->artwork = image;
            tile->update ();
        }
    }
    if ( active != Page::Shared && ( collection.imageUrl == url || listing.current.imageUrl == url ) )
    {
        collectionImage = catalogIcon ( image, 100, 10 );
        collectionArt->setPixmap ( collectionImage.pixmap ( collectionArt->size (), devicePixelRatioF () ) );
    }
    const auto& songs = listing.items;
    QIcon       small;
    for ( int i = 0; i < songs.size () && i < results->count (); ++i )
    {
        if ( songs[ i ].imageUrl != url )
            continue;
        if ( small.isNull () )
            small = catalogIcon (
                image,
                active == Page::Shared ? 320
                : songs[ i ].uri.startsWith ( "spotify:album:" ) || songs[ i ].uri.startsWith ( "spotify:artist:" )
                        || ( active == Page::Search && currentScope == PlaylistSearch )
                    ? 220
                    : 48,
                active == Page::Shared ? 14 : 0
            );
        results->item ( i )->setIcon ( small );
    }
}

void Library::loadCovers ()
{
    if ( active == Page::Home || active == Page::Album || listing.items.isEmpty () || !results->isVisible () )
        return;
    // A saved-albums page contains up to 50 covers. Fetch the viewport and
    // one row around it, coalescing requests during a scroll.
    const auto visible = results->viewport ()->rect ().adjusted ( 0, -100, 0, 100 );
    int        first   = 0;
    if ( playlist.filtering () )
        first = qMax ( 0, results->indexAt ( { 1, 1 } ).row () - 2 );
    for ( int i = first; i < listing.items.size () && i < results->count (); ++i )
    {
        const auto& song  = listing.items.at ( i );
        auto*       entry = results->item ( i );
        if ( playlist.filtering () && results->visualItemRect ( entry ).top () > visible.bottom () )
            break;
        if ( song.imageUrl.isEmpty () || requestedCovers.contains ( song.imageUrl ) )
            continue;
        if ( !entry->icon ().isNull () || !visible.intersects ( results->visualItemRect ( entry ) ) )
            continue;
        requestedCovers.insert ( song.imageUrl );
        const bool card = song.uri.startsWith ( "spotify:album:" ) || song.uri.startsWith ( "spotify:artist:" )
                       || ( active == Page::Search && currentScope == PlaylistSearch );
        service->requestCover ( song.imageUrl, active == Page::Shared ? 640 : card ? 384 : 100 );
    }
}

void Library::viewTracks ( const SpotifyPage& page )
{
    if ( active == Page::Playlist && scanOffset >= 0 )
    {
        const int loaded = scanOffset;
        scanOffset       = -1;
        playlist.pages.insert ( loaded, page );
        renderFilter ( loaded );
        return;
    }
    if ( !searching || active == Page::Home || ( active == Page::Search && scope->currentIndex () == LyricSearch ) )
        return;
    if ( active == Page::Search && waitingScope == AllMusic )
        return;
    if ( active == Page::Search && waitingScope >= 0 && music )
    {
        if ( waitingScope != currentScope || music->term != search->text ().trimmed () )
            return;
        const int key = currentScope * 1000 + offset;
        music->pages.insert ( key, page );
        if ( music->pages.size () > 12 )
        {
            for ( int candidate : music->pages.keys () )
                if ( candidate % 1000 && candidate != key )
                {
                    music->pages.remove ( candidate );
                    break;
                }
        }
        waitingScope = -1;
    }
    searching = false;
    if ( active == Page::Playlist )
    {
        playlist.error.clear ();
        playlist.pages.insert ( offset, page );
        if ( playlist.filtering () )
            renderFilter ();
        else
        {
            listing = page;
            renderTracks ();
        }
        if ( playlist.focusPosition >= 0 )
        {
            for ( int i = 0; i < page.items.size (); ++i )
                if ( page.items[ i ].position == playlist.focusPosition )
                {
                    playlist.row    = i;
                    playlist.scroll = 0;
                    break;
                }
            for ( int i = 0; i < listing.items.size (); ++i )
                if ( listing.items[ i ].position == playlist.focusPosition )
                {
                    restoreRow ( i, playlist.focusScroll );
                    break;
                }
            playlist.focusPosition = -1;
            playlist.focusScroll   = 0;
        }
        return;
    }
    listing = page;
    if ( active == Page::Search && listing.items.isEmpty () )
        searchHint = listing.nextOffset > offset    ? QStringLiteral ( "翻到下一页继续查找" )
                   : currentScope == PlaylistSearch ? QStringLiteral ( "试试更短的歌单名称" )
                                                    : QStringLiteral ( "没有找到匹配项，试试缩短关键词" );
    if ( active == Page::SavedAlbums )
    {
        for ( const auto& album : listing.items )
            if ( !pendingAlbums.contains ( album.uri ) )
                albumStates.insert ( album.uri, AlbumState::Saved );
    }
    else if ( active == Page::Artist || ( active == Page::Search && scope->currentIndex () == Albums ) )
    {
        checkAlbums ( listing.items );
    }
    renderTracks ();
    if ( active == Page::SavedAlbums && resumeRow >= 0 )
    {
        restoreRow ( resumeRow, resumeScroll );
        resumeRow = -1;
    }
}

void Library::markAlbums ()
{
    for ( int i = 0; i < listing.items.size () && i < results->count (); ++i )
    {
        const auto& uri = listing.items.at ( i ).uri;
        if ( !uri.startsWith ( "spotify:album:" ) )
            continue;
        const auto state = albumStates.value ( uri );
        results->item ( i )->setData ( SavedAlbum, state == AlbumState::Saved || state == AlbumState::Removing );
    }
    updateAlbumButtons ();
}

void Library::renderTracks ( int first )
{
    const auto& songs = listing.items;
    if ( first == 0 )
    {
        results->clear ();
        requestedCovers.clear ();
        coverDelay.stop ();
    }
    for ( int i = first; i < songs.size (); ++i )
    {
        const auto& song     = songs[ i ];
        const bool  album    = song.uri.startsWith ( "spotify:album:" ),
                    playlist = song.uri.startsWith ( "spotify:playlist:" );
        const bool  profile  = song.uri.startsWith ( "spotify:artist:" );
        const bool  episode  = song.uri.startsWith ( "spotify:episode:" );
        const auto  type     = profile  ? QStringLiteral ( "艺人" )
                             : playlist ? QStringLiteral ( "歌单" )
                             : episode  ? QStringLiteral ( "播客" )
                                        : QString ();
        const auto  artist   = type.isEmpty ()        ? song.artist
                             : song.artist.isEmpty () ? type
                                                      : type + "   ·   " + song.artist;
        const auto  time     = !song.playable    ? QStringLiteral ( "不可用" )
                             : album             ? song.releaseDate.left ( 4 )
                             : song.duration > 0 ? clockText ( song.duration )
                                                 : QString ();
        auto*       row      = new QListWidgetItem ( song.title + "\n" + artist );
        row->setData ( SongTitle, song.title );
        row->setData ( Artist, artist );
        if ( active == Page::Shared )
        {
            row->setData ( SharedTrack, true );
            row->setSizeHint ( QSize ( 100, qMax ( 108, results->viewport ()->height () - 1 ) ) );
        }
        row->setData (
            ArtistLink,
            linked && !song.artists.isEmpty ()
                && !(
                    active == Page::Artist && song.artists.size () == 1 && song.artists.first ().uri == collection.uri
                )
        );
        if ( album )
        {
            row->setData ( Release, releaseText ( song ) );
            row->setData ( SavedAlbum, albumStates.value ( song.uri ) == AlbumState::Saved );
        }
        else if ( playlist && song.trackCount >= 0 )
            row->setData ( Release, QStringLiteral ( "%1 项" ).arg ( song.trackCount ) );
        if ( active == Page::Album )
            row->setData ( SongOrder, ( song.position < 0 ? offset + i : song.position ) + 1 );
        else
            row->setData ( Album, song.album );
        if ( active == Page::Playlist && song.position >= 0 )
        {
            row->setData ( PlaylistOrder, song.position + 1 );
            row->setData ( Qt::AccessibleDescriptionRole, QStringLiteral ( "歌单第 %1 项" ).arg ( song.position + 1 ) );
        }
        row->setData ( Duration, time );
        row->setData ( Available, song.playable );
        row->setData (
            Glyph,
            profile                          ? "mic"
            : playlist                       ? "list-music"
            : album || active == Page::Album ? "disc-3"
            : episode                        ? "radio"
                                             : "music"
        );
        row->setToolTip (
            song.title + "\n" + artist + ( song.album.isEmpty () ? QString () : "\n" + song.album )
            + ( album ? "\n" + releaseText ( song ) : QString () )
        );
        results->addItem ( row );
    }
    if ( active == Page::Shared )
        showInfo (
            collection.playable ? QStringLiteral ( "Spotify   ·   回车播放，Ctrl+Enter 加入队列" )
                                : QStringLiteral ( "Spotify   ·   当前地区或账户无法播放" )
        );
    else if ( playlist.filtering () )
    {
        const int missing = playlist.nextMissing ();
        if ( !playlist.error.isEmpty () )
            showInfo ( playlist.error );
        else if ( missing >= 0 )
            showInfo ( QStringLiteral ( "正在检索歌单   ·   已读取 %1 项" ).arg ( playlist.loaded () ) );
        else
            showInfo ( QStringLiteral ( "已检索 %1 项" ).arg ( playlist.loaded () ) );
        status->setToolTip ( status->text () );
        matchCount->setText ( QStringLiteral ( "匹配 %1 项" ).arg ( songs.size () ) );
    }
    else if ( active == Page::Queue )
    {
        const auto& now = listing.current;
        if ( !now.imageUrl.isEmpty () )
            service->requestCover ( now.imageUrl, 140 );
        QString text =
            songs.isEmpty () ? QStringLiteral ( "队列为空" ) : QStringLiteral ( "接下来 %1 项" ).arg ( songs.size () );
        if ( !now.title.isEmpty () )
            text += QStringLiteral ( "    ·    正在播放  " ) + now.title;
        showInfo ( text );
        status->setToolTip ( text );
    }
    else if ( active == Page::Artist || active == Page::SavedAlbums )
    {
        showInfo ( releaseSummary ( false ) );
        status->setToolTip ( status->text () );
    }
    else if ( active == Page::Playlist && songs.isEmpty () && listing.nextOffset <= offset )
        showInfo ( listing.total == 0 ? QStringLiteral ( "空歌单" ) : QStringLiteral ( "没有可显示的曲目" ) );
    else if ( active == Page::Search && currentScope == PlaylistSearch && songs.isEmpty () )
        showInfo (
            listing.nextOffset > offset ? QStringLiteral ( "本页没有可显示的歌单" )
                                        : QStringLiteral ( "没有找到可显示的歌单" )
        );
    else if ( songs.isEmpty () )
        showInfo (
            listing.nextOffset > offset ? QStringLiteral ( "本页没有可显示的内容，请查看下一页" )
                                        : QStringLiteral ( "没有找到内容" )
        );
    else
    {
        QString info;
        if ( active == Page::Album || active == Page::Playlist )
        {
            info = active == Page::Album ? releaseText ( collection ) : QStringLiteral ( "歌单" );
            if ( !collection.artist.isEmpty () )
                info += "   ·   " + collection.artist;
        }
        if ( info.isEmpty () || listing.nextOffset > offset || offset )
        {
            if ( !info.isEmpty () )
                info += "   ·   ";
            info +=
                QStringLiteral ( "第 %1 至 %2 项" )
                    .arg ( songs.first ().position >= 0 ? songs.first ().position + 1 : offset + 1 )
                    .arg ( songs.last ().position >= 0 ? songs.last ().position + 1 : offset + int ( songs.size () ) );
        }
        if ( listing.total >= 0 && !( active == Page::Album && collection.trackCount > 0 ) )
            info += QStringLiteral ( "   ·   共 %1 项" ).arg ( listing.total );
        showInfo ( info );
        if ( active == Page::Album || active == Page::Playlist )
            status->setToolTip ( info );
    }
    if ( !first && !songs.isEmpty () )
        results->setCurrentRow ( 0 );
    adjustBrowser ();
    if ( !songs.isEmpty () )
        QTimer::singleShot ( 0, this, &Library::loadCovers );
}

void Library::viewMatches ( const QList<LyricMatch>& matches, const QString& error )
{
    if ( active != Page::Search || scope->currentIndex () != LyricSearch )
        return;
    candidates = matches;
    results->clear ();
    for ( const auto& song : matches )
    {
        const QString timed = song.synced ? QStringLiteral ( "已同步" ) : QStringLiteral ( "纯文本" );
        auto*         row   = new QListWidgetItem (
            actionIcon ( song.synced ? "clock-3" : "file-text" ),
            song.title + "    " + clockText ( song.duration ) + "\n" + song.artist + "   ·   " + timed + "   ·   "
                + song.source,
            results
        );
        row->setToolTip ( song.album );
    }
    if ( !error.isEmpty () && matches.isEmpty () )
        showInfo ( error );
    else if ( matches.isEmpty () )
        showInfo ( QStringLiteral ( "没有匹配的歌词，试试只输入歌名" ) );
    else
    {
        showInfo ( QStringLiteral ( "找到 %1 份歌词，双击预览并选择" ).arg ( matches.size () ) );
        results->setCurrentRow ( 0 );
    }
}

void Library::playContext ( const SpotifyItem& item, int position )
{
    if ( !item.playable )
    {
        emit notice ( QStringLiteral ( "此内容在当前设备或地区不可播放" ) );
        return;
    }
    if ( !linked && !service->soloistActive () )
    {
        play.connection ().showSpotifySettings ( this );
        return;
    }
    const auto uri = item.uri;
    play.setFollow ( true );
    service->play ( uri, position );
}

void Library::openAlbum ( const SpotifyItem& song )
{
    if ( song.albumUri.isEmpty () )
        return;
    navigate ( Page::Album, {}, Songs, recordFor ( song ) );
}

void Library::openArtists ( const QList<SpotifyArtist>& artists, const QString& fallback, const QPoint& where )
{
    if ( artists.isEmpty () || !linked )
    {
        navigate ( Page::Search, fallback, Artists );
        if ( linked && !fallback.trimmed ().isEmpty () )
            query ();
        return;
    }
    auto open = [ this ] ( SpotifyArtist artist )
    {
        if ( !linked || !spotify_data::validUri ( artist.uri, "artist" ) )
            return;
        if ( active == Page::Artist && collection.uri == artist.uri )
            return;
        navigate ( Page::Artist, {}, Songs, { artist.name, {}, {}, artist.uri, {} } );
    };
    if ( artists.size () == 1 )
    {
        open ( artists.constFirst () );
        return;
    }
    QMenu menu ( window () );
    menu.setObjectName ( "artistChoices" );
    for ( const auto& artist : artists )
    {
        auto* action = menu.addAction (
            actionIcon ( "mic" ),
            QString ( artist.name ).replace ( "&", "&&" ),
            this,
            [ open, artist ]
            {
                open ( artist );
            }
        );
        action->setEnabled ( artist.uri != collection.uri );
    }
    menu.exec ( where );
}

void Library::enqueue ( const SpotifyItem& song )
{
    if ( !linked && !service->soloistActive () )
    {
        play.connection ().showSpotifySettings ( this );
        return;
    }
    if ( song.playable )
        service->enqueue ( song.uri );
    else
        emit notice ( QStringLiteral ( "此内容暂时不可播放" ) );
}

void Library::playItem ( const SpotifyItem& item )
{
    if ( item.uri.startsWith ( "spotify:artist:" ) )
        navigate ( Page::Artist, {}, Songs, item );
    else if ( item.uri.startsWith ( "spotify:playlist:" ) )
        navigate ( Page::Playlist, {}, Songs, item );
    else if ( item.uri.startsWith ( "spotify:album:" ) )
        navigate ( Page::Album, {}, Songs, item );
    else if ( !item.playable )
        emit notice ( QStringLiteral ( "此内容在当前设备或地区不可播放" ) );
    else if ( service->soloistActive () )
        playContext ( item );
    else if ( active == Page::Playlist || active == Page::Album )
        playContext ( collection, item.position );
    else if ( item.uri.startsWith ( "spotify:track:" ) )
        playContext ( item );
    else
        emit notice ( QStringLiteral ( "请在 Spotify 客户端中播放此单集" ) );
}

void Library::activateRow ( int row )
{
    if ( row < 0 )
        return;
    if ( row < listing.items.size () )
    {
        playItem ( listing.items.at ( row ) );
    }
    else if ( row < candidates.size () )
    {
        const auto item = candidates[ row ];
        QDialog    dialog ( this );
        dialog.setWindowTitle ( QStringLiteral ( "预览歌词 · " ) + item.title + " · " + item.source );
        dialog.resize ( 580, 500 );
        auto* layout = new QVBoxLayout ( &dialog );
        auto* editor = new QPlainTextEdit ( item.text );
        editor->setReadOnly ( true );
        layout->addWidget ( editor );
        auto* buttons = new QDialogButtonBox ( QDialogButtonBox::Cancel );
        buttons->button ( QDialogButtonBox::Cancel )->setText ( QStringLiteral ( "取消" ) );
        buttons->addButton ( QStringLiteral ( "在主窗口中应用" ), QDialogButtonBox::AcceptRole );
        layout->addWidget ( buttons );
        connect ( buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
        connect ( buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
        const QString identity = play.identity ();
        if ( dialog.exec () == QDialog::Accepted )
        {
            if ( identity != play.identity () )
            {
                emit notice ( QStringLiteral ( "曲目已切换，请重新选择" ) );
                return;
            }
            QString error;
            auto    doc = Document::parse ( item.text, &error );
            if ( !error.isEmpty () )
            {
                emit notice ( error );
                return;
            }
            play.useMatch ( std::move ( doc ), item.title, item.artist, item.duration, item.source );
            emit showSong ( false );
        }
    }
}

QStringList Library::pins () const
{
    return prefs.value ( "spotify/pinLabels" ).toStringList ();
}
void Library::openPinned ( int i )
{
    auto uris = prefs.value ( "spotify/pinUris" ).toStringList ();
    if ( i >= 0 && i < uris.size () )
        navigate ( Page::Playlist, {}, Songs, { pins ().value ( i ), {}, {}, uris[ i ], {} } );
}
void Library::removePin ( int i )
{
    auto uris = prefs.value ( "spotify/pinUris" ).toStringList (), names = pins ();
    if ( i < 0 || i >= uris.size () || i >= names.size () )
        return;
    uris.removeAt ( i );
    names.removeAt ( i );
    prefs.setValue ( "spotify/pinUris", uris );
    prefs.setValue ( "spotify/pinLabels", names );
    emit pinsChanged ();
}
void Library::updatePlaylistActions ( const SpotifyItem& song )
{
    const bool create = linked && active == Page::Playlists;
    const bool details =
        linked && active == Page::Playlist && ( !playlist.pages.isEmpty () || playlist.error.isEmpty () );
    const bool add =
        linked && ( spotify_data::validUri ( song.uri, "track" ) || spotify_data::validUri ( song.uri, "episode" ) );
    if ( !newPlaylist && ( create || add || details ) )
    {
        auto make = [ this ] ( const QString& id, const QString& caption, const QString& glyph )
        {
            auto* button = new QPushButton ( actionIcon ( glyph ), caption, browser );
            button->setObjectName ( id );
            button->setAccessibleName ( caption );
            button->setToolTip ( caption );
            button->setCursor ( Qt::PointingHandCursor );
            button->setFixedHeight ( 38 );
            return button;
        };
        newPlaylist = make ( "playlistNew", "新建歌单", "plus" );
        newPlaylist->setStyleSheet ( playAll->styleSheet () );
        newPlaylist->setFixedWidth ( 108 );
        collectionActions->insertWidget ( collectionActions->indexOf ( reloadList ), newPlaylist );
        editDetails = make ( "playlistEdit", "编辑歌单", "pencil-line" );
        editDetails->setToolTip ( "编辑自己的歌单    F2" );
        editDetails->setStyleSheet ( addToQueue->styleSheet () );
        collectionActions->insertWidget ( collectionActions->indexOf ( external ), editDetails );
        addPlaylist = make ( "playlistAdd", "添加到歌单", "folder-plus" );
        addPlaylist->setStyleSheet ( addToQueue->styleSheet () );
        addPlaylist->setToolTip ( "添加到歌单    Ctrl+Shift+P" );
        resultActions->insertWidget ( resultActions->indexOf ( openResult ), addPlaylist );
        connect (
            newPlaylist,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                editPlaylist ();
            }
        );
        connect (
            editDetails,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                managePlaylist ( collection );
            }
        );
        connect (
            addPlaylist,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                editPlaylist ( listing.items.value ( results->currentRow () ) );
            }
        );
        auto* key = new QShortcut ( QKeySequence ( "Ctrl+Shift+P" ), results );
        key->setContext ( Qt::WidgetWithChildrenShortcut );
        connect (
            key,
            &QShortcut::activated,
            this,
            [ this ]
            {
                if ( addPlaylist->isVisible () )
                    addPlaylist->click ();
            }
        );
        auto* editKey = new QShortcut ( QKeySequence ( Qt::Key_F2 ), browser );
        editKey->setContext ( Qt::WidgetWithChildrenShortcut );
        connect (
            editKey,
            &QShortcut::activated,
            this,
            [ this ]
            {
                if ( editDetails->isVisible () )
                    editDetails->click ();
                else if ( active == Page::Playlists && results->currentRow () >= 0 )
                    managePlaylist ( listing.items.value ( results->currentRow () ) );
            }
        );
        auto move = [ this ] ( const QString& shortcut, int step )
        {
            auto* key = new QShortcut ( QKeySequence ( shortcut ), results );
            key->setContext ( Qt::WidgetWithChildrenShortcut );
            connect (
                key,
                &QShortcut::activated,
                this,
                [ this, step ]
                {
                    if ( moveTrack && moveTrack->isVisible () && moveTrack->isEnabled () )
                        managePlaylist ( collection, listing.items.value ( results->currentRow () ), step );
                }
            );
        };
        move ( "Ctrl+Shift+M", 0 );
        move ( "Alt+Up", -1 );
        move ( "Alt+Down", 1 );
        auto* removeKey = new QShortcut ( QKeySequence ( Qt::Key_Delete ), results );
        removeKey->setContext ( Qt::WidgetShortcut );
        removeKey->setAutoRepeat ( false );
        connect (
            removeKey,
            &QShortcut::activated,
            this,
            [ this ]
            {
                if ( active != Page::Playlist || !linked )
                    return;
                const auto song = listing.items.value ( results->currentRow () );
                if ( song.position >= 0 && spotify_data::validUri ( song.uri, "track" ) )
                    managePlaylist ( collection, song, 0, ItemAction::Remove );
            }
        );
    }
    if ( !newPlaylist )
        return;
    newPlaylist->setVisible ( create );
    editDetails->setVisible ( details );
    editDetails->setText ( width () < 770 ? QString () : editDetails->accessibleName () );
    editDetails->setFixedWidth ( width () < 770 ? 38 : 108 );
    if ( moveTrack )
    {
        moveTrack->setVisible ( details && add && song.position >= 0 );
        moveTrack->setText ( width () < 610 ? QString () : moveTrack->accessibleName () );
        moveTrack->setFixedWidth ( width () < 610 ? 38 : 108 );
    }
    addPlaylist->setVisible ( add );
    const bool icon = width () < 930;
    addPlaylist->setFixedWidth ( icon ? 37 : 115 );
    addPlaylist->setText ( icon ? QString () : addPlaylist->accessibleName () );
    resultActions->setSpacing ( add && width () < 530 ? 4 : -1 );
}

void Library::managePlaylist ( SpotifyItem target, SpotifyItem song, int step, ItemAction action )
{
    if ( !linked || !spotify_data::validUri ( target.uri, "playlist" ) )
        return;
    PlaylistEditor panel ( window () );
    auto*          writer = service->playlistWriter ( &panel );
    connect (
        service,
        &SpotifyClient::connectionChanged,
        &panel,
        [ &panel ] ( bool connected )
        {
            if ( !connected )
                panel.done ( QDialog::Rejected );
        }
    );
    panel.setup ( *writer, target, song, step, action );
    panel.exec ();
    if ( !linked || writer->state () != PlaylistWriter::State::Done )
        return;
    const auto& updated = writer->destination ().playlist;
    if ( song.uri.isEmpty () )
    {
        renamePlaylist ( updated );
        emit notice ( "已保存歌单" );
        return;
    }
    const bool removing = action == ItemAction::Remove;
    const int  last     = qMax ( 0, writer->destination ().count - 1 );
    for ( auto& location : history )
    {
        if ( location.page == Page::Playlist && location.collection.uri == updated.uri )
        {
            location.pending = true;
            location.playlist.pages.clear ();
            location.offset = qMin ( location.offset, last / 50 * 50 );
        }
    }
    if ( active == Page::Playlist && collection.uri == updated.uri )
    {
        // Refetch the affected page, retaining the filter and a neighbouring
        // match if the selected song disappeared. The last page may now be empty.
        playlist.focusPosition = panel.destination ();
        if ( removing )
        {
            playlist.focusPosition = qMin ( song.position, last );
            playlist.focusScroll   = results->verticalScrollBar ()->value ();
            if ( playlist.filtering () )
                for ( const auto& match : std::as_const ( listing.items ) )
                {
                    if ( match.position < song.position )
                        playlist.focusPosition = match.position;
                    else if ( match.position > song.position )
                    {
                        playlist.focusPosition = match.position - 1;
                        break;
                    }
                }
        }
        offset = playlist.focusPosition / 50 * 50;
        reloadList->click ();
    }
    emit notice (
        removing ? QStringLiteral ( "已从歌单移除" )
                 : QStringLiteral ( "已移到歌单第 %1 位" ).arg ( panel.destination () + 1 )
    );
}

void Library::renamePlaylist ( const SpotifyItem& target )
{
    for ( auto& item : collectionItems )
        if ( item.uri == target.uri )
            item.title = target.title;
    for ( auto* card : collectionCards )
    {
        auto* tile = static_cast<MediaTile*> ( card );
        if ( tile->item.uri != target.uri )
            continue;
        tile->item.title = target.title;
        tile->setAccessibleName ( target.title + " " + tile->item.artist );
        tile->setToolTip ( target.title + "\n" + tile->item.artist );
        tile->update ();
    }
    for ( auto& location : history )
    {
        if ( location.collection.uri == target.uri )
            location.collection.title = target.title;
        if ( location.page == Page::Playlists )
            for ( auto& item : location.listing.items )
                if ( item.uri == target.uri )
                    item.title = target.title;
    }
    auto      names = pins ();
    const int pin   = prefs.value ( "spotify/pinUris" ).toStringList ().indexOf ( target.uri );
    if ( pin >= 0 && pin < names.size () && names[ pin ] != target.title )
    {
        names[ pin ] = target.title;
        prefs.setValue ( "spotify/pinLabels", names );
        emit pinsChanged ();
    }
    if ( active == Page::Playlist && collection.uri == target.uri )
    {
        collection.title = target.title;
        updateHeader ();
    }
    else if ( active == Page::Playlists )
    {
        const int row = results->currentRow (), scroll = results->verticalScrollBar ()->value ();
        for ( auto& item : listing.items )
            if ( item.uri == target.uri )
                item.title = target.title;
        renderTracks ();
        restoreRow ( row, scroll );
    }
}

void Library::editPlaylist ( const SpotifyItem& item )
{
    if ( !linked )
    {
        play.connection ().showSpotifySettings ( this );
        return;
    }
    PlaylistDialog panel ( window () );
    auto*          writer = service->playlistWriter ( &panel );
    panel.setup ( *writer, item );
    connect (
        service,
        &SpotifyClient::connectionChanged,
        &panel,
        [ &panel ] ( bool connected )
        {
            if ( !connected )
                panel.done ( QDialog::Rejected );
        }
    );
    bool changed = false;
    connect (
        writer,
        &PlaylistWriter::written,
        &panel,
        [ this, &changed ] ( const SpotifyItem& target, bool created )
        {
            changed = true;
            if ( created )
            {
                auto updated = collectionItems;
                updated.prepend ( target );
                displayShelf ( false, updated.mid ( 0, 20 ) );
            }
            for ( auto& location : history )
            {
                if ( created && location.page == Page::Playlists )
                    location.pending = true;
                if ( location.page == Page::Playlist && location.collection.uri == target.uri )
                {
                    location.pending = true;
                    location.playlist.pages.clear ();
                }
            }
        }
    );
    const auto result = panel.exec ();
    if ( !linked )
        return;
    const auto target = writer->destination ().playlist;
    const bool same   = active == Page::Playlist && collection.uri == target.uri;
    if ( changed && active == Page::Playlists )
    {
        offset = 0;
        if ( result == QDialog::Accepted )
            listing = {};
        else
            query ( true );
    }
    if ( same && changed )
        reloadList->click ();
    else if ( result == QDialog::Accepted && !target.uri.isEmpty () )
        playItem ( target );
}

void Library::viewMenu ( const QPoint& pt )
{
    int index = results->row ( results->itemAt ( pt ) );
    if ( index < 0 || index >= listing.items.size () )
        return;
    results->setCurrentRow ( index );
    itemActions ( listing.items.at ( index ), results->viewport ()->mapToGlobal ( pt ) );
}

void Library::itemActions ( const SpotifyItem& item, const QPoint& where )
{
    QMenu menu ( window () );
    menu.setObjectName ( "libraryItemMenu" );
    const bool track     = item.uri.startsWith ( "spotify:track:" );
    const bool episode   = item.uri.startsWith ( "spotify:episode:" );
    const bool container = item.uri.startsWith ( "spotify:playlist:" ) || item.uri.startsWith ( "spotify:album:" );
    if ( item.uri.startsWith ( "spotify:artist:" ) )
    {
        menu.addAction (
            actionIcon ( "disc-3" ),
            QStringLiteral ( "查看作品" ),
            this,
            [ this, item ]
            {
                playItem ( item );
            }
        );
    }
    else if ( container )
    {
        menu.addAction (
            actionIcon ( "chevron-right" ),
            QStringLiteral ( "打开" ),
            this,
            [ this, item ]
            {
                playItem ( item );
            }
        );
        menu.addAction (
                actionIcon ( "play" ),
                QStringLiteral ( "全部播放" ),
                this,
                [ this, item ]
                {
                    playContext ( item, 0 );
                }
        )->setEnabled ( item.playable );
        if ( linked && item.uri.startsWith ( "spotify:playlist:" ) )
            menu.addAction (
                    actionIcon ( "pencil-line" ),
                    QStringLiteral ( "编辑歌单" ),
                    this,
                    [ this, item ]
                    {
                        managePlaylist ( item );
                    }
            )->setObjectName ( "menuEditPlaylist" );
    }
    else
    {
        if ( track || active == Page::Playlist || ( episode && service->soloistActive () ) )
            menu.addAction (
                    actionIcon ( "play" ),
                    QStringLiteral ( "播放" ),
                    this,
                    [ this, item ]
                    {
                        playItem ( item );
                    }
            )->setEnabled ( item.playable );
        if ( track || ( episode && !service->soloistActive () ) )
            menu.addAction (
                    actionIcon ( "list-plus" ),
                    QStringLiteral ( "加入播放队列" ),
                    this,
                    [ this, item ]
                    {
                        enqueue ( item );
                    }
            )->setEnabled ( item.playable );
        if ( linked && ( track || episode ) )
            menu.addAction (
                    actionIcon ( "folder-plus" ),
                    QStringLiteral ( "添加到歌单" ),
                    this,
                    [ this, item ]
                    {
                        editPlaylist ( item );
                    }
            )->setObjectName ( "menuAddPlaylist" );
        if ( linked && active == Page::Playlist && item.position >= 0 && ( track || episode ) )
            menu.addAction (
                    actionIcon ( "list-ordered" ),
                    QStringLiteral ( "移动曲目" ),
                    this,
                    [ this, item, list = collection ]
                    {
                        managePlaylist ( list, item );
                    }
            )->setObjectName ( "menuMoveTrack" );
        if ( linked && !item.albumUri.isEmpty () && active != Page::Album )
            menu.addAction (
                actionIcon ( "disc-3" ),
                QStringLiteral ( "查看专辑" ),
                this,
                [ this, item ]
                {
                    openAlbum ( item );
                }
            );
    }
    if ( linked && ( item.uri.startsWith ( "spotify:album:" ) || active == Page::Album || !item.albumUri.isEmpty () ) )
    {
        const auto album = active == Page::Album ? collection : recordFor ( item );
        ensureAlbumControls ();
        auto* save = menu.addAction (
            QStringLiteral ( "收藏专辑" ),
            this,
            [ this, album ]
            {
                toggleAlbum ( album );
            }
        );
        save->setObjectName ( "menuSaveAlbum" );
        auto sync = [ this, uri = album.uri, save ]
        {
            const auto action = albumAction ( uri );
            save->setText ( action.hint );
            save->setIcon ( actionIcon ( action.icon ) );
            save->setEnabled ( action.enabled && linked );
        };
        connect ( service, &SpotifyClient::albumStatesReady, &menu, sync );
        connect ( service, &SpotifyClient::albumStatesFailed, &menu, sync );
        connect ( service, &SpotifyClient::albumSaveFinished, &menu, sync );
        connect ( service, &SpotifyClient::connectionChanged, &menu, sync );
        checkAlbums ( { album } );
        sync ();
    }
    if ( linked && !item.artists.isEmpty () )
    {
        if ( item.artists.size () == 1 )
        {
            if ( item.artists.first ().uri != collection.uri )
                menu.addAction (
                    actionIcon ( "mic" ),
                    QStringLiteral ( "查看艺人" ),
                    this,
                    [ this, item, where ]
                    {
                        openArtists ( item.artists, item.artist, where );
                    }
                );
        }
        else
        {
            auto* choose = menu.addMenu ( actionIcon ( "mic" ), QStringLiteral ( "查看艺人" ) );
            for ( const auto& artist : item.artists )
                choose
                    ->addAction (
                        QString ( artist.name ).replace ( "&", "&&" ),
                        this,
                        [ this, artist, where ]
                        {
                            openArtists ( { artist }, artist.name, where );
                        }
                    )
                    ->setEnabled ( artist.uri != collection.uri );
        }
    }
    if ( item.uri.startsWith ( "spotify:playlist:" ) )
    {
        menu.addAction (
            actionIcon ( "pin" ),
            QStringLiteral ( "固定到快捷访问" ),
            this,
            [ this, item ]
            {
                auto uris = prefs.value ( "spotify/pinUris" ).toStringList (), names = pins ();
                if ( !uris.contains ( item.uri ) )
                {
                    uris.prepend ( item.uri );
                    names.prepend ( item.title );
                    prefs.setValue ( "spotify/pinUris", uris.mid ( 0, 12 ) );
                    prefs.setValue ( "spotify/pinLabels", names.mid ( 0, 12 ) );
                    emit pinsChanged ();
                }
            }
        );
    }
    else if ( track )
    {
        const bool liked = active == Page::Liked;
        if ( linked )
            menu.addAction (
                actionIcon ( "heart" ),
                liked ? QStringLiteral ( "移除点赞" ) : QStringLiteral ( "添加到已点赞的歌曲" ),
                this,
                [ this, item, liked ]
                {
                    service->saveTrack ( item.uri, !liked );
                }
            );
        menu.addAction (
            actionIcon ( "search" ),
            QStringLiteral ( "查找歌词" ),
            this,
            [ this, item ]
            {
                go ( Page::Search, item.title + " / " + item.artist, true );
            }
        );
    }
    if ( !spotify_data::spotifyLink ( item.uri ).isEmpty () )
        menu.addAction (
            actionIcon ( "external-link" ),
            QStringLiteral ( "在 Spotify 打开" ),
            this,
            [ item ]
            {
                openSpotifyLink ( item.uri );
            }
        );
    menu.addAction (
        actionIcon ( "copy" ),
        QStringLiteral ( "复制 Spotify URI" ),
        this,
        [ item ]
        {
            QApplication::clipboard ()->setText ( item.uri );
        }
    );
    if ( linked && active == Page::Playlist && item.position >= 0 && track )
    {
        menu.addSeparator ();
        menu.addAction (
                actionIcon ( "minus" ),
                QStringLiteral ( "从歌单移除…\tDelete" ),
                this,
                [ this, item, list = collection ]
                {
                    managePlaylist ( list, item, 0, ItemAction::Remove );
                }
        )->setObjectName ( "menuRemoveTrack" );
    }
    menu.exec ( where );
}
} // namespace Lyrics
