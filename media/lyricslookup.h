#pragma once
#include <memory>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

struct LyricMatch
{
    QString title, artist, album, text, source;
    qint64  duration = 0;
    bool    synced   = false;
};
class LyricsLookup final : public QObject
{
    Q_OBJECT
public:
    explicit LyricsLookup ( QObject* parent = nullptr );
    ~LyricsLookup () override;
    // duration in milliseconds. Each search replaces the previous one.
    void search (
        const QString&     title,
        const QString&     artist   = {},
        qint64             duration = 0,
        const QStringList& sources  = { "lrclib" }
    );
    void cancel ();
signals:
    void finished ( const QList<LyricMatch>& matches, const QString& error );

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
