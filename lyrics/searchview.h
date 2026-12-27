#pragma once
#include "surface.h"

#include <QScrollArea>
#include <QTimer>
#include <spotifyclient.h>

class QLabel;
class QPushButton;
namespace Lyrics
{
enum SearchScope
{
    Songs,
    LyricSearch,
    Albums,
    Artists,
    AllMusic,
    PlaylistSearch
};
class SearchTile;

// A single scroll surface for the mixed Spotify response. Each target is a
// real focusable button, including the section links and per-track menus.
class SearchView final : public QScrollArea
{
    Q_OBJECT
public:
    SearchView ( Style& style, SpotifyClient* client, QWidget* parent );
    void    display ( const SpotifyOverview& overview, quint64 id );
    void    discard ();
    void    receiveCover ( const QString& url, const QImage& image );
    void    refreshStyle ();
    void    focusResults ( const QString& key = {} );
    QString selection () const
    {
        return selected;
    }
signals:
    void activated ( const SpotifyItem& item );
    void artistRequested ( const QList<SpotifyArtist>& artists, const QString& name, const QPoint& location );
    void options ( const SpotifyItem& item, const QPoint& location );
    void queued ( const SpotifyItem& item );
    void more ( int scope );
    void focusField ();

protected:
    bool eventFilter ( QObject* watched, QEvent* event ) override;
    void resizeEvent ( QResizeEvent* event ) override;
    void showEvent ( QShowEvent* event ) override;

private:
    Style&         look;
    SpotifyClient* service;
    struct Section
    {
        QLabel*            heading;
        QPushButton*       link;
        QList<SearchTile*> cards;
        bool               hasNext = false;
    };
    Section            best, tracks, artists, albums, playlists;
    QList<SearchTile*> visible;
    QTimer             delay;
    QSet<QString>      requested;
    QString            selected;
    quint64            revision    = 0;
    int                paletteMode = -1;
    void               layoutResults ();
    void               loadArt ();
};
} // namespace Lyrics
