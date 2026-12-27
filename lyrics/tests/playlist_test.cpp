#include "playlistdialog.h"
#include "surface.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>
#include <utility>

using namespace Lyrics;
namespace
{
using State                    = PlaylistWriter::State;
using ItemAction               = PlaylistWriter::ItemAction;
const auto        account      = QStringLiteral ( "fixture-account" );
const auto        privateScope = QStringLiteral ( "playlist-modify-private" );
const auto        publicScope  = QStringLiteral ( "playlist-modify-public" );
const auto        playlist     = QStringLiteral ( "spotify:playlist:" ) + QString ( 22, 'X' );
const auto        second       = QStringLiteral ( "spotify:playlist:" ) + QString ( 22, 'B' );
const auto        song         = SpotifyItem{ "蓝色公路", "北岸工作室", {}, "spotify:track:" + QString ( 22, 'T' ) };
const QJsonObject profile{ { "id", "sample-user" }, { "account_id", account } };
const QJsonObject added{ { "snapshot_id", "version-two" } };
bool              hasInk ( const QPushButton* button, QColor expected, QIcon::Mode mode = QIcon::Normal )
{
    const auto image  = button->icon ().pixmap ( 24, 24, mode ).toImage ();
    int        pixels = 0;
    for ( int y = 0; y < image.height (); ++y )
        for ( int x = 0; x < image.width (); ++x )
        {
            const auto pixel = image.pixelColor ( x, y );
            if ( pixel.alpha () < 160 )
                continue;
            if ( qAbs ( pixel.red () - expected.red () ) > 5 || qAbs ( pixel.green () - expected.green () ) > 5
                 || qAbs ( pixel.blue () - expected.blue () ) > 5 )
                return false;
            ++pixels;
        }
    return pixels > 5;
}
QJsonObject target ( QString title, QString uri, bool published, bool mine = true, bool shared = false )
{
    return {
        { "name", title },
        { "uri", uri },
        { "public", published },
        { "collaborative", shared },
        { "owner", QJsonObject{ { "id", mine ? "sample-user" : "other" } } },
        { "items", QJsonObject{ { "total", 27 } } }
    };
}
QJsonObject shelf ()
{
    return {
        { "offset", 0 },
        { "items",
            QJsonArray{
                target ( "雨后的街道", playlist, false ),
                target ( "沿海公路", second, true ),
                target ( "不可编辑", "spotify:playlist:" + QString ( 22, 'R' ), true, false ),
                target ( "协作 · 夜行列车", "spotify:playlist:" + QString ( 22, 'K' ), false, false, true ),
                target ( "午后收音机", "spotify:playlist:" + QString ( 22, 'Q' ), false )
            } }
    };
}
QJsonObject details ( bool published = false, bool mine = true, bool shared = false )
{
    auto data = target ( "沿海公路 · 夜航歌单", playlist, published, mine, shared );
    data.insert ( "snapshot_id", "version-one" );
    data.insert ( "description", "从山谷到海岸，适合出发时听。" );
    data.insert ( "items", QJsonObject{ { "total", 56 } } );
    return data;
}
SpotifyItem occurrence ()
{
    auto selected     = song;
    selected.position = 52;
    return selected;
}
QJsonObject page ( int offset = 0, QString uri = {}, bool more = false )
{
    QJsonArray rows;
    if ( !uri.isEmpty () )
        rows.append ( QJsonObject{ { "item", QJsonObject{ { "uri", uri } } } } );
    return {
        { "offset", offset },
        { "items", rows },
        { "total", offset + int ( rows.size () ) + int ( more ) },
        { "next", more ? "ignored" : "" }
    };
}
QJsonObject removalPage ( int offset, int count, int total, int selected = 52, int duplicate = -1 )
{
    QJsonArray rows;
    for ( int i = offset; i < offset + count; ++i )
    {
        const auto uri = i == selected || i == duplicate
                           ? song.uri
                           : "spotify:track:" + QString::number ( i ).rightJustified ( 22, '0' );
        rows.append ( QJsonObject{ { "is_local", false }, { "item", QJsonObject{ { "uri", uri } } } } );
    }
    return {
        { "offset", offset },
        { "total", total },
        { "items", rows },
        { "next", offset + count < total ? QJsonValue ( "untrusted" ) : QJsonValue ( QJsonValue::Null ) }
    };
}
struct Fixture
{
    QByteArray               method;
    QString                  path, scope, requested, identity;
    int                      requests = 0, posts = 0, prompts = 0;
    QSet<QString>            approved;
    QJsonObject              body;
    PlaylistWriter::Reply    pending;
    PlaylistWriter::Approval waiting;
    PlaylistWriter::Backend  api ()
    {
        return {
            [ this ] (
                const QByteArray&     verb,
                const QString&        p,
                const QJsonObject&    data,
                const QString&        grant,
                PlaylistWriter::Reply reply
            )
            {
                QVERIFY ( !pending );
                method  = verb;
                path    = p;
                scope   = grant;
                body    = data;
                pending = std::move ( reply );
                ++requests;
                if ( !data.isEmpty () )
                    ++posts;
            },
            [ this ] ( const QString& grant, const QString& user, PlaylistWriter::Approval approve )
            {
                QVERIFY ( !waiting );
                ++prompts;
                requested = grant;
                identity  = user;
                waiting   = std::move ( approve );
            },
            [ this ] ( const QString& grant, const QString& )
            {
                return approved.contains ( grant );
            }
        };
    }
    void answer ( const QJsonObject& response, const QString& error = {}, bool uncertain = false )
    {
        QVERIFY ( pending );
        std::exchange ( pending, {} ) ( response, error, uncertain );
    }
    void authorize ( const QString& error = {} )
    {
        QVERIFY ( waiting );
        if ( error.isEmpty () )
            approved.insert ( requested );
        std::exchange ( waiting, {} ) ( error );
    }
    void ready ()
    {
        QCOMPARE ( path, "/me" );
        answer ( profile );
        QCOMPARE ( path, "/me/playlists?limit=50&offset=0" );
        answer ( shelf () );
    }
    void open ( QJsonObject data, bool move = false, QString selected = song.uri )
    {
        QCOMPARE ( path, "/me" );
        answer ( profile );
        QCOMPARE ( method, "GET" );
        QVERIFY ( path.startsWith ( "/playlists/" + playlist.section ( ':', 2 ) + "?fields=" ) );
        QVERIFY ( path.contains ( "snapshot_id" ) );
        QVERIFY ( scope.isEmpty () );
        answer ( data );
        if ( move )
        {
            QCOMPARE ( method, "GET" );
            QVERIFY ( path.contains ( "/items?limit=1&offset=52&" ) );
            auto slot       = page ( 52, selected );
            slot[ "total" ] = 56;
            answer ( slot );
        }
        QCOMPARE ( prompts, 0 );
        QCOMPARE ( posts, 0 );
    }
};
} // namespace

