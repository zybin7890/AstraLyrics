#include "playlistdialog.h"
#include "surface.h"
#include <QButtonGroup>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#endif

namespace Lyrics {
namespace {
using State=PlaylistWriter::State;
class DestinationRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override {return {160,55};}
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool selected=option.state & QStyle::State_Selected;
        const auto area=option.rect.adjusted(1,2,-1,-2);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(selected ? "#1e4034" : option.state & QStyle::State_MouseOver ? "#303438" : "#212427"));
        p->drawRoundedRect(area,10,10);
        const auto green=QColor("#79edb5");
        drawGlyph(*p,index.data(Qt::UserRole+1).toString(),QRectF(area.left()+13,area.center().y()-10,20,20),selected?green:white(.68));
        if (selected) drawGlyph(*p,"circle-check",QRectF(area.right()-34,area.center().y()-10,20,20),green);
        const int x=area.left()+46,w=area.width()-87;
        p->setFont(textFont(15,QFont::DemiBold));
        p->setPen(white(.98));
        p->drawText(QRect(x,area.top()+5,w,21),Qt::AlignVCenter,p->fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,w));
        p->setFont(textFont(12));
        p->setPen(selected?green:white(.65));
        p->drawText(QRect(x,area.top()+27,w,18),Qt::AlignVCenter,index.data(Qt::UserRole+2).toString());
        p->restore();
    }
};
}

