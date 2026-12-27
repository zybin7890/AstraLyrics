#include "playlistwriter.h"

#include "spotifydata.h"

#include <algorithm>
#include <QJsonArray>
#include <QPointer>
#include <QTimer>

using namespace spotify_data;
namespace
{
bool validItem ( const QString& uri )
{
    return validUri ( uri, "track" ) || validUri ( uri, "episode" );
}
QString playlistPath ( const QString& uri )
{
    return "/playlists/" + uri.section ( ':', 2 );
}
QString itemsPath ( const QString& uri )
{
    return playlistPath ( uri ) + "/items";
}
} // namespace

PlaylistWriter::PlaylistWriter ( Backend api, QObject* parent )
    : QObject ( parent )
    , backend ( std::move ( api ) )
{
}
QString PlaylistWriter::permission ( bool published )
{
    return published ? QStringLiteral ( "playlist-modify-public" ) : QStringLiteral ( "playlist-modify-private" );
}
bool PlaylistWriter::needsGrant ( bool published ) const
{
    return !backend.granted ( permission ( published ), account );
}
bool PlaylistWriter::busy () const
{
    return stage == State::Loading || stage == State::Checking || stage == State::Authorizing
        || stage == State::Sending;
}
bool PlaylistWriter::editable () const
{
    return !busy () && stage != State::Done && stage != State::Uncertain && stage != State::Blocked;
}
void PlaylistWriter::change ( State value, const QString& message )
{
    stage    = value;
    feedback = message;
    emit changed ();
}

void PlaylistWriter::get ( const QString& path, std::function<void ( const QJsonObject& )> done )
{
    backend.request (
        "GET",
        path,
        {},
        {},
        [ self = QPointer ( this ), done = std::move ( done ) ] ( const QJsonObject& data, const QString& error, bool )
        {
            if ( !self )
                return;
            if ( !error.isEmpty () )
                self->change ( State::Failed, error );
            else
                done ( data );
        }
    );
}

void PlaylistWriter::identify ( std::function<void ()> then )
{
    if ( !owner.isEmpty () )
    {
        then ();
        return;
    }
    change ( State::Loading, "正在确认 Spotify 账户…" );
    get (
        "/me",
        [ this, then = std::move ( then ) ] ( const QJsonObject& data )
        {
            owner   = data.value ( "id" ).toString ();
            account = data.value ( "account_id" ).toString ();
            if ( owner.isEmpty () || account.isEmpty () )
            {
                owner.clear ();
                change ( State::Failed, "未能确认 Spotify 账户，请重试。" );
                return;
            }
            then ();
        }
    );
}

void PlaylistWriter::loadMore ()
{
    if ( !editable () || next < 0 )
        return;
    identify (
        [ this ]
        {
            change ( State::Loading, "正在读取可编辑的歌单…" );
            get (
                "/me/playlists?limit=50&offset=" + QString::number ( next ),
                [ this ] ( const QJsonObject& data )
                {
                    const auto rows = data.value ( "items" ).toArray ();
                    if ( !data.value ( "items" ).isArray () || data.value ( "offset" ).toInt ( -1 ) != next
                         || ( !data.value ( "next" ).toString ().isEmpty () && rows.isEmpty () ) )
                    {
                        change ( State::Failed, "歌单列表不完整，请重试。" );
                        return;
                    }
                    for ( const auto& row : rows )
                    {
                        const auto o      = row.toObject ();
                        const bool shared = o.value ( "collaborative" ).toBool ();
                        if ( !o.value ( "public" ).isBool ()
                             || ( !shared && o.value ( "owner" ).toObject ().value ( "id" ).toString () != owner ) )
                            continue;
                        const auto uri  = o.value ( "uri" ).toString (),
                                   name = o.value ( "name" ).toString ().trimmed ();
                        if ( !validUri ( uri, "playlist" ) || name.isEmpty ()
                             || std::any_of (
                                 choices.cbegin (),
                                 choices.cend (),
                                 [ & ] ( const Target& t )
                                 {
                                     return t.playlist.uri == uri;
                                 }
                             ) )
                            continue;
                        const auto count = o.value ( "items" ).toObject ().value ( "total" ).toInt ( -1 );
                        choices.append (
                            { { name, {}, {}, uri, coverUrl ( o ) }, o.value ( "public" ).toBool (), shared, count }
                        );
                    }
                    next = data.value ( "next" ).toString ().isEmpty () ? -1 : next + int ( rows.size () );
                    change ( State::Ready );
                }
            );
        }
    );
}

