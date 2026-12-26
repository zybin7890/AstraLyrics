#pragma once
#include "spotifyclient.h"

#include <QCache>
#include <QPointer>
#include <QSet>

class QNetworkAccessManager;
class QNetworkDiskCache;

class SpotifyCache final : public QObject
{
    Q_OBJECT
public:
    explicit SpotifyCache ( QObject* parent = nullptr );
    void request ( const QString& url, int pixels );
    void clear ();
    enum class Shelf
    {
        Recent,
        Playlists
    };
    static QList<SpotifyItem> read ( Shelf key );
    static void               write ( Shelf key, const QList<SpotifyItem>& items );
signals:
    void ready ( const QString& url, const QImage& image );

private:
    QNetworkAccessManager*  network = nullptr;
    QNetworkDiskCache*      storage = nullptr;
    QCache<QString, QImage> covers{ 24 * 1024 };
    QHash<QString, int>     pending;
    unsigned                generation = 0;
};
