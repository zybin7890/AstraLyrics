#include "spotifyclient.h"

#include "appstorage.h"
#include "playlistwriter.h"
#include "soloist.h"
#include "spotifycache.h"
#include "spotifydata.h"
#include "tokenstore.h"

#include <algorithm>
#include <functional>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <utility>
#ifdef Q_OS_WIN
// clang-format off
#include <windows.h>
#include <dwmapi.h>
// clang-format on
#endif

using namespace spotify_data;
namespace
{
constexpr auto service  = "https://api.spotify.com/v1";
constexpr auto callback = "http://127.0.0.1:43821/callback";
using Result            = std::function<void ( const QJsonObject& )>;
using Failure           = std::function<void ( const QString& )>;
QByteArray randomUrlToken ()
{
    quint32 data[ 12 ];
    QRandomGenerator::system ()->fillRange ( data );
    return QByteArray ( reinterpret_cast<const char*> ( data ), sizeof ( data ) )
        .toBase64 ( QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals );
}
QNetworkRequest request ( const QUrl& url )
{
    QNetworkRequest r ( url );
    r.setTransferTimeout ( 12000 );
    r.setRawHeader ( "User-Agent", "AstraLyrics/1.0" );
    r.setAttribute ( QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy );
    r.setAttribute ( QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual );
    r.setAttribute ( QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual );
    return r;
}
QString page ( int offset )
{
    return "?limit=50&offset=" + QString::number ( qMax ( 0, offset ) );
}
bool rememberHome ()
{
    return !AppStorage::portable () && QSettings ().value ( "Spotify/remembered", false ).toBool ();
}
} // namespace

struct SpotifyClient::Impl
{
    SpotifyClient&        q;
    QNetworkAccessManager net;
    SpotifyCache          cache;
    Soloist               solo;
    QElapsedTimer         homeFetched;
    bool                  homeRequested = false, localHomeRead = false;
    unsigned              homeSerial = 0;
    QTcpServer            listener;
    QTimer                loginTimeout, expiry, poll, pollSoon, volumeDelay;
    QByteArray            state, verifier, token, refresh;
    QString               clientId, proposed, redirect, cover;
    QString               lastProblem;
    int                   generation = 0, listGeneration = 0, volume = 0, authGeneration = 0;
    bool                  active = false, busy = false, exchanging = false, restored = false;
    qint64                limitedUntil = 0;
    MediaTrack            track;
    QElapsedTimer         sampled;
    QPointer<QDialog>     dialog;
    QPointer<QLabel>      hint, idProblem;
    QPointer<QPushButton> login, logout;
    QPointer<QLineEdit>   idField;
    struct Grant
    {
        QByteArray token;
        qint64     until = 0;
        QString    account;
    };
    struct Consent
    {
        QString                  scope, account;
        PlaylistWriter::Approval finish;
    };
    QHash<QString, Grant>    grants;
    std::shared_ptr<Consent> consent;

