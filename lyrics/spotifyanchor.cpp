// clang-format off
#include <windows.h>
#include <wrl/client.h>
#include <uiautomation.h>
#include "spotifyanchor.h"
#include <QThread>
#include <QElapsedTimer>
// clang-format on

namespace Lyrics
{
namespace
{
using Microsoft::WRL::ComPtr;
using Element = ComPtr<IUIAutomationElement>;

bool spotifyProcess ( HWND window )
{
    DWORD pid = 0;
    GetWindowThreadProcessId ( window, &pid );
    HANDLE process = OpenProcess ( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid );
    if ( !process )
        return false;
    wchar_t path[ 2048 ];
    DWORD   length = std::size ( path );
    const bool ok = QueryFullProcessImageNameW ( process, 0, path, &length );
    CloseHandle ( process );
    return ok && QString::fromWCharArray ( path, length ).endsWith ( "\\Spotify.exe", Qt::CaseInsensitive );
}

QRect boundsOf ( IUIAutomationElement* element )
{
    RECT r{};
    if ( !element || FAILED ( element->get_CurrentBoundingRectangle ( &r ) ) )
        return {};
    return { r.left, r.top, r.right - r.left, r.bottom - r.top };
}

// Only the home filter and the player bar are relevant. The sole action on
// Spotify is selecting Music on Home. Lyrics, playback and login are never invoked.
class Reader
{
    ComPtr<IUIAutomation>          ui;
    ComPtr<IUIAutomationCondition> mainId, all, buttons;
    HWND                           current = nullptr;
    Element                        main, lyrics, footer, seek, playPause;
    QRect                          lastSize, content;
    Element                        homeAll, homeMusic, homeLast, homeList;
    QElapsedTimer                  filterScan, selection;
    ComPtr<IUIAutomationCondition> listType;

    static QString label ( const Element& element )
    {
        BSTR text = nullptr;
        if ( !element || FAILED ( element->get_CurrentName ( &text ) ) || !text )
            return {};
        const auto value = QString::fromWCharArray ( text ).trimmed ();
        SysFreeString ( text );
        return value;
    }

    // Use only the current title, artist and scrubber exposed by the official
    // player. The lyrics clock keeps working even when Windows SMTC is idle.
    MediaTrack readTrack ()
    {
        MediaTrack track;
        if ( !footer )
            return track;
        auto find = [ this ] ( int type )
        {
            VARIANT v{};
            v.vt = VT_I4;
            v.lVal = type;
            ComPtr<IUIAutomationCondition> filter;
            ComPtr<IUIAutomationElementArray> result;
            if ( SUCCEEDED ( ui->CreatePropertyCondition ( UIA_ControlTypePropertyId, v, &filter ) ) )
                footer->FindAll ( TreeScope_Descendants, filter.Get (), &result );
            return result;
        };
        auto links = find ( UIA_HyperlinkControlTypeId );
        int n = 0;
        if ( !links || FAILED ( links->get_Length ( &n ) ) || n < 1 )
            return track;
        Element title, artist;
        links->GetElement ( 0, &title );
        if ( n > 1 )
            links->GetElement ( 1, &artist );
        track.title = label ( title );
        track.artist = label ( artist );
        track.source = "Spotify";
        track.available = !track.title.isEmpty ();
        if ( !seek )
        {
            auto sliders = find ( UIA_SliderControlTypeId );
            if ( sliders && SUCCEEDED ( sliders->get_Length ( &n ) ) && n > 0 )
                sliders->GetElement ( 0, &seek );
        }
        if ( seek )
        {
            ComPtr<IUIAutomationRangeValuePattern> range;
            double value = 0, max = 0;
            if ( SUCCEEDED ( seek->GetCurrentPatternAs ( UIA_RangeValuePatternId, IID_PPV_ARGS ( &range ) ) )
                 && range && SUCCEEDED ( range->get_CurrentMaximum ( &max ) ) && max > 1000
                 && SUCCEEDED ( range->get_CurrentValue ( &value ) ) )
            {
                track.duration = qRound64 ( max );
                track.position = qRound64 ( value );
                const auto action = label ( playPause );
                track.playing = action == "暂停" || action == "暫停" || action.compare ( "Pause", Qt::CaseInsensitive ) == 0;
            }
            else
                seek.Reset ();
        }
        return track;
    }

