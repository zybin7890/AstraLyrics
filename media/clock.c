#include <math.h>
#include <stdint.h>

// MPRIS and Windows report the time of the last position update. Interpolate
// only while playing. Long-lived sessions can legitimately go minutes between updates.
int64_t astra_media_clock ( int64_t reported, int64_t length, int64_t age, double rate, int running )
{
    if ( reported < 0 )
        reported = 0;
    if ( length < 0 )
        length = 0;
    const int64_t limit = length ? length : INT64_MAX;
    if ( reported >= limit )
        return limit;
    if ( !running || age <= 0 || age > 86400000 || !isfinite ( rate ) || rate < 0.0 || rate > 32.0 )
        return reported;
    const int64_t add = (int64_t) ( age * rate + 0.5 );
    return add >= limit - reported ? limit : reported + add;
}