    explicit Impl ( SpotifyClient& owner )
        : q ( owner )
    {
        QObject::connect (
            &solo,
            &Soloist::activeChanged,
            &q,
            [ this ] ( bool on )
            {
                volumeDelay.stop ();
                pollSoon.stop ();
                track = {};
                cover.clear ();
                emit q.soloistChanged ( on );
                if ( !active )
                    return;
                if ( !on )
                {
                    emit q.updated ( track );
                    if ( linked () )
                        update ();
                }
            }
        );
        QObject::connect (
            &solo,
            &Soloist::updated,
            &q,
            [ this ] ( const MediaTrack& value )
            {
                if ( !active || !solo.active () )
                    return;
                auto       latest   = value;
                const bool newCover = value.coverUrl != cover;
                if ( !newCover )
                    latest.cover = track.cover;
                track = latest;
                cover = value.coverUrl;
                sampled.start ();
                emit q.updated ( track );
                if ( newCover && !cover.isEmpty () )
                    cache.request ( cover, 768 );
            }
        );
        QObject::connect ( &solo, &Soloist::optionsChanged, &q, &SpotifyClient::playbackOptions );
        QObject::connect ( &solo, &Soloist::enqueued, &q, &SpotifyClient::enqueued );
        QObject::connect ( &solo, &Soloist::queueChanged, &q, &SpotifyClient::queueChanged );
        QObject::connect ( &solo, &Soloist::errorOccurred, &q, &SpotifyClient::errorOccurred );
        QObject::connect (
            &cache,
            &SpotifyCache::ready,
            &q,
            [ this ] ( const QString& url, const QImage& art )
            {
                if ( active && cover == url && track.cover.cacheKey () != art.cacheKey () )
                {
                    track.cover    = art;
                    MediaTrack now = track;
                    if ( now.playing && sampled.isValid () )
                    {
                        now.position += qRound64 ( sampled.elapsed () * now.speed );
                        if ( now.duration > 0 )
                            now.position = std::min ( now.position, now.duration );
                    }
                    emit q.updated ( now );
                }
                emit q.coverReady ( url, art );
            }
        );
        loginTimeout.setSingleShot ( true );
        expiry.setSingleShot ( true );
        poll.setInterval ( 2900 );
        pollSoon.setSingleShot ( true );
        volumeDelay.setSingleShot ( true );
        QObject::connect (
            &listener,
            &QTcpServer::newConnection,
            &q,
            [ this ]
            {
                accept ();
            }
        );
        QObject::connect (
            &loginTimeout,
            &QTimer::timeout,
            &q,
            [ this ]
            {
                loginError ( "Spotify 授权已超时，请重试。" );
            }
        );
        QObject::connect (
            &expiry,
            &QTimer::timeout,
            &q,
            [ this ]
            {
                renew ();
            }
        );
        QObject::connect (
            &poll,
            &QTimer::timeout,
            &q,
            [ this ]
            {
                update ();
            }
        );
        QObject::connect (
            &pollSoon,
            &QTimer::timeout,
            &q,
            [ this ]
            {
                update ();
            }
        );
        QObject::connect (
            &volumeDelay,
            &QTimer::timeout,
            &q,
            [ this ]
            {
                control ( "PUT", "/me/player/volume?volume_percent=" + QString::number ( volume ) );
            }
        );
    }
    bool linked () const
    {
        return !token.isEmpty ();
    }
    void restore ()
    {
        if ( restored || AppStorage::portable () )
            return;
        restored = true;
        QSettings s;
        clientId = s.value ( "Spotify/client" ).toString ();
        if ( !clientId.isEmpty () && s.value ( "Spotify/remembered", false ).toBool () )
        {
            refresh = tokenstore::read ();
            if ( !refresh.isEmpty () )
                renew ();
        }
    }
    void refreshUi ()
    {
        if ( !dialog )
            return;
        const bool waiting = listener.isListening () || exchanging;
        idField->setEnabled ( !waiting && !linked () );
        logout->setVisible ( linked () || !refresh.isEmpty () );
        login->setEnabled ( !waiting && !linked () );
        login->setText ( waiting ? "等待授权…" : linked () ? "已连接" : "在浏览器中连接" );
        if ( hint && !waiting )
            hint->setText (
                !linked ()                ? "本机播放 Spotify 即可跟随歌词，无需在此授权。"
                : AppStorage::portable () ? "已连接 Spotify。便携版仅在本次运行中保留登录。"
                                          : "已连接 Spotify，可以读取歌单和播放设备。"
            );
    }
    void inform ( const QString& error )
    {
        if ( hint )
            hint->setText ( error );
        if ( error != lastProblem )
            emit q.errorOccurred ( error );
        lastProblem = error;
    }
    void cancelLogin ()
    {
        listener.close ();
        loginTimeout.stop ();
        state.clear ();
        verifier.clear ();
        proposed.clear ();
        refreshUi ();
    }
    void loginError ( const QString& message )
    {
        cancelLogin ();
        if ( auto pending = std::exchange ( consent, {} ) )
            pending->finish ( message );
        else
            inform ( message );
    }
    void disconnect ()
    {
        ++generation;
        ++authGeneration;
        busy       = false;
        exchanging = false;
        grants.clear ();
        if ( consent )
            loginError ( "已断开 Spotify 连接。" );
        cancelLogin ();
        token.clear ();
        refresh.clear ();
        expiry.stop ();
        poll.stop ();
        pollSoon.stop ();
        volumeDelay.stop ();
        track = {};
        cover.clear ();
        limitedUntil = 0;
        ++homeSerial;
        cache.clear ();
        homeFetched.invalidate ();
        localHomeRead = false;
        emit q.recentReady ( {} );
        emit q.playlistsReady ( {} );
        if ( !AppStorage::portable () )
            QSettings ().remove ( "Spotify/remembered" );
        const bool erased = tokenstore::save ( {} );
        emit       q.connectionChanged ( false );
        if ( solo.active () )
            solo.publish ();
        else
            emit q.updated ( track );
        refreshUi ();
        if ( !erased )
            inform ( "已断开连接。请在系统凭据管理器中移除 AstraLyrics/Spotify。" );
    }
    void startLogin ( QString id )
    {
        const QRegularExpression match ( "^[a-zA-Z0-9]{32}$" );
        if ( !match.match ( id ).hasMatch () )
        {
            if ( consent )
            {
                loginError ( "请重新连接 Spotify。" );
                return;
            }
            idProblem->show ();
            idField->setFocus ( Qt::OtherFocusReason );
            idField->selectAll ();
            return;
        }
        cancelLogin ();
        if ( !listener.listen ( QHostAddress::LocalHost, 43821 ) && !listener.listen ( QHostAddress::LocalHost, 0 ) )
        {
            loginError ( "无法启动本机授权回调，请稍后重试。" );
            return;
        }
        redirect                = QStringLiteral ( "http://127.0.0.1:%1/callback" ).arg ( listener.serverPort () );
        state                   = randomUrlToken ();
        verifier                = randomUrlToken ();
        proposed                = id;
        const QByteArray params = form (
            { { "response_type", "code" },
                { "client_id", id },
                { "redirect_uri", redirect },
                { "code_challenge_method", "S256" },
                { "code_challenge", QString::fromLatin1 ( challenge ( verifier ) ) },
                { "state", QString::fromLatin1 ( state ) },
                { "scope",
                    consent
                        ? consent->scope
                        : QStringLiteral (
                              "user-read-playback-state user-modify-playback-state user-read-recently-played "
                              "playlist-read-private playlist-read-collaborative user-library-read user-library-modify"
                          ) } }
        );
        loginTimeout.start ( 180000 );
        refreshUi ();
        if ( hint )
            hint->setText ( "请在浏览器中完成 Spotify 授权。" );
        if ( !QDesktopServices::openUrl ( QUrl::fromEncoded ( "https://accounts.spotify.com/authorize?" + params ) ) )
        {
            loginError ( "无法打开系统浏览器。" );
        }
    }
    void accept ()
    {
        while ( listener.hasPendingConnections () )
        {
            auto* socket = listener.nextPendingConnection ();
            QTimer::singleShot (
                6000,
                socket,
                [ socket ]
                {
                    socket->deleteLater ();
                }
            );
            socket->setReadBufferSize ( 16384 );
            const auto handle = [ this, socket ]
            {
                if ( !socket->canReadLine () )
                    return;
                const auto       parts  = socket->readLine ( 16384 ).trimmed ().split ( ' ' );
                const QUrl       target = QUrl::fromEncoded ( parts.value ( 1 ), QUrl::StrictMode );
                QUrlQuery        args ( target );
                const auto       code = args.queryItemValue ( "code", QUrl::FullyDecoded );
                const bool       ok   = listener.isListening () && parts.value ( 0 ) == "GET" && target.isValid ()
                                     && target.isRelative () && target.host ().isEmpty () && target.path () == "/callback"
                                     && !state.isEmpty () && args.queryItemValue ( "state" ).toLatin1 () == state;
                const QByteArray msg  = ok && !code.isEmpty ()
                                          ? "Spotify authorization received. You can return to Astra Lyrics."
                                          : "No connection was made.";
                socket->write (
                    QByteArray ( "HTTP/1.1 " ) + ( ok ? "200 OK" : "400 Bad Request" )
                    + "\r\nContent-Type: text/plain; charset=utf-8\r\nCache-Control: no-store\r\nConnection: "
                      "close\r\nContent-Length: "
                    + QByteArray::number ( msg.size () ) + "\r\n\r\n" + msg
                );
                socket->disconnectFromHost ();
                if ( !ok )
                    return;
                const auto nextId = proposed;
                const auto proof  = verifier;
                cancelLogin ();
                if ( code.isEmpty () )
                {
                    loginError ( "未获得授权。" );
                    return;
                }
                const auto body = form (
                    { { "grant_type", "authorization_code" },
                        { "client_id", nextId },
                        { "code", code },
                        { "redirect_uri", redirect },
                        { "code_verifier", QString::fromLatin1 ( proof ) } }
                );
                if ( consent )
                    exchangeGrant ( body );
                else
                    exchange ( body, nextId, true );
            };
            QObject::connect ( socket, &QTcpSocket::readyRead, socket, handle );
            if ( socket->bytesAvailable () )
                handle ();
        }
    }
    void renew ()
    {
        if ( refresh.isEmpty () || exchanging )
            return;
        exchange (
            form (
                { { "grant_type", "refresh_token" },
                    { "client_id", clientId },
                    { "refresh_token", QString::fromLatin1 ( refresh ) } }
            ),
            clientId,
            false
        );
    }
    void exchange ( const QByteArray& body, const QString& id, bool first )
    {
        exchanging       = true;
        const int serial = ++authGeneration;
        refreshUi ();
        auto r = request ( QUrl ( "https://accounts.spotify.com/api/token" ) );
        r.setHeader ( QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded" );
        auto* reply = net.post ( r, body );
        QObject::connect (
            reply,
            &QNetworkReply::finished,
            &q,
            [ this, reply, serial, id, first ]
            {
                reply->deleteLater ();
                if ( serial != authGeneration )
                    return;
                exchanging        = false;
                const auto json   = QJsonDocument::fromJson ( reply->readAll () ).object ();
                auto       access = json.value ( "access_token" ).toString ().toLatin1 ();
                const int  status = reply->attribute ( QNetworkRequest::HttpStatusCodeAttribute ).toInt ();
                if ( reply->error () != QNetworkReply::NoError || status != 200 || access.isEmpty () )
                {
                    if ( !first && json.value ( "error" ).toString () == "invalid_grant" )
                        disconnect ();
                    else if ( !first )
                        expiry.start ( 60000 );
                    refreshUi ();
                    inform (
                        first ? "连接未完成。请核对 Client ID 和回调地址。"
                              : "Spotify 授权未更新，请检查网络或重新连接。"
                    );
                    return;
                }
                const bool was  = linked ();
                clientId        = id;
                token           = access;
                auto newRefresh = json.value ( "refresh_token" ).toString ().toLatin1 ();
                if ( first || !newRefresh.isEmpty () )
                    refresh = newRefresh;
                const bool persistent = !refresh.isEmpty () && tokenstore::save ( refresh );
                if ( !AppStorage::portable () )
                {
                    QSettings s;
                    s.setValue ( "Spotify/client", id );
                    s.setValue ( "Spotify/remembered", persistent );
                }
                expiry.start ( qBound ( 15, json.value ( "expires_in" ).toInt ( 3600 ) - 75, 86400 ) * 1000 );
                lastProblem.clear ();
                refreshUi ();
                if ( !persistent && hint && !AppStorage::portable () )
                    hint->setText ( "已连接，本次会话有效。系统密钥库不可用。" );
                if ( !was )
                    emit q.connectionChanged ( true );
                if ( !was && homeRequested )
                    home ( false );
                if ( active )
                {
                    poll.start ();
                    update ();
                }
            }
        );
    }
    void api (
        QByteArray             verb,
        QString                path,
        QByteArray             body,
        Result                 done,
        bool                   quiet     = false,
        Failure                failed    = {},
        const QByteArray&      grant     = {},
        std::function<void ()> uncertain = {}
    )
    {
        auto report = [ this, quiet, failed ] ( const QString& message )
        {
            if ( failed )
                failed ( message );
            else if ( !quiet )
                inform ( message );
        };
        if ( !linked () )
        {
            report ( "请先连接 Spotify Web API。" );
            return;
        }
        if ( QDateTime::currentMSecsSinceEpoch () < limitedUntil )
        {
            report ( "Spotify 请求已受限，请稍后重试。" );
            return;
        }
        const int serial = generation;
        auto      r      = request ( QUrl::fromEncoded ( QByteArray ( service ) + path.toUtf8 () ) );
        r.setRawHeader ( "Authorization", "Bearer " + ( grant.isEmpty () ? token : grant ) );
        if ( !body.isEmpty () )
            r.setHeader ( QNetworkRequest::ContentTypeHeader, "application/json" );
        auto* reply = verb == "GET" ? net.get ( r ) : net.sendCustomRequest ( r, verb, body );
        QObject::connect (
            reply,
            &QNetworkReply::finished,
            &q,
            [ =, this ]
            {
                reply->deleteLater ();
                if ( serial != generation )
                    return;
                if ( quiet )
                    busy = false;
                if ( quiet && solo.active () )
                    return;
                const int status = reply->attribute ( QNetworkRequest::HttpStatusCodeAttribute ).toInt ();
                if ( uncertain
                     && ( !status || status == 408 || status >= 500
                          || ( status >= 200 && status < 300
                               && ( reply->error () != QNetworkReply::NoError
                                    || ( ( verb == "PUT" || verb == "DELETE" ) && status != 200 ) ) ) ) )
                {
                    uncertain ();
                    return;
                }
                if ( status == 401 && !grant.isEmpty () )
                {
                    for ( auto it = grants.begin (); it != grants.end (); )
                        if ( it->token == grant )
                            it = grants.erase ( it );
                        else
                            ++it;
                    report ( "歌单授权已失效，请再次授权。" );
                    return;
                }
                if ( status == 401 && !refresh.isEmpty () )
                {
                    renew ();
                    report ( "Spotify 正在更新授权，稍后可重试。" );
                    return;
                }
                if ( reply->error () != QNetworkReply::NoError || status < 200 || status >= 300 )
                {
                    if ( quiet && track.available )
                    {
                        track = {};
                        cover.clear ();
                        emit q.updated ( track );
                    }
                    const bool control = path.startsWith ( "/me/player/" ) && verb != "GET";
                    if ( status == 429 )
                    {
                        const bool quota   = QJsonDocument::fromJson ( reply->readAll () )
                                                 .object ()
                                                 .value ( "error" )
                                                 .toObject ()
                                                 .value ( "reason" )
                                                 .toString ()
                                          == "QUOTA_EXCEEDED";
                        const int  seconds = qMax ( 2, reply->rawHeader ( "Retry-After" ).toInt () );
                        limitedUntil       = QDateTime::currentMSecsSinceEpoch () + seconds * 1000LL;
                        report (
                            ( quota ? QStringLiteral ( "Spotify 请求额度已用完" )
                                    : QStringLiteral ( "Spotify 请求频繁" ) )
                            + QStringLiteral ( "，%1 秒后重试。" ).arg ( seconds )
                        );
                    }
                    else if ( status == 403 && control )
                        report ( "无法控制播放，请检查 Premium 资格、设备和授权。" );
                    else if (
                        ( status == 403 || status == 404 ) && verb == "GET" && path.startsWith ( "/playlists/" )
                        && path.contains ( "/items?" )
                    )
                        report ( status == 403 ? "当前账户无权读取歌单曲目。" : "Spotify 未提供这份歌单的曲目。" );
                    else if ( status == 403 )
                        report ( "Spotify 暂未允许访问，请检查账户授权和内容可见性。" );
                    else if ( status == 404 && control )
                        report ( "未找到活动设备，请先在 Spotify 播放一首歌。" );
                    else if ( status == 404 )
                        report ( "Spotify 未找到该内容，或它暂时不可用。" );
                    else if ( status == 401 )
                        report ( "授权已失效，请重新连接 Spotify。" );
                    else
                        report ( QStringLiteral ( "Spotify 请求失败（%1）" )
                                .arg ( status ? QString::number ( status ) : QStringLiteral ( "网络错误" ) ) );
                    return;
                }
                lastProblem.clear ();
                if ( done )
                {
                    const auto doc = QJsonDocument::fromJson ( reply->readAll () );
                    done ( doc.isArray () ? QJsonObject{ { "items", doc.array () } } : doc.object () );
                }
            }
        );
    }

    // A playlist write never replaces the browsing token or its refresh
    // credential. Keep each requested scope only in memory until it expires.
    QByteArray writeToken ( const QString& scope ) const
    {
        const auto grant = grants.value ( scope );
        return linked () && grant.until > QDateTime::currentMSecsSinceEpoch () ? grant.token : QByteArray ();
    }
    void exchangeGrant ( const QByteArray& body )
    {
        auto r = request ( QUrl ( "https://accounts.spotify.com/api/token" ) );
        r.setHeader ( QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded" );
        auto* reply = net.post ( r, body );
        QObject::connect (
            reply,
            &QNetworkReply::finished,
            &q,
            [ this, reply, pending = consent ]
            {
                reply->deleteLater ();
                if ( pending != consent )
                    return;
                const auto json    = QJsonDocument::fromJson ( reply->readAll () ).object ();
                const auto grant   = json.value ( "access_token" ).toString ().toLatin1 ();
                const auto seconds = json.value ( "expires_in" ).toInt ();
                if ( reply->error () != QNetworkReply::NoError || grant.isEmpty () || seconds <= 30
                     || !json.value ( "scope" ).toString ().split ( ' ' ).contains ( pending->scope ) )
                {
                    loginError ( "未获得所需的歌单权限，请重试。" );
                    return;
                }
                const auto until = QDateTime::currentMSecsSinceEpoch () + ( seconds - 30 ) * 1000LL;
                api (
                    "GET",
                    "/me",
                    {},
                    [ this, pending, grant, until ] ( const QJsonObject& data )
                    {
                        if ( pending != consent )
                            return;
                        if ( data.value ( "account_id" ).toString () != pending->account )
                        {
                            loginError ( "授权账户与当前 Spotify 账户不符，未写入歌单。" );
                            return;
                        }
                        grants.insert ( pending->scope, { grant, until, pending->account } );
                        consent.reset ();
                        pending->finish ( {} );
                    },
                    false,
                    [ this, pending ] ( const QString& message )
                    {
                        if ( pending == consent )
                            loginError ( message );
                    },
                    grant
                );
            }
        );
    }
    PlaylistWriter* writer ( QObject* owner )
    {
        PlaylistWriter::Backend backend;
        backend.granted = [ this ] ( const QString& scope, const QString& account )
        {
            return !writeToken ( scope ).isEmpty ()
                && ( account.isEmpty () || grants.value ( scope ).account == account );
        };
        backend.authorize =
            [ this, owner ] ( const QString& scope, const QString& account, PlaylistWriter::Approval finish )
        {
            if ( !linked () || account.isEmpty () )
            {
                finish ( "请先连接 Spotify。" );
                return;
            }
            if ( consent || listener.isListening () || exchanging || dialog )
            {
                finish ( "Spotify 正在更新授权，请稍后重试。" );
                return;
            }
            consent = std::make_shared<Consent> ( scope, account, std::move ( finish ) );
            QObject::connect (
                owner,
                &QObject::destroyed,
                &q,
                [ this, weak = std::weak_ptr ( consent ) ]
                {
                    if ( consent && weak.lock () == consent )
                    {
                        consent.reset ();
                        cancelLogin ();
                    }
                }
            );
            startLogin ( clientId );
        };
        backend.request = [ this ] (
                              const QByteArray&     method,
                              const QString&        path,
                              const QJsonObject&    body,
                              const QString&        scope,
                              PlaylistWriter::Reply done
                          )
        {
            const auto grant = writeToken ( scope );
            if ( !body.isEmpty () && grant.isEmpty () )
            {
                done ( {}, "歌单授权已失效，请再次授权。", false );
                return;
            }
            const auto bytes =
                body.isEmpty () ? QByteArray () : QJsonDocument ( body ).toJson ( QJsonDocument::Compact );
            api(method,path,bytes,[done](const QJsonObject &data){done(data,{},false);},
                false,[done](const QString &error){done({},error,false);},grant,
                bytes.isEmpty()?std::function<void()>{}:[done]{done({},{},true);});
        };
        return new PlaylistWriter ( std::move ( backend ), owner );
    }

    void home ( bool refreshNow )
    {
        using Shelf   = SpotifyCache::Shelf;
        homeRequested = true;
        if ( !localHomeRead && rememberHome () )
        {
            localHomeRead        = true;
            const auto recent    = SpotifyCache::read ( Shelf::Recent );
            const auto playlists = SpotifyCache::read ( Shelf::Playlists );
            if ( !recent.isEmpty () )
                emit q.recentReady ( recent );
            if ( !playlists.isEmpty () )
                emit q.playlistsReady ( playlists );
        }
        if ( !linked () || ( !refreshNow && homeFetched.isValid () && homeFetched.elapsed () < 45000 ) )
            return;
        const auto serial = ++homeSerial;
        homeFetched.start ();
        auto get = [ this, serial ] ( Shelf key, const QString& path )
        {
            api (
                "GET",
                path,
                {},
                [ this, key, serial ] ( const QJsonObject& o )
                {
                    if ( serial != homeSerial || !o.value ( "items" ).isArray () )
                        return;
                    QList<SpotifyItem> distinct;
                    QSet<QString>      seen;
                    const auto         all = catalog ( o );
                    for ( const auto& item : all )
                    {
                        if ( seen.contains ( item.uri ) )
                            continue;
                        seen.insert ( item.uri );
                        distinct.append ( item );
                        if ( distinct.size () == 20 )
                            break;
                    }
                    if ( rememberHome () )
                        SpotifyCache::write ( key, distinct );
                    if ( key == Shelf::Recent )
                        emit q.recentReady ( distinct );
                    else
                        emit q.playlistsReady ( distinct );
                }
            );
        };
        get ( Shelf::Recent, "/me/player/recently-played?limit=30" );
        get ( Shelf::Playlists, "/me/playlists?limit=20" );
    }
    void list ( const QString& path, bool overview = false )
    {
        const int serial = ++listGeneration;
        api (
            "GET",
            path,
            {},
            [ this, serial, path, overview ] ( const QJsonObject& o )
            {
                if ( serial != listGeneration )
                    return;
                if ( overview )
                {
                    const auto result = searchOverview ( o );
                    if ( result )
                        emit q.overviewReady ( *result );
                    else
                        emit q.pageFailed ( "Spotify 未返回有效的搜索结果，请稍后重试。" );
                    return;
                }
                const auto entries =
                    path == "/me/player/queue"                  ? o.value ( "queue" )
                    : path.startsWith ( "/search?type=artist" ) ? o.value ( "artists" ).toObject ().value ( "items" )
                    : path.startsWith ( "/search?type=album" )  ? o.value ( "albums" ).toObject ().value ( "items" )
                    : path.startsWith ( "/search?type=track" )  ? o.value ( "tracks" ).toObject ().value ( "items" )
                    : path.startsWith ( "/search?type=playlist" )
                        ? o.value ( "playlists" ).toObject ().value ( "items" )
                        : o.value ( "items" );
                if ( !entries.isArray () )
                {
                    emit q.pageFailed ( "Spotify 未返回可读取的列表，请稍后重试。" );
                    return;
                }
                emit q.pageReady ( catalogPage ( o ) );
            },
            false,
            [ this, serial ] ( const QString& message )
            {
                if ( serial == listGeneration )
                    emit q.pageFailed ( message );
            }
        );
    }
    void update ()
    {
        if ( !active || !linked () || solo.active () || busy || QDateTime::currentMSecsSinceEpoch () < limitedUntil )
            return;
        busy = true;
        api (
            "GET",
            "/me/player",
            {},
            [ this ] ( const QJsonObject& o )
            {
                if ( !active )
                    return;
                MediaTrack    latest = playback ( o );
                const QString image  = coverUrl ( o.value ( "item" ).toObject () );
                if ( cover == image )
                    latest.cover = track.cover;
                const bool newArt = cover != image;
                cover             = image;
                track             = latest;
                sampled.start ();
                emit q.updated ( track );
                if ( !track.available )
                    return;
                emit q.playbackOptions (
                    o.value ( "device" ).toObject ().value ( "volume_percent" ).toInt ( -1 ),
                    o.value ( "shuffle_state" ).toBool (),
                    o.value ( "repeat_state" ).toString ( "off" )
                );
                if ( newArt && !image.isEmpty () )
                    cache.request ( image, 768 );
            },
            true
        );
    }
    void control ( QByteArray verb, const QString& url, const QJsonObject& body = {} )
    {
        api (
            verb,
            url,
            body.isEmpty () ? QByteArray () : QJsonDocument ( body ).toJson ( QJsonDocument::Compact ),
            [ this ] ( const auto& )
            {
                pollSoon.start ( 260 );
            }
        );
    }
    void show ( QWidget* parent )
    {
        if ( consent )
        {
            inform ( "请先完成歌单授权。" );
            return;
        }
        if ( dialog )
        {
            dialog->raise ();
            dialog->activateWindow ();
            return;
        }
        restore ();
        QDialog panel ( parent );
        dialog = &panel;
        panel.setWindowTitle ( "Spotify 连接" );
        const auto room  = panel.screen ()->availableGeometry ().size ();
        const int  width = qBound ( 376, qMin ( room.width () - 20, parent ? parent->window ()->width () : 552 ), 552 );
        panel.setMinimumSize ( qMin ( 390, width ), 300 );
        panel.resize ( width, qBound ( 314, room.height () - 54, 490 ) );
        panel.setStyleSheet (
            "QDialog { background:#17191c; color:#fbfbfc; }"
            "QLabel { background:transparent; color:#c9cdd1;font-size:14px; }"
            "QLabel#title {font-size:23px;color:#fafafa;font-weight:700;}"
            "QLabel#caption {font-weight:600;color:#ededee;}"
            "QLabel#spotifyStatus {background:#1c3028; color:#abedca; font-size:13px; border-radius:10px; padding:10px "
            "12px;}"
            "QLineEdit { background:#24262b;border:1px solid #41454b;color:white;border-radius:9px;padding:9px "
            "12px;selection-background-color:#227a4a;selection-color:white; }"
            "QLineEdit:focus { border:1px solid #54df8a; }"
            "QPushButton {background:#303338;color:#f9f9f9;outline:0;border:1px solid "
            "transparent;border-radius:19px;min-height:36px;padding:0 11px;font-size:13px;font-weight:600;}"
            "QPushButton:hover {background:#42454a;} QPushButton:pressed {background:#25282c;}"
            "QPushButton#login {background:#39df78; color:#071c0e;} QPushButton#login:hover {background:#58f394;}"
            "QPushButton:disabled,QPushButton#login:disabled {background:#34363a;color:#aaacb2;}"
            "QPushButton:focus {border:1px solid white;}"
            "QTabWidget::pane {background:transparent;border:none;padding:0;margin:0;}"
            "QScrollArea {background:transparent;border:none;}"
            "QTabBar::tab {background:#292c31;color:#c3c8cc;border:1px solid transparent;border-radius:17px;"
            "min-width:120px;padding:8px 14px;margin-right:8px;font-size:14px;font-weight:600;}"
            "QTabBar::tab:hover {background:#383e43;}"
            "QTabBar::tab:selected {background:#234938;color:#95f8bc;border-color:#397455;}"
        );
        auto* root = new QVBoxLayout ( &panel );
        root->setContentsMargins ( 16, 16, 16, 16 );
        auto* tabs = new QTabWidget ( &panel );
        tabs->setObjectName ( "spotifyPages" );
        tabs->setDocumentMode ( true );
        tabs->tabBar ()->setDrawBase ( false );
        auto page = [ tabs ] ( QWidget* content, const QString& name )
        {
            auto* scroll = new QScrollArea ( tabs );
            scroll->setWidgetResizable ( true );
            scroll->setFrameShape ( QFrame::NoFrame );
            scroll->setHorizontalScrollBarPolicy ( Qt::ScrollBarAlwaysOff );
            scroll->setWidget ( content );
            scroll->viewport ()->setAutoFillBackground ( false );
            content->setAutoFillBackground ( false );
            tabs->addTab ( scroll, name );
            return scroll;
        };
        auto* account     = new QWidget ( tabs );
        auto* accountView = page ( account, "Spotify 账户" );
        page ( solo.settingsPage ( tabs ), "本机 Soloist" );
        root->addWidget ( tabs );
        auto*      box         = new QVBoxLayout ( account );
        const bool shortScreen = room.height () < 455;
        box->setContentsMargins ( 3, shortScreen ? 8 : 15, 6, 1 );
        box->setSpacing ( shortScreen ? 6 : 12 );
        if ( !shortScreen )
        {
            auto* title = new QLabel ( "连接 Spotify" );
            title->setObjectName ( "title" );
            box->addWidget ( title );
        }
        hint = new QLabel;
        hint->setWordWrap ( true );
        hint->setObjectName ( "spotifyStatus" );
        box->addWidget ( hint );
        auto* instructions = new QHBoxLayout;
        auto* details      = new QLabel ( "1  在应用中登记回调地址" );
        details->setObjectName ( "caption" );
        instructions->addWidget ( details );
        instructions->addStretch ();
        auto* setup = new QPushButton ( "开发者面板" );
        setup->setObjectName ( "spotifyDashboard" );
        setup->setToolTip ( "在浏览器中打开 Spotify 开发者面板" );
        instructions->addWidget ( setup );
        box->addLayout ( instructions );
        auto* address = new QHBoxLayout;
        auto* uri     = new QLineEdit ( callback );
        uri->setObjectName ( "spotifyCallback" );
        uri->setReadOnly ( true );
        uri->setAccessibleName ( "回调地址" );
        uri->setToolTip ( callback );
        uri->setCursorPosition ( 0 );
        details->setBuddy ( uri );
        address->addWidget ( uri, 1 );
        auto* copy = new QPushButton ( "复制地址" );
        copy->setObjectName ( "spotifyCopy" );
        copy->setAccessibleName ( "复制回调地址" );
        address->addWidget ( copy );
        box->addLayout ( address );
        QObject::connect (
            copy,
            &QPushButton::clicked,
            &panel,
            [ copy ]
            {
                QApplication::clipboard ()->setText ( callback );
                copy->setText ( "复制成功" );
                QTimer::singleShot (
                    1650,
                    copy,
                    [ copy ]
                    {
                        copy->setText ( "复制地址" );
                    }
                );
            }
        );
        auto* idLabel = new QLabel ( "2  填写同一应用的 Client ID" );
        idLabel->setObjectName ( "caption" );
        box->addWidget ( idLabel );
        idField = new QLineEdit ( clientId );
        idField->setObjectName ( "spotifyClientId" );
        idField->setPlaceholderText ( "32 位应用 ID，无需填写密钥" );
        idField->setMaxLength ( 32 );
        idField->setClearButtonEnabled ( true );
        idLabel->setBuddy ( idField );
        box->addWidget ( idField );
        idProblem = new QLabel ( "请填写开发者面板中的 32 位 Client ID。" );
        idProblem->setObjectName ( "spotifyIdProblem" );
        idProblem->setStyleSheet ( "color:#ffb8a6;" );
        idProblem->setWordWrap ( true );
        idProblem->hide ();
        box->addWidget ( idProblem );
        QObject::connect ( idField, &QLineEdit::textEdited, idProblem, &QLabel::hide );
        auto* explain =
            new QLabel ( "授权后可搜索曲库，读取歌单、最近播放和设备，控制播放及管理收藏。断开连接后会清除本地缓存。" );
        explain->setWordWrap ( true );
        box->addWidget ( explain );
        auto* bar     = new QWidget ( &panel );
        auto* actions = new QHBoxLayout ( bar );
        actions->setContentsMargins ( 3, 4, 6, 1 );
        actions->setSpacing ( 8 );
        logout       = new QPushButton ( "断开" );
        login        = new QPushButton ( "连接" );
        auto* finish = new QPushButton ( "完成" );
        for ( auto* button : { setup, copy, logout.data (), login.data (), finish } )
        {
            button->setCursor ( Qt::PointingHandCursor );
            button->setAutoDefault ( false );
        }
        login->setObjectName ( "login" );
        login->setDefault ( true );
        actions->addWidget ( logout );
        actions->addStretch ();
        actions->addWidget ( login );
        actions->addWidget ( finish );
        box->addStretch ();
        root->addWidget ( bar );
        QObject::connect (
            tabs,
            &QTabWidget::currentChanged,
            &panel,
            [ this, bar ] ( int page )
            {
                bar->setVisible ( page == 0 );
                login->setDefault ( page == 0 );
                if ( !page && idField->isEnabled () )
                    idField->setFocus ( Qt::OtherFocusReason );
            }
        );
        if ( solo.enabled () )
            tabs->setCurrentIndex ( 1 );
        QObject::connect (
            setup,
            &QPushButton::clicked,
            &panel,
            []
            {
                QDesktopServices::openUrl ( QUrl ( "https://developer.spotify.com/dashboard" ) );
            }
        );
        QObject::connect ( finish, &QPushButton::clicked, &panel, &QDialog::accept );
        QObject::connect (
            logout,
            &QPushButton::clicked,
            &panel,
            [ this ]
            {
                disconnect ();
            }
        );
        QObject::connect (
            login,
            &QPushButton::clicked,
            &panel,
            [ this, accountView ]
            {
                startLogin ( idField->text ().trimmed () );
                if ( idProblem && idProblem->isVisible () )
                    QTimer::singleShot (
                        0,
                        accountView,
                        [ this, accountView ]
                        {
                            accountView->ensureWidgetVisible ( idProblem );
                        }
                    );
            }
        );
        refreshUi ();
        if ( tabs->currentIndex () == 0 && idField->isEnabled () )
            idField->setFocus ( Qt::OtherFocusReason );
#ifdef Q_OS_WIN
        auto hwnd = reinterpret_cast<HWND> ( panel.winId () );
        int  dark = 1, round = 2;
        DwmSetWindowAttribute ( hwnd, 20, &dark, sizeof ( dark ) );
        DwmSetWindowAttribute ( hwnd, 33, &round, sizeof ( round ) );
#endif
        panel.exec ();
        if ( listener.isListening () )
            cancelLogin ();
        dialog = nullptr;
    }
};

SpotifyClient::SpotifyClient ( QObject* p )
    : QObject ( p )
    , d ( std::make_unique<Impl> ( *this ) )
{
}
SpotifyClient::~SpotifyClient () = default;
bool SpotifyClient::connected () const
{
    return d->linked ();
}
bool SpotifyClient::soloistActive () const
{
    return d->solo.active ();
}
void SpotifyClient::loadHome ( bool refresh )
{
    d->home ( refresh );
}
void SpotifyClient::requestCover ( const QString& url, int size )
{
    d->cache.request ( url, size );
}
void SpotifyClient::launchSpotify ()
{
    if ( !QDesktopServices::openUrl ( QUrl ( "spotify:" ) ) )
        emit errorOccurred ( "未找到 Spotify，请先启动客户端或选择已连接的设备。" );
}
void SpotifyClient::checkSaved ( const QString& uri )
{
    if ( !validUri ( uri, "track" ) || !connected () )
        return;
    d->api (
        "GET",
        "/me/library/contains?uris=" + encoded ( uri ),
        {},
        [ this, uri ] ( const QJsonObject& data )
        {
            const auto results = data.value ( "items" ).toArray ();
            if ( results.size () == 1 && results.first ().isBool () )
                emit savedChanged ( uri, results.first ().toBool () );
        }
    );
}
void SpotifyClient::saveTrack ( const QString& uri, bool save )
{
    if ( !validUri ( uri, "track" ) )
    {
        emit errorOccurred ( "无效的歌曲地址" );
        return;
    }
    d->api (
        save ? "PUT" : "DELETE",
        "/me/library?uris=" + encoded ( uri ),
        {},
        [ this, uri, save ] ( const auto& )
        {
            emit savedChanged ( uri, save );
        }
    );
}
void SpotifyClient::checkAlbums ( const QStringList& uris )
{
    const auto path = albumLibraryPath ( uris, true );
    if ( path.isEmpty () )
    {
        emit albumStatesFailed ( uris, "请选择有效的专辑。" );
        return;
    }
    d->api (
        "GET",
        path,
        {},
        [ this, uris ] ( const QJsonObject& data )
        {
            const auto states = albumStates ( uris, data );
            if ( states.isEmpty () )
                emit albumStatesFailed ( uris, "未能确认专辑收藏状态。" );
            else
                emit albumStatesReady ( states );
        },
        false,
        [ this, uris ] ( const QString& error )
        {
            emit albumStatesFailed ( uris, error );
        }
    );
}
void SpotifyClient::saveAlbum ( const QString& uri, bool save )
{
    const auto path = albumLibraryPath ( { uri }, false );
    if ( path.isEmpty () )
    {
        emit albumSaveFinished ( uri, save, "无效的专辑地址。" );
        return;
    }
    d->api (
        save ? "PUT" : "DELETE",
        path,
        {},
        [ this, uri, save ] ( const auto& )
        {
            emit albumSaveFinished ( uri, save, {} );
        },
        false,
        [ this, uri, save ] ( const QString& error )
        {
            emit albumSaveFinished ( uri, save, error );
        }
    );
}
void SpotifyClient::showSettings ( QWidget* parent )
{
    d->show ( parent );
}
void SpotifyClient::setEnabled ( bool enabled )
{
    d->active = enabled;
    if ( enabled )
    {
        d->solo.restore ();
        if ( d->solo.active () )
            d->solo.publish ();
        d->restore ();
        if ( d->linked () )
        {
            d->poll.start ();
            d->update ();
        }
    }
    else
    {
        d->poll.stop ();
        d->pollSoon.stop ();
        d->track = {};
        d->cover.clear ();
    }
}
void SpotifyClient::cancelList ()
{
    ++d->listGeneration;
}
void SpotifyClient::search ( const QString& query, SpotifySearch type, int offset )
{
    const QString path = searchPath ( query, type, offset );
    if ( path.isEmpty () )
    {
        cancelList ();
        emit pageFailed ( "请输入 1 至 250 个字符，或选择有效的页码。" );
        return;
    }
    d->list ( path, type == SpotifySearch::All );
}
void SpotifyClient::savedAlbums ( int offset )
{
    d->list ( "/me/albums" + page ( offset ) );
}
void SpotifyClient::resolveShare ( const QString& uri )
{
    const int  serial = ++d->listGeneration;
    const auto path   = sharedPath ( uri );
    if ( path.isEmpty () )
    {
        emit pageFailed ( "不支持这个 Spotify 分享链接。" );
        return;
    }
    d->api (
        "GET",
        path,
        {},
        [ this, serial, uri ] ( const QJsonObject& data )
        {
            if ( serial != d->listGeneration )
                return;
            const auto item = sharedItem ( uri, data );
            if ( item.uri.isEmpty () )
            {
                emit pageFailed ( "Spotify 未返回对应的分享内容，请检查链接。" );
                return;
            }
            SpotifyPage tracks;
            // A complete album response already includes its first page.
            const auto first = data.value ( "tracks" ).toObject ();
            if ( validUri ( uri, "album" ) && first.value ( "items" ).isArray ()
                 && first.value ( "offset" ).toInt () == 0 )
                tracks = catalogPage ( first );
            emit shareReady ( item, tracks );
        },
        false,
        [ this, serial ] ( const QString& error )
        {
            if ( serial == d->listGeneration )
                emit pageFailed ( error );
        }
    );
}
void SpotifyClient::artistAlbums ( const QString& uri, SpotifyReleases group, int offset )
{
    const auto path = artistAlbumsPath ( uri, group, offset );
    if ( path.isEmpty () )
    {
        cancelList ();
        emit pageFailed ( "无效的艺人地址或页码。" );
        return;
    }
    d->list ( path );
}
void SpotifyClient::artistProfile ( const QString& uri )
{
    if ( !validUri ( uri, "artist" ) || !connected () )
        return;
    // Optional portrait. A missing profile must not discard the discography.
    d->api (
        "GET",
        "/artists/" + uri.section ( ':', 2 ),
        {},
        [ this, uri ] ( const QJsonObject& data )
        {
            const auto profile = spotify_data::artistProfile ( data );
            if ( profile.uri == uri )
                emit artistReady ( profile );
        },
        false,
        [] ( const QString& )
        {
        }
    );
}
void SpotifyClient::likedTracks ( int offset )
{
    d->list ( "/me/tracks" + page ( offset ) );
}
void SpotifyClient::playlists ( int offset )
{
    d->list ( "/me/playlists" + page ( offset ) );
}
PlaylistWriter* SpotifyClient::playlistWriter ( QObject* parent )
{
    return d->writer ( parent );
}
void SpotifyClient::playlistTracks ( const QString& uri, int offset )
{
    if ( !validUri ( uri, "playlist" ) )
    {
        cancelList ();
        emit pageFailed ( "无效的歌单地址" );
        return;
    }
    d->list ( "/playlists/" + uri.section ( ':', 2 ) + "/items" + page ( offset ) + "&additional_types=track,episode" );
}
void SpotifyClient::albumTracks ( const QString& uri, int offset )
{
    if ( !validUri ( uri, "album" ) )
    {
        cancelList ();
        emit pageFailed ( "无效的专辑地址" );
        return;
    }
    d->list ( "/albums/" + uri.section ( ':', 2 ) + "/tracks" + page ( offset ) );
}
void SpotifyClient::queue ()
{
    if ( !d->solo.active () )
    {
        d->list ( "/me/player/queue" );
        return;
    }
    const int serial = ++d->listGeneration;
    d->solo.queue (
        [ this, serial ] ( const SpotifyPage& page, const QString& error )
        {
            if ( serial != d->listGeneration )
                return;
            if ( !error.isEmpty () )
                emit pageFailed ( error );
            else
                emit pageReady ( page );
        }
    );
}
void SpotifyClient::enqueue ( const QString& uri )
{
    if ( d->solo.active () )
    {
        d->solo.enqueue ( uri );
        return;
    }
    const auto path = enqueuePath ( uri );
    if ( path.isEmpty () )
    {
        emit errorOccurred ( "请选择歌曲或播客单集。" );
        return;
    }
    d->api (
        "POST",
        path,
        {},
        [ this, uri ] ( const auto& )
        {
            emit enqueued ( uri );
        }
    );
}
void SpotifyClient::play ( const QString& uri, int position )
{
    if ( d->solo.active () )
    {
        if ( position > 0 )
            emit errorOccurred ( "Soloist 不支持按歌单或专辑位置播放，请直接选择单曲。" );
        else
            d->solo.play ( uri );
        return;
    }
    const auto body = playbackBody ( uri, position );
    if ( body.isEmpty () )
    {
        emit errorOccurred ( "无效的 Spotify 地址" );
        return;
    }
    d->control ( "PUT", "/me/player/play", body );
}
void SpotifyClient::devices ()
{
    d->api (
        "GET",
        "/me/player/devices",
        {},
        [ this ] ( const auto& o )
        {
            emit devicesReady ( spotify_data::devices ( o ) );
        }
    );
}
void SpotifyClient::transfer ( const QString& id )
{
    if ( !id.isEmpty () )
        d->control ( "PUT", "/me/player", { { "device_ids", QJsonArray{ id } } } );
}
void SpotifyClient::setVolume ( int percent )
{
    if ( d->solo.active () )
    {
        d->solo.volume ( percent );
        return;
    }
    d->volume = std::clamp ( percent, 0, 100 );
    d->volumeDelay.start ( 100 );
}
void SpotifyClient::setShuffle ( bool enable )
{
    if ( d->solo.active () )
        d->solo.shuffle ( enable );
    else
        d->control ( "PUT", QString ( "/me/player/shuffle?state=" ) + ( enable ? "true" : "false" ) );
}
void SpotifyClient::setRepeat ( const QString& mode )
{
    if ( d->solo.active () )
    {
        d->solo.repeat ( mode );
        return;
    }
    if ( mode == "off" || mode == "track" || mode == "context" )
        d->control ( "PUT", "/me/player/repeat?state=" + mode );
}
void SpotifyClient::togglePlayback ()
{
    if ( d->solo.active () )
        d->solo.toggle ();
    else
        d->control ( "PUT", d->track.playing ? "/me/player/pause" : "/me/player/play" );
}
void SpotifyClient::previous ()
{
    if ( d->solo.active () )
        d->solo.previous ();
    else
        d->control ( "POST", "/me/player/previous" );
}
void SpotifyClient::next ()
{
    if ( d->solo.active () )
        d->solo.next ();
    else
        d->control ( "POST", "/me/player/next" );
}
void SpotifyClient::seek ( qint64 ms )
{
    if ( d->solo.active () )
        d->solo.seek ( ms );
    else
        d->control ( "PUT", "/me/player/seek?position_ms=" + QString::number ( qMax<qint64> ( 0, ms ) ) );
}
