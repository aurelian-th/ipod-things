/* SPDX-License-Identifier: GPL-3.0-only */

/* Clones Apple's Artists screen and default layout under disjoint resource IDs
 * with the status bar title rebound to "Album Artists", and temporarily
 * exposes RES_MediaLists_Artists_Screen while core_bindings attaches
 * RV_MENU_ARTIST_CONTEXT rows. */

#include "screen.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include <stddef.h>
#include <stdint.h>

enum {
    STRING_ID = 0x0cf80004u,
    SOURCE_ID = 0x0cf80005u,
    CLONE_ID_BASE = 0x0cf80010u,
    STATIC_STRING_SERVICE = 0x80u,
    SCRATCH_BYTES = 4096u,
};

struct block_writer {
    uint8_t *out;
    uint32_t at;
    uint32_t cap;
};

static uint32_t word_at(const uint8_t *p, uint32_t offset)
{
    return (uint32_t)p[offset] | ((uint32_t)p[offset + 1] << 8) |
           ((uint32_t)p[offset + 2] << 16) | ((uint32_t)p[offset + 3] << 24);
}

static void put_word(uint8_t *p, uint32_t value)
{
    for (unsigned b = 0; b < 4; b++)
        p[b] = (uint8_t)(value >> (8 * b));
}

static uint32_t blocks_count(const uint8_t *list, uint32_t total_bytes)
{
    return total_bytes >= 4 ? word_at(list, 0) : 0;
}

static int block_at(const uint8_t *list, uint32_t total_bytes, uint32_t index,
                    const uint8_t **data, uint32_t *bytes, uint32_t *kind)
{
    uint32_t count = blocks_count(list, total_bytes);
    if (index >= count)
        return 0;
    uint32_t pos = 4;
    for (uint32_t i = 0; i <= index; i++) {
        if (pos + 8 > total_bytes)
            return 0;
        uint32_t b = word_at(list, pos), k = word_at(list, pos + 4);
        if (pos + 8 + b > total_bytes)
            return 0;
        if (i == index) {
            *data = list + pos + 8;
            *bytes = b;
            *kind = k;
            return 1;
        }
        pos += 8 + ((b + 3u) & ~3u);
    }
    return 0;
}

static void write_bytes(struct block_writer *w, const void *src, uint32_t n)
{
    if (w->out && w->at + n <= w->cap) {
        const uint8_t *s = src;
        for (uint32_t i = 0; i < n; i++)
            w->out[w->at + i] = s[i];
    }
    w->at += n;
}

static void write_word(struct block_writer *w, uint32_t v)
{
    uint8_t buf[4];
    put_word(buf, v);
    write_bytes(w, buf, 4);
}

static uint32_t write_block_begin(struct block_writer *w, uint32_t kind)
{
    uint32_t begin = w->at;
    write_word(w, 0);
    write_word(w, kind);
    return begin;
}

static void write_block_end(struct block_writer *w, uint32_t begin)
{
    uint32_t bytes = w->at - begin - 8;
    if (w->out && begin + 4 <= w->cap)
        put_word(w->out + begin, bytes);
    while (w->at % 4)
        write_bytes(w, "", 1);
}

uint32_t screen_build_sorc(uint8_t out[24], uint32_t string_id)
{
    put_word(out + 0, 1);
    put_word(out + 4, 12);
    put_word(out + 8, Resource_SORC);
    put_word(out + 12, STATIC_STRING_SERVICE);
    put_word(out + 16, string_id);
    put_word(out + 20, SourceDestination_Title);
    return 24;
}

