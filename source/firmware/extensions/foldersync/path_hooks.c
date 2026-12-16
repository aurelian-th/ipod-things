/* SPDX-License-Identifier: GPL-3.0-only */
/* Long track locations (up to 255 bytes via FLPT heap records) and UTF-16->UTF-8
 * length correction on Apple's TrackLocation helpers. */

#include "foldersync.h"

struct fs_lp {
    struct fs_lp *next;
    uint32_t magic;
    char s[];
};

static struct fs_lp *gen_cur;
static struct fs_lp *gen_prev;

void fs_path_new_library(void)
{
    struct fs_lp *p = gen_prev, *n;
    for (; p; p = n) {
        n = p->next;
        fs_free(p);
    }
    gen_prev = gen_cur;
    gen_cur = NULL;
}

static int ends_ci(const char *p, int n, const char *ext)
{
    int e = 0, i;
    while (ext[e]) e++;
    if (n <= e) return 0;
    for (i = 0; i < e; i++) {
        char c = p[n - e + i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != ext[i]) return 0;
    }
    return 1;
}

static int is_flac_ext(const char *p, int n)
{
    return ends_ci(p, n, ".flac");
}

int fs_is_audio_ext(const char *p, int n)
{
    return ends_ci(p, n, ".flac") || ends_ci(p, n, ".m4a") || ends_ci(p, n, ".m4b") ||
           ends_ci(p, n, ".mp4") || ends_ci(p, n, ".mp3") || ends_ci(p, n, ".wav") ||
           ends_ci(p, n, ".aiff") || ends_ci(p, n, ".aif") || ends_ci(p, n, ".aifc") ||
           ends_ci(p, n, ".afc") || ends_ci(p, n, ".opus") || ends_ci(p, n, ".ogg") ||
           ends_ci(p, n, ".oga") || ends_ci(p, n, ".wv");
}

int fs_is_music_folder(const char *p, int n)
{
    static const char m1[] = "music\\";
    static const char m2[] = ":music:";
    int i;
    if (!p || n < 7) return 0;
    if (p[0] == ':') {
        for (i = 0; i < 7; i++) {
            char c = p[i];
            if (c >= 'A' && c <= 'Z') c += 32;
            if (c != m2[i]) return 0;
        }
        return 1;
    }
    for (i = 0; i < 6; i++) {
        char c = p[i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != m1[i]) return 0;
    }
    return 1;
}

/* Apple's iTunesDB loader converts UTF-16 locations to NUL-terminated UTF-8 but
 * passes the UTF-16 code-unit count as the byte length, truncating one byte per
 * non-ASCII character. Recover the real UTF-8 byte length when it matches. */
int fs_loc_len(const char *s, int n)
{
    int m = 0, units = 0;
    if (!s || n <= 0) return n;
    while (m < 3 * n + 3 && m < 1024 && s[m]) {
        unsigned char c = (unsigned char)s[m++];
        if ((c & 0xc0u) != 0x80u)
            units += (c >= 0xf0u) ? 2 : 1;
    }
    return (m > n && !s[m] && units == n) ? m : n;
}

static const char ipc_prefix[] = ":iPod_Control:Music:";

/* Copy location into an FLPT heap block when it does not fit in Apple's 35-byte
 * inline buffer after "iPod_Control\Music\". */
static int mark_flpt(char *loc, const char *s, int n, int from_db)
{
    int i, k;
    struct fs_lp *m;
    uint32_t addr;
    char *d;
    for (i = 0; i < 20 && i < n; i++) {
        char c = from_db ? s[i] : (s[i] == '\\' ? ':' : s[i]);
        if (c != ipc_prefix[i + 1 - from_db]) break;
    }
    if (i >= 19 + from_db && n <= 54 + from_db)
        return 0;
    if (n > FS_PATH_MAX_OS) n = FS_PATH_MAX_OS;
    m = fs_malloc((uint32_t)(sizeof(*m) + (size_t)n + 1));
    if (!m) return 0;
    m->magic = FS_LPMAGIC;
    d = m->s;
    for (i = (from_db && s[0] == ':') ? 1 : 0, k = 0; i < n; i++) {
        char c = s[i];
        if (from_db) c = (c == '\\') ? '_' : (c == ':') ? '\\' : c;
        d[k++] = c;
    }
    d[k] = 0;
    if (from_db) {
        m->next = gen_cur;
        gen_cur = m;
    } else {
        m->next = NULL;
    }
    addr = (uint32_t)(uintptr_t)&m->magic;
    for (i = 0; i < 36; i++) loc[i] = 0;
    loc[0] = 1;
    loc[1] = (char)(addr & 0xffu);
    loc[2] = (char)((addr >> 8) & 0xffu);
    loc[3] = (char)((addr >> 16) & 0xffu);
    loc[4] = (char)((addr >> 24) & 0xffu);
    return 1;
}

