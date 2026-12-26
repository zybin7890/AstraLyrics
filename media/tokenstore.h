#pragma once
#include <QByteArray>
namespace tokenstore
{
// Only the refresh token is persisted, via the current user's OS vault.
QByteArray read ();
bool       save ( QByteArray value );
} // namespace tokenstore
