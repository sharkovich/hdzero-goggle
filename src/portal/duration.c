#include "duration.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) << 32 | rd32(p + 4); }

static bool read_at(int fd, void *buf, size_t len, uint64_t off) {
    size_t got = 0;
    while (got < len) {
        ssize_t n = pread(fd, (uint8_t *)buf + got, len - got, (off_t)(off + got));
        if (n <= 0) return false;
        got += (size_t)n;
    }
    return true;
}

static bool file_size(int fd, uint64_t *size) {
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 0) return false;
    *size = (uint64_t)st.st_size;
    return true;
}

/* Anything longer than this is a parse error, not a clip. */
#define DUR_MAX_MS (100L * 3600 * 1000)

/* ---- MP4 ---------------------------------------------------------------- */

#define MP4_MAX_BOXES 256

/* Finds a box of the given type among the boxes in [off, end). */
static bool mp4_find(int fd, uint64_t off, uint64_t end, const char *type, uint64_t *body,
                     uint64_t *body_end) {
    for (int i = 0; i < MP4_MAX_BOXES && off + 8 <= end; i++) {
        uint8_t h[16];
        if (!read_at(fd, h, 8, off)) return false;
        uint64_t size = rd32(h), hdr = 8;
        if (size == 1) {
            if (off + 16 > end || !read_at(fd, h + 8, 8, off + 8)) return false;
            size = rd64(h + 8);
            hdr = 16;
        } else if (size == 0) {
            size = end - off; /* runs to the end */
        }
        if (size < hdr || size > end - off) return false;
        if (h[4] == (uint8_t)type[0] && h[5] == (uint8_t)type[1] && h[6] == (uint8_t)type[2] &&
            h[7] == (uint8_t)type[3]) {
            *body = off + hdr;
            *body_end = off + size;
            return true;
        }
        off += size;
    }
    return false;
}

long dur_mp4_ms(int fd) {
    uint64_t fsize, moov, moov_end, mvhd, mvhd_end;
    if (!file_size(fd, &fsize)) return -1;
    if (!mp4_find(fd, 0, fsize, "moov", &moov, &moov_end)) return -1;
    if (!mp4_find(fd, moov, moov_end, "mvhd", &mvhd, &mvhd_end)) return -1;
    uint8_t b[32];
    uint32_t scale;
    uint64_t dur;
    if (mvhd_end - mvhd < 20 || !read_at(fd, b, 4, mvhd)) return -1;
    if (b[0] == 1) {
        if (mvhd_end - mvhd < 32 || !read_at(fd, b, 32, mvhd)) return -1;
        scale = rd32(b + 20);
        dur = rd64(b + 24);
    } else {
        if (!read_at(fd, b, 20, mvhd)) return -1;
        scale = rd32(b + 12);
        dur = rd32(b + 16);
    }
    if (scale == 0 || dur == 0 || dur == UINT64_MAX || dur == UINT32_MAX) return -1;
    uint64_t ms = dur / scale * 1000 + dur % scale * 1000 / scale;
    return ms > (uint64_t)DUR_MAX_MS ? -1 : (long)ms;
}

/* ---- MPEG-TS ------------------------------------------------------------ */

#define TS_PKT      188
#define TS_CHUNK    (128 * 1024)
#define TS_HEAD_MAX (256 * 1024)
#define TS_TAIL_MAX (4 * 1024 * 1024)
#define PTS_MASK    ((1ULL << 33) - 1)

/* PTS of a video PES starting in this packet, or -1. */
static long long ts_pkt_pts(const uint8_t *p) {
    if (p[0] != 0x47 || !(p[1] & 0x40)) return -1; /* no payload unit start */
    int afc = (p[3] >> 4) & 3;
    if (!(afc & 1)) return -1; /* no payload */
    size_t pl = 4;
    if (afc & 2) pl += 1 + (size_t)p[4];
    if (pl + 14 > TS_PKT) return -1;
    const uint8_t *h = p + pl;
    if (h[0] != 0 || h[1] != 0 || h[2] != 1 || (h[3] & 0xF0) != 0xE0) return -1;
    if (!(h[7] & 0x80)) return -1; /* no PTS */
    const uint8_t *t = h + 9;
    return (long long)(((uint64_t)(t[0] & 0x0E) << 29) | ((uint64_t)t[1] << 22) |
                       ((uint64_t)(t[2] & 0xFE) << 14) | ((uint64_t)t[3] << 7) | (t[4] >> 1));
}

/* First (or last) video PTS among the packets in buf, or -1. A position counts
 * as in sync when two packet starts in a row carry 0x47, or when it is the last
 * whole packet after a synced one (a power cut can leave a partial packet). */
static long long ts_scan(const uint8_t *buf, size_t len, bool last) {
    long long found = -1;
    size_t off = 0;
    bool synced = false;
    while (off + TS_PKT <= len) {
        if (!synced) {
            if (buf[off] == 0x47 && (off + 2 * TS_PKT > len || buf[off + TS_PKT] == 0x47)) {
                synced = true;
            } else {
                off++;
                continue;
            }
        }
        if (buf[off] != 0x47) {
            synced = false;
            off++;
            continue;
        }
        long long pts = ts_pkt_pts(buf + off);
        if (pts >= 0) {
            found = pts;
            if (!last) break;
        }
        off += TS_PKT;
    }
    return found;
}

long dur_ts_ms(int fd) {
    uint64_t fsize;
    if (!file_size(fd, &fsize) || fsize < TS_PKT) return -1;
    size_t cap = TS_CHUNK + TS_PKT;
    uint8_t *buf = malloc(cap);
    if (!buf) return -1;
    long long first = -1, lastp = -1;

    for (uint64_t off = 0; off < fsize && off < TS_HEAD_MAX && first < 0; off += TS_CHUNK) {
        size_t n = (size_t)(fsize - off < cap ? fsize - off : cap); /* overlap one packet */
        if (!read_at(fd, buf, n, off)) break;
        first = ts_scan(buf, n, false);
    }
    /* Tail, backwards; chunks overlap by one packet so none is split unseen. */
    for (uint64_t end = fsize, scanned = 0; first >= 0 && end > 0 && scanned < TS_TAIL_MAX && lastp < 0;
         scanned += TS_CHUNK) {
        uint64_t start = end > TS_CHUNK ? end - TS_CHUNK : 0;
        uint64_t stop = end + TS_PKT < fsize ? end + TS_PKT : fsize;
        size_t n = (size_t)(stop - start);
        if (!read_at(fd, buf, n, start)) break;
        lastp = ts_scan(buf, n, true);
        end = start;
    }
    free(buf);
    if (first < 0 || lastp < 0) return -1;
    uint64_t ticks = ((uint64_t)lastp - (uint64_t)first) & PTS_MASK; /* 90 kHz, wraps at 2^33 */
    long ms = (long)(ticks / 90);
    return ms > DUR_MAX_MS ? -1 : ms;
}
