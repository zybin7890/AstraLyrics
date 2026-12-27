#include "playlistdialog.h"

#include "surface.h"

#include <QButtonGroup>
#include <QGuiApplication>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
// clang-format off
#include <windows.h>
#include <dwmapi.h>
// clang-format on
#endif

namespace Lyrics
{
namespace
{
using State      = PlaylistWriter::State;
using ItemAction = PlaylistWriter::ItemAction;
class DestinationRow final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint ( const QStyleOptionViewItem&, const QModelIndex& ) const override
    {
        return { 160, 55 };
    }
    void paint ( QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index ) const override
    {
        p->save ();
        p->setRenderHint ( QPainter::Antialiasing );
        const bool selected = option.state & QStyle::State_Selected;
        const auto area     = option.rect.adjusted ( 1, 2, -1, -2 );
        p->setPen ( Qt::NoPen );
        p->setBrush ( QColor (
            selected                                 ? "#1e4034"
            : option.state & QStyle::State_MouseOver ? "#303438"
                                                     : "#212427"
        ) );
        p->drawRoundedRect ( area, 10, 10 );
        const auto green = QColor ( "#79edb5" );
        drawGlyph (
            *p,
            index.data ( Qt::UserRole + 1 ).toString (),
            QRectF ( area.left () + 13, area.center ().y () - 10, 20, 20 ),
            selected ? green : white ( .68 )
        );
        if ( selected )
            drawGlyph ( *p, "circle-check", QRectF ( area.right () - 34, area.center ().y () - 10, 20, 20 ), green );
        const int x = area.left () + 46, w = area.width () - 87;
        p->setFont ( textFont ( 15, QFont::DemiBold ) );
        p->setPen ( white ( .98 ) );
        p->drawText (
            QRect ( x, area.top () + 5, w, 21 ),
            Qt::AlignVCenter,
            p->fontMetrics ().elidedText ( index.data ().toString (), Qt::ElideRight, w )
        );
        p->setFont ( textFont ( 12 ) );
        p->setPen ( selected ? green : white ( .65 ) );
        p->drawText (
            QRect ( x, area.top () + 27, w, 18 ),
            Qt::AlignVCenter,
            index.data ( Qt::UserRole + 2 ).toString ()
        );
        p->restore ();
    }
};
void configure ( QDialog* panel )
{
    const auto space  = panel->screen ()->availableGeometry ().size ();
    auto*      parent = panel->parentWidget ();
    const int  width  = qBound ( 354, qMin ( parent ? parent->window ()->width () : 484, space.width () - 20 ), 484 );
    panel->resize ( width, 340 );
    panel->setMinimumWidth ( 352 );
    panel->setStyleSheet (
        "QDialog{background:#17191c;color:#f8faf9;}"
        "QLabel{background:transparent;color:#ecf1ed;}"
        "QLineEdit{background:#25282b;border:1px solid #40474a;border-radius:11px;color:#fff;"
        "selection-color:#fff;selection-background-color:#27724f;padding:0 11px;}"
        "QPlainTextEdit{background:#25282b;border:1px solid #40474a;border-radius:11px;color:#fff;"
        "selection-color:#fff;selection-background-color:#27724f;padding:5px 7px;}"
        "QLineEdit:focus,QPlainTextEdit:focus{border-color:#62e799;}"
        "QPushButton{background:#2b2f32;color:#f6faf8;outline:0;border:1px solid transparent;"
        "border-radius:18px;padding:0 13px;font-size:13px;font-weight:600;}"
        "QPushButton:hover{background:#394042;}QPushButton:checked{background:#244a39;color:#a2ffd2;border-color:#"
        "397b5a;}"
        "QPushButton#playlistSubmit{background:#3be17e;color:#092114;padding:0 19px;}"
        "QPushButton#playlistSubmit:hover{background:#68ee9e;}"
        "QPushButton:disabled,QPushButton#playlistSubmit:disabled{color:#929b98;background:#2b302f;}"
        "QPushButton:focus,QPushButton#playlistSubmit:focus{border-color:white;}"
        "QListWidget{background:transparent;border:1px solid transparent;outline:0;border-radius:11px;}"
        "QListWidget:focus{border-color:#599b7f;}"
    );
#ifdef Q_OS_WIN
    if ( QGuiApplication::platformName () == "windows" )
    {
        auto hwnd = reinterpret_cast<HWND> ( panel->winId () );
        int  dark = 1, round = 2;
        DwmSetWindowAttribute ( hwnd, 20, &dark, sizeof ( dark ) );
        DwmSetWindowAttribute ( hwnd, 33, &round, sizeof ( round ) );
    }
#endif
}
QPushButton* button ( QWidget* parent, const QString& id, const QString& text, const QString& icon = {} )
{
    auto* b = new QPushButton ( text, parent );
    b->setObjectName ( id );
    if ( !icon.isEmpty () )
        b->setIcon ( actionIcon ( icon ) );
    b->setAutoDefault ( false );
    b->setFixedHeight ( 37 );
    b->setCursor ( Qt::PointingHandCursor );
    return b;
}
void footerAction ( QPushButton* b, const QString& text, const QString& glyph, const char* ink )
{
    // Editing the title or filter also calls updateActions on every keystroke.
    if ( b->text () == text && !b->icon ().isNull () )
        return;
    b->setText ( text );
    b->setIconSize ( QSize ( 18, 18 ) );
    b->setIcon ( dialogIcon ( glyph, QColor ( ink ) ) );
}
QLineEdit* field ( QWidget* parent, const QString& id, const QString& prompt )
{
    auto* f = new QLineEdit ( parent );
    f->setObjectName ( id );
    f->setFixedHeight ( 39 );
    f->setAccessibleName ( prompt );
    f->setPlaceholderText ( prompt );
    f->setClearButtonEnabled ( true );
    return f;
}
} // namespace

