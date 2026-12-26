#include "chineselyrics.h"

#include <algorithm>
#include <functional>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

namespace
{
enum Source
{
    NetEase,
    QQ
};
QString label ( Source s )
{
    return s == QQ ? QStringLiteral ( "QQ音乐" ) : QStringLiteral ( "网易云音乐" );
}

QString stamp ( int ms )
{
    return QStringLiteral ( "%1:%2.%3" )
        .arg ( ms / 60000, 2, 10, QLatin1Char ( '0' ) )
        .arg ( ms / 1000 % 60, 2, 10, QLatin1Char ( '0' ) )
        .arg ( ms % 1000, 3, 10, QLatin1Char ( '0' ) );
}

// NetEase YRC uses absolute milliseconds before each word. Keep only timed lines.
QString enhanced ( const QString& text )
{
    static const QRegularExpression line ( R"(^\[(\d{1,9}),(\d{1,9})\](.+)$)" );
    static const QRegularExpression word ( R"(\((\d{1,9}),(\d{1,9}),\d+\)(.*?)(?=\(\d{1,9},\d{1,9},\d+\)|$))" );
    QStringList                     result;
    for ( const auto& raw : text.split ( '\n' ) )
    {
        const auto l = line.match ( raw.trimmed () );
        if ( !l.hasMatch () )
            continue;
        const auto body = l.captured ( 3 );
        auto       it   = word.globalMatch ( body );
        QString    value;
        int        end = 0;
        while ( it.hasNext () )
        {
            auto      w     = it.next ();
            const int start = w.captured ( 1 ).toInt ();
            end             = start + w.captured ( 2 ).toInt ();
            value += '<' + stamp ( start ) + '>' + w.captured ( 3 );
        }
        if ( value.isEmpty () )
            return {};
        result << '[' + stamp ( l.captured ( 1 ).toInt () ) + ']' + value + '<' + stamp ( end ) + '>';
    }
    return result.join ( '\n' );
}

QString decodeEntities ( QString s )
{
    static const QRegularExpression entity ( R"(&#(x[0-9a-fA-F]{1,6}|\d{1,7});)" );
    QString                         out;
    qsizetype                       pos = 0;
    auto                            it  = entity.globalMatch ( s );
    while ( it.hasNext () )
    {
        auto           m  = it.next ();
        auto           v  = m.captured ( 1 );
        const char32_t cp = v.startsWith ( 'x' ) ? v.mid ( 1 ).toUInt ( nullptr, 16 ) : v.toUInt ();
        if ( !cp || cp > 0x10ffff || ( cp >= 0xd800 && cp <= 0xdfff ) )
            continue;
        out += QStringView ( s ).sliced ( pos, m.capturedStart () - pos );
        out += QString::fromUcs4 ( &cp, 1 );
        pos = m.capturedEnd ();
    }
    out += QStringView ( s ).sliced ( pos );
    return out.replace ( "&lt;", "<" )
        .replace ( "&gt;", ">" )
        .replace ( "&quot;", "\"" )
        .replace ( "&apos;", "'" )
        .replace ( "&amp;", "&" );
}

struct Lines
{
    QMap<int, QStringList> timed;
    QStringList            plain;
};

Lines parse ( const QString& text )
{
    static const QRegularExpression time ( R"(\G\[(\d{1,4}):([0-5]\d)(?:[.:](\d{1,3}))?\])" );
    static const QRegularExpression meta ( R"(^\[[a-zA-Z]+:.*\]$)" );
    Lines                           lines;
    for ( auto raw : text.split ( '\n' ) )
    {
        raw = raw.trimmed ();
        if ( raw.isEmpty () || meta.match ( raw ).hasMatch () )
            continue;
        QList<int> times;
        qsizetype  pos = 0;
        auto       it  = time.globalMatch ( raw );
        while ( it.hasNext () )
        {
            auto m = it.next ();
            times << m.captured ( 1 ).toInt () * 60000 + m.captured ( 2 ).toInt () * 1000
                         + m.captured ( 3 ).leftJustified ( 3, '0' ).toInt ();
            pos = m.capturedEnd ();
        }
        const auto body = raw.mid ( pos ).trimmed ();
        if ( body.isEmpty () )
            continue;
        if ( !pos )
            lines.plain << body;
        for ( int t : times )
            lines.timed[ t ] << body;
    }
    return lines;
}

void lyrics ( Source s, const QJsonObject& obj, LyricMatch& match )
{
    QString original, translation;
    if ( s == QQ )
    {
        original    = decodeEntities ( obj[ "lyric" ].toString () );
        translation = decodeEntities ( obj[ "trans" ].toString () );
    }
    else
    {
        auto field = [ & ] ( const char* key )
        {
            return obj[ key ].toObject ()[ "lyric" ].toString ();
        };
        original = enhanced ( field ( "yrc" ) );
        if ( original.isEmpty () )
            original = field ( "lrc" );
        else
            translation = field ( "ytlrc" );
        if ( translation.isEmpty () )
            translation = field ( "tlyric" );
    }
    auto base = parse ( original );
    if ( base.timed.isEmpty () && base.plain.isEmpty () )
        return;
    match.synced = !base.timed.isEmpty ();
    auto tr      = parse ( translation );
    for ( auto it = tr.timed.cbegin (); it != tr.timed.cend (); ++it )
    {
        auto& row = base.timed[ it.key () ];
        for ( const auto& v : it.value () )
            if ( !row.contains ( v ) )
                row << v;
    }
    QStringList output = base.plain;
    for ( auto it = base.timed.cbegin (); it != base.timed.cend (); ++it )
        for ( const auto& v : it.value () )
            output << '[' + stamp ( it.key () ) + ']' + v;
    if ( base.plain != tr.plain )
        output.append ( tr.plain );
    match.text = output.join ( '\n' );
}

struct Candidate
{
    Source     source;
    QString    id;
    LyricMatch match;
    int        score = 0;
};

QString key ( QString str )
{
    return str.normalized ( QString::NormalizationForm_KC ).toCaseFolded ().simplified ().remove ( ' ' );
}

bool better ( const Candidate& a, const Candidate& b )
{
    if ( a.score != b.score )
        return a.score > b.score;
    if ( a.match.synced != b.match.synced )
        return a.match.synced;
    if ( a.source != b.source )
        return a.source < b.source;
    return a.id < b.id;
}

QList<Candidate> selectSongs (
    Source            source,
    const QJsonArray& list,
    const QString&    title,
    const QString&    artist,
    qint64            duration
)
{
    QList<Candidate> songs;
    const bool       qq = source == QQ;
    const auto       t = key ( title ), a = key ( artist );
    for ( const auto& entry : list )
    {
        const auto v = entry.toObject ();
        Candidate  c{ source, qq ? v[ "songmid" ].toString () : QString::number ( v[ "id" ].toInteger () ), {} };
        if ( c.id.isEmpty () || ( !qq && c.id.toLongLong () <= 0 ) )
            continue;
        auto& m  = c.match;
        m.source = label ( source );
        m.title  = qq ? decodeEntities ( v[ "songname" ].toString () ).trimmed () : v[ "name" ].toString ().trimmed ();
        const auto name = key ( m.title );
        if ( name.isEmpty () || t.isEmpty () || !name.contains ( t ) )
            continue;
        auto artists = v[ qq ? "singer" : "artists" ].toArray ();
        if ( !qq && artists.isEmpty () )
            artists = v[ "ar" ].toArray ();
        QStringList names;
        for ( auto singer : artists )
            names << singer.toObject ()[ "name" ].toString ();
        m.artist   = names.join ( " / " );
        m.album    = qq ? decodeEntities ( v[ "albumname" ].toString () )
                        : v[ "album" ].toObject ()[ "name" ].toString ( v[ "al" ].toObject ()[ "name" ].toString () );
        m.duration = qq ? qint64 ( v[ "interval" ].toInt () ) * 1000 : v[ "duration" ].toInt ( v[ "dt" ].toInt () );
        c.score    = name == t ? 100 : 45;
        if ( !a.isEmpty () && key ( m.artist ).contains ( a ) )
            c.score += 50;
        if ( duration > 0 && m.duration > 0 )
            c.score += 20 - int ( std::min<qint64> ( 45, qAbs ( duration - m.duration ) / 500 ) );
        songs << c;
    }
    std::sort ( songs.begin (), songs.end (), better );
    QList<Candidate> chosen;
    for ( const auto& c : songs )
    {
        if ( !chosen.isEmpty () && chosen.first ().id == c.id )
            continue;
        chosen << c;
        if ( chosen.size () == 2 )
            break;
    }
    return chosen;
}
} // namespace

