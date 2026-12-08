/* SPDX-License-Identifier: GPL-3.0-only */
#include "pvz.h"

#define PAK_MAGIC 0x50565A31u

struct spr_entry {
    const uint8_t *rle;
    uint16_t w;
    uint16_t h;
    int16_t ax;
    int16_t ay;
};

static uint8_t *pak_buf;
static uint16_t pak_count;
static struct spr_entry spr_tab[SPR_COUNT];

static uint16_t *bg_buf;
static int cur_bg_id = -1;

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int pvz_gfx_init(void)
{
    struct eapp_file *f = eapp_file_open("sprites.pak");
    if (!f)
        return -1;
    uint32_t sz = eapp_file_size(f);
    if (sz < 8u) {
        eapp_file_close(f);
        return -1;
    }
    pak_buf = (uint8_t *)eapp_alloc(sz);
    if (!pak_buf) {
        eapp_file_close(f);
        return -1;
    }
    if (eapp_file_read(f, pak_buf, sz) != (int)sz) {
        eapp_file_close(f);
        eapp_free(pak_buf);
        pak_buf = NULL;
        return -1;
    }
    eapp_file_close(f);

    if (rd_le32(pak_buf) != PAK_MAGIC) {
        eapp_free(pak_buf);
        pak_buf = NULL;
        return -1;
    }
    pak_count = rd_le16(pak_buf + 4);
    if (pak_count > SPR_COUNT)
        pak_count = SPR_COUNT;

    for (uint16_t i = 0; i < pak_count; i++) {
        const uint8_t *e = pak_buf + 8u + (uint32_t)i * 12u;
        uint32_t off = rd_le32(e);
        if (off >= sz)
            continue;
        spr_tab[i].rle = pak_buf + off;
        spr_tab[i].w = rd_le16(e + 4);
        spr_tab[i].h = rd_le16(e + 6);
        spr_tab[i].ax = (int16_t)rd_le16(e + 8);
        spr_tab[i].ay = (int16_t)rd_le16(e + 10);
    }

    bg_buf = (uint16_t *)eapp_alloc(PVZ_SCR_W * PVZ_SCR_H * 2u);
    if (!bg_buf) {
        eapp_free(pak_buf);
        pak_buf = NULL;
        return -1;
    }
    cur_bg_id = -1;
    return 0;
}

void pvz_gfx_shutdown(void)
{
    if (bg_buf) {
        eapp_free(bg_buf);
        bg_buf = NULL;
    }
    if (pak_buf) {
        eapp_free(pak_buf);
        pak_buf = NULL;
    }
    cur_bg_id = -1;
}

int pvz_gfx_load_bg(int bg_id)
{
    if (bg_id < 0 || bg_id >= BG_COUNT || !bg_buf)
        return -1;
    if (bg_id == cur_bg_id)
        return 0;

    static const char *const bg_paths[BG_COUNT] = {
        "bg0.bin",
        "bg1.bin",
        "bg2.bin",
        "bg3.bin",
        "bg4.bin",
        "bg5.bin",
        "bg6.bin",
    };

    int need = PVZ_SCR_W * PVZ_SCR_H * 2;
    int got = eapp_file_read_all(bg_paths[bg_id], bg_buf, (size_t)need);
    if (got != need)
        return -1;
    cur_bg_id = bg_id;
    return 0;
}

void pvz_gfx_blit_bg(const struct eapp_framebuffer *fb)
{
    if (!fb || !fb->pixels || !bg_buf)
        return;
    if (fb->stride_pixels == PVZ_SCR_W && fb->width == PVZ_SCR_W && fb->height == PVZ_SCR_H) {
        memcpy(fb->pixels, bg_buf, PVZ_SCR_W * PVZ_SCR_H * 2u);
        return;
    }
    uint32_t rows = fb->height < PVZ_SCR_H ? fb->height : PVZ_SCR_H;
    uint32_t cols = fb->width < PVZ_SCR_W ? fb->width : PVZ_SCR_W;
    for (uint32_t y = 0; y < rows; y++) {
        memcpy(fb->pixels + y * fb->stride_pixels, bg_buf + y * PVZ_SCR_W, cols * 2u);
    }
}

static inline uint16_t shade_pixel(uint16_t c, uint8_t flags)
{
    if (flags & SPR_FLASH) {
        /* 50% blend with white 0xFFFF */
        return (uint16_t)(((c & 0xF7DEu) >> 1) + 0x8410u);
    }
    if (flags & SPR_CHILL) {
        /* Cool icy blue tint */
        uint16_t r = (c >> 11) & 31u;
        uint16_t g = (c >> 5) & 63u;
        uint16_t b = c & 31u;
        r = r >> 1;
        g = (uint16_t)((g * 3u + 48u) >> 2);
        if (g > 63u)
            g = 63u;
        b = (uint16_t)((b + 31u) >> 1);
        return (uint16_t)((r << 11) | (g << 5) | b);
    }
    if (flags & SPR_HYPNO) {
        /* Magenta/purple hypnotized tint */
        uint16_t r = (c >> 11) & 31u;
        uint16_t g = (c >> 5) & 63u;
        uint16_t b = c & 31u;
        r = (uint16_t)((r + 28u) >> 1);
        g = g >> 1;
        b = (uint16_t)((b + 30u) >> 1);
        return (uint16_t)((r << 11) | (g << 5) | b);
    }
    if (flags & SPR_DIM) {
        /* 50% darkened */
        return (uint16_t)((c & 0xF7DEu) >> 1);
    }
    return c;
}

