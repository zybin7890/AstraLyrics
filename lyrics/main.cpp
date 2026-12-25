#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTranslator>

int main(int argc, char **argv)
{
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("AstraSuite");
    QCoreApplication::setApplicationName("AstraLyrics");
    QCoreApplication::setApplicationVersion("1.0.0");
    QApplication::setApplicationDisplayName("Astra Lyrics");
    QThreadPool::globalInstance()->start([] { Lyrics::Playback::sampleCover(); });
    QApplication::setWindowIcon(QIcon(":/astra/app.png"));
    QTranslator system;
    if (system.load("qtbase_zh_CN",QCoreApplication::applicationDirPath()+"/translations")) app.installTranslator(&system);
    Lyrics::applyPalette();
    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("Astra Lyrics · Spotify 歌词伴侣"));
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOption({"demo",QStringLiteral("打开原创静音歌词示例")});
    cli.addOption({"follow",QStringLiteral("直接跟随正在播放的媒体")});
    cli.addOption({"desktop",QStringLiteral("显示桌面歌词")});
    cli.addOption({"island",QStringLiteral("显示灵动词岛")});
    cli.addOption({"dock",QStringLiteral("显示任务栏歌词浮窗")});
    cli.addPositionalArgument("lyrics",QStringLiteral("本地歌词，另可指定译文和注音"),"[lyrics] [translation] [phonetic]");
    cli.process(app);
    const auto path=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(path);
    Lyrics::Window window(QDir(path).absoluteFilePath("preferences.ini"));
    window.begin(cli.isSet("follow") ? QStringList() : cli.positionalArguments(),cli.isSet("demo"));
    if (cli.isSet("desktop")) window.showFloating(0);
    if (cli.isSet("island")) window.showFloating(1);
    if (cli.isSet("dock")) window.showFloating(2);
    return app.exec();
}
