#include "library.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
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

namespace Lyrics {
namespace {
constexpr int Songs=0,LyricSearch=1,Albums=2;
enum ItemRole { SongTitle=Qt::UserRole+1, Artist, Album, Duration, Available, Glyph, SongOrder };

class MusicRows final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &opt,const QModelIndex &index) const override
    {
        return index.data(SongTitle).isValid() ? QSize(100,64) : QStyledItemDelegate::sizeHint(opt,index);
    }
    void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override
    {
        if (!index.data(SongTitle).isValid()) {QStyledItemDelegate::paint(p,opt,index);return;}
        p->save();
        p->setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing|QPainter::SmoothPixmapTransform);
        const auto row=opt.rect.adjusted(1,2,-1,-2);
        const bool selected=opt.state&QStyle::State_Selected,hover=opt.state&QStyle::State_MouseOver;
        const auto green=QColor("#78ebb2");
        if (selected || hover) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? QColor("#294439") : white(.075));
            p->drawRoundedRect(row,9,9);
        }
        if (!index.data(Available).toBool()) p->setOpacity(.58);
        const QRect cover(row.left()+10,row.top()+8,44,44);
        const auto icon=qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (index.data(SongOrder).isValid()) {
            p->setFont(textFont(15,QFont::Medium));
            p->setPen(selected?green:white(.60));
            p->drawText(cover,Qt::AlignCenter,index.data(SongOrder).toString());
        } else if (!icon.isNull()) icon.paint(p,cover);
        else {
            p->setPen(Qt::NoPen);
            p->setBrush(white(.08));
            p->drawRoundedRect(cover,6,6);
            drawGlyph(*p,index.data(Glyph).toString(),cover.adjusted(11,11,-11,-11),white(.76));
        }
        const auto duration=index.data(Duration).toString();
        const auto album=index.data(Album).toString();
        const int x=cover.right()+13, right=row.right()-13;
        const int room=right-x-(duration.isEmpty()?0:65);
        const bool wide=room>=375 && !album.isEmpty();
        const int span=wide ? room*59/100 : room;
        auto text=[&](QString value,int left,int top,int width,int size,QFont::Weight weight,QColor color,bool end=false){
            if (width<10) return;
            p->setPen(color);
            p->setFont(textFont(size,weight));
            p->drawText(QRect(left,top,width,22),Qt::AlignVCenter|(end?Qt::AlignRight:Qt::AlignLeft),
                        p->fontMetrics().elidedText(value,Qt::ElideRight,width));
        };
        text(index.data(SongTitle).toString(),x,row.top()+8,span,15,QFont::DemiBold,selected?green:white());
        text(index.data(Artist).toString(),x,row.top()+30,span,13,QFont::Normal,white(.68));
        if (wide) text(album,x+span+18,row.top()+19,room-span-18,13,QFont::Normal,white(.71));
        text(duration,right-63,row.top()+19,63,13,QFont::Medium,white(.73),true);
        p->restore();
    }
};

class AlbumPanel final : public QWidget {
public:
    explicit AlbumPanel(QWidget *parent) : QWidget(parent) {}
    QImage texture;
    bool bright = false;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const auto frame = QRectF(rect()).adjusted(1,1,-1,-1);
        QPainterPath path;
        path.addRoundedRect(frame,18,18);
        p.setClipPath(path);
        const auto base = bright ? QColor("#eff7f5") : QColor("#152624");
        p.fillRect(rect(),base);
        if (!texture.isNull()) {
            const double side=qMax(height()*1.36,width()*.71);
            p.setOpacity(bright?.64:.84);
            p.drawImage(QRectF(width()-side,(height()-side)*.59,side,side),texture);
            p.setOpacity(1);
            QLinearGradient gradient(0,0,width(),0);
            gradient.setColorAt(.29,base);
            gradient.setColorAt(.55,alpha(base,.94));
            gradient.setColorAt(.80,alpha(base,.54));
            gradient.setColorAt(1,alpha(base,.07));
            p.fillRect(rect(),gradient);
        }
        QLinearGradient sheen(0,0,width(),height());
        sheen.setColorAt(0,white(bright?.62:.07));
        sheen.setColorAt(.72,white(0));
        p.fillRect(rect(),sheen);
        p.setPen(QPen(white(.1),1));
        p.setClipping(false);
        p.drawPath(path);
    }
};

class ResultList final : public QListWidget {
public:
    explicit ResultList(QWidget *parent) : QListWidget(parent) {}
    QString icon, prompt;
protected:
    void paintEvent(QPaintEvent *event) override
    {
        QListWidget::paintEvent(event);
        if (count() || prompt.isEmpty() || viewport()->height()<108) return;
        QPainter p(viewport());
        p.setRenderHint(QPainter::Antialiasing);
        const auto c=viewport()->rect().center();
        drawGlyph(p,icon,QRectF(c.x()-20,c.y()-40,40,40),white(.65));
        p.setFont(textFont(14,QFont::Medium));
        p.setPen(white(.73));
        p.drawText(QRect(8,c.y()+13,viewport()->width()-16,42),Qt::AlignHCenter|Qt::TextWordWrap,prompt);
    }
};

class MediaTile final : public QToolButton {
public:
    MediaTile(const SpotifyItem &entry, bool compact, QWidget *parent)
        : QToolButton(parent),item(entry),horizontal(compact)
    {
        setToolTip(item.title+"\n"+item.artist);
        setAccessibleName(item.title+" "+item.artist);
        setCursor(Qt::PointingHandCursor);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setFocusPolicy(Qt::TabFocus);
    }
    SpotifyItem item;
    bool horizontal;
    QImage artwork;
    bool bright=false;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
        const auto ink=bright ? QColor("#14241e") : QColor(Qt::white);
        const bool hover=underMouse() || (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange));
        p.setPen(Qt::NoPen);
        p.setBrush(alpha(ink,hover?.15:horizontal?.086:0));
        p.drawRoundedRect(rect(),9,9);
        const int side=horizontal?height():width()-16;
        const QRect art(horizontal?0:8,horizontal?0:8,side,side);
        drawCover(p,art,artwork,6,false);
        const int x=horizontal ? side+13 : 8;
        const int y=horizontal ? height()/2-22 : side+15;
        const int room=width()-x-(horizontal && hover?44:9);
        auto label=[&](const QString &text,int top,int size,QFont::Weight weight,double opacity) {
            p.setFont(textFont(size,weight));
            p.setPen(alpha(ink,opacity));
            p.drawText(QRect(x,top,room,21),Qt::AlignVCenter,p.fontMetrics().elidedText(text,Qt::ElideRight,qMax(1,room)));
        };
        label(item.title,y,14,QFont::DemiBold,1.);
        label(item.artist.isEmpty()?QStringLiteral("歌单"):item.artist,y+22,12,QFont::Normal,.67);
        if (hover) {
            const QPointF center(width()-(horizontal?23:34),horizontal ? height()/2. : art.bottom()-23.);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#1ed760"));
            p.drawEllipse(center,17,17);
            drawGlyph(p,horizontal?"play":"chevron-right",QRectF(center.x()-9,center.y()-9,18,18),QColor("#0e1c13"));
        }
    }
};

