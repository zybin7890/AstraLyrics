#pragma once
#include "spotifyclient.h"
#include <QJsonObject>

namespace spotify_data {
QString encoded(const QString &text);
QByteArray form(const QList<QPair<QString,QString>> &fields);
QByteArray challenge(const QByteArray &verifier);
QList<SpotifyItem> catalog(const QJsonObject &response);
SpotifyPage catalogPage(const QJsonObject &response);
QString searchPath(const QString &term,bool albums,int offset);
QString enqueuePath(const QString &uri);
QJsonObject playbackBody(const QString &uri,int position=-1);
QList<SpotifyDevice> devices(const QJsonObject &response);
MediaTrack playback(const QJsonObject &response);
QString coverUrl(const QJsonObject &item);
bool validUri(const QString &uri, const QString &type);
}
