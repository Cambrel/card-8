/* top_draw.c — see top_draw.h. */
#include "top_draw.h"

#include <stdio.h>
#include <string.h>

/* PICO-8's font (CC0), characters 32..126, 3 wide and 6 high: bit (row * 3 + column). Made from core/data/pico_font.h. */
static const uint32_t FONT[95] = {
    0x00000, 0x02092, 0x0002d, 0x05f7d, 0x02f9f, 0x052a5, 0x07b9b, 0x0000a,
    0x0224a, 0x02922, 0x055d5, 0x005d0, 0x01400, 0x001c0, 0x02000, 0x01494,
    0x07b6f, 0x07493, 0x073e7, 0x079a7, 0x049ed, 0x079cf, 0x07bc9, 0x04927,
    0x07bef, 0x049ef, 0x00410, 0x01410, 0x04454, 0x00e38, 0x01511, 0x021a7,
    0x0636a, 0x05f70, 0x07ad8, 0x06270, 0x03b58, 0x062f8, 0x012f8, 0x07a70,
    0x05f68, 0x074b8, 0x034b8, 0x05ae8, 0x06248, 0x05bf8, 0x05b58, 0x03b70,
    0x01f70, 0x06750, 0x05758, 0x03870, 0x024b8, 0x06b68, 0x02f68, 0x07f68,
    0x054a8, 0x039e8, 0x07338, 0x0324b, 0x04491, 0x06926, 0x0002a, 0x07000,
    0x00022, 0x05bef, 0x07aef, 0x0624e, 0x07b6b, 0x072cf, 0x012cf, 0x07a4e,
    0x05bed, 0x07497, 0x03497, 0x05aed, 0x07249, 0x05b7f, 0x05b6b, 0x03b6e,
    0x013ef, 0x0676a, 0x05aef, 0x039ce, 0x02497, 0x06b6d, 0x02f6d, 0x07f6d,
    0x05aad, 0x079ed, 0x072a7, 0x064d6, 0x02492, 0x03593, 0x003e0,
};
/* How light each of PICO-8's 32 colours is (0..255). */
static const uint8_t LUMA[32] = {
    0, 43, 69, 88, 105, 88, 195, 244, 85, 172, 219, 140, 143, 126, 165, 215,
    29, 28, 45, 64, 67, 58, 142, 227, 76, 144, 191, 114, 75, 88, 151, 183,
};
/* ...and the colours themselves, as a colour display takes them (RGB565). */
const uint16_t top_palette[32] = {
    0x0000, 0x194a, 0x792a, 0x042a, 0xaa86, 0x5aa9, 0xc618, 0xff9d, 0xf809, 0xfd00, 0xff64, 0x0726, 0x2d7f, 0x83b3, 0xfbb5, 0xfe75,
    0x28c2, 0x10e6, 0x4106, 0x128b, 0x7165, 0x4987, 0xa44f, 0xf76f, 0xb88a, 0xfb64, 0xaf25, 0x05a8, 0x02d6, 0x722c, 0xfb6b, 0xfcf0,
};

static const struct { uint8_t w, h; } SIZE[TOP_LAYOUTS] = {{128, 64}, {128, 32}, {72, 40}, {240, 135}};

int top_width(int layout) { return SIZE[layout].w; }
int top_height(int layout) { return SIZE[layout].h; }
int top_stride(int layout) { return (SIZE[layout].w + 7) / 8; }

typedef struct {
    uint8_t *bits;
    int w, h, stride;
} canvas_t;

static void dot(canvas_t *c, int x, int y, bool on)
{
    if ((unsigned)x >= (unsigned)c->w || (unsigned)y >= (unsigned)c->h) return;
    uint8_t *b = &c->bits[y * c->stride + (x >> 3)];
    if (on) *b |= (uint8_t)(0x80 >> (x & 7));
    else *b &= (uint8_t)~(0x80 >> (x & 7));
}

static void box(canvas_t *c, int x, int y, int w, int h, bool on)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) dot(c, xx, yy, on);
}

