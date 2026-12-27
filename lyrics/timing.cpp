#include "window.h"

#include <algorithm>
#include <functional>
#include <QAbstractListModel>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace Lyrics
{
namespace
{
constexpr int cueHeight = 39;

// Keep only row numbers for non-empty cues. Do not format thousands of timestamps on opening.
class Cues final : public QAbstractListModel
{
public:
    explicit Cues ( const Document& doc, QObject* parent )
        : QAbstractListModel ( parent )
        , lines ( doc.lines )
    {
        if ( doc.timed )
            for ( int i = 0; i < lines.size (); ++i )
                if ( !lines.at ( i ).text.trimmed ().isEmpty () )
                    rows << i;
    }
    int rowCount ( const QModelIndex& parent = {} ) const override
    {
        return parent.isValid () ? 0 : int ( rows.size () );
    }
    QModelIndex nearLine ( int line ) const
    {
        const auto it = std::lower_bound ( rows.cbegin (), rows.cend (), line );
        return index ( qMin ( rowCount () - 1, int ( it - rows.cbegin () ) ) );
    }
    QVariant data ( const QModelIndex& index, int role ) const override
    {
        if ( !index.isValid () )
            return {};
        const int   line = rows.at ( index.row () );
        const auto& cue  = lines.at ( line );
        if ( role == Qt::UserRole )
            return cue.start;
        if ( role == Qt::UserRole + 1 )
            return line;
        if ( role == Qt::DisplayRole )
            return cue.text.simplified ();
        if ( role == Qt::ToolTipRole || role == Qt::AccessibleTextRole )
            return stamp ( cue.start ) + "   " + cue.text;
        return {};
    }

private:
    const QList<Line> lines;
    QList<int>        rows;
};

// Space belongs to the selected cue. Handle the key-down here even if the
// platform has not yet switched its shortcut context to the modal window.
class CueList final : public QListView
{
public:
    std::function<void ()> align;

protected:
    void keyPressEvent ( QKeyEvent* event ) override
    {
        if ( align && event->key () == Qt::Key_Space && event->modifiers () == Qt::NoModifier )
        {
            event->accept ();
            if ( !event->isAutoRepeat () )
                align ();
            return;
        }
        QListView::keyPressEvent ( event );
    }
};

class CueDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    int   current = -1;
    QSize sizeHint ( const QStyleOptionViewItem&, const QModelIndex& ) const override
    {
        return { 160, cueHeight };
    }
    void paint ( QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index ) const override
    {
        p->save ();
        p->setRenderHint ( QPainter::Antialiasing );
        const bool selected = option.state & QStyle::State_Selected;
        const bool playing  = index.data ( Qt::UserRole + 1 ).toInt () == current;
        const auto area     = option.rect.adjusted ( 2, 1, -2, -1 );
        if ( selected || ( option.state & QStyle::State_MouseOver ) )
        {
            p->setPen ( Qt::NoPen );
            p->setBrush ( QColor ( selected ? "#204a38" : "#252b2c" ) );
            p->drawRoundedRect ( area, 9, 9 );
        }
        const auto mint = QColor ( "#86efb6" );
        if ( playing )
            drawGlyph ( *p, "audio-lines", QRectF ( area.left () + 9, area.center ().y () - 8, 16, 16 ), mint );
        p->setPen ( selected || playing ? mint : white ( .58 ) );
        p->setFont ( textFont ( 12, QFont::Medium ) );
        p->drawText (
            area.adjusted ( 30, 0, -10, 0 ),
            Qt::AlignVCenter,
            stamp ( index.data ( Qt::UserRole ).toLongLong () )
        );
        p->setFont ( textFont ( 15, selected ? QFont::DemiBold : QFont::Normal ) );
        p->setPen ( selected ? white () : playing ? mint : white ( .84 ) );
        const auto textArea = area.adjusted ( 107, 0, -10, 0 );
        p->drawText (
            textArea,
            Qt::AlignVCenter,
            p->fontMetrics ().elidedText ( index.data ().toString (), Qt::ElideRight, textArea.width () )
        );
        p->restore ();
    }
};
} // namespace

