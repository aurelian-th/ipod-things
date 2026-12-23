/* SPDX-License-Identifier: GPL-3.0-only */

/* Phase 3 native ARMv5TE 2.5D vertical-strip Cover Flow renderer.
 *
 * Replaces Apple's software OpenGL ES 1.1 rasterizer in CoverFlowView_RenderFrame
 * with a direct RGB565 vertical-strip renderer reading Apple's existing GL texture
 * buffers (zero extra RAM). Falls back to stock GLES whenever any visible cover
 * is tilted on X/Z or uses an unsupported track list texture. */

#include "coverflow_fast.h"
#include "hooks/sites.h"
#include "osos-2.0.5.h"
#include "patch.h"
#include "power_gov.h"
#include "rv_api.h"
#include <stddef.h>
#include <stdint.h>

#define CF_FB_W 320
#define CF_FB_H 240
#define CF_HALF_SIZE 35 /* world units; 0x230000 in 16.16 */
#define CF_MAX_STACK 24

struct gl_tex_level0 {
    const uint16_t *pixels;
    uint32_t log2_w;
    uint32_t log2_h;
};

static uint8_t cf_fast_enabled;
static uint8_t cf_hook_bound;
static struct core_cf_fast_stats cf_stats;
static rv_extension_handle cf_bg_owner;
static rv_coverflow_bg_fn cf_bg_painter;
static rv_extension_handle cf_round_owner;
static uint8_t cf_corner_radius; /* 0..31 in 128-texel units */
static uint8_t cf_hide_refl;     /* 1 to omit rectangular pre-baked reflection */
static uint8_t cf_corner_inset[32];

static void rebuild_corner_table(uint8_t r)
{
    for (uint32_t i = 0; i < 32u; i++) {
        if (i >= r) {
            cf_corner_inset[i] = 0;
            continue;
        }
        uint32_t dx = (uint32_t)r - i;
        uint32_t sq = (uint32_t)r * (uint32_t)r - dx * dx;
        uint32_t s = 0;
        while ((s + 1u) * (s + 1u) <= sq)
            s++;
        cf_corner_inset[i] = (uint8_t)(r - s);
    }
}

static int32_t prop_val(const void *renderer, uint32_t prop_off)
{
    const void *prop = RV_FIELD(renderer, prop_off, const void *);
    if (!prop)
        return 0;
    return *(const int32_t *)((const uint8_t *)prop + 4);
}

static const struct gl_tex_level0 *lookup_gl_tex(void *tex_map, const void *gl_tex_obj)
{
    if (!gl_tex_obj)
        return NULL;
    uint32_t tex_id = *(const uint32_t *)gl_tex_obj;
    if (!tex_id)
        return NULL;
    const struct gl_tex_level0 *lvl =
        (const struct gl_tex_level0 *)GL_FindTexture(tex_map, tex_id);
    if (!lvl || !lvl->pixels || lvl->log2_w > 10u || lvl->log2_h > 10u)
        return NULL;
    return lvl;
}

PATCH_ARM static void fast_clear_fb(uint16_t *fb, uint32_t fill32)
{
    uint32_t *p = (uint32_t *)fb;
    uint32_t *end = p + (CF_FB_W * CF_FB_H) / 2;
    while (p < end) {
        p[0] = fill32;
        p[1] = fill32;
        p[2] = fill32;
        p[3] = fill32;
        p[4] = fill32;
        p[5] = fill32;
        p[6] = fill32;
        p[7] = fill32;
        p += 8;
    }
}