class ActionTile final : public QToolButton {
public:
    explicit ActionTile(QWidget *parent) : QToolButton(parent) {}
    bool bright = false;
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
        const auto area=QRectF(rect()).adjusted(.7,.7,-.7,-.7);
        const auto ink=bright?QColor("#172521"):QColor(Qt::white);
        p.setPen(QPen(alpha(ink,hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)?.62:.055),1));
        p.setBrush(alpha(ink,isDown()?.19:underMouse()?.145:.072));
        p.drawRoundedRect(area,11,11);
        const int side = qMin(42,height()-16);
        icon().paint(&p,QRect(12,(height()-side)/2,side,side));
        p.setPen(ink);p.setFont(font());
        const bool chevron=width()>226;
        QRect caption(side+24,0,width()-side-(chevron?58:35),height());
        p.drawText(caption,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(text().trimmed(),Qt::ElideRight,caption.width()));
        if (chevron) drawGlyph(p,"chevron-right",QRectF(width()-28,height()/2.-8,16,16),alpha(ink,underMouse()?.8:.36));
    }
};

QLabel *label(QWidget *parent,int size,QFont::Weight weight=QFont::Normal)
{
    auto *l=new QLabel(parent);
    l->setFont(textFont(size,weight));
    l->setTextFormat(Qt::PlainText);
    return l;
}
QIcon artIcon(const QImage &img,int n,qreal radius)
{
    QPixmap pix(2*n,2*n);
    pix.fill(Qt::transparent);
    pix.setDevicePixelRatio(2.);
    QPainter p(&pix);
    drawCover(p,QRectF(0,0,n,n),coverSquare(img,2*n),radius,false);
    return QIcon(pix);
}
}

