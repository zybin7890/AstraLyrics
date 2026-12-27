#include "library.h"

#include <algorithm>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>
#include <spotifydata.h>

namespace Lyrics
{
namespace
{
QString matchText ( const QString& text )
{
    return text.normalized ( QString::NormalizationForm_KC ).toCaseFolded ();
}
} // namespace

int Library::Playlist::nextMissing () const
{
    // Null and local entries count towards Spotify's offset, even when omitted by the UI.
    int offset = 0;
    while ( pages.contains ( offset ) )
    {
        const int next = pages.constFind ( offset )->nextOffset;
        if ( next <= offset )
            return -1;
        offset = next;
    }
    return offset;
}

int Library::Playlist::loaded () const
{
    int total = 0;
    for ( const auto& page : pages )
        total += int ( page.items.size () );
    return total;
}

void Library::setupPlaylistSearch ()
{
    if ( findBar )
        return;
    findBar   = new QWidget ( browser );
    auto* bar = new QHBoxLayout ( findBar );
    bar->setContentsMargins ( 0, 0, 0, 0 );
    bar->setSpacing ( 12 );
    playlistSearch = new QLineEdit ( findBar );
    playlistSearch->setObjectName ( "playlistSearch" );
    playlistSearch->setAccessibleName ( QStringLiteral ( "在歌单内搜索" ) );
    playlistSearch->setToolTip ( QStringLiteral ( "按歌曲、艺人或专辑筛选，空格分隔多个关键词    Ctrl+F" ) );
    playlistSearch->addAction ( actionIcon ( "search" ), QLineEdit::LeadingPosition );
    playlistSearch->setClearButtonEnabled ( true );
    playlistSearch->setFixedHeight ( 38 );
    playlistSearch->setStyleSheet (
        "QLineEdit {color:#f5fcfa; background:#212c2d; border:1px solid #384647; border-radius:18px; padding:0 12px;}"
        "QLineEdit:hover {border-color:#627573;} QLineEdit:focus {border-color:#80edbb; background:#172525;}"
    );
    bar->addWidget ( playlistSearch, 1 );
    matchCount = new QLabel ( findBar );
    matchCount->setObjectName ( "playlistMatches" );
    matchCount->setFont ( textFont ( 13, QFont::DemiBold ) );
    matchCount->setStyleSheet ( "color:#93eaca; background:#1a3931; padding:6px 11px; border-radius:12px;" );
    bar->addWidget ( matchCount );
    retryScan = new QPushButton ( actionIcon ( "refresh-cw" ), QStringLiteral ( "重试" ), findBar );
    retryScan->setObjectName ( "playlistRetry" );
    retryScan->setCursor ( Qt::PointingHandCursor );
    retryScan->setToolTip ( QStringLiteral ( "从中断的页面继续检索" ) );
    bar->addWidget ( retryScan );
    moveTrack = new QPushButton ( actionIcon ( "list-ordered" ), QStringLiteral ( "移动曲目" ), findBar );
    moveTrack->setObjectName ( "playlistMove" );
    moveTrack->setToolTip ( "移动选中曲目    Ctrl+Shift+M" );
    moveTrack->setAccessibleName ( "移动曲目" );
    moveTrack->setCursor ( Qt::PointingHandCursor );
    moveTrack->setStyleSheet ( addToQueue->styleSheet () );
    moveTrack->setFixedHeight ( 38 );
    bar->addWidget ( moveTrack );
    connect (
        moveTrack,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            managePlaylist ( collection, listing.items.value ( results->currentRow () ) );
        }
    );
    static_cast<QVBoxLayout*> ( browser->layout () )->insertWidget ( 1, findBar );
    connect ( playlistSearch, &QLineEdit::textChanged, this, &Library::filterPlaylist );
    connect (
        playlistSearch,
        &QLineEdit::returnPressed,
        this,
        [ this ]
        {
            if ( !results->count () )
                return;
            results->setFocus ( Qt::TabFocusReason );
            if ( results->currentRow () < 0 )
                results->setCurrentRow ( 0 );
        }
    );
    scanDelay.setSingleShot ( true );
    scanDelay.setInterval ( 260 );
    connect ( &scanDelay, &QTimer::timeout, this, &Library::scanNext );
    connect (
        retryScan,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            playlist.error.clear ();
            scanNext ();
            adjustBrowser ();
        }
    );
}

