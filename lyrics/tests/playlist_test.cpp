#include "playlistdialog.h"
#include "surface.h"
#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>
#include <utility>

using namespace Lyrics;
namespace {
using State=PlaylistWriter::State;
const auto account=QStringLiteral("fixture-account");
const auto privateScope=QStringLiteral("playlist-modify-private");
const auto publicScope=QStringLiteral("playlist-modify-public");
const auto playlist=QStringLiteral("spotify:playlist:")+QString(22,'X');
const auto second=QStringLiteral("spotify:playlist:")+QString(22,'B');
const auto song=SpotifyItem{"蓝色公路","北岸工作室",{},"spotify:track:"+QString(22,'T')};
const QJsonObject profile{{"id","sample-user"},{"account_id",account}};
const QJsonObject added{{"snapshot_id","version-two"}};
QJsonObject target(QString title,QString uri,bool published,bool mine=true,bool shared=false) {
    return {{"name",title},{"uri",uri},{"public",published},{"collaborative",shared},
            {"owner",QJsonObject{{"id",mine?"sample-user":"other"}}},{"items",QJsonObject{{"total",27}}}};
}
QJsonObject shelf() {
    return {{"offset",0},{"items",QJsonArray{
        target("雨后的街道",playlist,false),
        target("沿海公路",second,true),
        target("不可编辑","spotify:playlist:"+QString(22,'R'),true,false),
        target("协作 · 夜行列车","spotify:playlist:"+QString(22,'K'),false,false,true),
        target("午后收音机","spotify:playlist:"+QString(22,'Q'),false)
    }}};
}
QJsonObject page(int offset=0,QString uri={},bool more=false) {
    QJsonArray rows;
    if (!uri.isEmpty()) rows.append(QJsonObject{{"item",QJsonObject{{"uri",uri}}}});
    return {{"offset",offset},{"items",rows},{"total",offset+int(rows.size())+int(more)},{"next",more?"ignored":""}};
}
struct Fixture {
    QString path,scope,requested,identity;
    int requests=0,posts=0,prompts=0;
    QSet<QString> approved;
    QJsonObject body;
    PlaylistWriter::Reply pending;
    PlaylistWriter::Approval waiting;
    PlaylistWriter::Backend api() {
        return {[this](const QString &p,const QJsonObject &data,const QString &grant,PlaylistWriter::Reply reply){
                    QVERIFY(!pending);
                    path=p;scope=grant;body=data;pending=std::move(reply);
                    ++requests;
                    if (!data.isEmpty()) ++posts;
                },
                [this](const QString &grant,const QString &user,PlaylistWriter::Approval approve){
                    QVERIFY(!waiting);
                    ++prompts;requested=grant;identity=user;waiting=std::move(approve);
                },
                [this](const QString &grant){return approved.contains(grant);}};
    }
    void answer(const QJsonObject &response,const QString &error={},bool uncertain=false) {
        QVERIFY(pending);
        std::exchange(pending,{})(response,error,uncertain);
    }
    void authorize(const QString &error={}) {
        QVERIFY(waiting);
        if (error.isEmpty()) approved.insert(requested);
        std::exchange(waiting,{})(error);
    }
    void ready() {
        QCOMPARE(path,"/me");
        answer(profile);
        QCOMPARE(path,"/me/playlists?limit=50&offset=0");
        answer(shelf());
    }
};
}

