#include "chineselyrics.h"

#include <cstring>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#include <QUrlQuery>

#define VERIFY( c )                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if ( !( c ) )                                                                                                  \
            qFatal ( "Failed line %d: %s", __LINE__, #c );                                                             \
    }                                                                                                                  \
    while ( false )

class Reply final : public QNetworkReply
{
    QByteArray data;
    qsizetype  offset = 0;
    int&       aborted;

public:
    Reply ( const QNetworkRequest& req, QObject* parent, int& count )
        : QNetworkReply ( parent )
        , aborted ( count )
    {
        setRequest ( req );
        setUrl ( req.url () );
        open ( ReadOnly | Unbuffered );
    }
    void respond ( QByteArray body, int status = 200 )
    {
        QTimer::singleShot (
            0,
            this,
            [ this, body, status ]
            {
                if ( isFinished () )
                    return;
                data = body;
                setAttribute ( QNetworkRequest::HttpStatusCodeAttribute, status );
                emit readyRead ();
                if ( isFinished () )
                    return;
                setFinished ( true );
                emit finished ();
            }
        );
    }
    void abort () override
    {
        if ( isFinished () )
            return;
        ++aborted;
        setError ( OperationCanceledError, "cancelled" );
        setFinished ( true );
        emit finished ();
    }
    qint64 bytesAvailable () const override
    {
        return data.size () - offset;
    }
    qint64 readData ( char* dest, qint64 size ) override
    {
        auto n = qMin ( size, bytesAvailable () );
        if ( !n )
            return -1;
        std::memcpy ( dest, data.constData () + offset, n );
        offset += n;
        return n;
    }
};

class Mock final : public QNetworkAccessManager
{
public:
    int            aborted = 0;
    QString        mode;
    QNetworkReply* createRequest ( Operation op, const QNetworkRequest& req, QIODevice* out ) override
    {
        auto*      r   = new Reply ( req, this, aborted );
        const auto url = req.url ();
        VERIFY ( url.scheme () == "https" );
        VERIFY ( req.attribute ( QNetworkRequest::CookieLoadControlAttribute ).toInt () == QNetworkRequest::Manual );
        const QUrlQuery query ( url );
        if ( mode == "hang" )
            return r;
        if ( url.path () == "/api/search/get" )
        {
            VERIFY ( op == GetOperation && query.queryItemValue ( "s", QUrl::FullyDecoded ) == "零号纸鸢+& 试验员" );
            if ( mode == "bad" )
                r->respond ( "{}", 403 );
            else if ( mode == "empty" )
                r->respond ( R"({"code":200,"result":{"songCount":0}})" );
            else if ( mode == "size" )
                r->respond ( QByteArray ( 1048577, 'X' ) );
            else
                r->respond ( R"({"code":200,"result":{"songs":[
                {"name":"零号纸鸢+&","artists":[{"name":"试验员"}],"id":3,"duration":210000},
                {"name":"其他","id":5},
                {"name":"零号纸鸢+&","ar":[{"name":"试验员"}],"id":7,"dt":180000,"al":{"name":"实验册"}},
                {"name":"零号纸鸢+&","id":8,"duration":180000}
            ]}})" );
        }
        else if ( url.path () == "/soso/fcgi-bin/client_search_cp" )
        {
            VERIFY ( op == GetOperation && !out );
            VERIFY ( query.queryItemValue ( "w", QUrl::FullyDecoded ) == "零号纸鸢+& 试验员" );
            if ( mode == "slow" )
                return r;
            if ( mode == "bad" || mode == "size" )
                r->respond ( "<html>" );
            else if ( mode == "empty" )
                r->respond ( R"({"code":0,"data":{"song":{"list":[]}}})" );
            else
                r->respond ( R"({"code":0,"data":{"song":{"list":[
                {"songname":"零号纸鸢+&","songmid":"XYZ","singer":[{"name":"试验员"}],"interval":183},
                {"songname":"纸","songmid":"DIFFERENT","singer":[{"name":"试验员"}],"interval":180}
            ]}}})" );
        }
        else if ( url.path () == "/api/song/lyric" )
        {
            auto id = query.queryItemValue ( "id" );
            VERIFY ( id == "7" || id == "3" );
            if ( id == "7" )
                r->respond (
                    R"json({"code":200,"yrc":{"lyric":"[1230,500](1230,200,0)甲(1430,300,0)乙"},"ytlrc":{"lyric":"[00:01.23]AB"}})json"
                );
            else
                r->respond (
                    R"({"code":200,"lrc":{"lyric":"[ti:测试]\n[00:02.0][00:03]丙"},"tlyric":{"lyric":"[00:02.00]C"}})"
                );
        }
        else
        {
            VERIFY ( url.path () == "/lyric/fcgi-bin/fcg_query_lyric_new.fcg" );
            VERIFY ( query.queryItemValue ( "songmid" ) == "XYZ" && query.queryItemValue ( "nobase64" ) == "1" );
            r->respond ( R"({"code":0,"lyric":"&#91;00:04.00&#93;丁&amp;戊&#10;","trans":"[00:04.000]DE"})" );
        }
        return r;
    }
};

