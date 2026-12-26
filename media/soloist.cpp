#include "soloist.h"

#include "mediabackend.h"
#include "spotifydata.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{
constexpr int limit = 2 * 1024 * 1024;

QString stateDirectory ()
{
#ifdef Q_OS_WIN
    const auto base = qEnvironmentVariable ( "LOCALAPPDATA" );
    return base.isEmpty () ? QString () : QDir ( base ).filePath ( "soloist/data" );
#elif defined( Q_OS_MACOS )
    return QDir::home ().filePath ( "Library/Application Support/soloist" );
#else
    const auto state = qEnvironmentVariable ( "STATE_DIRECTORY" );
    if ( !state.isEmpty () )
        return state;
    return QDir ( qEnvironmentVariable ( "XDG_DATA_HOME", QDir::home ().filePath ( ".local/share" ) ) )
        .filePath ( "soloist" );
#endif
}

// Only inspect the two public runtime markers, never the key or session files.
// Pin the chosen endpoint in ctl arguments so a later marker change cannot
// redirect an already attached controller.
QString runtimeEndpoint ()
{
    const auto dir = stateDirectory ();
    if ( dir.isEmpty () || !QDir::isAbsolutePath ( dir ) )
        return {};
    auto marker = [ & ] ( const QString& name )
    {
        const QFileInfo file ( QDir ( dir ).filePath ( name ) );
        if ( !file.exists () )
            return QByteArray ();
        if ( !file.isFile () || file.isSymLink () || file.size () > 80 )
            return QByteArray ( "!" );
        QFile input ( file.filePath () );
        return input.open ( QIODevice::ReadOnly ) ? input.read ( 81 ).trimmed () : QByteArray ( "!" );
    };
    const auto addr = marker ( "ws.addr" ), port = marker ( "ws.port" );
    if ( addr == "!" || port == "!" )
        return "!";
    if ( !addr.isEmpty () && addr != "127.0.0.1" && addr != "::1" && addr != "[::1]" )
        return "!";
    if ( addr.isEmpty () || port.isEmpty () )
        return {};
    bool       ok    = false;
    const auto value = port.toUShort ( &ok );
    if ( !ok || value == 0 )
        return {};
    return QString ( addr == "127.0.0.1" ? "127.0.0.1:" : "[::1]:" ) + QString::number ( value );
}

QProcess* child ( QObject* owner, const QString& program )
{
    auto* p = new QProcess ( owner );
    p->setProgram ( program );
    p->setStandardInputFile ( QProcess::nullDevice () );
    p->setStandardErrorFile ( QProcess::nullDevice () );
#ifdef Q_OS_WIN
    p->setCreateProcessArgumentsModifier (
        [] ( QProcess::CreateProcessArguments* a )
        {
            a->flags |= CREATE_NO_WINDOW;
        }
    );
#endif
    return p;
}
QString failure ( int code )
{
    switch ( code )
    {
    case -2:
        return QStringLiteral ( "Soloist 响应超时，请检查本机设备。" );
    case -1:
        return QStringLiteral ( "无法运行 Soloist，请检查文件路径和执行权限。" );
    case 1:
        return QStringLiteral ( "Soloist 未接受命令，请检查程序版本。" );
    case 2:
        return QStringLiteral ( "无法连接 Soloist，请检查是否已启用本地接口。" );
    case 3:
        return QStringLiteral ( "Soloist 未接受操作，请检查 Spotify Connect 登录和活动设备。" );
    case 10:
        return QStringLiteral ( "Soloist 版本已过期，请从官网更新。" );
    default:
        return QStringLiteral ( "Soloist 已断开，请检查本机播放器。" );
    }
}
QString name ( const QJsonObject& entity )
{
    return entity.value ( "decorations" )
        .toObject ()
        .value ( "identity" )
        .toObject ()
        .value ( "name" )
        .toString ()
        .trimmed ();
}
SpotifyItem item ( const QJsonObject& source )
{
    SpotifyItem out;
    const auto  uri = source.value ( "uri" ).toString ();
    if ( !spotify_data::validUri ( uri, "track" ) && !spotify_data::validUri ( uri, "episode" ) )
        return {};
    out.uri            = uri;
    out.title          = name ( source );
    const auto details = source.value ( "decorations" ).toObject ();
    const auto parent  = details.value ( "parent" ).toObject ().value ( "entity" ).toObject ();
    out.album          = name ( parent );
    const auto album   = parent.value ( "uri" ).toString ();
    if ( spotify_data::validUri ( album, "album" ) )
        out.albumUri = album;
    QStringList credits;
    for ( const auto& creator : details.value ( "creators" ).toArray () )
    {
        const auto entity    = creator.toObject ().value ( "entity" ).toObject ();
        const auto artist    = name ( entity );
        const auto artistUri = entity.value ( "uri" ).toString ();
        if ( !artist.isEmpty () && spotify_data::validUri ( artistUri, "artist" ) )
            out.artists.append ( { artist, artistUri } );
        if ( !artist.isEmpty () )
            credits.append ( artist );
    }
    out.artist   = credits.join ( ", " );
    out.duration = qMax<qint64> ( 0, details.value ( "playback" ).toObject ().value ( "duration_ms" ).toInteger () );
    const auto images = details.value ( "visual_identity" ).toObject ().value ( "cover" ).toArray ();
    out.imageUrl      = spotify_data::coverUrl ( { { "images", images } } );
    return out;
}
} // namespace