Library::Library(Playback &player,QSettings &settings,Style &s,QWidget *parent)
    : QWidget(parent),play(player),prefs(settings),look(s),service(play.connection().spotify()),lookup(this)
{
    setObjectName("library");
    lookup.setObjectName("manualLookup");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->addWidget(stack = new QStackedWidget);
    stack->setObjectName("pages");
    auto *scroller = new QScrollArea;
    scroller->setFrameShape(QFrame::NoFrame);
    scroller->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroller->setWidgetResizable(true);
    scroller->setAutoFillBackground(false);
    scroller->viewport()->setAutoFillBackground(false);
    scroller->setWidget(welcome = new QWidget);
    welcome->setAutoFillBackground(false);
    stack->addWidget(scroller);
    stack->addWidget(browser = new QWidget);
    banner = new AlbumPanel(welcome);
    greeting = label(welcome,30,QFont::Bold);
    welcomeHint = label(welcome,14);
    quickHeader = label(welcome,19,QFont::Bold);
    quickHeader->setText(QStringLiteral("歌词工具"));
    recentHeader=label(welcome,21,QFont::Bold);
    recentHeader->setText(QStringLiteral("最近播放"));
    collectionHeader=label(welcome,21,QFont::Bold);
    collectionHeader->setText(QStringLiteral("你的歌单"));
    auto link=[this](const QString &id,const QString &text,auto action){
        auto *button=new QPushButton(text,welcome);
        button->setObjectName(id);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QPushButton {padding:0; background:transparent; border:none; color:#b9c7c3; font-weight:600;} QPushButton:hover { color:white; text-decoration:underline; }");
        connect(button,&QPushButton::clicked,this,action);
        return button;
    };
    browseRecent=link("allRecent",QStringLiteral("显示全部"),[this]{go(Page::Recent);});
    browseCollection=link("allPlaylists",QStringLiteral("显示全部"),[this]{go(Page::Playlists);});
    reload=link("refreshHome",{},[this]{service->loadHome(true);});
    reload->setIcon(actionIcon("refresh-cw"));
    reload->setToolTip(QStringLiteral("刷新最近播放与歌单"));
    reload->setAccessibleName(reload->toolTip());
    openApp=link("openSpotify",QStringLiteral(" 打开 Spotify"),[this]{service->launchSpotify();});
    openApp->setIcon(actionIcon("external-link"));
    heroLabel = label(welcome,14,QFont::DemiBold);
    heroTitle = label(welcome,31,QFont::Bold);
    heroArtist = label(welcome,15,QFont::Medium);
    cover = new QPushButton(welcome);
    cover->setObjectName("homeCover");
    cover->setCursor(Qt::PointingHandCursor);
    cover->setFlat(true);
    cover->setStyleSheet("QPushButton { border: none; background: transparent; padding: 0; }");
    activate = new QPushButton(welcome);
    activate->setObjectName("homeAction");
    activate->setStyleSheet("QPushButton { color:#0d1e13; font-weight:700; background:#29df74; border:none; border-radius:21px; padding:0 17px; } QPushButton:hover { background:#45ed88; }");
    activate->setCursor(Qt::PointingHandCursor);
    account = new QPushButton(welcome);
    account->setObjectName("homeAccount");
    account->setCursor(Qt::PointingHandCursor);
    connect(cover,&QPushButton::clicked,activate,&QPushButton::click);
    connect(activate,&QPushButton::clicked,this,[this]{
        if (play.mode()==Playback::Mode::Follow && !play.track().available) emit sampleRequested();
        else emit showSong(false);
    });
    connect(account,&QPushButton::clicked,this,[this]{
        if (play.mode()!=Playback::Mode::Follow) play.setFollow(true);
        else if (play.track().available) emit sidebarRequested();
        else emit requestSettings();
    });

    auto shortcut=[this](QString name,QString caption,QString icon,QString color,auto slot){
        auto *b=new ActionTile(welcome);
        b->setObjectName(name);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setText("   "+caption);
        b->setAccessibleName(caption);
        b->setToolTip(caption);
        b->setFont(textFont(15,QFont::DemiBold));
        b->setCursor(Qt::PointingHandCursor);
        b->setIconSize(QSize(54,54));
        QPixmap tile(108,108);
        tile.fill(Qt::transparent);
        QPainter p(&tile);
        QLinearGradient gradient(0,0,108,108);
        gradient.setColorAt(0,QColor(color));
        gradient.setColorAt(1,QColor(color).darker(160));
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(gradient);
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(tile.rect(),24,24);
        drawGlyph(p,icon,QRectF(26,26,56,56),Qt::white);
        p.end();
        tile.setDevicePixelRatio(2);
        b->setIcon(QIcon(tile));
        connect(b,&QToolButton::clicked,this,slot);
        cards << b;
    };
    shortcut("homeOpen",QStringLiteral("导入歌词"),"folder-open","#128a6a",[this]{ emit importRequested(); });
    shortcut("homeSearch",QStringLiteral("歌词搜索"),"search","#7c4cbe",[this]{ go(Page::Search,{},true); });
    shortcut("homeApple",QStringLiteral("Apple Music 歌词"),"audio-lines","#d8395a",[this]{
        if (play.mode()==Playback::Mode::Follow && !play.track().available) emit sampleRequested();
        else emit showSong(true);
    });
    shortcut("homeDesktop",QStringLiteral("桌面歌词"),"monitor","#2677a4",[this]{ emit floatingRequested(0); });
    shortcut("homeIsland",QStringLiteral("灵动词岛"),"rectangle-horizontal","#395fd8",[this]{ emit floatingRequested(1); });
    shortcut("homeDock",QStringLiteral("任务栏歌词"),"baseline","#d07b33",[this]{ emit floatingRequested(2); });

    auto *v=new QVBoxLayout(browser);
    v->setContentsMargins(30,15,30,18);
    v->setSpacing(14);
    auto *top=new QHBoxLayout;
    top->setSpacing(13);
    collectionArt=label(browser,14);
    collectionArt->setFixedSize(58,58);
    top->addWidget(collectionArt);
    auto *titles=new QVBoxLayout;
    titles->setSpacing(3);
    heading=label(browser,29,QFont::Bold);
    heading->setObjectName("libraryTitle");
    heading->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    titles->addWidget(heading);
    status=label(browser,13);
    status->setObjectName("libraryStatus");
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    status->setWordWrap(true);
    titles->addWidget(status);
    top->addLayout(titles,1);
    playAll=new QPushButton(actionIcon("play"),QStringLiteral("全部播放"),browser);
    playAll->setObjectName("playCollection");
    playAll->setStyleSheet("QPushButton { background:#137747; color:white; border-radius:18px; padding:0 13px; height:36px; font-weight:600; border:1px solid #269160; } QPushButton:hover {background:#18965c;} QPushButton:focus {border:1px solid #9efad1;} QPushButton:disabled {background:#31473d; color:#9bad9f; border-color:#4a5d53;}");
    playAll->setAccessibleName(QStringLiteral("全部播放"));
    playAll->setToolTip(QStringLiteral("在 Spotify 中从头播放"));
    reloadList=new QPushButton(actionIcon("refresh-cw"),{},browser);
    reloadList->setObjectName("refreshList");
    reloadList->setToolTip(QStringLiteral("刷新列表    F5"));
    reloadList->setAccessibleName(QStringLiteral("刷新列表"));
    reloadList->setFixedSize(38,38);
    reloadList->setStyleSheet("QPushButton { border-radius:18px; padding:0; }");
    top->addWidget(playAll);
    top->addWidget(reloadList);
    v->addLayout(top);
    auto *row=new QHBoxLayout;
    scope=new QComboBox(browser);
    scope->setObjectName("searchScope");
    scope->addItems({QStringLiteral("Spotify 歌曲"),QStringLiteral("歌词搜索"),QStringLiteral("Spotify 专辑")});
    row->addWidget(scope);
    search=new QLineEdit(browser);
    search->setObjectName("searchQuery");
    search->setClearButtonEnabled(true);
    search->setPlaceholderText(QStringLiteral("输入歌名或艺人，按回车搜索"));
    row->addWidget(search,1);
    auto *submit=new QPushButton(actionIcon("search"),QStringLiteral("搜索"),browser);
    submit->setObjectName("searchSubmit");
    row->addWidget(submit);
    v->addLayout(row);
    sources=new Sources(browser);
    sources->setObjectName("searchSources");
    sources->setOrder(Sources::read(prefs,false));
    sources->setMaximumWidth(460);
    v->addWidget(sources);
    results=new ResultList(browser);
    results->setItemDelegate(new MusicRows(results));
    results->setStyleSheet("QListWidget {background:rgba(10,14,12,173); border:1px solid rgba(255,255,255,21); border-radius:12px; padding:9px;} QListWidget::item {min-height:45px; padding:8px; border-radius:7px;} QListWidget::item:selected {background:#304c40; color:#bdf2d0;} QListWidget::item:hover:!selected {background:#27332c;}");
    results->setObjectName("libraryResults");
    results->setIconSize(QSize(48,48));
    results->setContextMenuPolicy(Qt::CustomContextMenu);
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setTextElideMode(Qt::ElideRight);
    v->addWidget(results,1);
    auto *bottom=new QHBoxLayout;
    auto *connectAccount=new QPushButton(QStringLiteral("连接 Spotify"),browser);
    connectAccount->setObjectName("resultsAccount");
    auto *import=new QPushButton(actionIcon("folder-open"),QStringLiteral("本地歌词"),browser);
    import->setObjectName("resultsImport");
    auto action=[this](const QString &id,const QString &icon,const QString &name){
        auto *button=new QPushButton(actionIcon(icon),name,browser);
        button->setObjectName(id);
        button->setToolTip(name);
        button->setAccessibleName(name);
        return button;
    };
    addToQueue=action("addToQueue","list-plus",QStringLiteral("加入队列"));
    addToQueue->setToolTip(QStringLiteral("加入播放队列    Ctrl+Enter"));
    showAlbum=action("showAlbum","disc-3",QStringLiteral("查看专辑"));
    openResult=action("openResult","check",QStringLiteral("打开选中项"));
    openResult->setEnabled(false);
    connect(results,&QListWidget::currentRowChanged,this,&Library::refreshSelection);
    back=new QPushButton(actionIcon("chevron-left"),QStringLiteral("上一页"),browser);
    next=new QPushButton(QStringLiteral("下一页"),browser);
    back->setObjectName("previousPage");
    next->setObjectName("nextPage");
    next->setIcon(actionIcon("chevron-right"));
    for (auto *b:{back,next}) {
        b->setAccessibleName(b->text());
        b->setToolTip(b->text());
    }
    bottom->addWidget(connectAccount);
    bottom->addWidget(import);
    bottom->addStretch();
    bottom->addWidget(back);
    bottom->addWidget(next);
    bottom->addWidget(showAlbum);
    bottom->addWidget(addToQueue);
    bottom->addWidget(openResult);
    v->addLayout(bottom);
    connect(connectAccount,&QPushButton::clicked,this,[this]{ play.connection().showSpotifySettings(this); });
    connect(import,&QPushButton::clicked,this,&Library::importRequested);
    auto submitQuery=[this]{offset=0;query();};
    connect(submit,&QPushButton::clicked,this,submitQuery);
    connect(search,&QLineEdit::returnPressed,this,submitQuery);
    connect(search,&QLineEdit::textEdited,this,&Library::refreshSearch);
    connect(scope,&QComboBox::currentIndexChanged,this,&Library::refreshSearch);
    connect(sources,&Sources::changed,this,[this]{
        sources->save(prefs,false);
        refreshSearch();
    });
    connect(openResult,&QPushButton::clicked,this,[this]{activateRow(results->currentRow());});
    connect(showAlbum,&QPushButton::clicked,this,[this]{openAlbum(listing.items.value(results->currentRow()));});
    connect(addToQueue,&QPushButton::clicked,this,[this]{enqueue(listing.items.value(results->currentRow()));});
    connect(playAll,&QPushButton::clicked,this,[this]{playContext(collection,0);});
    connect(reloadList,&QPushButton::clicked,this,[this]{
        if (active==Page::Recent) recentItems.clear();
        query();
    });
    auto *refreshKey=new QShortcut(QKeySequence(Qt::Key_F5),browser);
    refreshKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(refreshKey,&QShortcut::activated,this,[this]{if (reloadList->isVisible()) reloadList->click();});
    auto *enqueueKey=new QShortcut(QKeySequence("Ctrl+Return"),results);
    enqueueKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(enqueueKey,&QShortcut::activated,this,[this]{if (addToQueue->isVisible()) addToQueue->click();});
    connect(results,&QListWidget::itemActivated,this,[this](QListWidgetItem *item){activateRow(results->row(item));});
    connect(results,&QListWidget::customContextMenuRequested,this,&Library::viewMenu);
    connect(back,&QPushButton::clicked,this,[this]{offset=qMax(0,offset-(active==Page::Search?10:50));query();});
    connect(next,&QPushButton::clicked,this,[this]{if (listing.nextOffset>offset) {offset=listing.nextOffset;query();}});
    connect(this,&Library::pageChanged,this,[this,submit]{
        const bool visible=active==Page::Search;
        submit->setVisible(visible);
        search->setVisible(visible);
        scope->setVisible(visible);
        sources->setVisible(visible && scope->currentIndex()==LyricSearch);
        adjustBrowser();
    });
    connect(service,&SpotifyClient::recentReady,this,[this](const QList<SpotifyItem> &items){
        displayShelf(true,items);
        if (active==Page::Recent) {searching=true;viewTracks({items});}
    });
    connect(service,&SpotifyClient::playlistsReady,this,[this](const QList<SpotifyItem> &items){
        displayShelf(false,items);
    });
    connect(service,&SpotifyClient::coverReady,this,&Library::receiveCover);
    connect(service,&SpotifyClient::savedChanged,this,[this](const QString &uri,bool saved){
        for (auto &visit:history) if (visit.page==Page::Liked) visit.pending=true;
        if (active!=Page::Liked || saved) return;
        auto &songs=listing.items;
        for (int i=int(songs.size())-1;i>=0;--i) if (songs[i].uri==uri) {
            songs.removeAt(i);
            delete results->takeItem(i);
        }
        showInfo(QStringLiteral("已移除点赞，当前页共 %1 首").arg(songs.size()));
    });
    queueRefresh.setSingleShot(true);
    queueRefresh.setInterval(580);
    connect(&queueRefresh,&QTimer::timeout,this,[this]{
        if ((linked || service->soloistActive()) && active==Page::Queue && isVisible() && !searching) query();
    });
    auto invalidateQueue=[this]{
        for (auto &visit:history) if (visit.page==Page::Queue) visit.pending=true;
        if ((linked || service->soloistActive()) && active==Page::Queue) queueRefresh.start();
    };
    connect(&play,&Playback::trackChanged,this,invalidateQueue);
    connect(service,&SpotifyClient::queueChanged,this,invalidateQueue);
    connect(service,&SpotifyClient::soloistChanged,this,[this](bool){
        queueRefresh.stop();
        for (auto &entry:history) if (entry.page==Page::Queue) entry.pending=true;
        if (active==Page::Queue) query();
        else adjustBrowser();
    });
    connect(service,&SpotifyClient::enqueued,this,[this,invalidateQueue](const QString &){
        emit notice(QStringLiteral("已加入 Spotify 播放队列"));
        invalidateQueue();
    });
    connect(service,&SpotifyClient::pageReady,this,&Library::viewTracks);
    connect(service,&SpotifyClient::pageFailed,this,[this](const QString &error){
        if (!searching) return;
        searching=false;
        showInfo(error);
        adjustBrowser();
    });
    connect(service,&SpotifyClient::errorOccurred,this,[this](const QString &error){
        if (searching && active==Page::Recent) { showInfo(error); searching=false; adjustBrowser(); }
    });
    linked=service->connected();
    connect(service,&SpotifyClient::connectionChanged,this,[this](bool connected){
        linked=connected;
        if (!linked) {
            history.clear();
            queueRefresh.stop();
            service->cancelList();
        }
        refresh();
        adjustBrowser();
        if (linked) {
            service->loadHome();
            if (active!=Page::Home && active!=Page::Search && active!=Page::Recent) query();
            if (active==Page::Search && scope->currentIndex()!=LyricSearch) refreshSearch();
        }
        if (!linked && active!=Page::Home && !(active==Page::Search && scope->currentIndex()==LyricSearch)) {
            if (active==Page::Queue && service->soloistActive()) {query();return;}
            searching=false;
            listing={}; results->clear();
            collection={};
            collectionArt->clear();
            if (active==Page::Playlist || active==Page::Album) {
                active=Page::Playlists;
                emit pageChanged();
            }
            showInfo(QStringLiteral("已断开 Spotify 连接"));
            adjustBrowser();
        }
    });
    connect(&lookup,&LyricsLookup::finished,this,&Library::viewMatches);
    connect(&play,&Playback::trackChanged,this,&Library::refresh);
    connect(&play,&Playback::coverChanged,this,&Library::refresh);
    connect(&play,&Playback::lyricsChanged,this,&Library::refresh);
    go(Page::Home);
}

void Library::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    QLinearGradient sky(0,0,0,qMax(270,qRound(height()*.84)));
    if (look.light) {
        sky.setColorAt(0,QColor("#c7eee1"));
        sky.setColorAt(1,QColor("#f8faf9"));
    } else {
        sky.setColorAt(0,active==Page::Liked ? QColor("#3e326f") : active==Page::Album ?
                       QColor("#483550") : active==Page::Queue ? QColor("#1d3e48") : QColor("#173e36"));
        sky.setColorAt(.64,QColor("#141917"));
        sky.setColorAt(1,QColor("#121212"));
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(sky);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(rect(),10,10);
}

void Library::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    layoutHome();
    adjustBrowser();
}