static void draw_rle_internal(const struct eapp_framebuffer *fb,
                              const struct spr_entry *s, int x0, int y0, uint8_t flags)
{
    if (!fb || !fb->pixels || !s->rle)
        return;
    int fw = (int)fb->width;
    int fh = (int)fb->height;
    int sw = (int)s->w;
    int sh = (int)s->h;
    if (x0 >= fw || y0 >= fh || x0 + sw <= 0 || y0 + sh <= 0)
        return;

    const uint8_t *p = s->rle;
    int flip = (flags & SPR_FLIPX) != 0;
    uint8_t tint = flags & (SPR_FLASH | SPR_CHILL | SPR_DIM | SPR_HYPNO);
    uint32_t stride = fb->stride_pixels;

    for (int row = 0; row < sh; row++) {
        int dy = y0 + row;
        if (dy < 0 || dy >= fh) {
            /* Fast skip row */
            for (;;) {
                uint8_t op = *p++;
                if (op == 0)
                    break;
                if (op & 0x80u)
                    p += (size_t)(op & 0x7Fu) * 2u;
            }
            continue;
        }

        uint16_t *dst_row = fb->pixels + (uint32_t)dy * stride;
        int sx = 0;
        for (;;) {
            uint8_t op = *p++;
            if (op == 0)
                break;
            if ((op & 0x80u) == 0) {
                sx += op;
                continue;
            }
            int run = op & 0x7Fu;
            if (!flip) {
                int dx = x0 + sx;
                if (tint == 0 && dx >= 0 && dx + run <= fw) {
                    /* Fast unclipped opaque span */
                    uint16_t *dst = dst_row + dx;
                    for (int i = 0; i < run; i++) {
                        dst[i] = rd_le16(p);
                        p += 2;
                    }
                } else {
                    for (int i = 0; i < run; i++) {
                        uint16_t c = rd_le16(p);
                        p += 2;
                        int px = dx + i;
                        if (px >= 0 && px < fw)
                            dst_row[px] = tint ? shade_pixel(c, tint) : c;
                    }
                }
            } else {
                for (int i = 0; i < run; i++) {
                    uint16_t c = rd_le16(p);
                    p += 2;
                    int px = x0 + (sw - 1 - (sx + i));
                    if (px >= 0 && px < fw)
                        dst_row[px] = tint ? shade_pixel(c, tint) : c;
                }
            }
            sx += run;
        }
    }
}

void pvz_gfx_sprite(const struct eapp_framebuffer *fb, int spr_id, int x, int y, uint8_t flags)
{
    if (spr_id < 0 || spr_id >= pak_count)
        return;
    const struct spr_entry *s = &spr_tab[spr_id];
    int ax = (flags & SPR_FLIPX) ? ((int)s->w - 1 - (int)s->ax) : (int)s->ax;
    draw_rle_internal(fb, s, x - ax, y - s->ay, flags);
}

void pvz_gfx_sprite_tl(const struct eapp_framebuffer *fb, int spr_id, int x, int y, uint8_t flags)
{
    if (spr_id < 0 || spr_id >= pak_count)
        return;
    draw_rle_internal(fb, &spr_tab[spr_id], x, y, flags);
}

void pvz_gfx_sprite_size(int spr_id, int *w, int *h)
{
    if (spr_id < 0 || spr_id >= pak_count) {
        if (w) *w = 0;
        if (h) *h = 0;
        return;
    }
    if (w) *w = spr_tab[spr_id].w;
    if (h) *h = spr_tab[spr_id].h;
}

void pvz_gfx_fill_alpha(const struct eapp_framebuffer *fb, int x, int y, int w, int h,
                        uint16_t color, uint8_t alpha)
{
    if (!fb || !fb->pixels || w <= 0 || h <= 0)
        return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > (int)fb->width) x1 = (int)fb->width;
    if (y1 > (int)fb->height) y1 = (int)fb->height;
    if (x0 >= x1 || y0 >= y1)
        return;

    uint32_t sr = (color >> 11) & 31u;
    uint32_t sg = (color >> 5) & 63u;
    uint32_t sb = color & 31u;
    uint32_t a = alpha;
    uint32_t ia = 255u - a;

    for (int py = y0; py < y1; py++) {
        uint16_t *row = fb->pixels + (uint32_t)py * fb->stride_pixels;
        for (int px = x0; px < x1; px++) {
            uint16_t d = row[px];
            uint32_t dr = (d >> 11) & 31u;
            uint32_t dg = (d >> 5) & 63u;
            uint32_t db = d & 31u;
            uint32_t rr = (sr * a + dr * ia) >> 8;
            uint32_t rg = (sg * a + dg * ia) >> 8;
            uint32_t rb = (sb * a + db * ia) >> 8;
            row[px] = (uint16_t)((rr << 11) | (rg << 5) | rb);
        }
    }
}

void pvz_gfx_text(const struct eapp_framebuffer *fb, int x, int y, const char *s,
                  uint16_t color, unsigned scale)
{
    eapp_draw_text(fb, x + 1, y + 1, s, 0x0000, scale);
    eapp_draw_text(fb, x, y, s, color, scale);
}

void pvz_gfx_text_center(const struct eapp_framebuffer *fb, int x, int y, unsigned w,
                         const char *s, uint16_t color, unsigned scale)
{
    eapp_draw_text_in(fb, x + 1, y + 1, w, s, 0x0000, scale, EAPP_ALIGN_CENTER);
    eapp_draw_text_in(fb, x, y, w, s, color, scale, EAPP_ALIGN_CENTER);
}

void pvz_gfx_text_right(const struct eapp_framebuffer *fb, int x, int y, unsigned w,
                        const char *s, uint16_t color, unsigned scale)
{
    eapp_draw_text_in(fb, x + 1, y + 1, w, s, 0x0000, scale, EAPP_ALIGN_RIGHT);
    eapp_draw_text_in(fb, x, y, w, s, color, scale, EAPP_ALIGN_RIGHT);
}