void PlaylistDialog::setup ( PlaylistWriter& session, const SpotifyItem& song )
{
    writer = &session;
    item   = song;
    setObjectName ( "playlistDialog" );
    setWindowTitle ( "Spotify 歌单" );
    configure ( this );
    const auto space  = screen ()->availableGeometry ().size ();
    const int  width  = this->width ();
    auto*      root   = new QVBoxLayout ( this );
    const int  margin = space.height () < 440 ? 10 : 14;
    root->setContentsMargins ( 17, margin, 17, margin );
    root->setSpacing ( space.height () < 440 ? 6 : 9 );
    auto* title = new QHBoxLayout;
    heading     = new QLabel;
    heading->setFont ( textFont ( 22, QFont::Bold ) );
    title->addWidget ( heading, 1 );
    switchPage = button ( this, "playlistMode", "新建歌单", "plus" );
    title->addWidget ( switchPage );
    root->addLayout ( title );
    if ( !item.uri.isEmpty () )
    {
        auto* subject = new QLabel;
        subject->setTextFormat ( Qt::PlainText );
        subject->setFont ( textFont ( 13, QFont::Medium ) );
        const auto caption = item.title + ( item.artist.isEmpty () ? QString () : "   ·   " + item.artist );
        subject->setText ( subject->fontMetrics ().elidedText ( caption, Qt::ElideRight, width - 42 ) );
        subject->setToolTip ( caption );
        subject->setStyleSheet ( "color:#adbcb8;" );
        subject->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Preferred );
        root->addWidget ( subject );
    }
    pages = new QStackedWidget;
    root->addWidget ( pages, 1 );
    auto* picker = new QWidget;
    pages->addWidget ( picker );
    auto* column = new QVBoxLayout ( picker );
    column->setContentsMargins ( 0, 0, 0, 0 );
    column->setSpacing ( 6 );
    auto* tools = new QHBoxLayout;
    search      = field ( this, "playlistFilter", "筛选已加载的歌单" );
    enableSearchClear ( search );
    search->addAction ( actionIcon ( "search" ), QLineEdit::LeadingPosition );
    tools->addWidget ( search, 1 );
    load = button ( this, "playlistMore", "加载更多" );
    tools->addWidget ( load );
    column->addLayout ( tools );
    targets = new QListWidget;
    targets->setObjectName ( "playlistTargets" );
    targets->setAccessibleName ( "可编辑的歌单" );
    targets->setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
    targets->setVerticalScrollMode ( QAbstractItemView::ScrollPerPixel );
    targets->setMinimumHeight ( 60 );
    targets->setUniformItemSizes ( true );
    targets->setMouseTracking ( true );
    targets->setItemDelegate ( new DestinationRow ( targets ) );
    column->addWidget ( targets, 1 );
    empty = new QLabel;
    empty->setWordWrap ( true );
    empty->setAlignment ( Qt::AlignCenter );
    empty->setStyleSheet ( "color:#b2c4bd;background:#1d2224;border-radius:12px;padding:10px;" );
    column->addWidget ( empty, 1 );
    auto* form = new QWidget;
    pages->addWidget ( form );
    auto* details = new QVBoxLayout ( form );
    details->setContentsMargins ( 0, 0, 0, 0 );
    details->setSpacing ( 10 );
    name = field ( this, "playlistName", "歌单名称" );
    name->setMaxLength ( 100 );
    description = field ( this, "playlistDescription", "简介（选填）" );
    description->setMaxLength ( 300 );
    details->addWidget ( name );
    details->addWidget ( description );
    auto* visibility = new QButtonGroup ( this );
    auto* privacy    = new QHBoxLayout;
    auto* secret     = button ( this, "playlistPrivate", "私密", "lock" );
    publish          = button ( this, "playlistPublic", "公开", "radio-tower" );
    for ( auto* choice : { secret, publish } )
    {
        choice->setCheckable ( true );
        visibility->addButton ( choice );
        privacy->addWidget ( choice );
    }
    secret->setChecked ( true );
    details->addLayout ( privacy );
    details->addStretch ();
    feedback = new QLabel;
    feedback->setObjectName ( "playlistFeedback" );
    feedback->setTextFormat ( Qt::PlainText );
    feedback->setFont ( textFont ( 13 ) );
    feedback->setWordWrap ( true );
    feedback->setMinimumHeight ( 36 );
    root->addWidget ( feedback );
    auto* footer = new QHBoxLayout;
    footer->addStretch ();
    closeButton = button ( this, "playlistCancel", "取消" );
    submit      = button ( this, "playlistSubmit", "添加" );
    footer->addWidget ( closeButton );
    footer->addWidget ( submit );
    root->addLayout ( footer );
    connect (
        switchPage,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            present ( !creating () );
        }
    );
    connect ( load, &QPushButton::clicked, writer, &PlaylistWriter::loadMore );
    connect ( search, &QLineEdit::textChanged, this, &PlaylistDialog::filter );
    connect (
        search,
        &QLineEdit::returnPressed,
        this,
        [ this ]
        {
            if ( targets->isVisible () )
            {
                if ( targets->currentRow () < 0 )
                    targets->setCurrentRow ( 0 );
                targets->setFocus ( Qt::TabFocusReason );
            }
        }
    );
    connect (
        targets,
        &QListWidget::currentRowChanged,
        this,
        [ this ]
        {
            updateActions ();
        }
    );
    connect (
        targets,
        &QListWidget::itemActivated,
        this,
        [ this ]
        {
            submit->setFocus ( Qt::TabFocusReason );
        }
    );
    connect (
        name,
        &QLineEdit::textChanged,
        this,
        [ this ]
        {
            updateActions ();
        }
    );
    connect (
        publish,
        &QPushButton::toggled,
        this,
        [ this ]
        {
            updateActions ();
        }
    );
    connect (
        name,
        &QLineEdit::returnPressed,
        this,
        [ this ]
        {
            description->setFocus ( Qt::TabFocusReason );
        }
    );
    connect (
        description,
        &QLineEdit::returnPressed,
        this,
        [ this ]
        {
            submit->setFocus ( Qt::TabFocusReason );
        }
    );
    connect ( submit, &QPushButton::clicked, this, &PlaylistDialog::confirm );
    connect ( closeButton, &QPushButton::clicked, this, &PlaylistDialog::reject );
    auto* shortcut = new QShortcut ( QKeySequence ( "Ctrl+Return" ), this );
    connect ( shortcut, &QShortcut::activated, submit, &QPushButton::click );
    connect ( writer, &PlaylistWriter::changed, this, &PlaylistDialog::render );
    present ( item.uri.isEmpty () );
    if ( !creating () )
        writer->loadMore ();
}

