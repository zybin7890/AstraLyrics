#include "window.h"

#include <appstorage.h>
#include <cstdio>
#include <iterator>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTranslator>
#ifdef Q_OS_WIN
#include "spotifydesktop.h"
// clang-format off
#include <windows.h>
#include <shellapi.h>
#include <psapi.h>
// clang-format on
#ifdef __MINGW32__
extern "C"
{
    int _dowildcard = 0;
}
#endif

// Qt initializes these three mapped libraries on the way to the first frame.
// Batch the cold page reads. The loader can fault them in normally if ignored.
static void prepareQtPages ()
{
    constexpr const wchar_t* names[] = { L"Qt6Core.dll", L"Qt6Gui.dll", L"Qt6Widgets.dll" };
    WIN32_MEMORY_RANGE_ENTRY ranges[ std::size ( names ) ];
    ULONG_PTR                count   = 0;
    const auto               process = GetCurrentProcess ();
    for ( const auto* name : names )
    {
        const auto module = GetModuleHandleW ( name );
        MODULEINFO info{};
        if ( module && GetModuleInformation ( process, module, &info, sizeof ( info ) ) )
            ranges[ count++ ] = { info.lpBaseOfDll, info.SizeOfImage };
    }
    if ( count )
        PrefetchVirtualMemory ( process, count, ranges, 0 );
}
#endif

int main ( int argc, char** argv )
{
#ifdef Q_OS_LINUX
    if ( argc == 2 && ( qstrcmp ( argv[ 1 ], "--version" ) == 0 || qstrcmp ( argv[ 1 ], "-v" ) == 0 ) )
    {
        std::puts ( "AstraLyrics " ASTRA_LYRICS_VERSION );
        return 0;
    }
#endif
#ifdef Q_OS_WIN
    prepareQtPages ();
    // MinGW can replace non-ACP characters with '?' and expand them as
    // wildcards before main. Both narrow argv and argc may already be wrong.
    QStringList original;
    int         n    = 0;
    auto        wide = CommandLineToArgvW ( GetCommandLineW (), &n );
    if ( !wide )
        return 1;
    for ( int i = 0; i < n; ++i )
        original.append ( QString::fromWCharArray ( wide[ i ] ) );
    LocalFree ( wide );
    const int         split = int ( original.indexOf ( "--", 1 ) );
    int               count = split < 0 ? n : split;
    QList<QByteArray> encoded;
    QList<char*>      qtArgs;
    encoded.reserve ( count );
    for ( int i = 0; i < count; ++i )
    {
        encoded.append ( original.at ( i ).toLocal8Bit () );
        qtArgs.append ( encoded.last ().data () );
    }
    // Select the app's existing style before Qt creates a Windows style plugin.
    char style[] = "-style=Fusion";
    qtArgs.insert ( 1, style );
    ++count;
    qtArgs.append ( nullptr );
    QApplication app ( count, qtArgs.data () );
#else
    QApplication app ( argc, argv );
#endif
    QCoreApplication::setOrganizationName ( "AstraSuite" );
    QCoreApplication::setApplicationName ( "AstraLyrics" );
    QCoreApplication::setApplicationVersion ( ASTRA_LYRICS_VERSION );
    QApplication::setApplicationDisplayName ( "Astra Lyrics" );
    QApplication::setWindowIcon ( QIcon ( ":/astra/app.png" ) );
    const auto appDir       = QCoreApplication::applicationDirPath ();
    const auto translations = appDir + "/translations";
    // The memory overload borrows its input. Keep the mapping alive past the translator.
    QFile       catalog ( translations + "/qtbase_zh_CN.qm" );
    QTranslator system;
    bool        loaded = false;
#ifdef Q_OS_WIN
    if ( catalog.open ( QIODevice::ReadOnly ) )
    {
        const qint64 bytes = catalog.size ();
        if ( bytes > 0 && bytes <= INT_MAX )
            if ( auto* data = catalog.map ( 0, bytes ) )
                loaded = system.load ( data, int ( bytes ), translations );
    }
#endif
    if ( loaded || system.load ( "qtbase_zh_CN", translations ) )
        app.installTranslator ( &system );
    Lyrics::applyPalette ();
    QCommandLineParser cli;
    cli.setApplicationDescription ( QStringLiteral ( "Astra Lyrics · Spotify 歌词伴侣" ) );
    cli.addHelpOption ();
    cli.addVersionOption ();
    cli.addOption ( { "demo", QStringLiteral ( "打开原创静音歌词示例" ) } );
    cli.addOption ( { "follow", QStringLiteral ( "直接跟随正在播放的媒体" ) } );
    cli.addOption ( { "desktop", QStringLiteral ( "显示桌面歌词" ) } );
    cli.addOption ( { "island", QStringLiteral ( "显示灵动词岛" ) } );
    cli.addOption ( { "dock", QStringLiteral ( "显示任务栏歌词浮窗" ) } );
    cli.addPositionalArgument (
        "lyrics",
        QStringLiteral ( "本地歌词，另可指定译文和注音" ),
        "[lyrics] [translation] [phonetic]"
    );
#ifdef Q_OS_WIN
    // Qt compacts argv when it consumes -style, -platform, etc. Recover the
    // matching wide strings, keeping everything after -- literal for the CLI.
    QStringList arguments;
    for ( int i = 0, j = 0; i < count; ++i )
    {
        if ( qtArgs.at ( i ) == style )
            continue;
        while ( j < encoded.size () && encoded.at ( j ).constData () != qtArgs.at ( i ) )
            ++j;
        if ( j >= encoded.size () )
            return 1;
        arguments.append ( original.at ( j++ ) );
    }
    if ( split >= 0 )
        arguments.append ( original.mid ( split ) );
    cli.process ( arguments );
#else
    cli.process ( app );
#endif
    const auto path = AppStorage::configure ( appDir );
    QDir ().mkpath ( path );
    const auto preferences = QDir ( path ).absoluteFilePath ( "preferences.ini" );
#ifdef Q_OS_WIN
    if ( cli.positionalArguments ().isEmpty () && !cli.isSet ( "demo" ) && !cli.isSet ( "desktop" )
         && !cli.isSet ( "island" ) && !cli.isSet ( "dock" ) )
        return Lyrics::runSpotifyDesktop ( preferences );
#endif
    Lyrics::Window window ( preferences );
    window.begin ( cli.isSet ( "follow" ) ? QStringList () : cli.positionalArguments (), cli.isSet ( "demo" ) );
    if ( cli.isSet ( "desktop" ) )
        window.showFloating ( 0 );
    if ( cli.isSet ( "island" ) )
        window.showFloating ( 1 );
    if ( cli.isSet ( "dock" ) )
        window.showFloating ( 2 );
    return app.exec ();
}