PATCH_ARM static void draw_vertical_strip(uint16_t *fb, int32_t sx, int32_t y_top, int32_t y_bot,
                                          const uint16_t *tex, uint32_t tex_w, uint32_t tex_h,
                                          uint32_t u_col, uint32_t corner_inset)
{
    int32_t h = y_bot - y_top;
    if (h <= 0)
        return;

    int32_t y0 = y_top < 0 ? 0 : y_top;
    int32_t y1 = y_bot > CF_FB_H ? CF_FB_H : y_bot;
    if (y0 >= y1)
        return;

    uint32_t dv = (tex_h << 16) / (uint32_t)h;
    uint32_t v = (uint32_t)(y0 - y_top) * dv;
    uint16_t *dst = fb + y0 * CF_FB_W + sx;
    const uint16_t *col_base = tex + u_col;

    if (corner_inset == 0u) {
        for (int32_t y = y0; y < y1; y++) {
            uint32_t ty = v >> 16;
            if (ty >= tex_h)
                ty = tex_h - 1u;
            *dst = col_base[ty * tex_w];
            dst += CF_FB_W;
            v += dv;
        }
        return;
    }

    uint32_t ty_hi = tex_h > corner_inset ? tex_h - corner_inset : 0u;
    for (int32_t y = y0; y < y1; y++) {
        uint32_t ty = v >> 16;
        if (ty >= tex_h)
            ty = tex_h - 1u;
        if (ty >= corner_inset && ty < ty_hi) {
            uint16_t px = col_base[ty * tex_w];
            if (ty == corner_inset || ty + 1u == ty_hi)
                *dst = (uint16_t)(((px & 0xf7deu) + (*dst & 0xf7deu)) >> 1);
            else
                *dst = px;
        }
        dst += CF_FB_W;
        v += dv;
    }
}

struct proj_edge {
    int32_t sx;
    int32_t sy_top;
    int32_t sy_mid;
    int32_t sy_bot;
    int32_t q; /* scaled 1/w for perspective-correct u */
};

static int project_edge(const int32_t *P, int32_t wx, int32_t wy_top, int32_t wy_mid,
                        int32_t wy_bot, int32_t wz, struct proj_edge *out)
{
    /* Column-major 16.16 MVP matrix P[16]. Apple's Cover Flow projection has
     * negative clip_w (cw = z - 160 < 0) with negated p0/p5; flip signs so cw > 0. */
    int64_t cw = (((int64_t)P[3] * wx + (int64_t)P[7] * wy_mid + (int64_t)P[11] * wz) >> 16) + P[15];
    int64_t cx = (((int64_t)P[0] * wx + (int64_t)P[4] * wy_mid + (int64_t)P[8] * wz) >> 16) + P[12];
    int64_t cy_t = (((int64_t)P[1] * wx + (int64_t)P[5] * wy_top + (int64_t)P[9] * wz) >> 16) + P[13];
    int64_t cy_m = (((int64_t)P[1] * wx + (int64_t)P[5] * wy_mid + (int64_t)P[9] * wz) >> 16) + P[13];
    int64_t cy_b = (((int64_t)P[1] * wx + (int64_t)P[5] * wy_bot + (int64_t)P[9] * wz) >> 16) + P[13];

    if (cw < 0) {
        cw = -cw;
        cx = -cx;
        cy_t = -cy_t;
        cy_m = -cy_m;
        cy_b = -cy_b;
    }
    if (cw <= 0x1000)
        return 0;

    out->sx = 160 + (int32_t)((cx * 160) / cw);
    out->sy_top = 102 - (int32_t)((cy_t * 120) / cw);
    out->sy_mid = 102 - (int32_t)((cy_m * 120) / cw);
    out->sy_bot = 102 - (int32_t)((cy_b * 120) / cw);
    out->q = (int32_t)((1LL << 40) / cw);
    if (out->q <= 0)
        out->q = 1;
    return 1;
}

/* The opened album is a mirrored 256 px RGB565 texture. Only its top
 * 213 rows are visible below the title bar. Sample at native resolution so
 * text, scroll offsets and the selection line stay on the same pixels. */
