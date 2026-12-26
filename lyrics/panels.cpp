#include "window.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWindow>

namespace Lyrics
{
namespace
{
QLabel* textLabel ( const QString& caption, int px = 14, QFont::Weight weight = QFont::Normal )
{
    auto* label = new QLabel ( caption );
    label->setFont ( textFont ( px, weight ) );
    label->setTextFormat ( Qt::PlainText );
    label->setWordWrap ( true );
    return label;
}
QDialogButtonBox* dialogActions ( QDialog& dialog, const QString& ok = QStringLiteral ( "应用" ) )
{
    auto* bar = new QDialogButtonBox ( QDialogButtonBox::Ok | QDialogButtonBox::Cancel );
    bar->button ( QDialogButtonBox::Cancel )->setText ( QStringLiteral ( "取消" ) );
    bar->button ( QDialogButtonBox::Ok )->setText ( ok );
    bar->button ( QDialogButtonBox::Ok )->setDefault ( true );
    QObject::connect ( bar, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
    QObject::connect ( bar, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
    return bar;
}
QCheckBox* check ( const QString& label, bool value )
{
    auto* b = new QCheckBox ( label );
    b->setChecked ( value );
    return b;
}
QComboBox* combo ( const QStringList& choices, int index )
{
    auto* box = new QComboBox;
    box->addItems ( choices );
    box->setCurrentIndex ( index );
    return box;
}
QSpinBox* spin ( int lo, int hi, int value, const QString& suffix, int step = 1 )
{
    auto* box = new QSpinBox;
    box->setRange ( lo, hi );
    box->setSingleStep ( step );
    box->setValue ( value );
    box->setSuffix ( suffix );
    return box;
}
} // namespace

void Window::showProfile ()
{
    QMenu menu ( this );
    menu.addAction (
        actionIcon ( "headphones" ),
        service->connected () ? QStringLiteral ( "Spotify 账户与连接" ) : QStringLiteral ( "连接 Spotify" ),
        this,
        [ this ]
        {
            play.connection ().showSpotifySettings ( this );
        }
    );
    menu.addAction (
        actionIcon ( "settings" ),
        QStringLiteral ( "设置" ),
        this,
        [ this ]
        {
            showPreferences ();
        }
    );
    menu.addAction (
        actionIcon ( "info" ),
        QStringLiteral ( "关于 Astra Lyrics" ),
        this,
        [ this ]
        {
            QMessageBox::about (
                this,
                "Astra Lyrics",
                QStringLiteral (
                    "Astra Lyrics %1\n独立的 Spotify 歌词伴侣\n\n本机媒体会话、Spotify "
                    "Connect、Soloist、逐字歌词、桌面歌词与灵动词岛。音频由所连接的播放器播放。"
                )
                    .arg ( QCoreApplication::applicationVersion () )
            );
        }
    );
    menu.exec ( account->mapToGlobal ( QPoint ( 0, account->height () ) ) );
}

void Window::showMenu ( QPoint at, int selected, bool context )
{
    QMenu      menu ( this );
    const bool canCopy = selected >= 0 && selected < play.document ().lines.size ();
    if ( !currentUri.isEmpty () )
    {
        const SpotifyItem song{ play.title (), play.artist (), {}, currentUri };
        menu.addAction (
            actionIcon ( "folder-plus" ),
            QStringLiteral ( "添加当前歌曲到歌单" ),
            this,
            [ this, song ]
            {
                library->editPlaylist ( song );
            }
        );
    }
    if ( context )
    {
        menu.addAction (
            actionIcon ( "pencil-line" ),
            QStringLiteral ( "打开曲目管理\tCtrl+E" ),
            this,
            [ this, selected ]
            {
                showEditor ( selected );
            }
        );
        menu.addAction ( actionIcon ( "info" ), QStringLiteral ( "歌曲信息" ), this, &Window::showTrackInfo );
        menu.addAction ( actionIcon ( "clock-3" ), QStringLiteral ( "调整歌词时间轴" ), this, &Window::showTiming );
        if ( canCopy )
        {
            auto line = play.document ().lines[ selected ];
            menu.addAction (
                actionIcon ( "copy" ),
                QStringLiteral ( "复制这一行" ),
                this,
                [ line ]
                {
                    QApplication::clipboard ()->setText (
                        line.text + ( line.translation.isEmpty () ? QString () : "\n" + line.translation )
                    );
                }
            );
            menu.addAction (
                actionIcon ( "upload" ),
                QStringLiteral ( "分享歌词" ),
                this,
                [ this, selected ]
                {
                    showShare ( selected );
                }
            );
        }
        menu.addSeparator ();
    }
    else
    {
        menu.addAction ( actionIcon ( "house" ), QStringLiteral ( "主页\tCtrl+3" ), this, &Window::showHome );
        menu.addAction (
            actionIcon ( "list-ordered" ),
            QStringLiteral ( "播放队列\tCtrl+J" ),
            this,
            &Window::showQueue
        );
        menu.addAction (
            actionIcon ( "disc-3" ),
            QStringLiteral ( "收藏的专辑" ),
            savedAlbums,
            &QAbstractButton::click
        );
        menu.addAction (
            actionIcon ( "picture-in-picture-2" ),
            QStringLiteral ( "正在播放与同步歌词\tCtrl+4" ),
            this,
            &Window::toggleSidebar
        );
        menu.addAction (
            actionIcon ( "mic" ),
            QStringLiteral ( "Spotify 歌词\tCtrl+1" ),
            this,
            [ this ]
            {
                showSong ( false );
            }
        );
        menu.addAction (
            actionIcon ( "audio-lines" ),
            QStringLiteral ( "Apple Music 歌词\tCtrl+2" ),
            this,
            [ this ]
            {
                showSong ( true );
            }
        );
        menu.addAction (
            actionIcon ( "expand" ),
            isFullScreen () ? QStringLiteral ( "退出全屏\tF11" ) : QStringLiteral ( "全屏\tF11" ),
            this,
            &Window::enterFullscreen
        );
        menu.addSeparator ();
        for ( int i = 0; i < 3; ++i )
        {
            auto* f    = ensureFloating ( i );
            auto* item = menu.addAction (
                f->windowTitle () + "\t" + shortcuts[ i == 2 ? 3 : i ]->key ().toString (),
                this,
                [ this, i ]
                {
                    toggleFloating ( i );
                }
            );
            item->setCheckable ( true );
            item->setChecked ( f->isVisible () );
            if ( f->isLocked () )
                menu.addAction (
                    actionIcon ( "lock-open" ),
                    QStringLiteral ( "解锁" ) + f->windowTitle (),
                    this,
                    [ f ]
                    {
                        f->lock ( false );
                    }
                );
        }
        menu.addSeparator ();
        menu.addAction (
            actionIcon ( "headphones" ),
            QStringLiteral ( "跟随 Spotify" ),
            this,
            [ this ]
            {
                play.setFollow ( true );
                showHome ();
                holdingHome = false;
                if ( play.track ().available )
                    showSong ( previousSong == View::Apple );
            }
        );
        menu.addAction (
            actionIcon ( "cast" ),
            QStringLiteral ( "Spotify 账户与连接" ),
            this,
            [ this ]
            {
                play.connection ().showSpotifySettings ( this );
            }
        );
        menu.addAction (
            actionIcon ( "pencil-line" ),
            QStringLiteral ( "曲目管理\tCtrl+E" ),
            this,
            [ this ]
            {
                showEditor ();
            }
        );
    }
    menu.addAction ( actionIcon ( "search" ), QStringLiteral ( "搜索歌词\tCtrl+L" ), this, &Window::searchLyrics );
    menu.addAction (
        actionIcon ( "folder-open" ),
        QStringLiteral ( "导入歌词\tCtrl+O" ),
        this,
        [ this ]
        {
            chooseLyrics ();
        }
    );
    auto* files = menu.addMenu ( actionIcon ( "file-text" ), QStringLiteral ( "歌词与封面" ) );
    files->addAction (
        QStringLiteral ( "单独预览歌词\tCtrl+Shift+O" ),
        this,
        [ this ]
        {
            chooseLyrics ( 3 );
        }
    );
    files
        ->addAction (
            QStringLiteral ( "添加翻译" ),
            this,
            [ this ]
            {
                chooseLyrics ( 1 );
            }
        )
        ->setEnabled ( !play.document ().lines.isEmpty () );
    files
        ->addAction (
            QStringLiteral ( "添加注音或罗马音" ),
            this,
            [ this ]
            {
                chooseLyrics ( 2 );
            }
        )
        ->setEnabled ( !play.document ().lines.isEmpty () );
    files->addAction (
        QStringLiteral ( "更换本次封面" ),
        this,
        [ this ]
        {
            chooseLyrics ( 4 );
        }
    );
    files
        ->addAction (
            QStringLiteral ( "重新查找本地歌词" ),
            this,
            [ this ]
            {
                play.lookup ( true );
                scheduleLookup ();
            }
        )
        ->setEnabled ( play.track ().available );
    files->addAction ( QStringLiteral ( "导出歌词\tCtrl+S" ), this, &Window::saveLyrics )
        ->setEnabled ( !play.document ().lines.isEmpty () );
    files
        ->addAction (
            QStringLiteral ( "分享歌词\tCtrl+Shift+S" ),
            this,
            [ this ]
            {
                showShare ();
            }
        )
        ->setEnabled ( !play.document ().lines.isEmpty () );
    files->addAction (
        QStringLiteral ( "打开静音示例" ),
        this,
        [ this ]
        {
            openSample ();
        }
    );
    auto* advanced = menu.addMenu ( actionIcon ( "sliders-horizontal" ), QStringLiteral ( "高级" ) );
    advanced->addAction (
        QStringLiteral ( "热键管理器" ),
        this,
        [ this ]
        {
            showPreferences ( 3 );
        }
    );
    advanced->addAction ( QStringLiteral ( "重置窗口位置" ), this, &Window::resetWindows );
    menu.addAction (
        actionIcon ( "settings" ),
        QStringLiteral ( "设置\tCtrl+," ),
        this,
        [ this ]
        {
            showPreferences ();
        }
    );
    if ( !context )
        menu.addAction ( actionIcon ( "x" ), QStringLiteral ( "退出" ), this, &Window::close );
    menu.exec ( at );
}

void Window::showDevices ()
{
    if ( !service->connected () )
    {
        play.connection ().showSpotifySettings ( this );
        return;
    }
    if ( !deviceMenu )
        deviceMenu = new QMenu ( this );
    deviceMenu->clear ();
    deviceMenu->addAction ( QStringLiteral ( "正在获取 Spotify 设备…" ) )->setEnabled ( false );
    deviceMenu->popup ( connectTool->mapToGlobal ( QPoint{ 0, -44 } ) );
    service->devices ();
}

void Window::showTiming ()
{
    QDialog dialog ( this );
    dialog.setObjectName ( "timingDialog" );
    dialog.setWindowTitle ( QStringLiteral ( "歌词时间轴" ) );
    dialog.setMinimumWidth ( 398 );
    auto* layout = new QVBoxLayout ( &dialog );
    layout->setContentsMargins ( 23, 22, 23, 21 );
    layout->setSpacing ( 15 );
    auto* title = textLabel ( play.title (), 19, QFont::DemiBold );
    layout->addWidget ( title );
    auto* explanation = textLabel ( QStringLiteral ( "正值让歌词提前，负值让歌词延后。可直接按 [ 和 ] 微调。" ) );
    layout->addWidget ( explanation );
    auto* row      = new QHBoxLayout;
    int   previous = play.offset ();
    auto* box      = spin ( -60000, 60000, previous, " ms", 100 );
    box->setObjectName ( "trackOffset" );
    auto* minus = new QPushButton ( QStringLiteral ( "延后 0.1 秒" ) );
    auto* plus  = new QPushButton ( QStringLiteral ( "提前 0.1 秒" ) );
    auto* reset = new QPushButton ( QStringLiteral ( "重置" ) );
    row->addWidget ( minus );
    row->addWidget ( box, 1 );
    row->addWidget ( plus );
    row->addWidget ( reset );
    layout->addLayout ( row );
    const auto id = play.identity ();
    connect (
        box,
        &QSpinBox::valueChanged,
        &dialog,
        [ this, id ] ( int ms )
        {
            if ( play.identity () == id )
                play.setOffset ( ms );
        }
    );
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
    layout->addWidget ( dialogActions ( dialog ) );
    connect ( &play, &Playback::trackChanged, &dialog, &QDialog::reject );
    if ( dialog.exec () != QDialog::Accepted )
    {
        if ( play.identity () == id )
            play.setOffset ( previous );
        else if ( !id.isEmpty () )
            prefs.setValue ( "songs/" + QString::fromLatin1 ( QUrl::toPercentEncoding ( id ) ) + "/offset", previous );
    }
    else
        noticeOffset ();
}

void Window::showPreferences ( int tab )
{
    QDialog dialog ( this );
    dialog.setObjectName ( "preferences" );
    dialog.setWindowTitle ( QStringLiteral ( "Astra Lyrics 设置" ) );
    dialog.resize ( 575, 510 );
    auto* v = new QVBoxLayout ( &dialog );
    v->setContentsMargins ( 19, 16, 19, 18 );
    v->setSpacing ( 14 );
    auto* tabs = new QTabWidget;
    tabs->setObjectName ( "settingsTabs" );
    v->addWidget ( tabs );
    auto addTab = [ & ] ( const QString& title )
    {
        auto* page = new QWidget;
        auto* form = new QFormLayout ( page );
        form->setVerticalSpacing ( 12 );
        form->setHorizontalSpacing ( 16 );
        form->setFieldGrowthPolicy ( QFormLayout::AllNonFixedFieldsGrow );
        tabs->addTab ( page, title );
        return form;
    };
    auto* visual = addTab ( QStringLiteral ( "歌词" ) );
    auto* font   = new QFontComboBox;
    font->setCurrentFont ( textFont ( 16, QFont::Normal, look.family ) );
    auto* size = spin ( 20, 74, look.size, " px" );
    size->setObjectName ( "lyricSize" );
    auto* fontRow = new QHBoxLayout;
    fontRow->addWidget ( font, 1 );
    fontRow->addWidget ( size );
    visual->addRow ( QStringLiteral ( "字体与字号" ), fontRow );
    auto* theme = combo (
        { QStringLiteral ( "跟随专辑封面" ),
            QStringLiteral ( "薄荷绿" ),
            QStringLiteral ( "桑葚紫" ),
            QStringLiteral ( "深海蓝" ),
            QStringLiteral ( "石墨灰" ) },
        look.theme
    );
    theme->setObjectName ( "theme" );
    visual->addRow ( QStringLiteral ( "歌词背景" ), theme );
    auto* align =
        combo ( { QStringLiteral ( "靠左" ), QStringLiteral ( "居中" ), QStringLiteral ( "靠右" ) }, look.alignment );
    visual->addRow ( QStringLiteral ( "文本对齐" ), align );
    auto* translate = check ( QStringLiteral ( "显示已有的翻译" ), look.translate );
    auto* ruby      = check ( QStringLiteral ( "显示注音或罗马音" ), look.phonetic );
    auto* words     = check ( QStringLiteral ( "逐字高亮" ), look.words );
    auto* motion    = check ( QStringLiteral ( "滚动与动态背景" ), look.animate );
    auto* duet      = check ( QStringLiteral ( "对唱视图" ), look.duet );
    auto* harmony   = check ( QStringLiteral ( "背景人声" ), look.showHarmony );
    auto* light     = check ( QStringLiteral ( "主页浅色模式" ), look.light );
    visual->addRow ( translate, ruby );
    visual->addRow ( words, motion );
    visual->addRow ( duet, harmony );
    visual->addRow ( light );
    auto* preview = textLabel ( QStringLiteral ( "随风经过的每一行" ), 24, QFont::Bold );
    preview->setAlignment ( Qt::AlignCenter );
    preview->setMinimumHeight ( 51 );
    visual->addRow ( preview );
    auto updateSample = [ & ]
    {
        preview->setFont ( textFont ( qMin ( 36, size->value () ), QFont::Bold, font->currentFont ().family () ) );
    };
    connect ( font, &QFontComboBox::currentFontChanged, &dialog, updateSample );
    connect ( size, &QSpinBox::valueChanged, &dialog, updateSample );

    auto*  floatingOpts = addTab ( QStringLiteral ( "悬浮窗" ) );
    auto*  desktopSize  = spin ( 16, 80, look.floatingSize, " px" );
    auto*  transparency = spin ( 0, 100, look.transparency, " %", 5 );
    auto*  tint         = new QPushButton;
    QColor selected     = look.desktopColor;
    auto   drawTint     = [ & ]
    {
        tint->setText ( selected.name ().toUpper () );
        tint->setStyleSheet (
            "QPushButton {background:" + selected.name ()
            + ";color:" + ( selected.lightnessF () > .52 ? "black" : "white" ) + ";}"
        );
    };
    drawTint ();
    connect (
        tint,
        &QPushButton::clicked,
        &dialog,
        [ & ]
        {
            auto color = QColorDialog::getColor ( selected, &dialog, QStringLiteral ( "已演唱部分的颜色" ) );
            if ( color.isValid () )
            {
                selected = color;
                drawTint ();
            }
        }
    );
    floatingOpts->addRow ( QStringLiteral ( "桌面字号" ), desktopSize );
    floatingOpts->addRow ( QStringLiteral ( "背景透明度" ), transparency );
    floatingOpts->addRow ( QStringLiteral ( "高亮颜色" ), tint );
    std::array<QCheckBox*, 3> startup;
    for ( int i = 0; i < 3; ++i )
    {
        auto* f      = ensureFloating ( i );
        startup[ i ] = check (
            QStringLiteral ( "启动时显示" ) + f->windowTitle (),
            prefs.value ( "float/" + f->key () + "/startup", false ).toBool ()
        );
        auto* reset = new QPushButton ( QStringLiteral ( "重置位置" ) );
        connect (
            reset,
            &QPushButton::clicked,
            &dialog,
            [ f ]
            {
                f->lock ( false );
                f->relocate ( true );
            }
        );
        floatingOpts->addRow ( startup[ i ], reset );
    }
    floatingOpts->addRow ( textLabel (
        QStringLiteral (
            "拖动可调整位置，滚轮可调字号或宽度。锁定后可在主菜单或系统托盘中解锁。任务栏歌词停靠在桌面工作区下缘。"
        ),
        13
    ) );

    auto* source = addTab ( QStringLiteral ( "连接与匹配" ) );
    auto* login  = new QPushButton (
        service->connected () ? QStringLiteral ( "管理 Spotify 账户" ) : QStringLiteral ( "连接 Spotify" )
    );
    login->setObjectName ( "spotifySettings" );
    connect (
        login,
        &QPushButton::clicked,
        &dialog,
        [ this, &dialog ]
        {
            play.connection ().showSpotifySettings ( &dialog );
        }
    );
    source->addRow ( QStringLiteral ( "Spotify Web API" ), login );
    source->addRow ( textLabel (
        QStringLiteral (
            "默认跟随本机媒体会话。登录后可使用 Spotify 搜索、音乐库和设备控制，部分操作取决于账户与设备权限。"
        ),
        13
    ) );
    auto* location = new QLineEdit ( prefs.value ( "lyrics/folder" ).toString () );
    location->setObjectName ( "lyricsFolder" );
    location->setCursorPosition ( 0 );
    location->setPlaceholderText ( QStringLiteral ( "音乐目录下的 Lyrics 文件夹" ) );
    auto* browse = new QPushButton ( QStringLiteral ( "选择" ) );
    connect (
        browse,
        &QPushButton::clicked,
        &dialog,
        [ location, &dialog ]
        {
            auto path =
                QFileDialog::getExistingDirectory ( &dialog, QStringLiteral ( "本地歌词目录" ), location->text () );
            if ( !path.isEmpty () )
                location->setText ( path );
        }
    );
    auto* dirRow = new QHBoxLayout;
    dirRow->setSpacing ( 7 );
    dirRow->addWidget ( location, 1 );
    dirRow->addWidget ( browse );
    source->addRow ( QStringLiteral ( "本地歌词" ), dirRow );
    auto* automatic = check (
        QStringLiteral ( "本地没有歌词时，自动匹配同步歌词" ),
        prefs.value ( "lyrics/online", false ).toBool ()
    );
    automatic->setObjectName ( "onlineLookup" );
    source->addRow ( automatic );
    auto* autoSources = new Sources;
    autoSources->setObjectName ( "autoSources" );
    autoSources->setOrder ( Sources::read ( prefs, true ) );
    autoSources->setEnabled ( automatic->isChecked () );
    connect ( automatic, &QCheckBox::toggled, autoSources, &QWidget::setEnabled );
    source->addRow ( QStringLiteral ( "自动优先级" ), autoSources );
    auto* manualSources = new Sources;
    manualSources->setObjectName ( "manualSources" );
    manualSources->setOrder ( Sources::read ( prefs, false ) );
    source->addRow ( QStringLiteral ( "手动优先级" ), manualSources );
    source->addRow ( textLabel (
        QStringLiteral (
            "从左到右选择来源，选“关闭”可跳过。自动匹配会发送当前 Spotify "
            "曲目的歌名、艺人和时长。手动搜索只发送输入的内容。"
        ),
        13
    ) );
    auto* follow = new QPushButton ( QStringLiteral ( "恢复跟随本机播放" ) );
    connect (
        follow,
        &QPushButton::clicked,
        &dialog,
        [ this ]
        {
            play.setFollow ( true );
            holdingHome = false;
        }
    );
    source->addRow ( follow );

    auto*             keys  = addTab ( QStringLiteral ( "快捷键" ) );
    const QStringList names = {
        QStringLiteral ( "桌面歌词" ),
        QStringLiteral ( "灵动词岛" ),
        QStringLiteral ( "重置窗口" ),
        QStringLiteral ( "任务栏歌词" )
    };
    std::array<QKeySequenceEdit*, 4> editors;
    for ( int i = 0; i < 4; ++i )
    {
        editors[ i ] = new QKeySequenceEdit ( shortcuts[ i ]->key () );
#if QT_VERSION >= QT_VERSION_CHECK( 6, 5, 0 )
        editors[ i ]->setMaximumSequenceLength ( 1 );
#endif
        keys->addRow ( names[ i ], editors[ i ] );
    }
    auto* global = check ( QStringLiteral ( "在其他应用中也可使用上述快捷键" ), look.globalKeys );
#ifdef Q_OS_WIN
    keys->addRow ( global );
#else
    global->setParent ( &dialog );
    global->hide ();
    keys->addRow ( textLabel ( QStringLiteral ( "桌面环境由系统管理全局快捷键。以下组合在主窗口内生效。" ), 13 ) );
#endif
    keys->addRow ( textLabel (
        QStringLiteral (
            "空格 播放或暂停     ← / → 跳转 5 秒     [ / ] 校时\nCtrl+1 歌词     Ctrl+2 Apple Music 歌词     F11 "
            "全屏\nCtrl+O 导入     Ctrl+E 编辑     Ctrl+S 导出     Ctrl+L 搜索"
        ),
        13
    ) );
    tabs->setCurrentIndex ( qBound ( 0, tab, tabs->count () - 1 ) );
    v->addWidget ( dialogActions ( dialog ) );
    if ( dialog.exec () != QDialog::Accepted )
        return;
    if ( font->currentFont ().family () != textFont ( 16, QFont::Normal, look.family ).family () )
        look.family = font->currentFont ().family ();
    look.size         = size->value ();
    look.theme        = theme->currentIndex ();
    look.alignment    = align->currentIndex ();
    look.light        = light->isChecked ();
    look.translate    = translate->isChecked ();
    look.phonetic     = ruby->isChecked ();
    look.words        = words->isChecked ();
    look.animate      = motion->isChecked ();
    look.duet         = duet->isChecked ();
    look.showHarmony  = harmony->isChecked ();
    look.floatingSize = desktopSize->value ();
    look.transparency = transparency->value ();
    look.desktopColor = selected;
    look.globalKeys   = global->isChecked ();
    for ( int i = 0; i < 3; ++i )
        prefs.setValue ( "float/" + floating[ i ]->key () + "/startup", startup[ i ]->isChecked () );
    QSet<QString> taken;
    bool          valid = true;
    for ( auto* e : editors )
    {
        const auto k = e->keySequence ().toString ();
        if ( e->keySequence ().count () > 1 || ( !k.isEmpty () && taken.contains ( k ) ) )
            valid = false;
        taken.insert ( k );
    }
    if ( valid )
        for ( int i = 0; i < 4; ++i )
            prefs.setValue ( QString ( "keys/%1" ).arg ( i ), editors[ i ]->keySequence ().toString () );
    else
        toastText ( QStringLiteral ( "快捷键重复或包含多个组合，已保留原快捷键" ) );
    prefs.setValue ( "lyrics/folder", location->text ().trimmed () );
    autoSources->save ( prefs, true );
    manualSources->save ( prefs, false );
    prefs.setValue ( "lyrics/online", automatic->isChecked () && !autoSources->order ().isEmpty () );
    applyLook ();
    configureGlobalKeys ();
    if ( play.mode () == Playback::Mode::Follow && play.track ().available && play.document ().lines.isEmpty () )
        play.lookup ();
    scheduleLookup ();
}

void Window::showTrackInfo ()
{
    QDialog dialog ( this );
    dialog.setWindowTitle ( QStringLiteral ( "歌曲信息" ) );
    dialog.setMinimumWidth ( 385 );
    auto* v = new QVBoxLayout ( &dialog );
    v->setContentsMargins ( 23, 20, 23, 20 );
    v->setSpacing ( 13 );
    if ( !album.isNull () )
    {
        auto* pic = new QLabel;
        pic->setAlignment ( Qt::AlignCenter );
        pic->setPixmap ( QPixmap::fromImage ( coverSquare ( album, 212 ) ) );
        v->addWidget ( pic );
    }
    v->addWidget ( textLabel ( play.title (), 23, QFont::Bold ) );
    auto* form = new QFormLayout;
    auto  row  = [ & ] ( QString name, QString value )
    {
        if ( value.isEmpty () )
            return;
        auto* l = textLabel ( value );
        l->setTextInteractionFlags ( Qt::TextSelectableByMouse );
        form->addRow ( name, l );
    };
    row ( QStringLiteral ( "艺人" ), play.artist () );
    row ( QStringLiteral ( "专辑" ), play.album () );
    row ( QStringLiteral ( "来源" ), play.sourceText () );
    row ( QStringLiteral ( "时长" ), clockText ( play.duration () ) );
    row ( QStringLiteral ( "歌词" ), play.lyricPath () );
    row ( QStringLiteral ( "歌词来源" ), play.lyricSource () );
    const auto& doc = play.document ();
    row (
        QStringLiteral ( "同步" ),
        doc.lines.isEmpty () ? QStringLiteral ( "暂未匹配" )
        : doc.hasWords ()    ? QStringLiteral ( "逐字" )
        : doc.timed          ? QStringLiteral ( "逐行" )
                             : QStringLiteral ( "纯文本" )
    );
    row (
        QStringLiteral ( "时间轴" ),
        QStringLiteral ( "文件 %1 ms    校正 %2 ms" ).arg ( doc.offset ).arg ( play.offset () )
    );
    v->addLayout ( form );
    auto* finish = new QPushButton ( QStringLiteral ( "完成" ) );
    finish->setDefault ( true );
    connect ( finish, &QPushButton::clicked, &dialog, &QDialog::accept );
    v->addWidget ( finish );
    dialog.exec ();
}
} // namespace Lyrics
