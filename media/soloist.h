#pragma once
#include "spotifyclient.h"

#include <functional>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QTimer>

class QProcess;

// Controls a user-installed Spotify Soloist. The API key and Connect session
// belong entirely to the upstream executable.
class Soloist final : public QObject
{
    Q_OBJECT
public:
    struct Config
    {
        QString program, device = "Astra Lyrics";
        int     port                               = 0;
        bool    launch                             = false;
        bool    operator== ( const Config& ) const = default;
    };
    explicit Soloist ( QObject* parent = nullptr );
    ~Soloist () override;
    QWidget*      settingsPage ( QWidget* parent );
    void          restore ();
    void          configure ( Config config );
    void          disable ();
    static Config savedConfig ();
    bool          enabled () const
    {
        return enabled_;
    }
    bool active () const
    {
        return active_;
    }
    QString status () const
    {
        return message;
    }
    MediaTrack snapshot () const;
    void       publish ();
    void       toggle ();
    void       seek ( qint64 milliseconds );
    void       next ();
    void       previous ();
    void       play ( const QString& uri );
    void       volume ( int percent );
    void       shuffle ( bool on );
    void       repeat ( const QString& mode );
    void       enqueue ( const QString& uri );
    using QueueReply = std::function<void ( const SpotifyPage&, const QString& )>;
    void queue ( QueueReply callback );
signals:
    void activeChanged ( bool active );
    void statusChanged ( const QString& message );
    void updated ( const MediaTrack& track );
    void optionsChanged ( int volume, bool shuffle, const QString& repeat );
    void enqueued ( const QString& uri );
    void queueChanged ();
    void errorOccurred ( const QString& message );

private:
    using Reply = std::function<void ( int, const QByteArray& )>;
    struct Request
    {
        QStringList args;
        Reply       done;
    };
    Config         config;
    bool           enabled_ = false, active_ = false, loggedIn = false, restored = false;
    QString        message, endpoint, deviceName, mode;
    int            volumePercent = -1;
    bool           shuffled      = false;
    double         speed         = 1.;
    QElapsedTimer  sampled;
    MediaTrack     track;
    SpotifyItem    current;
    QJsonObject    actions;
    QByteArray     stream;
    QTimer         tick, initial, discovery, handshake;
    QProcess *     daemon = nullptr, *trace = nullptr, *call = nullptr;
    QList<Request> pending;
    unsigned       epoch = 0, stateRevision = 0, session = 0;
    int            attempts = 0;
    void           setStatus ( const QString& text );
    void           setActive ( bool active );
    void           stop ( bool stopDaemon );
    void           connectLocal ();
    void           startPlayer ();
    void           attach ();
    void           readEvents ();
    void           receive ( const QJsonObject& event );
    void           updateOptions ( const QJsonObject& event );
    void           requestState ();
    void           send ( QStringList args, Reply done );
    void           sendNext ();
    void           control ( const QString& action, const QStringList& args, const QString& queued = {} );
};