void Library::adjustBrowser()
{
    if (active==Page::Home) return;
    const bool compact=width()<530;
    const bool lyrics=active==Page::Search && scope->currentIndex()==LyricSearch;
    const bool access=linked || (active==Page::Queue && service->soloistActive());
    const bool pages=!lyrics && active!=Page::Recent && active!=Page::Queue && linked
                     && (offset>0 || listing.nextOffset>offset);
    auto *list=static_cast<ResultList *>(results);
    list->icon=lyrics?"captions":active==Page::Search?"search":active==Page::Liked?"heart":active==Page::Queue?"list-ordered":"list-music";
    list->prompt=lyrics?QStringLiteral("输入歌名，选择要查找的来源"):
                 !access?QStringLiteral("连接 Spotify 后查看你的音乐"):
                 searching?QStringLiteral("正在加载…"):
                 active==Page::Queue?QStringLiteral("在歌曲菜单中选择“加入队列”"):
                 active==Page::Search?QStringLiteral("搜索歌曲、专辑或艺人"):QStringLiteral("这里还没有曲目");
    list->viewport()->update();
    if (auto *btn=browser->findChild<QPushButton*>("resultsAccount")) btn->setVisible(!lyrics && !access);
    if (auto *btn=browser->findChild<QPushButton*>("resultsImport")) btn->setVisible(lyrics);
    if (auto *btn=browser->findChild<QPushButton*>("searchSubmit")) {
        btn->setText(compact?QString():QStringLiteral("搜索"));
        btn->setAccessibleName(QStringLiteral("搜索"));
    }
    next->setVisible(pages); back->setVisible(pages);
    for (auto *button:{next,back,addToQueue,showAlbum})
        button->setText(width()<690 ? QString() : button->accessibleName());
    next->setEnabled(!searching && listing.nextOffset>offset && (active!=Page::Search || listing.nextOffset<=990));
    back->setEnabled(!searching && offset>0);
    reloadList->setVisible(access && active!=Page::Search);
    reloadList->setEnabled(!searching);
    playAll->setVisible(linked && (active==Page::Playlist || active==Page::Album));
    playAll->setEnabled(collection.playable && !collection.uri.isEmpty());
    playAll->setText(compact ? QString():playAll->accessibleName());
    scope->setItemText(Songs,compact?QStringLiteral("歌曲"):QStringLiteral("Spotify 歌曲"));
    scope->setItemText(LyricSearch,compact?QStringLiteral("歌词"):QStringLiteral("歌词搜索"));
    scope->setItemText(Albums,compact?QStringLiteral("专辑"):QStringLiteral("Spotify 专辑"));
    scope->setFixedWidth(compact?114:150);
    browser->layout()->setContentsMargins(compact?12:30,12,compact?12:30,15);
    browser->layout()->setSpacing(height()<350?6:14);
    updateHeader();
    refreshSelection();
}