uint32_t screen_rebind_vcvs(const uint8_t *vcvs, uint32_t bytes, uint32_t view_kind,
                            uint32_t sorc_id, uint8_t *out, uint32_t cap)
{
    uint32_t count = blocks_count(vcvs, bytes);
    struct block_writer w = {out, 0, cap};
    int changed = 0;
    write_word(&w, count);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *vdata = NULL;
        uint32_t vbytes = 0, vkind = 0;
        if (!block_at(vcvs, bytes, i, &vdata, &vbytes, &vkind))
            return 0;
        uint32_t vb = write_block_begin(&w, vkind);
        if (vkind != view_kind) {
            write_bytes(&w, vdata, vbytes);
            write_block_end(&w, vb);
            continue;
        }
        uint32_t ocount = blocks_count(vdata, vbytes);
        write_word(&w, ocount);
        for (uint32_t o = 0; o < ocount; o++) {
            const uint8_t *odata = NULL;
            uint32_t obytes = 0, okind = 0;
            if (!block_at(vdata, vbytes, o, &odata, &obytes, &okind))
                return 0;
            uint32_t ob = write_block_begin(&w, okind);
            if (okind == Resource_SORC && obytes == 4) {
                write_word(&w, sorc_id);
                changed = 1;
            } else {
                write_bytes(&w, odata, obytes);
            }
            write_block_end(&w, ob);
        }
        write_block_end(&w, vb);
    }
    if (!changed || (out && w.at > cap))
        return 0;
    return w.at;
}

int screen_rewrite_slst(const uint8_t *slst, uint32_t bytes, uint32_t layout_id, uint8_t *out,
                        uint32_t cap)
{
    if (!slst || bytes < 16 || bytes > cap)
        return 0;
    for (uint32_t i = 0; i < bytes; i++)
        out[i] = slst[i];
    put_word(out + 12, layout_id);
    return 1;
}

static int screen_ready;