void PlaylistDialog::setup(PlaylistWriter &session,const SpotifyItem &song)
{
    writer=&session;
    item=song;
    setObjectName("playlistDialog");
    setWindowTitle("Spotify 歌单");
    const auto space=screen()->availableGeometry().size();
    const int width=qBound(354,qMin(parentWidget()?parentWidget()->window()->width():484,space.width()-20),484);
    resize(width,340);
    setMinimumWidth(352);
    setStyleSheet(
        "QDialog{background:#17191c;color:#f8faf9;}"
        "QLabel{background:transparent;color:#ecf1ed;}"
        "QLineEdit{background:#25282b;border:1px solid #40474a;border-radius:11px;color:#fff;"
        "selection-color:#fff;selection-background-color:#27724f;padding:0 11px;}"
        "QLineEdit:focus{border-color:#62e799;}"
        "QPushButton{background:#2b2f32;color:#f6faf8;outline:0;border:1px solid transparent;"
        "border-radius:18px;padding:0 13px;font-size:13px;font-weight:600;}"
        "QPushButton:hover{background:#394042;}QPushButton:checked{background:#244a39;color:#a2ffd2;border-color:#397b5a;}"
        "QPushButton#playlistSubmit{background:#3be17e;color:#092114;padding:0 19px;}"
        "QPushButton#playlistSubmit:hover{background:#68ee9e;}"
        "QPushButton:disabled,QPushButton#playlistSubmit:disabled{color:#929b98;background:#2b302f;}"
        "QPushButton:focus,QPushButton#playlistSubmit:focus{border-color:white;}"
        "QListWidget{background:transparent;border:1px solid transparent;outline:0;border-radius:11px;}"
        "QListWidget:focus{border-color:#599b7f;}");
    auto button=[this](const QString &id,const QString &text,const QString &icon={}){
        auto *b=new QPushButton(text,this);
        b->setObjectName(id);
        if (!icon.isEmpty()) b->setIcon(actionIcon(icon));
        b->setAutoDefault(false);
        b->setFixedHeight(37);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };
    auto field=[this](const QString &id,const QString &prompt){
        auto *f=new QLineEdit(this);
        f->setObjectName(id);
        f->setFixedHeight(39);
        f->setAccessibleName(prompt);
        f->setPlaceholderText(prompt);
        f->setClearButtonEnabled(true);
        return f;
    };
    auto *root=new QVBoxLayout(this);
    const int margin=space.height()<440?10:14;
    root->setContentsMargins(17,margin,17,margin);
    root->setSpacing(space.height()<440?6:9);
    auto *title=new QHBoxLayout;
    heading=new QLabel;
    heading->setFont(textFont(22,QFont::Bold));
    title->addWidget(heading,1);
    switchPage=button("playlistMode","新建歌单","plus");
    title->addWidget(switchPage);
    root->addLayout(title);
    if (!item.uri.isEmpty()) {
        auto *subject=new QLabel;
        subject->setTextFormat(Qt::PlainText);
        subject->setFont(textFont(13,QFont::Medium));
        const auto caption=item.title+(item.artist.isEmpty()?QString():"   ·   "+item.artist);
        subject->setText(subject->fontMetrics().elidedText(caption,Qt::ElideRight,width-42));
        subject->setToolTip(caption);
        subject->setStyleSheet("color:#adbcb8;");
        subject->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        root->addWidget(subject);
    }
    pages=new QStackedWidget;
    root->addWidget(pages,1);
    auto *picker=new QWidget;
    pages->addWidget(picker);
    auto *column=new QVBoxLayout(picker);
    column->setContentsMargins(0,0,0,0);
    column->setSpacing(6);
    auto *tools=new QHBoxLayout;
    search=field("playlistFilter","筛选已加载的歌单");
    search->addAction(actionIcon("search"),QLineEdit::LeadingPosition);
    tools->addWidget(search,1);
    load=button("playlistMore","加载更多");
    tools->addWidget(load);
    column->addLayout(tools);
    targets=new QListWidget;
    targets->setObjectName("playlistTargets");
    targets->setAccessibleName("可编辑的歌单");
    targets->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    targets->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    targets->setMinimumHeight(60);
    targets->setUniformItemSizes(true);
    targets->setMouseTracking(true);
    targets->setItemDelegate(new DestinationRow(targets));
    column->addWidget(targets,1);
    empty=new QLabel;
    empty->setWordWrap(true);
    empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet("color:#b2c4bd;background:#1d2224;border-radius:12px;padding:10px;");
    column->addWidget(empty,1);
    auto *form=new QWidget;
    pages->addWidget(form);
    auto *details=new QVBoxLayout(form);
    details->setContentsMargins(0,0,0,0);
    details->setSpacing(10);
    name=field("playlistName","歌单名称");
    name->setMaxLength(100);
    description=field("playlistDescription","简介（选填）");
    description->setMaxLength(300);
    details->addWidget(name);
    details->addWidget(description);
    auto *visibility=new QButtonGroup(this);
    auto *privacy=new QHBoxLayout;
    auto *secret=button("playlistPrivate","私密","lock");
    publish=button("playlistPublic","公开","radio-tower");
    for (auto *choice:{secret,publish}) {
        choice->setCheckable(true);
        visibility->addButton(choice);
        privacy->addWidget(choice);
    }
    secret->setChecked(true);
    details->addLayout(privacy);
    details->addStretch();
    feedback=new QLabel;
    feedback->setObjectName("playlistFeedback");
    feedback->setTextFormat(Qt::PlainText);
    feedback->setFont(textFont(13));
    feedback->setWordWrap(true);
    feedback->setMinimumHeight(36);
    root->addWidget(feedback);
    auto *footer=new QHBoxLayout;
    footer->addStretch();
    closeButton=button("playlistCancel","取消");
    submit=button("playlistSubmit","添加");
    footer->addWidget(closeButton);
    footer->addWidget(submit);
    root->addLayout(footer);
    connect(switchPage,&QPushButton::clicked,this,[this]{present(!creating());});
    connect(load,&QPushButton::clicked,writer,&PlaylistWriter::loadMore);
    connect(search,&QLineEdit::textChanged,this,&PlaylistDialog::filter);
    connect(search,&QLineEdit::returnPressed,this,[this]{
        if (targets->isVisible()) {
            if (targets->currentRow()<0) targets->setCurrentRow(0);
            targets->setFocus(Qt::TabFocusReason);
        }
    });
    connect(targets,&QListWidget::currentRowChanged,this,[this]{updateActions();});
    connect(targets,&QListWidget::itemActivated,this,[this]{submit->setFocus(Qt::TabFocusReason);});
    connect(name,&QLineEdit::textChanged,this,[this]{updateActions();});
    connect(publish,&QPushButton::toggled,this,[this]{updateActions();});
    connect(name,&QLineEdit::returnPressed,this,[this]{description->setFocus(Qt::TabFocusReason);});
    connect(description,&QLineEdit::returnPressed,this,[this]{submit->setFocus(Qt::TabFocusReason);});
    connect(submit,&QPushButton::clicked,this,&PlaylistDialog::confirm);
    connect(closeButton,&QPushButton::clicked,this,&PlaylistDialog::reject);
    auto *shortcut=new QShortcut(QKeySequence("Ctrl+Return"),this);
    connect(shortcut,&QShortcut::activated,submit,&QPushButton::click);
    connect(writer,&PlaylistWriter::changed,this,&PlaylistDialog::render);
    present(item.uri.isEmpty());
    if (!creating()) writer->loadMore();
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName()=="windows") {
        auto hwnd=reinterpret_cast<HWND>(winId());
        int dark=1,round=2;
        DwmSetWindowAttribute(hwnd,20,&dark,sizeof(dark));
        DwmSetWindowAttribute(hwnd,33,&round,sizeof(round));
    }
