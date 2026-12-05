/*
 * p8_lua_helper.h
 *
 *  Created on: Dec 26, 2023
 *      Author: bbaker
 */

#ifndef P8_LUA_HELPER_H
#define P8_LUA_HELPER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "p8_emu.h"
#include "p8_input.h"
#include "p8_symbols.h"
#include "pico_font.h"

static inline void clear_screen(int color);
static inline void draw_circ(int x, int y, int r, int col, int fillp);
static inline void draw_circ_mask(int x, int y, int r, int col, int fillp, int mask);
static inline void draw_circfill(int x, int y, int r, int col, int fillp);
static inline void draw_circfill_mask(int x, int y, int r, int col, int fillp, int mask);
static inline void draw_oval(int x0, int y0, int x1, int y1, int col, int fillp);
static inline void draw_ovalfill(int x0, int y0, int x1, int y1, int col, int fillp);
static inline void draw_sprite(int n, int left, int top, bool flip_x, bool flip_y);
static inline void draw_scaled_sprite(int sx, int sy, int sw, int sh, int dx, int dy, float scale_x, float scale_y, bool flip_x, bool flip_y);
static inline void draw_sprites(int n, int x, int y, int w, int h, bool flip_x, bool flip_y);
static inline void draw_hline(int x0, int x1, int y, int col, int fillp);
static inline void draw_vline(int x, int y0, int y1, int col, int fillp);
static inline void draw_line(int x0, int y0, int x1, int y1, int col, int fillp);
static inline void draw_char(int n, int left, int top, int col);
static inline void draw_rect(int x0, int y0, int x1, int y1, int col, int fillp);
static inline void draw_rectfill(int x0, int y0, int x1, int y1, int col, int fillp);
static inline uint8_t gfx_addr_get(int x, int y, uint8_t *memory, int location, int size);
static inline uint8_t gfx_get(int x, int y, int location, int size);
static inline void gfx_set(int x, int y, int location, int size, int col);
static inline void camera_get(int *x, int *y);
static inline void camera_set(int x, int y);
static inline uint8_t pencolor_get(void);
static inline void pencolor_set(uint8_t col);
static inline uint8_t color_get(int type, int index);
static inline void color_set(int type, int index, int col);
static inline void clip_get(int *x0, int *y0, int *x1, int *y1);
static inline void clip_set(int x, int y, int w, int h);
static inline void cursor_get(int *x, int *y);
static inline void cursor_set(int x, int y, int col);
static inline void pixel_set(int x, int y, int c, int fillp, int draw_type);
static inline void draw_simple_text(const char *str, int x, int y, int col);
static inline bool is_button_set(int index, int button, bool prev_buttons);
static inline int map_cell_addr(int celx, int cely);
static inline void map_set(int celx, int cely, int snum);
static inline uint8_t map_get(int celx, int cely);
static inline void reset_color(void);
static inline int scroll(int y, int line_height);
static inline int scroll_newline(int y);
static inline void left_margin_set(int x);
static inline int left_margin_get(void);

static inline void clear_screen(int color)
{
    color = color_get(PALTYPE_DRAW, color);

    for (int y = 0; y < P8_HEIGHT; y++)
        for (int x = 0; x < P8_WIDTH; x++)
            gfx_set(x, y, MEMORY_SCREEN, MEMORY_SCREEN_SIZE, color);

    clip_set(0, 0, P8_WIDTH, P8_HEIGHT);
    cursor_set(0, 0, -1);
}

static inline int dash_direction_x(int facing)
{
    return 0;
}

static inline int dash_direction_y(int facing)
{
    return 0;
}

// Returns true if the world-space bounding box [wx0,wy0]..[wx1,wy1] is entirely
// outside the effective clip region (clip rect intersected with screen bounds).
static inline bool is_bbox_offscreen(int wx0, int wy0, int wx1, int wy1)
{
    int cx, cy;
    camera_get(&cx, &cy);
    int ccx0, ccy0, ccx1, ccy1;
    clip_get(&ccx0, &ccy0, &ccx1, &ccy1);
    if (ccx0 < 0) ccx0 = 0;
    if (ccy0 < 0) ccy0 = 0;
    if (ccx1 > P8_WIDTH)  ccx1 = P8_WIDTH;
    if (ccy1 > P8_HEIGHT) ccy1 = P8_HEIGHT;
    int sx0 = wx0 - cx, sy0 = wy0 - cy;
    int sx1 = wx1 - cx, sy1 = wy1 - cy;
    return sx1 < ccx0 || sx0 >= ccx1 || sy1 < ccy0 || sy0 >= ccy1;
}