void Library::layoutHome()
{
    const bool compact=width()<642;
    const int margin=compact?16:32;
    const int usable=qMax(310,width()-2*margin-10);
    const int pad=compact?16:24;
    const int side=compact?qBound(90,usable/3,134):qBound(156,usable/4,210);
    const int top=compact?13:18;
    const int greetingW=compact?132:190;
    greeting->setGeometry(margin,top,greetingW,44);
    greeting->setFont(textFont(compact?23:29,QFont::Bold));
    const bool linked=service->connected();
    const int right=margin+usable;
    const int launchX=right-(linked?164:124);
    openApp->setGeometry(launchX,top+4,124,36);
    reload->setGeometry(right-37,top+4,36,36);
    reload->setVisible(linked);
    const int hintW=launchX-greetingW-margin-11;
    welcomeHint->setGeometry(margin+greetingW,top+4,qMax(0,hintW),36);
    welcomeHint->setVisible(hintW>177);
    welcomeHint->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    welcomeHint->setText(welcomeHint->fontMetrics().elidedText(welcomeHint->toolTip(),Qt::ElideRight,hintW));
    int rowY=top+(compact?54:61);
    auto shelf=[&](QLabel *title,QPushButton *browse,const auto &items,bool recent){
        const bool populated=!items.isEmpty();
        title->setVisible(populated);
        browse->setVisible(populated);
        if (!populated) return;
        title->setGeometry(margin,rowY,usable-110,32);
        browse->setGeometry(right-75,rowY,75,32);
        rowY+=42;
        const int columns=recent?qBound(1,usable/233,4):qBound(2,usable/158,6);
        const int gap=recent ? 10:5;
        const int span=(usable-gap*(columns-1))/columns;
        const int boxH=recent ? 64 : span+47;
        const int visible=qMin(int(items.size()),columns*(recent?2:1));
        for (int i=0;i<items.size();++i) {
            auto *tile=static_cast<MediaTile *>(items[i]);
            tile->bright=look.light;
            tile->setVisible(i<visible);
            if (i<visible) tile->setGeometry(margin+(i%columns)*(span+gap),rowY+(i/columns)*(boxH+gap),span,boxH);
        }
        rowY+=((visible+columns-1)/columns)*(boxH+gap)+11;
    };
    shelf(recentHeader,browseRecent,recentCards,true);
    shelf(collectionHeader,browseCollection,collectionCards,false);
    const int artY=rowY+pad;
    const int panelH=side+2*pad+(compact?57:0);
    banner->setGeometry(margin,rowY,usable,panelH);
    cover->setGeometry(margin+pad,artY,side,side);
    cover->setIconSize(QSize(side,side));
    const int textX=margin+pad+side+(compact?16:25);
    const int textW=qMax(80,usable-textX+margin-pad);
    int y=artY+(side-(compact?84:160))/2;
    heroLabel->setGeometry(textX,y,textW,22);
    y+=compact?24:28;
    heroTitle->setFont(textFont(compact?22:32,QFont::Bold));
    heroTitle->setGeometry(textX,y,textW,compact?34:47);
    y+=compact?34:48;
    heroArtist->setGeometry(textX,y,textW,23);
    for (auto *l:{heroTitle,heroArtist,heroLabel})
        l->setText(l->fontMetrics().elidedText(l->toolTip(),Qt::ElideRight,textW));
    y=compact?artY+side+15:y+42;
    const int buttonX=compact?margin+pad:textX;
    const int primary=qMin(qMin(172,(usable-2*pad-12)/2),activate->fontMetrics().horizontalAdvance(activate->text())+51);
    activate->setGeometry(buttonX,y,primary,42);
    account->setGeometry(buttonX+primary+12,y,qMin(141,account->fontMetrics().horizontalAdvance(account->text())+44),42);
    const int quickY=rowY+panelH+(compact?13:21);
    quickHeader->setGeometry(margin,quickY,usable,34);
    const int cardsY=quickY+46;
    const int n=usable>728?3:usable>424?2:1;
    const int spacing=12;
    const int unit=(usable-(n-1)*spacing)/n;
    for (int i=0;i<cards.size();++i) {
        auto *b=cards[i];
        b->setGeometry(margin+(i%n)*(unit+spacing),cardsY+(i/n)*82,unit,68);
        b->setFont(textFont(unit<220?13:15,QFont::DemiBold));
    }
    welcome->setMinimumHeight(cardsY+((cards.size()+n-1)/n)*82+7);
}

void Library::refresh()
{
    const auto manual=Sources::read(prefs,false);
    if (manual!=sources->order()) {
        sources->setOrder(manual);
        if (active==Page::Search && scope->currentIndex()==LyricSearch) refreshSearch();
    }
    const bool empty=play.mode()==Playback::Mode::Follow && !play.track().available;
    const int hour=QTime::currentTime().hour();
    greeting->setText(hour<5 ? QStringLiteral("夜深了") : hour<11 ? QStringLiteral("早上好") :
                      hour<14 ? QStringLiteral("中午好") : hour<18 ? QStringLiteral("下午好") : QStringLiteral("晚上好"));
    heroLabel->setToolTip(empty ? QStringLiteral("静音歌词示例") : play.sourceText());
    heroTitle->setToolTip(empty ? QStringLiteral("潮汐来信") : play.title());
    heroArtist->setToolTip(empty ? QStringLiteral("Astra Studio") : play.artist());
    activate->setText(empty ? QStringLiteral("预览歌词") : QStringLiteral("显示歌词"));
    account->setText(play.mode()!=Playback::Mode::Follow ? QStringLiteral("跟随 Spotify") :
                     play.track().available ? QStringLiteral("同步歌词栏") : QStringLiteral("歌词匹配设置"));
    openApp->setStyleSheet(look.light ?
        "QPushButton { border:1px solid #1d5544; border-radius:18px; background:#244c42; color:#fff; padding:0; } QPushButton:hover { background:#2b6556; }" :
        "QPushButton { border:1px solid rgba(255,255,255,90); border-radius:18px; background:rgba(0,0,0,40); padding:0; font-weight:600; } QPushButton:hover { background:rgba(255,255,255,30); border-color:#fff; }");
    account->setStyleSheet(look.light ?
        "QPushButton { color:#1a3029; background:rgba(255,255,255,130); border:1px solid rgba(0,0,0,70); border-radius:21px; padding:0; } QPushButton:hover { background:white; }" :
        "QPushButton { background:rgba(0,0,0,42); color:#f7f9f8; border:1px solid rgba(255,255,255,108); border-radius:21px; padding:0; } QPushButton:hover { background:rgba(255,255,255,37); }");
    welcomeHint->setToolTip(empty ? QStringLiteral("播放 Spotify 时将自动跟随当前曲目") :
                            play.mode()==Playback::Mode::Follow?QStringLiteral("正在跟随 Spotify"):QStringLiteral("当前为静音歌词预览"));
    cover->setAccessibleName(activate->text());
    auto *panel=static_cast<AlbumPanel *>(banner);
    const auto &image=empty?Playback::sampleCover():play.cover();
    if (panel->texture.cacheKey()!=image.cacheKey() || cover->icon().isNull()) {
        cover->setIcon(artIcon(image,260,14));
        panel->texture=image;
    }
    panel->bright=look.light;
    panel->update();
    const QString color=look.light?"#121d19":"#f6f8f7";
    for (auto *l:{heading,greeting,heroTitle,quickHeader,status,recentHeader,collectionHeader})
        l->setStyleSheet("QLabel { color:"+color+"; background:transparent; }");
    heroLabel->setStyleSheet(look.light?"color:#127a50;":"color:#7deaaf;");
    heroArtist->setStyleSheet(look.light?"color:#43564d;":"color:#c3cfc9;");
    welcomeHint->setStyleSheet(look.light?"color:#43564d;":"color:#abc4b9;");
    for (auto *b:cards) { static_cast<ActionTile*>(b)->bright=look.light; b->update(); }
    layoutHome();
    update();
}

