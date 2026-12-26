#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace Lyrics
{

struct Word
{
    int    from  = 0;
    int    count = 0;
    qint64 start = 0, end = 0;
};

struct Line
{
    qint64      start = 0, end = 0;
    QString     text, translation, phonetic;
    QList<Word> words;
    bool        right = false, harmony = false;
    bool        active ( qint64 position ) const
    {
        return position >= start && position < end;
    }
    // A UTF-16 cursor plus a fractional part for a partially sung syllable.
    double progress ( qint64 position ) const;
};

enum class Format
{
    EnhancedLrc,
    Lrc,
    Text,
    Srt,
    Syllable
};

struct Document
{
    QString         title, artist, album;
    QString         raw;
    QList<Line>     lines;
    qint64          offset = 0; // positive means display earlier
    qint64          length = 0;
    bool            timed  = false;
    bool            hasWords () const;
    bool            hasTranslation () const;
    bool            hasPhonetic () const;
    int             indexAt ( qint64 position ) const;
    int             attach ( const Document& other, bool phonetic = false );
    QString         serialize ( Format format, qint64 shift = 0, bool translation = true ) const;
    static Document parse ( QString text, QString* error = nullptr );
    static Document read ( const QString& path, QString* error = nullptr );
};

QString     stamp ( qint64 ms, bool srt = false );
QString     clockText ( qint64 ms );
QStringList lyricExtensions ();
QString findSidecar ( const QStringList& directories, const QStringList& songNames, const QStringList& suffixes = {} );
QStringList trackKeys ( const QString& artist, const QString& title );
} // namespace Lyrics
