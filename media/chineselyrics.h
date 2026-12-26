#pragma once
#include "lyricslookup.h"

class QNetworkAccessManager;

class ChineseLyrics final : public QObject
{
    Q_OBJECT
public:
    explicit ChineseLyrics ( QObject* parent = nullptr );
    ~ChineseLyrics () override;
    void search (
        const QString&     title,
        const QString&     artist     = {},
        qint64             durationMs = 0,
        const QStringList& sources    = { "qq", "netease" }
    );
    // Silent cancellation, also performed by a subsequent search.
    void cancel ();
signals:
    void finished ( const QList<LyricMatch>& matches, const QString& error );

private:
    friend class ChineseLyricsTest;
    ChineseLyrics ( QNetworkAccessManager& network, int timeoutMs, QObject* parent );
    struct Impl;
    std::unique_ptr<Impl> d;
};