    bool findMain ( HWND window )
    {
        Element root;
        return SUCCEEDED ( ui->ElementFromHandle ( window, &root ) ) && root
            && SUCCEEDED ( root->FindFirst ( TreeScope_Descendants, mainId.Get (), &main ) ) && main;
    }

    void clearFilters ()
    {
        homeList.Reset ();
        homeAll.Reset ();
        homeMusic.Reset ();
        homeLast.Reset ();
    }

    // A search page can also contain a Music checkbox. Only accept the Home
    // list with the adjacent All, Music and Podcasts/Audiobooks controls.
    void findFilters ( const QRect& bounds )
    {
        filterScan.start ();
        clearFilters ();
        ComPtr<IUIAutomationElementArray> groups;
        int count = 0;
        if ( !listType || FAILED ( main->FindAll ( TreeScope_Children, all.Get (), &groups ) ) || !groups
             || FAILED ( groups->get_Length ( &count ) ) )
            return;
        for ( int i = 0; i < count; ++i )
        {
            Element group, body, list;
            if ( FAILED ( groups->GetElement ( i, &group ) ) || !group )
                continue;
            const auto r = boundsOf ( group.Get () );
            if ( r.width () < 260 || r.height () < bounds.height () * .42 || r.top () <= bounds.top () )
                continue;
            ComPtr<IUIAutomationElementArray> children;
            int size = 0;
            if ( FAILED ( group->FindAll ( TreeScope_Children, all.Get (), &children ) ) || !children
                 || FAILED ( children->get_Length ( &size ) ) )
                continue;
            for ( int j = 0; j < qMin ( size, 4 ); ++j )
            {
                if ( FAILED ( children->GetElement ( j, &body ) ) || !body || boundsOf ( body.Get () ).height () < r.height () * .7 )
                    continue;
                if ( SUCCEEDED ( body->FindFirst ( TreeScope_Children, listType.Get (), &list ) ) && list )
                    break;
            }
            if ( !list )
                continue;
            const auto row = boundsOf ( list.Get () );
            if ( row.top () < r.top () - 3 || row.top () > r.top () + 50 || row.height () > 180 )
                continue;
            ComPtr<IUIAutomationElementArray> choices;
            int n = 0;
            if ( FAILED ( list->FindAll ( TreeScope_Children, all.Get (), &choices ) ) || !choices
                 || FAILED ( choices->get_Length ( &n ) ) || n < 3 || n > 12 )
                continue;
            Element first, music, last;
            for ( int k = 0; k < n; ++k )
            {
                Element box;
                CONTROLTYPEID type = 0;
                if ( FAILED ( choices->GetElement ( k, &box ) ) || !box
                     || FAILED ( box->get_CurrentControlType ( &type ) ) || type != UIA_CheckBoxControlTypeId )
                    continue;
                const auto name = label ( box ).toLower ();
                if ( name == "全部" || name == "all" )
                    first = box;
                else if ( name == "音乐" || name == "音樂" || name == "music" )
                    music = box;
                else if ( name == "播客" || name == "有声书" || name == "有聲書" || name == "podcasts" || name == "audiobooks" )
                    last = box;
            }
            if ( first && music && last )
            {
                homeList = list;
                homeAll = first;
                homeMusic = music;
                homeLast = last;
                return;
            }
        }
    }

    void musicOnly ( SpotifyAnchor& result )
    {
        if ( !homeMusic && ( !filterScan.isValid () || filterScan.elapsed () >= 1200 ) )
            findFilters ( result.bounds );
        if ( !homeMusic )
            return;
        const auto first = boundsOf ( homeAll.Get () ), last = boundsOf ( homeLast.Get () );
        ComPtr<IUIAutomationTogglePattern> toggle;
        ToggleState state{};
        if ( first.isEmpty () || last.isEmpty () || !result.bounds.contains ( first ) || first.right () >= last.left ()
             || qAbs ( first.center ().y () - last.center ().y () ) > 3
             || FAILED ( homeMusic->GetCurrentPatternAs ( UIA_TogglePatternId, IID_PPV_ARGS ( &toggle ) ) ) || !toggle
             || FAILED ( toggle->get_CurrentToggleState ( &state ) ) )
        {
            clearFilters ();
            return;
        }
        if ( state == ToggleState_Off && GetForegroundWindow () == current
             && ( !selection.isValid () || selection.elapsed () > 2000 ) )
        {
            selection.start ();
            toggle->Toggle ();
            return;
        }
        if ( state == ToggleState_On )
        {
            result.allMusic = first;
            result.filters = first.united ( last ).adjusted ( -2, -2, 2, 2 )
                                 .intersected ( boundsOf ( homeList.Get () ) ).intersected ( result.bounds );
        }
    }