class PlaylistTest final : public QObject
{
    Q_OBJECT
    const QString captures = qEnvironmentVariable ( "ASTRA_LYRICS_CAPTURE" );
    void          snapshot ( QWidget& panel, const QString& name )
    {
        QCoreApplication::processEvents ();
        if ( captures.isEmpty () )
            return;
        QVERIFY ( QDir ().mkpath ( captures ) );
        QVERIFY ( panel.grab ().save ( QDir ( captures ).filePath ( name + ".png" ) ) );
    }
    void click ( QWidget& panel, const QString& name )
    {
        auto* b = panel.findChild<QPushButton*> ( name );
        QVERIFY ( b && b->isVisible () && b->isEnabled () );
        QVERIFY ( panel.rect ().contains ( QRect ( b->mapTo ( &panel, QPoint ( 0, 0 ) ), b->size () ) ) );
        QTest::mouseClick ( b, Qt::LeftButton );
        QCoreApplication::processEvents ();
    }
private slots:
    void initTestCase ()
    {
        QCoreApplication::setApplicationName ( "AstraPlaylistTest" );
        applyPalette ();
    }
    void dialogButtons ()
    {
        for ( bool preview : { false, true } )
        {
            QDialog     dialog;
            QVBoxLayout layout ( &dialog );
            auto*       box = dialogActions ( dialog, preview ? "在主窗口中应用" : "应用" );
            layout.addWidget ( box );
            dialog.resize ( 354, 80 );
            dialog.show ();
            QVERIFY ( QTest::qWaitForWindowExposed ( &dialog ) );
            auto* accept = box->button ( QDialogButtonBox::Ok );
            auto* cancel = box->button ( QDialogButtonBox::Cancel );
            QVERIFY ( accept && cancel );
            QVERIFY ( hasInk ( accept, QColor ( "#113c30" ) ) );
            QVERIFY ( hasInk ( cancel, QColor ( "#f6faf8" ) ) );
            QCOMPARE ( accept->size (), cancel->size () );
            QVERIFY ( dialog.width () <= 354 && accept->width () >= accept->sizeHint ().width () );
            accept->setFocus ();
            QVERIFY ( accept->isDefault () );
            QTest::keyClick ( &dialog, preview ? Qt::Key_Escape : Qt::Key_Return );
            QVERIFY ( !dialog.isVisible () );
            QCOMPARE ( dialog.result (), int ( preview ? QDialog::Rejected : QDialog::Accepted ) );
        }
    }
    void destinationsAndDuplicate ()
    {
        Fixture        f;
        PlaylistWriter writer ( f.api () );
        writer.loadMore ();
        writer.loadMore ();
        QCOMPARE ( f.requests, 1 );
        f.ready ();
        QCOMPARE ( writer.targets ().size (), 4 );
        QCOMPARE ( writer.targets ()[ 2 ].shared, true );
        QCOMPARE ( f.prompts, 0 );
        writer.add ( "spotify:playlist:" + QString ( 22, 'R' ), song.uri );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( f.requests, 2 );
        writer.add ( playlist, song.uri );
        QVERIFY ( f.path.startsWith ( "/playlists/" + QString ( 22, 'X' ) + "/items?limit=100&offset=0&" ) );
        QCOMPARE ( f.scope, QString () );
        f.answer ( page ( 0, QStringLiteral ( "spotify:track:" ) + QString ( 22, 'J' ), true ) );
        QTRY_VERIFY ( f.pending != nullptr );
        QVERIFY ( f.path.contains ( "/items?limit=100&offset=1&" ) );
        f.answer ( page ( 1, song.uri ) );
        QCOMPARE ( writer.state (), State::Duplicate );
        QCOMPARE ( f.prompts, 0 );
        QCOMPARE ( f.posts, 0 );
        writer.add ( playlist, song.uri );
        f.answer ( { { "offset", 0 }, { "items", QJsonArray{} }, { "total", 8 } } );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( f.prompts, 0 );
        QCOMPARE ( f.posts, 0 );
    }
    void interruptedAndRejected ()
    {
        Fixture        f;
        PlaylistWriter writer ( f.api () );
        writer.loadMore ();
        f.answer ( profile );
        f.answer ( {}, "Spotify 请求额度已用完，60 秒后重试。" );
        QCOMPARE ( writer.state (), State::Failed );
        QVERIFY ( writer.hasMore () );
        writer.loadMore ();
        auto batch      = shelf ();
        batch[ "next" ] = "ignore";
        f.answer ( batch );
        writer.loadMore ();
        QCOMPARE ( f.path, "/me/playlists?limit=50&offset=5" );
        f.answer ( { { "items", QJsonArray{} }, { "offset", 5 } } );
        QVERIFY ( !writer.hasMore () );
        writer.add ( second, song.uri );
        f.answer ( page () );
        QCOMPARE ( f.requested, publicScope );
        QCOMPARE ( f.identity, account );
        f.authorize ( "授权账户与当前 Spotify 账户不符，未写入歌单。" );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( f.posts, 0 );
        writer.add ( second, song.uri );
        f.answer ( page () );
        f.authorize ();
        QCOMPARE ( f.scope, publicScope );
        QCOMPARE ( f.path, "/playlists/" + QString ( 22, 'B' ) + "/items" );
        QCOMPARE ( f.body.value ( "uris" ).toArray (), QJsonArray{ song.uri } );
        f.answer ( {}, "没有该歌单的编辑权限。" );
        QCOMPARE ( writer.state (), State::Failed );
        writer.add ( second, song.uri );
        f.answer ( page () );
        f.answer ( added );
        QCOMPARE ( f.prompts, 2 );
        QCOMPARE ( writer.state (), State::Done );
        writer.add ( second, song.uri );
        QCOMPARE ( f.posts, 2 );
    }
    void lateCallbacks ()
    {
        Fixture f;
        {
            PlaylistWriter writer ( f.api () );
            writer.create ( "晚风", "", true );
            f.answer ( profile );
            QCOMPARE ( f.requested, publicScope );
            QCOMPARE ( f.posts, 0 );
        }
        f.authorize ();
        QCOMPARE ( f.posts, 0 );
        PlaylistWriter writer ( f.api () );
        writer.create ( "晚风", "", true );
        f.answer ( profile );
        QCOMPARE ( f.posts, 1 );
        f.answer ( {}, {}, true );
        QCOMPARE ( writer.state (), State::Uncertain );
        writer.create ( "晚风", "", true );
        QCOMPARE ( f.posts, 1 );
        QCOMPARE ( f.requests, 3 );
    }
    void ownershipAndStalePositions ()
    {
        for ( bool shared : { false, true } )
        {
            Fixture        f;
            PlaylistWriter writer ( f.api () );
            writer.manage ( playlist );
            f.open ( details ( false, false, shared ) );
            QCOMPARE ( writer.state (), State::Blocked );
            writer.revise ( "不能写", "", false );
            QCOMPARE ( f.prompts, 0 );
            QCOMPARE ( f.posts, 0 );
        }
        Fixture        missing;
        PlaylistWriter malformed ( missing.api () );
        malformed.manage ( playlist );
        auto incomplete = details ();
        incomplete.remove ( "snapshot_id" );
        missing.open ( incomplete );
        QCOMPARE ( malformed.state (), State::Failed );
        malformed.moveItem ( 0 );
        QCOMPARE ( missing.prompts, 0 );
        Fixture        wrong;
        PlaylistWriter shifted ( wrong.api () );
        shifted.manage ( playlist, occurrence () );
        wrong.open ( details (), true, "spotify:track:" + QString ( 22, 'Y' ) );
        QCOMPARE ( shifted.state (), State::Blocked );
        shifted.moveItem ( 1 );
        QCOMPARE ( wrong.posts, 0 );
        for ( bool moving : { false, true } )
        {
            Fixture        f;
            PlaylistWriter writer ( f.api () );
            writer.manage ( playlist, moving ? occurrence () : SpotifyItem{} );
            f.open ( details (), moving );
            if ( moving )
                writer.moveItem ( 0 );
            else
                writer.revise ( "新标题", "", false );
            f.authorize ();
            QCOMPARE ( f.method, "GET" );
            auto changed = details ();
            if ( moving )
                changed.insert ( "snapshot_id", "concurrent-version" );
            else
                changed.insert ( "description", "新简介" );
            f.answer ( changed );
            QCOMPARE ( writer.state (), State::Blocked );
            QCOMPARE ( f.posts, 0 );
            QVERIFY ( !writer.editable () );
        }
    }
    void ownedDetailsEditor ()
    {
        Fixture f;
        QWidget parent;
        parent.resize ( 390, 460 );
        PlaylistEditor panel ( &parent );
        PlaylistWriter writer ( f.api () );
        QSignalSpy     writes ( &writer, &PlaylistWriter::written );
        panel.setup ( writer, SpotifyItem{ "沿海公路 · 夜航歌单", {}, {}, playlist } );
        panel.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &panel ) );
        f.open ( details () );
        QVERIFY ( panel.width () <= 390 && panel.height () <= 460 );
        auto* name        = panel.findChild<QLineEdit*> ( "playlistName" );
        auto* description = panel.findChild<QPlainTextEdit*> ( "playlistDescription" );
        auto* submit      = panel.findChild<QPushButton*> ( "playlistSubmit" );
        QVERIFY ( name && description && submit && !submit->isEnabled () );
        QCOMPARE ( name->text (), details ().value ( "name" ).toString () );
        QCOMPARE ( description->toPlainText (), details ().value ( "description" ).toString () );
        snapshot ( panel, "details" );
        name->setText ( "   " );
        QVERIFY ( !submit->isEnabled () );
        name->setText ( "  海岸线与晚风  " );
        description->setPlainText ( QString ( 301, QChar ( 'z' ) ) );
        QVERIFY ( !submit->isEnabled () );
        description->clear ();
        click ( panel, "playlistPublic" );
        snapshot ( panel, "publish" );
        QVERIFY ( submit->text ().contains ( "公开" ) );
        auto* cancel = panel.findChild<QPushButton*> ( "playlistCancel" );
        QVERIFY ( cancel && hasInk ( cancel, QColor ( "#f6faf8" ) ) );
        QVERIFY ( hasInk ( submit, QColor ( "#092114" ) ) );
        QVERIFY (
            !submit->autoDefault () && submit->width () >= submit->sizeHint ().width () && panel.width () <= 390
        );
        QCOMPARE ( f.prompts, 0 );
        panel.activateWindow ();
        QTRY_VERIFY ( panel.isActiveWindow () );
        QTest::keyClick ( name, Qt::Key_Return, Qt::ControlModifier );
        QCOMPARE ( f.requested, privateScope );
        QCOMPARE ( f.identity, account );
        QCOMPARE ( f.posts, 0 );
        f.authorize ();
        QVERIFY ( f.path.contains ( "snapshot_id" ) );
        f.answer ( details () );
        QCOMPARE ( f.method, "PUT" );
        QCOMPARE ( f.path, "/playlists/" + playlist.section ( ':', 2 ) );
        const QJsonObject changes{ { "name", "海岸线与晚风" }, { "description", "" }, { "public", true } };
        QCOMPARE ( f.body, changes );
        QCOMPARE ( f.scope, privateScope );
        QTest::keyClick ( &panel, Qt::Key_Escape );
        QVERIFY ( panel.isVisible () );
        QCOMPARE ( f.posts, 1 );
        f.answer ( {} );
        QCOMPARE ( writes.count (), 1 );
        QCOMPARE ( writer.destination ().playlist.title, "海岸线与晚风" );
        QVERIFY ( writer.destination ().published );
        QCOMPARE ( panel.result (), int ( QDialog::Accepted ) );
    }
    void collaborativeAndFailedEdit ()
    {
        Fixture        f;
        PlaylistEditor panel;
        PlaylistWriter writer ( f.api () );
        panel.setup ( writer, SpotifyItem{ "沿海公路", {}, {}, playlist } );
        panel.show ();
        f.open ( details ( false, true, true ) );
        auto* publish = panel.findChild<QPushButton*> ( "playlistPublic" );
        QVERIFY ( publish && !publish->isEnabled () );
        writer.revise ( "不能公开", "", true );
        QCOMPARE ( f.prompts, 0 );
        auto* name = panel.findChild<QLineEdit*> ( "playlistName" );
        name->setText ( "新的标题" );
        snapshot ( panel, "collaborative" );
        click ( panel, "playlistSubmit" );
        f.authorize ( "授权账户与当前 Spotify 账户不符，未写入歌单。" );
        snapshot ( panel, "wrong-account" );
        QCOMPARE ( f.posts, 0 );
        click ( panel, "playlistSubmit" );
        f.authorize ();
        f.answer ( details ( false, true, true ) );
        const QJsonObject patch{ { "name", "新的标题" } };
        QCOMPARE ( f.body, patch );
        f.answer ( {}, "请求受限，60 秒后重试。" );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( name->text (), "新的标题" );
        QCOMPARE ( f.posts, 1 );
        click ( panel, "playlistCancel" );
    }
    void moveSingleOccurrence ()
    {
        Fixture f;
        QWidget parent;
        parent.resize ( 354, 460 );
        PlaylistEditor panel ( &parent );
        PlaylistWriter writer ( f.api () );
        panel.setup ( writer, SpotifyItem{ "沿海公路", {}, {}, playlist }, occurrence (), -1 );
        panel.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &panel ) );
        f.open ( details ( true ), true );
        QVERIFY ( panel.width () <= 354 && panel.height () <= 460 );
        auto* submit = panel.findChild<QPushButton*> ( "playlistSubmit" );
        QVERIFY ( submit && submit->isEnabled () );
        QCOMPARE ( panel.destination (), 51 );
        click ( panel, "playlistDown" );
        QVERIFY ( !submit->isEnabled () );
        click ( panel, "playlistFirst" );
        QCOMPARE ( panel.destination (), 0 );
        click ( panel, "playlistLast" );
        QCOMPARE ( panel.destination (), 55 );
        click ( panel, "playlistUp" );
        QCOMPARE ( panel.destination (), 54 );
        auto* pos = panel.findChild<QLineEdit*> ( "playlistPosition" );
        pos->setText ( "57" );
        QVERIFY ( !submit->isEnabled () );
        pos->setText ( "56" );
        snapshot ( panel, "move-narrow" );
        click ( panel, "playlistSubmit" );
        QCOMPARE ( f.requested, publicScope );
        f.authorize ();
        QCOMPARE ( f.method, "GET" );
        f.answer ( details ( true ) );
        QCOMPARE ( f.method, "PUT" );
        QCOMPARE ( f.path, "/playlists/" + playlist.section ( ':', 2 ) + "/items" );
        const QJsonObject expected{
            { "range_start", 52 },
            { "range_length", 1 },
            { "insert_before", 56 },
            { "snapshot_id", "version-one" }
        };
        QCOMPARE ( f.body, expected );
        writer.moveItem ( 13 );
        QCOMPARE ( f.posts, 1 );
        f.answer ( added );
        QCOMPARE ( writer.destination ().snapshot, "version-two" );
        QCOMPARE ( panel.result (), int ( QDialog::Accepted ) );
    }
    void uncertainMove ()
    {
        Fixture f;
        f.approved.insert ( privateScope );
        PlaylistEditor panel;
        PlaylistWriter writer ( f.api () );
        panel.setup ( writer, SpotifyItem{ "沿海公路", {}, {}, playlist }, occurrence () );
        panel.show ();
        f.open ( details (), true );
        click ( panel, "playlistFirst" );
        snapshot ( panel, "move-first" );
        click ( panel, "playlistSubmit" );
        f.answer ( details () );
        QCOMPARE ( f.body.value ( "insert_before" ).toInt ( -1 ), 0 );
        QCOMPARE ( f.body.value ( "range_start" ).toInt ( -1 ), 52 );
        QCOMPARE ( f.prompts, 0 );
        f.answer ( {} );
        QCOMPARE ( writer.state (), State::Uncertain );
        writer.moveItem ( 0 );
        QCOMPARE ( f.posts, 1 );
        QVERIFY ( !panel.findChild<QPushButton*> ( "playlistSubmit" )->isVisible () );
        snapshot ( panel, "uncertain" );
    }
    void removeUniqueTrack ()
    {
        Fixture f;
        QWidget parent;
        parent.resize ( 354, 460 );
        PlaylistEditor panel ( &parent );
        PlaylistWriter writer ( f.api () );
        QSignalSpy     written ( &writer, &PlaylistWriter::written );
        panel.setup ( writer, SpotifyItem{ "沿海公路", {}, {}, playlist }, occurrence (), 0, ItemAction::Remove );
        panel.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &panel ) );
        auto data       = details ( true );
        data[ "items" ] = QJsonObject{ { "total", 101 } };
        f.open ( data );
        QVERIFY ( f.path.contains ( "/items?limit=100&offset=0&" ) );
        f.answer ( removalPage ( 0, 100, 101 ) );
        QCOMPARE ( writer.state (), State::Checking );
        writer.removeItem ();
        QTRY_VERIFY ( f.pending );
        QVERIFY ( f.path.startsWith ( "/playlists/" + playlist.section ( ':', 2 ) + "/items?limit=100&offset=100&" ) );
        f.answer ( removalPage ( 100, 1, 101 ) );
        QCOMPARE ( writer.state (), State::Ready );
        QVERIFY ( panel.width () <= 354 && panel.height () <= 460 );
        const auto hint = panel.findChild<QLabel*> ( "playlistFeedback" )->text ();
        QVERIFY ( hint.contains ( "第 53 项" ) && hint.contains ( "公开" ) );
        QVERIFY ( !panel.findChild<QLineEdit*> ( "playlistPosition" ) );
        snapshot ( panel, "remove-narrow" );
        QTest::keyClick ( &panel, Qt::Key_Return );
        writer.moveItem ( 5 );
        QCOMPARE ( f.prompts, 0 );
        QCOMPARE ( f.posts, 0 );
        click ( panel, "playlistSubmit" );
        QCOMPARE ( f.identity, account );
        QCOMPARE ( f.requested, publicScope );
        f.authorize ();
        QCOMPARE ( f.method, "GET" );
        f.answer ( data );
        QCOMPARE ( f.method, "DELETE" );
        QCOMPARE ( f.path, "/playlists/" + playlist.section ( ':', 2 ) + "/items" );
        QCOMPARE ( f.scope, publicScope );
        const QJsonObject expected{
            { "items", QJsonArray{ QJsonObject{ { "uri", song.uri } } } },
            { "snapshot_id", "version-one" }
        };
        QCOMPARE ( f.body, expected );
        writer.removeItem ();
        QCOMPARE ( f.posts, 1 );
        f.answer ( added );
        QCOMPARE ( writer.destination ().count, 100 );
        QCOMPARE ( writer.destination ().snapshot, "version-two" );
        QCOMPARE ( written.count (), 1 );
        QCOMPARE ( panel.result (), int ( QDialog::Accepted ) );
    }
    void refuseAmbiguousRemoval ()
    {
        for ( const auto data : { details ( false, false ), details ( false, true, true ) } )
        {
            Fixture        f;
            PlaylistWriter writer ( f.api () );
            writer.manage ( playlist, occurrence (), ItemAction::Remove );
            f.open ( data );
            QCOMPARE ( writer.state (), State::Blocked );
            QVERIFY ( !f.pending );
        }
        auto malformed       = removalPage ( 0, 56, 56 );
        auto rows            = malformed[ "items" ].toArray ();
        rows[ 55 ]           = QJsonObject{ { "is_local", false }, { "item", QJsonValue::Null } };
        malformed[ "items" ] = rows;
        auto local           = removalPage ( 0, 56, 56 );
        rows                 = local[ "items" ].toArray ();
        rows[ 2 ] = QJsonObject{ { "is_local", true }, { "item", QJsonObject{ { "uri", "spotify:local:custom" } } } };
        local[ "items" ]      = rows;
        auto linked           = removalPage ( 0, 56, 56 );
        rows                  = linked[ "items" ].toArray ();
        auto entry            = rows.at ( 52 ).toObject ();
        auto item             = entry[ "item" ].toObject ();
        item[ "linked_from" ] = QJsonObject{ { "uri", "spotify:track:" + QString ( 22, 'L' ) } };
        entry[ "item" ]       = item;
        rows[ 52 ]            = entry;
        linked[ "items" ]     = rows;
        auto truncated        = removalPage ( 0, 55, 56 );
        truncated.remove ( "next" );
        for (
            const auto data :
            { malformed,
                local,
                linked,
                truncated,
                removalPage ( 0, 56, 56, 53 ),
                removalPage ( 0, 56, 56, 52, 1 ),
                removalPage ( 0, 56, 56, 52, 54 ) }
        )
        {
            Fixture        f;
            PlaylistWriter writer ( f.api () );
            writer.manage ( playlist, occurrence (), ItemAction::Remove );
            f.open ( details () );
            f.answer ( data );
            QCOMPARE ( writer.state (), State::Blocked );
            writer.removeItem ();
            QCOMPARE ( f.prompts, 0 );
            QCOMPARE ( f.posts, 0 );
        }
        Fixture        f;
        PlaylistEditor panel;
        PlaylistWriter writer ( f.api () );
        panel.setup ( writer, SpotifyItem{ "沿海公路", {}, {}, playlist }, occurrence (), 0, ItemAction::Remove );
        panel.show ();
        f.open ( details () );
        f.answer ( removalPage ( 0, 53, 56 ) );
        QTRY_VERIFY ( f.pending );
        f.answer ( removalPage ( 53, 3, 56, 52, 55 ) );
        QCOMPARE ( writer.state (), State::Blocked );
        QVERIFY ( writer.message ().contains ( "第 56 项" ) );
        QVERIFY ( !panel.findChild<QPushButton*> ( "playlistSubmit" )->isVisible () );
        snapshot ( panel, "remove-duplicate" );
        QTest::keyClick ( &panel, Qt::Key_Return, Qt::ControlModifier );
        QCOMPARE ( f.prompts, 0 );
        QCOMPARE ( f.posts, 0 );
        click ( panel, "playlistCancel" );
    }
    void removalConsentAndConflicts ()
    {
        Fixture        f;
        PlaylistWriter writer ( f.api () );
        writer.manage ( playlist, occurrence (), ItemAction::Remove );
        f.open ( details () );
        f.answer ( removalPage ( 0, 56, 56 ) );
        writer.removeItem ();
        QCOMPARE ( f.requested, privateScope );
        f.authorize ( "账户不一致" );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( f.posts, 0 );
        writer.removeItem ();
        f.authorize ();
        auto changed             = details ();
        changed[ "snapshot_id" ] = "later";
        f.answer ( changed );
        QCOMPARE ( writer.state (), State::Blocked );
        QCOMPARE ( f.posts, 0 );
        for ( const auto& reply : { QJsonObject{}, QJsonObject{ { "snapshot_id", "version-one" } }, added } )
        {
            Fixture one;
            one.approved.insert ( privateScope );
            PlaylistWriter session ( one.api () );
            auto           item = occurrence ();
            item.position       = 0;
            auto list           = details ();
            list[ "items" ]     = QJsonObject{ { "total", 1 } };
            session.manage ( playlist, item, ItemAction::Remove );
            one.open ( list );
            one.answer ( removalPage ( 0, 1, 1, 0 ) );
            session.removeItem ();
            one.answer ( list );
            QCOMPARE ( one.method, "DELETE" );
            one.answer ( reply, {}, reply == added );
            QCOMPARE ( session.state (), State::Uncertain );
            session.removeItem ();
            QCOMPARE ( one.posts, 1 );
            QVERIFY ( !one.pending );
        }
    }
    void newPrivatePlaylist ()
    {
        Fixture        f;
        PlaylistDialog panel;
        PlaylistWriter writer ( f.api () );
        panel.setup ( writer, {} );
        panel.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &panel ) );
        QVERIFY ( panel.findChild<QPushButton*> ( "playlistPrivate" )->isChecked () );
        auto* field  = panel.findChild<QLineEdit*> ( "playlistName" );
        auto* button = panel.findChild<QPushButton*> ( "playlistSubmit" );
        QVERIFY ( field && button && !button->isEnabled () );
        QVERIFY ( hasInk ( button, QColor ( "#929b98" ), QIcon::Disabled ) );
        field->setText ( "   " );
        QVERIFY ( !button->isEnabled () );
        field->setText ( "  清晨的海岸  " );
        panel.findChild<QLineEdit*> ( "playlistDescription" )->setText ( "出发之前" );
        snapshot ( panel, "new-private" );
        QCOMPARE ( f.requests, 0 );
        QCOMPARE ( f.prompts, 0 );
        click ( panel, "playlistSubmit" );
        QVERIFY ( !button->isEnabled () );
        f.answer ( profile );
        QCOMPARE ( writer.state (), State::Authorizing );
        QCOMPARE ( f.requested, privateScope );
        QCOMPARE ( f.posts, 0 );
        f.authorize ();
        QCOMPARE ( f.scope, privateScope );
        QCOMPARE ( f.path, "/me/playlists" );
        QCOMPARE ( f.body.value ( "name" ).toString (), "清晨的海岸" );
        QCOMPARE ( f.body.value ( "description" ).toString (), "出发之前" );
        QVERIFY ( f.body.value ( "public" ).isBool () && !f.body.value ( "public" ).toBool () );
        writer.create ( "清晨的海岸", "", false );
        QCOMPARE ( f.posts, 1 );
        f.answer ( target ( "清晨的海岸", playlist, false ) );
        QCOMPARE ( writer.state (), State::Done );
        snapshot ( panel, "created" );
        click ( panel, "playlistSubmit" );
        QCOMPARE ( panel.result (), int ( QDialog::Accepted ) );
        QCOMPARE ( f.posts, 1 );
    }
    void pickerAndRetry ()
    {
        Fixture f;
        QWidget parent;
        parent.resize ( 390, 460 );
        PlaylistDialog panel ( &parent );
        PlaylistWriter writer ( f.api () );
        QSignalSpy     writes ( &writer, &PlaylistWriter::written );
        panel.setup ( writer, song );
        panel.show ();
        QVERIFY ( QTest::qWaitForWindowExposed ( &panel ) );
        f.ready ();
        QVERIFY ( panel.width () <= 390 );
        auto* list   = panel.findChild<QListWidget*> ( "playlistTargets" );
        auto* search = panel.findChild<QLineEdit*> ( "playlistFilter" );
        QVERIFY ( list && search );
        QCoreApplication::processEvents ();
        QCOMPARE ( list->count (), 4 );
        QTest::mouseClick (
            list->viewport (),
            Qt::LeftButton,
            Qt::NoModifier,
            list->visualItemRect ( list->item ( 0 ) ).center ()
        );
        snapshot ( panel, "choose" );
        click ( panel, "playlistSubmit" );
        f.answer ( page ( 0, song.uri ) );
        QCOMPARE ( writer.state (), State::Duplicate );
        QCOMPARE ( f.posts, 0 );
        snapshot ( panel, "duplicate" );
        search->setText ( "公路" );
        QCOMPARE ( list->count (), 1 );
        auto* clear = search->findChild<QAbstractButton*> ( "clearSearch" );
        QVERIFY ( clear && clear->isVisible () && search->rect ().contains ( clear->geometry () ) );
        QTest::mouseClick ( clear, Qt::LeftButton );
        QCOMPARE ( list->count (), 4 );
        QTest::keyClick ( search, Qt::Key_Z, Qt::ControlModifier );
        QCOMPARE ( list->count (), 1 );
        QTest::keyClick ( search, Qt::Key_Return );
        QCOMPARE ( list->currentRow (), 0 );
        click ( panel, "playlistMode" );
        click ( panel, "playlistPublic" );
        auto* name = panel.findChild<QLineEdit*> ( "playlistName" );
        name->setText ( "露台与天光" );
        snapshot ( panel, "new-public" );
        QCOMPARE ( f.prompts, 0 );
        click ( panel, "playlistSubmit" );
        QCOMPARE ( f.requested, publicScope );
        f.authorize ( "未获得授权。" );
        QCOMPARE ( writer.state (), State::Failed );
        QCOMPARE ( f.posts, 0 );
        click ( panel, "playlistSubmit" );
        f.authorize ();
        QCOMPARE ( f.path, "/me/playlists" );
        QVERIFY ( f.body.value ( "public" ).toBool () );
        const auto created = "spotify:playlist:" + QString ( 22, 'Y' );
        f.answer ( target ( name->text (), created, true ) );
        QCOMPARE ( writes.count (), 1 );
        QCOMPARE ( f.posts, 2 );
        QCOMPARE ( f.path, "/playlists/" + QString ( 22, 'Y' ) + "/items" );
        f.answer ( {}, "请求受限，请稍后重试。" );
        QCOMPARE ( writer.state (), State::Failed );
        QVERIFY ( writer.created () );
        snapshot ( panel, "partial" );
        click ( panel, "playlistSubmit" );
        QVERIFY ( f.path.contains ( "/playlists/" + QString ( 22, 'Y' ) + "/items?" ) );
        f.answer ( page () );
        QCOMPARE ( f.posts, 3 );
        QCOMPARE ( f.path, "/playlists/" + QString ( 22, 'Y' ) + "/items" );
        f.answer ( added );
        QCOMPARE ( writes.count (), 2 );
        QCOMPARE ( writer.state (), State::Done );
        snapshot ( panel, "retry-complete" );
        click ( panel, "playlistCancel" );
        QCOMPARE ( panel.result (), int ( QDialog::Rejected ) );
    }
};
QTEST_MAIN ( PlaylistTest )
#include "playlist_test.moc"
