#include "mediabackend.h"
#include "spotifyclient.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <QMetaObject>
#include <QThread>
#include <QTimer>

using namespace std::chrono_literals;

struct MediaFollow::Impl
{
    explicit Impl ( MediaFollow& parent )
        : owner ( parent )
    {
        QObject::connect (
            &web,
            &SpotifyClient::coverReady,
            &owner,
            [ this ] ( const QString& url, const QImage& image )
            {
                if ( !owner.isEnabled () || url != local.coverUrl )
                    return;
                local.cover = image;
                if ( !useCloud () )
                    present ();
            }
        );
        QObject::connect (
            &web,
            &SpotifyClient::updated,
            &owner,
            [ this ] ( const MediaTrack& track )
            {
                if ( !owner.isEnabled () )
                    return;
                remote = track;
                present ();
            }
        );
    }
    MediaFollow&  owner;
    SpotifyClient web;
    MediaTrack    local, remote;
    bool          useCloud () const
    {
        return web.soloistActive ()
            || ( remote.available && ( !local.available || ( !local.playing && remote.playing ) ) );
    }
    void present ()
    {
        if ( useCloud () )
            emit owner.updated ( remote );
        else
        {
            MediaTrack selected = local;
            if ( selected.title == remote.title && selected.artist == remote.artist )
            {
                if ( selected.cover.isNull () )
                    selected.cover = remote.cover;
                if ( selected.uri.isEmpty () )
                    selected.uri = remote.uri;
                if ( selected.artists.isEmpty () )
                    selected.artists = remote.artists;
            }
            emit owner.updated ( selected );
        }
    }
    std::unique_ptr<QThread>   worker;
    std::mutex                 mutex;
    std::condition_variable    wake;
    std::deque<media::Request> pending;
    unsigned                   epoch   = 0;
    bool                       enabled = false, stop = false;

    void set ( bool on )
    {
        std::lock_guard guard ( mutex );
        if ( enabled == on )
            return;
        enabled = on;
        ++epoch;
        pending.clear ();
        if ( on && !worker )
        {
            worker.reset (
                QThread::create (
                    [ this ]
                    {
                        run ();
                    }
                )
            );
            worker->setObjectName ( "MediaFollow" );
            worker->start ();
        }
        wake.notify_one ();
    }
    void post ( media::Action action, qint64 pos = 0 )
    {
        if ( useCloud () )
        {
            switch ( action )
            {
            case media::Action::Toggle:
                web.togglePlayback ();
                break;
            case media::Action::Next:
                web.next ();
                break;
            case media::Action::Previous:
                web.previous ();
                break;
            case media::Action::Seek:
                web.seek ( pos );
                break;
            }
            return;
        }
        std::lock_guard guard ( mutex );
        if ( !enabled )
            return;
        if ( action == media::Action::Seek && !pending.empty () && pending.back ().action == action )
            pending.pop_back ();
        pending.push_back ( { action, pos } );
        wake.notify_one ();
    }
    ~Impl ()
    {
        if ( !worker )
            return;
        {
            std::lock_guard guard ( mutex );
            stop = true;
            wake.notify_one ();
        }
        worker->wait ();
    }
    void run ()
    {
        std::unique_lock lock ( mutex );
        for ( ;; )
        {
            wake.wait (
                lock,
                [ this ]
                {
                    return enabled || stop;
                }
            );
            if ( stop )
                return;
            const unsigned current = epoch;
            lock.unlock ();
            auto    backend = media::makeBackend ();
            QString lastError;
            lock.lock ();
            while ( enabled && current == epoch && !stop )
            {
                std::deque<media::Request> commands;
                pending.swap ( commands );
                lock.unlock ();
                QString error;
                for ( auto cmd : commands )
                {
                    if ( !backend->send ( cmd ) )
                        error = QStringLiteral ( "当前播放器不支持这项操作" );
                }
                MediaTrack track    = backend->sample ( error );
                auto       interval = !track.available ? 850ms : track.playing ? 125ms : 400ms;
                const bool report   = !error.isEmpty () && error != lastError;
                lastError           = error;
                QMetaObject::invokeMethod (
                    &owner,
                    [ this, current, track, report, error ]
                    {
                        {
                            std::lock_guard guard ( mutex );
                            if ( current != epoch || !enabled )
                                return;
                        }
                        if ( report && !remote.available )
                            emit owner.errorOccurred ( error );
                        const bool wasRemote = useCloud ();
                        const auto previous  = local;
                        local                = track;
                        if ( !local.coverUrl.isEmpty () )
                        {
                            if ( local.coverUrl == previous.coverUrl )
                                local.cover = previous.cover;
                            else
                                web.requestCover ( local.coverUrl, 768 );
                        }
                        if ( !wasRemote || !useCloud () )
                            present ();
                    },
                    Qt::QueuedConnection
                );
                lock.lock ();
                wake.wait_for (
                    lock,
                    interval,
                    [ this, current ]
                    {
                        return stop || !enabled || current != epoch || !pending.empty ();
                    }
                );
            }
            lock.unlock ();
            backend.reset ();
            lock.lock ();
        }
    }
};

MediaFollow::MediaFollow ( QObject* parent )
    : QObject ( parent )
    , d ( std::make_unique<Impl> ( *this ) )
{
    qRegisterMetaType<MediaTrack> ();
}
MediaFollow::~MediaFollow () = default;
bool MediaFollow::isEnabled () const
{
    std::lock_guard guard ( d->mutex );
    return d->enabled;
}
void MediaFollow::setEnabled ( bool enabled )
{
    if ( enabled == isEnabled () )
        return;
    d->set ( enabled );
    if ( !enabled )
    {
        d->local  = {};
        d->remote = {};
        d->web.setEnabled ( false );
    }
    else
    {
        QTimer::singleShot (
            0,
            this,
            [ this ]
            {
                if ( isEnabled () )
                    d->web.setEnabled ( true );
            }
        );
    }
}
void MediaFollow::showSpotifySettings ( QWidget* parent )
{
    d->web.showSettings ( parent );
}
SpotifyClient* MediaFollow::spotify () const
{
    return &d->web;
}
void MediaFollow::togglePlayback ()
{
    d->post ( media::Action::Toggle );
}
void MediaFollow::previous ()
{
    d->post ( media::Action::Previous );
}
void MediaFollow::next ()
{
    d->post ( media::Action::Next );
}
void MediaFollow::seek ( qint64 ms )
{
    d->post ( media::Action::Seek, qMax ( qint64 ( 0 ), ms ) );
}