static inline void draw_oval_segment(int xc, int yc, int x, int y, int r, int xr, int yr, int col, int fillp, int mask)
{
    if (mask & 1)
        pixel_set(xc + x * xr / r, yc + y * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 2)
        pixel_set(xc - x * xr / r, yc + y * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 4)
        pixel_set(xc + x * xr / r, yc - y * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 8)
        pixel_set(xc - x * xr / r, yc - y * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 16)
        pixel_set(xc + y * xr / r, yc + x * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 32)
        pixel_set(xc - y * xr / r, yc + x * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 64)
        pixel_set(xc + y * xr / r, yc - x * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
    if (mask & 128)
        pixel_set(xc - y * xr / r, yc - x * yr / r, col, fillp, DRAWTYPE_GRAPHIC);
}

static inline void draw_oval_mask(int xc, int yc, int xr, int yr, int col, int fillp, int mask)
{
    int r = MAX(xr, yr);
    if (r <= 0)
        return;
    if (is_bbox_offscreen(xc - xr, yc - yr, xc + xr, yc + yr)) return;
    int x = 0, y = abs(r);
    int d = 3 - 2 * abs(r);

    draw_oval_segment(xc, yc, x, y, r, xr, yr, col, fillp, mask);

    while (y >= x)
    {
        x++;

        if (d > 0)
        {
            y--;
            d = d + 4 * (x - y) + 10;
        }
        else
            d = d + 4 * x + 6;

        draw_oval_segment(xc, yc, x, y, r, xr, yr, col, fillp, mask);
    }
}

static inline void draw_circ_mask(int xc, int yc, int r, int col, int fillp, int mask)
{
    draw_oval_mask(xc, yc, r, r, col, fillp, mask);
}

static inline void draw_circ(int xc, int yc, int r, int col, int fillp)
{
    draw_circ_mask(xc, yc, r, col, fillp, 0xff);
}

static inline void draw_line(int x0, int y0, int x1, int y1, int col, int fillp)
{
    if (is_bbox_offscreen(MIN(x0, x1), MIN(y0, y1), MAX(x0, x1), MAX(y0, y1))) return;
    int dx = abs(x1 - x0);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    while (true)
    {
        pixel_set(x0, y0, col, fillp, DRAWTYPE_GRAPHIC);

        if (x0 == x1 && y0 == y1)
            break;

        int e2 = 2 * err;

        if (e2 >= dy)
        {
            err += dy;

            x0 += sx;
        }

        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

static inline bool fd_rectfill(int left, int top, int right, int bottom, int c, int fillp);

/* A row or a column: through rectfill's fast fill (the same pixels; it says
 * when it can't, and then a pixel at a time). circfill and ovalfill are rows,
 * many of them drawn more than once: pixel by pixel they were the slowest of
 * what games draw most. */
static inline void draw_hline(int x0, int y, int x1, int col, int fillp)
{
    if (x0 > x1 || fd_rectfill(x0, y, x1, y, col, fillp))
        return;
    for (int x=x0;x<=x1;x++)
        pixel_set(x, y, col, fillp, DRAWTYPE_GRAPHIC);
}

static inline void draw_vline(int x, int y0, int y1, int col, int fillp)
{
    if (y0 > y1 || fd_rectfill(x, y0, x, y1, col, fillp))
        return;
    for (int y=y0;y<=y1;y++)
        pixel_set(x, y, col, fillp, DRAWTYPE_GRAPHIC);
}

static inline void draw_ovalfill_segment(int xc, int yc, int x, int y, int r, int xr, int yr, int col, int fillp, int mask)
{
    if (mask & 1)
        draw_hline(xc, yc + y * yr / r, xc + x * xr / r, col, fillp);
    if (mask & 2)
        draw_hline(xc - x * xr / r, yc + y * yr / r, xc, col, fillp);
    if (mask & 4)
        draw_hline(xc, yc - y * yr / r, xc + x * xr / r, col, fillp);
    if (mask & 8)
        draw_hline(xc - x * xr / r, yc - y * yr / r, xc, col, fillp);
    if (mask & 16)
        draw_hline(xc, yc + x * yr / r, xc + y * xr / r, col, fillp);
    if (mask & 32)
        draw_hline(xc - y * xr / r, yc + x * yr / r, xc, col, fillp);
    if (mask & 64)
        draw_hline(xc, yc - x * yr / r, xc + y * xr / r, col, fillp);
    if (mask & 128)
        draw_hline(xc - y * xr / r, yc - x * yr / r, xc, col, fillp);
}

static inline bool fillp_invert_enabled(int color)
{
    return (m_memory[MEMORY_COLOR_FILLP] & 0x2) == 0x2 && (color & 0x1800) == 0x1800;
}

static inline bool point_in_oval(int x, int y, int xc, int yc, int xr, int yr)
{
    if (xr < 0 || yr < 0)
        return false;
    else if (xr == 0 || yr == 0)
        return x - xc == 0 && y - yc == 0;

    int dx = x - xc;
    int dy = y - yc;
    int64_t lhs = (int64_t)dx * dx * yr * yr + (int64_t)dy * dy * xr * xr;
    int64_t rhs = (int64_t)xr * xr * yr * yr;
    return lhs <= rhs;
}

static inline void draw_ovalfill_mask(int xc, int yc, int xr, int yr, int col, int fillp, int mask)
{
    int r = MAX(xr, yr);
    if (r == 0 && !fillp_invert_enabled(col)) {
        pixel_set(xc, yc, col, fillp, DRAWTYPE_GRAPHIC);
        return;
    } else if (r < 0) {
        return;
    }
    if (!fillp_invert_enabled(col) && is_bbox_offscreen(xc - xr, yc - yr, xc + xr, yc + yr)) return;

    if (fillp_invert_enabled(col)) {
        int cx, cy;
        camera_get(&cx, &cy);
        int clip_x0, clip_y0, clip_x1, clip_y1;
        clip_get(&clip_x0, &clip_y0, &clip_x1, &clip_y1);

        for (int y = clip_y0+cx; y < clip_y1+cy; y++) {
            for (int x = clip_x0+cx; x < clip_x1+cy; x++) {
                if (!point_in_oval(x, y, xc, yc, xr, yr))
                    pixel_set(x, y, col, fillp, DRAWTYPE_GRAPHIC);
            }
        }
        return;
    }

    int x = 0, y = abs(r);
    int d = 3 - 2 * abs(r);

    draw_ovalfill_segment(xc, yc, x, y, r, xr, yr, col, fillp, mask);

    while (y >= x)
    {
        x++;

        if (d > 0)
        {
            y--;
            d = d + 4 * (x - y) + 10;
        }
        else
            d = d + 4 * x + 6;

        draw_ovalfill_segment(xc, yc, x, y, r, xr, yr, col, fillp, mask);
    }
}

static inline void draw_circfill_mask(int xc, int yc, int r, int col, int fillp, int mask)
{
    draw_ovalfill_mask(xc, yc, r, r, col, fillp, mask);
}

static inline void draw_circfill(int xc, int yc, int r, int col, int fillp)
{
    draw_circfill_mask(xc, yc, r, col, fillp, 0xff);
}

static inline void draw_rect(int x0, int y0, int x1, int y1, int col, int fillp)
{
    if (is_bbox_offscreen(x0, y0, x1, y1)) return;
    draw_hline(x0, y0, x1, col, fillp);
    draw_hline(x0, y1, x1, col, fillp);
    draw_vline(x0, y0, y1, col, fillp);
    draw_vline(x1, y0, y1, col, fillp);
}

static inline bool point_in_rect(int x, int y, int x0, int y0, int x1, int y1)
{
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}


/* ---- Fast paths (PICO-8 port) --------------------------------------------
 * pixel_set() re-reads the camera, clip, fill pattern and palettes for every
 * pixel; on a 240 MHz microcontroller that was two thirds of all the work in
 * Celeste. These do the same drawing a row at a time, with that state read
 * once. Each one handles the common cases and returns false for anything
 * unusual (bit-plane write masks, sprite fill patterns, odd screen addresses),
 * which then goes the original way, pixel by pixel. The PC test build checks
 * the result is identical, frame for frame (tools/same_as_before.sh). */

static inline uint8_t *fd_screen(void)
{
    unsigned base = (unsigned)m_memory[MEMORY_SCREEN_PHYS] << 8;
    if (base > MEMORY_SIZE - MEMORY_SCREEN_SIZE || m_memory[MEMORY_RW_MASK] != 0xff)
        return NULL;
    return &m_memory[base];
}

/* the part of [x0,x1) x [y0,y1) (screen coordinates) inside the clip rectangle */
static inline bool fd_clip(int *x0, int *y0, int *x1, int *y1)
{
    int cx0, cy0, cx1, cy1;
    clip_get(&cx0, &cy0, &cx1, &cy1);
    if (*x0 < cx0) *x0 = cx0;
    if (*y0 < cy0) *y0 = cy0;
    if (*x1 > cx1) *x1 = cx1;
    if (*y1 > cy1) *y1 = cy1;
    if (*x1 > P8_WIDTH) *x1 = P8_WIDTH;
    if (*y1 > P8_HEIGHT) *y1 = P8_HEIGHT;
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    return *x0 < *x1 && *y0 < *y1;
}

static inline void fd_put(uint8_t *row, int x, uint8_t v)
{
    uint8_t *p = row + (x >> 1);
    *p = (x & 1) ? (uint8_t)((*p & 0x0f) | (v << 4)) : (uint8_t)((*p & 0xf0) | v);
}

/* one colour from x0 to x1 (exclusive) along a screen row */
static inline void fd_span(uint8_t *row, int x0, int x1, uint8_t v)
{
    if (x0 & 1) fd_put(row, x0++, v);
    if (x1 & 1) fd_put(row, --x1, v);
    if (x1 > x0) memset(row + (x0 >> 1), v | (v << 4), (size_t)(x1 - x0) >> 1);
}

static inline bool fd_rectfill(int left, int top, int right, int bottom, int c, int fillp)
{
    uint8_t *scr = fd_screen();
    if (!scr || c < 0)
        return false;
    int cx, cy;
    camera_get(&cx, &cy);
    int x0 = left - cx, y0 = top - cy, x1 = right - cx + 1, y1 = bottom - cy + 1;
    if (!fd_clip(&x0, &y0, &x1, &y1))
        return true;

    bool transparency, secondary;
    if (c & 0x1000) {
        transparency = (c & 0x100) != 0;
        secondary = (c & 0x400) != 0;
    } else {
        fillp = m_memory[MEMORY_FILLP] | (m_memory[MEMORY_FILLP + 1] << 8);
        transparency = (m_memory[MEMORY_FILLP_ATTR] & 1) != 0;
        secondary = (m_memory[MEMORY_FILLP_ATTR] & 4) != 0;
    }
    /* the colour where the pattern bit is off, where it is on (0xff: leave the pixel) */
    uint8_t off, on;
    if (secondary) {
        uint8_t s = color_get(PALTYPE_SECONDARY, color_get(PALTYPE_DRAW, c));
        off = s & 0xf;
        on = (s >> 4) & 0xf;
    } else {
        off = color_get(PALTYPE_DRAW, c) & 0xf;
        on = color_get(PALTYPE_DRAW, (c >> 4) & 0xf) & 0xf;
    }
    if (transparency)
        on = 0xff;

    for (int y = y0; y < y1; y++) {
        uint8_t *row = scr + y * 64;
        unsigned bits = (fillp >> (((3 - y) & 3) * 4)) & 0xf;    /* bit 3-(x&3) is this row's pattern */
        uint8_t v[4];
        for (int k = 0; k < 4; k++)
            v[k] = (bits >> (3 - k)) & 1 ? on : off;
        if (v[0] == v[1] && v[1] == v[2] && v[2] == v[3]) {
            if (v[0] != 0xff)
                fd_span(row, x0, x1, v[0]);
        } else {
            for (int x = x0; x < x1; x++)
                if (v[x & 3] != 0xff)
                    fd_put(row, x, v[x & 3]);
        }
    }
    return true;
}

/* Two sprite pixels (one byte of the sheet) at once: the byte to write and
 * which of its nibbles to write (high byte), for the current draw palette.
 * Rebuilt only when the palette's transparency or colours change. */
static uint8_t fd_pair_key[16];
static uint16_t fd_pair_tab[256];
static bool fd_pair_valid;

static inline const uint16_t *fd_pairs(const uint8_t lut[16])
{
    if (!fd_pair_valid || memcmp(fd_pair_key, lut, 16) != 0) {
        memcpy(fd_pair_key, lut, 16);
        for (int b = 0; b < 256; b++) {
            uint8_t lo = lut[b & 15], hi = lut[b >> 4], v = 0, m = 0;
            if (lo != 0xff) { v |= lo; m |= 0x0f; }
            if (hi != 0xff) { v |= (uint8_t)(hi << 4); m |= 0xf0; }
            fd_pair_tab[b] = (uint16_t)(v | (m << 8));
        }
        fd_pair_valid = true;
    }
    return fd_pair_tab;
}

/* What drawing sprites needs, read once (per spr() or per whole map()). */
typedef struct {
    uint8_t *scr;
    const uint8_t *sheet;
    int cx, cy, kx0, ky0, kx1, ky1;     /* camera; clip, already inside the screen */
    uint8_t lut[16];                    /* sprite colour -> screen colour, 0xff = transparent */
    const uint16_t *pair;
} fd_sprites_t;

static inline bool fd_sprites_begin(fd_sprites_t *c)
{
    c->scr = fd_screen();
    unsigned sbase = (unsigned)m_memory[MEMORY_SPRITE_PHYS] << 8;
    if (!c->scr || (m_memory[MEMORY_FILLP_ATTR] & 2) || sbase > MEMORY_SIZE - MEMORY_SCREEN_SIZE)
        return false;
    c->sheet = &m_memory[sbase];
    camera_get(&c->cx, &c->cy);
    clip_get(&c->kx0, &c->ky0, &c->kx1, &c->ky1);
    if (c->kx1 > P8_WIDTH) c->kx1 = P8_WIDTH;
    if (c->ky1 > P8_HEIGHT) c->ky1 = P8_HEIGHT;
    for (int i = 0; i < 16; i++) {
        uint8_t d = color_get(PALTYPE_DRAW, i);
        c->lut[i] = (d & 0xf0) ? 0xff : (d & 0x0f);
    }
    c->pair = fd_pairs(c->lut);
    return true;
}

static inline void fd_sprite_px(const fd_sprites_t *c, uint8_t *row, const uint8_t *src, int x, int sx)
{
    uint8_t b = src[sx >> 1];
    uint8_t v = c->lut[(sx & 1) ? b >> 4 : b & 0xf];
    if (v != 0xff) fd_put(row, x, v);
}

/* sprite n (0..255) with its top left at (left, top), as draw_sprite() draws it */
static inline void fd_sprite_draw(const fd_sprites_t *c, int n, int left, int top, bool flip_x, bool flip_y)
{
    int dx0 = left - c->cx, dy0 = top - c->cy;
    int x0 = dx0 > c->kx0 ? dx0 : c->kx0, x1 = dx0 + 8 < c->kx1 ? dx0 + 8 : c->kx1;
    int y0 = dy0 > c->ky0 ? dy0 : c->ky0, y1 = dy0 + 8 < c->ky1 ? dy0 + 8 : c->ky1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x0 >= x1 || y0 >= y1)
        return;
    const uint8_t *sheet = c->sheet + ((n >> 4) * 8) * 64 + (n & 15) * 4;
    const uint16_t *pair = c->pair;

    if ((dx0 & 7) == 0 && x0 == dx0 && x1 == dx0 + 8) {
        /* the whole width, on a 4-byte boundary: a row is one 32-bit word each way */
        for (int y = y0; y < y1; y++) {
            int sy = flip_y ? 7 - (y - dy0) : (y - dy0);
            const uint8_t *src = sheet + sy * 64;
            uint8_t b0 = src[0], b1 = src[1], b2 = src[2], b3 = src[3];
            if (flip_x) {
                uint8_t t0 = (uint8_t)((b3 << 4) | (b3 >> 4)), t1 = (uint8_t)((b2 << 4) | (b2 >> 4));
                uint8_t t2 = (uint8_t)((b1 << 4) | (b1 >> 4)), t3 = (uint8_t)((b0 << 4) | (b0 >> 4));
                b0 = t0; b1 = t1; b2 = t2; b3 = t3;
            }
            uint32_t p0 = pair[b0], p1 = pair[b1], p2 = pair[b2], p3 = pair[b3];
            uint32_t m = (p0 >> 8) | (p1 & 0xff00) | ((p2 & 0xff00) << 8) | ((p3 & 0xff00) << 16);
            if (!m) continue;
            uint32_t v = (p0 & 0xff) | ((p1 & 0xff) << 8) | ((p2 & 0xff) << 16) | ((p3 & 0xff) << 24);
            uint8_t *row = c->scr + y * 64 + (dx0 >> 1);
            uint32_t w;
            memcpy(&w, row, 4);
            w = (w & ~m) | v;
            memcpy(row, &w, 4);
        }
        return;
    }

    if ((dx0 & 1) == 0) {
        /* even x: each sheet byte lands on one screen byte (nibbles swapped when flipped) */
        for (int y = y0; y < y1; y++) {
            int sy = flip_y ? 7 - (y - dy0) : (y - dy0);
            const uint8_t *src = sheet + sy * 64;
            uint8_t *row = c->scr + y * 64;
            int x = x0;
            if (x & 1) {                            /* clipped to an odd start: one pixel alone */
                fd_sprite_px(c, row, src, x, flip_x ? 7 - (x - dx0) : (x - dx0));
                x++;
            }
            for (; x + 1 < x1; x += 2) {
                int sx = x - dx0;                   /* even */
                uint8_t b = flip_x ? src[(7 - sx - 1) >> 1] : src[sx >> 1];
                if (flip_x) b = (uint8_t)((b << 4) | (b >> 4));
                uint16_t pv = pair[b];
                uint8_t m = (uint8_t)(pv >> 8);
                if (m) {
                    uint8_t *p = row + (x >> 1);
                    *p = (uint8_t)((*p & ~m) | (pv & 0xff));
                }
            }
            if (x < x1)                             /* clipped to an odd end */
                fd_sprite_px(c, row, src, x, flip_x ? 7 - (x - dx0) : (x - dx0));
        }
        return;
    }

    for (int y = y0; y < y1; y++) {
        int sy = flip_y ? 7 - (y - dy0) : (y - dy0);
        const uint8_t *src = sheet + sy * 64;
        uint8_t *row = c->scr + y * 64;
        for (int x = x0; x < x1; x++)
            fd_sprite_px(c, row, src, x, flip_x ? 7 - (x - dx0) : (x - dx0));
    }
}

static inline bool fd_sprite(int n, int left, int top, bool flip_x, bool flip_y)
{
    fd_sprites_t c;
    if (n < 0 || n > 255 || !fd_sprites_begin(&c))
        return false;
    fd_sprite_draw(&c, n, left, top, flip_x, flip_y);
    return true;
}

static inline void draw_rectfill(int x0, int y0, int x1, int y1, int col, int fillp)
{
    bool invert = fillp_invert_enabled(col);
    if (invert) {
        int cx, cy;
        camera_get(&cx, &cy);
        int clip_x0, clip_y0, clip_x1, clip_y1;
        clip_get(&clip_x0, &clip_y0, &clip_x1, &clip_y1);

        for (int y = clip_y0+cx; y < clip_y1+cy; y++) {
            for (int x = clip_x0+cx; x < clip_x1+cy; x++) {
                if (!point_in_rect(x, y, x0, y0, x1, y1))
                    pixel_set(x, y, col, fillp, DRAWTYPE_GRAPHIC);
            }
        }
        return;
    }

    if (fd_rectfill(x0, y0, x1, y1, col, fillp))
        return;
    for (int x=x0;x<=x1;x++)
        for(int y=y0;y<=y1;y++)
            pixel_set(x, y, col, fillp, DRAWTYPE_GRAPHIC);
}

static inline bool point_in_round_rect(int x, int y, int left, int top, int right, int bottom, int r)
{
    if (x < left || x > right || y < top || y > bottom)
        return false;

    if (r <= 0)
        return true;

    if (x >= left + r && x <= right - r)
        return true;
    if (y >= top + r && y <= bottom - r)
        return true;

    int cx = (x < left + r) ? (left + r) : (right - r);
    int cy = (y < top + r) ? (top + r) : (bottom - r);
    return point_in_oval(x, y, cx, cy, r, r);
}

static inline void draw_oval(int x0, int y0, int x1, int y1, int col, int fillp)
{
    int x = (x0 + x1) / 2;
    int y = (y0 + y1) / 2;
    int xr = (x1 - x0) / 2;
    int yr = (y1 - y0) / 2;
    draw_oval_mask(x, y, xr, yr, col, fillp, 0xff);
}

static inline void draw_ovalfill(int x0, int y0, int x1, int y1, int col, int fillp)
{
    int x = (x0 + x1) / 2;
    int y = (y0 + y1) / 2;
    int xr = (x1 - x0) / 2;
    int yr = (y1 - y0) / 2;
    draw_ovalfill_mask(x, y, xr, yr, col, fillp, 0xff);
}

static inline void pixel_set(int x, int y, int c, int fillp, int draw_type)
{
    int cx, cy;
    camera_get(&cx, &cy);
    x -= cx;
    y -= cy;
    int x0, y0, x1, y1;
    clip_get(&x0, &y0, &x1, &y1);

    if (x >= x0 && x < x1 && y >= y0 && y < y1)
    {
        bool fillp_sprites, fillp_graphics_secondary, transparency;
        if (c & 0x1000) {
            transparency = (c & 0x100) != 0;
            fillp_sprites = (c & 0x200) != 0;
            fillp_graphics_secondary = (c & 0x400) != 0;
        } else {
            fillp = m_memory[MEMORY_FILLP] | (m_memory[MEMORY_FILLP + 1] << 8);
            transparency = (m_memory[MEMORY_FILLP_ATTR] & 1) != 0;
            fillp_sprites = (m_memory[MEMORY_FILLP_ATTR] & 2) != 0;
            fillp_graphics_secondary = (m_memory[MEMORY_FILLP_ATTR] & 4) != 0;
        }
        unsigned bit = ((3-y) & 0x3) * 4 + ((3-x) & 0x3);
        bool on = (fillp & (1 << bit)) != 0;
        bool use_fillp = (draw_type == DRAWTYPE_GRAPHIC) || (draw_type == DRAWTYPE_SPRITE && fillp_sprites);
        bool use_secondary_palette = (draw_type == DRAWTYPE_SPRITE  && fillp_sprites) || (draw_type == DRAWTYPE_GRAPHIC && fillp_graphics_secondary);
        if (!use_fillp || (use_fillp && !transparency) || !on) {
            uint8_t col;
            if (c == -1)
                c = pencolor_get();
            if (use_secondary_palette) {
                uint8_t col_draw = color_get(PALTYPE_DRAW, (uint8_t)c);
                uint8_t col_secondary = color_get(PALTYPE_SECONDARY, col_draw);
                if (on)
                    col = (col_secondary >> 4) & 0xf;
                else
                    col = col_secondary & 0xf;
            } else {
                if (use_fillp) {
                    if (on)
                        c = (c >> 4) & 0xf;
                    else
                        c = c & 0xf;
                }
                col = color_get(PALTYPE_DRAW, c);
            }
            gfx_set(x, y, MEMORY_SCREEN, MEMORY_SCREEN_SIZE, col);
        }
    }
}

static inline void draw_scaled_sprite(int sx, int sy, int sw, int sh, int dx, int dy, float scale_x, float scale_y, bool flip_x, bool flip_y)
{
    int dw = roundf(sw * scale_x);
    int dh = roundf(sh * scale_y);

    if (dw <= 0 || dh <= 0)
        return;

    for (int y = 0; y < dh; y++)
    {
        for (int x = 0; x < dw; x++)
        {
            int src_x = sx + (flip_x ? (sw - 1 - (x * sw) / dw) : (x * sw) / dw);
            int src_y = sy + (flip_y ? (sh - 1 - (y * sh) / dh) : (y * sh) / dh);
            uint8_t index = gfx_get(src_x, src_y, MEMORY_SPRITES, MEMORY_SPRITES_SIZE);
            uint8_t color = color_get(PALTYPE_DRAW, (int)index);

            if ((color & 0xf0) == 0)
                pixel_set(dx + x, dy + y, index, 0, DRAWTYPE_SPRITE);
        }
    }
}

static inline void draw_sprite(int n, int left, int top, bool flip_x, bool flip_y)
{
    if (fd_sprite(n, left, top, flip_x, flip_y))
        return;
    int sx = (n & 0xF) * SPRITE_WIDTH;
    int sy = (n >> 4) * SPRITE_HEIGHT;

    for (int y = 0; y < SPRITE_HEIGHT; y++)
    {
        for (int x = 0; x < SPRITE_WIDTH; x++)
        {
            int fx = flip_x ? (SPRITE_WIDTH - x - 1) : x;
            int fy = flip_y ? (SPRITE_HEIGHT - y - 1) : y;
            uint8_t index = gfx_get(sx + x, sy + y, MEMORY_SPRITES, MEMORY_SPRITES_SIZE);
            uint8_t color = color_get(PALTYPE_DRAW, index);

            if ((color & 0xf0) == 0)
                pixel_set(left + fx, top + fy, index, 0, DRAWTYPE_SPRITE);
        }
    }
}

static inline void draw_sprites(int n, int x, int y, int w, int h, bool flip_x, bool flip_y)
{
    for (int sy = 0; sy < h; sy++)
    {
        for (int sx = 0; sx < w; sx++)
        {
            int index = (n == -1 ? 0 : n) + sx + sy * 16;
            int left = x + (flip_x ? (w - 1 - sx) : sx) * 8;
            int top = y + (flip_y ? (h - 1 - sy) : sy) * 8;
            draw_sprite(index, left, top, flip_x, flip_y);
        }
    }
}

static inline void draw_char(int n, int left, int top, int col)
{
    int sx = n % 16 * 8;
    int sy = n / 16 * 8;

    for (int y = 0; y < 8; y++)
    {
        for (int x = 0; x < 8; x++)
        {
            uint8_t index = gfx_addr_get(sx + x, sy + y, (uint8_t *)font_map, 0, sizeof(font_map));
            if (index == 7)
                pixel_set(left + x, top + y, col, 0, DRAWTYPE_DEFAULT);
        }
    }
}

static inline int get_p8_symbol(const char *str, int str_len, uint8_t *symbol_length)
{
    int p8_symbols_len = sizeof(p8_symbols) / sizeof(p8_symbol_t);

    for (int i = 0; i < p8_symbols_len; i++)
    {
        const uint8_t *encoding = p8_symbols[i].encoding;
        *symbol_length = p8_symbols[i].length;

        if (*symbol_length > str_len)
            continue;

        if (memcmp(str, encoding, *symbol_length) == 0)
            return p8_symbols[i].index;
    }

    return -1;
}

// Simple text drawing - draws a single line with no P8SCII support
static inline void draw_simple_text(const char *str, int x, int y, int col)
{
    int cursor_x = x;
    for (const char *c = str; *c != '\0'; c++) {
        draw_char((uint8_t)*c, cursor_x, y, col);
        if ((uint8_t)*c >= 0x80)
            cursor_x += GLYPH_WIDTH * 2;
        else
            cursor_x += GLYPH_WIDTH;
    }
}

static inline int gfx_addr_remap(int location)
{
    if (location == MEMORY_SPRITES)
        return m_memory[MEMORY_SPRITE_PHYS] << 8;
    else if (location == MEMORY_SCREEN)
        return m_memory[MEMORY_SCREEN_PHYS] << 8;
    else
        return location;
}

static inline uint8_t gfx_addr_get(int x, int y, uint8_t *memory, int location, int size)
{
    if (x < 0 || y < 0 || x >= P8_WIDTH || y >= P8_HEIGHT)
        return 0;
    int offset = location + (x >> 1) + y * 64;

    return IS_EVEN(x) ? memory[offset] & 0xF : memory[offset] >> 4;
}

static inline uint8_t gfx_get(int x, int y, int location, int size)
{
    if (x < 0 || y < 0 || x >= P8_WIDTH || y >= P8_HEIGHT)
        return 0;
    location = gfx_addr_remap(location);
    return gfx_addr_get(x, y, m_memory, location, size);
}

static inline void gfx_set(int x, int y, int location, int size, int col)
{
    if (x < 0 || y < 0 || x >= P8_WIDTH || y >= P8_HEIGHT)
        return;

    int offset = gfx_addr_remap(location) + (x >> 1) + y * 64;
    uint8_t rw_mask = m_memory[MEMORY_RW_MASK];
    if (location == MEMORY_SCREEN && rw_mask != 0xff) {
        uint8_t write_mask = rw_mask & 0xf;
        uint8_t read_mask = (rw_mask >> 4) & 0xf;
        uint8_t dst = IS_EVEN(x) ? m_memory[offset] & 0xf : m_memory[offset] >> 4;
        uint8_t src = col & 0xf;
        uint8_t result = (dst & ~write_mask) | (src & write_mask & read_mask);
        m_memory[offset] = IS_EVEN(x) ? (m_memory[offset] & 0xF0) | result : (result << 4) | (m_memory[offset] & 0xF);
    } else {
        m_memory[offset] = IS_EVEN(x) ? (m_memory[offset] & 0xF0) | (col & 0xF) : (col << 4) | (m_memory[offset] & 0xF);
    }
}

static inline void camera_get(int *x, int *y)
{
    int16_t cx = (m_memory[MEMORY_CAMERA + 1] << 8) | m_memory[MEMORY_CAMERA];
    int16_t cy = (m_memory[MEMORY_CAMERA + 3] << 8) | m_memory[MEMORY_CAMERA + 2];
    *x = cx;
    *y = cy;
}

static inline void camera_set(int x, int y)
{
    m_memory[MEMORY_CAMERA] = x & 0xff;
    m_memory[MEMORY_CAMERA + 1] = x >> 8;
    m_memory[MEMORY_CAMERA + 2] = y & 0xff;
    m_memory[MEMORY_CAMERA + 3] = y >> 8;
}

static inline uint8_t pencolor_get()
{
    return m_memory[MEMORY_PENCOLOR];
}

static inline void pencolor_set(uint8_t col)
{
    m_memory[MEMORY_PENCOLOR] = col;
}

static inline uint8_t color_get(int type, int index)
{
    if (type == PALTYPE_SECONDARY)
        return m_memory[MEMORY_PALETTE_SECONDARY + (index & 0xf)];
    else
        return m_memory[MEMORY_PALETTES + type * 16 + (index & 0xf)];
}

static inline void color_set(int type, int index, int col)
{
    if (type == PALTYPE_SECONDARY)
        m_memory[MEMORY_PALETTE_SECONDARY + (index & 0xf)] = col;
    else
        m_memory[MEMORY_PALETTES + type * 16 + (index & 0xf)] = col;
}

static inline void clip_set(int x, int y, int w, int h)
{
    int x1 = x + w;
    int y1 = y + h;

    // Clamp to valid screen bounds [0, P8_WIDTH] x [0, P8_HEIGHT]
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > P8_WIDTH) x = P8_WIDTH;
    if (y > P8_HEIGHT) y = P8_HEIGHT;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x1 > P8_WIDTH) x1 = P8_WIDTH;
    if (y1 > P8_HEIGHT) y1 = P8_HEIGHT;

    m_memory[MEMORY_CLIPRECT] = (uint8_t)x;
    m_memory[MEMORY_CLIPRECT + 1] = (uint8_t)y;
    m_memory[MEMORY_CLIPRECT + 2] = (uint8_t)x1;
    m_memory[MEMORY_CLIPRECT + 3] = (uint8_t)y1;
}