class PlaylistTest final : public QObject {
    Q_OBJECT
    const QString captures=qEnvironmentVariable("ASTRA_LYRICS_CAPTURE");
    void snapshot(QWidget &panel,const QString &name) {
        QCoreApplication::processEvents();
        if (captures.isEmpty()) return;
        QVERIFY(QDir().mkpath(captures));
        QVERIFY(panel.grab().save(QDir(captures).filePath(name+".png")));
    }
    void click(QWidget &panel,const QString &name) {
        auto *b=panel.findChild<QPushButton *>(name);
        QVERIFY(b && b->isVisible() && b->isEnabled());
        QVERIFY(panel.rect().contains(QRect(b->mapTo(&panel,QPoint(0,0)),b->size())));
        QTest::mouseClick(b,Qt::LeftButton);
        QCoreApplication::processEvents();
    }
private slots:
    void initTestCase() {
        QCoreApplication::setApplicationName("AstraPlaylistTest");
        applyPalette();
    }
    void destinationsAndDuplicate() {
        Fixture f;
        PlaylistWriter writer(f.api());
        writer.loadMore();
        writer.loadMore();
        QCOMPARE(f.requests,1);
        f.ready();
        QCOMPARE(writer.targets().size(),4);
        QCOMPARE(writer.targets()[2].shared,true);
        QCOMPARE(f.prompts,0);
        writer.add("spotify:playlist:"+QString(22,'R'),song.uri);
        QCOMPARE(writer.state(),State::Failed);
        QCOMPARE(f.requests,2);
        writer.add(playlist,song.uri);
        QVERIFY(f.path.startsWith("/playlists/"+QString(22,'X')+"/items?limit=100&offset=0&"));
        QCOMPARE(f.scope,QString());
        f.answer(page(0,QStringLiteral("spotify:track:")+QString(22,'J'),true));
        QTRY_VERIFY(f.pending!=nullptr);
        QVERIFY(f.path.contains("/items?limit=100&offset=1&"));
        f.answer(page(1,song.uri));
        QCOMPARE(writer.state(),State::Duplicate);
        QCOMPARE(f.prompts,0);
        QCOMPARE(f.posts,0);
        writer.add(playlist,song.uri);
        f.answer({{"offset",0},{"items",QJsonArray{}},{"total",8}});
        QCOMPARE(writer.state(),State::Failed);
        QCOMPARE(f.prompts,0);
        QCOMPARE(f.posts,0);
    }
    void interruptedAndRejected() {
        Fixture f;
        PlaylistWriter writer(f.api());
        writer.loadMore();
        f.answer(profile);
        f.answer({},"Spotify 请求额度已用完，60 秒后重试。");
        QCOMPARE(writer.state(),State::Failed);
        QVERIFY(writer.hasMore());
        writer.loadMore();
        auto batch=shelf();
        batch["next"]="ignore";
        f.answer(batch);
        writer.loadMore();
        QCOMPARE(f.path,"/me/playlists?limit=50&offset=5");
        f.answer({{"items",QJsonArray{}},{"offset",5}});
        QVERIFY(!writer.hasMore());
        writer.add(second,song.uri);
        f.answer(page());
        QCOMPARE(f.requested,publicScope);
        QCOMPARE(f.identity,account);
        f.authorize("授权账户与当前 Spotify 账户不符，未写入歌单。");
        QCOMPARE(writer.state(),State::Failed);
        QCOMPARE(f.posts,0);
        writer.add(second,song.uri);
        f.answer(page());
        f.authorize();
        QCOMPARE(f.scope,publicScope);
        QCOMPARE(f.path,"/playlists/"+QString(22,'B')+"/items");
        QCOMPARE(f.body.value("uris").toArray(),QJsonArray{song.uri});
        f.answer({},"没有该歌单的编辑权限。");
        QCOMPARE(writer.state(),State::Failed);
        writer.add(second,song.uri);
        f.answer(page());
        f.answer(added);
        QCOMPARE(f.prompts,2);
        QCOMPARE(writer.state(),State::Done);
        writer.add(second,song.uri);
        QCOMPARE(f.posts,2);
    }
    void lateCallbacks() {
        Fixture f;
        {
            PlaylistWriter writer(f.api());
            writer.create("晚风","",true);
            f.answer(profile);
            QCOMPARE(f.requested,publicScope);
            QCOMPARE(f.posts,0);
        }
        f.authorize();
        QCOMPARE(f.posts,0);
        PlaylistWriter writer(f.api());
        writer.create("晚风","",true);
        f.answer(profile);
        QCOMPARE(f.posts,1);
        f.answer({},{},true);
        QCOMPARE(writer.state(),State::Uncertain);
        writer.create("晚风","",true);
        QCOMPARE(f.posts,1);
        QCOMPARE(f.requests,3);
    }
    void newPrivatePlaylist() {
        Fixture f;
        PlaylistDialog panel;
        PlaylistWriter writer(f.api());
        panel.setup(writer,{});
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QVERIFY(panel.findChild<QPushButton *>("playlistPrivate")->isChecked());
        auto *field=panel.findChild<QLineEdit *>("playlistName");
        auto *button=panel.findChild<QPushButton *>("playlistSubmit");
        QVERIFY(field && button && !button->isEnabled());
        field->setText("   ");
        QVERIFY(!button->isEnabled());
        field->setText("  清晨的海岸  ");
        panel.findChild<QLineEdit *>("playlistDescription")->setText("出发之前");
        snapshot(panel,"new-private");
        QCOMPARE(f.requests,0);
        QCOMPARE(f.prompts,0);
        click(panel,"playlistSubmit");
        QVERIFY(!button->isEnabled());
        f.answer(profile);
        QCOMPARE(writer.state(),State::Authorizing);
        QCOMPARE(f.requested,privateScope);
        QCOMPARE(f.posts,0);
        f.authorize();
        QCOMPARE(f.scope,privateScope);
        QCOMPARE(f.path,"/me/playlists");
        QCOMPARE(f.body.value("name").toString(),"清晨的海岸");
        QCOMPARE(f.body.value("description").toString(),"出发之前");
        QVERIFY(f.body.value("public").isBool() && !f.body.value("public").toBool());
        writer.create("清晨的海岸","",false);
        QCOMPARE(f.posts,1);
        f.answer(target("清晨的海岸",playlist,false));
        QCOMPARE(writer.state(),State::Done);
        snapshot(panel,"created");
        click(panel,"playlistSubmit");
        QCOMPARE(panel.result(),int(QDialog::Accepted));
        QCOMPARE(f.posts,1);
    }
    void pickerAndRetry() {
        Fixture f;
        QWidget parent;
        parent.resize(390,460);
        PlaylistDialog panel(&parent);
        PlaylistWriter writer(f.api());
        QSignalSpy writes(&writer,&PlaylistWriter::written);
        panel.setup(writer,song);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        f.ready();
        QVERIFY(panel.width()<=390);
        auto *list=panel.findChild<QListWidget *>("playlistTargets");
        auto *search=panel.findChild<QLineEdit *>("playlistFilter");
        QVERIFY(list && search);
        QCoreApplication::processEvents();
        QCOMPARE(list->count(),4);
        QTest::mouseClick(list->viewport(),Qt::LeftButton,Qt::NoModifier,list->visualItemRect(list->item(0)).center());
        snapshot(panel,"choose");
        click(panel,"playlistSubmit");
        f.answer(page(0,song.uri));
        QCOMPARE(writer.state(),State::Duplicate);
        QCOMPARE(f.posts,0);
        snapshot(panel,"duplicate");
        search->setText("公路");
        QCOMPARE(list->count(),1);
        QTest::keyClick(search,Qt::Key_Return);
        QCOMPARE(list->currentRow(),0);
        click(panel,"playlistMode");
        click(panel,"playlistPublic");
        auto *name=panel.findChild<QLineEdit *>("playlistName");
        name->setText("露台与天光");
        snapshot(panel,"new-public");
        QCOMPARE(f.prompts,0);
        click(panel,"playlistSubmit");
        QCOMPARE(f.requested,publicScope);
        f.authorize("未获得授权。");
        QCOMPARE(writer.state(),State::Failed);
        QCOMPARE(f.posts,0);
        click(panel,"playlistSubmit");
        f.authorize();
        QCOMPARE(f.path,"/me/playlists");
        QVERIFY(f.body.value("public").toBool());
        const auto created="spotify:playlist:"+QString(22,'Y');
        f.answer(target(name->text(),created,true));
        QCOMPARE(writes.count(),1);
        QCOMPARE(f.posts,2);
        QCOMPARE(f.path,"/playlists/"+QString(22,'Y')+"/items");
        f.answer({},"请求受限，请稍后重试。");
        QCOMPARE(writer.state(),State::Failed);
        QVERIFY(writer.created());
        snapshot(panel,"partial");
        click(panel,"playlistSubmit");
        QVERIFY(f.path.contains("/playlists/"+QString(22,'Y')+"/items?"));
        f.answer(page());
        QCOMPARE(f.posts,3);
        QCOMPARE(f.path,"/playlists/"+QString(22,'Y')+"/items");
        f.answer(added);
        QCOMPARE(writes.count(),2);
        QCOMPARE(writer.state(),State::Done);
        snapshot(panel,"retry-complete");
        click(panel,"playlistCancel");
        QCOMPARE(panel.result(),int(QDialog::Rejected));
    }
};
QTEST_MAIN(PlaylistTest)
#include "playlist_test.moc"
