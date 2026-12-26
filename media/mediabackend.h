#pragma once
#include "mediafollow.h"

#include <cstdint>

extern "C" int64_t astra_media_clock ( int64_t reported, int64_t length, int64_t age, double rate, int running );

namespace media
{
enum class Action
{
    Toggle,
    Previous,
    Next,
    Seek
};
struct Request
{
    Action action;
    qint64 position;
};

class Backend
{
public:
    virtual ~Backend ()                          = default;
    virtual MediaTrack sample ( QString& error ) = 0;
    virtual bool       send ( Request command )  = 0;
};
std::unique_ptr<Backend> makeBackend ();
} // namespace media
