/* SPDX-License-Identifier: GPL-3.0-only */

/* The grid's layout inside the canvas, shared with the host tests: four
 * columns of covers with gaps and margins, two full rows above the caption
 * strip and a third peeking in, the lifted selected cover and the scrollbar. */

#ifndef COVER_GRID_GEOMETRY_H
#define COVER_GRID_GEOMETRY_H
#include <stdint.h>

enum {
    GRID_COLUMNS = 4,
    GRID_COVER = 77,
    GRID_GAP = 2,
    GRID_MARGIN = 3,
    GRID_PITCH = GRID_COVER + GRID_GAP,
    /* The selected cover grows by this much on each side, inside a
     * selection-coloured edge and a shadow. */
    GRID_LIFT = 5,
    GRID_LIFT_SIZE = GRID_COVER + 2 * GRID_LIFT,
    GRID_MAX_LIFT_SIZE = 115,
    GRID_EDGE = 2,
    GRID_SHADOW = 3,
    /* The caption strip at the bottom: the visible rows of the Now Playing
     * status bar's background. */
    GRID_CAPTION = 22,
    /* Rows that fit entirely above the caption strip; a third peeks below. */
    GRID_FULL_ROWS = 2,
    GRID_VISIBLE_ROWS = GRID_FULL_ROWS + 1,
    GRID_VISIBLE_COVERS = GRID_COLUMNS * GRID_VISIBLE_ROWS,
};

enum grid_scale {
    GRID_SCALE_LARGE = 0,  /* 3 columns x 2 rows (103 px) */
    GRID_SCALE_MEDIUM = 1, /* 4 columns x 3 rows (77 px, default) */
    GRID_SCALE_SMALL = 2,  /* 5 columns x 4 rows (61 px) */
    GRID_SCALE_COUNT = 3,
};

struct grid_layout {
    int columns;
    int cover;
    int pitch;
    int lift;
    int lift_size;
    int full_rows;
    int visible_rows;
    int visible_covers;
};

static inline struct grid_layout grid_layout_for(int scale)
{
    if (scale == GRID_SCALE_LARGE) {
        struct grid_layout l = {3, 103, 103 + GRID_GAP, 6, 115, 1, 2, 6};
        return l;
    }
    if (scale == GRID_SCALE_SMALL) {
        struct grid_layout l = {5, 61, 61 + GRID_GAP, 4, 69, 3, 4, 20};
        return l;
    }
    struct grid_layout l = {4, 77, 77 + GRID_GAP, 5, 87, 2, 3, 12};
    return l;
}