class ChineseLyricsTest
{
public:
    static void run ()
    {
        Mock              mock;
        ChineseLyrics     client ( mock, 100, nullptr );
        QEventLoop        loop;
        int               calls = 0;
        QString           error;
        QList<LyricMatch> rows;
        QObject::connect (
            &client,
            &ChineseLyrics::finished,
            &loop,
            [ & ] ( const auto& m, const auto& e )
            {
                ++calls;
                rows  = m;
                error = e;
                loop.quit ();
            }
        );
        auto check = [ & ] ( QString mode )
        {
            mock.mode         = mode;
            const auto before = calls;
            client.search ( "零号纸鸢+&", "试验员", 180000 );
            loop.exec ();
            VERIFY ( calls == before + 1 );
        };
        mock.mode = "hang";
        client.search ( "旧查询" );
        client.cancel ();
        VERIFY ( !calls && mock.aborted == 2 );
        client.search ( "待替换" );
        check ( "both" );
        VERIFY ( mock.aborted == 4 && error.isEmpty () && rows.size () == 3 );
        VERIFY ( rows[ 0 ].album == "实验册" && rows[ 0 ].synced && rows[ 0 ].duration == 180000 );
        VERIFY ( rows[ 0 ].text == "[00:01.230]<00:01.230>甲<00:01.430>乙<00:01.730>\n[00:01.230]AB" );
        VERIFY ( rows[ 1 ].source == "QQ音乐" && rows[ 1 ].duration == 183000 );
        VERIFY ( rows[ 1 ].text == "[00:04.000]丁&戊\n[00:04.000]DE" );
        VERIFY ( rows[ 2 ].text == "[00:02.000]丙\n[00:02.000]C\n[00:03.000]丙" );
        check ( "slow" );
        VERIFY ( rows.size () == 2 && error.isEmpty () && mock.aborted == 5 );
        check ( "hang" );
        VERIFY ( rows.isEmpty () && error.contains ( "超时" ) && mock.aborted == 7 );
        check ( "bad" );
        VERIFY ( rows.isEmpty () && error.contains ( "403" ) && error.contains ( "QQ音乐" ) );
        check ( "empty" );
        VERIFY ( rows.isEmpty () && error.isEmpty () );
        check ( "size" );
        VERIFY ( rows.isEmpty () && error.contains ( "过大" ) );
        client.search ( "  " );
        VERIFY ( calls == 7 && error.contains ( "歌名" ) );
        mock.mode = "both";
        client.search ( "零号纸鸢+&", "试验员", 180000, { "qq" } );
        loop.exec ();
        VERIFY ( calls == 8 && rows.size () == 1 && rows[ 0 ].source == "QQ音乐" );
        client.search ( "零号纸鸢+&", "试验员", 180000, { "netease" } );
        loop.exec ();
        VERIFY ( calls == 9 && rows.size () == 2 && rows[ 0 ].source == "网易云音乐" );
        qInfo ( "All mocked checks passed, Qt %s", qVersion () );
    }
};

int main ( int argc, char** argv )
{
    QCoreApplication app ( argc, argv );
    QTimer::singleShot (
        4000,
        []
        {
            qFatal ( "Test stalled" );
        }
    );
    ChineseLyricsTest::run ();
}