static void draw_track_list(uint16_t *fb, const uint16_t *pixels)
{
    enum { width = 256, top = 27, height = CF_FB_H - top, left = (CF_FB_W - width) / 2 };
    for (unsigned y = 0; y < height; y++) {
        unsigned edge = y < height / 2 ? y : height - 1 - y;
        unsigned inset = edge < cf_corner_radius ? cf_corner_inset[edge] : 0;
        uint16_t *row = fb + (y + top) * CF_FB_W + left;
        for (unsigned x = inset; x < width - inset; x++) {
            unsigned px = pixels[y * width + width - 1 - x];
            /* Keep three quarters of the text layer and a quarter of
             * the album wash. Mask the low bits to avoid channel bleed. */
            unsigned mid = ((px & 0xf7deu) + (row[x] & 0xf7deu)) >> 1;
            row[x] = (uint16_t)(((mid & 0xf7deu) + (px & 0xf7deu)) >> 1);
        }
    }
}

static int draw_cover(uint16_t *fb, void *tex_map, const int32_t *P, const void *cover)
{
    const void *renderer = RV_FIELD(cover, CoverFlowCover_renderer, const void *);
    if (!renderer)
        return 0;

    const struct gl_tex_level0 *tex =
        lookup_gl_tex(tex_map, RV_FIELD(renderer, CoverFlowTexture_gl_tex, const void *));
    if (!tex)
        return 0;
    const struct gl_tex_level0 *refl =
        lookup_gl_tex(tex_map, RV_FIELD(renderer, CoverFlowTexture_gl_refl, const void *));

    int32_t cx = prop_val(renderer, CoverFlowTexture_prop_x);
    int32_t cy = prop_val(renderer, CoverFlowTexture_prop_y);
    int32_t cz = prop_val(renderer, CoverFlowTexture_prop_z);
    int32_t ry = prop_val(renderer, CoverFlowTexture_prop_ry);
    cf_stats.last_cz = cz;
    cf_stats.last_cw = (int32_t)((((int64_t)P[3] * cx + (int64_t)P[7] * cy + (int64_t)P[11] * cz) >> 16) + P[15]);

    int32_t cos_y = ry ? Fixed_Cos(ry) : 0x10000;
    int32_t sin_y = ry ? Fixed_Sin(ry) : 0;

    int32_t ux = cos_y * CF_HALF_SIZE;
    int32_t uz = sin_y * CF_HALF_SIZE;

    int32_t wy_top = cy + (CF_HALF_SIZE << 16);
    int32_t wy_mid = cy - (CF_HALF_SIZE << 16);
    int32_t wy_bot = cy - ((CF_HALF_SIZE * 2) << 16);

    /* Apple's Cover Flow projection maps world +X to screen left and world -X
     * to screen right (cw < 0 with positive P[0]). In ArtworkRenderer_Draw,
     * v0/v2 (+ux, +uz) carry texture u = 0 and v1/v3 (-ux, -uz) carry u = 1. */
    struct proj_edge left, right;
    if (!project_edge(P, cx + ux, wy_top, wy_mid, wy_bot, cz + uz, &left))
        return 0;
    if (!project_edge(P, cx - ux, wy_top, wy_mid, wy_bot, cz - uz, &right))
        return 0;

    int flip_u = 0;
    if (right.sx < left.sx) {
        struct proj_edge tmp = left;
        left = right;
        right = tmp;
        flip_u = 1;
    }

    const void *back = RV_FIELD(renderer, CoverFlowTexture_gl_back_tex, const void *);
    /* RetailOS parks the closed face at 180 degrees and the open
     * track list at 360. Keep the flipping card centered vertically toward the
     * [27..240] backside slot instead of letting cy zoom shoot into the ceiling. */
    if (back) {
        if (left.sy_top < 27)
            left.sy_top = 27;
        if (right.sy_top < 27)
            right.sy_top = 27;
        if (cos_y > 0) {
            tex = lookup_gl_tex(tex_map, back);
            if (!tex)
                return 0;
            if (ry == (360 << 16) || ry == 0) {
                draw_track_list(fb, tex->pixels);
                return 1;
            }
            int32_t w_flip = cos_y > 0x10000 ? 0x10000 : cos_y;
            left.sy_top += (int32_t)(((int64_t)(27 - left.sy_top) * w_flip) >> 16);
            right.sy_top += (int32_t)(((int64_t)(27 - right.sy_top) * w_flip) >> 16);
            left.sy_mid += (int32_t)(((int64_t)(240 - left.sy_mid) * w_flip) >> 16);
            right.sy_mid += (int32_t)(((int64_t)(240 - right.sy_mid) * w_flip) >> 16);
            flip_u = 1;
        }
        refl = NULL;
    }

    int32_t span = right.sx - left.sx;
    if (span <= 0)
        return 0;
    if (right.sx < 0 || left.sx >= CF_FB_W)
        return 0;

    int32_t sx0 = left.sx < 0 ? 0 : left.sx;
    int32_t sx1 = right.sx > CF_FB_W ? CF_FB_W : right.sx;

    uint32_t tex_w = 1u << tex->log2_w;
    uint32_t tex_h = 1u << tex->log2_h;
    uint32_t refl_w = refl ? (1u << refl->log2_w) : 0;
    uint32_t refl_h = refl ? (1u << refl->log2_h) : 0;

    int32_t dy_top = right.sy_top - left.sy_top;
    int32_t dy_mid = right.sy_mid - left.sy_mid;
    int32_t dy_bot = right.sy_bot - left.sy_bot;

    for (int32_t sx = sx0; sx < sx1; sx++) {
        int32_t t = sx - left.sx;
        int64_t denom = (int64_t)(span - t) * left.q + (int64_t)t * right.q;
        if (denom <= 0)
            continue;
        uint32_t u = (uint32_t)(((int64_t)t * right.q * (int64_t)(tex_w - 1u)) / denom);
        if (u >= tex_w)
            u = tex_w - 1u;
        if (flip_u)
            u = (tex_w - 1u) - u;

        int32_t yt = left.sy_top + (dy_top * t) / span;
        int32_t ym = left.sy_mid + (dy_mid * t) / span;
        int32_t yb = left.sy_bot + (dy_bot * t) / span;

        uint32_t inset = 0u;
        if (cf_corner_radius > 0u) {
            uint32_t u128 = (u << 7) / tex_w;
            if (u128 < cf_corner_radius)
                inset = ((uint32_t)cf_corner_inset[u128] * tex_h) >> 7;
            else if (u128 >= 128u - cf_corner_radius)
                inset = ((uint32_t)cf_corner_inset[127u - u128] * tex_h) >> 7;
        }

        draw_vertical_strip(fb, sx, yt, ym, tex->pixels, tex_w, tex_h, u, inset);
        if (refl && !cf_hide_refl) {
            uint32_t ru = (refl_w == tex_w) ? u : ((u * refl_w) / tex_w);
            draw_vertical_strip(fb, sx, ym, yb, refl->pixels, refl_w, refl_h, ru, 0u);
        }
    }
    return 1;
}