/* n characters of s, its top left at x, y, each sc times the font's size. Returns the width. */
static int text(canvas_t *c, int x, int y, const char *s, int n, int sc, bool on)
{
    for (int i = 0; i < n && s[i]; i++) {
        unsigned ch = (unsigned char)s[i];
        if (ch >= 'A' && ch <= 'Z') ch += 32;          /* (the font's capitals live at the small letters) */
        if (ch < 32 || ch > 126) ch = '?';
        const uint32_t g = FONT[ch - 32];
        for (int gy = 0; gy < 6; gy++)
            for (int gx = 0; gx < 3; gx++)
                if ((g >> (gy * 3 + gx)) & 1) box(c, x + (i * 4 + gx) * sc, y + gy * sc, sc, sc, on);
    }
    int len = 0;
    while (len < n && s[len]) len++;
    return len * 4 * sc;
}

static int line(canvas_t *c, int x, int y, const char *s, int sc) { return text(c, x, y, s, 99, sc, true); }

/* A word on a filled plate ("PAD"). Returns its width. */
static int tag(canvas_t *c, int x, int y, const char *s, int sc)
{
    const int w = (int)strlen(s) * 4 * sc + sc;
    box(c, x, y, w, 7 * sc, true);
    text(c, x + sc, y + sc, s, 99, sc, false);
    return w;
}

/* The name, broken at its spaces into at most `lines` lines of `cols`; what does not fit ends in dots. */
static void wrapped(canvas_t *c, int x, int y, const char *s, int cols, int lines, int pitch, int sc)
{
    const int len = (int)strlen(s);
    int at = 0;
    for (int l = 0; l < lines && at < len; l++) {
        while (s[at] == ' ') at++;
        int n = len - at;
        if (n > cols) {
            n = cols;
            if (s[at + n] != ' ')                       /* back to the last space, if there is one not too far */
                for (int k = n; k > cols / 2; k--)
                    if (s[at + k - 1] == ' ' || s[at + k - 1] == '-' || s[at + k - 1] == '_') { n = k; break; }
        }
        const bool more = at + n < len;
        if (l == lines - 1 && more) {                   /* the last line, and there is more: it ends in dots */
            char cut[48];
            if (n > cols - 2) n = cols - 2;
            if (n > (int)sizeof cut - 3) n = (int)sizeof cut - 3;
            memcpy(cut, s + at, (size_t)n);
            while (n > 0 && cut[n - 1] == ' ') n--;
            cut[n] = '.'; cut[n + 1] = '.'; cut[n + 2] = 0;
            line(c, x, y + l * pitch, cut, sc);
        } else {
            text(c, x, y + l * pitch, s + at, n, sc, true);
        }
        at += n;
    }
}

/* The label, sc times its 64 pixels. */
static void art(canvas_t *c, int x, int y, const uint8_t *a, int sc)
{
    for (int yy = 0; yy < TOP_ART; yy++)
        for (int xx = 0; xx < TOP_ART; xx++)
            if (a[yy * 8 + (xx >> 3)] & (0x80 >> (xx & 7))) box(c, x + xx * sc, y + yy * sc, sc, sc, true);
}

/* A speaker and eight steps, as many filled as the volume has. Returns the width. */
static int volume(canvas_t *c, int x, int y, int v, int sc, int step)
{
    static const uint8_t SPEAKER[5] = {0x2, 0x6, 0xE, 0x6, 0x2};    /* 4 wide */
    for (int yy = 0; yy < 5; yy++)
        for (int xx = 0; xx < 4; xx++)
            if (SPEAKER[yy] & (8 >> xx)) box(c, x + xx * sc, y + yy * sc, sc, sc, true);
    const int filled = (v * 8 + 127) / 255, x0 = x + 6 * sc;
    for (int i = 0; i < 8; i++) {
        if (i < filled) box(c, x0 + i * (step + sc), y, step, 5 * sc, true);
        else box(c, x0 + i * (step + sc), y + 4 * sc, step, sc, true);
    }
    return 6 * sc + 8 * (step + sc) - sc;
}

/* A battery, as full as it is, and the number. Returns the width. */
static int battery(canvas_t *c, int x, int y, int percent, int sc)
{
    box(c, x, y, 11 * sc, 6 * sc, true);
    box(c, x + sc, y + sc, 9 * sc, 4 * sc, false);
    box(c, x + 11 * sc, y + 2 * sc, sc, 2 * sc, true);
    const int fill = (percent * 7 + 50) / 100;
    if (fill > 0) box(c, x + 2 * sc, y + 2 * sc, fill * sc, 2 * sc, true);
    char n[8];
    snprintf(n, sizeof n, "%d%%", percent);
    return 14 * sc + line(c, x + 14 * sc, y, n, sc);
}

