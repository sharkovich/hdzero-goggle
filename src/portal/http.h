#pragma once
#include <stddef.h>

#define HTTP_MAX_HEADER 4096

typedef enum { HTTP_INCOMPLETE, HTTP_PAGE, HTTP_LIVE, HTTP_REDIRECT, HTTP_BAD } http_route_t;

// Routes a request from the first len bytes of buf. Only the request line is
// examined. HTTP_INCOMPLETE = header not terminated yet (read more);
// HTTP_BAD = not HTTP or header larger than HTTP_MAX_HEADER (drop the
// connection). GET / -> PAGE, GET /live -> LIVE, anything else -> REDIRECT (the caller
// answers 404 instead when the captive portal is off, i.e. client mode).
// Never reads past len; tolerates arbitrary binary input.
http_route_t http_route(const char *buf, size_t len);

// Response header builders (not NUL-terminated). Return the length written,
// or -1 if it does not fit in cap (or an argument is unreasonably long).
int http_write_redirect(char *out, size_t cap, const char *ip);
int http_write_not_found(char *out, size_t cap);
int http_write_page_head(char *out, size_t cap, size_t body_len);
int http_write_live_head(char *out, size_t cap, const char *codec);
