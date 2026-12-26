#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif

    /* Parses m:ss, h:mm:ss, and fractional seconds with . or , . Invalid input returns -1. */
    int64_t lyric_time_ms ( const char* text, size_t size );
    double  lyric_fraction ( int64_t position, int64_t start, int64_t end );
    double  lyric_ease ( double unit );

#ifdef __cplusplus
}
#endif