bool PlaylistDialog::creating () const
{
    return pages->currentIndex () == 1;
}
QString PlaylistDialog::selected () const
{
    const auto* row = targets->currentItem ();
    return row ? row->data ( Qt::UserRole ).toString () : QString ();
}
void PlaylistDialog::present ( bool create )
{
    pages->setCurrentIndex ( create ? 1 : 0 );
    const int preferred = create ? ( item.uri.isEmpty () ? 302 : 336 ) : 464;
    resize ( width (), qBound ( 302, screen ()->availableGeometry ().height () - 54, preferred ) );
    heading->setText ( create ? "新建歌单" : "添加到歌单" );
    switchPage->setVisible ( !item.uri.isEmpty () && !writer->created () );
    switchPage->setText ( create ? "返回列表" : "新建歌单" );
    switchPage->setIcon ( actionIcon ( create ? "arrow-left" : "plus" ) );
    if ( create )
        name->setFocus ( Qt::OtherFocusReason );
    else
    {
        filter ();
        search->setFocus ( Qt::OtherFocusReason );
    }
    updateActions ();
}
void PlaylistDialog::filter ()
{
    const auto           previous = selected ();
    const auto           pattern  = search->text ().trimmed ();
    const QSignalBlocker block ( targets );
    targets->clear ();
    for ( const auto& dest : writer->targets () )
    {
        if ( !dest.playlist.title.contains ( pattern, Qt::CaseInsensitive ) )
            continue;
        auto* row = new QListWidgetItem ( dest.playlist.title, targets );
        row->setData ( Qt::UserRole, dest.playlist.uri );
        row->setData ( Qt::UserRole + 1, dest.shared ? "list-music" : dest.published ? "radio-tower" : "lock" );
        QString info = dest.shared ? "协作歌单" : dest.published ? "公开" : "私密";
        if ( dest.count >= 0 )
            info += QStringLiteral ( "  ·  %1 项" ).arg ( dest.count );
        row->setData ( Qt::UserRole + 2, info );
        row->setData ( Qt::AccessibleDescriptionRole, info );
        row->setToolTip ( dest.playlist.title );
        if ( dest.playlist.uri == previous )
            targets->setCurrentItem ( row );
    }
    empty->setVisible ( !targets->count () );
    targets->setVisible ( targets->count () );
    empty->setText (
        writer->state () == State::Loading ? "正在读取歌单…"
        : !pattern.isEmpty ()              ? "没有匹配的歌单"
        : writer->hasMore ()               ? "可以继续加载，或直接新建歌单"
                                           : "还没有可编辑的歌单，点右上角新建"
    );
    load->setVisible ( writer->hasMore () );
    load->setText ( writer->state () == State::Failed ? "重试" : "加载更多" );
    updateActions ();
}
void PlaylistDialog::render ()
{
    if ( !creating ()
         && ( writer->state () == State::Loading || writer->state () == State::Ready
              || writer->state () == State::Failed ) )
        filter ();
    updateActions ( true );
    if ( writer->state () == State::Ready && !creating () )
        search->setFocus ( Qt::OtherFocusReason );
}
void PlaylistDialog::updateActions ( bool showMessage )
{
    const auto stage     = writer->state ();
    const bool done      = stage == State::Done || ( writer->created () && stage == State::Duplicate );
    const bool uncertain = stage == State::Uncertain;
    const bool editable  = writer->editable ();
    const bool retry     = writer->created () && !done && !uncertain;
    if ( retry )
    {
        heading->setText ( "歌单已创建" );
        switchPage->hide ();
    }
    pages->setEnabled ( editable && !retry );
    switchPage->setEnabled ( editable && !retry );
    closeButton->setEnabled ( stage != State::Sending );
    const bool finish = done || uncertain || retry;
    footerAction ( closeButton, finish ? "完成" : "取消", finish ? "check" : "x", "#f6faf8" );
    const auto uri       = selected ();
    bool       published = publish->isChecked ();
    if ( !creating () )
        for ( const auto& entry : writer->targets () )
            if ( entry.playlist.uri == uri )
                published = entry.published;
    const bool duplicate = stage == State::Duplicate && uri == writer->destination ().playlist.uri && !creating ();
    const bool allowed   = creating () ? !name->text ().trimmed ().isEmpty () : !uri.isEmpty ();
    const bool request   = writer->needsGrant ( published );
    submit->setEnabled ( done || ( editable && allowed && !duplicate ) );
    submit->setVisible ( !uncertain );
    footerAction (
        submit,
        done                          ? "查看歌单"
        : stage == State::Sending     ? "正在提交…"
        : stage == State::Authorizing ? "等待授权…"
        : stage == State::Checking    ? "正在查重…"
        : retry                       ? "重试添加"
        : creating ()                 ? ( item.uri.isEmpty () ? "创建歌单" : "创建并添加" )
                                      : "添加到歌单",
        done    ? "folder-open"
        : retry ? "refresh-cw"
                : "check",
        "#092114"
    );
    submit->setToolTip ( done ? "打开歌单" : QStringLiteral ( "确认    Ctrl+Enter" ) );
    if ( done || uncertain )
    {
        switchPage->hide ();
        pages->hide ();
        heading->setText (
            uncertain                   ? "请核对歌单"
            : stage == State::Duplicate ? "曲目已在歌单中"
                                        : writer->message ()
        );
        const auto playlist = writer->destination ().playlist.title;
        feedback->setText (
            uncertain ? writer->message ()
                      : feedback->fontMetrics ().elidedText ( playlist, Qt::ElideRight, width () - 70 )
        );
        feedback->setToolTip ( playlist );
        feedback->setStyleSheet (
            uncertain ? "color:#ffc9af;background:#3a2a27;border-radius:11px;padding:13px;"
                      : "color:#a0fbc5;background:#203e32;border-radius:11px;padding:13px;"
        );
        layout ()->activate ();
        resize ( width (), item.uri.isEmpty () ? 166 : 188 );
        closeButton->setFocus ( Qt::OtherFocusReason );
        return;
    }
    QString hint;
    if ( !creating () && uri.isEmpty () )
        hint = "请选择你的歌单或可协作的歌单。";
    else if ( published )
        hint = "任何人都能通过链接查看。";
    else
        hint = "仅你和受邀者可见。";
    if ( allowed && request && !duplicate )
        hint += published ? "需在浏览器授权管理公开歌单。" : "需在浏览器授权管理私密歌单。";
    if ( duplicate || ( showMessage && !writer->message ().isEmpty () ) )
        hint = writer->message ();
    feedback->setText ( hint );
    feedback->setStyleSheet (
        uncertain || ( showMessage && stage == State::Failed ) ? "color:#ffbaa6;"
        : done || duplicate                                    ? "color:#84ebba;"
                                                               : "color:#adc3b9;"
    );
}
void PlaylistDialog::confirm ()
{
    if ( writer->state () == State::Done || ( writer->created () && writer->state () == State::Duplicate ) )
    {
        accept ();
        return;
    }
    if ( writer->created () )
    {
        writer->add ( writer->destination ().playlist.uri, item.uri );
        return;
    }
    if ( creating () )
        writer->create ( name->text (), description->text (), publish->isChecked (), item.uri );
    else
        writer->add ( selected (), item.uri );
}
void PlaylistDialog::reject ()
{
    if ( !writer || writer->state () != State::Sending )
        QDialog::reject ();
}

