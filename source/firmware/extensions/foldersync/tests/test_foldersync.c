/* SPDX-License-Identifier: GPL-3.0-only */
/* Host ASan/UBSan test suite for foldersync: libsync incremental sync,
 * signed/unsigned hash58, mhod 4 + mhod 22 tags, .m3u playlists, UTF-8
 * location length recovery, and rbjpeg / TJpgDec + blue-noise RGB565 decode. */

#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "dither565.h"
#include "libsync.h"
#include "rbjpeg.h"

int cover_decode(int (*rd)(void *, void *, int), int (*skip)(void *, int), void *ctx,
                 int tw, int th, uint16_t *out, void *work, uint32_t *acc);

/* ---- POSIX port layer for libsync host tests ---- */
int ls_open_r(const char *path) { return open(path, O_RDONLY); }
int ls_open_w(const char *path) { return open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); }
long ls_read(int fd, void *buf, long n) { return (long)read(fd, buf, (size_t)n); }
long ls_write(int fd, const void *buf, long n) { return (long)write(fd, buf, (size_t)n); }
long ls_seek(int fd, long off) { return (long)lseek(fd, (off_t)off, SEEK_SET); }
long ls_fsize(int fd)
{
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    return (long)st.st_size;
}
int ls_close(int fd) { return close(fd); }
int ls_remove(const char *path) { return unlink(path); }
int ls_rename(const char *from, const char *to) { return rename(from, to); }

struct host_dir {
    DIR *d;
    char base[1024];
};

void *ls_opendir(const char *path)
{
    DIR *d = opendir(path);
    struct host_dir *hd;
    if (!d) return NULL;
    hd = calloc(1, sizeof(*hd));
    if (!hd) { closedir(d); return NULL; }
    hd->d = d;
    snprintf(hd->base, sizeof hd->base, "%s", path);
    return hd;
}