Soloist::Soloist ( QObject* parent )
    : QObject ( parent )
{
    tick.setInterval ( 180 );
    initial.setInterval ( 280 );
    initial.setSingleShot ( true );
    discovery.setInterval ( 200 );
    discovery.setSingleShot ( true );
    handshake.setInterval ( 5000 );
    handshake.setSingleShot ( true );
    connect (
        &handshake,
        &QTimer::timeout,
        this,
        [ this ]
        {
            stop ( false );
            setStatus ( "Soloist 没有返回连接状态，请核对本机端口后重连。" );
        }
    );
    connect (
        &tick,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( active_ )
                emit updated ( snapshot () );
        }
    );
    connect ( &initial, &QTimer::timeout, this, &Soloist::requestState );
    connect ( &discovery, &QTimer::timeout, this, &Soloist::attach );
}
Soloist::~Soloist ()
{
    blockSignals ( true );
    stop ( true );
    for ( auto* p : findChildren<QProcess*> () )
    {
        if ( p->state () != QProcess::NotRunning && !p->waitForFinished ( 180 ) )
        {
            p->kill ();
            p->waitForFinished ( 350 );
        }
    }
}

Soloist::Config Soloist::savedConfig ()
{
    QSettings s;
    s.beginGroup ( "Soloist" );
    Config c;
    c.program = s.value ( "program" ).toString ();
    c.device  = s.value ( "device", c.device ).toString ();
    c.port    = s.value ( "port", 0 ).toInt ();
    c.launch  = !c.port && s.value ( "launch", false ).toBool ();
    return c;
}
void Soloist::restore ()
{
    if ( restored )
        return;
    restored = true;
    if ( !QSettings ().value ( "Soloist/enabled", false ).toBool () )
        return;
    config   = savedConfig ();
    enabled_ = true;
    connectLocal ();
}
void Soloist::configure ( Config c )
{
    const QFileInfo program ( c.program );
    c.device = c.device.trimmed ();
    if ( !program.isAbsolute () || !program.isFile () || !program.isExecutable () )
    {
        setStatus ( "请选择已安装的 Soloist 可执行文件。" );
        return;
    }
    if ( c.device.isEmpty () || c.device.startsWith ( '-' ) || c.device.size () > 80 || c.port < 0 || c.port > 65535 )
    {
        setStatus ( "请检查设备名和端口。" );
        return;
    }
    c.program = program.absoluteFilePath ();
    if ( c.port )
        c.launch = false;
    if ( daemon && c != config )
    {
        setStatus ( "请先停用本应用启动的 Soloist，再切换配置。" );
        return;
    }
    if ( enabled_ && c == config && ( call || trace || discovery.isActive () ) )
        return;
    stop ( false );
    config   = c;
    restored = enabled_ = true;
    QSettings s;
    s.beginGroup ( "Soloist" );
    s.setValue ( "program", c.program );
    s.setValue ( "device", c.device );
    s.setValue ( "port", c.port );
    s.setValue ( "launch", c.launch );
    s.setValue ( "enabled", true );
    connectLocal ();
}
void Soloist::disable ()
{
    restored = true;
    enabled_ = false;
    stop ( true );
    QSettings ().setValue ( "Soloist/enabled", false );
    setStatus ( "已停用。其他程序启动的 Soloist 仍会运行。" );
}
void Soloist::stop ( bool stopDaemon )
{
    ++epoch;
    ++stateRevision;
    discovery.stop ();
    handshake.stop ();
    initial.stop ();
    tick.stop ();
    pending.clear ();
    stream.clear ();
    endpoint.clear ();
    loggedIn   = false;
    auto close = [ this ] ( QProcess*& p, bool player = false )
    {
        if ( !p )
            return;
        auto* proc = std::exchange ( p, nullptr );
        proc->disconnect ( this );
        if ( proc->state () == QProcess::NotRunning )
        {
            proc->deleteLater ();
            return;
        }
        connect ( proc, &QProcess::finished, proc, &QObject::deleteLater );
        if ( player )
        {
            proc->terminate ();
            QTimer::singleShot ( 900, proc, &QProcess::kill );
        }
        else
            proc->kill ();
    };
    close ( call );
    close ( trace );
    if ( stopDaemon )
        close ( daemon, true );
    setActive ( false );
}
void Soloist::setStatus ( const QString& text )
{
    message = text;
    emit statusChanged ( message );
}
void Soloist::connectLocal ()
{
    const QFileInfo file ( config.program );
    if ( !file.isAbsolute () || !file.isFile () || !file.isExecutable () || config.port < 0 || config.port > 65535
         || config.device.isEmpty () || config.device.startsWith ( '-' ) )
    {
        setStatus ( "上次的 Soloist 配置不可用，请重新选择程序。" );
        return;
    }
    if ( config.port )
        endpoint = "127.0.0.1:" + QString::number ( config.port );
    else if ( runtimeEndpoint () == "!" )
    {
        setStatus ( "只连接本机回环地址，请将 Soloist 设为 --ws 127.0.0.1:0。" );
        return;
    }
    setStatus ( "正在检查本机 Soloist…" );
    send (
        { "status" },
        [ this ] ( int code, const QByteArray& )
        {
            if ( code == 0 )
            {
                attempts = 0;
                attach ();
            }
            else if ( code == 2 && config.launch && !config.port && !daemon )
                startPlayer ();
            else
                setStatus ( failure ( code ) );
        }
    );
}
void Soloist::startPlayer ()
{
    if ( daemon || !enabled_ )
        return;
    setStatus ( "正在启动 Soloist，等待本机端口…" );
    daemon = child ( this, config.program );
    daemon->setStandardOutputFile ( QProcess::nullDevice () );
    daemon->setArguments ( { "--device-name", config.device, "--ws", "127.0.0.1:0" } );
    auto ended = [ this ] ( int code )
    {
        auto* p = std::exchange ( daemon, nullptr );
        if ( !p )
            return;
        p->deleteLater ();
        stop ( false );
        setStatus (
            code == 1 ? QStringLiteral ( "Soloist 启动失败。请检查官方程序版本和已保存的 API 密钥。" )
                      : failure ( code )
        );
    };
    connect (
        daemon,
        &QProcess::errorOccurred,
        this,
        [ ended ] ( QProcess::ProcessError e )
        {
            if ( e == QProcess::FailedToStart )
                ended ( -1 );
        }
    );
    connect (
        daemon,
        &QProcess::finished,
        this,
        [ ended ] ( int code, QProcess::ExitStatus )
        {
            ended ( code );
        }
    );
    attempts = 0;
    daemon->start ();
    if ( daemon )
        discovery.start ();
}
void Soloist::attach ()
{
    if ( !enabled_ || trace )
        return;
    if ( !config.port )
        endpoint = runtimeEndpoint ();
    if ( endpoint == "!" )
    {
        setStatus ( "Soloist 未绑定本机回环地址，请检查 --ws 参数。" );
        return;
    }
    if ( endpoint.isEmpty () )
    {
        if ( ++attempts < ( daemon ? 40 : 4 ) )
        {
            discovery.start ();
            return;
        }
        setStatus ( "已检测到 Soloist。请将其启动参数设为 --ws 127.0.0.1:0 后重连。" );
        return;
    }
    setStatus ( "正在监听本机播放状态…" );
    trace = child ( this, config.program );
    trace->setArguments ( { "ctl", "--ws", endpoint, "trace" } );
    connect ( trace, &QProcess::readyReadStandardOutput, this, &Soloist::readEvents );
    auto ended = [ this ] ( int code )
    {
        const bool retry = code == 2 && daemon && handshake.isActive () && ++attempts < 10;
        stop ( false );
        if ( retry )
            discovery.start ();
        else
            setStatus ( failure ( code ) );
    };
    connect (
        trace,
        &QProcess::errorOccurred,
        this,
        [ ended ] ( QProcess::ProcessError e )
        {
            if ( e == QProcess::FailedToStart )
                ended ( -1 );
        }
    );
    connect (
        trace,
        &QProcess::finished,
        this,
        [ ended ] ( int code, QProcess::ExitStatus )
        {
            ended ( code );
        }
    );
    handshake.start ();
    trace->start ();
}
void Soloist::readEvents ()
{
    if ( !trace )
        return;
    stream += trace->readAllStandardOutput ();
    if ( stream.size () > limit )
    {
        stop ( false );
        setStatus ( "Soloist 事件超出可读取范围，请重新连接。" );
        return;
    }
    while ( true )
    {
        const auto end = stream.indexOf ( '\n' );
        if ( end < 0 )
            break;
        const auto line = stream.left ( end ).trimmed ();
        stream.remove ( 0, end + 1 );
        const auto space = line.indexOf ( ' ' );
        bool       valid = false;
        if ( space <= 0 || line.left ( space ).toLongLong ( &valid ) <= 0 || !valid )
            continue;
        const auto object = QJsonDocument::fromJson ( line.mid ( space + 1 ) ).object ();
        if ( !object.isEmpty () )
            receive ( object );
    }
}
void Soloist::setActive ( bool on )
{
    on                = on && loggedIn;
    const bool change = active_ != on;
    active_           = on;
    if ( !active_ )
    {
        ++stateRevision;
        initial.stop ();
        tick.stop ();
        pending.clear ();
        track         = {};
        current       = {};
        actions       = {};
        volumePercent = -1;
        mode          = "off";
        shuffled      = false;
    }
    else if ( change )
        initial.start ();
    if ( change )
    {
        ++session;
        emit activeChanged ( active_ );
    }
}
void Soloist::updateOptions ( const QJsonObject& event )
{
    const auto options = event.value ( "options" ).toObject ();
    const int  vol     = event.value ( "volume" ).toInt ( volumePercent );
    if ( vol >= 0 && vol <= 100 )
        volumePercent = vol;
    shuffled = options.value ( "shuffle" ).toBool ( shuffled );
    mode     = options.value ( "repeat" ).toString ( mode );
    if ( active_ )
        emit optionsChanged ( volumePercent, shuffled, mode );
}
void Soloist::receive ( const QJsonObject& event )
{
    const QString type = event.value ( "type" ).toString ();
    if ( type == "auth_state" || type == "device_changed" )
    {
        if ( type == "auth_state" )
        {
            handshake.stop ();
            loggedIn = event.value ( "logged_in" ).toBool ();
        }
        deviceName = event.value ( "device_name" ).toString ( config.device ).left ( 80 );
        setActive ( event.value ( "is_active" ).toBool () );
        if ( !loggedIn )
            setStatus ( "已连接本机程序，请在 Spotify 的设备列表中选择「" + deviceName + "」完成配对。" );
        else if ( !active_ )
            setStatus ( "已配对。在 Spotify 中选择「" + deviceName + "」即可跟随此设备。" );
        else
            setStatus ( "正在跟随「" + deviceName + "」" );
        return;
    }
    if ( !loggedIn )
        return;
    if ( type == "playback_state" )
    {
        setActive ( event.value ( "is_active" ).toBool ( active_ ) );
        if ( !active_ )
            return;
        initial.stop ();
        ++stateRevision;
        const auto status = event.value ( "status" ).toString ();
        current           = item ( event.value ( "item" ).toObject () );
        track             = {};
        track.source      = "Spotify Soloist";
        track.title       = current.title;
        track.artist      = current.artist;
        track.artists     = current.artists;
        track.album       = current.album;
        track.uri         = current.uri;
        track.coverUrl    = current.imageUrl;
        track.duration    = current.duration;
        track.available   = !track.title.isEmpty () && status != "idle";
        track.playing     = track.available && status == "playing";
        actions           = event.value ( "available_actions" ).toObject ();
        track.canToggle   = actions.contains ( track.playing ? "pause" : "play" );
        track.canSeek     = actions.contains ( "seek" ) && track.duration > 0;
        track.canPrevious = actions.contains ( "skip_prev" );
        track.canNext     = actions.contains ( "skip_next" );
        updateOptions ( event );
    }
    else if ( !active_ )
        return;
    else if ( type == "track_changed" || type == "playback_changed" )
    {
        // A complete playback_state normally follows these notifications.
        // Avoid presenting a half-updated item while waiting for it.
        ++stateRevision;
        initial.start ();
        return;
    }
    else if ( type == "options_changed" || type == "volume_changed" )
    {
        updateOptions ( event );
        return;
    }
    else if ( type == "queue_changed" )
    {
        emit queueChanged ();
        return;
    }
    else if ( type != "position_sync" || !track.available )
        return;
    const auto position = event.value ( "position" ).toObject ();
    speed               = qBound ( 0., position.value ( "speed" ).toDouble ( track.playing ? 1. : 0. ), 32. );
    const auto now      = QDateTime::currentMSecsSinceEpoch ();
    const auto stamp    = position.value ( "timestamp_ms" ).toInteger ( now );
    const auto age      = stamp > 0 && stamp < now ? now - stamp : 0;
    track.speed         = speed;
    track.position =
        astra_media_clock ( position.value ( "position_ms" ).toInteger (), track.duration, age, speed, track.playing );
    sampled.start ();
    if ( track.playing && speed > 0 )
        tick.start ();
    else
        tick.stop ();
    emit updated ( snapshot () );
}
MediaTrack Soloist::snapshot () const
{
    if ( !active_ || !track.available )
        return {};
    auto value = track;
    if ( sampled.isValid () )
        value.position = astra_media_clock ( track.position, track.duration, sampled.elapsed (), speed, track.playing );
    return value;
}
void Soloist::publish ()
{
    if ( !active_ )
        return;
    emit updated ( snapshot () );
    emit optionsChanged ( volumePercent, shuffled, mode );
}
void Soloist::requestState ()
{
    if ( !active_ )
        return;
    const auto generation = stateRevision;
    send (
        { "now", "--json" },
        [ this, generation ] ( int code, const QByteArray& data )
        {
            if ( !active_ || generation != stateRevision )
                return;
            const auto event = QJsonDocument::fromJson ( data ).object ();
            if ( code || event.value ( "type" ) != "playback_state" )
            {
                setStatus ( code ? failure ( code ) : QStringLiteral ( "未收到可用的 Soloist 播放状态。" ) );
                return;
            }
            receive ( event );
        }
    );
}