void PlaylistEditor::setup (
    PlaylistWriter&    session,
    const SpotifyItem& playlist,
    const SpotifyItem& song,
    int                shift,
    ItemAction         change
)
{
    writer              = &session;
    list                = playlist;
    item                = song;
    step                = shift;
    operation           = change;
    const bool removing = operation == ItemAction::Remove;
    setObjectName ( "playlistEditor" );
    setWindowTitle ( removing ? "从歌单移除" : !song.uri.isEmpty () ? "移动曲目" : "编辑歌单" );
    configure ( this );
    auto*      root        = new QVBoxLayout ( this );
    const bool shortScreen = screen ()->availableGeometry ().height () < 450;
    const int  margin      = shortScreen ? 10 : 15;
    root->setContentsMargins ( 18, margin, 18, margin );
    root->setSpacing ( shortScreen ? 6 : 10 );
    auto* title   = new QHBoxLayout;
    auto* heading = new QLabel ( windowTitle () );
    heading->setFont ( textFont ( 22, QFont::Bold ) );
    title->addWidget ( heading );
    title->addStretch ();
    auto* badge = new QLabel ( "Spotify" );
    badge->setStyleSheet ( "color:#8eebbc;font-weight:600;background:#1f382d;padding:5px 10px;border-radius:10px;" );
    title->addWidget ( badge );
    root->addLayout ( title );
    subject = new QLabel;
    subject->setObjectName ( "playlistSubject" );
    subject->setTextFormat ( Qt::PlainText );
    subject->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Preferred );
    subject->setStyleSheet ( "color:#b4c3bd;" );
    subject->setText ( subject->fontMetrics ().elidedText ( list.title, Qt::ElideRight, width () - 44 ) );
    subject->setToolTip ( list.title );
    root->addWidget ( subject );
    form         = new QWidget;
    auto* fields = new QVBoxLayout ( form );
    fields->setContentsMargins ( 0, 0, 0, 0 );
    fields->setSpacing ( 8 );
    root->addWidget ( form );
    if ( song.uri.isEmpty () )
    {
        name = field ( form, "playlistName", "歌单名称" );
        fields->addWidget ( name );
        auto* line = new QHBoxLayout;
        line->addWidget ( new QLabel ( "简介" ) );
        line->addStretch ();
        counter = new QLabel;
        counter->setFont ( textFont ( 12 ) );
        line->addWidget ( counter );
        fields->addLayout ( line );
        description = new QPlainTextEdit;
        description->setObjectName ( "playlistDescription" );
        description->setAccessibleName ( "歌单简介" );
        description->setPlaceholderText ( "写下这份歌单的故事（选填）" );
        description->setTabChangesFocus ( true );
        description->setFixedHeight ( shortScreen ? 58 : 76 );
        fields->addWidget ( description );
        auto* group   = new QButtonGroup ( this );
        auto* privacy = new QHBoxLayout;
        secret        = button ( form, "playlistPrivate", "私密", "lock" );
        publish       = button ( form, "playlistPublic", "公开", "radio-tower" );
        for ( auto* choice : { secret, publish } )
        {
            choice->setCheckable ( true );
            group->addButton ( choice );
            privacy->addWidget ( choice );
        }
        fields->addLayout ( privacy );
        connect ( name, &QLineEdit::textChanged, this, &PlaylistEditor::updateActions );
        connect ( description, &QPlainTextEdit::textChanged, this, &PlaylistEditor::updateActions );
        connect ( publish, &QPushButton::toggled, this, &PlaylistEditor::updateActions );
        connect (
            name,
            &QLineEdit::returnPressed,
            this,
            [ this ]
            {
                description->setFocus ( Qt::TabFocusReason );
            }
        );
    }
    else
    {
        auto* card = new QWidget;
        card->setObjectName ( "movingItem" );
        card->setStyleSheet ( "QWidget#movingItem{background:#202f2b;border-radius:13px;}" );
        auto* row = new QHBoxLayout ( card );
        row->setContentsMargins ( 13, 10, 13, 10 );
        row->setSpacing ( 11 );
        auto* icon = new QLabel;
        icon->setPixmap ( actionIcon ( "list-ordered" ).pixmap ( { 23, 23 }, devicePixelRatioF () ) );
        row->addWidget ( icon );
        auto* caption = new QVBoxLayout;
        caption->setSpacing ( 2 );
        for ( const auto& text : { song.title, song.artist } )
        {
            if ( text.isEmpty () )
                continue;
            auto* label = new QLabel;
            label->setTextFormat ( Qt::PlainText );
            label->setSizePolicy ( QSizePolicy::Ignored, QSizePolicy::Preferred );
            label->setFont ( caption->count () ? textFont ( 13 ) : textFont ( 16, QFont::DemiBold ) );
            if ( caption->count () )
                label->setStyleSheet ( "color:#a8c8bc;" );
            label->setText ( label->fontMetrics ().elidedText ( text, Qt::ElideRight, width () - 102 ) );
            label->setToolTip ( text );
            caption->addWidget ( label );
        }
        row->addLayout ( caption, 1 );
        fields->addWidget ( card );
    }
    if ( !song.uri.isEmpty () && !removing )
    {
        auto* line = new QHBoxLayout;
        line->addWidget ( new QLabel ( "移动到" ) );
        line->addStretch ();
        origin = new QLabel;
        origin->setObjectName ( "playlistOrigin" );
        origin->setFont ( textFont ( 13, QFont::Medium ) );
        origin->setStyleSheet ( "color:#b4c3bd;" );
        line->addWidget ( origin );
        fields->addLayout ( line );
        auto* places = new QHBoxLayout;
        places->setSpacing ( 5 );
        auto* first = button ( form, "playlistFirst", "首位" );
        auto* last  = button ( form, "playlistLast", "末位" );
        auto* up    = button ( form, "playlistUp", {}, "chevron-up" );
        auto* down  = button ( form, "playlistDown", {}, "chevron-down" );
        up->setAccessibleName ( "上移一位" );
        down->setAccessibleName ( "下移一位" );
        for ( auto* b : { up, down } )
        {
            b->setFixedWidth ( 37 );
            b->setStyleSheet ( "padding:0;" );
            b->setAutoRepeat ( true );
            b->setToolTip ( b->accessibleName () );
        }
        position = field ( form, "playlistPosition", "目标位置" );
        position->setAlignment ( Qt::AlignCenter );
        position->setClearButtonEnabled ( false );
        position->setMinimumWidth ( 72 );
        position->setStyleSheet ( "padding:0 5px;font-weight:600;" );
        places->addWidget ( first );
        places->addWidget ( up );
        places->addWidget ( position, 1 );
        places->addWidget ( down );
        places->addWidget ( last );
        fields->addLayout ( places );
        connect (
            first,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                position->setText ( "1" );
            }
        );
        connect (
            last,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                position->setText ( QString::number ( writer->destination ().count ) );
            }
        );
        connect (
            up,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                position->setText ( QString::number ( qMax ( 1, destination () ) ) );
            }
        );
        connect (
            down,
            &QPushButton::clicked,
            this,
            [ this ]
            {
                position->setText ( QString::number ( qMin ( writer->destination ().count, destination () + 2 ) ) );
            }
        );
        connect ( position, &QLineEdit::textChanged, this, &PlaylistEditor::updateActions );
        connect (
            position,
            &QLineEdit::returnPressed,
            this,
            [ this ]
            {
                submit->setFocus ( Qt::TabFocusReason );
            }
        );
    }
    feedback = new QLabel;
    feedback->setObjectName ( "playlistFeedback" );
    feedback->setTextFormat ( Qt::PlainText );
    feedback->setFont ( textFont ( 13 ) );
    feedback->setWordWrap ( true );
    feedback->setMinimumHeight ( 37 );
    root->addWidget ( feedback );
    auto* footer = new QHBoxLayout;
    cancel       = button ( this, "playlistCancel", "取消" );
    submit       = button ( this, "playlistSubmit", "保存修改" );
    if ( removing )
        submit->setStyleSheet (
            "QPushButton#playlistSubmit:enabled{background:#ffac99;color:#361912;}"
            "QPushButton#playlistSubmit:enabled:hover{background:#ffc0b3;}"
        );
    submit->setToolTip ( "确认    Ctrl+Enter" );
    footer->addStretch ();
    footer->addWidget ( cancel );
    footer->addWidget ( submit );
    root->addLayout ( footer );
    connect ( submit, &QPushButton::clicked, this, &PlaylistEditor::confirm );
    connect ( cancel, &QPushButton::clicked, this, &PlaylistEditor::reject );
    auto* confirmKey = new QShortcut ( QKeySequence ( "Ctrl+Return" ), this );
    confirmKey->setAutoRepeat ( false );
    connect ( confirmKey, &QShortcut::activated, submit, &QPushButton::click );
    connect ( writer, &PlaylistWriter::changed, this, &PlaylistEditor::render );
    form->hide ();
    writer->manage ( list.uri, item, operation );
}

