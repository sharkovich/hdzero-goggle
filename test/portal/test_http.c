#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "http.h"

#define CHECK(c) \
    do { \
        if (!(c)) { \
            fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c); \
            exit(1); \
        } \
    } while (0)

#define R(s) (s), (sizeof(s) - 1)

// Output must match exactly with cap == len, and fail with cap == len - 1.
static void check_writer(int n, const char *buf, const char *want, int (*retry)(char *, size_t, void *), void *arg) {
    size_t wl = strlen(want);
    CHECK(n == (int)wl);
    CHECK(memcmp(buf, want, wl) == 0);
    char tmp[512];
    CHECK(retry(tmp, wl, arg) == (int)wl);
    CHECK(retry(tmp, wl - 1, arg) == -1);
    CHECK(retry(tmp, 0, arg) == -1);
}

static int redir(char *o, size_t c, void *a) { return http_write_redirect(o, c, (const char *)a); }
static int page(char *o, size_t c, void *a) { return http_write_page_head(o, c, *(size_t *)a); }
static int live(char *o, size_t c, void *a) { return http_write_live_head(o, c, (const char *)a); }
static int notfound(char *o, size_t c, void *a) { (void)a; return http_write_not_found(o, c); }

int main(void) {
    CHECK(http_route("GET / HTTP/1.1\r\nHost: x\r\n", 25) == HTTP_INCOMPLETE);
    CHECK(http_route(R("GET / HTTP/1.1\r\nHost: a\r\n\r\n")) == HTTP_PAGE);
    CHECK(http_route(R("GET /live HTTP/1.1\r\n\r\n")) == HTTP_LIVE);
    CHECK(http_route(R("GET /live?t=5 HTTP/1.1\r\n\r\n")) == HTTP_LIVE);
    CHECK(http_route(R("GET /?x=1 HTTP/1.1\r\n\r\n")) == HTTP_PAGE);
    CHECK(http_route(R("GET /livex HTTP/1.1\r\n\r\n")) == HTTP_REDIRECT);
    CHECK(http_route(R("GET /generate_204 HTTP/1.1\r\n\r\n")) == HTTP_REDIRECT);
    CHECK(http_route(R("GET /hotspot-detect.html HTTP/1.0\r\n\r\n")) == HTTP_REDIRECT);
    CHECK(http_route(R("HEAD / HTTP/1.1\r\n\r\n")) == HTTP_REDIRECT);
    CHECK(http_route(R("POST /live HTTP/1.1\r\n\r\n")) == HTTP_REDIRECT);
    CHECK(http_route(R("\x16\x03\x01garbage\r\n\r\n")) == HTTP_BAD);
    CHECK(http_route(R("\x16\x03\x01garbage")) == HTTP_BAD);
    CHECK(http_route(R("get / HTTP/1.1\r\n\r\n")) == HTTP_BAD);
    CHECK(http_route(R("GET x HTTP/1.1\r\n\r\n")) == HTTP_BAD);
    CHECK(http_route(R("\r\n\r\n")) == HTTP_BAD);
    CHECK(http_route("", 0) == HTTP_INCOMPLETE);
    CHECK(http_route(R("GET /live")) == HTTP_INCOMPLETE);

    // Oversized header without terminator.
    char big[HTTP_MAX_HEADER + 1];
    memset(big, 'a', sizeof big);
    memcpy(big, "GET / ", 6);
    CHECK(http_route(big, HTTP_MAX_HEADER + 1) == HTTP_BAD);
    CHECK(http_route(big, HTTP_MAX_HEADER) == HTTP_INCOMPLETE);

    // Path with no space/terminator inside the header block.
    CHECK(http_route(R("GET /live\r\n\r\n")) == HTTP_LIVE);

    char out[512];
    int n;
    const char *ip = "192.168.2.122";
    n = http_write_redirect(out, sizeof out, ip);
    check_writer(n, out,
                 "HTTP/1.1 302 Found\r\nLocation: http://192.168.2.122/\r\nCache-Control: no-store\r\n"
                 "Content-Length: 0\r\nConnection: close\r\n\r\n",
                 redir, (void *)ip);

    size_t bl = 1234;
    n = http_write_page_head(out, sizeof out, bl);
    check_writer(n, out,
                 "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                 "Content-Length: 1234\r\nConnection: close\r\n\r\n",
                 page, &bl);

    const char *codec = "avc1.4d401f";
    n = http_write_live_head(out, sizeof out, codec);
    check_writer(n, out,
                 "HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nCache-Control: no-store\r\n"
                 "X-Codec: avc1.4d401f\r\nConnection: close\r\n\r\n",
                 live, (void *)codec);

    // Web-only (client mode) answer for unknown paths.
    n = http_write_not_found(out, sizeof out);
    check_writer(n, out,
                 "HTTP/1.1 404 Not Found\r\nCache-Control: no-store\r\n"
                 "Content-Length: 0\r\nConnection: close\r\n\r\n",
                 notfound, NULL);

    // Absurdly long input is refused, not truncated.
    char longip[1000];
    memset(longip, '1', sizeof longip - 1);
    longip[sizeof longip - 1] = 0;
    CHECK(http_write_redirect(out, sizeof out, longip) == -1);

    printf("PASS test_http\n");
    return 0;
}
