#include "spotifydata.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>

namespace spotify_data {
QString encoded(const QString &text) { return QString::fromLatin1(QUrl::toPercentEncoding(text)); }

QByteArray form(const QList<QPair<QString,QString>> &fields) {
    QByteArray data;
    for (const auto &[key,value] : fields) {
        if (!data.isEmpty()) data += '&';
        data += QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(value);
    }
    return data;
}

QByteArray challenge(const QByteArray &verifier) {
    return QCryptographicHash::hash(verifier,QCryptographicHash::Sha256)
           .toBase64(QByteArray::Base64UrlEncoding|QByteArray::OmitTrailingEquals);
}

bool validUri(const QString &uri,const QString &type) {
    static const QRegularExpression id(QStringLiteral("^[0-9A-Za-z]{22}\\z"));
    return uri.startsWith("spotify:"+type+":") && uri.count(':')==2 && id.match(uri.section(':',2)).hasMatch();
}

QString coverUrl(const QJsonObject &item) {
    const auto album = item.contains("album") ? item.value("album").toObject() : item;
    for (const auto &im : album.value("images").toArray()) {
        const QUrl u(im.toObject().value("url").toString());
        if (u.scheme()=="https" && u.userInfo().isEmpty() && (u.host().endsWith(".scdn.co") || u.host().endsWith(".spotifycdn.com")))
            return u.toString();
    }
    return {};
}
static QString artists(const QJsonObject &item) {
    QStringList names;
    for (const auto &artist : item.value("artists").toArray()) {
        const auto name=artist.toObject().value("name").toString();
        if (!name.isEmpty()) names.append(name);
    }
    return names.join(", ");
}
QList<SpotifyItem> catalog(const QJsonObject &response) {
    QList<SpotifyItem> items;
    const auto page=response.contains("tracks") ? response.value("tracks").toObject() : response;
    for (const auto &node:page.value("items").toArray()) {
        auto item = node.toObject();
        if (item.value("item").isObject()) item=item.value("item").toObject();
        else if (item.value("track").isObject()) item=item.value("track").toObject();
        const auto uri=item.value("uri").toString();
        const bool playlist=validUri(uri,"playlist");
        if (!playlist && !validUri(uri,"track")) continue;
        SpotifyItem t;
        t.title=item.value("name").toString();
        t.uri=uri;
        t.artist=playlist ? item.value("owner").toObject().value("display_name").toString() : artists(item);
        t.album=item.value("album").toObject().value("name").toString();
        t.imageUrl=coverUrl(item);
        t.duration=item.value("duration_ms").toInteger();
        items.push_back(t);
    }
    return items;
}

QList<SpotifyDevice> devices(const QJsonObject &response) {
    QList<SpotifyDevice> items;
    for (const auto &e:response.value("devices").toArray()) {
        auto d=e.toObject();
        if (d.value("id").toString().isEmpty() || d.value("is_restricted").toBool()) continue;
        items.push_back({d.value("id").toString(),d.value("name").toString(),
                         d.value("type").toString(),d.value("volume_percent").toInt(-1),d.value("is_active").toBool()});
    }
    return items;
}

MediaTrack playback(const QJsonObject &response) {
    const auto item=response.value("item").toObject();
    if (item.isEmpty() || item.value("name").toString().isEmpty()) return {};
    MediaTrack track;
    track.source=QStringLiteral("Spotify Connect");
    track.title=item.value("name").toString();
    const auto uri=item.value("uri").toString();
    if (validUri(uri,"track")) track.uri=uri;
    track.artist=artists(item);
    track.album=item.value("album").toObject().value("name").toString();
    track.duration=item.value("duration_ms").toInteger();
    track.position=response.value("progress_ms").toInteger();
    track.playing=response.value("is_playing").toBool();
    track.available=true;
    const auto blocked=response.value("actions").toObject().value("disallows").toObject();
    const bool allow=!response.value("device").toObject().value("is_restricted").toBool();
    track.canSeek=allow && track.duration>0 && !blocked.value("seeking").toBool();
    track.canToggle=allow && !blocked.value(track.playing ? "pausing":"resuming").toBool();
    track.canNext=allow && !blocked.value("skipping_next").toBool();
    track.canPrevious=allow && !blocked.value("skipping_prev").toBool();
    return track;
}
}