int PlaylistEditor::destination () const
{
    if ( !position || !position->hasAcceptableInput () )
        return -1;
    bool      ok    = false;
    const int input = position->validator ()->locale ().toInt ( position->text (), &ok );
    return ok ? input - 1 : -1;
}
void PlaylistEditor::render ()
{
    const auto stage = writer->state ();
    if ( stage == State::Done )
    {
        accept ();
        return;
    }
    if ( !filled && stage == State::Ready )
    {
        const auto& data = writer->destination ();
        subject->setText (
            !name ? subject->fontMetrics ().elidedText ( data.playlist.title, Qt::ElideRight, width () - 44 )
                  : QStringLiteral ( "歌单名称" )
        );
        subject->setToolTip ( data.playlist.title );
        if ( position )
        {
            origin->setText (
                QStringLiteral ( "当前第 %1 项   ·   共 %2 项" ).arg ( item.position + 1 ).arg ( data.count )
            );
            position->setValidator ( new QIntValidator ( 1, data.count, position ) );
            position->setText ( QString::number ( qBound ( 1, item.position + step + 1, data.count ) ) );
        }
        else if ( name )
        {
            name->setMaxLength ( qMax ( 100, int ( data.playlist.title.size () ) ) );
            name->setText ( data.playlist.title );
            description->setPlainText ( data.description );
            originalDescription = description->toPlainText ();
            ( data.published ? publish : secret )->setChecked ( true );
            publish->setEnabled ( !data.shared );
            if ( data.shared )
                publish->setToolTip ( "协作歌单不能公开" );
        }
        filled = true;
        form->show ();
        if ( auto* focus = position ? position : name )
            QTimer::singleShot (
                0,
                focus,
                [ focus ]
                {
                    focus->setFocus ( Qt::OtherFocusReason );
                    focus->selectAll ();
                }
            );
        else
            cancel->setFocus ( Qt::OtherFocusReason );
    }
    const bool terminal = stage == State::Blocked || stage == State::Uncertain;
    form->setVisible ( operation == ItemAction::Remove || ( filled && !terminal ) );
    form->setEnabled ( writer->editable () );
    cancel->setEnabled ( stage != State::Sending );
    footerAction ( cancel, terminal ? "关闭" : "取消", "x", "#f6faf8" );
    submit->setVisible ( !terminal && ( filled || stage == State::Failed ) );
    updateActions ();
    if ( stage != State::Ready )
    {
        feedback->setText ( writer->message () );
        feedback->setStyleSheet (
            stage == State::Failed || terminal ? "color:#ffc5b1;background:#372926;border-radius:11px;padding:9px;"
                                               : "color:#b3daca;"
        );
    }
    layout ()->activate ();
    resize ( width (), layout ()->sizeHint ().height () );
    const auto screenBottom = screen ()->availableGeometry ().bottom ();
    if ( isVisible () && frameGeometry ().bottom () > screenBottom )
        move ( x (), qMax ( screen ()->availableGeometry ().top (), screenBottom - frameGeometry ().height () + 1 ) );
}
void PlaylistEditor::updateActions ()
{
    const auto stage = writer->state ();
    if ( !filled )
    {
        footerAction ( submit, "重新读取", "refresh-cw", "#092114" );
        submit->setEnabled ( stage == State::Failed );
        return;
    }
    const auto& data = writer->destination ();
    QString     hint, action;
    bool        valid = false;
    if ( operation == ItemAction::Remove )
    {
        valid  = true;
        action = "确认移除";
        hint   = QStringLiteral ( "这首歌只出现在第 %1 项，移除不影响收藏。" ).arg ( item.position + 1 );
    }
    else if ( position )
    {
        const int end = destination ();
        valid         = end >= 0 && end < data.count && end != item.position;
        action        = "确认移动";
        hint          = valid ? QStringLiteral ( "将第 %1 项移至第 %2 位。" ).arg ( item.position + 1 ).arg ( end + 1 )
                              : QStringLiteral ( "请输入 1 到 %1 之间的新位置。" ).arg ( data.count );
    }
    else
    {
        const auto text    = description->toPlainText ();
        const int  count   = int ( text.size () );
        const bool tooLong = text != originalDescription && count > 300;
        counter->setText ( QStringLiteral ( "%1 / 300" ).arg ( count ) );
        counter->setStyleSheet ( tooLong ? "color:#fda58b;" : "color:#a3b5af;" );
        const bool shown = publish->isChecked (), changed = shown != data.published;
        const auto title = name->text ().trimmed ();
        valid            = !tooLong && !title.isEmpty ()
                        && ( changed || text != originalDescription
                             || ( name->text () != data.playlist.title && title != data.playlist.title ) );
        action           = changed ? ( shown ? "确认公开并保存" : "改为私密并保存" ) : "保存修改";
        hint             = tooLong     ? "请把简介缩短到 300 字以内。"
                         : data.shared ? "协作歌单只能设为私密。"
                         : shown       ? "所有持有链接的人都能查看。"
                                       : "仅你和受邀者可见。";
    }
    if ( valid && writer->needsGrant ( data.published ) )
    {
        if ( operation == ItemAction::Remove )
            hint += '\n';
        hint += data.published ? "需授权修改当前公开歌单。" : "需授权修改当前私密歌单。";
    }
    feedback->setText ( hint );
    feedback->setStyleSheet ( "color:#abc5b9;" );
    submit->setEnabled ( writer->editable () && valid );
    footerAction (
        submit,
        stage == State::Authorizing ? "等待授权…"
        : stage == State::Checking  ? "正在核对…"
        : stage == State::Sending   ? "正在提交…"
                                    : action,
        operation == ItemAction::Remove ? "trash-2" : "check",
        operation == ItemAction::Remove ? "#361912" : "#092114"
    );
}
void PlaylistEditor::confirm ()
{
    if ( !filled )
        writer->manage ( list.uri, item, operation );
    else if ( operation == ItemAction::Remove )
        writer->removeItem ();
    else if ( position )
        writer->moveItem ( destination () );
    else
    {
        const auto text = description->toPlainText ();
        writer->revise (
            name->text (),
            text == originalDescription ? writer->destination ().description : text,
            publish->isChecked ()
        );
    }
}
void PlaylistEditor::reject ()
{
    if ( !writer || writer->state () != State::Sending )
        QDialog::reject ();
}
} // namespace Lyrics
