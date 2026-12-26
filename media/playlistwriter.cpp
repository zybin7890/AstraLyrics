#include "playlistwriter.h"
#include "spotifydata.h"
#include <QJsonArray>
#include <QPointer>
#include <QTimer>
#include <algorithm>

using namespace spotify_data;
namespace {
bool validItem(const QString &uri) {return validUri(uri,"track") || validUri(uri,"episode");}
QString itemsPath(const QString &uri) {return "/playlists/"+uri.section(':',2)+"/items";}
}

PlaylistWriter::PlaylistWriter(Backend api,QObject *parent):QObject(parent),backend(std::move(api)) {}
QString PlaylistWriter::permission(bool published)
{
    return published ? QStringLiteral("playlist-modify-public") : QStringLiteral("playlist-modify-private");
}
bool PlaylistWriter::needsGrant(bool published) const {return !backend.granted(permission(published));}
bool PlaylistWriter::busy() const
{
    return stage==State::Loading || stage==State::Checking || stage==State::Authorizing || stage==State::Sending;
}
bool PlaylistWriter::editable() const {return !busy() && stage!=State::Done && stage!=State::Uncertain;}
void PlaylistWriter::change(State value,const QString &message)
{
    stage=value;
    feedback=message;
    emit changed();
}

void PlaylistWriter::get(const QString &path,std::function<void(const QJsonObject &)> done)
{
    backend.request(path,{},{},[self=QPointer(this),done=std::move(done)](const QJsonObject &data,const QString &error,bool){
        if (!self) return;
        if (!error.isEmpty()) self->change(State::Failed,error);
        else done(data);
    });
}

void PlaylistWriter::identify(std::function<void()> then)
{
    if (!owner.isEmpty()) {then();return;}
    change(State::Loading,"正在确认 Spotify 账户…");
    get("/me",[this,then=std::move(then)](const QJsonObject &data){
        owner=data.value("id").toString();
        account=data.value("account_id").toString();
        if (owner.isEmpty() || account.isEmpty()) {
            owner.clear();
            change(State::Failed,"未能确认 Spotify 账户，请重试。");
            return;
        }
        then();
    });
}

void PlaylistWriter::loadMore()
{
    if (!editable() || next<0) return;
    identify([this]{
        change(State::Loading,"正在读取可编辑的歌单…");
        get("/me/playlists?limit=50&offset="+QString::number(next),[this](const QJsonObject &data){
            const auto rows=data.value("items").toArray();
            if (!data.value("items").isArray() || data.value("offset").toInt(-1)!=next ||
                (!data.value("next").toString().isEmpty() && rows.isEmpty())) {
                change(State::Failed,"歌单列表不完整，请重试。");
                return;
            }
            for (const auto &row:rows) {
                const auto o=row.toObject();
                const bool shared=o.value("collaborative").toBool();
                if (!o.value("public").isBool() || (!shared && o.value("owner").toObject().value("id").toString()!=owner)) continue;
                const auto uri=o.value("uri").toString(),name=o.value("name").toString().trimmed();
                if (!validUri(uri,"playlist") || name.isEmpty() ||
                    std::any_of(choices.cbegin(),choices.cend(),[&](const Target &t){return t.playlist.uri==uri;})) continue;
                const auto count=o.value("items").toObject().value("total").toInt(-1);
                choices.append({{name,{},{},uri,coverUrl(o)},o.value("public").toBool(),shared,count});
            }
            next=data.value("next").toString().isEmpty() ? -1 : next+int(rows.size());
            change(State::Ready);
        });
    });
}

void PlaylistWriter::create(const QString &name,const QString &description,bool published,const QString &item)
{
    if (!editable() || made) return;
    if (name.trimmed().isEmpty() || name.size()>100 || description.size()>300 || (!item.isEmpty() && !validItem(item))) {
        change(State::Failed,"请检查歌单名称、简介和曲目。");
        return;
    }
    track=item;
    target={{name.trimmed()},published};
    identify([this,description]{
        QJsonObject body{{"name",target.playlist.title},{"public",target.published}};
        if (!description.trimmed().isEmpty()) body.insert("description",description.trimmed());
        authorize(body);
    });
}