bool Library::focusPlaylistSearch ()
{
    if ( active != Page::Playlist || !linked || !playlistSearch )
        return false;
    playlistSearch->setFocus ( Qt::ShortcutFocusReason );
    playlistSearch->selectAll ();
    return true;
}

bool Library::clearPlaylistSearch ()
{
    if ( active != Page::Playlist || !playlistSearch
         || ( !playlistSearch->hasFocus () && playlistSearch->text ().isEmpty () ) )
        return false;
    playlistSearch->clear ();
    results->setFocus ( Qt::ShortcutFocusReason );
    return true;
}

void Library::restoreRow ( int row, int scroll )
{
    if ( !results->count () )
        return;
    // The restored heading and filter change the viewport height. Finish that
    // layout before Qt can clamp the saved offset to the old scroll range.
    browser->layout ()->activate ();
    results->setCurrentRow ( qBound ( 0, row, results->count () - 1 ) );
    results->verticalScrollBar ()->setValue ( scroll );
    if ( auto* item = results->currentItem () )
        results->scrollToItem ( item );
}

void Library::stopScan ()
{
    scanDelay.stop ();
    if ( scanOffset >= 0 )
        service->cancelList ();
    scanOffset = -1;
}

void Library::scanNext ()
{
    if ( !linked || !playlist.filtering () || scanOffset >= 0 || searching || !playlist.error.isEmpty () )
        return;
    scanOffset = playlist.nextMissing ();
    if ( scanOffset < 0 )
        return;
    showInfo ( QStringLiteral ( "正在检索歌单…" ) );
    service->playlistTracks ( collection.uri, scanOffset );
}

void Library::filterPlaylist ( const QString& text )
{
    const auto term = text.simplified ();
    if ( active != Page::Playlist || !linked || term == playlist.term )
        return;
    if ( !playlist.filtering () )
    {
        playlist.row    = results->currentRow ();
        playlist.scroll = results->verticalScrollBar ()->value ();
    }
    playlist.term = term;
    if ( !playlist.filtering () )
    {
        stopScan ();
        playlist.error.clear ();
        if ( !playlist.pages.contains ( offset ) )
            return;
        listing = playlist.pages.value ( offset );
        renderTracks ();
        restoreRow ( playlist.row, playlist.scroll );
    }
    else if ( !playlist.pages.isEmpty () )
        renderFilter ();
}

void Library::renderFilter ( int newPage )
{
    const bool append   = newPage >= 0 && newPage == playlist.pages.lastKey ();
    const int  first    = append ? int ( listing.items.size () ) : 0;
    const auto position = listing.items.value ( results->currentRow () ).position;
    const int  scroll   = results->verticalScrollBar ()->value ();
    if ( !append )
        listing = {};
    const auto terms    = matchText ( playlist.term ).split ( ' ', Qt::SkipEmptyParts );
    int        selected = -1;
    // Keep duplicates and their absolute positions. A filtered row is not an offset.
    for ( auto it = playlist.pages.cbegin (); it != playlist.pages.cend (); ++it )
    {
        const auto& page = it.value ();
        if ( append && it.key () != newPage )
            continue;
        for ( const auto& song : page.items )
        {
            const auto text = matchText ( song.title + ' ' + song.artist + ' ' + song.album );
            if ( !std::all_of (
                     terms.cbegin (),
                     terms.cend (),
                     [ & ] ( const QString& part )
                     {
                         return text.contains ( part );
                     }
                 ) )
                continue;
            if ( newPage >= 0 && position >= 0 && position == song.position )
                selected = int ( listing.items.size () );
            listing.items.append ( song );
        }
    }
    renderTracks ( first );
    if ( selected >= 0 && !append )
        restoreRow ( selected, scroll );
    if ( playlist.nextMissing () >= 0 && scanOffset < 0 && playlist.error.isEmpty () )
        scanDelay.start ();
}

