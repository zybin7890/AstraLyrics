#include "document.h"
#include "timecode.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QTest>
using namespace Lyrics;

class LyricDocumentTest : public QObject
{
    Q_OBJECT
private slots:
    void timestamp ()
    {
        QCOMPARE ( lyric_time_ms ( "02:01.25", 8 ), 121250 );
        QCOMPARE ( lyric_time_ms ( "01:02:03,402", 12 ), 3723402 );
        QCOMPARE ( lyric_time_ms ( "1:59.8", 6 ), 119800 );
        QCOMPARE ( lyric_time_ms ( "1:63", 4 ), -1 );
        QCOMPARE ( lyric_time_ms ( "1:05x", 5 ), -1 );
        QCOMPARE ( lyric_time_ms ( ":", 1 ), -1 );
        QCOMPARE ( stamp ( 72543 ), "01:12.543" );
        QCOMPARE ( clockText ( 7449521 ), "02:04:09" );
    }
    void linesAndTranslations ()
    {
        auto d = Document::parse (
            "[ti:潮汐]\r\n[ar:海]\n[offset:150]\n[00:02.00][0:6.5]你好\n[00:02.00]Hello\n[00:01.1]前奏\n[00:03.000]\n["
            "00:07.0]尾声"
        );
        QCOMPARE ( d.title, QStringLiteral ( "潮汐" ) );
        QCOMPARE ( d.artist, QStringLiteral ( "海" ) );
        QCOMPARE ( d.lines.size (), 5 );
        QCOMPARE ( d.lines[ 1 ].translation, "Hello" );
        QCOMPARE ( d.lines[ 3 ].start, 6500 );
        QCOMPARE ( d.lines[ 3 ].text, QStringLiteral ( "你好" ) );
        QCOMPARE ( d.offset, 150 );
        QCOMPARE ( d.indexAt ( 1099 ), -1 );
        QCOMPARE ( d.indexAt ( 1100 ), 0 );
        QCOMPARE ( d.indexAt ( 2999 ), 1 );
        QCOMPARE ( d.indexAt ( 3000 ), 2 );
        QCOMPARE ( d.indexAt ( 9000 ), 4 );
        QCOMPARE ( d.attach ( Document::parse ( "[00:01.86]Hi\n[00:06.22]Bye\n[00:10.01]No match" ) ), 2 );
        QCOMPARE ( d.lines[ 1 ].translation, "Hi" );
        QCOMPARE ( d.lines[ 3 ].translation, "Bye" );
        QCOMPARE ( Document::parse ( d.serialize ( Format::Lrc ) ).lines[ 1 ].start, 1850 );
    }
    void syllables ()
    {
        auto d = Document::parse ( "[00:02.000]<00:02.000>云<00:03.500>朵<00:04.500>\n[00:05.000]灯塔" );
        QCOMPARE ( d.lines[ 0 ].text, QStringLiteral ( "云朵" ) );
        QCOMPARE ( d.lines[ 0 ].end, 4500 );
        QCOMPARE ( d.lines[ 0 ].words.size (), 2 );
        QCOMPARE ( d.lines[ 0 ].progress ( 2750 ), 0.5 );
        QCOMPARE ( d.lines[ 0 ].progress ( 4000 ), 1.5 );
        QCOMPARE ( d.lines[ 0 ].progress ( 4600 ), 2.0 );
        QCOMPARE ( Document::parse ( d.serialize ( Format::EnhancedLrc ) ).lines[ 0 ].words[ 1 ].start, 3500 );
        auto y = Document::parse ( "[2000,3000](2000,500,0)云(2500,1500,0)朵" );
        QCOMPARE ( y.lines[ 0 ].words.size (), 2 );
        QCOMPARE ( y.lines[ 0 ].words[ 0 ].start, 2000 );
        QCOMPARE ( y.lines[ 0 ].words[ 1 ].end, 4000 );
        QCOMPARE ( y.lines[ 0 ].end, 5000 );
        auto q = Document::parse ( "[1000,2500]风(1000,500)铃(1500,2000)\n[2000,1500](风铃)(2000,1500)" );
        QCOMPARE ( q.lines[ 0 ].text, QStringLiteral ( "风铃" ) );
        QVERIFY ( q.lines[ 1 ].harmony );
        QCOMPARE ( q.indexAt ( 2300 ), 0 );
        auto l = Document::parse ( "[5]风(1000,500)铃(1500,2000)\n[7]回(1800,1300)声(3100,500)" );
        QVERIFY ( l.lines[ 0 ].right );
        QVERIFY ( l.lines[ 1 ].harmony );
        QCOMPARE ( l.lines[ 0 ].end, 3500 );
        auto roundtrip = Document::parse ( l.serialize ( Format::Syllable ) );
        QVERIFY ( roundtrip.lines[ 0 ].right );
        QCOMPARE ( roundtrip.lines[ 1 ].text, QStringLiteral ( "回声" ) );
        QVERIFY ( roundtrip.lines[ 1 ].harmony );
    }
    void ttmlAndSubtitles ()
    {
        auto d = Document::parse ( R"(<tt xmlns:ttm='urn:ttm'><body><div>
        <p begin='00:01.123' end='00:03.500' ttm:agent='v1'><span begin='1.123s' end='2s'>东</span><span begin='2s' end='3.5s'>风</span><span ttm:role='x-translation'>East wind</span><span ttm:role='x-roman'>dong feng</span></p>
        <p begin='4s' end='5s' ttm:agent='v2'>归来<span ttm:role='x-bg'>归</span></p></div></body></tt>)" );
        QCOMPARE ( d.lines.size (), 3 );
        QCOMPARE ( d.lines[ 0 ].words.size (), 2 );
        QCOMPARE ( d.lines[ 0 ].translation, "East wind" );
        QCOMPARE ( d.lines[ 0 ].phonetic, "dong feng" );
        QCOMPARE ( d.lines[ 0 ].start, 1123 );
        QVERIFY ( d.lines[ 1 ].right && d.lines[ 2 ].harmony );
        auto s = Document::parse ( d.serialize ( Format::Srt ) );
        QCOMPARE ( s.lines[ 0 ].start, 1123 );
        QCOMPARE ( s.lines[ 0 ].end, 3500 );
        QCOMPARE ( s.lines[ 0 ].translation, "East wind" );
        QVERIFY ( Document::parse ( "<tt><broken>" ).lines.isEmpty () );
    }
    void syllableSpacing ()
    {
        const auto input = Document::parse (
            R"(<tt><body><p begin="0s" end="4s"><span begin="0s" end="1s">Open</span> <span begin="2s" end="3s">sea</span></p></body></tt>)"
        );
        for ( const auto format : { Format::EnhancedLrc, Format::Syllable } )
        {
            const auto copy = Document::parse ( input.serialize ( format ) );
            QCOMPARE ( copy.lines.size (), 1 );
            QCOMPARE ( copy.lines.first ().text, "Open sea" );
            QCOMPARE ( copy.lines.first ().words.size (), 2 );
            QCOMPARE ( copy.lines.first ().words[ 0 ].end, 1000 );
            QCOMPARE ( copy.lines.first ().words[ 1 ].end, 3000 );
        }
        const auto duet = Document::parse ( "[5]远岸(2000,500)\n[00:02.00]Far shore" );
        QCOMPARE ( duet.lines.size (), 1 );
        QCOMPARE ( duet.lines.first ().translation, "Far shore" );
    }
    void sidecars ()
    {
        QTemporaryDir folder;
        QVERIFY ( folder.isValid () );
        QFile f ( folder.filePath ( "歌手 - 专辑.lrc" ) );
        QVERIFY ( f.open ( QIODevice::WriteOnly ) );
        f.write ( QByteArray::fromHex ( "5b30303a30312e32305dc4e3bac3" ) );
        f.close ();
        auto path = findSidecar ( { folder.path () }, trackKeys ( "歌手", "专辑" ) );
        QCOMPARE ( path, f.fileName () );
        auto d = Document::read ( path );
        QCOMPARE ( d.lines.size (), 1 );
        QCOMPARE ( d.lines[ 0 ].text, QStringLiteral ( "你好" ) );
        QVERIFY ( findSidecar ( { folder.path () }, { "../ghost" } ).isEmpty () );
        QVERIFY ( Document::parse ( "plain text\nsecond line" ).timed == false );
        QVERIFY ( Document::parse ( "  " ).lines.isEmpty () );
        QVERIFY ( Document::parse ( "[00:90.05]invalid" ).lines.isEmpty () );
    }
};
QTEST_GUILESS_MAIN ( LyricDocumentTest )
#include "document_test.moc"