struct ChineseLyrics::Impl
{
    ChineseLyrics&                owner;
    QNetworkAccessManager&        network;
    QTimer*                       deadline;
    QHash<QNetworkReply*, Source> pending;
    QList<Candidate>              results;
    QStringList                   errors;
    bool                          active = false;

    Impl ( ChineseLyrics& o, QNetworkAccessManager& n, int ms )
        : owner ( o )
        , network ( n )
        , deadline ( new QTimer ( &o ) )
    {
        deadline->setSingleShot ( true );
        deadline->setInterval ( ms );
        connect (
            deadline,
            &QTimer::timeout,
            &owner,
            [ this ]
            {
                for ( auto source : std::as_const ( pending ) )
                    fail ( source, "查询超时" );
                complete ();
            }
        );
    }

    void fail ( Source s, const QString& reason )
    {
        const auto message = label ( s ) + "：" + reason;
        if ( !errors.contains ( message ) )
            errors << message;
    }

    void stop ()
    {
        active = false;
        deadline->stop ();
        const auto replies = pending.keys ();
        pending.clear ();
        for ( auto* reply : replies )
        {
            reply->disconnect ( &owner );
            reply->abort ();
            reply->deleteLater ();
        }
    }

    void complete ()
    {
        if ( !active )
            return;
        stop ();
        std::sort ( results.begin (), results.end (), better );
        QList<LyricMatch> matches;
        for ( const auto& c : std::as_const ( results ) )
            matches << c.match;
        const QString error = matches.isEmpty () ? errors.join ( "；" ) : QString{};
        emit          owner.finished ( matches, error );
    }

