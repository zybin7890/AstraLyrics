#include "mediabackend.h"
#include "soloist.h"

#include <atomic>
#include <cstdio>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QtTest/QTest>

// The test executable doubles as an isolated ctl fixture. Its children only
// exchange synthetic JSON via stdin-free pipes and files in a temporary path.
namespace
{
std::atomic_bool fallback{ false };
class LocalFixture final : public media::Backend
{
public:
    MediaTrack sample ( QString& ) override
    {
        MediaTrack t;
        if ( fallback )
        {
            t.source    = "Test fallback";
            t.title     = "Local";
            t.available = true;
            t.playing   = true;
        }
        return t;
    }
    bool send ( media::Request ) override
    {
        return false;
    }
};
const QString uri = "spotify:track:abcABC0123456789abcdef";
QString       location ( const QString& name )
{
    return QDir ( qEnvironmentVariable ( "ASTRA_SOLOIST_TEST_ROOT" ) ).filePath ( name );
}
bool put ( const QString& name, const QByteArray& data )
{
    QSaveFile out ( location ( name ) );
    return out.open ( QIODevice::WriteOnly ) && out.write ( data ) == data.size () && out.commit ();
}
QByteArray read ( const QString& name )
{
    QFile f ( location ( name ) );
    return f.open ( QIODevice::ReadOnly ) ? f.readAll () : QByteArray{};
}
QJsonObject entity ( const QString& title )
{
    const QJsonObject artist{
        { "entity",
            QJsonObject{ { "decorations", QJsonObject{ { "identity", QJsonObject{ { "name", "Astra Studio" } } } } } } }
    };
    const QJsonObject parent{
        { "entity",
            QJsonObject{
                { "uri", "spotify:album:abcABC0123456789abcdef" },
                { "decorations", QJsonObject{ { "identity", QJsonObject{ { "name", "Sea" } } } } }
            } }
    };
    const QJsonObject fields{
        { "identity", QJsonObject{ { "name", title } } },
        { "playback", QJsonObject{ { "duration_ms", 212000 } } },
        { "creators", QJsonArray{ artist } },
        { "parent", parent }
    };
    return { { "uri", uri }, { "entity_type", "track" }, { "decorations", fields } };
}
QJsonObject position ( qint64 ms, bool running = true )
{
    return {
        { "position_ms", ms },
        { "timestamp_ms", QDateTime::currentMSecsSinceEpoch () },
        { "speed", running ? 1.25 : 0. }
    };
}
QJsonObject state ( QString title = "Lighthouse", bool running = true )
{
    QJsonObject actions;
    for (
        const auto key : { "play", "pause", "seek", "skip_next", "skip_prev", "shuffle", "set_repeat", "add_to_queue" }
    )
        actions.insert ( key, QJsonObject{} );
    return {
        { "type", "playback_state" },
        { "status", running ? "playing" : "paused" },
        { "is_active", true },
        { "item", entity ( title ) },
        { "position", position ( 3600, running ) },
        { "available_actions", actions },
        { "volume", 43 },
        { "options", QJsonObject{ { "shuffle", false }, { "repeat", "off" } } }
    };
}
bool inject ( const QJsonObject& event )
{
    return put ( "event", QJsonDocument ( event ).toJson ( QJsonDocument::Compact ) );
}
void print ( const QJsonObject& event, bool trace = false )
{
    const auto prefix = trace ? QByteArray::number ( QDateTime::currentMSecsSinceEpoch () ) + " " : QByteArray{};
    const auto data   = prefix + QJsonDocument ( event ).toJson ( QJsonDocument::Compact ) + "\n";
    fwrite ( data.constData (), 1, size_t ( data.size () ), stdout );
    fflush ( stdout );
}
int fixture ( QStringList args )
{
    QFile file ( location ( "calls" ) );
    if ( !file.open ( QIODevice::Append ) )
        return 1;
    file.write ( args.join ( "|" ).toUtf8 () + "\n" );
    file.close ();
    if ( args.first () == "--device-name" )
    {
        if ( read ( "mode" ) == "expired" )
            return 10;
        if ( args.size () != 4 || args[ 2 ] != "--ws" || args[ 3 ] != "127.0.0.1:0" )
            return 1;
        if ( !put ( "ws.addr", "127.0.0.1\n" ) || !put ( "ws.port", "37731\n" ) )
            return 1;
        return QCoreApplication::exec ();
    }
    if ( args.takeFirst () != "ctl" )
        return 1;
    if ( args.first () == "--ws" )
    {
        args.removeFirst ();
        const auto endpoint = args.takeFirst ();
        if ( endpoint != "127.0.0.1:37731" && endpoint != "127.0.0.1:45441" )
            return 2;
    }
    else if ( args.first () != "status" )
        return 1;
    const auto op = args.takeFirst ();
    if ( op == "status" )
        return ( read ( "ws.port" ).isEmpty () && read ( "mode" ) != "manual" ) ? 2 : 0;
    if ( op == "trace" )
    {
        fputs ( "unrecognized\n125 not_json\n", stdout );
        const bool login = read ( "mode" ) != "pair";
        print (
            { { "type", "auth_state" },
                { "logged_in", login },
                { "is_active", login },
                { "device_name", "Astra Fixture" } },
            true
        );
        if ( login && read ( "mode" ) != "snapshot" )
            print ( state (), true );
        QTimer check;
        QObject::connect (
            &check,
            &QTimer::timeout,
            &check,
            []
            {
                const auto event = read ( "event" );
                if ( event.isEmpty () || !QFile::remove ( location ( "event" ) ) )
                    return;
                print ( QJsonDocument::fromJson ( event ).object (), true );
            }
        );
        check.start ( 20 );
        return QCoreApplication::exec ();
    }
    if ( op == "now" && args == QStringList{ "--json" } )
        print ( state () );
    else if ( op == "queue" && args == QStringList{ "50", "--json" } )
    {
        const QJsonObject entry{ { "source", "queue" }, { "item", entity ( "Shores" ) } };
        print ( { { "type", "queue_changed" }, { "upcoming", QJsonArray{ entry, entry } } } );
    }
    else if ( op == "pause" )
        inject ( state ( "Lighthouse", false ) );
    else if ( op == "play" )
        inject ( state ( args.isEmpty () ? "Lighthouse" : "Selected" ) );
    else if ( op == "next" )
        inject ( state ( "Next" ) );
    else if ( op == "prev" )
        inject ( state ( "Previous" ) );
    else if ( op == "seek" )
    {
        if ( args.first () == "9047" )
            return 3;
        inject ( { { "type", "position_sync" }, { "position", position ( args.first ().toLongLong () ) } } );
    }
    else if ( op == "volume" )
        inject ( { { "type", "volume_changed" }, { "volume", args.first ().toInt () } } );
    else if ( op != "shuffle" && op != "repeat" && op != "add-to-queue" )
        return 1;
    return 0;
}
} // namespace

