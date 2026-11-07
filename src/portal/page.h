#pragma once

// Viewer page (src/portal/www/index.html), embedded at build time by
// cmake/embed_file.cmake into <build>/portal_page.c. A NUL byte follows the
// data but is not counted in portal_page_html_len.
#ifdef __cplusplus
extern "C" {
#endif

extern const unsigned char portal_page_html[];
extern const unsigned int portal_page_html_len;

#ifdef __cplusplus
}
#endif