void PlaylistWriter::create ( const QString& name, const QString& description, bool published, const QString& item )
{
    if ( !editable () || made )
        return;
    if ( name.trimmed ().isEmpty () || name.size () > 100 || description.size () > 300
         || ( !item.isEmpty () && !validItem ( item ) ) )
    {
        change ( State::Failed, "请检查歌单名称、简介和曲目。" );
        return;
    }
    track  = item;
    target = { { name.trimmed () }, published };
    identify (
        [ this, description ]
        {
            QJsonObject body{ { "name", target.playlist.title }, { "public", target.published } };
            if ( !description.trimmed ().isEmpty () )
                body.insert ( "description", description.trimmed () );
            authorize (
                [ this, body ]
                {
                    submit ( body );
                }
            );
        }
    );
}

void PlaylistWriter::add ( const QString& playlist, const QString& item )
{
    if ( !editable () )
        return;
    const auto row = std::find_if (
        choices.cbegin (),
        choices.cend (),
        [ & ] ( const Target& t )
        {
            return t.playlist.uri == playlist;
        }
    );
    if ( row == choices.cend () || !validItem ( item ) )
    {
        change ( State::Failed, "请选择可编辑的歌单和有效曲目。" );
        return;
    }
    target = *row;
    track  = item;
    inspect ( 0 );
}

void PlaylistWriter::inspect ( int offset )
{
    change (
        State::Checking,
        offset ? QStringLiteral ( "正在查重，已检查 %1 项…" ).arg ( offset )
               : QStringLiteral ( "正在检查歌单中是否已有这首曲目…" )
    );
    const QString path = itemsPath ( target.playlist.uri ) + "?limit=100&offset=" + QString::number ( offset )
                       + "&additional_types=track,episode&fields=offset,next,total,items(item(uri))";
    get (
        path,
        [ this, offset ] ( const QJsonObject& data )
        {
            const auto rows = data.value ( "items" ).toArray ();
            if ( !data.value ( "items" ).isArray () || data.value ( "offset" ).toInt ( -1 ) != offset
                 || data.value ( "total" ).toInt ( -1 ) < offset + rows.size () )
            {
                change ( State::Failed, "歌单内容已变化，请重新检查。" );
                return;
            }
            for ( const auto& row : rows )
            {
                const auto object = row.toObject ();
                const auto song   = object.value ( "item" ).toObject ();
                if ( song.value ( "uri" ).toString () == track
                     || object.value ( "track" ).toObject ().value ( "uri" ).toString () == track )
                {
                    change ( State::Duplicate, "歌单中已有这首曲目，没有重复添加。" );
                    return;
                }
            }
            const int end = offset + int ( rows.size () );
            if ( end == data.value ( "total" ).toInt () )
            {
                authorize (
                    [ this ]
                    {
                        submit ();
                    }
                );
                return;
            }
            if ( rows.isEmpty () || data.value ( "next" ).toString ().isEmpty () )
            {
                change ( State::Failed, "歌单读取不完整，未添加曲目。" );
                return;
            }
            // Never follow server-provided next links with an access token.
            QTimer::singleShot (
                260,
                this,
                [ this, end ]
                {
                    inspect ( end );
                }
            );
        }
    );
}

void PlaylistWriter::authorize ( std::function<void ()> send )
{
    if ( !needsGrant ( target.published ) )
    {
        send ();
        return;
    }
    change ( State::Authorizing, "请在浏览器中用当前 Spotify 账户授权。" );
    backend.authorize (
        permission ( target.published ),
        account,
        [ self = QPointer ( this ), send = std::move ( send ) ] ( const QString& error )
        {
            if ( !self )
                return;
            if ( !error.isEmpty () )
                self->change ( State::Failed, error );
            else if ( self->needsGrant ( self->target.published ) )
                self->change ( State::Failed, "没有获得歌单写入权限。" );
            else
                send ();
        }
    );
}