void PlaylistWriter::add(const QString &playlist,const QString &item)
{
    if (!editable()) return;
    const auto row=std::find_if(choices.cbegin(),choices.cend(),[&](const Target &t){return t.playlist.uri==playlist;});
    if (row==choices.cend() || !validItem(item)) {change(State::Failed,"请选择可编辑的歌单和有效曲目。");return;}
    target=*row;
    track=item;
    inspect(0);
}

void PlaylistWriter::inspect(int offset)
{
    change(State::Checking,offset ? QStringLiteral("正在查重，已检查 %1 项…").arg(offset) : QStringLiteral("正在检查歌单中是否已有这首曲目…"));
    const QString path=itemsPath(target.playlist.uri)+"?limit=100&offset="+QString::number(offset)
        +"&additional_types=track,episode&fields=offset,next,total,items(item(uri))";
    get(path,[this,offset](const QJsonObject &data){
        const auto rows=data.value("items").toArray();
        if (!data.value("items").isArray() || data.value("offset").toInt(-1)!=offset ||
            data.value("total").toInt(-1)<offset+rows.size()) {
            change(State::Failed,"歌单内容已变化，请重新检查。");
            return;
        }
        for (const auto &row:rows) {
            const auto object=row.toObject();
            const auto song=object.value("item").toObject();
            if (song.value("uri").toString()==track || object.value("track").toObject().value("uri").toString()==track) {
                change(State::Duplicate,"歌单中已有这首曲目，没有重复添加。");
                return;
            }
        }
        const int end=offset+int(rows.size());
        if (end==data.value("total").toInt()) {authorize();return;}
        if (rows.isEmpty() || data.value("next").toString().isEmpty()) {
            change(State::Failed,"歌单读取不完整，未添加曲目。");
            return;
        }
        // Never follow server-provided next links with an access token.
        QTimer::singleShot(260,this,[this,end]{inspect(end);});
    });
}

void PlaylistWriter::authorize(QJsonObject details)
{
    if (!needsGrant(target.published)) {submit(details);return;}
    change(State::Authorizing,"请在浏览器中用当前 Spotify 账户授权。");
    backend.authorize(permission(target.published),account,[self=QPointer(this),details](const QString &error){
        if (!self) return;
        if (!error.isEmpty()) self->change(State::Failed,error);
        else if (self->needsGrant(self->target.published)) self->change(State::Failed,"没有获得歌单写入权限。");
        else self->submit(details);
    });
}

void PlaylistWriter::submit(const QJsonObject &details)
{
    const bool creating=!details.isEmpty();
    const QString path=creating ? QStringLiteral("/me/playlists") : itemsPath(target.playlist.uri);
    const auto body=creating ? details : QJsonObject{{"uris",QJsonArray{track}}};
    change(State::Sending,creating ? "正在创建歌单…" : "正在添加曲目…");
    backend.request(path,body,permission(target.published),[self=QPointer(this),this,creating](const QJsonObject &data,const QString &error,bool uncertain){
        if (!self) return;
        if (uncertain || (creating && error.isEmpty() && !validUri(data.value("uri").toString(),"playlist"))) {
            change(State::Uncertain,"Spotify 未确认写入结果，请先在 Spotify 核对再重试。");
            return;
        }
        if (!error.isEmpty()) {
            change(State::Failed,made ? QStringLiteral("歌单已创建，添加失败。")+error : error);
            return;
        }
        if (creating) {
            made=true;
            target.playlist.uri=data.value("uri").toString();
            target.count=0;
            choices.prepend(target);
            emit written(target.playlist,true);
            if (!track.isEmpty()) {submit();return;}
        } else {
            if (data.value("snapshot_id").toString().isEmpty()) {
                change(State::Uncertain,"Spotify 未确认添加结果，请先查看歌单。");
                return;
            }
            emit written(target.playlist,false);
        }
        change(State::Done,made && !track.isEmpty() ? "已创建歌单并添加曲目" : made ? "已创建歌单" : "已添加到歌单");
    });
}