/* What stands under the name: how long it has been played, or (in the list) who we are. */
static void under(const top_state_t *s, char *out, size_t size, bool brief)
{
    if (!s->in_game) snprintf(out, size, brief ? "CARD-8" : "CARD-8 %s", s->version);
    else if (s->minutes < 1) snprintf(out, size, "PLAYING");
    else if (s->minutes < 600) snprintf(out, size, "%d MIN", s->minutes);
    else snprintf(out, size, "%d H", s->minutes / 60);
}

static int tags(canvas_t *c, int x, int y, const top_state_t *s, int sc)
{
    const int x0 = x;
    if (s->pad) x += tag(c, x, y, "PAD", sc) + 2 * sc;
    if (s->tilt) x += tag(c, x, y, "TILT", sc) + 2 * sc;
    return x - x0;
}

void top_draw(const top_state_t *s, int layout, uint8_t *bits)
{
    canvas_t cv = {bits, top_width(layout), top_height(layout), top_stride(layout)};
    canvas_t *c = &cv;
    char sub[20];
    const char *name = s->title[0] ? s->title : "CARD-8";
    memset(bits, 0, (size_t)(cv.stride * cv.h));

    switch (layout) {
    case TOP_128x64:                                    /* the label on the left, the rest beside it */
        if (s->has_art) art(c, 0, 0, s->art, 1);
        wrapped(c, 68, 1, name, 15, 3, 7, 1);
        under(s, sub, sizeof sub, false);
        line(c, 68, 25, sub, 1);
        tags(c, 68, 35, s, 1);
        volume(c, 68, 47, s->volume, 1, 5);
        if (s->battery >= 0) battery(c, 68, 56, s->battery, 1);
        break;

    case TOP_128x32:                                    /* no room for a label: the name, large if it fits */
        if (strlen(name) <= 16) line(c, 0, 1, name, 2);
        else wrapped(c, 0, 1, name, 32, 2, 7, 1);
        under(s, sub, sizeof sub, true);
        tags(c, line(c, 0, 16, sub, 1) + 4, 15, s, 1);
        volume(c, 0, 26, s->volume, 1, 3);
        if (s->battery >= 0) battery(c, 128 - 31, 26, s->battery, 1);
        break;

    case TOP_72x40:
        wrapped(c, 0, 1, name, 18, 2, 7, 1);
        under(s, sub, sizeof sub, true);
        tags(c, line(c, 0, 16, sub, 1) + 4, 15, s, 1);
        volume(c, 0, 25, s->volume, 1, 3);
        if (s->battery >= 0) battery(c, 0, 33, s->battery, 1);
        break;

    case TOP_240x135:                                   /* everything twice the size, the label on the left */
        if (s->has_art) art(c, 4, 3, s->art, 2);
        wrapped(c, 144, 6, name, 11, 3, 14, 2);
        under(s, sub, sizeof sub, false);
        line(c, 144, 54, sub, 2);
        tags(c, 144, 74, s, 2);
        volume(c, 144, 98, s->volume, 2, 8);
        if (s->battery >= 0) battery(c, 144, 116, s->battery, 2);
        break;
    }
}