Library::AlbumAction Library::albumAction ( const QString& uri ) const
{
    switch ( albumStates.value ( uri ) )
    {
    case AlbumState::Saved:
        return { "circle-check", "已收藏", "从收藏中移除专辑", true };
    case AlbumState::Absent:
        return { "plus", "收藏专辑", "收藏专辑", true };
    case AlbumState::Adding:
        return { "clock-3", "收藏中…", "正在收藏专辑", false };
    case AlbumState::Removing:
        return { "clock-3", "移除中…", "正在移除专辑", false };
    case AlbumState::Retry:
        return { "refresh-cw", "重试查询", "重新读取专辑收藏状态", true };
    default:
        return { "clock-3", "查询中…", "正在读取专辑收藏状态", false };
    }
}

void Library::ensureAlbumControls ()
{
    if ( saveCollection )
        return;
    auto make = [ this ] ( const QString& name )
    {
        auto* button = new QPushButton ( browser );
        button->setObjectName ( name );
        button->setCursor ( Qt::PointingHandCursor );
        button->setCheckable ( true );
        button->setFixedHeight ( 38 );
        button->setIconSize ( QSize ( 18, 18 ) );
        button->setStyleSheet (
            "QPushButton {background:#253234; border:1px solid #475958; border-radius:18px; padding:0; outline:0; "
            "font-size:13px; font-weight:600;}"
            "QPushButton:hover {background:#364647; border-color:#7c9391;}"
            "QPushButton:checked {background:#193c31; color:#91efc4; border-color:#3c8265;}"
            "QPushButton:checked:hover {background:#255140;} QPushButton:disabled {background:#253032; color:#a2b1ad;}"
            "QPushButton:focus {border:2px solid #abffdb;}"
        );
        button->hide ();
        return button;
    };
    saveCollection = make ( "saveCollection" );
    saveSelection  = make ( "saveAlbum" );
    collectionActions->insertWidget ( collectionActions->indexOf ( external ), saveCollection );
    resultActions->insertWidget ( resultActions->indexOf ( openResult ), saveSelection );
    connect (
        saveCollection,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            toggleAlbum ( collection );
        }
    );
    connect (
        saveSelection,
        &QPushButton::clicked,
        this,
        [ this ]
        {
            toggleAlbum ( listing.items.value ( results->currentRow () ) );
        }
    );
    connect (
        service,
        &SpotifyClient::albumStatesReady,
        this,
        [ this ] ( const QHash<QString, bool>& states )
        {
            for ( auto it = states.cbegin (); it != states.cend (); ++it )
                if ( albumStates.value ( it.key () ) == AlbumState::Checking )
                    albumStates[ it.key () ] = it.value () ? AlbumState::Saved : AlbumState::Absent;
            markAlbums ();
        }
    );
    connect (
        service,
        &SpotifyClient::albumStatesFailed,
        this,
        [ this ] ( const QStringList& uris, const QString& error )
        {
            bool relevant = false;
            for ( const auto& uri : uris )
                if ( albumStates.value ( uri ) == AlbumState::Checking )
                {
                    albumStates[ uri ] = AlbumState::Retry;
                    relevant |= uri == collection.uri || uri == listing.items.value ( results->currentRow () ).uri;
                }
            markAlbums ();
            if ( relevant )
                emit notice ( error );
        }
    );
    connect ( service, &SpotifyClient::albumSaveFinished, this, &Library::finishAlbumSave );
}

void Library::updateAlbumButtons ()
{
    if ( !saveCollection )
        return;
    auto update = [ this ] ( QPushButton* button, const QString& uri, bool compact )
    {
        const bool visible = linked && uri.startsWith ( "spotify:album:" );
        button->setVisible ( visible );
        if ( !visible )
            return;
        const auto action = albumAction ( uri );
        button->setFixedWidth ( compact ? 38 : 112 );
        button->setText ( compact ? QString () : action.label );
        button->setIcon ( actionIcon ( action.icon ) );
        button->setAccessibleName ( action.hint );
        button->setToolTip ( action.hint );
        button->setEnabled ( action.enabled );
        button->setChecked ( albumStates.value ( uri ) == AlbumState::Saved );
    };
    update ( saveCollection, collection.uri, width () < 670 );
    update ( saveSelection, listing.items.value ( results->currentRow () ).uri, width () < 650 );
}