static int can_render_fast(void *head, void *tex_map)
{
    for (void *c = head; c; c = RV_FIELD(c, CoverFlowCover_next, void *)) {
        const void *r = RV_FIELD(c, CoverFlowCover_renderer, const void *);
        if (!r)
            continue;
        const void *back = RV_FIELD(r, CoverFlowTexture_gl_back_tex, const void *);
        if (back) {
            if (!cf_corner_radius || !cf_hide_refl)
                return 0;
            const struct gl_tex_level0 *tex = lookup_gl_tex(tex_map, back);
            if (!tex || tex->log2_w != 8 || tex->log2_h != 8)
                return 0;
        }
        if (prop_val(r, CoverFlowTexture_prop_rx) != 0 ||
            prop_val(r, CoverFlowTexture_prop_rz) != 0)
            return 0;
    }
    return 1;
}

static uint32_t gl_clear_rgb565_pair(const void *ctx)
{
    /* GLContext+GLContext_clear_color stores RGBA as 16.16 fixed values written
     * by glClearColorx (including appearance.rvx Dark Mode / theme overrides). */
    const int32_t *cc = (const int32_t *)((uintptr_t)ctx + GLContext_clear_color);
    int32_t r = cc[0] < 0 ? 0 : (cc[0] > 0x10000 ? 0x10000 : cc[0]);
    int32_t g = cc[1] < 0 ? 0 : (cc[1] > 0x10000 ? 0x10000 : cc[1]);
    int32_t b = cc[2] < 0 ? 0 : (cc[2] > 0x10000 ? 0x10000 : cc[2]);
    uint32_t r5 = (uint32_t)((r * 31 + 0x8000) >> 16);
    uint32_t g6 = (uint32_t)((g * 63 + 0x8000) >> 16);
    uint32_t b5 = (uint32_t)((b * 31 + 0x8000) >> 16);
    uint32_t p = (r5 << 11) | (g6 << 5) | b5;
    return p | (p << 16);
}

