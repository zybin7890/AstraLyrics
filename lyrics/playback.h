#pragma once
#include "document.h"

#include <mediafollow.h>
#include <memory>
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QSettings>
#include <QStringList>
#include <QTimer>

namespace Lyrics
{

class Playback final : public QObject
{
    Q_OBJECT
public:
    enum class Mode
    {
        Sample,
        Preview,
        Follow
    };
    explicit Playback ( QSettings& settings, QObject* parent = nullptr );
    ~Playback () override;
    Mode mode () const
    {
        return kind;
    }
    bool playing () const
    {
        return running;
    }
    bool   canSeek () const;
    bool   canPlay () const;
    bool   canNext () const;
    bool   canPrevious () const;
    qint64 position () const;
    qint64 duration () const
    {
        return total;
    }
    qint64 lyricPosition () const
    {
        return position () + doc.offset + correction;
    }
    int offset () const
    {
        return correction;
    }
    const Document& document () const
    {
        return doc;
    }
    int currentLine () const
    {
        return doc.indexAt ( lyricPosition () );
    }
    const QString& title () const
    {
        return name;
    }
    const QString& artist () const
    {
        return performer;
    }
    const QString& album () const
    {
        return record;
    }
    const QString& lyricPath () const
    {
        return lyricsFile;
    }
    const QString& lyricSource () const
    {
        return provider;
    }
    const QImage& cover () const
    {
        return artwork;
    }
    QString sourceText () const;
    QString identity () const
    {
        return id;
    }
    MediaFollow& connection ()
    {
        return follow;
    }
    const MediaTrack& track () const
    {
        return remote;
    }
    static const QImage& sampleCover ();
    void                 sample ();
    void                 setFollow ( bool enabled );
    void                 openFiles ( const QStringList& files );
    void                 openLyrics ( const QString& path, bool standalone = false );
    void                 attachLyrics ( const QString& path, bool phonetic );
    void                 useDocument ( Document replacement, const QString& savedPath = {} );
    void                 useMatch (
        Document       replacement,
        const QString& title,
        const QString& artist,
        qint64         duration,
        const QString& source
    );
    void applyCover ( const QImage& image );
    void lookup ( bool reset = false );
    void previewOffset ( int ms );
    void setOffset ( int ms );
    void seek ( qint64 ms );
    void jumpTo ( int line );
    void toggle ();
    void step ( int direction );
    void stop ();
signals:
    void changed ();
    void lyricsChanged ();
    void coverChanged ();
    void trackChanged ();
    void positionReset ();
    void notice ( const QString& message );

private:
    QSettings&    prefs;
    Mode          kind = Mode::Sample;
    qint64        base = 0, total = 0;
    int           correction = 0;
    bool          running = false, coverOverride = false;
    QString       name, performer, record, id, lyricsFile, provider;
    QImage        artwork;
    QElapsedTimer timer;
    QTimer        finishTimer;
    Document      doc;
    MediaFollow   follow;
    MediaTrack    remote;
    void          reset ();
    void          anchor ( qint64 ms, bool play );
    void          arrive ( const MediaTrack& item );
    void          useSidecars ( const QString& path );
    void          setIdentity ( const QString& key );
    QString       songSetting ( const QString& key ) const;
};
} // namespace Lyrics
