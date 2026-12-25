#include "mediabackend.h"
#include "spotifydata.h"
#include "spotifycache.h"
#include "lyricslookup.h"
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QtTest/QTest>
#include <limits>

namespace lyric_data {
QList<LyricMatch> candidates(const QJsonArray &, const QString &, const QString &, qint64);
}

class MediaTest : public QObject {
    Q_OBJECT
private slots:
    void clock() {
        QCOMPARE(astra_media_clock(1000,10000,1750,1,1), 2750);
        QCOMPARE(astra_media_clock(1000,10000,1750,1,0), 1000);
        QCOMPARE(astra_media_clock(1000,10000,1750,1.5,1), 3625);
        QCOMPARE(astra_media_clock(9900,10000,1750,1,1), 10000);
        QCOMPARE(astra_media_clock(-5,10000,-1,1,1), 0);
        QCOMPARE(astra_media_clock(2345,0,86400001,2,1), 2345);
        QCOMPARE(astra_media_clock(750,0,250,std::numeric_limits<double>::infinity(),1),750);
        QCOMPARE(astra_media_clock(INT64_MAX-1,0,100,2,1),INT64_MAX);
    }
    void spotify() {
        using namespace spotify_data;
        // RFC 7636 Appendix B, plus URL escaping of application-owned query fields.
        QCOMPARE(challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"),
                 QByteArray("E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
        QCOMPARE(form({{"name","A+B & 你好"}}),QByteArray("name=A%2BB%20%26%20%E4%BD%A0%E5%A5%BD"));
        const QString id="spotify:track:abcABC0123456789abcdef";
        QVERIFY(validUri(id,"track"));
        QVERIFY(!validUri(id+"\n","track"));
        QVERIFY(!validUri(id,"playlist"));
        const QJsonObject item{{"uri",id},{"name","AstraFixture"},{"duration_ms",90000},
            {"artists",QJsonArray{QJsonObject{{"name","Test A"}},QJsonObject{{"name","Test B"}}}},
            {"album",QJsonObject{{"name","Demo"},{"images",QJsonArray{
                QJsonObject{{"url","https://untrusted.example/media"}},
                QJsonObject{{"url","https://i.scdn.co/image/1"}}}}}}};
        QCOMPARE(coverUrl(item),QString("https://i.scdn.co/image/1"));
        auto page=catalog({{"tracks",QJsonObject{{"items",QJsonArray{
                item,QJsonObject{{"item",item}},QJsonObject{{"track",item}},QJsonObject{{"track",QJsonValue::Null}}}}}}});
        QCOMPARE(page.size(),3);
        QCOMPARE(page.first().artist,QString("Test A, Test B"));
        QCOMPARE(page.last().duration,90000);
        QCOMPARE(page[1].album,QString("Demo"));
        auto event=QJsonObject{{"item",item},{"progress_ms",2500},{"is_playing",true},{"actions",QJsonObject{
            {"disallows",QJsonObject{{"pausing",true},{"skipping_next",true}}}}}};
        auto track=playback(event);
        QVERIFY(track.available && track.playing && !track.canToggle && !track.canNext && track.canPrevious && track.canSeek);
        QCOMPARE(track.position,2500);
        event.insert("device",QJsonObject{{"is_restricted",true}});
        track=playback(event);
        QVERIFY(!track.canSeek && !track.canPrevious);
        QVERIFY(!playback({}).available);
        auto players=devices({{"devices",QJsonArray{QJsonObject{{"id","1"},{"is_active",true}},
                         QJsonObject{{"id","2"},{"is_restricted",true}},QJsonObject{}}}});
        QCOMPARE(players.size(),1);
        QVERIFY(players.front().active);
    }
    void shelves() {
        QStandardPaths::setTestModeEnabled(true);
        using Shelf=SpotifyCache::Shelf;
        SpotifyCache cache;
        const QString id="abcABC0123456789abcdef";
        const SpotifyItem track{"Demo","Test","Album","spotify:track:"+id,"https://i.scdn.co/image/1",90123};
        const SpotifyItem list{"List","Test",{},"spotify:playlist:"+id,"https://unknown.example/img"};
        SpotifyCache::write(Shelf::Recent,{track,list});
        SpotifyCache::write(Shelf::Playlists,{list,track});
        const auto tracks=SpotifyCache::read(Shelf::Recent);
        const auto playlists=SpotifyCache::read(Shelf::Playlists);
        QCOMPARE(tracks.size(),1);
        QCOMPARE(tracks.front().duration,track.duration);
        QCOMPARE(tracks.front().imageUrl,track.imageUrl);
        QCOMPARE(playlists.size(),1);
        QCOMPARE(playlists.front().title,list.title);
        QVERIFY(playlists.front().imageUrl.isEmpty());
        const QDir root(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
        QFile file(root.filePath("spotify/recent.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto object=QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        object["created"]=QDateTime::currentSecsSinceEpoch()-86400;
        QVERIFY(file.open(QIODevice::WriteOnly|QIODevice::Truncate));
        QVERIFY(file.write(QJsonDocument(object).toJson())>0);
        file.close();
        QVERIFY(SpotifyCache::read(Shelf::Recent).isEmpty());
        cache.clear();
        QVERIFY(!file.exists());
        QVERIFY(SpotifyCache::read(Shelf::Playlists).isEmpty());
        QStandardPaths::setTestModeEnabled(false);
    }
    void lyrics() {
        QJsonArray candidates{
            QJsonObject{{"trackName","Demo"},{"plainLyrics","alternate"},{"artistName","A"}},
            QJsonObject{{"trackName","ＤＥＭＯ！"},{"syncedLyrics","[00:00.00]test"},{"artistName","A"},{"duration",12.5}},
            QJsonObject{{"trackName","Demo"},{"plainLyrics","skip"},{"instrumental",true}}
        };
        auto list=lyric_data::candidates(candidates,"Demo","A",12500);
        QCOMPARE(list.size(),2);
        QVERIFY(list.front().synced);
        QCOMPARE(list.front().duration,12500);
        LyricsLookup lookup;
        int count=0;
        connect(&lookup,&LyricsLookup::finished,this,[&](const auto &rows,const QString &err){
            ++count;
            QVERIFY(rows.empty());
            QVERIFY(!err.isEmpty());
        });
        lookup.search(" ","",0,{"lrclib"});
        lookup.search("Test","",0,{});
        QCOMPARE(count,2);
    }
    void online() {
        if (!qEnvironmentVariableIsSet("ASTRA_PROVIDER_SMOKE")) QSKIP("Optional public search check");
        LyricsLookup lookup;
        bool done=false;
        QString error;
        connect(&lookup,&LyricsLookup::finished,this,[&](const auto &rows,const QString &err){
            done=true; error=err;
            QCOMPARE(rows.size(),0);
        });
        QStringList failures;
        for (const QString &name:{"lrclib","qq","netease"}) {
            done=false;
            lookup.search("AstraLocalFixture3917326998","",0,{name});
            QTRY_VERIFY_WITH_TIMEOUT(done,14000);
            qInfo().noquote()<<name<<(error.isEmpty()?QString("OK"):error);
            if (!error.isEmpty()) failures.append(error);
        }
        QVERIFY2(failures.isEmpty(),qPrintable(failures.join(" / ")));
    }
    void session() {
        if (!qEnvironmentVariableIsSet("ASTRA_MEDIA_FIXTURE"))
            QSKIP("Requires a local, synthetic AstraFixture session");
        MediaFollow follow;
        MediaTrack track;
        int count = 0;
        connect(&follow,&MediaFollow::updated,this,[&](const MediaTrack &t){ track=t; ++count; });
        connect(&follow,&MediaFollow::errorOccurred,this,[](const QString &e){ qWarning() << e; });
        QVERIFY(!follow.isEnabled());
        follow.setEnabled(true);
        QTRY_VERIFY_WITH_TIMEOUT(track.available && track.title == "AstraFixture", 6000);
        QCOMPARE(track.artist, QString("Test source"));
        QVERIFY(track.playing);
        QCOMPARE(track.duration, 60000);
        qInfo() << "capabilities" << track.canSeek << track.canToggle << track.canPrevious << track.canNext;
        const qint64 start = track.position;
        QTRY_VERIFY_WITH_TIMEOUT(track.position - start >= 350, 2000);
        QVERIFY(track.canToggle);
        QCOMPARE(track.title, QString("AstraFixture"));
        follow.togglePlayback();
        QTRY_VERIFY_WITH_TIMEOUT(!track.playing && track.available, 3000);
        QVERIFY(track.canSeek);
        QCOMPARE(track.title, QString("AstraFixture"));
        follow.seek(26000);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(track.position - 26000) < 100, 3000);
        QVERIFY(track.canNext && track.canPrevious);
        QCOMPARE(track.title,QString("AstraFixture"));
        follow.next();
        QTRY_COMPARE_WITH_TIMEOUT(track.title,QString("AstraFixture2"),3000);
        follow.previous();
        QTRY_COMPARE_WITH_TIMEOUT(track.title,QString("AstraFixture"),3000);
        follow.setEnabled(false);
        const int frozen = count;
        QTest::qWait(350);
        QCOMPARE(count, frozen);
    }
};
QTEST_GUILESS_MAIN(MediaTest)
#include "test_media.moc"