    bool findBar ( const QRect& bounds )
    {
        ComPtr<IUIAutomationElementArray> groups;
        int count = 0;
        if ( FAILED ( main->FindAll ( TreeScope_Children, all.Get (), &groups ) ) || !groups
             || FAILED ( groups->get_Length ( &count ) ) )
            return false;
        content = {};
        footer.Reset ();
        seek.Reset ();
        playPause.Reset ();
        QRect bar, panels;
        for ( int i = 0; i < count; ++i )
        {
            Element group;
            if ( FAILED ( groups->GetElement ( i, &group ) ) || !group )
                continue;
            const auto r = boundsOf ( group.Get () );
            if ( r.top () > bounds.top () + 20 && r.height () > bounds.height () * .48
                 && r.left () > bounds.left () && r.right () < bounds.right () && r.bottom () < bounds.bottom () - 30 )
                panels = panels.united ( r );
            if ( r.width () < bounds.width () * .78 || r.width () > bounds.width () + 5 )
                continue;
            if ( r.top () > bounds.top () + bounds.height () * .60 && r.bottom () <= bounds.bottom () + 5
                 && r.height () >= 30 && r.height () > bar.height () )
            {
                bar = r;
                footer = group;
            }
        }
        if ( !footer )
            return false;
        // Cover the content area only. Keep the genuine title/search strip
        // and the entire Spotify transport exposed and interactive.
        const int gap = qMax ( 4, bar.left () - bounds.left () );
        const int header = qRound ( bar.height () * 8. / 9. );
        content = QRect ( bar.left (), bounds.top () + header, bar.width (),
                          bar.top () - gap - bounds.top () - header );
        if ( !panels.isEmpty () && panels.bottom () < bar.top () && qAbs ( panels.width () - bar.width () ) < 6 )
            content = panels;
        ComPtr<IUIAutomationElementArray> controls;
        if ( FAILED ( footer->FindAll ( TreeScope_Descendants, buttons.Get (), &controls ) ) || !controls
             || FAILED ( controls->get_Length ( &count ) ) )
            return false;
        for ( int i = 0; i < count; ++i )
        {
            Element button;
            if ( FAILED ( controls->GetElement ( i, &button ) ) || !button )
                continue;
            const auto box = boundsOf ( button.Get () );
            if ( !bar.contains ( box.center () ) )
                continue;
            if ( qAbs ( box.center ().x () - bar.center ().x () ) < box.width () / 2 )
                playPause = button;
            if ( box.center ().x () <= bar.center ().x () )
                continue;
            const auto name = label ( button );
            if ( name == "歌词" || name == "歌詞" || name.compare ( "Lyrics", Qt::CaseInsensitive ) == 0
                 || name == "显示歌词" || name == "隐藏歌词" || name == "顯示歌詞" || name == "隱藏歌詞" )
            {
                lyrics = button;
                return true;
            }
        }
        return false;
    }

public:
    Reader ()
    {
        if ( FAILED ( CoCreateInstance ( __uuidof ( CUIAutomation8 ), nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS ( &ui ) ) ) )
            return;
        ComPtr<IUIAutomation2> options;
        if ( SUCCEEDED ( ui.As ( &options ) ) )
        {
            options->put_ConnectionTimeout ( 1200 );
            options->put_TransactionTimeout ( 900 );
        }
        VARIANT v{};
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString ( L"main" );
        ui->CreatePropertyCondition ( UIA_AutomationIdPropertyId, v, &mainId );
        VariantClear ( &v );
        v.vt = VT_I4;
        v.lVal = UIA_ButtonControlTypeId;
        ui->CreatePropertyCondition ( UIA_ControlTypePropertyId, v, &buttons );
        v.lVal = UIA_ListControlTypeId;
        ui->CreatePropertyCondition ( UIA_ControlTypePropertyId, v, &listType );
        ui->CreateTrueCondition ( &all );
    }