void Library::checkAlbums ( const QList<SpotifyItem>& albums, bool force )
{
    if ( !linked )
        return;
    QStringList request;
    for ( const auto& album : albums )
    {
        const auto& uri   = album.uri;
        const auto  state = albumStates.value ( uri );
        if ( !spotify_data::validUri ( uri, "album" ) || pendingAlbums.contains ( uri )
             || state == AlbumState::Checking )
            continue;
        if ( !force && state != AlbumState::Unknown )
            continue;
        albumStates[ uri ] = AlbumState::Checking;
        request.append ( uri );
    }
    if ( request.isEmpty () )
        return;
    updateAlbumButtons ();
    for ( int i = 0; i < request.size (); i += 40 )
        service->checkAlbums ( request.mid ( i, 40 ) );
}

void Library::toggleAlbum ( const SpotifyItem& album )
{
    if ( !linked || !spotify_data::validUri ( album.uri, "album" ) )
        return;
    const auto state = albumStates.value ( album.uri );
    if ( state == AlbumState::Retry )
    {
        checkAlbums ( { album }, true );
        return;
    }
    if ( state != AlbumState::Saved && state != AlbumState::Absent )
        return;
    const bool save          = state == AlbumState::Absent;
    albumStates[ album.uri ] = save ? AlbumState::Adding : AlbumState::Removing;
    pendingAlbums.insert ( album.uri, album );
    updateAlbumButtons ();
    service->saveAlbum ( album.uri, save );
}

void Library::finishAlbumSave ( const QString& uri, bool saved, const QString& error )
{
    if ( !pendingAlbums.contains ( uri ) || saved != ( albumStates.value ( uri ) == AlbumState::Adding ) )
        return;
    const auto album = pendingAlbums.take ( uri );
    if ( !error.isEmpty () )
    {
        albumStates[ uri ] = saved ? AlbumState::Absent : AlbumState::Saved;
        markAlbums ();
        emit notice ( error );
        return;
    }
    albumStates[ uri ] = saved ? AlbumState::Saved : AlbumState::Absent;
    // A change can shift every later page. Keep a complete one-page shelf in
    // sync locally and re-fetch only paginated views, retaining their place.
    auto sync = [ & ] ( SpotifyPage& page, int& start, int& row )
    {
        auto& items = page.items;
        if ( start > 0 || page.nextOffset >= 0 || ( saved && items.size () >= 50 ) )
        {
            if ( !saved && items.size () == 1 && items.first ().uri == uri && page.nextOffset < 0 )
                start = qMax ( 0, start - 50 );
            return false;
        }
        const auto it = std::find_if (
            items.cbegin (),
            items.cend (),
            [ & ] ( const SpotifyItem& item )
            {
                return item.uri == uri;
            }
        );
        if ( saved && it == items.cend () )
        {
            items.prepend ( album );
            ++row;
        }
        else if ( !saved && it != items.cend () )
        {
            const int index = int ( it - items.cbegin () );
            items.removeAt ( index );
            if ( row > index || row >= items.size () )
                --row;
        }
        page.total = int ( items.size () );
        return true;
    };
    for ( auto& visit : history )
        if ( visit.page == Page::SavedAlbums && !visit.pending )
            visit.pending = !sync ( visit.listing, visit.offset, visit.row );
    if ( active == Page::SavedAlbums )
    {
        int       row    = results->currentRow ();
        const int scroll = results->verticalScrollBar ()->value ();
        if ( searching || !sync ( listing, offset, row ) )
        {
            resumeRow    = qMax ( 0, row );
            resumeScroll = scroll;
            query ();
        }
        else
        {
            renderTracks ();
            restoreRow ( row, scroll );
        }
    }
    markAlbums ();
    emit notice ( saved ? QStringLiteral ( "已收藏专辑" ) : QStringLiteral ( "已从收藏中移除专辑" ) );
}
} // namespace Lyrics
