#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTranslator>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#ifdef __MINGW32__
extern "C" { int _dowildcard = 0; }
#endif
#endif

int main(int argc, char **argv)
{
#ifdef Q_OS_WIN
    // MinGW can replace non-ACP characters with '?' and expand them as
    // wildcards before main. Both narrow argv and argc may already be wrong.
    QStringList original;
    int n=0;
    auto wide=CommandLineToArgvW(GetCommandLineW(),&n);
    if (!wide) return 1;
    for (int i=0;i<n;++i) original.append(QString::fromWCharArray(wide[i]));
    LocalFree(wide);
    const int split=int(original.indexOf("--",1));
    int count=split<0 ? n : split;
    QList<QByteArray> encoded;
    QList<char *> qtArgs;
    encoded.reserve(count);
    for (int i=0;i<count;++i) {
        encoded.append(original.at(i).toLocal8Bit());
        qtArgs.append(encoded.last().data());
    }
    qtArgs.append(nullptr);
    QApplication app(count,qtArgs.data());
#else
    QApplication app(argc,argv);
#endif
    QCoreApplication::setOrganizationName("AstraSuite");
    QCoreApplication::setApplicationName("AstraLyrics");
    QCoreApplication::setApplicationVersion("1.2.0");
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
#ifdef Q_OS_WIN
    // Qt compacts argv when it consumes -style, -platform, etc. Recover the
    // matching wide strings, keeping everything after -- literal for the CLI.
    QStringList arguments;
    for (int i=0,j=0;i<count;++i) {
        while (j<encoded.size() && encoded.at(j).constData()!=qtArgs.at(i)) ++j;
        if (j>=encoded.size()) return 1;
        arguments.append(original.at(j++));
    }
    if (split>=0) arguments.append(original.mid(split));
    cli.process(arguments);
#else
    cli.process(app);
#endif
    const auto path=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(path);
    Lyrics::Window window(QDir(path).absoluteFilePath("preferences.ini"));
    window.begin(cli.isSet("follow") ? QStringList() : cli.positionalArguments(),cli.isSet("demo"));
    if (cli.isSet("desktop")) window.showFloating(0);
    if (cli.isSet("island")) window.showFloating(1);
    if (cli.isSet("dock")) window.showFloating(2);
    return app.exec();
}