void PlaylistWriter::submit ( const QJsonObject& details )
{
    const bool    creating = !details.isEmpty ();
    const QString path     = creating ? QStringLiteral ( "/me/playlists" ) : itemsPath ( target.playlist.uri );
    const auto    body     = creating ? details : QJsonObject{ { "uris", QJsonArray{ track } } };
    change ( State::Sending, creating ? "正在创建歌单…" : "正在添加曲目…" );
    backend.request (
        "POST",
        path,
        body,
        permission ( target.published ),
        [ self = QPointer ( this ), this, creating ] ( const QJsonObject& data, const QString& error, bool uncertain )
        {
            if ( !self )
                return;
            if ( uncertain
                 || ( creating && error.isEmpty () && !validUri ( data.value ( "uri" ).toString (), "playlist" ) ) )
            {
                change ( State::Uncertain, "Spotify 未确认写入结果，请先在 Spotify 核对再重试。" );
                return;
            }
            if ( !error.isEmpty () )
            {
                change ( State::Failed, made ? QStringLiteral ( "歌单已创建，添加失败。" ) + error : error );
                return;
            }
            if ( creating )
            {
                made                = true;
                target.playlist.uri = data.value ( "uri" ).toString ();
                target.count        = 0;
                choices.prepend ( target );
                emit written ( target.playlist, true );
                if ( !track.isEmpty () )
                {
                    submit ();
                    return;
                }
            }
            else
            {
                if ( data.value ( "snapshot_id" ).toString ().isEmpty () )
                {
                    change ( State::Uncertain, "Spotify 未确认添加结果，请先查看歌单。" );
                    return;
                }
                emit written ( target.playlist, false );
            }
            change (
                State::Done,
                made && !track.isEmpty () ? "已创建歌单并添加曲目"
                : made                    ? "已创建歌单"
                                          : "已添加到歌单"
            );
        }
    );
}

void PlaylistWriter::readTarget ( const QString& uri, std::function<void ( const Target& )> done )
{
    get (
        playlistPath ( uri ) + "?fields=uri,name,description,public,collaborative,owner(id),snapshot_id,items(total)",
        [ this, uri, done = std::move ( done ) ] ( const QJsonObject& data )
        {
            Target list;
            list.playlist.uri   = data.value ( "uri" ).toString ();
            list.playlist.title = data.value ( "name" ).toString ();
            list.description    = data.value ( "description" ).toString ();
            list.snapshot       = data.value ( "snapshot_id" ).toString ();
            list.published      = data.value ( "public" ).toBool ();
            list.shared         = data.value ( "collaborative" ).toBool ();
            list.count          = data.value ( "items" ).toObject ().value ( "total" ).toInt ( -1 );
            if ( list.playlist.uri != uri || data.value ( "owner" ).toObject ().value ( "id" ).toString ().isEmpty () )
            {
                change ( State::Failed, "无法核对歌单和所有者，请稍后重试。" );
                return;
            }
            if ( data.value ( "owner" ).toObject ().value ( "id" ).toString () != owner )
            {
                change ( State::Blocked, "仅支持管理自己创建的歌单。" );
                return;
            }
            if ( list.playlist.title.isEmpty () || list.snapshot.isEmpty () || list.count < 0
                 || !data.value ( "public" ).isBool () || !data.value ( "collaborative" ).isBool ()
                 || ( !data.value ( "description" ).isString () && !data.value ( "description" ).isNull () ) )
            {
                change ( State::Failed, "歌单信息不完整，请稍后重试。" );
                return;
            }
            done ( list );
        }
    );
}

