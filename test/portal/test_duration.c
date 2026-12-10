#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "duration.h"

#define CHECK(c) \
    do { \
        if (!(c)) { \
            fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c); \
            exit(1); \
        } \
    } while (0)

/* ---- byte buffer -> anonymous file ------------------------------------- */

typedef struct {
    uint8_t *p;
    size_t len, cap;
} buf_t;

static void put(buf_t *b, const void *d, size_t n) {
    if (b->len + n > b->cap) {
        b->cap = (b->len + n) * 2 + 64;
        b->p = realloc(b->p, b->cap);
        CHECK(b->p);
    }
    memcpy(b->p + b->len, d, n);
    b->len += n;
}
static void u8(buf_t *b, uint8_t v) { put(b, &v, 1); }
static void be32(buf_t *b, uint32_t v) {
    uint8_t x[4] = {v >> 24, v >> 16, v >> 8, v};
    put(b, x, 4);
}
static void be64(buf_t *b, uint64_t v) {
    be32(b, (uint32_t)(v >> 32));
    be32(b, (uint32_t)v);
}
static void fill(buf_t *b, uint8_t v, size_t n) {
    while (n--) u8(b, v);
}

static int to_fd(const buf_t *b) {
    char path[] = "/tmp/durXXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    unlink(path);
    CHECK(write(fd, b->p, b->len) == (ssize_t)b->len);
    return fd;
}

/* ---- MP4 ---------------------------------------------------------------- */

static void box_hdr(buf_t *b, uint32_t size, const char *type) {
    be32(b, size);
    put(b, type, 4);
}

static void mvhd_v0(buf_t *b, uint32_t timescale, uint32_t duration) {
    box_hdr(b, 8 + 100, "mvhd");
    be32(b, 0); /* version 0, flags */
    be32(b, 0); /* creation */
    be32(b, 0); /* modification */
    be32(b, timescale);
    be32(b, duration);
    fill(b, 0, 100 - 20);
}

static void mvhd_v1(buf_t *b, uint32_t timescale, uint64_t duration) {
    box_hdr(b, 8 + 112, "mvhd");
    be32(b, 0x01000000); /* version 1 */
    be64(b, 0);
    be64(b, 0);
    be32(b, timescale);
    be64(b, duration);
    fill(b, 0, 112 - 32);
}

static void test_mp4_moov_at_end(void) {
    buf_t b = {0};
    box_hdr(&b, 16, "ftyp");
    fill(&b, 0, 8);
    box_hdr(&b, 8 + 5000, "mdat");
    fill(&b, 0xAA, 5000);
    box_hdr(&b, 8 + 108, "moov");
    mvhd_v0(&b, 1000, 83500); /* 83.5 s */
    int fd = to_fd(&b);
    CHECK(dur_mp4_ms(fd) == 83500);
    close(fd);
    free(b.p);
}

static void test_mp4_largesize_mdat_and_v1(void) {
    buf_t b = {0};
    box_hdr(&b, 16, "ftyp");
    fill(&b, 0, 8);
    box_hdr(&b, 1, "mdat"); /* 64-bit size follows */
    be64(&b, 16 + 300);
    fill(&b, 0, 300);
    box_hdr(&b, 8 + 120, "moov");
    mvhd_v1(&b, 90000, 90000ULL * 61); /* 61 s */
    int fd = to_fd(&b);
    CHECK(dur_mp4_ms(fd) == 61000);
    close(fd);
    free(b.p);
}

static void test_mp4_no_moov(void) { /* power cut: mdat runs to EOF */
    buf_t b = {0};
    box_hdr(&b, 16, "ftyp");
    fill(&b, 0, 8);
    box_hdr(&b, 0, "mdat");
    fill(&b, 0, 1000);
    int fd = to_fd(&b);
    CHECK(dur_mp4_ms(fd) < 0);
    close(fd);
    free(b.p);
}

static void test_mp4_fragmented_zero(void) { /* empty_moov: duration 0 is unknown */
    buf_t b = {0};
    box_hdr(&b, 16, "ftyp");
    fill(&b, 0, 8);
    box_hdr(&b, 8 + 108, "moov");
    mvhd_v0(&b, 1000, 0);
    int fd = to_fd(&b);
    CHECK(dur_mp4_ms(fd) < 0);
    close(fd);
    free(b.p);
}