int ls_readdir(void *dir, struct ls_dirent *e)
{
    struct host_dir *hd = dir;
    struct dirent *de;
    char full[1400];
    struct stat st;
    while ((de = readdir(hd->d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
            continue;
        snprintf(full, sizeof full, "%s/%s", hd->base, de->d_name);
        if (stat(full, &st) != 0) continue;
        e->name = de->d_name;
        e->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
        e->size = (uint32_t)st.st_size;
        e->mtime = (uint32_t)st.st_mtime;
        return 1;
    }
    return 0;
}

void ls_closedir(void *dir)
{
    struct host_dir *hd = dir;
    closedir(hd->d);
    free(hd);
}

void ls_qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
    qsort(base, n, size, cmp);
}

void ls_status(const char *msg) { (void)msg; }

/* ---- Standalone copy of fs_loc_len for host verification ---- */
static int test_loc_len(const char *s, int n)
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

/* ---- Helpers to construct minimal valid FLAC and iTunesDB files ---- */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write_file_bytes(const char *path, const uint8_t *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    assert(fwrite(data, 1, len, f) == len);
    fclose(f);
}

static void write_flac_with_tags(const char *path, uint32_t sr, uint64_t total_samples,
                                 const char *const *comments, int ncomments)
{
    uint8_t buf[4096];
    size_t pos = 0;
    uint32_t vc_len = 4 + 4 + 4; /* vendor len + "test" + count */
    for (int i = 0; i < ncomments; i++)
        vc_len += 4u + (uint32_t)strlen(comments[i]);

    memcpy(buf + pos, "fLaC", 4); pos += 4;
    /* STREAMINFO (type 0, length 34, not last) */
    buf[pos++] = 0x00;
    buf[pos++] = 0x00; buf[pos++] = 0x00; buf[pos++] = 34;
    memset(buf + pos, 0, 34);
    buf[pos + 0] = 0x10; buf[pos + 1] = 0x00; /* min block 4096 */
    buf[pos + 2] = 0x10; buf[pos + 3] = 0x00; /* max block 4096 */
    /* bytes 10..17: 20-bit sr, 3-bit ch-1 (1=stereo), 5-bit bps-1 (15=16-bit), 36-bit samples */
    buf[pos + 10] = (uint8_t)(sr >> 12);
    buf[pos + 11] = (uint8_t)(sr >> 4);
    buf[pos + 12] = (uint8_t)(((sr & 0xfu) << 4) | (1u << 1) | ((15u >> 4) & 1u));
    buf[pos + 13] = (uint8_t)(((15u & 0xfu) << 4) | ((total_samples >> 32) & 0xfu));
    buf[pos + 14] = (uint8_t)(total_samples >> 24);
    buf[pos + 15] = (uint8_t)(total_samples >> 16);
    buf[pos + 16] = (uint8_t)(total_samples >> 8);
    buf[pos + 17] = (uint8_t)(total_samples);
    pos += 34;

    /* VORBIS_COMMENT (type 4, last = 0x84) */
    buf[pos++] = 0x84;
    buf[pos++] = (uint8_t)(vc_len >> 16);
    buf[pos++] = (uint8_t)(vc_len >> 8);
    buf[pos++] = (uint8_t)(vc_len);
    put32(buf + pos, 4); pos += 4;
    memcpy(buf + pos, "test", 4); pos += 4;
    put32(buf + pos, (uint32_t)ncomments); pos += 4;
    for (int i = 0; i < ncomments; i++) {
        uint32_t l = (uint32_t)strlen(comments[i]);
        put32(buf + pos, l); pos += 4;
        memcpy(buf + pos, comments[i], l); pos += l;
    }
    write_file_bytes(path, buf, pos);
}

static size_t append_mhod_utf16(uint8_t *dst, uint32_t type, const char *ascii)
{
    uint32_t n = (uint32_t)strlen(ascii) * 2u;
    memset(dst, 0, 40 + n);
    memcpy(dst, "mhod", 4);
    put32(dst + 4, 24);
    put32(dst + 8, 40 + n);
    put32(dst + 12, type);
    put32(dst + 24, 1);
    put32(dst + 28, n);
    put32(dst + 32, 1);
    for (size_t i = 0; ascii[i]; i++)
        put16(dst + 40 + i * 2, (uint16_t)(uint8_t)ascii[i]);
    return 40 + n;
}

static void write_minimal_itunesdb(const char *path, const uint8_t *fwid_or_null)
{
    uint8_t db[8192];
    size_t pos = 0;
    memset(db, 0, sizeof db);

    /* mhbd (0xf4 bytes, 3 mhsd children: 1, 2, 3 — intentionally omitting mhsd 4
     * to test automatic mhsd 4 emission just like the QEMU base disk). */
    memcpy(db, "mhbd", 4);
    put32(db + 4, 0xf4);
    put32(db + 12, 1);
    put32(db + 16, 0x19);
    put32(db + 20, 3);
    put32(db + 0x24, 0x11223344u);
    put32(db + 0x28, 0x55667788u);
    put16(db + 0x30, 1);
    pos = 0xf4;

    /* mhsd 1 (track list with 1 existing stock .m4a track) */
    size_t s1 = pos;
    memcpy(db + pos, "mhsd", 4);
    put32(db + pos + 4, 0x60);
    put32(db + pos + 12, 1);
    pos += 0x60;
    memcpy(db + pos, "mhlt", 4);
    put32(db + pos + 4, 92);
    put32(db + pos + 8, 1);
    pos += 92;
    size_t trk = pos;
    memcpy(db + pos, "mhit", 4);
    put32(db + pos + 4, 0x270);
    put32(db + pos + 12, 2); /* 2 mhods: title, location */
    put32(db + pos + 16, 100); /* track id */
    put32(db + pos + 20, 1);
    put32(db + pos + 24, 0x4d344120u); /* 'M4A ' */
    put32(db + pos + 0x70, 0xaa000001u);
    pos += 0x270;
    pos += append_mhod_utf16(db + pos, 1, "Stock Song");
    pos += append_mhod_utf16(db + pos, 2, ":iPod_Control:Music:F00:ABCD.m4a");
    put32(db + trk + 8, (uint32_t)(pos - trk));
    put32(db + s1 + 8, (uint32_t)(pos - s1));

    /* mhsd 2 and 3 (master playlist referencing track 100) */
    for (uint32_t stype = 2; stype <= 3; stype++) {
        size_t sp = pos;
        memcpy(db + pos, "mhsd", 4);
        put32(db + pos + 4, 0x60);
        put32(db + pos + 12, stype);
        pos += 0x60;
        memcpy(db + pos, "mhlp", 4);
        put32(db + pos + 4, 92);
        put32(db + pos + 8, 1);
        pos += 92;
        size_t mhyp = pos;
        memcpy(db + pos, "mhyp", 4);
        put32(db + pos + 4, 108);
        put32(db + pos + 12, 1); /* 1 mhod (title) */
        put32(db + pos + 16, 1); /* 1 item */
        db[pos + 20] = 1;        /* master */
        put32(db + pos + 0x1c, 0x1000u + stype);
        pos += 108;
        pos += append_mhod_utf16(db + pos, 1, "iPod");
        size_t mhip = pos;
        memcpy(db + pos, "mhip", 4);
        put32(db + pos + 4, 76);
        put32(db + pos + 12, 1);
        put32(db + pos + 20, 500);
        put32(db + pos + 24, 100);
        pos += 76;
        /* type 100 mhod inside mhip */
        memcpy(db + pos, "mhod", 4);
        put32(db + pos + 4, 24);
        put32(db + pos + 8, 44);
        put32(db + pos + 12, 100);
        put32(db + pos + 24, 500);
        pos += 44;
        put32(db + mhip + 8, (uint32_t)(pos - mhip));
        put32(db + mhyp + 8, (uint32_t)(pos - mhyp));
        put32(db + sp + 8, (uint32_t)(pos - sp));
    }

    put32(db + 8, (uint32_t)pos);
    if (fwid_or_null)
        ls_hash58(fwid_or_null, db, (uint32_t)pos, db + 0x58);

    write_file_bytes(path, db, pos);
}

static int find_mhod_ascii(const uint8_t *db, size_t len, uint32_t target_mhod_type,
                           const char *expected)
{
    uint32_t o = get32(db + 4);
    while (o + 16 <= len) {
        uint32_t shl = get32(db + o + 4), stl = get32(db + o + 8), stype = get32(db + o + 12);
        if (stype == 1) {
            uint32_t b = o + shl;
            uint32_t p = b + get32(db + b + 4), nt = get32(db + b + 8);
            for (uint32_t k = 0; k < nt; k++) {
                uint32_t thl = get32(db + p + 4), ttl = get32(db + p + 8), nm = get32(db + p + 12);
                uint32_t q = p + thl;
                for (uint32_t m = 0; m < nm; m++) {
                    uint32_t ml = get32(db + q + 8), mt = get32(db + q + 12);
                    if (mt == target_mhod_type && ml >= 40) {
                        uint32_t sl = get32(db + q + 28);
                        if (sl == strlen(expected) * 2u) {
                            int eq = 1;
                            for (size_t i = 0; expected[i]; i++) {
                                uint16_t u = (uint16_t)(db[q + 40 + i * 2] |
                                                        (db[q + 40 + i * 2 + 1] << 8));
                                if (u != (uint8_t)expected[i]) { eq = 0; break; }
                            }
                            if (eq) return 1;
                        }
                    }
                    q += ml;
                }
                p += ttl;
            }
        }
        o += stl;
    }
    return 0;
}

static void test_loc_len_utf8(void)
{
    assert(test_loc_len(":Music:Plain.flac", 17) == 17);
    /* "café": 4 UTF-16 units, 5 UTF-8 bytes */
    const char *cafe = ":Music:caf\xc3\xa9.flac";
    assert(test_loc_len(cafe, 16) == 17);
    /* CJK character (3 UTF-8 bytes, 1 UTF-16 unit) */
    const char *cjk = ":Music:\xe9\x9f\xb3.flac";
    assert(test_loc_len(cjk, 13) == 15);
    /* Emoji (4 UTF-8 bytes, 2 UTF-16 units / surrogate pair) */
    const char *emoji = ":Music:\xf0\x9f\x8e\xb5.flac";
    assert(test_loc_len(emoji, 14) == 16);
    printf("PASS test_loc_len_utf8\n");
}

static void test_libsync_lifecycle(int signed_mode)
{
    char root[] = "/tmp/foldersync-test-XXXXXX";
    char p[512], dbp[512], f1[512], f2[512], f2_new[512], pl[512];
    uint8_t fwid[8] = { 0x00, 0x0a, 0x27, 0x00, 0x12, 0x34, 0x56, 0x78 };
    struct ls_opts o;
    struct ls_result r;
    void *mem = malloc(2u << 20);
    assert(mem != NULL);
    assert(mkdtemp(root) != NULL);

    snprintf(p, sizeof p, "%s/iPod_Control", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/iPod_Control/iTunes", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data/Extensions", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data/Extensions/foldersync", root); mkdir(p, 0755);

    snprintf(dbp, sizeof dbp, "%s/iPod_Control/iTunes/iTunesDB", root);
    write_minimal_itunesdb(dbp, signed_mode ? fwid : NULL);

    memset(&o, 0, sizeof o);
    o.root = root;
    memcpy(o.fwid, fwid, 8);
    o.now = 1700000000u;
    memcpy(o.seed, fwid, 8);

    /* 1. Missing /Music with 0 existing FLACs must succeed cleanly as a no-op. */
    { int rc = ls_sync(&o, mem, 2u << 20, &r);
      if (rc != 0) { fprintf(stderr, "sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
    assert(r.wrote == 0 && r.flacs == 0 && r.tracks == 1);

    /* 2. Add /Music + 2 FLAC tracks (one with separate ARTIST vs ALBUMARTIST, one non-ASCII)
     *    and a /Playlists/Favorites.m3u playlist. */
    snprintf(p, sizeof p, "%s/Music", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Music/Guest Artist", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Playlists", root); mkdir(p, 0755);

    snprintf(f1, sizeof f1, "%s/Music/Guest Artist/01 - Caf\xc3\xa9 Song.flac", root);
    const char *tags1[] = {
        "TITLE=Cafe Song",
        "ARTIST=Featured Singer",
        "ALBUMARTIST=Main Band",
        "ALBUM=Compilation",
        "TRACKNUMBER=1/2",
        "DATE=2025",
    };
    write_flac_with_tags(f1, 44100, 44100 * 12, tags1, 6);

    snprintf(f2, sizeof f2, "%s/Music/Guest Artist/02 - Second Track.flac", root);
    const char *tags2[] = {
        "TITLE=Second Track",
        "ARTIST=Main Band",
        "ALBUM=Compilation",
        "TRACKNUMBER=2/2",
    };
    write_flac_with_tags(f2, 96000, 96000 * 15, tags2, 4);

    snprintf(pl, sizeof pl, "%s/Playlists/Favorites.m3u", root);
    const char *m3u = "#EXTM3U\n/Music/Guest Artist/01 - Caf\xc3\xa9 Song.flac\n/Music/Guest Artist/02 - Second Track.flac\n";
    write_file_bytes(pl, (const uint8_t *)m3u, strlen(m3u));

    { int rc = ls_sync(&o, mem, 2u << 20, &r);
      if (rc != 0) { fprintf(stderr, "sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
    assert(r.wrote == 1 && r.verified == 1);
    assert(r.flacs == 2 && r.added == 2 && r.tracks == 3 && r.playlists == 1);

    /* Inspect written iTunesDB for standard mhod 4 + mhod 22 and no mhod 8 comment. */
    FILE *dbf = fopen(dbp, "rb");
    assert(dbf != NULL);
    fseek(dbf, 0, SEEK_END);
    long dbsz = ftell(dbf);
    fseek(dbf, 0, SEEK_SET);
    uint8_t *dbbytes = malloc((size_t)dbsz);
    assert(fread(dbbytes, 1, (size_t)dbsz, dbf) == (size_t)dbsz);
    fclose(dbf);

    assert(find_mhod_ascii(dbbytes, (size_t)dbsz, 4, "Featured Singer") == 1);
    assert(find_mhod_ascii(dbbytes, (size_t)dbsz, 22, "Main Band") == 1);
    assert(find_mhod_ascii(dbbytes, (size_t)dbsz, 8, "Featured Singer") == 0);
    if (!signed_mode) {
        for (int i = 0; i < 20; i++) assert(dbbytes[0x58 + i] == 0);
    }
    free(dbbytes);

    /* 3. Second sync with no changes must be a no-op. */
    { int rc = ls_sync(&o, mem, 2u << 20, &r);
      if (rc != 0) { fprintf(stderr, "sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
    assert(r.wrote == 0 && r.kept == 2 && r.tracks == 3);

    /* 4. Rename track 2 -> detected as rename, not add+remove. */
    snprintf(f2_new, sizeof f2_new, "%s/Music/Guest Artist/02 - Renamed Track.flac", root);
    assert(rename(f2, f2_new) == 0);
    { int rc = ls_sync(&o, mem, 2u << 20, &r);
      if (rc != 0) { fprintf(stderr, "sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
    assert(r.wrote == 1 && r.renamed == 1 && r.added == 0 && r.removed == 0 && r.tracks == 3);

    /* 5. Delete renamed track -> removed cleanly. */
    assert(unlink(f2_new) == 0);
    { int rc = ls_sync(&o, mem, 2u << 20, &r);
      if (rc != 0) { fprintf(stderr, "sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
    assert(r.wrote == 1 && r.removed == 1 && r.tracks == 2);

    /* 6. Multi-format drag-and-drop: add .mp3 (ID3v2.3 + MPEG frame), .wav (RIFF+INFO),
     *    .aiff (FORM/COMM+NAME), and .m4a (ALAC moov/mvhd/stsd/ilst) under /Music. */
    {
        char fmp3[512], fwav[512], faif[512], fm4a[512];
        /* Minimal MP3 with ID3v2.3 TIT2 + TPE1 + TALB + TPE2 + 2 valid 128kbps/44.1kHz frames */
        uint8_t mp3[1024];
        size_t mp = 0;
        memset(mp3, 0, sizeof mp3);
        memcpy(mp3, "ID3\x03\x00\x00", 6);
        mp = 10;
        const struct { const char *id; const char *val; } frames[] = {
            { "TIT2", "MP3 Drag Song" },
            { "TPE1", "MP3 Artist" },
            { "TALB", "MP3 Album" },
            { "TPE2", "MP3 Album Artist" },
        };
        for (size_t i = 0; i < 4; i++) {
            uint32_t fl = (uint32_t)strlen(frames[i].val) + 1u;
            memcpy(mp3 + mp, frames[i].id, 4);
            mp3[mp + 7] = (uint8_t)fl;
            mp += 10;
            mp3[mp++] = 3; /* UTF-8 */
            memcpy(mp3 + mp, frames[i].val, fl - 1);
            mp += fl - 1;
        }
        uint32_t tsz = (uint32_t)(mp - 10);
        mp3[6] = (uint8_t)((tsz >> 21) & 0x7fu);
        mp3[7] = (uint8_t)((tsz >> 14) & 0x7fu);
        mp3[8] = (uint8_t)((tsz >> 7) & 0x7fu);
        mp3[9] = (uint8_t)(tsz & 0x7fu);
        /* Two MPEG-1 Layer III 128 kbps 44.1 kHz frames (417 bytes each: ff fb 90 00) */
        mp3[mp] = 0xff; mp3[mp + 1] = 0xfb; mp3[mp + 2] = 0x90; mp3[mp + 3] = 0x00;
        mp += 417;
        mp3[mp] = 0xff; mp3[mp + 1] = 0xfb; mp3[mp + 2] = 0x90; mp3[mp + 3] = 0x00;
        mp += 417;
        snprintf(fmp3, sizeof fmp3, "%s/Music/Guest Artist/03 - Track.mp3", root);
        write_file_bytes(fmp3, mp3, mp);

        /* Minimal RIFF WAVE with fmt + data + LIST/INFO */
        uint8_t wav[256];
        memset(wav, 0, sizeof wav);
        memcpy(wav, "RIFF", 4); memcpy(wav + 8, "WAVE", 4);
        memcpy(wav + 12, "fmt ", 4); put32(wav + 16, 16);
        put16(wav + 20, 1); put16(wav + 22, 2); put32(wav + 24, 44100);
        put32(wav + 28, 176400); put16(wav + 32, 4); put16(wav + 34, 16);
        memcpy(wav + 36, "data", 4); put32(wav + 40, 176400);
        size_t wp = 44;
        /* Append LIST/INFO right after declared data? Keep data small (16 bytes) so offsets stay in-bounds */
        put32(wav + 40, 16);
        wp = 44 + 16;
        memcpy(wav + wp, "LIST", 4); put32(wav + wp + 4, 28); memcpy(wav + wp + 8, "INFO", 4);
        memcpy(wav + wp + 12, "INAM", 4); put32(wav + wp + 16, 12); memcpy(wav + wp + 20, "WAV Track\0\0\0", 12);
        wp += 36;
        put32(wav + 4, (uint32_t)(wp - 8));
        snprintf(fwav, sizeof fwav, "%s/Music/Guest Artist/04 - Track.wav", root);
        write_file_bytes(fwav, wav, wp);

        /* Minimal AIFF with COMM (44100 Hz = 40 0e ac 44 00 00 00 00 00 00) + NAME */
        uint8_t aif[128];
        memset(aif, 0, sizeof aif);
        memcpy(aif, "FORM", 4); memcpy(aif + 8, "AIFF", 4);
        memcpy(aif + 12, "COMM", 4); aif[19] = 18;
        aif[21] = 2; /* 2 ch */
        aif[24] = 0xac; aif[25] = 0x44; /* 44100 frames (1s) */
        aif[27] = 16; /* 16-bit */
        aif[28] = 0x40; aif[29] = 0x0e; aif[30] = 0xac; aif[31] = 0x44; /* 44100.0 ext80 */
        memcpy(aif + 38, "NAME", 4); aif[45] = 10; memcpy(aif + 46, "AIFF Track", 10);
        aif[7] = (uint8_t)(56 - 8);
        snprintf(faif, sizeof faif, "%s/Music/Guest Artist/05 - Track.aiff", root);
        write_file_bytes(faif, aif, 56);

        /* Minimal ALAC .m4a (moov -> mvhd + trak/mdia/minf/stbl/stsd(alac) + udta/meta/ilst/©nam) */
        uint8_t m4a[256];
        memset(m4a, 0, sizeof m4a);
        /* Build from inside out? Simple flat layout: */
        size_t q = 0;
        /* moov header (filled at end) */
        q += 8;
        /* mvhd (32 bytes: ver0, ts=44100, dur=88200 -> 2000ms) */
        m4a[q + 3] = 32; memcpy(m4a + q + 4, "mvhd", 4);
        m4a[q + 22] = 0xac; m4a[q + 23] = 0x44;
        m4a[q + 25] = 0x01; m4a[q + 26] = 0x58; m4a[q + 27] = 0x88;
        q += 32;
        /* trak -> mdia -> minf -> stbl -> stsd -> alac */
        size_t p_trak = q; q += 8;
        size_t p_mdia = q; q += 8;
        size_t p_minf = q; q += 8;
        size_t p_stbl = q; q += 8;
        size_t p_stsd = q; q += 8;
        m4a[q + 7] = 1; q += 8; /* version/flags + count=1 */
        m4a[q + 3] = 36; memcpy(m4a + q + 4, "alac", 4);
        m4a[q + 32] = 0xac; m4a[q + 33] = 0x44; /* 44100 << 16 */
        q += 36;
        m4a[p_stsd + 3] = (uint8_t)(q - p_stsd); memcpy(m4a + p_stsd + 4, "stsd", 4);
        m4a[p_stbl + 3] = (uint8_t)(q - p_stbl); memcpy(m4a + p_stbl + 4, "stbl", 4);
        m4a[p_minf + 3] = (uint8_t)(q - p_minf); memcpy(m4a + p_minf + 4, "minf", 4);
        m4a[p_mdia + 3] = (uint8_t)(q - p_mdia); memcpy(m4a + p_mdia + 4, "mdia", 4);
        m4a[p_trak + 3] = (uint8_t)(q - p_trak); memcpy(m4a + p_trak + 4, "trak", 4);
        /* udta -> meta(FullBox) -> ilst -> ©nam -> data */
        size_t p_udta = q; q += 8;
        size_t p_meta = q; q += 12; /* 8 + 4 FullBox */
        size_t p_ilst = q; q += 8;
        size_t p_nam = q; q += 8;
        const char *mtitle = "ALAC Drag Song";
        size_t mtl = strlen(mtitle);
        m4a[q + 3] = (uint8_t)(16 + mtl); memcpy(m4a + q + 4, "data", 4);
        m4a[q + 11] = 1; /* UTF-8 */
        memcpy(m4a + q + 16, mtitle, mtl); q += 16 + mtl;
        m4a[p_nam + 3] = (uint8_t)(q - p_nam); memcpy(m4a + p_nam + 4, "\xa9" "nam", 4);
        m4a[p_ilst + 3] = (uint8_t)(q - p_ilst); memcpy(m4a + p_ilst + 4, "ilst", 4);
        m4a[p_meta + 3] = (uint8_t)(q - p_meta); memcpy(m4a + p_meta + 4, "meta", 4);
        m4a[p_udta + 3] = (uint8_t)(q - p_udta); memcpy(m4a + p_udta + 4, "udta", 4);
        m4a[3] = (uint8_t)q; memcpy(m4a + 4, "moov", 4);
        snprintf(fm4a, sizeof fm4a, "%s/Music/Guest Artist/06 - Track.m4a", root);
        write_file_bytes(fm4a, m4a, q);

        { int rc = ls_sync(&o, mem, 2u << 20, &r);
          if (rc != 0) { fprintf(stderr, "multi-format sync failed rc=%d msg='%s'\n", rc, r.msg); assert(rc == 0); } }
        assert(r.wrote == 1 && r.verified == 1 && r.added == 4 && r.flacs == 5 && r.tracks == 6);

        FILE *dbf2 = fopen(dbp, "rb");
        assert(dbf2 != NULL);
        fseek(dbf2, 0, SEEK_END);
        long dbsz2 = ftell(dbf2);
        fseek(dbf2, 0, SEEK_SET);
        uint8_t *dbbytes2 = malloc((size_t)dbsz2);
        assert(fread(dbbytes2, 1, (size_t)dbsz2, dbf2) == (size_t)dbsz2);
        fclose(dbf2);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 1, "MP3 Drag Song") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 6, "MPEG audio file") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 1, "WAV Track") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 6, "WAV audio file") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 1, "AIFF Track") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 6, "AIFF audio file") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 1, "ALAC Drag Song") == 1);
        assert(find_mhod_ascii(dbbytes2, (size_t)dbsz2, 6, "Apple Lossless audio file") == 1);
        free(dbbytes2);
    }

    /* Cleanup temp tree */
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    assert(system(cmd) == 0);
    free(mem);
    printf("PASS test_libsync_lifecycle (signed=%d)\n", signed_mode);
}

/* Minimal valid 16x16 baseline solid-orange JPEG (YUV 4:4:4) generated programmatically via ffmpeg/python?
 * Even simpler: encode a valid 8x8 solid-gray baseline JPEG right in a tiny const byte array! */
static const uint8_t tiny_jpeg[] = {
    0xff,0xd8, 0xff,0xe0, 0x00,0x10, 'J','F','I','F',0x00, 0x01,0x01, 0x00, 0x00,0x01, 0x00,0x01, 0x00,0x00,
    /* DQT table 0 (all 1s) */
    0xff,0xdb, 0x00,0x43, 0x00,
    1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,
    /* SOF0: 8-bit, 8x8, 1 component (grayscale) */
    0xff,0xc0, 0x00,0x0b, 0x08, 0x00,0x08, 0x00,0x08, 0x01, 0x01,0x11,0x00,
    /* DHT DC table 0: symbol 0 (code 0, len 1), symbol 6 (code 10, len 2) */
    0xff,0xc4, 0x00,0x15, 0x00,
    1,1,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0x00, 0x06,
    /* DHT AC table 0: symbol 0x00 EOB (code 0, len 1) */
    0xff,0xc4, 0x00,0x14, 0x10,
    1,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0x00,
    /* SOS: 1 component, DC=0, AC=0 */
    0xff,0xda, 0x00,0x08, 0x01, 0x01,0x00, 0x00,0x3f,0x00,
    /* Scan bits: DC sym=6 (bits '10') + 6-bit value +63 ('111111') -> +63*1/8 -> bright gray,
     * AC EOB ('0'), pad 1s: 10 111111 0 1111111 -> 0xbf, 0x7f */
    0xbf, 0x7f,
    0xff,0xd9
};

struct mem_rd {
    const uint8_t *p;
    int len, pos;
};

static int mem_read_cb(void *ctx, void *buf, int n)
{
    struct mem_rd *m = ctx;
    int k = m->len - m->pos;
    if (k > n) k = n;
    if (k > 0) {
        if (buf) memcpy(buf, m->p + m->pos, (size_t)k);
        m->pos += k;
    }
    return k;
}

static int mem_skip_cb(void *ctx, int n)
{
    return mem_read_cb(ctx, NULL, n) == n ? 0 : 1;
}

static void test_jpeg_decoders(void)
{
    const int w = 55, h = 55, stride = 112;
    uint8_t out_rb[55 * 112];
    uint16_t out_tj[55 * 55];
    uint32_t work_sz = RBJPEG_WORK_SIZE_FOR(w, 1024);
    void *work_rb = malloc(work_sz);
    void *work_tj = malloc(9800);
    uint32_t *acc = calloc((size_t)(w * h * 4), sizeof(uint32_t));
    assert(work_rb && work_tj && acc);

    /* Test rbjpeg with blue-noise dithering enabled */
    dither565 = 1;
    memset(out_rb, 0xaa, sizeof out_rb);
    assert(rbjpeg_decode(tiny_jpeg, (uint32_t)sizeof tiny_jpeg, w, h, stride,
                         out_rb, work_rb, work_sz) == 0);
    /* Verify non-black pixels and zeroed stride padding */
    uint16_t px0 = (uint16_t)(out_rb[0] | (out_rb[1] << 8));
    assert(px0 != 0 && px0 != 0xaaaa);
    assert(out_rb[w * 2] == 0 && out_rb[w * 2 + 1] == 0);

    /* Test TJpgDec cover_decode fallback */
    struct mem_rd mr = { tiny_jpeg, (int)sizeof tiny_jpeg, 0 };
    dither565 = 0;
    assert(cover_decode(mem_read_cb, mem_skip_cb, &mr, w, h, out_tj, work_tj, acc) == 0);
    assert(out_tj[0] != 0);

    free(work_rb);
    free(work_tj);
    free(acc);
    printf("PASS test_jpeg_decoders\n");
}

/* Build a large signed N-track iTunesDB (~6 MiB for 5075 tracks) and verify that
 * streaming build_db() succeeds when scratch RAM is much smaller than 2 * db_size. */
static void test_streaming_tight_ram(void)
{
    const uint32_t N = 5075;
    char root[] = "/tmp/foldersync-large-XXXXXX";
    char p[512], dbp[512], flac_p[512];
    uint8_t fwid[8] = { 0x00, 0x0a, 0x27, 0x00, 0x99, 0x88, 0x77, 0x66 };
    struct ls_opts o;
    struct ls_result r;

    assert(mkdtemp(root) != NULL);
    snprintf(p, sizeof p, "%s/iPod_Control", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/iPod_Control/iTunes", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data/Extensions", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Revision/Data/Extensions/foldersync", root); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/Music", root); mkdir(p, 0755);

    /* Allocate generous host buffer to synthesize a realistic 5,075-track signed iTunesDB. */
    size_t cap = 10u << 20;
    uint8_t *db = calloc(1, cap);
    assert(db != NULL);
    size_t pos = 0;

    memcpy(db, "mhbd", 4);
    put32(db + 4, 0xf4);
    put32(db + 12, 1);
    put32(db + 16, 0x19);
    put32(db + 20, 4); /* mhsd 1, 4, 2, 3 */
    put32(db + 0x24, 0x11223344u);
    put32(db + 0x28, 0x55667788u);
    put16(db + 0x30, 1);
    pos = 0xf4;

    /* mhsd 1: N stock tracks */
    size_t s1 = pos;
    memcpy(db + pos, "mhsd", 4);
    put32(db + pos + 4, 0x60);
    put32(db + pos + 12, 1);
    pos += 0x60;
    memcpy(db + pos, "mhlt", 4);
    put32(db + pos + 4, 92);
    put32(db + pos + 8, N);
    pos += 92;
    for (uint32_t k = 0; k < N; k++) {
        char title[48], artist[48], album[48], loc[64];
        size_t trk = pos;
        uint32_t tid = 100u + k;
        uint32_t aid = 1u + (k % 200u);
        snprintf(title, sizeof title, "Stock Track %04u", (unsigned)k);
        snprintf(artist, sizeof artist, "Artist %03u", (unsigned)(k % 100u));
        snprintf(album, sizeof album, "Album %03u", (unsigned)(k % 200u));
        snprintf(loc, sizeof loc, ":iPod_Control:Music:F%02u:T%04u.m4a",
                 (unsigned)(k % 50u), (unsigned)k);
        memcpy(db + pos, "mhit", 4);
        put32(db + pos + 4, 0x270);
        put32(db + pos + 12, 4);
        put32(db + pos + 16, tid);
        put32(db + pos + 20, 1);
        put32(db + pos + 24, 0x4d344120u); /* 'M4A ' */
        put32(db + pos + 0x70, 0xaa000000u + k + 1u);
        put32(db + pos + 0x120, aid);
        pos += 0x270;
        pos += append_mhod_utf16(db + pos, 1, title);
        pos += append_mhod_utf16(db + pos, 4, artist);
        pos += append_mhod_utf16(db + pos, 3, album);
        pos += append_mhod_utf16(db + pos, 2, loc);
        put32(db + trk + 8, (uint32_t)(pos - trk));
    }
    put32(db + s1 + 8, (uint32_t)(pos - s1));

    /* mhsd 4: 200 albums */
    size_t s4 = pos;
    memcpy(db + pos, "mhsd", 4);
    put32(db + pos + 4, 0x60);
    put32(db + pos + 12, 4);
    pos += 0x60;
    memcpy(db + pos, "mhla", 4);
    put32(db + pos + 4, 0x5c);
    put32(db + pos + 8, 200);
    pos += 0x5c;
    for (uint32_t a = 0; a < 200; a++) {
        char album[48];
        size_t mhia = pos;
        snprintf(album, sizeof album, "Album %03u", (unsigned)a);
        memcpy(db + pos, "mhia", 4);
        put32(db + pos + 4, 88);
        put32(db + pos + 12, 1);
        put32(db + pos + 16, a + 1u);
        put32(db + pos + 20, 0xbb000000u + a + 1u);
        put32(db + pos + 28, 2);
        pos += 88;
        pos += append_mhod_utf16(db + pos, 200, album);
        put32(db + mhia + 8, (uint32_t)(pos - mhia));
    }
    put32(db + s4 + 8, (uint32_t)(pos - s4));

    /* mhsd 2 and 3: master playlist referencing all N tracks */
    for (uint32_t stype = 2; stype <= 3; stype++) {
        size_t sp = pos;
        memcpy(db + pos, "mhsd", 4);
        put32(db + pos + 4, 0x60);
        put32(db + pos + 12, stype);
        pos += 0x60;
        memcpy(db + pos, "mhlp", 4);
        put32(db + pos + 4, 92);
        put32(db + pos + 8, 1);
        pos += 92;
        size_t mhyp = pos;
        memcpy(db + pos, "mhyp", 4);
        put32(db + pos + 4, 108);
        put32(db + pos + 12, 1);
        put32(db + pos + 16, N);
        db[pos + 20] = 1;
        put32(db + pos + 0x1c, 0x1000u + stype);
        pos += 108;
        pos += append_mhod_utf16(db + pos, 1, "iPod");
        for (uint32_t k = 0; k < N; k++) {
            size_t mhip = pos;
            uint32_t iid = 10000u + k;
            memcpy(db + pos, "mhip", 4);
            put32(db + pos + 4, 76);
            put32(db + pos + 12, 1);
            put32(db + pos + 20, iid);
            put32(db + pos + 24, 100u + k);
            pos += 76;
            memcpy(db + pos, "mhod", 4);
            put32(db + pos + 4, 24);
            put32(db + pos + 8, 44);
            put32(db + pos + 12, 100);
            put32(db + pos + 24, iid);
            pos += 44;
            put32(db + mhip + 8, (uint32_t)(pos - mhip));
        }
        put32(db + mhyp + 8, (uint32_t)(pos - mhyp));
        put32(db + sp + 8, (uint32_t)(pos - sp));
    }

    assert(pos < cap);
    put32(db + 8, (uint32_t)pos);
    ls_hash58(fwid, db, (uint32_t)pos, db + 0x58);

    snprintf(dbp, sizeof dbp, "%s/iPod_Control/iTunes/iTunesDB", root);
    write_file_bytes(dbp, db, pos);
    free(db);

    /* Add 1 FLAC under /Music (reproducing the exact 5075 + 1 hardware scenario). */
    snprintf(flac_p, sizeof flac_p, "%s/Music/New Drag Track.flac", root);
    const char *tags[] = {
        "TITLE=New Drag Track",
        "ARTIST=Hardware Artist",
        "ALBUM=Hardware Album",
        "TRACKNUMBER=1/1",
    };
    write_flac_with_tags(flac_p, 44100, 44100 * 30, tags, 4);

    /* Give ls_sync ONLY db_size + 1.5 MiB (impossible to hold both DB and O in RAM). */
    size_t tight_mem = pos + (1536u << 10);
    void *mem = malloc(tight_mem);
    assert(mem != NULL);

    memset(&o, 0, sizeof o);
    o.root = root;
    memcpy(o.fwid, fwid, 8);
    o.now = 1700000100u;
    memcpy(o.seed, fwid, 8);

    int rc = ls_sync(&o, mem, tight_mem, &r);
    if (rc != 0) {
        fprintf(stderr, "tight-RAM sync failed rc=%d msg='%s' (db=%zu mem=%zu)\n",
                rc, r.msg, pos, tight_mem);
        assert(rc == 0);
    }
    assert(r.wrote == 1 && r.verified == 1 && r.added == 1 && r.flacs == 1 && r.tracks == (int)(N + 1));
    free(mem);

    /* Read the streamed iTunesDB back from disk and run full schema + hash58 ls_verify(). */
    FILE *dbf = fopen(dbp, "rb");
    assert(dbf != NULL);
    fseek(dbf, 0, SEEK_END);
    long out_sz = ftell(dbf);
    fseek(dbf, 0, SEEK_SET);
    uint8_t *out_db = malloc((size_t)out_sz);
    assert(out_db != NULL);
    assert(fread(out_db, 1, (size_t)out_sz, dbf) == (size_t)out_sz);
    fclose(dbf);

    size_t vsz = 2u << 20;
    void *vmem_buf = malloc(vsz);
    char vmsg[128] = { 0 };
    assert(vmem_buf != NULL);
    int vrc = ls_verify(out_db, (uint32_t)out_sz, fwid, 1, 0, 0, vmem_buf, vsz, vmsg, sizeof vmsg);
    if (vrc != 0) {
        fprintf(stderr, "ls_verify failed on streamed 5076-track DB: '%s'\n", vmsg);
        assert(vrc == 0);
    }
    assert(find_mhod_ascii(out_db, (size_t)out_sz, 1, "New Drag Track") == 1);
    free(vmem_buf);
    free(out_db);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    assert(system(cmd) == 0);
    printf("PASS test_streaming_tight_ram (input=%zu B, output=%ld B, mem=%zu B)\n",
           pos, out_sz, tight_mem);
}

int main(void)
{
    test_loc_len_utf8();
    test_libsync_lifecycle(1);
    test_libsync_lifecycle(0);
    test_streaming_tight_ram();
    test_jpeg_decoders();
    printf("ALL FOLDERSYNC HOST TESTS PASSED\n");
    return 0;
}