int fs_track_path(const uint8_t *loc, char *dst, int cap)
{
    static const char ipm[] = "iPod_Control\\Music\\";
    const char *s;
    int n = 0, i;
    if (!loc || !loc[36] || cap <= 1) return 0;
    if (loc[0] == 1) {
        uint32_t a = (uint32_t)loc[1] | ((uint32_t)loc[2] << 8) |
                     ((uint32_t)loc[3] << 16) | ((uint32_t)loc[4] << 24);
        if ((a & 3u) || !FS_IS_DRAM(a) || *(const uint32_t *)(uintptr_t)a != FS_LPMAGIC)
            return 0;
        s = (const char *)(uintptr_t)a + 4;
    } else {
        for (; ipm[n] && n < cap - 1; n++) dst[n] = ipm[n];
        s = (const char *)loc;
    }
    for (i = 0; s[i] && n < cap - 1; i++) dst[n++] = s[i];
    dst[n] = 0;
    return n;
}

int fs_track_is_flac(const uint8_t *track)
{
    const uint8_t *loc;
    uint32_t a;
    const char *s;
    int n = 0;
    if (!track) return 0;
    loc = track + 0xc0;
    if (!loc[36] || loc[0] != 1) return 0;
    a = (uint32_t)loc[1] | ((uint32_t)loc[2] << 8) |
        ((uint32_t)loc[3] << 16) | ((uint32_t)loc[4] << 24);
    if ((a & 3u) || !FS_IS_DRAM(a) || *(const uint32_t *)(uintptr_t)a != FS_LPMAGIC)
        return 0;
    s = (const char *)(uintptr_t)a + 4;
    while (n < FS_PATH_MAX_OS && s[n]) n++;
    return is_flac_ext(s, n);
}

int fs_hook_loc_db(char *track, const char *s, int n, const void *next)
{
    int rc, m;
    if (s && (m = fs_loc_len(s, n)) != n) {
        n = m;
        fs_stats.path_fixed++;
    }
    rc = (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)track,
                                (uint32_t)(uintptr_t)s, (uint32_t)n, 0, 0, 0);
    if (!rc && track && s && track[0xe4] == 1)
        mark_flpt(track + 0xc0, s, n, 1);
    if (track && s && fs_is_audio_ext(s, n) &&
        (is_flac_ext(s, n) || fs_is_music_folder(s, n))) {
        track[0x1c] |= 0x40;
        fs_art_note((const uint8_t *)track);
    }
    return rc;
}

int fs_hook_loc_set(void *file_ref, char *loc, int flag, const void *next)
{
    if (file_ref && loc && flag) {
        const char *s = (const char *)file_ref + 2;
        int n = 0;
        while (s[n]) n++;
        if (mark_flpt(loc, s, n, 0)) {
            loc[36] = (char)flag;
            return 0;
        }
    }
    return (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)file_ref,
                                  (uint32_t)(uintptr_t)loc, (uint32_t)flag, 0, 0, 0);
}

int fs_hook_loc_path(const char *loc, void *dst, const void *next)
{
    if (loc && dst && loc[36] && loc[0] == 1) {
        uint32_t a = (uint32_t)(uint8_t)loc[1] | ((uint32_t)(uint8_t)loc[2] << 8) |
                     ((uint32_t)(uint8_t)loc[3] << 16) | ((uint32_t)(uint8_t)loc[4] << 24);
        if (!(a & 3u) && FS_IS_DRAM(a) && *(const uint32_t *)(uintptr_t)a == FS_LPMAGIC) {
            const char *s = (const char *)(uintptr_t)a + 4;
            char *d = (char *)dst + 2;
            int i;
            *(uint16_t *)dst = 0;
            for (i = 0; i < FS_PATH_MAX_OS && s[i]; i++) d[i] = s[i];
            d[i] = 0;
            return 0;
        }
    }
    return (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)loc,
                                  (uint32_t)(uintptr_t)dst, 0, 0, 0, 0);
}