void PlaylistWriter::manage ( const QString& playlist, const SpotifyItem& selection, ItemAction action )
{
    if ( !editable () || !target.snapshot.isEmpty () )
        return;
    removing = action == ItemAction::Remove;
    if ( !validUri ( playlist, "playlist" ) || ( removing && !validUri ( selection.uri, "track" ) )
         || ( !selection.uri.isEmpty () && ( !validItem ( selection.uri ) || selection.position < 0 ) ) )
    {
        change ( State::Blocked, "无法确认歌单或曲目位置，请刷新歌单。" );
        return;
    }
    source = selection.uri.isEmpty () ? -1 : selection.position;
    track  = selection.uri;
    identify (
        [ this, playlist ]
        {
            change ( State::Loading, "正在读取歌单信息…" );
            readTarget (
                playlist,
                [ this ] ( const Target& list )
                {
                    if ( source < 0 )
                    {
                        target = list;
                        change ( State::Ready );
                        return;
                    }
                    if ( removing )
                    {
                        if ( list.shared )
                            change ( State::Blocked, "协作歌单可由多人同时编辑，请在 Spotify 中移除歌曲。" );
                        else if ( source >= list.count )
                            change ( State::Blocked, "曲目位置已变化，请刷新歌单后重新选择。" );
                        else
                            checkRemoval ( list, 0 );
                        return;
                    }
                    if ( source >= list.count || list.count < 2 )
                    {
                        change ( State::Blocked, "歌单没有可移动的位置，请刷新歌单。" );
                        return;
                    }
                    // The same URI may occur more than once. Check just the selected
                    // absolute slot, including positions skipped in filtered views.
                    get (
                        itemsPath ( list.playlist.uri ) + "?limit=1&offset=" + QString::number ( source )
                            + "&additional_types=track,episode&fields=offset,total,items(item(uri))",
                        [ this, list ] ( const QJsonObject& data )
                        {
                            const auto rows = data.value ( "items" ).toArray ();
                            if ( data.value ( "offset" ).toInt ( -1 ) != source
                                 || data.value ( "total" ).toInt ( -1 ) != list.count || rows.size () != 1
                                 || rows.first ().toObject ().value ( "item" ).toObject ().value ( "uri" ).toString ()
                                        != track )
                            {
                                change ( State::Blocked, "曲目位置已变化，请刷新歌单后重新选择。" );
                                return;
                            }
                            target = list;
                            change ( State::Ready );
                        }
                    );
                }
            );
        }
    );
}

void PlaylistWriter::checkRemoval ( const Target& list, int offset )
{
    // DELETE accepts a URI, not an occurrence. Check the complete raw playlist,
    // including pages and entries the filtered view may never have shown.
    change ( State::Checking, QStringLiteral ( "正在核对歌曲是否唯一…  %1 / %2" ).arg ( offset ).arg ( list.count ) );
    get (
        itemsPath ( list.playlist.uri ) + "?limit=100&offset=" + QString::number ( offset )
            + "&additional_types=track,episode&fields=offset,next,total,items(is_local,item(uri,is_local))",
        [ this, list, offset ] ( const QJsonObject& data )
        {
            const auto rows     = data.value ( "items" ).toArray ();
            const auto nextPage = data.value ( "next" );
            if ( data.value ( "offset" ).toInt ( -1 ) != offset || data.value ( "total" ).toInt ( -1 ) != list.count
                 || rows.isEmpty () || rows.size () > 100 || rows.size () > list.count - offset
                 || ( !nextPage.isNull () && !nextPage.isString () )
                 || nextPage.toString ().isEmpty () != ( offset + rows.size () == list.count ) )
            {
                change ( State::Blocked, "无法核对完整歌单，未移除歌曲。请刷新后重试。" );
                return;
            }
            for ( int i = 0; i < rows.size (); ++i )
            {
                const auto row  = rows.at ( i ).toObject ();
                const auto song = row.value ( "item" ).toObject ();
                const auto uri  = song.value ( "uri" ).toString ();
                if ( row.value ( "is_local" ).toBool ( true ) || song.value ( "is_local" ).toBool ()
                     || song.contains ( "linked_from" ) || !validItem ( uri ) )
                {
                    change ( State::Blocked, "歌单含本地或无法核实的曲目，请在 Spotify 中移除歌曲。" );
                    return;
                }
                if ( offset + i == source && uri != track )
                {
                    change ( State::Blocked, "曲目位置已变化，请刷新歌单后重新选择。" );
                    return;
                }
                if ( offset + i != source && uri == track )
                {
                    change (
                        State::Blocked,
                        QStringLiteral (
                            "你选中的是第 %1 项，第 %2 项也是这首歌。\n请在 Spotify 中单独移除，避免误删。"
                        )
                            .arg ( source + 1 )
                            .arg ( offset + i + 1 )
                    );
                    return;
                }
            }
            const int end = offset + int ( rows.size () );
            if ( end < list.count )
            {
                QTimer::singleShot (
                    260,
                    this,
                    [ this, list, end ]
                    {
                        checkRemoval ( list, end );
                    }
                );
                return;
            }
            target = list;
            change ( State::Ready );
        }
    );
}

