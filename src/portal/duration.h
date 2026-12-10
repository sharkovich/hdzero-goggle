#ifndef PORTAL_DURATION_H
#define PORTAL_DURATION_H

/* Clip length read from the file itself, cheaply enough for a gallery listing.
 * Both return milliseconds, or -1 when the length cannot be determined
 * (truncated by a power cut, still being written, not that format). */

#ifdef __cplusplus
extern "C" {
#endif

/* MP4 with a moov box: walks the top-level boxes and reads moov/mvhd.
 * Fragmented files (empty_moov, duration 0) return -1. */
long dur_mp4_ms(int fd);

/* MPEG-TS: last minus first video PES PTS (stream ids 0xE0-0xEF), reading
 * the head and then the tail backwards in chunks, up to a fixed cap. */
long dur_ts_ms(int fd);

#ifdef __cplusplus
}
#endif

#endif