static uint32_t on_coverflow_render(uint32_t view_addr, const struct core_next *next)
{
    void *view = (void *)(uintptr_t)view_addr;
    if (!cf_fast_enabled || !view)
        return core_next_call(next, view_addr, 0, 0, 0);

    if (!RV_FIELD(view, CoverFlowView_active, uint8_t))
        return 0;

    core_power_gov_boost();

    void *ctx = GL_GetContext();
    if (!ctx)
        return core_next_call(next, view_addr, 0, 0, 0);

    uint16_t *fb = NULL;
    GL_GetBackbuffer(&fb);
    if (!fb)
        return core_next_call(next, view_addr, 0, 0, 0);

    const int32_t *P = (const int32_t *)((uintptr_t)ctx + GLContext_mvp);

    /* Match stock CoverFlowView_RenderFrame (0x081380c4..0x081380f4): expire
     * delay_flag once AnimationManager->now_ms passes delay_until so scrolling
     * resumes visible-cover recycling and artwork queueing immediately. */
    if (RV_FIELD(view, CoverFlowView_delay_flag, uint8_t)) {
        uint32_t now_ms =
            AnimationManager ? RV_FIELD(AnimationManager, AnimationManager_now_ms, uint32_t) : 0;
        if ((int32_t)(RV_FIELD(view, CoverFlowView_delay_until, uint32_t) - now_ms) < 0)
            RV_FIELD(view, CoverFlowView_delay_flag, uint8_t) = 0;
    } else {
        CoverFlowView_UpdateVisibleCovers(view);
    }

    void *head = RV_FIELD(view, CoverFlowView_scene_head, void *);
    void *tex_map = (void *)((uintptr_t)ctx + GLContext_tex_map);
    if (!head || !can_render_fast(head, tex_map))
        return core_next_call(next, view_addr, 0, 0, 0);

    cf_stats.last_p0 = P[0];
    cf_stats.last_p5 = P[5];
    cf_stats.last_p11 = P[11];
    cf_stats.last_p15 = P[15];

    uint32_t bg = gl_clear_rgb565_pair(ctx);

    /* Locate center cover (minimum |slot_offset|, normally slot_offset == 0). */
    void *center = head;
    uint32_t best_abs = 0xffffffffu;
    for (void *c = head; c; c = RV_FIELD(c, CoverFlowCover_next, void *)) {
        int32_t off = RV_FIELD(c, CoverFlowCover_slot_offset, int32_t);
        uint32_t a = (uint32_t)(off < 0 ? -off : off);
        if (a < best_abs) {
            best_abs = a;
            center = c;
            if (a == 0)
                break;
        }
    }

    int bg_painted = 0;
    if (cf_bg_painter) {
        const void *cr = center ? RV_FIELD(center, CoverFlowCover_renderer, const void *) : NULL;
        const struct gl_tex_level0 *ctex =
            cr ? lookup_gl_tex(tex_map, RV_FIELD(cr, CoverFlowTexture_gl_tex, const void *)) : NULL;
        bg_painted = cf_bg_painter(fb, ctex ? ctex->pixels : NULL,
                                   ctex ? (1u << ctex->log2_w) : 0u,
                                   ctex ? (1u << ctex->log2_h) : 0u, (uint16_t)(bg & 0xffffu),
                                   CoverFlow_LightBgFlag != 0);
    }
    if (!bg_painted)
        fast_clear_fb(fb, bg);

    uint32_t drawn = 0;

    /* 1. Draw left stack back-to-front (from head inward toward center). */
    for (void *c = head; c && c != center; c = RV_FIELD(c, CoverFlowCover_next, void *))
        drawn += (uint32_t)draw_cover(fb, tex_map, P, c);

    /* 2. Collect right stack and draw back-to-front (farthest right inward). */
    void *right_stack[CF_MAX_STACK];
    uint32_t rn = 0;
    for (void *c = RV_FIELD(center, CoverFlowCover_next, void *); c && rn < CF_MAX_STACK;
         c = RV_FIELD(c, CoverFlowCover_next, void *))
        right_stack[rn++] = c;
    while (rn > 0)
        drawn += (uint32_t)draw_cover(fb, tex_map, P, right_stack[--rn]);

    /* 3. Draw center cover last (in front of both stacks). */
    drawn += (uint32_t)draw_cover(fb, tex_map, P, center);

    if (drawn == 0) {
        cf_stats.fallback_frames++;
        return core_next_call(next, view_addr, 0, 0, 0);
    }

    cf_stats.fast_frames++;
    if (EGL_Surface)
        return (uint32_t)EGL_SwapBuffers(EGL_Display, EGL_Surface);
    return 1;
}