static inline int grid_clamp(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

/* The first visible row after moving the selection to `index`: the selection
 * stays within the full rows, scrolling by whole rows. */
static inline int grid_top_row_for(const struct grid_layout *l, int top, int index)
{
    int row = index / l->columns;
    if (row < top)
        return row;
    if (row >= top + l->full_rows)
        return row - l->full_rows + 1;
    return top;
}

static inline int grid_top_row(int top, int index)
{
    struct grid_layout l = grid_layout_for(GRID_SCALE_MEDIUM);
    return grid_top_row_for(&l, top, index);
}

/* The top left of album `index`'s cell with `top` the first visible row; 0
 * when the cell is not among the visible rows. */
static inline int grid_cell_for(const struct grid_layout *l, int index, int top, int *x, int *y)
{
    int row = index / l->columns - top;
    if (index < 0 || row < 0 || row >= l->visible_rows)
        return 0;
    *x = GRID_MARGIN + index % l->columns * l->pitch;
    *y = GRID_MARGIN + row * l->pitch;
    return 1;
}

static inline int grid_cell(int index, int top, int *x, int *y)
{
    struct grid_layout l = grid_layout_for(GRID_SCALE_MEDIUM);
    return grid_cell_for(&l, index, top, x, y);
}

/* The lifted cover's origin for the cover at (x, y): centred on it and shifted
 * inward so that its edge stays inside `width` and above the caption strip,
 * `height` being the covers' area. */
static inline void grid_lift_origin_for(const struct grid_layout *l, int x, int y, int width,
                                        int height, int *lx, int *ly)
{
    *lx = grid_clamp(x - l->lift, GRID_EDGE, width - l->lift_size - GRID_EDGE);
    *ly = grid_clamp(y - l->lift, GRID_EDGE, height - l->lift_size - GRID_EDGE);
}

static inline void grid_lift_origin(int x, int y, int width, int height, int *lx, int *ly)
{
    struct grid_layout l = grid_layout_for(GRID_SCALE_MEDIUM);
    grid_lift_origin_for(&l, x, y, width, height, lx, ly);
}

/* The stock list thumb: a track from 1 px below the top to 2 px above the
 * bottom of the covers' area, a thumb as long as the visible fraction (at
 * least `minimum`) placed by the scrolled fraction, with its art reaching 1 px
 * above and 2 px below it. 0 when the grid does not scroll. */
static inline int grid_scrollbar_span_for(const struct grid_layout *l, int count, int top,
                                          int height, int minimum, int *y0, int *y1)
{
    int rows = (count + l->columns - 1) / l->columns;
    if (rows <= l->full_rows)
        return 0;
    int track = height - 3;
    int scroll = (rows - l->full_rows) * l->pitch;
    int length = track * height / (scroll + height);
    if (length < minimum)
        length = minimum;
    if (length > track)
        length = track;
    int position = (track - length) * top * l->pitch / scroll;
    *y0 = position;
    *y1 = position + length + 3;
    return 1;
}

static inline int grid_scrollbar_span(int count, int top, int height, int minimum, int *y0,
                                      int *y1)
{
    struct grid_layout l = grid_layout_for(GRID_SCALE_MEDIUM);
    return grid_scrollbar_span_for(&l, count, top, height, minimum, y0, y1);
}

/* Cover Flow-style album track popup modal geometry. */
enum {
    MODAL_MARGIN_X = 18,
    MODAL_HEADER_H = 38,
    MODAL_LIST_PAD = 4,
    MODAL_ROW_H = 22,
    MODAL_MAX_ROWS = 6,
    MODAL_SCROLLBAR_W = 3,
    MODAL_MAX_TRACKS = 256,
};

struct modal_rect {
    int x, y, w, h;
    int list_y, list_h, visible_rows;
};

static inline struct modal_rect modal_layout_for(int canvas_w, int canvas_h, int track_count)
{
    int visible = track_count > 0 ? track_count : 1;
    if (visible > MODAL_MAX_ROWS)
        visible = MODAL_MAX_ROWS;
    int mw = canvas_w - 2 * MODAL_MARGIN_X;
    if (mw < 120)
        mw = canvas_w;
    int list_h = visible * MODAL_ROW_H;
    int mh = MODAL_HEADER_H + MODAL_LIST_PAD + list_h + MODAL_LIST_PAD;
    if (mh > canvas_h - 8)
        mh = canvas_h - 8;
    int mx = (canvas_w - mw) / 2;
    int my = (canvas_h - mh) / 2;
    struct modal_rect r = {mx, my, mw, mh, my + MODAL_HEADER_H + MODAL_LIST_PAD, list_h, visible};
    return r;
}

static inline int modal_top_row(int top, int selected, int count, int visible)
{
    if (count <= visible)
        return 0;
    if (selected < top)
        top = selected;
    if (selected >= top + visible)
        top = selected - visible + 1;
    if (top < 0)
        top = 0;
    if (top > count - visible)
        top = count - visible;
    return top;
}

static inline void modal_format_duration(uint32_t ms, char out[12])
{
    if (!ms) {
        out[0] = '\0';
        return;
    }
    uint32_t total_sec = (ms + 500u) / 1000u;
    uint32_t hrs = total_sec / 3600u;
    uint32_t mins = (total_sec % 3600u) / 60u;
    uint32_t secs = total_sec % 60u;
    int n = 0;
    if (hrs > 0u) {
        if (hrs >= 10u)
            out[n++] = (char)('0' + (hrs / 10u) % 10u);
        out[n++] = (char)('0' + (hrs % 10u));
        out[n++] = ':';
        out[n++] = (char)('0' + (mins / 10u));
        out[n++] = (char)('0' + (mins % 10u));
    } else {
        if (mins >= 10u)
            out[n++] = (char)('0' + (mins / 10u));
        out[n++] = (char)('0' + (mins % 10u));
    }
    out[n++] = ':';
    out[n++] = (char)('0' + (secs / 10u));
    out[n++] = (char)('0' + (secs % 10u));
    out[n] = '\0';
}

#endif