    void request ( Source s, const QUrl& url, std::function<void ( const QJsonObject& )> consume )
    {
        QNetworkRequest req ( url );
        req.setAttribute ( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );
        req.setAttribute ( QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual );
        req.setAttribute ( QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual );
        req.setAttribute ( QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual );
        req.setRawHeader ( "Accept", "application/json" );
        req.setRawHeader ( "User-Agent", "AstraLyrics/1.0 (Qt desktop client)" );
        req.setTransferTimeout ( 5000 );
        auto* r = network.get ( req );
        pending.insert ( r, s );
        constexpr int limit = 1024 * 1024;
        r->setReadBufferSize ( limit + 1 );
        connect (
            r,
            &QIODevice::readyRead,
            &owner,
            [ r ]
            {
                if ( r->bytesAvailable () > limit )
                    r->abort ();
            }
        );
        connect (
            r,
            &QNetworkReply::finished,
            &owner,
            [ this, r, s, consume ]
            {
                r->deleteLater ();
                if ( !pending.remove ( r ) )
                    return;
                const int status = r->attribute ( QNetworkRequest::HttpStatusCodeAttribute ).toInt ();
                if ( r->error () != QNetworkReply::NoError || status != 200 || r->bytesAvailable () > limit )
                {
                    fail ( s, status && status != 200 ? QString ( "HTTP %1" ).arg ( status ) : "请求失败或响应过大" );
                }
                else
                {
                    QJsonParseError parseError;
                    const auto      obj = QJsonDocument::fromJson ( r->readAll (), &parseError ).object ();
                    if ( parseError.error != QJsonParseError::NoError )
                        fail ( s, "响应不是 JSON" );
                    else if ( obj[ "code" ].toInt ( -1 ) != ( s == QQ ? 0 : 200 ) )
                        fail (
                            s,
                            QString ( "%1服务返回错误 %2" )
                                .arg ( r->url ().path ().contains ( "lyric" ) ? "歌词" : "搜索" )
                                .arg ( obj[ "code" ].toInt ( -1 ) )
                        );
                    else
                        consume ( obj );
                }
                if ( pending.isEmpty () )
                    complete ();
            }
        );
    }