void Soloist::send ( QStringList args, Reply done )
{
    if ( !enabled_ || args.isEmpty () )
        return;
    // Move and volume sliders can send bursts. Keep the latest pending value
    // for the same action, but do not combine intentional next/previous clicks.
    if ( !pending.isEmpty () && pending.constLast ().args.first () == args.first ()
         && ( args.first () == "seek" || args.first () == "volume" || args.first () == "shuffle"
              || args.first () == "repeat" ) )
        pending.removeLast ();
    if ( pending.size () >= 20 )
    {
        done ( -2, {} );
        return;
    }
    pending.append ( { std::move ( args ), std::move ( done ) } );
    sendNext ();
}
void Soloist::sendNext ()
{
    if ( call || pending.isEmpty () || !enabled_ )
        return;
    const auto  request = pending.takeFirst ();
    auto*       p = call = child ( this, config.program );
    QStringList args{ "ctl" };
    if ( !endpoint.isEmpty () )
        args << "--ws" << endpoint;
    args.append ( request.args );
    p->setArguments ( args );
    const auto generation = epoch;
    auto       finish     = [ this, p, generation, done = request.done ] ( int code )
    {
        if ( generation != epoch || call != p )
            return;
        call = nullptr;
        p->disconnect ( this );
        const auto output = p->readAllStandardOutput ();
        if ( p->state () != QProcess::NotRunning )
            p->kill ();
        p->deleteLater ();
        done ( code, output );
        if ( generation == epoch )
            sendNext ();
    };
    connect (
        p,
        &QProcess::errorOccurred,
        this,
        [ finish ] ( QProcess::ProcessError e )
        {
            if ( e == QProcess::FailedToStart )
                finish ( -1 );
        }
    );
    connect (
        p,
        &QProcess::finished,
        this,
        [ finish ] ( int code, QProcess::ExitStatus status )
        {
            finish ( status == QProcess::NormalExit ? code : -1 );
        }
    );
    connect (
        p,
        &QProcess::readyReadStandardOutput,
        this,
        [ p, finish ]
        {
            if ( p->bytesAvailable () > limit )
                finish ( -1 );
        }
    );
    QTimer::singleShot (
        5000,
        p,
        [ finish ]
        {
            finish ( -2 );
        }
    );
    p->start ();
}

