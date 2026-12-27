#include "tokenstore.h"

#ifdef Q_OS_WIN
#include "appstorage.h"

// clang-format off
#include <windows.h>
#include <wincred.h>
// clang-format on
namespace tokenstore
{
static constexpr wchar_t Key[] = L"AstraLyrics/Spotify:refresh";
QByteArray               read ()
{
    if ( AppStorage::portable () )
        return {};
    PCREDENTIALW c = nullptr;
    if ( !CredReadW ( Key, CRED_TYPE_GENERIC, 0, &c ) )
        return {};
    QByteArray value ( reinterpret_cast<const char*> ( c->CredentialBlob ), c->CredentialBlobSize );
    CredFree ( c );
    return value;
}
bool save ( QByteArray value )
{
    // Disconnecting a portable session must never delete the installed account.
    if ( AppStorage::portable () )
        return value.isEmpty ();
    if ( value.isEmpty () )
        return CredDeleteW ( Key, CRED_TYPE_GENERIC, 0 ) || GetLastError () == ERROR_NOT_FOUND;
    if ( value.size () > CRED_MAX_CREDENTIAL_BLOB_SIZE )
        return false;
    wchar_t     name[] = L"Spotify";
    CREDENTIALW c{};
    c.Type               = CRED_TYPE_GENERIC;
    c.TargetName         = const_cast<wchar_t*> ( Key );
    c.UserName           = name;
    c.Persist            = CRED_PERSIST_LOCAL_MACHINE;
    c.CredentialBlobSize = DWORD ( value.size () );
    c.CredentialBlob     = reinterpret_cast<LPBYTE> ( value.data () );
    const bool ok        = CredWriteW ( &c, 0 );
    SecureZeroMemory ( value.data (), c.CredentialBlobSize );
    return ok;
}
} // namespace tokenstore
#else
#ifdef ASTRA_LIBSECRET
#pragma push_macro( "signals" )
#undef signals
#include <libsecret/secret.h>
#pragma pop_macro( "signals" )
namespace tokenstore
{
static const SecretSchema* schema ()
{
    static const SecretSchema s = []
    {
        SecretSchema o{};
        o.name            = "io.astrasuite.lyrics.spotify";
        o.attributes[ 0 ] = { "account", SECRET_SCHEMA_ATTRIBUTE_STRING };
        return o;
    }();
    return &s;
}
QByteArray read ()
{
    auto* p = secret_password_lookup_sync ( schema (), nullptr, nullptr, "account", "local", nullptr );
    if ( !p )
        return {};
    const QByteArray value ( p );
    secret_password_free ( p );
    return value;
}
bool save ( QByteArray value )
{
    if ( value.isEmpty () )
        return secret_password_clear_sync ( schema (), nullptr, nullptr, "account", "local", nullptr );
    return secret_password_store_sync (
        schema (),
        SECRET_COLLECTION_DEFAULT,
        "Astra Lyrics · Spotify",
        value.constData (),
        nullptr,
        nullptr,
        "account",
        "local",
        nullptr
    );
}
} // namespace tokenstore
#else
namespace tokenstore
{
QByteArray read ()
{
    return {};
}
bool save ( QByteArray value )
{
    return value.isEmpty ();
}
} // namespace tokenstore
#endif
#endif
