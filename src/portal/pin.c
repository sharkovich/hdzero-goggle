#include "pin.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <minIni.h>

/* Same rule as the goggle app's portal_pin_valid() (src/core/portal_pin.c). */
#define PIN_MIN 4
#define PIN_MAX 32

static struct {
    char path[256];
    bool loaded;  /* pin holds a value read from path */
    bool have_id; /* id fields describe the file pin was read from */
    dev_t dev;
    ino_t ino;
    off_t size;
    struct timespec mtime;
    char pin[PIN_MAX + 1];
    uint32_t gen;
} g;

static bool valid(const char *s) {
    size_t n = strlen(s);
    if (n < PIN_MIN || n > PIN_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if (!isalnum((unsigned char)s[i])) return false;
    return true;
}

void pin_init(const char *ini_path) {
    memset(&g.path, 0, sizeof g.path);
    snprintf(g.path, sizeof g.path, "%s", ini_path ? ini_path : "");
    g.loaded = false;
    g.have_id = false;
    g.pin[0] = '\0';
}

/* minIni saves through a temp file + rename: a new inode on every write, so a
 * same-second, same-size change is still seen. */
static bool same_file(const struct stat *st) {
    return g.have_id && st->st_dev == g.dev && st->st_ino == g.ino && st->st_size == g.size &&
           st->st_mtim.tv_sec == g.mtime.tv_sec && st->st_mtim.tv_nsec == g.mtime.tv_nsec;
}

const char *pin_get(void) {
    struct stat st;
    char next[PIN_MAX + 1] = "";
    if (stat(g.path, &st) != 0) {
        g.have_id = false;
    } else if (same_file(&st)) {
        return g.pin;
    } else {
        char buf[PIN_MAX * 2 + 2]; /* oversized: long values read as invalid, not truncated */
        ini_gets("portal", "pin", "", buf, sizeof buf, g.path);
        if (valid(buf)) memcpy(next, buf, strlen(buf) + 1);
        g.have_id = true;
        g.dev = st.st_dev;
        g.ino = st.st_ino;
        g.size = st.st_size;
        g.mtime = st.st_mtim;
    }
    if (g.loaded && strcmp(next, g.pin) != 0) g.gen++;
    memcpy(g.pin, next, sizeof g.pin);
    g.loaded = true;
    return g.pin;
}

uint32_t pin_generation(void) { return g.gen; }
