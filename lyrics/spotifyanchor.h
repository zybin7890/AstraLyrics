#pragma once
#include <mediafollow.h>
#include <QRect>
#include <QObject>
#include <atomic>
#include <functional>

namespace Lyrics
{
// All coordinates are physical screen pixels from Windows UI Automation.
struct SpotifyAnchor
{
    quintptr window = 0;
    QRect    bounds, button, content;
    MediaTrack track;
    QRect    filters, allMusic;
};

quintptr spotifyWindow ();
QThread* watchSpotify ( QObject* receiver, const std::atomic_bool& showLyrics, std::function<void ( SpotifyAnchor )> changed );
}