    void fetch ( const Candidate& song )
    {
        const auto id  = QUrl::toPercentEncoding ( song.id );
        const auto url = song.source == QQ
                           ? "https://i.y.qq.com/lyric/fcgi-bin/"
                             "fcg_query_lyric_new.fcg?format=json&inCharset=utf8&outCharset=utf-8&nobase64=1&songmid="
                                 + id
                           : "https://music.163.com/api/song/lyric?os=pc&lv=-1&tv=-1&yv=-1&ytv=-1&id=" + id;
        request (
            song.source,
            QUrl::fromEncoded ( url ),
            [ this, c = song ] ( const QJsonObject& obj ) mutable
            {
                lyrics ( c.source, obj, c.match );
                if ( !c.match.text.isEmpty () )
                    results << c;
                else if (
                    c.source == QQ ? !obj.contains ( "lyric" )
                                   : !( obj.contains ( "lrc" ) || obj.contains ( "yrc" ) || obj[ "nolyric" ].toBool ()
                                         || obj[ "uncollected" ].toBool () )
                )
                    fail ( c.source, "歌词格式异常" );
            }
        );
    }

    void start ( QString title, QString artist, qint64 duration, const QStringList& sources )
    {
        stop ();
        errors.clear ();
        results.clear ();
        active = true;
        if ( title.isEmpty () )
        {
            errors << "请输入歌名";
            complete ();
            return;
        }
        deadline->start ();
        const auto query  = ( title + ' ' + artist ).simplified ();
        auto       handle = [ this, title, artist, duration ] ( Source s, QJsonValue songs )
        {
            if ( !songs.isArray () )
            {
                fail ( s, "搜索格式异常" );
                return;
            }
            for ( const auto& c : selectSongs ( s, songs.toArray (), title, artist, duration ) )
                fetch ( c );
        };
        auto url = QUrl::fromEncoded (
            "https://music.163.com/api/search/get?type=1&offset=0&limit=10&s=" + QUrl::toPercentEncoding ( query )
        );
        if ( sources.contains ( "netease" ) )
            request (
                NetEase,
                url,
                [ handle ] ( const QJsonObject& obj )
                {
                    const auto result = obj[ "result" ].toObject ();
                    if ( result[ "songCount" ].toInt ( -1 ) != 0 )
                        handle ( NetEase, result[ "songs" ] );
                }
            );
        const auto searchUrl = QUrl::fromEncoded (
            "https://c.y.qq.com/soso/fcgi-bin/client_search_cp?format=json&p=1&n=10&w="
            + QUrl::toPercentEncoding ( query )
        );
        if ( sources.contains ( "qq" ) )
            request (
                QQ,
                searchUrl,
                [ handle ] ( const QJsonObject& obj )
                {
                    handle ( QQ, obj[ "data" ].toObject ()[ "song" ].toObject ()[ "list" ] );
                }
            );
        if ( pending.isEmpty () )
            complete ();
    }
};

ChineseLyrics::ChineseLyrics ( QObject* parent )
    : QObject ( parent )
    , d ( std::make_unique<Impl> ( *this, *new QNetworkAccessManager ( this ), 10000 ) )
{
}
ChineseLyrics::ChineseLyrics ( QNetworkAccessManager& network, int ms, QObject* parent )
    : QObject ( parent )
    , d ( std::make_unique<Impl> ( *this, network, ms ) )
{
}
ChineseLyrics::~ChineseLyrics ()
{
    cancel ();
}
void ChineseLyrics::cancel ()
{
    d->stop ();
}
void ChineseLyrics::search (
    const QString&     title,
    const QString&     artist,
    qint64             durationMs,
    const QStringList& sources
)
{
    d->start ( title.simplified ().left ( 512 ), artist.simplified ().left ( 512 ), durationMs, sources );
}
