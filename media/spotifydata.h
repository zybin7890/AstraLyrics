#pragma once
#include "spotifyclient.h"

#include <optional>
#include <QJsonObject>

namespace spotify_data
{
QString                        encoded ( const QString& text );
QByteArray                     form ( const QList<QPair<QString, QString>>& fields );
QByteArray                     challenge ( const QByteArray& verifier );
QList<SpotifyItem>             catalog ( const QJsonObject& response );
SpotifyPage                    catalogPage ( const QJsonObject& response );
QString                        searchPath ( const QString& term, SpotifySearch type, int offset );
std::optional<SpotifyOverview> searchOverview ( const QJsonObject& response );
QString                        artistAlbumsPath ( const QString& uri, SpotifyReleases group, int offset );
SpotifyItem                    artistProfile ( const QJsonObject& item );
QString                        spotifyLink ( const QString& uri );
// No value is a normal search. An empty value is a link we must not send to any search provider.
std::optional<QString> sharedUri ( const QString& text );
QString                sharedPath ( const QString& uri );
SpotifyItem            sharedItem ( const QString& uri, const QJsonObject& response );
QString                enqueuePath ( const QString& uri );
QString                albumLibraryPath ( const QStringList& uris, bool check );
QHash<QString, bool>   albumStates ( const QStringList& uris, const QJsonObject& response );
QJsonObject            playbackBody ( const QString& uri, int position = -1 );
QList<SpotifyDevice>   devices ( const QJsonObject& response );
MediaTrack             playback ( const QJsonObject& response );
QString                coverUrl ( const QJsonObject& item );
bool                   validUri ( const QString& uri, const QString& type );
} // namespace spotify_data