void Library::go(Page page,const QString &queryText,bool lyrics)
{
    navigate(page,queryText,lyrics?LyricSearch:Songs);
}

void Library::focusSearch()
{
    if (active!=Page::Search) go(Page::Search);
    search->setFocus(Qt::ShortcutFocusReason);
    search->selectAll();
}

void Library::goBack()
{
    if (history.isEmpty()) {go(Page::Home);return;}
    const auto last=history.takeLast();
    navigate(last.page,last.term,last.scope,last.collection,&last);
}

void Library::navigate(Page page,const QString &term,int mode,const SpotifyItem &target,const Location *restore)
{
    if (page==Page::Home) history.clear();
    else if (!restore && active!=Page::Home && (active!=page || collection.uri!=target.uri)) {
        history.append({active,scope->currentIndex(),offset,results->currentRow(),
                        results->verticalScrollBar()->value(),search->text(),collection,listing,
                        searching || (active==Page::Queue && queueRefresh.isActive())});
        if (history.size()>12) history.removeFirst();
    }
    active=page;
    offset=restore ? restore->offset : 0;
    collection=target;
    collectionArt->clear();
    heading->clear();
    lookup.cancel();
    service->cancelList();
    queueRefresh.stop();
    searching=false;
    results->clear();
    listing={};
    candidates.clear();
    stack->setCurrentIndex(page==Page::Home ? 0 : 1);
    if (page==Page::Home) refresh();
    else if (page==Page::Search) {
        const QSignalBlocker block(scope);
        scope->setCurrentIndex(mode);
        search->setText(term);
        refreshSearch();
    }
    if (!collection.imageUrl.isEmpty()) service->requestCover(collection.imageUrl,140);
    const bool resume=restore && (linked || (page==Page::Queue && service->soloistActive())) &&
                      !restore->pending && !restore->listing.items.isEmpty();
    if (resume) {
        searching=true;
        offset=restore->offset;
        viewTracks(restore->listing);
    } else if (page!=Page::Search && page!=Page::Home) query();
    emit pageChanged();
    if (resume) {
        results->setCurrentRow(restore->row);
        results->verticalScrollBar()->setValue(restore->scroll);
        if (auto *item=results->currentItem()) results->scrollToItem(item);
        results->setFocus(Qt::BacktabFocusReason);
    } else if (active==Page::Search) focusSearch();
}

void Library::updateHeader()
{
    QString title;
    switch (active) {
    case Page::Home: return;
    case Page::Search: title=QStringLiteral("搜索");break;
    case Page::Playlists: title=QStringLiteral("你的歌单");break;
    case Page::Liked: title=QStringLiteral("已点赞的歌曲");break;
    case Page::Recent: title=QStringLiteral("最近播放");break;
    case Page::Queue: title=QStringLiteral("播放队列");break;
    case Page::Playlist: title=collection.title.isEmpty()?QStringLiteral("歌单"):collection.title;break;
    case Page::Album: title=collection.title.isEmpty()?QStringLiteral("专辑"):collection.title;break;
    }
    const auto &art=active==Page::Queue ? listing.current : collection;
    const bool image=width()>495 && !art.imageUrl.isEmpty();
    collectionArt->setVisible(image);
    heading->setToolTip(title);
    heading->setFont(textFont(width()<530?22:29,QFont::Bold));
    const auto margins=browser->layout()->contentsMargins();
    int room=width()-margins.left()-margins.right()-(image?71:0);
    if (!playAll->isHidden()) room-=playAll->sizeHint().width()+13;
    if (!reloadList->isHidden()) room-=reloadList->width()+13;
    heading->setText(heading->fontMetrics().elidedText(title,Qt::ElideRight,qMax(40,room)));
    if (active==Page::Queue && !status->toolTip().isEmpty())
        status->setText(status->fontMetrics().elidedText(status->toolTip(),Qt::ElideRight,qMax(40,room)));
}

void Library::refreshSelection()
{
    const bool lyrics=active==Page::Search && scope->currentIndex()==LyricSearch;
    const int i=results->currentRow();
    const auto song=listing.items.value(i);
    const bool track=song.uri.startsWith("spotify:track:");
    const bool episode=song.uri.startsWith("spotify:episode:");
    const bool context=song.uri.startsWith("spotify:album:") || song.uri.startsWith("spotify:playlist:");
    const bool local=service->soloistActive();
    addToQueue->setVisible((linked || local) && (track || (episode && !local)));
    addToQueue->setEnabled(song.playable);
    showAlbum->setVisible(linked && track && !song.albumUri.isEmpty() && active!=Page::Album);
    openResult->setVisible(lyrics || ((linked || local) && (track || context || (episode && (local || active==Page::Playlist)))));
    openResult->setEnabled(i>=0 && (lyrics || context || song.playable));
    auto text=lyrics ? QStringLiteral("预览歌词"):context?QStringLiteral("打开"):QStringLiteral("播放");
    openResult->setAccessibleName(text);
    openResult->setToolTip(text);
    openResult->setText(text);
    openResult->setIcon(actionIcon(lyrics?"check":context?"folder-open":"play"));
}

void Library::showInfo(const QString &text)
{
    status->setToolTip({});
    status->setText(text);
    status->setVisible(!text.isEmpty());
}

void Library::refreshSearch()
{
    if (active!=Page::Search) return;
    offset=0;
    searching=false;
    service->cancelList();
    results->clear(); listing={}; candidates.clear(); lookup.cancel();
    const bool lyrics=scope->currentIndex()==LyricSearch;
    const bool albums=scope->currentIndex()==Albums;
    search->setPlaceholderText(lyrics ? QStringLiteral("歌名，或 歌名 / 艺人") : albums ?
        QStringLiteral("输入专辑名或艺人，按回车搜索") : QStringLiteral("输入曲名或艺人，按回车搜索"));
    sources->setVisible(lyrics);
    adjustBrowser();
    if (!lyrics) showInfo(albums?QStringLiteral("搜索 Spotify 专辑，打开后查看全部曲目"):QStringLiteral("查找 Spotify 曲目，双击使用 Spotify 播放"));
    else if (sources->order().isEmpty()) showInfo(QStringLiteral("请至少选择一个歌词来源"));
    else showInfo(QStringLiteral("按回车会将输入的歌名和艺人发送到 %1").arg(sources->description()));
}