    SpotifyAnchor read ( HWND window, bool expanded )
    {
        SpotifyAnchor result;
        result.window = reinterpret_cast<quintptr> ( window );
        RECT r{};
        if ( !window || !ui || !mainId || !buttons || !all || !IsWindowVisible ( window ) || IsIconic ( window )
             || !GetWindowRect ( window, &r ) )
            return result;
        result.bounds = QRect ( r.left, r.top, r.right - r.left, r.bottom - r.top );
        if ( current != window )
        {
            clearFilters ();
            filterScan.invalidate ();
            current = window;
            main.Reset ();
            lyrics.Reset ();
        }
        if ( !main && !findMain ( window ) )
            return result;
        musicOnly ( result );
        if ( lastSize != result.bounds || !lyrics )
        {
            lyrics.Reset ();
            lastSize = result.bounds;
            if ( !findBar ( result.bounds ) )
            {
                main.Reset ();
                return result;
            }
        }
        BOOL off = TRUE;
        const auto box = boundsOf ( lyrics.Get () );
        if ( !result.bounds.contains ( box.center () ) || box.width () < 14 || box.height () < 14
             || box.width () > 2 * box.height () || box.center ().y () < result.bounds.top () + result.bounds.height () * .65
             || FAILED ( lyrics->get_CurrentIsOffscreen ( &off ) ) || off )
        {
            lyrics.Reset ();
            return result;
        }
        result.button = box;
        result.content = content;
        if ( expanded )
            result.track = readTrack ();
        return result;
    }
};
} // namespace

quintptr spotifyWindow ()
{
    HWND selected = nullptr;
    EnumWindows (
        [] ( HWND window, LPARAM data ) -> BOOL
        {
            wchar_t name[ 64 ]{};
            if ( !GetClassNameW ( window, name, std::size ( name ) ) || wcscmp ( name, L"Chrome_WidgetWin_1" )
                 || GetWindow ( window, GW_OWNER ) || !spotifyProcess ( window ) )
                return TRUE;
            *reinterpret_cast<HWND*> ( data ) = window;
            return !IsWindowVisible ( window ) || IsIconic ( window );
        },
        reinterpret_cast<LPARAM> ( &selected )
    );
    return reinterpret_cast<quintptr> ( selected );
}

QThread* watchSpotify ( QObject* receiver, const std::atomic_bool& showLyrics, std::function<void ( SpotifyAnchor )> changed )
{
    // UIA must not block the Qt GUI thread. All COM pointers stay on this MTA.
    return QThread::create ( [ receiver, &showLyrics, changed = std::move ( changed ) ]
    {
        const HRESULT hr = CoInitializeEx ( nullptr, COINIT_MULTITHREADED );
        if ( FAILED ( hr ) )
            return;
        {
            Reader reader;
            HWND host = nullptr;
            int checks = 0;
            while ( !QThread::currentThread ()->isInterruptionRequested () )
            {
                if ( !IsWindow ( host ) || ++checks >= 16 )
                {
                    host = reinterpret_cast<HWND> ( spotifyWindow () );
                    checks = 0;
                }
                const auto anchor = reader.read ( host, showLyrics.load () );
                QMetaObject::invokeMethod ( receiver, [ changed, anchor ] { changed ( anchor ); }, Qt::QueuedConnection );
                POINT cursor{};
                GetCursorPos ( &cursor );
                const bool hovering = !anchor.button.isEmpty () && anchor.button.adjusted ( -8, -8, 8, 8 ).contains ( cursor.x, cursor.y );
                QThread::msleep ( anchor.button.isEmpty () ? 600 : hovering ? 90 : anchor.track.playing ? 150 : 300 );
            }
        }
        CoUninitialize ();
    } );
}
} // namespace Lyrics
