// clang-format off
#include "mediabackend.h"
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <asyncinfo.h>
#include <shcore.h>
#include <wrl/client.h>
#include <QBuffer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QImageReader>
#include <algorithm>
// clang-format on

namespace media
{
// COM implementations live in OS DLLs. Using internal linkage here lets
// the optimizer incorrectly conclude no implementation can exist.
namespace transport
{
// Minimal WinRT ABI projection for MinGW, whose headers do not yet include
// Windows.Media.Control. The order here follows the Windows SDK contracts.
// All interfaces stay on a single MTA worker. No global media hotkeys.
using Microsoft::WRL::ComPtr;
template <typename T>
struct Async : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE setDone ( IUnknown* ) = 0;
    virtual HRESULT STDMETHODCALLTYPE done ( IUnknown** )   = 0;
    virtual HRESULT STDMETHODCALLTYPE results ( T* )        = 0;
};
using FlagOp = Async<boolean>;
struct Number : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE value ( double* ) = 0;
};
struct StreamRef : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE open ( Async<IInspectable*>** ) = 0;
};
struct Properties : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE title ( HSTRING* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE subtitle ( HSTRING* )     = 0;
    virtual HRESULT STDMETHODCALLTYPE albumArtist ( HSTRING* )  = 0;
    virtual HRESULT STDMETHODCALLTYPE artist ( HSTRING* )       = 0;
    virtual HRESULT STDMETHODCALLTYPE album ( HSTRING* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE trackNumber ( INT32* )    = 0;
    virtual HRESULT STDMETHODCALLTYPE genres ( IInspectable** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE trackCount ( INT32* )     = 0;
    virtual HRESULT STDMETHODCALLTYPE type ( IInspectable** )   = 0;
    virtual HRESULT STDMETHODCALLTYPE thumbnail ( StreamRef** ) = 0;
};
struct Controls : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE play ( boolean* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE pause ( boolean* )       = 0;
    virtual HRESULT STDMETHODCALLTYPE stop ( boolean* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE record ( boolean* )      = 0;
    virtual HRESULT STDMETHODCALLTYPE fastForward ( boolean* ) = 0;
    virtual HRESULT STDMETHODCALLTYPE rewind ( boolean* )      = 0;
    virtual HRESULT STDMETHODCALLTYPE next ( boolean* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE prev ( boolean* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE channelUp ( boolean* )   = 0;
    virtual HRESULT STDMETHODCALLTYPE channelDown ( boolean* ) = 0;
    virtual HRESULT STDMETHODCALLTYPE toggle ( boolean* )      = 0;
    virtual HRESULT STDMETHODCALLTYPE shuffle ( boolean* )     = 0;
    virtual HRESULT STDMETHODCALLTYPE repeat ( boolean* )      = 0;
    virtual HRESULT STDMETHODCALLTYPE rate ( boolean* )        = 0;
    virtual HRESULT STDMETHODCALLTYPE seek ( boolean* )        = 0;
};
struct Playback : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE controls ( Controls** )   = 0;
    virtual HRESULT STDMETHODCALLTYPE status ( INT32* )         = 0;
    virtual HRESULT STDMETHODCALLTYPE type ( IInspectable** )   = 0;
    virtual HRESULT STDMETHODCALLTYPE repeat ( IInspectable** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE rate ( Number** )         = 0;
};
struct Timeline : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE start ( INT64* )    = 0;
    virtual HRESULT STDMETHODCALLTYPE end ( INT64* )      = 0;
    virtual HRESULT STDMETHODCALLTYPE minSeek ( INT64* )  = 0;
    virtual HRESULT STDMETHODCALLTYPE maxSeek ( INT64* )  = 0;
    virtual HRESULT STDMETHODCALLTYPE position ( INT64* ) = 0;
    virtual HRESULT STDMETHODCALLTYPE updated ( INT64* )  = 0;
};
struct Session : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE source ( HSTRING* )              = 0;
    virtual HRESULT STDMETHODCALLTYPE details ( Async<Properties*>** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE timeline ( Timeline** )          = 0;
    virtual HRESULT STDMETHODCALLTYPE playback ( Playback** )          = 0;
    virtual HRESULT STDMETHODCALLTYPE play ( FlagOp** )                = 0;
    virtual HRESULT STDMETHODCALLTYPE pause ( FlagOp** )               = 0;
    virtual HRESULT STDMETHODCALLTYPE stop ( FlagOp** )                = 0;
    virtual HRESULT STDMETHODCALLTYPE record ( FlagOp** )              = 0;
    virtual HRESULT STDMETHODCALLTYPE fastForward ( FlagOp** )         = 0;
    virtual HRESULT STDMETHODCALLTYPE rewind ( FlagOp** )              = 0;
    virtual HRESULT STDMETHODCALLTYPE next ( FlagOp** )                = 0;
    virtual HRESULT STDMETHODCALLTYPE prev ( FlagOp** )                = 0;
    virtual HRESULT STDMETHODCALLTYPE channelUp ( FlagOp** )           = 0;
    virtual HRESULT STDMETHODCALLTYPE channelDown ( FlagOp** )         = 0;
    virtual HRESULT STDMETHODCALLTYPE toggle ( FlagOp** )              = 0;
    virtual HRESULT STDMETHODCALLTYPE setRepeat ( int, FlagOp** )      = 0;
    virtual HRESULT STDMETHODCALLTYPE setRate ( double, FlagOp** )     = 0;
    virtual HRESULT STDMETHODCALLTYPE setShuffle ( boolean, FlagOp** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE seek ( INT64, FlagOp** )         = 0;
};
struct Sessions : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE at ( UINT32, Session** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE count ( UINT32* )        = 0;
};
struct Manager : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE current ( Session** ) = 0;
    virtual HRESULT STDMETHODCALLTYPE all ( Sessions** )    = 0;
};
struct Factory : IInspectable
{
    virtual HRESULT STDMETHODCALLTYPE request ( Async<Manager*>** ) = 0;
};

template <typename T>
bool receive ( const ComPtr<Async<T>>& operation, T* out )
{
    if ( !operation )
        return false;
    ComPtr<IAsyncInfo> info;
    if ( FAILED ( operation.As ( &info ) ) )
        return false;
    QElapsedTimer timer;
    timer.start ();
    AsyncStatus status{};
    for ( ;; )
    {
        if ( FAILED ( info->get_Status ( &status ) ) )
            return false;
        if ( status != AsyncStatus::Started )
            break;
        if ( timer.elapsed () > 1300 )
        {
            info->Cancel ();
            return false;
        }
        Sleep ( 4 );
    }
    return status == AsyncStatus::Completed && SUCCEEDED ( operation->results ( out ) );
}
template <class Owner>
QString str ( Owner* instance, HRESULT ( STDMETHODCALLTYPE Owner::*getter ) ( HSTRING* ) )
{
    HSTRING h{};
    if ( FAILED ( ( instance->*getter ) ( &h ) ) || !h )
        return {};
    UINT32     size  = 0;
    auto       data  = WindowsGetStringRawBuffer ( h, &size );
    const auto value = QString::fromWCharArray ( data, size );
    WindowsDeleteString ( h );
    return value;
}
QImage readCover ( Properties* p )
{
    ComPtr<StreamRef>            photo;
    ComPtr<Async<IInspectable*>> read;
    ComPtr<IInspectable>         input;
    ComPtr<IStream>              stream;
    if ( FAILED ( p->thumbnail ( &photo ) ) || !photo || FAILED ( photo->open ( &read ) )
         || !receive ( read, input.GetAddressOf () ) || !input
         || FAILED ( CreateStreamOverRandomAccessStream (
             input.Get (),
             IID_IStream,
             reinterpret_cast<void**> ( stream.GetAddressOf () )
         ) )
         || !stream )
        return {};
    STATSTG stat{};
    if ( FAILED ( stream->Stat ( &stat, STATFLAG_NONAME ) ) || !stat.cbSize.QuadPart
         || stat.cbSize.QuadPart > 12U * 1024 * 1024 )
        return {};
    QByteArray bytes ( int ( stat.cbSize.QuadPart ), Qt::Uninitialized );
    ULONG      got = 0;
    if ( FAILED ( stream->Read ( bytes.data (), ULONG ( bytes.size () ), &got ) ) || got != ULONG ( bytes.size () ) )
        return {};
    QBuffer data ( &bytes );
    data.open ( QIODevice::ReadOnly );
    QImageReader reader ( &data );
    reader.setAutoTransform ( true );
    auto size = reader.size ();
    if ( !size.isValid () || size.width () > 12000 || size.height () > 12000 )
        return {};
    if ( size.width () > 1080 || size.height () > 1080 )
        reader.setScaledSize ( size.scaled ( 1080, 1080, Qt::KeepAspectRatio ) );
    return reader.read ();
}
struct Apartment
{
    HRESULT hr = RoInitialize ( RO_INIT_MULTITHREADED );
    ~Apartment ()
    {
        if ( SUCCEEDED ( hr ) )
            RoUninitialize ();
    }
};
class Windows final : public Backend
{
    Apartment       apartment;
    ComPtr<Manager> manager;
    ComPtr<Session> active;
    QElapsedTimer   metadata;
    MediaTrack      data;
    QString         app;
    bool            toggleSupported = false;
    bool            connect ()
    {
        constexpr IID     iid{ 0x2050c4ee, 0x11a0, 0x57de, { 0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45 } };
        constexpr wchar_t type[] = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
        HSTRING           name{};
        if ( FAILED ( apartment.hr )
             || FAILED ( WindowsCreateString ( type, UINT32 ( std::size ( type ) - 1 ), &name ) ) )
            return false;
        ComPtr<Factory> factory;
        const auto result = RoGetActivationFactory ( name, iid, reinterpret_cast<void**> ( factory.GetAddressOf () ) );
        WindowsDeleteString ( name );
        ComPtr<Async<Manager*>> request;
        return SUCCEEDED ( result ) && factory && SUCCEEDED ( factory->request ( &request ) )
            && receive ( request, manager.ReleaseAndGetAddressOf () ) && manager;
    }
    void refresh ()
    {
        ComPtr<Async<Properties*>> query;
        ComPtr<Properties>         properties;
        if ( FAILED ( active->details ( &query ) ) || !receive ( query, properties.GetAddressOf () ) || !properties )
            return;
        const auto title  = str ( properties.Get (), &Properties::title );
        auto       artist = str ( properties.Get (), &Properties::artist );
        if ( artist.isEmpty () )
            artist = str ( properties.Get (), &Properties::albumArtist );
        const auto album = str ( properties.Get (), &Properties::album );
        if ( data.title != title || data.artist != artist || data.album != album
             || ( !metadata.isValid () && data.cover.isNull () ) )
            data.cover = readCover ( properties.Get () );
        data.title  = title;
        data.artist = artist;
        data.album  = album;
        metadata.start ();
    }

public:
    MediaTrack sample ( QString& error ) override
    {
        if ( !manager && !connect () )
        {
            error = QStringLiteral ( "无法访问 Windows 媒体会话" );
            return {};
        }
        ComPtr<Session> now;
        if ( FAILED ( manager->current ( &now ) ) )
            manager.Reset ();
        auto isSpotify = [] ( const ComPtr<Session>& session )
        {
            return session && str ( session.Get (), &Session::source ).contains ( "Spotify", Qt::CaseInsensitive );
        };
        if ( manager && !isSpotify ( now ) )
        {
            now.Reset ();
            ComPtr<Sessions> sessions;
            UINT32           size = 0;
            if ( SUCCEEDED ( manager->all ( &sessions ) ) && sessions && SUCCEEDED ( sessions->count ( &size ) ) )
            {
                for ( UINT32 i = 0; i < size; ++i )
                {
                    ComPtr<Session> candidate;
                    if ( FAILED ( sessions->at ( i, &candidate ) ) || !isSpotify ( candidate ) )
                        continue;
                    now                     = candidate;
                    INT32            status = 0;
                    ComPtr<Playback> info;
                    if ( SUCCEEDED ( candidate->playback ( &info ) ) && info && SUCCEEDED ( info->status ( &status ) )
                         && status == 4 )
                        break;
                }
            }
        }
        ComPtr<Playback> playback;
        if ( !now || FAILED ( now->playback ( &playback ) ) || !playback )
        {
            active.Reset ();
            app.clear ();
            data = {};
            metadata.invalidate ();
            return {};
        }
        active        = now;
        const auto id = str ( active.Get (), &Session::source );
        if ( id != app )
        {
            app         = id;
            data        = {};
            data.source = id.section ( '!', 0, 0 ).section ( '_', 0, 0 ).section ( '\\', -1 );
            if ( data.source.isEmpty () )
                data.source = QStringLiteral ( "Windows" );
            metadata.invalidate ();
        }
        INT32 state{};
        playback->status ( &state );
        data.available = state != 0;
        data.playing   = ( state == 4 );
        ComPtr<Controls> controls;
        boolean          seek = 0, toggle = 0, play = 0, pause = 0, next = 0, prev = 0;
        if ( SUCCEEDED ( playback->controls ( &controls ) ) && controls )
        {
            controls->seek ( &seek );
            controls->toggle ( &toggle );
            controls->play ( &play );
            controls->pause ( &pause );
            controls->next ( &next );
            controls->prev ( &prev );
        }
        data.canSeek     = seek;
        toggleSupported  = toggle;
        data.canToggle   = toggle || ( data.playing ? pause : play );
        data.canNext     = next;
        data.canPrevious = prev;
        ComPtr<Timeline> line;
        INT64            pos = 0, end = 0, timestamp = 0;
        if ( SUCCEEDED ( active->timeline ( &line ) ) && line )
        {
            line->position ( &pos );
            line->end ( &end );
            line->updated ( &timestamp );
        }
        double         rate = 1;
        ComPtr<Number> speed;
        if ( SUCCEEDED ( playback->rate ( &speed ) ) && speed )
            speed->value ( &rate );
        auto       age    = timestamp ? QDateTime::currentMSecsSinceEpoch () + 11644473600000LL - timestamp / 10000 : 0;
        const auto oldPos = data.position;
        const auto oldDuration = data.duration;
        data.duration          = std::max<qint64> ( 0, end / 10000 );
        data.position          = astra_media_clock ( pos / 10000, data.duration, age, rate, data.playing );
        if ( !metadata.isValid () || metadata.elapsed () >= 850 || oldDuration != data.duration
             || data.position + 1500 < oldPos )
            refresh ();
        return data;
    }
    bool send ( Request cmd ) override
    {
        if ( !active || !data.available )
            return false;
        ComPtr<FlagOp> request;
        HRESULT        hr = E_NOTIMPL;
        switch ( cmd.action )
        {
        case Action::Seek:
            if ( data.canSeek )
                hr = active->seek (
                    std::clamp<qint64> ( cmd.position, 0, data.duration ? data.duration : 86400000 ) * 10000,
                    &request
                );
            break;
        case Action::Previous:
            if ( data.canPrevious )
                hr = active->prev ( &request );
            break;
        case Action::Next:
            if ( data.canNext )
                hr = active->next ( &request );
            break;
        case Action::Toggle:
            if ( toggleSupported )
                hr = active->toggle ( &request );
            else if ( data.canToggle )
                hr = data.playing ? active->pause ( &request ) : active->play ( &request );
            break;
        }
        boolean ok = 0;
        return SUCCEEDED ( hr ) && receive ( request, &ok ) && ok;
    }
};
} // namespace transport
std::unique_ptr<Backend> makeBackend ()
{
    return std::make_unique<transport::Windows> ();
}
} // namespace media