static const struct core_hook cf_fast_hook = {
    CORE_SITE_CoverFlowView_RenderFrame_entry,
    CORE_HOOK_FILTER,
    10, /* inner to profiler (priority 0) so profiler times our native renderer */
    on_coverflow_render,
};

void core_coverflow_fast_get_stats(struct core_cf_fast_stats *out)
{
    if (out)
        *out = cf_stats;
}

void core_coverflow_fast_set_enabled(int enabled)
{
    cf_fast_enabled = enabled != 0;
    if (!cf_hook_bound && cf_fast_enabled) {
        core_hook_bind(&cf_fast_hook);
        cf_hook_bound = 1;
    }
}

int core_coverflow_fast_set_bg_painter(rv_extension_handle owner, rv_coverflow_bg_fn painter)
{
    if (!owner)
        return RV_BAD_ARGUMENT;
    if (!painter) {
        if (cf_bg_owner == owner) {
            cf_bg_owner = NULL;
            cf_bg_painter = NULL;
        }
        return RV_OK;
    }
    if (cf_bg_owner && cf_bg_owner != owner)
        return RV_ALREADY_BOUND;
    cf_bg_owner = owner;
    cf_bg_painter = painter;
    return RV_OK;
}

void core_coverflow_fast_release_bg_painter(rv_extension_handle owner)
{
    if (owner && cf_bg_owner == owner) {
        cf_bg_owner = NULL;
        cf_bg_painter = NULL;
    }
}

int core_coverflow_fast_set_rounded(rv_extension_handle owner, uint8_t radius_flags)
{
    if (!owner)
        return RV_BAD_ARGUMENT;
    uint8_t r = radius_flags & 0x3fu;
    uint8_t hide = (radius_flags & 0x80u) != 0;
    if (r > 31u)
        r = 31u;
    if (r == 0u && !hide) {
        if (cf_round_owner == owner) {
            cf_round_owner = NULL;
            cf_corner_radius = 0;
            cf_hide_refl = 0;
        }
        return RV_OK;
    }
    if (cf_round_owner && cf_round_owner != owner)
        return RV_ALREADY_BOUND;
    cf_round_owner = owner;
    cf_corner_radius = r;
    cf_hide_refl = hide;
    if (r > 0u)
        rebuild_corner_table(r);
    return RV_OK;
}

void core_coverflow_fast_release_rounded(rv_extension_handle owner)
{
    if (owner && cf_round_owner == owner) {
        cf_round_owner = NULL;
        cf_corner_radius = 0;
        cf_hide_refl = 0;
    }
}