static inline void clip_get(int *x0, int *y0, int *x1, int *y1)
{
    *x0 = m_memory[MEMORY_CLIPRECT];
    *y0 = m_memory[MEMORY_CLIPRECT + 1];
    *x1 = m_memory[MEMORY_CLIPRECT + 2];
    *y1 = m_memory[MEMORY_CLIPRECT + 3];
}

static inline void cursor_set(int x, int y, int col)
{
    m_memory[MEMORY_CURSOR] = x;
    m_memory[MEMORY_CURSOR + 1] = y;

    if (col != -1)
        pencolor_set(col);
}

static inline void cursor_get(int *x, int *y)
{
    *x = (int)m_memory[MEMORY_CURSOR];
    *y = (int)m_memory[MEMORY_CURSOR + 1];
}

/* The map (0x5f56: where, 0x5f57: how wide, 0 = 256): cell (celx, cely) is at
 * start + celx + cely * width. Below 0x8000 the map is the 8 KB at 0x1000-0x2fff,
 * from its start on and past 0x2fff on at 0x1000: the default map's rows 32-63 are
 * at 0x1000, and a 64-wide map's 64 rows all at 0x2000. 0: no such cell. */
static inline uint8_t map_start_now(void)       /* 0: no map */
{
    uint8_t ms = m_memory[MEMORY_MAP_START];
    if (ms >= 0x30 && ms < 0x3f) return 0;
    if (ms < 0x10 || (ms >= 0x40 && ms < 0x80)) return 0x20;
    return ms;
}