void Window::showTiming ( int selected )
{
    const auto   id         = play.identity ();
    const int    previous   = play.offset ();
    const qint64 fileOffset = play.document ().offset;
    QDialog      dialog ( this );
    dialog.setObjectName ( "timingDialog" );
    dialog.setWindowTitle ( QStringLiteral ( "校准歌词时间" ) );
    auto*      cues       = new Cues ( play.document (), &dialog );
    const bool timed      = cues->rowCount () > 0;
    const auto screenSize = screen ()->availableGeometry ().size ();
    const int  widthHint  = qBound ( 354, qMin ( width (), screenSize.width () - 20 ), 478 );
    const int  heightHint = qMin ( screenSize.height () - 56, 224 + cues->rowCount () * cueHeight );
    dialog.resize ( widthHint, timed ? qBound ( 334, heightHint, 460 ) : 226 );
    dialog.setStyleSheet ( R"(
        QDialog { background:#17191c; }
        QLabel { background:transparent;color:#ecf1ed; }
        QLabel#clock { color:#86efb6; }
        QLabel#guide { color:#b7c8c0; }
        QListView { outline:0; border:1px solid #333a39; border-radius:12px; background:#101314; padding:4px; }
        QListView:focus { border-color:#477962; }
        QSpinBox { background:#252a2c; border-color:#3e4645; border-radius:10px; padding:6px 4px; }
        QSpinBox:focus { border-color:#86efb6; }
        QPushButton { background:#2b3032; color:#f6faf8; border:1px solid transparent;
            border-radius:17px; padding:0 11px; font-size:13px; font-weight:600; }
        QPushButton:hover { background:#3c4547; }
        QPushButton:pressed { background:#22272a; }
        QPushButton#syncCue { background:#224b39; color:#9affc0; }
        QPushButton#syncCue:hover { background:#2e604a; }
        QPushButton#syncCue:pressed { background:#163629; }
        QPushButton#applyTiming { background:#3be17e; color:#092114; padding:0 18px; }
        QPushButton#applyTiming:hover { background:#68ee9e; }
        QPushButton:focus { border-color:#edfff6; }
    )" );
    auto* layout = new QVBoxLayout ( &dialog );
    layout->setContentsMargins ( 17, 15, 17, 16 );
    layout->setSpacing ( 11 );
    auto row = [ & ]
    {
        auto* bar = new QHBoxLayout;
        bar->setSpacing ( 7 );
        layout->addLayout ( bar );
        return bar;
    };
    auto button = [] ( QHBoxLayout* bar, const char* name, const QString& title )
    {
        auto* b = new QPushButton ( title );
        b->setObjectName ( name );
        b->setFixedHeight ( 35 );
        b->setAutoDefault ( false );
        bar->addWidget ( b );
        return b;
    };

    auto* header = row ();
    auto* title  = new QLabel;
    title->setFont ( textFont ( 19, QFont::Bold ) );
    title->setTextFormat ( Qt::PlainText );
    title->setToolTip ( play.title () );
    title->setText ( title->fontMetrics ().elidedText ( play.title (), Qt::ElideRight, widthHint - 175 ) );
    header->addWidget ( title, 1 );
    auto* clock = new QLabel;
    clock->setObjectName ( "clock" );
    clock->setFont ( textFont ( 13, QFont::DemiBold ) );
    header->addWidget ( clock );

    auto* list = new CueList;
    list->setObjectName ( "syncCues" );
    list->setAccessibleName ( QStringLiteral ( "选择校准歌词，听到开头时按空格" ) );
    list->setUniformItemSizes ( true );
    list->setVerticalScrollMode ( QAbstractItemView::ScrollPerPixel );
    list->setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
    list->setModel ( cues );
    auto* paint = new CueDelegate ( list );
    list->setItemDelegate ( paint );
    layout->addWidget ( list, 1 );
    list->setVisible ( timed );

    auto* instructions = row ();
    auto* guide        = new QLabel;
    guide->setObjectName ( "guide" );
    guide->setWordWrap ( true );
    guide->setFont ( textFont ( 13 ) );
    instructions->addWidget ( guide, 1 );
    auto* sync = button ( instructions, "syncCue", QStringLiteral ( "对齐这句" ) );
    sync->setVisible ( timed );
    sync->setToolTip ( QStringLiteral ( "将选中行的起点对齐到此刻的播放位置    空格" ) );

    auto* controls = row ();
    auto* minus    = button ( controls, "later", QStringLiteral ( "延后 0.1 秒" ) );
    auto* box      = new QSpinBox;
    box->setObjectName ( "trackOffset" );
    box->setAccessibleName ( QStringLiteral ( "整首歌词校正毫秒数，正数提前" ) );
    box->setRange ( -60000, 60000 );
    box->setSingleStep ( 100 );
    box->setSuffix ( " ms" );
    box->setButtonSymbols ( QAbstractSpinBox::NoButtons );
    box->setAlignment ( Qt::AlignCenter );
    box->setValue ( previous );
    box->setFixedHeight ( 35 );
    controls->addWidget ( box, 1 );
    auto* plus = button ( controls, "earlier", QStringLiteral ( "提前 0.1 秒" ) );

    auto* bottom = row ();
    auto* reset  = button ( bottom, "zeroTiming", QStringLiteral ( "归零" ) );
    bottom->addStretch ();
    auto* cancel = button ( bottom, "cancelTiming", QStringLiteral ( "取消" ) );
    auto* save   = button ( bottom, "applyTiming", QStringLiteral ( "应用" ) );
    cancel->setIcon ( dialogIcon ( "x", QColor ( "#f6faf8" ) ) );
    save->setIcon ( dialogIcon ( "check", QColor ( "#092114" ) ) );
    save->setDefault ( true );
    connect ( save, &QPushButton::clicked, &dialog, &QDialog::accept );
    connect ( cancel, &QPushButton::clicked, &dialog, &QDialog::reject );
    connect ( minus, &QPushButton::clicked, box, &QSpinBox::stepDown );
    connect ( plus, &QPushButton::clicked, box, &QSpinBox::stepUp );
    connect (
        reset,
        &QPushButton::clicked,
        box,
        [ box ]
        {
            box->setValue ( 0 );
        }
    );
    auto hint = [ guide, timed ]
    {
        guide->setText (
            timed ? QStringLiteral ( "选中一句，听到开头时按空格。" )
                  : QStringLiteral ( "正值提前，负值延后。导入带时间的歌词即可按句校准。" )
        );
    };
    hint ();
    connect (
        box,
        &QSpinBox::valueChanged,
        &dialog,
        [ this, id, hint ] ( int ms )
        {
            if ( play.identity () == id )
                play.previewOffset ( ms );
            hint ();
        }
    );

    auto updateClock = [ =, this ]
    {
        const auto at     = play.position ();
        const auto prefix = play.playing () ? QStringLiteral ( "播放中  " ) : QStringLiteral ( "已暂停  " );
        clock->setText ( prefix + stamp ( at ).chopped ( 2 ) );
        const int current = play.currentLine ();
        if ( current != paint->current )
        {
            paint->current = current;
            list->viewport ()->update ();
        }
    };
    QTimer timer;
    connect ( &timer, &QTimer::timeout, &dialog, updateClock );
    auto updateState = [ & ]
    {
        if ( play.playing () )
            timer.start ( 100 );
        else
            timer.stop ();
        updateClock ();
    };
    updateState ();
    connect ( &play, &Playback::changed, &dialog, updateState );
    connect ( &play, &Playback::positionReset, &dialog, updateClock );
    connect ( &play, &Playback::trackChanged, &dialog, &QDialog::reject );
    connect ( &play, &Playback::lyricsChanged, &dialog, &QDialog::reject );
    if ( timed )
    {
        const auto cue = cues->nearLine ( selected >= 0 ? selected : play.currentLine () + int ( play.playing () ) );
        list->setCurrentIndex ( cue );
        list->setFocus ();
        QTimer::singleShot (
            0,
            list,
            [ list ]
            {
                list->scrollTo ( list->currentIndex (), QAbstractItemView::PositionAtCenter );
            }
        );
        connect ( list->selectionModel (), &QItemSelectionModel::currentChanged, &dialog, hint );
        list->align = [ =, this ]
        {
            // Sample the uncorrected playback clock on key-down, before any UI refresh.
            const auto at  = play.position ();
            const auto cue = list->currentIndex ();
            if ( !cue.isValid () || play.identity () != id )
                return;
            const auto shift = cue.data ( Qt::UserRole ).toLongLong () - fileOffset - at;
            if ( shift < box->minimum () || shift > box->maximum () )
            {
                guide->setText ( QStringLiteral ( "相差超过 60 秒，请换一句。" ) );
                return;
            }
            box->setValue ( int ( shift ) );
            guide->setText ( QStringLiteral ( "已对齐到 %1，可继续微调。" ).arg ( stamp ( at ) ) );
        };
        connect ( sync, &QPushButton::pressed, &dialog, list->align );
    }
    const int result = dialog.exec ();
    if ( play.identity () != id )
        return;
    if ( result == QDialog::Accepted )
    {
        play.setOffset ( box->value () );
        noticeOffset ();
    }
    else
        play.previewOffset ( previous );
}
} // namespace Lyrics
