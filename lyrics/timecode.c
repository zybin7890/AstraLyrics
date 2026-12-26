#include "timecode.h"

static int digits ( const char* s, size_t size, size_t* cursor, int limit )
{
    size_t first = *cursor;
    int    n     = 0;
    while ( *cursor < size && s[ *cursor ] >= '0' && s[ *cursor ] <= '9' )
    {
        if ( *cursor - first == (size_t) limit )
            return -1;
        n = n * 10 + ( s[ ( *cursor )++ ] - '0' );
    }
    return first == *cursor ? -1 : n;
}

int64_t lyric_time_ms ( const char* s, size_t size )
{
    size_t pos = 0;
    int    m   = digits ( s, size, &pos, 6 );
    if ( m < 0 || pos >= size || s[ pos++ ] != ':' )
        return -1;
    int sec = digits ( s, size, &pos, 2 );
    if ( sec < 0 || sec > 59 )
        return -1;
    if ( pos < size && s[ pos ] == ':' )
    {
        ++pos;
        int third = digits ( s, size, &pos, 3 );
        if ( third < 0 || third > 59 )
            return -1;
        m   = m * 60 + sec;
        sec = third;
    }
    int frac = 0;
    if ( pos < size && ( s[ pos ] == '.' || s[ pos ] == ',' ) )
    {
        size_t first = ++pos;
        int    f     = digits ( s, size, &pos, 9 );
        if ( f < 0 )
            return -1;
        size_t count = pos - first;
        while ( count > 3 )
        {
            f /= 10;
            --count;
        }
        frac = f * ( count == 1 ? 100 : count == 2 ? 10 : 1 );
    }
    return pos == size ? ( m * INT64_C ( 60 ) + sec ) * 1000 + frac : -1;
}

double lyric_fraction ( int64_t pos, int64_t start, int64_t end )
{
    if ( pos < start )
        return 0.0;
    if ( pos >= end || start >= end )
        return 1.0;
    return (double) ( pos - start ) / (double) ( end - start );
}

double lyric_ease ( double u )
{
    if ( u <= 0.0 )
        return 0.0;
    if ( u >= 1.0 )
        return 1.0;
    double inv = 1.0 - u;
    return 1.0 - inv * inv * inv * inv;
}
