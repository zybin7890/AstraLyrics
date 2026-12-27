#include "playback.h"

#include <algorithm>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>
#include <QUrl>

namespace Lyrics
{
namespace
{
QString normalized ( const QString& path )
{
    return QFileInfo ( path ).absoluteFilePath ();
}

QImage loadCover ( const QString& path )
{
    if ( path.isEmpty () )
        return {};
    QImageReader image ( path );
    image.setAutoTransform ( true );
    if ( const auto size = image.size (); size.width () > 1500 || size.height () > 1500 )
        image.setScaledSize ( size.scaled ( 1500, 1500, Qt::KeepAspectRatio ) );
    return image.read ();
}

} // namespace

Playback::Playback ( QSettings& settings, QObject* parent )
    : QObject ( parent )
    , prefs ( settings )
{
    connect ( &follow, &MediaFollow::updated, this, &Playback::arrive );
    connect ( &follow, &MediaFollow::errorOccurred, this, &Playback::notice );
    finishTimer.setInterval ( 80 );
    connect (
        &finishTimer,
        &QTimer::timeout,
        this,
        [ this ]
        {
            if ( !running || ( kind != Mode::Preview && kind != Mode::Sample ) )
                return;
            if ( position () >= total )
            {
                anchor ( total, false );
                emit changed ();
            }
        }
    );
    name      = QStringLiteral ( "尚未播放" );
    performer = QStringLiteral ( "Spotify" );
    kind      = Mode::Follow;
}

Playback::~Playback ()
{
    stop ();
}

void Playback::stop ()
{
    finishTimer.stop ();
    follow.setEnabled ( false );
    running = false;
}

void Playback::reset ()
{
    stop ();
    base = total = correction = 0;
    name.clear ();
    record.clear ();
    performer.clear ();
    id.clear ();
    lyricsFile.clear ();
    provider.clear ();
    artwork       = {};
    coverOverride = false;
    remote        = {};
    doc           = {};
}

QString Playback::songSetting ( const QString& key ) const
{
    return "songs/" + QString::fromLatin1 ( QUrl::toPercentEncoding ( id ) ) + "/" + key;
}

void Playback::setIdentity ( const QString& key )
{
    id         = key;
    correction = qBound ( -60000, prefs.value ( songSetting ( "offset" ), 0 ).toInt (), 60000 );
}

const QImage& Playback::sampleCover ()
{
    static const QImage image = loadCover ( ":/lyrics/art/tidal-letter.png" );
    return image;
}

void Playback::sample ()
{
    reset ();
    kind = Mode::Sample;
    setIdentity ( "sample" );
    doc       = Document::read ( ":/lyrics/art/demo.lrc" );
    name      = doc.title;
    performer = doc.artist;
    record    = doc.album;
    total     = doc.length;
    applyCover ( sampleCover () );
    anchor ( 29900, false );
    emit lyricsChanged ();
    emit changed ();
}

bool Playback::canPlay () const
{
    if ( kind == Mode::Follow )
        return remote.available && remote.canToggle;
    return doc.timed && total > 0;
}

bool Playback::canSeek () const
{
    if ( kind == Mode::Follow )
        return remote.available && remote.canSeek;
    return doc.timed;
}

bool Playback::canNext () const
{
    if ( kind == Mode::Follow )
        return remote.canNext;
    return doc.timed && currentLine () + 1 < doc.lines.size ();
}

bool Playback::canPrevious () const
{
    if ( kind == Mode::Follow )
        return remote.canPrevious;
    return doc.timed;
}

qint64 Playback::position () const
{
    auto p = base;
    if ( running && timer.isValid () )
    {
        const auto elapsed = timer.elapsed ();
        p += kind == Mode::Follow ? qRound64 ( qMin<qint64> ( elapsed, 600 ) * remote.speed ) : elapsed;
    }
    return total > 0 ? qBound<qint64> ( 0, p, total ) : qMax<qint64> ( 0, p );
}

void Playback::anchor ( qint64 ms, bool play )
{
    base = qMax<qint64> ( ms, 0 );
    timer.restart ();
    running = play;
    if ( ( kind == Mode::Preview || kind == Mode::Sample ) && play )
        finishTimer.start ();
    else
        finishTimer.stop ();
}

QString Playback::sourceText () const
{
    switch ( kind )
    {
    case Mode::Sample:
        return QStringLiteral ( "静音示例" );
    case Mode::Preview:
        return doc.timed ? QStringLiteral ( "静音预览" ) : QStringLiteral ( "纯文本" );
    case Mode::Follow:
        return remote.available && !remote.source.isEmpty () ? remote.source : QStringLiteral ( "系统播放器" );
    }
    return {};
}

void Playback::setFollow ( bool enabled )
{
    if ( !enabled )
    {
        follow.setEnabled ( false );
        return;
    }
    if ( kind == Mode::Follow && ( follow.isEnabled () || id.isEmpty () ) )
    {
        if ( !follow.isEnabled () )
            follow.setEnabled ( true );
        return;
    }
    reset ();
    kind      = Mode::Follow;
    name      = QStringLiteral ( "等待播放" );
    performer = QStringLiteral ( "Spotify" );
    emit lyricsChanged ();
    emit coverChanged ();
    emit changed ();
    follow.setEnabled ( true );
}

void Playback::arrive ( const MediaTrack& item )
{
    if ( kind != Mode::Follow )
        return;
    const bool track = remote.title != item.title || remote.artist != item.artist || remote.source != item.source
                    || remote.available != item.available || remote.album != item.album;
    const bool state = track || remote.playing != item.playing || remote.canToggle != item.canToggle
                    || remote.canNext != item.canNext || remote.canPrevious != item.canPrevious
                    || remote.canSeek != item.canSeek || remote.duration != item.duration || remote.uri != item.uri;
    remote           = item;
    total            = qMax<qint64> ( 0, item.duration );
    if ( track )
    {
        coverOverride = false;
        name          = item.available ? item.title : QStringLiteral ( "等待播放" );
        performer     = item.available ? item.artist : QStringLiteral ( "Spotify" );
        record        = item.album;
        setIdentity ( item.available ? "remote/" + item.artist + "/" + item.title : QString () );
        doc = {};
        lyricsFile.clear ();
        provider.clear ();
        if ( item.available && !name.isEmpty () )
            lookup ();
        else
            emit lyricsChanged ();
    }
    if ( track || ( !coverOverride && !item.cover.isNull () && item.cover.cacheKey () != artwork.cacheKey () ) )
        applyCover ( item.cover );
    const auto distance = qAbs ( item.position - position () );
    anchor ( item.position, item.playing && item.available );
    if ( track || distance > 1200 )
        emit positionReset ();
    if ( state )
        emit changed ();
    if ( track )
        emit trackChanged ();
}

void Playback::openFiles ( const QStringList& files )
{
    QStringList lyrics;
    QString     cover;
    for ( const auto& path : files )
    {
        const QFileInfo info ( path );
        const auto      ext = info.suffix ().toLower ();
        if ( lyricExtensions ().contains ( ext ) )
            lyrics << info.absoluteFilePath ();
        else if ( QStringList{ "jpg", "jpeg", "png", "webp", "avif", "bmp" }.contains ( ext ) )
            cover = info.absoluteFilePath ();
    }
    if ( !lyrics.isEmpty () )
    {
        openLyrics ( lyrics.first (), kind != Mode::Follow || id.isEmpty () );
        if ( lyrics.size () > 1 )
            attachLyrics ( lyrics[ 1 ], false );
        if ( lyrics.size () > 2 )
            attachLyrics ( lyrics[ 2 ], true );
    }
    if ( !cover.isEmpty () )
    {
        const auto image = loadCover ( cover );
        if ( !image.isNull () )
        {
            coverOverride = true;
            applyCover ( image );
        }
        else
            emit notice ( QStringLiteral ( "无法打开该封面" ) );
    }
    if ( lyrics.isEmpty () && cover.isEmpty () )
        emit notice ( QStringLiteral ( "请拖入歌词或封面图片，音乐由 Spotify 播放" ) );
}

void Playback::lookup ( bool reset )
{
    if ( reset && !id.isEmpty () )
        prefs.remove ( songSetting ( "lyrics" ) );
    QStringList folders, keys = trackKeys ( performer, name );
    const auto  music = QStandardPaths::writableLocation ( QStandardPaths::MusicLocation );
    folders << prefs.value ( "lyrics/folder" ).toString ();
    if ( !music.isEmpty () )
        folders << QDir ( music ).filePath ( "Lyrics" ) << music;
    folders.removeDuplicates ();
    keys.removeDuplicates ();
    auto path = prefs.value ( songSetting ( "lyrics" ) ).toString ();
    if ( path.isEmpty () || !QFileInfo::exists ( path ) )
        path = findSidecar ( folders, keys );
    if ( !path.isEmpty () )
    {
        QString error;
        auto    loaded = Document::read ( path, &error );
        if ( error.isEmpty () )
        {
            doc = std::move ( loaded );
            useSidecars ( path );
        }
        else
            emit notice ( error );
    }
    else if ( reset )
    {
        emit notice ( QStringLiteral ( "没有找到同名歌词" ) );
    }
    emit lyricsChanged ();
}

void Playback::useSidecars ( const QString& path )
{
    lyricsFile = path;
    provider.clear ();
    const QFileInfo info ( path );
    const auto      folders = QStringList{ info.absolutePath () };
    const auto      keys    = QStringList{ info.completeBaseName () };
    auto            extra   = [ & ] ( bool phonetic, const QStringList& extensions )
    {
        const auto setting    = songSetting ( phonetic ? "phonetic" : "translation" );
        QString    supplement = prefs.value ( setting ).toString ();
        if ( supplement.isEmpty () || !QFileInfo::exists ( supplement ) )
            supplement = findSidecar ( folders, keys, extensions );
        if ( !supplement.isEmpty () && supplement != path )
            doc.attach ( Document::read ( supplement ), phonetic );
    };
    if ( !doc.hasTranslation () )
        extra ( false, { "tr.lrc", "translation.lrc", "zh.lrc", "zh-CN.lrc", "cn.lrc", "trans.lrc" } );
    if ( !doc.hasPhonetic () )
        extra ( true, { "romaji.lrc", "roma.lrc", "roman.lrc", "py.lrc" } );
}

void Playback::openLyrics ( const QString& path, bool standalone )
{
    QString error;
    auto    loaded = Document::read ( path, &error );
    if ( !error.isEmpty () )
    {
        emit notice ( error );
        return;
    }
    const auto absolute = normalized ( path );
    if ( standalone || kind != Mode::Follow || id.isEmpty () )
    {
        reset ();
        kind = Mode::Preview;
        setIdentity ( absolute );
        name      = loaded.title.isEmpty () ? QFileInfo ( path ).completeBaseName () : loaded.title;
        performer = loaded.artist;
        record    = loaded.album;
        total     = loaded.length;
        anchor ( 0, false );
        const QFileInfo info ( path );
        applyCover ( loadCover ( findSidecar (
            { info.absolutePath () },
            { info.completeBaseName (), "cover", "folder" },
            { "png", "jpg", "jpeg", "webp" }
        ) ) );
    }
    else if ( !id.isEmpty () )
    {
        prefs.setValue ( songSetting ( "lyrics" ), absolute );
    }
    doc = std::move ( loaded );
    useSidecars ( absolute );
    emit lyricsChanged ();
    emit changed ();
}

void Playback::attachLyrics ( const QString& path, bool phonetic )
{
    QString error;
    auto    other = Document::read ( path, &error );
    if ( !error.isEmpty () )
    {
        emit notice ( error );
        return;
    }
    const int count = doc.attach ( other, phonetic );
    if ( count )
    {
        if ( !id.isEmpty () )
            prefs.setValue ( songSetting ( phonetic ? "phonetic" : "translation" ), normalized ( path ) );
        emit lyricsChanged ();
        emit notice ( QStringLiteral ( "已匹配 %1 行%2" )
                .arg ( count )
                .arg ( phonetic ? QStringLiteral ( "注音" ) : QStringLiteral ( "翻译" ) ) );
    }
    else
        emit notice ( QStringLiteral ( "没有可匹配的歌词行" ) );
}

void Playback::useDocument ( Document replacement, const QString& savedPath )
{
    doc = std::move ( replacement );
    if ( !savedPath.isEmpty () )
    {
        lyricsFile = savedPath;
        if ( !id.isEmpty () )
            prefs.setValue ( songSetting ( "lyrics" ), savedPath );
    }
    if ( kind == Mode::Preview || kind == Mode::Sample )
    {
        if ( !doc.title.isEmpty () )
            name = doc.title;
        if ( !doc.artist.isEmpty () )
            performer = doc.artist;
        total = doc.length;
        if ( !doc.timed || position () > total )
            anchor ( 0, false );
    }
    emit lyricsChanged ();
    emit changed ();
}

void Playback::applyCover ( const QImage& image )
{
    artwork = image;
    emit coverChanged ();
}

void Playback::useMatch (
    Document       replacement,
    const QString& title,
    const QString& artist,
    qint64         duration,
    const QString& source
)
{
    if ( kind != Mode::Follow || !remote.available )
    {
        reset ();
        kind      = Mode::Preview;
        name      = title;
        performer = artist;
        setIdentity ( "preview/" + artist + "/" + title );
        emit coverChanged ();
    }
    lyricsFile.clear ();
    provider = source;
    if ( replacement.title.isEmpty () )
        replacement.title = title;
    if ( replacement.artist.isEmpty () )
        replacement.artist = artist;
    if ( duration > 0 )
        replacement.length = duration;
    useDocument ( std::move ( replacement ) );
}

void Playback::previewOffset ( int value )
{
    value = qBound ( -60000, value, 60000 );
    if ( correction == value )
        return;
    correction = value;
    emit positionReset ();
    emit changed ();
}

void Playback::setOffset ( int value )
{
    previewOffset ( value );
    if ( !id.isEmpty () )
        prefs.setValue ( songSetting ( "offset" ), correction );
}

void Playback::seek ( qint64 ms )
{
    if ( !canSeek () )
        return;
    ms = qMax<qint64> ( 0, total ? qMin ( ms, total ) : ms );
    if ( kind == Mode::Follow )
        follow.seek ( ms );
    anchor ( ms, running );
    emit positionReset ();
    emit changed ();
}

void Playback::jumpTo ( int line )
{
    if ( line >= 0 && line < doc.lines.size () && doc.timed )
        seek ( doc.lines[ line ].start - correction - doc.offset );
}

void Playback::toggle ()
{
    if ( !canPlay () )
        return;
    if ( kind == Mode::Follow )
        follow.togglePlayback ();
    else
    {
        auto p = position ();
        anchor ( p >= total ? 0 : p, !running );
        emit changed ();
    }
}

void Playback::step ( int direction )
{
    if ( kind == Mode::Follow )
    {
        if ( direction < 0 && canPrevious () )
            follow.previous ();
        if ( direction > 0 && canNext () )
            follow.next ();
        return;
    }
    if ( !doc.lines.isEmpty () )
        jumpTo ( qBound ( 0, currentLine () + direction, int ( doc.lines.size () ) - 1 ) );
}
} // namespace Lyrics
