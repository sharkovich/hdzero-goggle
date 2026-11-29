#include "http.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define MAX_METHOD 16

static int has_terminator(const char *buf, size_t len) {
    for (size_t i = 0; i + 4 <= len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return 1;
    }
    return 0;
}

static int is_upper(char c) { return c >= 'A' && c <= 'Z'; }

http_route_t http_route(const char *buf, size_t len) {
    int complete = has_terminator(buf, len);
    if (!complete && len > HTTP_MAX_HEADER)
        return HTTP_BAD;

    // Method token: [A-Z]+ followed by a space.
    size_t i = 0;
    while (i < len && i < MAX_METHOD && is_upper(buf[i]))
        i++;
    if (i == 0)
        return len == 0 ? HTTP_INCOMPLETE : HTTP_BAD;
    if (i == len)
        return complete ? HTTP_BAD : HTTP_INCOMPLETE;
    if (buf[i] != ' ')
        return HTTP_BAD;
    size_t mlen = i;
    i++; // space

    if (i == len)
        return complete ? HTTP_BAD : HTTP_INCOMPLETE;
    if (buf[i] != '/')
        return HTTP_BAD;

    // Path runs to '?', space, or any control char / end of data.
    size_t ps = i;
    while (i < len && buf[i] != '?' && buf[i] != ' ' && (unsigned char)buf[i] > 0x20)
        i++;
    if (!complete)
        return HTTP_INCOMPLETE;
    size_t plen = i - ps;

    if (mlen != 3 || memcmp(buf, "GET", 3) != 0)
        return HTTP_REDIRECT;
    if (plen == 1)
        return HTTP_PAGE;
    if (plen == 5 && memcmp(buf + ps, "/live", 5) == 0)
        return HTTP_LIVE;
    return HTTP_REDIRECT;
}

// Formats into a bounded scratch buffer, then copies to out; no NUL needed in out.
static int write_fmt(char *out, size_t cap, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof tmp || (size_t)n > cap)
        return -1;
    memcpy(out, tmp, (size_t)n);
    return n;
}

static int safe_token(const char *s, size_t max) {
    if (!s)
        return 0;
    size_t n = 0;
    for (; s[n]; n++) {
        if (n >= max || (unsigned char)s[n] <= 0x20 || (unsigned char)s[n] >= 0x7f)
            return 0;
    }
    return n > 0;
}

int http_write_redirect(char *out, size_t cap, const char *ip) {
    if (!safe_token(ip, 64))
        return -1;
    return write_fmt(out, cap,
                     "HTTP/1.1 302 Found\r\nLocation: http://%s/\r\nCache-Control: no-store\r\n"
                     "Content-Length: 0\r\nConnection: close\r\n\r\n",
                     ip);
}

int http_write_not_found(char *out, size_t cap) {
    return write_fmt(out, cap,
                     "HTTP/1.1 404 Not Found\r\nCache-Control: no-store\r\n"
                     "Content-Length: 0\r\nConnection: close\r\n\r\n");
}

int http_write_page_head(char *out, size_t cap, size_t body_len) {
    return write_fmt(out, cap,
                     "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                     "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                     body_len);
}

int http_write_live_head(char *out, size_t cap, const char *codec) {
    if (!safe_token(codec, 64))
        return -1;
    return write_fmt(out, cap,
                     "HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nCache-Control: no-store\r\n"
                     "X-Codec: %s\r\nConnection: close\r\n\r\n",
                     codec);
}