static inline int map_width_now(void)
{
    int w = m_memory[MEMORY_MAP_WIDTH];
    return w ? w : 256;
}

static inline int map_addr(uint8_t ms, int w, int celx, int cely)
{
    if (!ms || celx < 0 || cely < 0 || celx >= w) return 0;
    int offset = celx + cely * w;
    if (ms >= 0x80) {
        int a = (ms << 8) + offset;
        return a < 0x10000 ? a : 0;
    }
    if (offset >= 0x2000) return 0;
    int a = (ms << 8) + offset;
    return a >= 0x3000 ? a - 0x2000 : a;
}

static inline int map_cell_addr(int celx, int cely)
{
    return map_addr(map_start_now(), map_width_now(), celx, cely);
}

static inline uint8_t map_get(int celx, int cely)
{
    int address = map_cell_addr(celx, cely);
    if (address == 0)
        return 0;
    return m_memory[address];
}

static inline void map_set(int celx, int cely, int snum)
{
    int address = map_cell_addr(celx, cely);
    if (address == 0)
        return;
    m_memory[address] = snum;
}

static inline void reset_color()
{
    for (int i = 0; i < 16; i++)
    {
        color_set(PALTYPE_DRAW, i, i == 0 ? i | 0x10 : i);
        color_set(PALTYPE_SCREEN, i, i);
    }
    color_set(PALTYPE_SECONDARY, 0, 0x00);
    color_set(PALTYPE_SECONDARY, 1, 0x01);
    color_set(PALTYPE_SECONDARY, 2, 0x12);
    color_set(PALTYPE_SECONDARY, 3, 0x13);
    color_set(PALTYPE_SECONDARY, 4, 0x24);
    color_set(PALTYPE_SECONDARY, 5, 0x15);
    color_set(PALTYPE_SECONDARY, 6, 0xd6);
    color_set(PALTYPE_SECONDARY, 7, 0x67);
    color_set(PALTYPE_SECONDARY, 8, 0x48);
    color_set(PALTYPE_SECONDARY, 9, 0x49);
    color_set(PALTYPE_SECONDARY, 10, 0x9a);
    color_set(PALTYPE_SECONDARY, 11, 0x3b);
    color_set(PALTYPE_SECONDARY, 12, 0xdc);
    color_set(PALTYPE_SECONDARY, 13, 0x5d);
    color_set(PALTYPE_SECONDARY, 14, 0x8e);
    color_set(PALTYPE_SECONDARY, 15, 0xef);
}