static void test_mp4_garbage(void) {
    buf_t b = {0};
    fill(&b, 0x47, 4000);
    int fd = to_fd(&b);
    CHECK(dur_mp4_ms(fd) < 0);
    close(fd);
    free(b.p);
}

/* ---- MPEG-TS ------------------------------------------------------------ */

#define VPID 0x100
#define APID 0x101

/* One 188-byte packet; pts >= 0 starts a PES with that PTS. */
static void ts_pkt(buf_t *b, int pid, int stream_id, long long pts) {
    uint8_t p[188];
    memset(p, 0xFF, sizeof p);
    p[0] = 0x47;
    p[1] = (uint8_t)(((pts >= 0) ? 0x40 : 0) | ((pid >> 8) & 0x1F));
    p[2] = (uint8_t)pid;
    p[3] = 0x10; /* payload only */
    if (pts >= 0) {
        uint8_t *h = p + 4;
        h[0] = 0; h[1] = 0; h[2] = 1; h[3] = (uint8_t)stream_id;
        h[4] = 0; h[5] = 0;     /* PES length (0 = unbounded video) */
        h[6] = 0x80; h[7] = 0x80; /* PTS only */
        h[8] = 5;
        uint64_t v = (uint64_t)pts;
        h[9] = (uint8_t)(0x21 | ((v >> 29) & 0x0E));
        h[10] = (uint8_t)(v >> 22);
        h[11] = (uint8_t)(0x01 | ((v >> 14) & 0xFE));
        h[12] = (uint8_t)(v >> 7);
        h[13] = (uint8_t)(0x01 | ((v << 1) & 0xFE));
    }
    put(b, p, sizeof p);
}

/* frames video PES 1/30 s apart from pts0, each followed by filler packets. */
static void ts_clip(buf_t *b, long long pts0, int frames, int filler) {
    for (int f = 0; f < frames; f++) {
        ts_pkt(b, VPID, 0xE0, (pts0 + f * 3000LL) & ((1LL << 33) - 1));
        if (f % 2 == 0) ts_pkt(b, APID, 0xC0, 999999999); /* audio must be ignored */
        for (int i = 0; i < filler; i++) ts_pkt(b, VPID, 0xE0, -1);
    }
}

static void test_ts_basic(void) {
    buf_t b = {0};
    ts_clip(&b, 126000, 301, 3); /* 300 intervals = 10 s */
    int fd = to_fd(&b);
    CHECK(dur_ts_ms(fd) == 10000);
    close(fd);
    free(b.p);
}

static void test_ts_big_frames_and_truncated_tail(void) {
    buf_t b = {0};
    /* ~140 KB between frame starts: the tail scan must look past one chunk */
    ts_clip(&b, 0, 31, 750); /* 30 intervals = 1 s */
    fill(&b, 0x00, 100);     /* power cut mid-packet */
    int fd = to_fd(&b);
    CHECK(dur_ts_ms(fd) == 1000);
    close(fd);
    free(b.p);
}

static void test_ts_pts_wrap(void) {
    buf_t b = {0};
    ts_clip(&b, (1LL << 33) - 3000 * 10, 61, 1); /* wraps after 10 frames, 2 s total */
    int fd = to_fd(&b);
    CHECK(dur_ts_ms(fd) == 2000);
    close(fd);
    free(b.p);
}

static void test_ts_no_pts(void) {
    buf_t b = {0};
    for (int i = 0; i < 50; i++) ts_pkt(&b, VPID, 0xE0, -1);
    int fd = to_fd(&b);
    CHECK(dur_ts_ms(fd) < 0);
    close(fd);
    free(b.p);
}

static void test_ts_garbage(void) {
    buf_t b = {0};
    fill(&b, 0x12, 200000);
    int fd = to_fd(&b);
    CHECK(dur_ts_ms(fd) < 0);
    close(fd);
    free(b.p);
}

int main(void) {
    test_mp4_moov_at_end();
    test_mp4_largesize_mdat_and_v1();
    test_mp4_no_moov();
    test_mp4_fragmented_zero();
    test_mp4_garbage();
    test_ts_basic();
    test_ts_big_frames_and_truncated_tail();
    test_ts_pts_wrap();
    test_ts_no_pts();
    test_ts_garbage();
    puts("test_duration: ok");
    return 0;
}