void Library::searchSpotify(const QString &term)
{
    go(Page::Search,term,false);
    if (!term.isEmpty()) query();
}

void Library::query()
{
    service->cancelList();
    searching=false;
    results->clear();
    listing={};
    candidates.clear();
    adjustBrowser();
    const auto term=search->text().trimmed();
    if (active==Page::Search && term.isEmpty()) {showInfo(QStringLiteral("请输入搜索词")); return;}
    if (active==Page::Search && scope->currentIndex()==LyricSearch) {
        if (sources->order().isEmpty()) {showInfo(QStringLiteral("请至少选择一个歌词来源"));return;}
        showInfo(QStringLiteral("正在搜索 %1…").arg(sources->description()));
        lookup.search(term.section(" / ",0,0).trimmed(),term.section(" / ",1).trimmed(),0,sources->order());
        return;
    }
    if (!linked && !(active==Page::Queue && service->soloistActive())) {
        showInfo(active==Page::Queue?QStringLiteral("连接 Spotify 并在设备上播放音乐，即可查看接下来播放的内容。"):
                 QStringLiteral("连接 Spotify 账户后即可查看。仅跟随本机播放时，无需登录。"));
        return;
    }
    searching=true;
    showInfo(QStringLiteral("正在读取 Spotify…"));
    adjustBrowser();
    if (active==Page::Recent) {
        if (!recentItems.isEmpty()) viewTracks({recentItems});
        else service->loadHome(true);
    } else if (active==Page::Search) service->search(term,scope->currentIndex()==Albums,offset);
    else if (active==Page::Liked) service->likedTracks(offset);
    else if (active==Page::Playlists) service->playlists(offset);
    else if (active==Page::Playlist) service->playlistTracks(collection.uri,offset);
    else if (active==Page::Album) service->albumTracks(collection.uri,offset);
    else if (active==Page::Queue) service->queue();
}

void Library::displayShelf(bool recent,const QList<SpotifyItem> &items)
{
    auto &shelf=recent?recentCards:collectionCards;
    auto &stored=recent?recentItems:collectionItems;
    stored=items;
    qDeleteAll(shelf);
    shelf.clear();
    const int count=qMin(int(items.size()),recent?8:6);
    for (int i=0;i<count;++i) {
        const auto &song=items[i];
        auto *tile=new MediaTile(song,recent,welcome);
        tile->setObjectName((recent?"recentItem":"playlistItem")+QString::number(i));
        connect(tile,&QAbstractButton::clicked,this,[this,song]{playItem(song);});
        connect(tile,&QWidget::customContextMenuRequested,this,[this,song,tile](const QPoint &pt){
            itemActions(song,tile->mapToGlobal(pt));
        });
        shelf<<tile;
        if (!song.imageUrl.isEmpty()) service->requestCover(song.imageUrl,recent?150:384);
    }
    layoutHome();
}

void Library::receiveCover(const QString &url,const QImage &image)
{
    if (url.isEmpty() || image.isNull()) return;
    for (const auto *items:{&recentCards,&collectionCards}) {
        for (auto *widget:*items) {
            auto *tile=static_cast<MediaTile *>(widget);
            if (tile->item.imageUrl!=url) continue;
            tile->artwork=image;
            tile->update();
        }
    }
    if (collection.imageUrl==url || listing.current.imageUrl==url)
        collectionArt->setPixmap(artIcon(image,58,6).pixmap(QSize(58,58),devicePixelRatioF()));
    const auto &songs=listing.items;
    QIcon small;
    for (int i=0;i<songs.size() && i<results->count();++i) {
        if (songs[i].imageUrl!=url) continue;
        if (small.isNull()) small=artIcon(image,48,4);
        results->item(i)->setIcon(small);
    }
}

void Library::viewTracks(const SpotifyPage &page)
{
    if (!searching || active==Page::Home || (active==Page::Search && scope->currentIndex()==LyricSearch)) return;
    searching=false;
    listing=page;
    const auto &songs=listing.items;
    results->clear();
    QSet<QString> requested;
    for (int i=0;i<songs.size();++i) {
        const auto &song=songs[i];
        const bool album=song.uri.startsWith("spotify:album:"), playlist=song.uri.startsWith("spotify:playlist:");
        const bool episode=song.uri.startsWith("spotify:episode:");
        const auto type=album ? QStringLiteral("专辑") : playlist?QStringLiteral("歌单") :
                        episode ? QStringLiteral("播客") : QString();
        const auto artist=type.isEmpty()?song.artist : song.artist.isEmpty()?type : type+"   ·   "+song.artist;
        const auto time=!song.playable ? QStringLiteral("不可用") : song.duration>0 ? clockText(song.duration) : QString();
        auto *row=new QListWidgetItem(song.title+"\n"+artist,results);
        row->setData(SongTitle,song.title);
        row->setData(Artist,artist);
        if (active==Page::Album) row->setData(SongOrder,(song.position<0?offset+i:song.position)+1);
        else row->setData(Album,song.album);
        row->setData(Duration,time);
        row->setData(Available,song.playable);
        row->setData(Glyph,playlist?"list-music":album || active==Page::Album?"disc-3":episode?"radio":"music");
        row->setToolTip(song.title+"\n"+artist+(song.album.isEmpty()?QString():"\n"+song.album));
        if (active!=Page::Album && !song.imageUrl.isEmpty() && !requested.contains(song.imageUrl)) {
            requested.insert(song.imageUrl);
            service->requestCover(song.imageUrl,100);
        }
    }
    if (active==Page::Queue) {
        const auto &now=listing.current;
        if (!now.imageUrl.isEmpty()) service->requestCover(now.imageUrl,140);
        QString text=songs.isEmpty()?QStringLiteral("队列为空"):QStringLiteral("接下来 %1 项").arg(songs.size());
        if (!now.title.isEmpty()) text+=QStringLiteral("    ·    正在播放  ")+now.title;
        showInfo(text);
        status->setToolTip(text);
    } else if (songs.isEmpty()) showInfo(listing.nextOffset>offset ?
        QStringLiteral("本页没有可显示的内容，请查看下一页"):QStringLiteral("没有找到内容"));
    else {
        QString info;
        if (active==Page::Album || active==Page::Playlist) {
            info=active==Page::Album ? QStringLiteral("专辑") : QStringLiteral("歌单");
            if (!collection.artist.isEmpty()) info+="   ·   "+collection.artist;
        }
        if (info.isEmpty() || listing.nextOffset>offset || offset) {
            if (!info.isEmpty()) info+="   ·   ";
            info+=QStringLiteral("第 %1 至 %2 项").arg(songs.first().position>=0?songs.first().position+1:offset+1)
                        .arg(songs.last().position>=0?songs.last().position+1:offset+int(songs.size()));
        }
        if (listing.total>=0) info+=QStringLiteral("   ·   共 %1 项").arg(listing.total);
        showInfo(info);
    }
    if (!songs.isEmpty()) results->setCurrentRow(0);
    adjustBrowser();
}

