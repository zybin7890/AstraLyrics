#pragma once
#include <memory>
#include <QImage>
#include <QObject>
#include <QString>
class QWidget;
class SpotifyClient;

struct SpotifyArtist
{
    QString name, uri;
};

// position and duration are in milliseconds. No current session means available == false.
struct MediaTrack
{
    QString              source, title, artist, album;
    qint64               position = 0, duration = 0;
    bool                 available = false, playing = false;
    bool                 canSeek = false, canToggle = false, canNext = false, canPrevious = false;
    QImage               cover;
    QString              uri, coverUrl;
    double               speed = 1.;
    QList<SpotifyArtist> artists;
};
Q_DECLARE_METATYPE ( MediaTrack )

class MediaFollow final : public QObject
{
    Q_OBJECT
public:
    explicit MediaFollow ( QObject* parent = nullptr );
    ~MediaFollow () override;
    bool           isEnabled () const;
    void           showSpotifySettings ( QWidget* parent );
    SpotifyClient* spotify () const;
public slots:
    void setEnabled ( bool enabled );
    void togglePlayback ();
    void seek ( qint64 milliseconds );
    void next ();
    void previous ();
signals:
    void updated ( const MediaTrack& track );
    void errorOccurred ( const QString& message );

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