void PlaylistWriter::revise ( const QString& name, const QString& description, bool published )
{
    if ( !editable () || target.snapshot.isEmpty () || source >= 0 )
        return;
    const auto title = name.trimmed ();
    if ( title.isEmpty () || ( name != target.playlist.title && title.size () > 100 )
         || ( description != target.description && description.size () > 300 ) || ( target.shared && published ) )
    {
        change ( State::Failed, "请检查名称、简介与公开设置。" );
        return;
    }
    QJsonObject changes;
    if ( name != target.playlist.title && title != target.playlist.title )
        changes.insert ( "name", title );
    if ( description != target.description )
        changes.insert ( "description", description );
    if ( published != target.published )
        changes.insert ( "public", published );
    if ( !changes.isEmpty () )
        commit ( changes );
}

void PlaylistWriter::moveItem ( int destination )
{
    if ( removing || !editable () || target.snapshot.isEmpty () || source < 0 || destination == source )
        return;
    if ( destination < 0 || destination >= target.count )
    {
        change ( State::Failed, "目标位置超出歌单范围。" );
        return;
    }
    // Spotify's insert_before is measured before taking out the source.
    commit (
        { { "range_start", source },
            { "range_length", 1 },
            { "insert_before", destination + int ( destination > source ) },
            { "snapshot_id", target.snapshot } }
    );
}

void PlaylistWriter::removeItem ()
{
    if ( !removing || !editable () || target.snapshot.isEmpty () || source < 0 )
        return;
    commit ( { { "items", QJsonArray{ QJsonObject{ { "uri", track } } } }, { "snapshot_id", target.snapshot } } );
}

void PlaylistWriter::commit ( QJsonObject changes )
{
    authorize (
        [ this, changes ]
        {
            // Consent may have taken minutes. Compare the current version after
            // consent and never replay a change against a newer list automatically.
            change ( State::Checking, "正在核对歌单版本…" );
            readTarget (
                target.playlist.uri,
                [ this, changes ] ( const Target& fresh )
                {
                    const bool items = source >= 0;
                    if ( fresh.snapshot != target.snapshot || fresh.published != target.published
                         || fresh.shared != target.shared || fresh.count != target.count
                         || fresh.playlist.title != target.playlist.title || fresh.description != target.description )
                    {
                        change (
                            State::Blocked,
                            items ? "歌单已在别处更新，未提交修改。请刷新后重试。"
                                  : "歌单已在别处更新，未提交修改。请重新打开编辑窗口。"
                        );
                        return;
                    }
                    const auto path = playlistPath ( target.playlist.uri ) + ( items ? "/items" : "" );
                    change ( State::Sending, removing ? "正在移除歌曲…" : items ? "正在移动曲目…" : "正在保存歌单…" );
                    backend.request (
                        removing ? "DELETE" : "PUT",
                        path,
                        changes,
                        permission ( target.published ),
                        [ self = QPointer ( this ),
                            this,
                            items,
                            changes ] ( const QJsonObject& result, const QString& error, bool uncertain )
                        {
                            if ( !self )
                                return;
                            const auto snapshot = result.value ( "snapshot_id" ).toString ();
                            if ( uncertain
                                 || ( error.isEmpty () && items
                                      && ( snapshot.isEmpty () || snapshot == target.snapshot ) ) )
                            {
                                change (
                                    State::Uncertain,
                                    items ? "未收到 Spotify 确认。请按 F5 刷新歌单核对结果。"
                                          : "未收到 Spotify 确认。请重新打开编辑窗口核对修改。"
                                );
                                return;
                            }
                            if ( !error.isEmpty () )
                            {
                                change ( State::Failed, error );
                                return;
                            }
                            if ( items )
                            {
                                target.snapshot = snapshot;
                                if ( removing )
                                    --target.count;
                            }
                            else
                            {
                                target.playlist.title = changes.value ( "name" ).toString ( target.playlist.title );
                                target.description    = changes.value ( "description" ).toString ( target.description );
                                target.published      = changes.value ( "public" ).toBool ( target.published );
                            }
                            emit written ( target.playlist, false );
                            change ( State::Done, removing ? "已从歌单移除" : items ? "已移动曲目" : "已保存歌单" );
                        }
                    );
                }
            );
        }
    );
}