void Library::viewMatches(const QList<LyricMatch> &matches,const QString &error)
{
    if (active!=Page::Search || scope->currentIndex()!=LyricSearch) return;
    candidates=matches;
    results->clear();
    for (const auto &song:matches) {
        const QString timed=song.synced?QStringLiteral("已同步"):QStringLiteral("纯文本");
        auto *row=new QListWidgetItem(actionIcon(song.synced?"clock-3":"file-text"),
            song.title+"    "+clockText(song.duration)+"\n"+song.artist+"   ·   "+timed+"   ·   "+song.source,results);
        row->setToolTip(song.album);
    }
    if (!error.isEmpty() && matches.isEmpty()) showInfo(error);
    else if (matches.isEmpty()) showInfo(QStringLiteral("没有匹配的歌词，试试只输入歌名"));
    else {showInfo(QStringLiteral("找到 %1 份歌词，双击预览并选择").arg(matches.size()));results->setCurrentRow(0);}
}

void Library::playContext(const SpotifyItem &item,int position)
{
    if (!item.playable) {emit notice(QStringLiteral("此内容在当前设备或地区不可播放"));return;}
    if (!linked && !service->soloistActive()) {play.connection().showSpotifySettings(this);return;}
    const auto uri=item.uri;
    play.setFollow(true);
    service->play(uri,position);
}

void Library::openAlbum(const SpotifyItem &song)
{
    if (song.albumUri.isEmpty()) return;
    const SpotifyItem album{song.album,song.artist,{},song.albumUri,song.imageUrl};
    navigate(Page::Album,{},Songs,album);
}

void Library::enqueue(const SpotifyItem &song)
{
    if (!linked && !service->soloistActive()) {play.connection().showSpotifySettings(this);return;}
    if (song.playable) service->enqueue(song.uri);
    else emit notice(QStringLiteral("此内容暂时不可播放"));
}

void Library::playItem(const SpotifyItem &item)
{
    if (item.uri.startsWith("spotify:playlist:")) navigate(Page::Playlist,{},Songs,item);
    else if (item.uri.startsWith("spotify:album:")) navigate(Page::Album,{},Songs,item);
    else if (!item.playable) emit notice(QStringLiteral("此内容在当前设备或地区不可播放"));
    else if (service->soloistActive()) playContext(item);
    else if (active==Page::Playlist || active==Page::Album) playContext(collection,item.position);
    else if (item.uri.startsWith("spotify:track:")) playContext(item);
    else emit notice(QStringLiteral("请在 Spotify 客户端中播放此单集"));
}

void Library::activateRow(int row)
{
    if (row<0) return;
    if (row<listing.items.size()) {
        playItem(listing.items.at(row));
    } else if (row<candidates.size()) {
        const auto item=candidates[row];
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("预览歌词 · ")+item.title+" · "+item.source);
        dialog.resize(580,500);
        auto *layout=new QVBoxLayout(&dialog);
        auto *editor=new QPlainTextEdit(item.text);
        editor->setReadOnly(true);
        layout->addWidget(editor);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        buttons->addButton(QStringLiteral("在主窗口中应用"),QDialogButtonBox::AcceptRole);
        layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        const QString identity=play.identity();
        if (dialog.exec()==QDialog::Accepted) {
            if (identity!=play.identity()) { emit notice(QStringLiteral("曲目已切换，请重新选择"));return; }
            QString error;
            auto doc=Document::parse(item.text,&error);
            if (!error.isEmpty()) {emit notice(error);return;}
            play.useMatch(std::move(doc),item.title,item.artist,item.duration,item.source);
            emit showSong(false);
        }
    }
}

QStringList Library::pins() const { return prefs.value("spotify/pinLabels").toStringList(); }
void Library::openPinned(int i)
{
    auto uris=prefs.value("spotify/pinUris").toStringList();
    if (i>=0 && i<uris.size()) navigate(Page::Playlist,{},Songs,{pins().value(i),{},{},uris[i],{}});
}
void Library::removePin(int i)
{
    auto uris=prefs.value("spotify/pinUris").toStringList(),names=pins();
    if (i<0 || i>=uris.size() || i>=names.size()) return;
    uris.removeAt(i);
    names.removeAt(i);
    prefs.setValue("spotify/pinUris",uris);
    prefs.setValue("spotify/pinLabels",names);
    emit pinsChanged();
}
void Library::viewMenu(const QPoint &pt)
{
    int index=results->row(results->itemAt(pt));
    if (index<0 || index>=listing.items.size()) return;
    results->setCurrentRow(index);
    itemActions(listing.items.at(index),results->viewport()->mapToGlobal(pt));
}

void Library::itemActions(const SpotifyItem &item,const QPoint &where)
{
    QMenu menu(this);
    const bool track=item.uri.startsWith("spotify:track:");
    const bool episode=item.uri.startsWith("spotify:episode:");
    const bool container=item.uri.startsWith("spotify:playlist:") || item.uri.startsWith("spotify:album:");
    if (container) {
        menu.addAction(actionIcon("chevron-right"),QStringLiteral("打开"),this,[this,item]{playItem(item);});
        menu.addAction(actionIcon("play"),QStringLiteral("全部播放"),this,[this,item]{playContext(item,0);})->setEnabled(item.playable);
    } else {
        if (track || active==Page::Playlist || (episode && service->soloistActive()))
            menu.addAction(actionIcon("play"),QStringLiteral("播放"),this,[this,item]{playItem(item);})->setEnabled(item.playable);
        if (track || (episode && !service->soloistActive()))
            menu.addAction(actionIcon("list-plus"),QStringLiteral("加入播放队列"),this,[this,item]{enqueue(item);})->setEnabled(item.playable);
        if (linked && !item.albumUri.isEmpty() && active!=Page::Album)
            menu.addAction(actionIcon("disc-3"),QStringLiteral("查看专辑"),this,[this,item]{openAlbum(item);});
    }
    if (item.uri.startsWith("spotify:playlist:")) {
        menu.addAction(actionIcon("pin"),QStringLiteral("固定到快捷访问"),this,[this,item]{
            auto uris=prefs.value("spotify/pinUris").toStringList(),names=pins();
            if (!uris.contains(item.uri)) {
                uris.prepend(item.uri);names.prepend(item.title);
                prefs.setValue("spotify/pinUris",uris.mid(0,12));
                prefs.setValue("spotify/pinLabels",names.mid(0,12));
                emit pinsChanged();
            }
        });
    } else if (track) {
        const bool liked=active==Page::Liked;
        if (linked) menu.addAction(actionIcon("heart"),liked ? QStringLiteral("移除点赞") : QStringLiteral("添加到已点赞的歌曲"),
                                   this,[this,item,liked]{service->saveTrack(item.uri,!liked);});
        menu.addAction(actionIcon("search"),QStringLiteral("查找歌词"),this,[this,item]{go(Page::Search,item.title+" / "+item.artist,true);});
    }
    menu.addAction(actionIcon("copy"),QStringLiteral("复制 Spotify URI"),this,[item]{QApplication::clipboard()->setText(item.uri);});
    menu.exec(where);
}
} // namespace Lyrics