#endif
}

bool PlaylistDialog::creating() const {return pages->currentIndex()==1;}
QString PlaylistDialog::selected() const
{
    const auto *row=targets->currentItem();
    return row ? row->data(Qt::UserRole).toString() : QString();
}
void PlaylistDialog::present(bool create)
{
    pages->setCurrentIndex(create?1:0);
    const int preferred=create ? (item.uri.isEmpty()?302:336) : 464;
    resize(width(),qBound(302,screen()->availableGeometry().height()-54,preferred));
    heading->setText(create?"新建歌单":"添加到歌单");
    switchPage->setVisible(!item.uri.isEmpty() && !writer->created());
    switchPage->setText(create?"返回列表":"新建歌单");
    switchPage->setIcon(actionIcon(create?"arrow-left":"plus"));
    if (create) name->setFocus(Qt::OtherFocusReason);
    else {filter();search->setFocus(Qt::OtherFocusReason);}
    updateActions();
}
void PlaylistDialog::filter()
{
    const auto previous=selected();
    const auto pattern=search->text().trimmed();
    const QSignalBlocker block(targets);
    targets->clear();
    for (const auto &dest:writer->targets()) {
        if (!dest.playlist.title.contains(pattern,Qt::CaseInsensitive)) continue;
        auto *row=new QListWidgetItem(dest.playlist.title,targets);
        row->setData(Qt::UserRole,dest.playlist.uri);
        row->setData(Qt::UserRole+1,dest.shared?"list-music":dest.published?"radio-tower":"lock");
        QString info=dest.shared?"协作歌单":dest.published?"公开":"私密";
        if (dest.count>=0) info+=QStringLiteral("  ·  %1 项").arg(dest.count);
        row->setData(Qt::UserRole+2,info);
        row->setData(Qt::AccessibleDescriptionRole,info);
        row->setToolTip(dest.playlist.title);
        if (dest.playlist.uri==previous) targets->setCurrentItem(row);
    }
    empty->setVisible(!targets->count());
    targets->setVisible(targets->count());
    empty->setText(writer->state()==State::Loading?"正在读取歌单…":
        !pattern.isEmpty()?"没有匹配的歌单":writer->hasMore()?"可以继续加载，或直接新建歌单":"还没有可编辑的歌单，点右上角新建");
    load->setVisible(writer->hasMore());
    load->setText(writer->state()==State::Failed?"重试":"加载更多");
    updateActions();
}
void PlaylistDialog::render()
{
    if (!creating() && (writer->state()==State::Loading || writer->state()==State::Ready || writer->state()==State::Failed))
        filter();
    updateActions(true);
    if (writer->state()==State::Ready && !creating()) search->setFocus(Qt::OtherFocusReason);
}
void PlaylistDialog::updateActions(bool showMessage)
{
    const auto stage=writer->state();
    const bool done=stage==State::Done || (writer->created() && stage==State::Duplicate);
    const bool uncertain=stage==State::Uncertain;
    const bool editable=writer->editable();
    const bool retry=writer->created() && !done && !uncertain;
    if (retry) {
        heading->setText("歌单已创建");
        switchPage->hide();
    }
    pages->setEnabled(editable && !retry);
    switchPage->setEnabled(editable && !retry);
    closeButton->setEnabled(stage!=State::Sending);
    closeButton->setText(done || uncertain || retry?"完成":"取消");
    const auto uri=selected();
    bool published=publish->isChecked();
    if (!creating()) for (const auto &entry:writer->targets()) if (entry.playlist.uri==uri) published=entry.published;
    const bool duplicate=stage==State::Duplicate && uri==writer->destination().playlist.uri && !creating();
    const bool allowed=creating()?!name->text().trimmed().isEmpty():!uri.isEmpty();
    const bool request=writer->needsGrant(published);
    submit->setEnabled(done || (editable && allowed && !duplicate));
    submit->setVisible(!uncertain);
    submit->setText(done?"查看歌单":stage==State::Sending?"正在提交…":stage==State::Authorizing?"等待授权…":
        stage==State::Checking?"正在查重…":retry?"重试添加":
        creating()?(item.uri.isEmpty()?"创建歌单":"创建并添加"):"添加到歌单");
    submit->setToolTip(done?"打开歌单":QStringLiteral("确认    Ctrl+Enter"));
    if (done || uncertain) {
        switchPage->hide();
        pages->hide();
        heading->setText(uncertain?"请核对歌单":stage==State::Duplicate?"曲目已在歌单中":writer->message());
        const auto playlist=writer->destination().playlist.title;
        feedback->setText(uncertain ? writer->message() :
            feedback->fontMetrics().elidedText(playlist,Qt::ElideRight,width()-70));
        feedback->setToolTip(playlist);
        feedback->setStyleSheet(uncertain ?
            "color:#ffc9af;background:#3a2a27;border-radius:11px;padding:13px;" :
            "color:#a0fbc5;background:#203e32;border-radius:11px;padding:13px;");
        layout()->activate();
        resize(width(),item.uri.isEmpty()?166:188);
        closeButton->setFocus(Qt::OtherFocusReason);
        return;
    }
    QString hint;
    if (!creating() && uri.isEmpty()) hint="请选择你的歌单或可协作的歌单。";
    else if (published) hint="任何人都能通过链接查看。";
    else hint="仅你和受邀者可见。";
    if (allowed && request && !duplicate) hint+=published?"需在浏览器授权管理公开歌单。":"需在浏览器授权管理私密歌单。";
    if (duplicate || (showMessage && !writer->message().isEmpty())) hint=writer->message();
    feedback->setText(hint);
    feedback->setStyleSheet(uncertain || (showMessage && stage==State::Failed) ?
        "color:#ffbaa6;" : done || duplicate ? "color:#84ebba;" : "color:#adc3b9;");
}
void PlaylistDialog::confirm()
{
    if (writer->state()==State::Done || (writer->created() && writer->state()==State::Duplicate)) {accept();return;}
    if (writer->created()) {writer->add(writer->destination().playlist.uri,item.uri);return;}
    if (creating()) writer->create(name->text(),description->text(),publish->isChecked(),item.uri);
    else writer->add(selected(),item.uri);
}
void PlaylistDialog::reject()
{
    if (!writer || writer->state()!=State::Sending) QDialog::reject();
}
} // namespace Lyrics