void Soloist::control ( const QString& action, const QStringList& args, const QString& queued )
{
    if ( !active_ || ( !action.isEmpty () && !actions.contains ( action ) ) )
    {
        emit errorOccurred ( "Soloist 当前不支持这项操作。" );
        return;
    }
    const auto generation = session;
    send (
        args,
        [ this, generation, queued ] ( int code, const QByteArray& )
        {
            if ( !active_ || session != generation )
                return;
            if ( code )
            {
                emit errorOccurred ( failure ( code ) );
                return;
            }
            if ( !queued.isEmpty () )
                emit enqueued ( queued );
        }
    );
}
void Soloist::toggle ()
{
    const auto action = track.playing ? QStringLiteral ( "pause" ) : QStringLiteral ( "play" );
    control ( action, { action } );
}
void Soloist::seek ( qint64 ms )
{
    control ( "seek", { "seek", QString::number ( qBound<qint64> ( 0, ms, track.duration ) ) } );
}
void Soloist::next ()
{
    control ( "skip_next", { "next" } );
}
void Soloist::previous ()
{
    control ( "skip_prev", { "prev" } );
}
void Soloist::play ( const QString& uri )
{
    if ( !spotify_data::validUri ( uri, "track" ) && !spotify_data::validUri ( uri, "episode" )
         && !spotify_data::validUri ( uri, "album" ) && !spotify_data::validUri ( uri, "playlist" ) )
    {
        emit errorOccurred ( "无效的 Spotify 地址。" );
        return;
    }
    control ( {}, { "play", uri } );
}
void Soloist::volume ( int percent )
{
    control ( {}, { "volume", QString::number ( qBound ( 0, percent, 100 ) ) } );
}
void Soloist::shuffle ( bool on )
{
    control ( "shuffle", { "shuffle", on ? "on" : "off" } );
}
void Soloist::repeat ( const QString& repeat )
{
    if ( repeat == "off" || repeat == "context" || repeat == "track" )
        control ( "set_repeat", { "repeat", repeat } );
}
void Soloist::enqueue ( const QString& uri )
{
    if ( !spotify_data::validUri ( uri, "track" ) )
    {
        emit errorOccurred ( "Soloist 只支持将歌曲加入队列。" );
        return;
    }
    control ( "add_to_queue", { "add-to-queue", uri }, uri );
}
void Soloist::queue ( QueueReply callback )
{
    if ( !active_ )
    {
        callback ( {}, "请先在 Spotify 中选择 Soloist 设备。" );
        return;
    }
    const auto generation = session;
    send (
        { "queue", "50", "--json" },
        [ this, callback, generation ] ( int code, const QByteArray& data )
        {
            if ( !active_ || generation != session || code )
            {
                callback ( {}, failure ( code ) );
                return;
            }
            const auto event = QJsonDocument::fromJson ( data ).object ();
            if ( event.value ( "type" ) != "queue_changed" || !event.value ( "upcoming" ).isArray () )
            {
                callback ( {}, "未收到可用的 Soloist 队列。" );
                return;
            }
            SpotifyPage page;
            page.current = current;
            for ( const auto& node : event.value ( "upcoming" ).toArray () )
            {
                auto next = item ( node.toObject ().value ( "item" ).toObject () );
                if ( next.uri.isEmpty () )
                    continue;
                if ( next.title.isEmpty () )
                    next.title = next.uri;
                page.items.append ( next );
                if ( page.items.size () >= 50 )
                    break;
            }
            page.total = int ( page.items.size () );
            callback ( page, {} );
        }
    );
}
