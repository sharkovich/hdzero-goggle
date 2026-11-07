#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "annexb.h"
#include "fmp4.h"

#define MAX_NALS 4096
#define MAX_AUS 256

typedef struct {
    size_t first; // index of first NAL in the NAL array
    size_t count;
} au_t;

// Group NALs into access units: close the AU after each slice NAL (type 1/5).
static size_t group_aus(const h264_nal_t *nals, size_t n, au_t *aus) {
    size_t count = 0, start = 0;
    for (size_t i = 0; i < n; i++) {
        if (nals[i].len == 0)
            continue;
        int t = h264_nal_type(&nals[i]);
        if (t == 1 || t == 5) {
            assert(count < MAX_AUS);
            aus[count].first = start;
            aus[count].count = i + 1 - start;
            count++;
            start = i + 1;
        }
    }
    return count;
}

static int run_one(const char *in, const char *out, int exp_w, int exp_h, size_t exp_frames) {
    static h264_nal_t nals[MAX_NALS];
    static au_t aus[MAX_AUS];
    static uint8_t init[4096];
    static uint8_t frag[1 << 20];

    size_t len;
    uint8_t *buf = read_file(in, &len);
    assert(buf);
    size_t n = annexb_split(buf, len, nals, MAX_NALS);

    h264_nal_t sps = {0}, pps = {0};
    for (size_t i = 0; i < n; i++) {
        if (nals[i].len == 0)
            continue;
        int t = h264_nal_type(&nals[i]);
        if (t == 7 && !sps.data)
            sps = nals[i];
        if (t == 8 && !pps.data)
            pps = nals[i];
    }
    assert(sps.data && pps.data);

    h264_sps_info_t info;
    assert(h264_parse_sps(sps.data, sps.len, &info) == 0);
    assert(info.width == exp_w && info.height == exp_h);

    // cap too small
    assert(fmp4_write_init(init, 16, sps.data, sps.len, pps.data, pps.len, info.width, info.height) == -1);
    int ilen = fmp4_write_init(init, sizeof(init), sps.data, sps.len, pps.data, pps.len, info.width, info.height);
    assert(ilen > 0);
    assert(memcmp(init + 4, "ftyp", 4) == 0);

    size_t naus = group_aus(nals, n, aus);
    assert(naus == exp_frames);

    // no slice NAL -> 0
    assert(fmp4_write_fragment(frag, sizeof(frag), 1, 0, 3000, &sps, 1) == 0);

    // keyframe detection
    assert(fmp4_is_keyframe(&nals[aus[0].first], aus[0].count));
    assert(!fmp4_is_keyframe(&nals[aus[1].first], aus[1].count));

    // cap too small for a real fragment
    assert(fmp4_write_fragment(frag, 16, 1, 0, 3000, &nals[aus[0].first], aus[0].count) == -1);

    FILE *f = fopen(out, "wb");
    assert(f);
    assert(fwrite(init, 1, (size_t)ilen, f) == (size_t)ilen);
    for (size_t i = 0; i < naus; i++) {
        int flen = fmp4_write_fragment(frag, sizeof(frag), (uint32_t)(i + 1), (uint64_t)i * 3000, 3000,
                                       &nals[aus[i].first], aus[i].count);
        assert(flen > 8);
        assert(memcmp(frag + 4, "moof", 4) == 0);
        assert(fwrite(frag, 1, (size_t)flen, f) == (size_t)flen);
    }
    fclose(f);
    free(buf);
    return 0;
}

int main(void) {
    run_one("fixtures/720p30.h264", "out_720p.mp4", 1280, 720, 60);
    run_one("fixtures/1080p30.h264", "out_1080p.mp4", 1920, 1080, 30);
    printf("PASS test_fmp4\n");
    return 0;
}