static inline bool is_button_set(int index, int button, bool btnp)
{
    uint16_t mask = (btnp?m_buttonsp:m_buttons)[index];
    return mask & (1 << button);
}

static inline int scroll(int y, int line_height)
{
    int bottom = P8_HEIGHT - line_height;
    int scrolly = MAX(y - bottom, 0);
    if (scrolly == 0)
        return y;
    memmove(m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8), m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8) + 64 * scrolly, 0x2000 - 64 * scrolly);
    memset(m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8) + 0x2000 - 64 * scrolly, 0, 64 * scrolly);
    return y - scrolly;
}

static inline int scroll_newline(int y)
{
    int threshold = P8_HEIGHT - GLYPH_HEIGHT;
    if (y <= threshold)
        return y;
    int scrolly = MAX(y - threshold, GLYPH_HEIGHT);
    memmove(m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8), m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8) + 64 * scrolly, 0x2000 - 64 * scrolly);
    memset(m_memory + (m_memory[MEMORY_SCREEN_PHYS] << 8) + 0x2000 - 64 * scrolly, 0, 64 * scrolly);
    return y - scrolly;
}

static inline int left_margin_get(void)
{
    return m_memory[MEMORY_LEFT_MARGIN];
}

static inline void left_margin_set(int x)
{
    m_memory[MEMORY_LEFT_MARGIN] = x;
}

#endif