// Satisfy the native-backend dependency from this test object before linking
// the static library. No SMTC or MPRIS session is opened during these tests.
std::unique_ptr<media::Backend> media::makeBackend ()
{
    return std::make_unique<LocalFixture> ();
}

class SoloistTest final : public QObject
{
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> temp;
    void                           screenshot ( QWidget* widget, const QString& name )
    {
        const auto folder = qEnvironmentVariable ( "ASTRA_LYRICS_CAPTURE" );
        if ( folder.isEmpty () )
            return;
        QCoreApplication::processEvents ();
        QVERIFY ( QDir ().mkpath ( folder ) );
        QVERIFY ( widget->grab ().save ( QDir ( folder ).filePath ( name + ".png" ) ) );
    }
    void settings ( MediaFollow& follow, bool enable, bool already = false )
    {
        bool visited = false;
        QTimer::singleShot (
            65,
            this,
            [ & ]
            {
                auto* panel = qobject_cast<QDialog*> ( QApplication::activeModalWidget () );
                QVERIFY ( panel );
                const auto close = qScopeGuard (
                    [ panel ]
                    {
                        panel->reject ();
                    }
                );
                auto* tabs = panel->findChild<QTabWidget*> ( "spotifyPages" );
                QVERIFY ( tabs );
                QTest::mouseClick (
                    tabs->tabBar (),
                    Qt::LeftButton,
                    Qt::NoModifier,
                    tabs->tabBar ()->tabRect ( 1 ).center ()
                );
                QCOMPARE ( tabs->currentIndex (), 1 );
                auto* path   = panel->findChild<QLineEdit*> ( "soloistPath" );
                auto* port   = panel->findChild<QLineEdit*> ( "soloistPort" );
                auto* device = panel->findChild<QLineEdit*> ( "soloistDevice" );
                auto* launch = panel->findChild<QCheckBox*> ( "soloistLaunch" );
                auto* apply  = panel->findChild<QPushButton*> ( "soloistEnable" );
                auto* off    = panel->findChild<QPushButton*> ( "soloistDisable" );
                auto* status = panel->findChild<QLabel*> ( "soloistState" );
                QVERIFY ( path && port && launch && device && apply && off && status );
                if ( enable && !already )
                {
                    screenshot ( panel, "22-soloist" );
                    QVERIFY ( path->text ().isEmpty () && !launch->isChecked () );
                    port->setText ( "4312" );
                    QVERIFY ( !launch->isEnabled () );
                    port->clear ();
                    QTest::mouseClick ( apply, Qt::LeftButton );
                    QVERIFY ( status->text ().contains ( "可执行文件" ) );
                    QVERIFY ( read ( "calls" ).isEmpty () );
                    path->setText ( QCoreApplication::applicationFilePath () );
                    QTest::mouseClick ( launch, Qt::LeftButton, Qt::NoModifier, QPoint ( 7, launch->height () / 2 ) );
                    QVERIFY ( launch->isChecked () && device->isEnabled () );
                    device->setText ( "Astra Fixture" );
                }
                if ( already )
                    QVERIFY ( off->isVisible () );
                QTest::mouseClick ( enable ? apply : off, Qt::LeftButton );
                visited = true;
            }
        );
        follow.showSpotifySettings ( nullptr );
        QVERIFY ( visited );
    }
private slots:
    void init ()
    {
        temp = std::make_unique<QTemporaryDir> ();
        QVERIFY ( temp->isValid () );
        QSettings::setDefaultFormat ( QSettings::IniFormat );
        QSettings::setPath ( QSettings::IniFormat, QSettings::UserScope, temp->path () );
        QVERIFY ( QSettings ().fileName ().startsWith ( temp->path () ) );
        const auto markers = temp->filePath ( "soloist/data" );
        QVERIFY ( QDir ().mkpath ( markers ) );
        qputenv ( "ASTRA_SOLOIST_TEST_ROOT", markers.toUtf8 () );
        qputenv ( "LOCALAPPDATA", temp->path ().toUtf8 () );
        qputenv ( "STATE_DIRECTORY", markers.toUtf8 () );
        fallback = false;
    }
    void lifecycle ()
    {
        MediaFollow follow;
        auto*       api = follow.spotify ();
        MediaTrack  latest;
        SpotifyPage queue;
        int         volume = -1;
        connect (
            &follow,
            &MediaFollow::updated,
            this,
            [ & ] ( const MediaTrack& v )
            {
                latest = v;
            }
        );
        connect (
            api,
            &SpotifyClient::pageReady,
            this,
            [ & ] ( const SpotifyPage& page )
            {
                queue = page;
            }
        );
        connect (
            api,
            &SpotifyClient::playbackOptions,
            this,
            [ & ] ( int v, bool, const QString& )
            {
                volume = v;
            }
        );
        QSignalSpy errors ( api, &SpotifyClient::errorOccurred ), added ( api, &SpotifyClient::enqueued );
        follow.setEnabled ( true );
        QTest::qWait ( 120 );
        QVERIFY ( read ( "calls" ).isEmpty () );
        QVERIFY ( !api->connected () && !api->soloistActive () );
        settings ( follow, true );
        QTRY_VERIFY_WITH_TIMEOUT ( latest.available, 5500 );
        QVERIFY ( api->soloistActive () );
        QCOMPARE ( latest.source, QString ( "Spotify Soloist" ) );
        QCOMPARE ( latest.title, QString ( "Lighthouse" ) );
        QCOMPARE ( latest.artist, QString ( "Astra Studio" ) );
        QCOMPARE ( latest.album, QString ( "Sea" ) );
        QCOMPARE ( latest.speed, 1.25 );
        QCOMPARE ( latest.uri, uri );
        QVERIFY ( latest.canToggle && latest.canSeek && latest.canNext && latest.canPrevious );
        QCOMPARE ( volume, 43 );
        const qint64 pos = latest.position;
        QTRY_VERIFY_WITH_TIMEOUT ( latest.position > pos + 150, 1200 );
        settings ( follow, true, true );
        QCOMPARE ( read ( "calls" ).count ( "--device-name|Astra Fixture|--ws|127.0.0.1:0" ), 1 );
        QCOMPARE ( read ( "calls" ).count ( "|trace\n" ), 1 );
        QCOMPARE ( read ( "calls" ).count ( "|now|" ), 0 );
        follow.togglePlayback ();
        QTRY_VERIFY ( !latest.playing && latest.available );
        follow.togglePlayback ();
        QTRY_VERIFY ( latest.playing );
        follow.next ();
        QTRY_COMPARE ( latest.title, QString ( "Next" ) );
        follow.previous ();
        QTRY_COMPARE ( latest.title, QString ( "Previous" ) );
        follow.seek ( 52000 );
        QTRY_VERIFY ( latest.position >= 52000 );
        follow.seek ( 9047 );
        QTRY_COMPARE ( errors.size (), 1 );
        api->setVolume ( 73 );
        QTRY_COMPARE ( volume, 73 );
        api->setShuffle ( true );
        api->setRepeat ( "context" );
        api->enqueue ( uri );
        QTRY_COMPARE ( added.size (), 1 );
        QCOMPARE ( read ( "calls" ).count ( "|add-to-queue|" ), 1 );
        QVERIFY ( read ( "calls" ).contains ( "|shuffle|on\n" ) && read ( "calls" ).contains ( "|repeat|context\n" ) );
        api->queue ();
        QTRY_COMPARE ( queue.items.size (), 2 );
        QCOMPARE ( queue.items.first ().title, QString ( "Shores" ) );
        QCOMPARE ( queue.current.title, QString ( "Previous" ) );
        api->play ( uri );
        QTRY_COMPARE ( latest.title, QString ( "Selected" ) );
        follow.setEnabled ( false );
        follow.setEnabled ( true );
        QTRY_VERIFY ( latest.available );
        QCOMPARE ( read ( "calls" ).count ( "|trace\n" ), 1 );
        fallback = true;
        QTest::qWait ( 930 );
        QCOMPARE ( latest.source, QString ( "Spotify Soloist" ) );
        QVERIFY ( inject ( { { "type", "device_changed" }, { "is_active", false } } ) );
        QTRY_COMPARE ( latest.title, QString ( "Local" ) );
        QVERIFY ( !api->soloistActive () );
        settings ( follow, false, true );
        QVERIFY ( !QSettings ().value ( "Soloist/enabled" ).toBool () );
        QVERIFY ( !read ( "calls" ).contains ( "api-key" ) );
        follow.setEnabled ( false );
    }
    void reuse ()
    {
        QVERIFY ( put ( "mode", "snapshot" ) );
        QProcess server;
        server.start (
            QCoreApplication::applicationFilePath (),
            { "--device-name", "External", "--ws", "127.0.0.1:0" }
        );
        const auto finish = qScopeGuard (
            [ & ]
            {
                server.kill ();
                server.waitForFinished ( 1800 );
            }
        );
        QTRY_VERIFY ( !read ( "ws.port" ).isEmpty () );
        Soloist player;
        player.configure ( { QCoreApplication::applicationFilePath (), "Existing", 0, true } );
        QTRY_VERIFY ( player.snapshot ().available );
        QCOMPARE ( read ( "calls" ).count ( "--device-name" ), 1 );
        QCOMPARE ( read ( "calls" ).count ( "|now|--json" ), 1 );
        player.disable ();
        QCOMPARE ( server.state (), QProcess::Running );
    }
    void localOnly ()
    {
        QVERIFY ( put ( "ws.addr", "0.0.0.0" ) );
        QVERIFY ( put ( "ws.port", "37731" ) );
        Soloist player;
        player.configure ( { QCoreApplication::applicationFilePath (), "Fixture", 0, true } );
        QVERIFY ( player.status ().contains ( "回环" ) );
        QVERIFY ( read ( "calls" ).isEmpty () );
        player.configure ( { QCoreApplication::applicationFilePath (), "Fixture", 45441, true } );
        QTRY_VERIFY ( player.snapshot ().available );
        QVERIFY ( read ( "calls" ).contains ( "ctl|--ws|127.0.0.1:45441|status" ) );
        QVERIFY ( !read ( "calls" ).contains ( "--device-name" ) );
        QVERIFY ( !QSettings ().value ( "Soloist/launch" ).toBool () );
        player.disable ();
    }
    void expired ()
    {
        QVERIFY ( put ( "mode", "expired" ) );
        Soloist player;
        player.configure ( { QCoreApplication::applicationFilePath (), "Fixture", 0, true } );
        QTRY_VERIFY ( player.status ().contains ( "过期" ) );
        QCOMPARE ( read ( "calls" ).count ( "--device-name" ), 1 );
        QVERIFY ( !player.active () );
    }
    void pairingAndRestore ()
    {
        QVERIFY ( put ( "mode", "pair" ) );
        QVERIFY ( put ( "ws.addr", "127.0.0.1" ) );
        QVERIFY ( put ( "ws.port", "37731" ) );
        {
            Soloist player;
            player.configure ( { QCoreApplication::applicationFilePath (), "Test", 0, false } );
            QTRY_VERIFY ( player.status ().contains ( "完成配对" ) );
            QVERIFY ( !player.active () );
            player.next ();
            QVERIFY ( !read ( "calls" ).contains ( "|next" ) );
            QVERIFY ( inject ( { { "type", "auth_state" }, { "logged_in", true }, { "is_active", false } } ) );
            QTRY_VERIFY ( player.status ().contains ( "已配对" ) );
            QVERIFY ( !player.active () );
            QVERIFY ( inject ( { { "type", "device_changed" }, { "is_active", true } } ) );
            QTRY_VERIFY ( player.active () );
            auto restricted                   = state ();
            restricted[ "available_actions" ] = QJsonObject{};
            QVERIFY ( inject ( restricted ) );
            QTRY_VERIFY ( player.snapshot ().available );
            QVERIFY ( !player.snapshot ().canSeek && !player.snapshot ().canNext );
            player.next ();
            QVERIFY ( !read ( "calls" ).contains ( "|next" ) );
            QSignalSpy changed ( &player, &Soloist::queueChanged );
            QVERIFY ( inject ( { { "type", "queue_changed" }, { "upcoming", QJsonArray{} } } ) );
            QTRY_COMPARE ( changed.count (), 1 );
            QVERIFY ( inject ( { { "type", "auth_state" }, { "logged_in", false }, { "is_active", false } } ) );
            QTRY_VERIFY ( !player.active () );
            QVERIFY ( !player.snapshot ().available );
        }
        QVERIFY ( put ( "mode", "restored" ) );
        Soloist restored;
        restored.restore ();
        restored.restore ();
        QTRY_VERIFY ( restored.snapshot ().available );
        QCOMPARE ( read ( "calls" ).count ( "|trace\n" ), 2 );
        QVERIFY ( !read ( "calls" ).contains ( "--device-name" ) );
        restored.disable ();
    }
};
int main ( int argc, char** argv )
{
    if ( argc > 1 && qEnvironmentVariableIsSet ( "ASTRA_SOLOIST_TEST_ROOT" ) )
    {
        QCoreApplication app ( argc, argv );
        return fixture ( app.arguments ().mid ( 1 ) );
    }
    QApplication app ( argc, argv );
    app.setOrganizationName ( "AstraSuiteTests" );
    app.setApplicationName ( "SoloistTest" );
    SoloistTest test;
    return QTest::qExec ( &test, argc, argv );
}
#include "test_soloist.moc"
