#include "soloist.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

QWidget* Soloist::settingsPage ( QWidget* parent )
{
    auto* page = new QWidget ( parent );
    auto* box  = new QVBoxLayout ( page );
    box->setContentsMargins ( 1, 16, 1, 1 );
    box->setSpacing ( 12 );
    auto label = [ page ] ( const QString& text )
    {
        auto* l = new QLabel ( text, page );
        l->setTextFormat ( Qt::PlainText );
        l->setWordWrap ( true );
        return l;
    };
    auto button = [ page ] ( const QString& id, const QString& text )
    {
        auto* b = new QPushButton ( text, page );
        b->setObjectName ( id );
        b->setAutoDefault ( false );
        b->setCursor ( Qt::PointingHandCursor );
        return b;
    };
    auto* title = label ( "Spotify Soloist" );
    title->setObjectName ( "title" );
    box->addWidget ( title );
    auto* help = label (
        "请先用官方程序运行 soloist setup-api-key 保存密钥，再选择程序文件。首次使用时，在 Spotify "
        "设备列表中选择下方设备完成配对。"
    );
    box->addWidget ( help );

    const auto saved = savedConfig ();
    auto*      row   = new QHBoxLayout;
    auto*      path  = new QLineEdit ( QDir::toNativeSeparators ( saved.program ), page );
    path->setObjectName ( "soloistPath" );
    path->setAccessibleName ( "Soloist 程序路径" );
    path->setPlaceholderText ( "选择本机的 Soloist 可执行文件" );
    auto* browse = button ( "soloistBrowse", "浏览…" );
    row->addWidget ( path, 1 );
    row->addWidget ( browse );
    box->addLayout ( row );
    connect (
        browse,
        &QPushButton::clicked,
        page,
        [ page, path ]
        {
#ifdef Q_OS_WIN
            const QString filter = "Spotify Soloist (*.exe)";
#else
            const QString filter = "Spotify Soloist (*)";
#endif
            const auto file = QFileDialog::getOpenFileName ( page, "选择 Soloist 程序", path->text (), filter );
            if ( !file.isEmpty () )
                path->setText ( QDir::toNativeSeparators ( file ) );
        }
    );
    auto* form = new QFormLayout;
    form->setHorizontalSpacing ( 12 );
    form->setVerticalSpacing ( 9 );
    auto* device = new QLineEdit ( saved.device, page );
    device->setObjectName ( "soloistDevice" );
    device->setMaxLength ( 80 );
    auto* port = new QLineEdit ( page );
    port->setObjectName ( "soloistPort" );
    port->setValidator ( new QIntValidator ( 1, 65535, port ) );
    port->setPlaceholderText ( "留空自动发现，或输入本机端口" );
    if ( saved.port )
        port->setText ( QString::number ( saved.port ) );
    form->addRow ( "设备名称", device );
    form->addRow ( "本机端口", port );
    box->addLayout ( form );
    auto* launch = new QCheckBox ( "需要时自动启动 Soloist，退出本应用时一并关闭", page );
    launch->setObjectName ( "soloistLaunch" );
    launch->setStyleSheet (
        "QCheckBox {color:#e2e6e9;font-size:14px;spacing:9px;} QCheckBox:disabled {color:#92999f;}"
    );
    launch->setChecked ( saved.launch );
    auto sync = [ = ]
    {
        const bool automatic = port->text ().trimmed ().isEmpty ();
        launch->setEnabled ( automatic );
        device->setEnabled ( automatic && launch->isChecked () );
    };
    connect ( port, &QLineEdit::textChanged, page, sync );
    connect ( launch, &QCheckBox::toggled, page, sync );
    sync ();
    box->addWidget ( launch );
    auto* tip =
        label ( "优先复用现有实例。自行启动时请加 --ws 127.0.0.1:0。程序只连接本机，不读取或保存 Soloist 密钥。" );
    tip->setStyleSheet ( "color:#abb3bb; font-size:13px;" );
    box->addWidget ( tip );
    auto* state = label ( {} );
    state->setObjectName ( "soloistState" );
    state->setMinimumHeight ( 42 );
    state->setStyleSheet ( "background:#222c2a;border-radius:10px;color:#9fe4c1;padding:8px 12px;font-size:13px;" );
    box->addWidget ( state );
    box->addStretch ();
    auto* actions = new QHBoxLayout;
    actions->setSpacing ( 7 );
    auto* download = button ( "soloistDownload", "官方下载" );
    auto* guide    = button ( "soloistHelp", "配对指南" );
    auto* off      = button ( "soloistDisable", "停用" );
    auto* on       = button ( "soloistEnable", "启用并连接" );
    on->setStyleSheet ( "QPushButton { background:#39df78; color:#071c0e; } QPushButton:hover {background:#58f394;}" );
    auto* finish = button ( "soloistDone", "完成" );
    actions->addWidget ( download );
    actions->addWidget ( guide );
    actions->addStretch ();
    actions->addWidget ( off );
    actions->addWidget ( on );
    actions->addWidget ( finish );
    box->addLayout ( actions );
    auto refresh = [ this, state, on, off ] ( const QString& message )
    {
        state->setText (
            message.isEmpty () ? QStringLiteral ( "默认关闭。使用 Soloist 需要自行安装官方程序。" ) : message
        );
        off->setVisible ( enabled () );
        on->setText ( enabled () ? QStringLiteral ( "重新连接" ) : QStringLiteral ( "启用并连接" ) );
    };
    connect ( this, &Soloist::statusChanged, page, refresh );
    refresh ( status () );
    connect (
        download,
        &QPushButton::clicked,
        page,
        []
        {
            QDesktopServices::openUrl (
                QUrl ( "https://developer.spotify.com/personal/documentation/soloist/reference/downloads-and-updates" )
            );
        }
    );
    connect (
        guide,
        &QPushButton::clicked,
        page,
        []
        {
            QDesktopServices::openUrl (
                QUrl ( "https://developer.spotify.com/personal/documentation/soloist/concepts/authentication" )
            );
        }
    );
    connect ( off, &QPushButton::clicked, this, &Soloist::disable );
    connect (
        on,
        &QPushButton::clicked,
        page,
        [ =, this ]
        {
            if ( !port->text ().isEmpty () && !port->hasAcceptableInput () )
            {
                state->setText ( "端口应为 1 至 65535，留空可自动发现。" );
                return;
            }
            Config c;
            c.program = QDir::fromNativeSeparators ( path->text ().trimmed () );
            if ( !device->text ().trimmed ().isEmpty () )
                c.device = device->text ().trimmed ();
            c.port   = port->text ().toInt ();
            c.launch = launch->isEnabled () && launch->isChecked ();
            configure ( c );
        }
    );
    connect (
        finish,
        &QPushButton::clicked,
        page,
        [ page ]
        {
            if ( auto* dialog = qobject_cast<QDialog*> ( page->window () ) )
                dialog->accept ();
        }
    );
    return page;
}