int top_art(const uint8_t *px, int side, uint8_t *out)
{
    /* an ordered 4x4 pattern: the picture stays made of pixels, as the label is */
    static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    /* the colour a colour display shows it in: a dark colour's lighter relative */
    static const uint8_t LIGHTER[32] = {7,  12, 14, 11, 9, 6, 6,  7,  8, 9,  10, 11, 12, 13, 14, 15,
                                        9,  12, 14, 12, 9, 6, 22, 23, 8, 25, 26, 27, 28, 13, 30, 31};
    static const uint32_t GREYS = 1u << 0 | 1u << 5 | 1u << 6 | 1u << 7 | 1u << 16 | 1u << 21 | 1u << 22;
    const int step = side / TOP_ART;                    /* 2: a label; 0: the emblem, each pixel twice */
    uint32_t count[32] = {0}, total = 0;
    uint8_t order[32], level[32] = {0};
    int used = 0;
    memset(out, 0, TOP_ART_BYTES);

    for (int i = 0; i < side * side; i++) {
        if (px[i] == 255) continue;
        count[px[i] & 31]++;
        total++;
    }
    if (!total) return 7;

    /* Its colours, from the darkest to the lightest. How light each is drawn
     * is its place among them, by how much of the label is darker: two colours
     * that are as light as each other (red lines on purple) still come apart,
     * and a label that is nearly all dark keeps its few light pixels light. */
    for (int c = 0; c < 32; c++) {
        if (!count[c]) continue;
        int k = used++;
        for (; k > 0 && LUMA[order[k - 1]] > LUMA[c]; k--) order[k] = order[k - 1];
        order[k] = (uint8_t)c;
    }
    const int first = order[0], last = order[used - 1];
    int lo = LUMA[first], hi = LUMA[last];
    if (hi - lo >= 48) { lo = 0; hi = 255; }            /* (hardly any contrast: as dark or light as it is) */
    if (used == 1) {
        level[first] = LUMA[first];
    } else {
        const uint32_t span = 2 * total - count[first] - count[last];
        uint32_t below = 0;
        for (int k = 0; k < used; k++) {
            const int c = order[k];
            const uint32_t place = (2 * below + count[c] - count[first]) * 255u / span;   /* 0 the darkest .. 255 */
            level[c] = (uint8_t)(lo + (int)place * (hi - lo) / 255);
            below += count[c];
        }
    }
    /* what there is most of is the ground: on a dark one the light details are
     * kept when two pixels become one (a title in thin letters), on a light one the dark */
    int ground = first;
    for (int c = 0; c < 32; c++)
        if (count[c] > count[ground]) ground = c;
    const bool dark = level[ground] < 128;

    for (int y = 0; y < TOP_ART; y++) {
        for (int x = 0; x < TOP_ART; x++) {
            int l;
            if (step >= 2) {
                int sum = 0, n = 0, most = 0, least = 255;
                for (int yy = 0; yy < step; yy++)
                    for (int xx = 0; xx < step; xx++) {
                        const uint8_t p = px[(y * step + yy) * side + x * step + xx];
                        const int v = p == 255 ? 0 : level[p & 31];
                        sum += v;
                        n++;
                        if (v > most) most = v;
                        if (v < least) least = v;
                    }
                l = (sum / n + (dark ? most : least)) / 2;
            } else {
                const uint8_t p = px[(y * side / TOP_ART) * side + x * side / TOP_ART];
                l = p == 255 ? 0 : level[p & 31];
            }
            /* (PICO-8's white is a warm one, not the lightest there could be: it still counts as all lit) */
            if (l > BAYER[y & 3][x & 3] * 15 + 7) out[y * 8 + (x >> 3)] |= (uint8_t)(0x80 >> (x & 7));
        }
    }

    /* the colour most of its light is in, if it has colour to speak of (else white) */
    uint32_t all = 0, coloured = 0, most = 0;
    int best = 7;
    for (int c = 0; c < 32; c++) {
        const uint32_t light = count[c] * level[c];
        all += light;
        if (GREYS >> c & 1) continue;
        coloured += light;
        if (light > most) { most = light; best = c; }
    }
    return coloured * 4 >= all && most ? LIGHTER[best] : 7;
}

void top_title(char *dst, const char *src)
{
    int n = 0;
    bool gap = false;
    for (; src && *src && n < 39; src++) {
        const unsigned char ch = (unsigned char)*src;
        if (ch >= 0x80 && ch < 0xC0) continue;          /* the rest of a character already written as "?" */
        char out = ch >= 0xC0 ? '?' : ch < 32 ? ' ' : ch == '_' ? ' ' : (char)ch;
        if (out == ' ') {                               /* runs of spaces are one; none at the ends */
            gap = n > 0;
            continue;
        }
        if (gap && n < 38) dst[n++] = ' ';
        gap = false;
        if (out >= 'a' && out <= 'z') out = (char)(out - 32);
        dst[n++] = out;
    }
    dst[n] = 0;
}