int screen_ensure(void)
{
    if (screen_ready)
        return 1;
    void *bank = UI_GetResourceBank();
    if (!bank)
        return 0;

    static const char title[] = "Album Artists";
    uint8_t sorc[24];
    screen_build_sorc(sorc, STRING_ID);
    ResourceBank_SetResource(bank, Resource_String, STRING_ID, title, sizeof title);
    ResourceBank_SetResource(bank, Resource_SORC, SOURCE_ID, sorc, sizeof sorc);

    uint32_t slyt_bytes = 0, sevt_bytes = 0, scst_bytes = 0, slst_bytes = 0, cevt_bytes = 0;
    const uint8_t *slyt = ResourceBank_GetResource(bank, Resource_SLyt,
                                                   RES_MediaLists_Artists_Screen_Default,
                                                   &slyt_bytes);
    const void *sevt = ResourceBank_GetResource(bank, Resource_SEVT,
                                                RES_MediaLists_Artists_Screen_Default, &sevt_bytes);
    const void *scst = ResourceBank_GetResource(bank, Resource_SCST,
                                                RES_MediaLists_Artists_Screen, &scst_bytes);
    const uint8_t *slst = ResourceBank_GetResource(bank, Resource_SLst,
                                                   RES_MediaLists_Artists_Screen, &slst_bytes);
    const void *cevt = ResourceBank_GetResource(bank, Resource_CEVT,
                                                RES_MediaLists_Artists_Screen, &cevt_bytes);
    if (!slyt || !sevt || !scst || !slst || !cevt || slyt_bytes > SCRATCH_BYTES)
        return 0;

    uint8_t *scratch = api->alloc(self, SCRATCH_BYTES);
    if (!scratch)
        return 0;

    uint32_t ok = 1, next_id = CLONE_ID_BASE;
    uint8_t *layout_copy = scratch;
    for (uint32_t i = 0; i < slyt_bytes; i++)
        layout_copy[i] = slyt[i];

    uint32_t lists = blocks_count(layout_copy, slyt_bytes);
    for (uint32_t l = 0; l < lists && ok; l++) {
        const uint8_t *ldata = NULL;
        uint32_t lbytes = 0, lkind = 0;
        if (!block_at(layout_copy, slyt_bytes, l, &ldata, &lbytes, &lkind) || lbytes < 4) {
            ok = 0;
            break;
        }
        uint32_t ssin_id = word_at(ldata, 0), ssin_bytes = 0;
        const uint8_t *ssin = ResourceBank_GetResource(bank, Resource_SSin, ssin_id, &ssin_bytes);
        if (!ssin || slyt_bytes + ssin_bytes > SCRATCH_BYTES) {
            ok = 0;
            break;
        }
        uint8_t *ssin_copy = scratch + slyt_bytes;
        for (uint32_t i = 0; i < ssin_bytes; i++)
            ssin_copy[i] = ssin[i];

        uint32_t inst_count = blocks_count(ssin_copy, ssin_bytes);
        for (uint32_t n = 0; n < inst_count && ok; n++) {
            const uint8_t *idata = NULL;
            uint32_t ibytes = 0, ikind = 0;
            if (!block_at(ssin_copy, ssin_bytes, n, &idata, &ibytes, &ikind) ||
                ibytes < SsinInstance_template + 4) {
                ok = 0;
                break;
            }
            uint8_t *words = (uint8_t *)(uintptr_t)idata;
            if (word_at(words, SsinInstance_template) != RES_StatusBarWhite_Template)
                continue;
            uint32_t vcvs_id = word_at(words, SsinInstance_view_bindings), vcvs_bytes = 0;
            const uint8_t *vcvs =
                vcvs_id ? ResourceBank_GetResource(bank, Resource_VCvs, vcvs_id, &vcvs_bytes)
                        : NULL;
            if (!vcvs)
                continue;
            uint8_t *out = scratch + slyt_bytes + ssin_bytes;
            uint32_t avail = SCRATCH_BYTES - (slyt_bytes + ssin_bytes);
            uint32_t new_bytes =
                screen_rebind_vcvs(vcvs, vcvs_bytes, RES_StatusBarWhite_Text, SOURCE_ID, out, avail);
            if (!new_bytes) {
                ok = 0;
                break;
            }
            uint32_t new_vcvs = next_id++;
            ResourceBank_SetResource(bank, Resource_VCvs, new_vcvs, out, new_bytes);
            uint32_t vcrv_bytes = 0;
            const void *vcrv = ResourceBank_GetResource(bank, Resource_VCrv, vcvs_id, &vcrv_bytes);
            if (vcrv)
                ResourceBank_SetResource(bank, Resource_VCrv, new_vcvs, vcrv, vcrv_bytes);
            put_word(words + SsinInstance_view_bindings, new_vcvs);
        }
        uint32_t new_ssin = next_id++;
        ResourceBank_SetResource(bank, Resource_SSin, new_ssin, ssin_copy, ssin_bytes);
        put_word((uint8_t *)(uintptr_t)ldata, new_ssin);
    }

    if (ok && screen_rewrite_slst(slst, slst_bytes, ALBUM_ARTISTS_LAYOUT_ID,
                                  scratch + slyt_bytes, SCRATCH_BYTES - slyt_bytes)) {
        ResourceBank_SetResource(bank, Resource_SLyt, ALBUM_ARTISTS_LAYOUT_ID, layout_copy,
                                 slyt_bytes);
        ResourceBank_SetResource(bank, Resource_SEVT, ALBUM_ARTISTS_LAYOUT_ID, sevt, sevt_bytes);
        ResourceBank_SetResource(bank, Resource_SCST, ALBUM_ARTISTS_SCREEN_ID, scst, scst_bytes);
        ResourceBank_SetResource(bank, Resource_CEVT, ALBUM_ARTISTS_SCREEN_ID, cevt, cevt_bytes);
        ResourceBank_SetResource(bank, Resource_SLst, ALBUM_ARTISTS_SCREEN_ID,
                                 scratch + slyt_bytes, slst_bytes);
        screen_ready = 1;
    }

    api->free(self, scratch);
    return screen_ready;
}

uint32_t screen_load_layout_events(uint32_t layout_arg, const void *next)
{
    void *layout = (void *)(uintptr_t)layout_arg;
    void *scr = layout ? RV_FIELD(layout, Layout_screen, void *) : NULL;
    int ours = scr && RV_FIELD(scr, LayoutScreen_id, uint32_t) == ALBUM_ARTISTS_SCREEN_ID;
    if (ours)
        RV_FIELD(scr, LayoutScreen_id, uint32_t) = RES_MediaLists_Artists_Screen;
    uint32_t result = api->hook_next(next, layout_arg, 0, 0, 0, 0, 0);
    if (ours)
        RV_FIELD(scr, LayoutScreen_id, uint32_t) = ALBUM_ARTISTS_SCREEN_ID;
    return result;
}
