// Ui.cpp — see Ui.h.
#include "Ui.h"

#include <M5Cardputer.h>
#include <limits.h>
#include <math.h>

#include "Board.h"
#include "pico_font.h"            // PICO-8's own font sheet (core/data), 128x128, 4 bits a pixel
#include "ui_assets.h"            // the icons, and letters with accents as plain ones (in flash)

#ifdef UI_PREVIEW
void uiPreviewFrame();            // tools/ui_preview: a picture of every frame
void uiPreviewFrameBegin(int y0, int y1);
#endif

namespace ui {

namespace {

constexpr int BAND = 16;                          // rows painted and sent at a time
constexpr size_t BAND_BYTES = (size_t)W * BAND * 2;

uint16_t *s_buf[2];               // the bands (DMA-capable): one is sent while the other is painted
int s_which;
uint16_t *s_px;                   // the band being painted...
int s_by0, s_by1;                 // ...its rows [by0, by1)...
int s_fy1;                        // ...and where the frame ends
bool s_inFrame, s_painted;
uint32_t s_frameNo;
uint32_t s_frameUs;               // when the last frame began (micros)
int s_cx0, s_cy0, s_cx1, s_cy1;   // what may be drawn now: the clip within the band
int s_fadeL, s_fadeR;             // type thins out over this many pixels at the clip's left / right edge
Overlay s_overlay;                // drawn over every frame, last

const uint32_t RGB[32] = {
    0x000000, 0x1d2b53, 0x7e2553, 0x008751, 0xab5236, 0x5f574f, 0xc2c3c7, 0xfff1e8,
    0xff004d, 0xffa300, 0xffec27, 0x00e436, 0x29adff, 0x83769c, 0xff77a8, 0xffccaa,
    0x291814, 0x111d35, 0x422136, 0x125359, 0x742f29, 0x49333b, 0xa28879, 0xf3ef7d,
    0xbe1250, 0xff6c24, 0xa8e72e, 0x00b543, 0x065ab5, 0x754665, 0xff6e59, 0xff9d81};
uint16_t s_pal[32];               // the same as display colours


// ordered dither (4x4): smooth backdrops in the display's 5-6-5 bits without bands
const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

inline uint16_t to565(Rgb c)
{
    return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

inline int alpha32(int a) { return a <= 0 ? 0 : a >= 255 ? 32 : (a * 33) >> 8; }   // 0..255 -> 0..32

// d and s mixed, a (0..32) of s
inline uint16_t blend(uint16_t d, uint16_t s, int a)
{
    uint32_t dd = (d | ((uint32_t)d << 16)) & 0x07E0F81F;
    uint32_t ss = (s | ((uint32_t)s << 16)) & 0x07E0F81F;
    uint32_t r = ((ss * (uint32_t)a + dd * (uint32_t)(32 - a)) >> 5) & 0x07E0F81F;
    return (uint16_t)(r | (r >> 16));
}

inline uint16_t *rowAt(int y) { return s_px + (y - s_by0) * W; }

// [x0, x1) of a row, clipped
inline void span(uint16_t *dst, int x0, int x1, uint16_t col, int a)
{
    if (x0 < s_cx0) x0 = s_cx0;
    if (x1 > s_cx1) x1 = s_cx1;
    if (a >= 32) for (int x = x0; x < x1; x++) dst[x] = col;
    else if (a > 0) for (int x = x0; x < x1; x++) dst[x] = blend(dst[x], col, a);
}

inline void put(uint16_t *dst, int x, uint16_t col, int a)
{
    if (x < s_cx0 || x >= s_cx1 || a <= 0) return;
    dst[x] = a >= 32 ? col : blend(dst[x], col, a);
}

// How much of a pixel a rounded corner of radius r covers (0..1): the pixel dx
// columns and t rows in from the shape's own corner.
float cornerCover(int r, int dx, int t)
{
    if (dx < 0 || t < 0) return 0.0f;
    if (dx >= r || t >= r) return 1.0f;
    float px = r - dx - 0.5f, py = r - t - 0.5f;
    float c = r - sqrtf(px * px + py * py) + 0.5f;
    return c <= 0.0f ? 0.0f : c >= 1.0f ? 1.0f : c;
}

// The same for all of a corner, as 0..32, kept for the radius last asked for:
// [t * r + dx].
constexpr int MAX_R = 24;
uint8_t *s_corner;                // (taken with the bands: no RAM of a cart's is kept for it)
int s_cornerR = -1;

const uint8_t *corner(int r)
{
    if (r != s_cornerR) {
        for (int t = 0; t < r; t++)
            for (int dx = 0; dx < r; dx++) s_corner[t * r + dx] = (uint8_t)(cornerCover(r, dx, t) * 32.0f + 0.5f);
        s_cornerR = r;
    }
    return s_corner;
}

inline int fitRadius(int r, int w, int h)
{
    if (r > MAX_R) r = MAX_R;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    return r < 0 ? 0 : r;
}

// ---- text -------------------------------------------------------------------------------

uint32_t nextChar(const uint8_t *&p)
{
    uint32_t c = *p++;
    if (c < 0x80) return c;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!more) return '?';
    c &= 0x3Fu >> more;
    while (more-- && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
    return c;
}

// PICO-8's font: each character 3x5 in a 4x6 cell (the symbols 128..255: 7x5
// in 8x6), drawn at 1, 2 or 3 times its size.
inline int scaleOf(Font f) { return f == SMALL ? 1 : f == LIST ? 2 : 3; }
constexpr uint8_t DOTS = 144;                     // … (drawn here: PICO-8's own is as wide as two letters)
inline int advanceOf(uint8_t ch) { return ch == DOTS ? 6 : ch >= 128 ? 8 : 4; }

// The PICO-8 character shown for a code point. PICO-8 draws its lower case as
// capitals (and its upper case as small capitals): everything reads as
// capitals, as PICO-8's own menus do. Accents go (the font has none).
uint8_t p8char(uint32_t cp)
{
    if (cp >= 'A' && cp <= 'Z') return (uint8_t)(cp + 32);
    if (cp >= 32 && cp < 127) return (uint8_t)cp;
    if (cp >= 0xA0 && cp < 0xA0 + sizeof UI_FOLD) {
        uint8_t c = (uint8_t)UI_FOLD[cp - 0xA0];
        return c >= 'A' && c <= 'Z' ? (uint8_t)(c + 32) : c;
    }
    switch (cp) {
    case 0x2026: return DOTS;
    case 0x2013: case 0x2014: return '-';
    case 0x2018: case 0x2019: return '\'';
    case 0x201C: case 0x201D: return '"';
    case 0x2022: return 134;                      // • as PICO-8's ●
    default: return '?';
    }
}

// One character, its baseline at y (the font's 5 rows end there).
void glyph(int x, int y, uint8_t ch, int sc, uint16_t col, int a32)
{
    const int sx = (ch % 16) * 8, sy = (ch / 16) * 8, w = advanceOf(ch) - 1;
    const int top = y - 5 * sc;
    if (top >= s_cy1 || top + 6 * sc <= s_cy0 || x >= s_cx1 || x + w * sc <= s_cx0) return;
    const bool fades = s_fadeL || s_fadeR;
    for (int gy = 0; gy < 6; gy++) {
        const uint8_t *src = font_map + (sy + gy) * 64;
        for (int gx = 0; gx < w; gx++) {
            const int px = sx + gx;
            if (ch == DOTS ? !(gy == 4 && !(gx & 1)) : (((px & 1) ? src[px >> 1] >> 4 : src[px >> 1]) & 15) != 7) continue;
            for (int yy = top + gy * sc; yy < top + (gy + 1) * sc; yy++) {
                if (yy < s_cy0 || yy >= s_cy1) continue;
                uint16_t *dst = rowAt(yy);
                for (int xx = x + gx * sc; xx < x + (gx + 1) * sc; xx++) {
                    if (xx < s_cx0 || xx >= s_cx1) continue;
                    int k = a32;
                    if (fades) {                  // thinner the nearer the clip's edge
                        int l = xx - s_cx0 + 1, r = s_cx1 - xx;
                        if (l <= s_fadeL) k = k * l / (s_fadeL + 1);
                        if (r <= s_fadeR) k = k * r / (s_fadeR + 1);
                        if (k <= 0) continue;
                    }
                    dst[xx] = k >= 32 ? col : blend(dst[xx], col, k);
                }
            }
        }
    }
}

void blit(const uint8_t *src, int w, int h, int gx, int gy, uint16_t col, const uint8_t *alut)
{
    int stride = (w + 1) >> 1;
    int y0 = gy < s_cy0 ? s_cy0 : gy, y1 = gy + h > s_cy1 ? s_cy1 : gy + h;
    int x0 = gx < s_cx0 ? s_cx0 : gx, x1 = gx + w > s_cx1 ? s_cx1 : gx + w;
    if (x0 >= x1) return;
    const bool fades = s_fadeL || s_fadeR;
    for (int y = y0; y < y1; y++) {
        const uint8_t *line = src + (y - gy) * stride;
        uint16_t *dst = rowAt(y);
        for (int x = x0; x < x1; x++) {
            int i = x - gx;
            uint8_t v = (i & 1) ? line[i >> 1] >> 4 : line[i >> 1] & 15;
            if (!v) continue;
            int a = alut[v];
            if (fades) {                          // thinner the nearer the clip's edge
                int l = x - s_cx0 + 1, r = s_cx1 - x;
                if (l <= s_fadeL) a = a * l / (s_fadeL + 1);
                if (r <= s_fadeR) a = a * r / (s_fadeR + 1);
                if (a <= 0) continue;
            }
            dst[x] = a >= 32 ? col : blend(dst[x], col, a);
        }
    }
}

// what each of the 16 levels of a glyph's pixels is worth at alpha a
inline void alphaLut(uint8_t *lut, int a)
{
    if (a > 255) a = 255;
    for (int v = 0; v < 16; v++) lut[v] = (uint8_t)((v * a * 32 + 15 * 127) / (15 * 255));
}

// How far the text moves the pen, in pixels (its width plus one gap); draws
// it too when draw is set. n: at most that many bytes of s.
int run(Font font, int x, int y, const char *s, int n, bool draw, Rgb c, int a)
{
    const int sc = scaleOf(font);
    draw = draw && s_inFrame && a > 0 && y + sc > s_cy0 && y - 5 * sc < s_cy1;
    const uint16_t col = to565(c);
    const int a32 = alpha32(a);
    int pen = x;
    const uint8_t *p = (const uint8_t *)s;
    while (n > 0 && *p) {
        const uint8_t *from = p;
        uint32_t cp = nextChar(p);
        n -= (int)(p - from);
        if (cp < 32) continue;
        uint8_t ch = p8char(cp);
        if (draw) glyph(pen, y, ch, sc, col, a32);
        pen += advanceOf(ch) * sc;
    }
    return pen - x;
}

// what shows: the pen's way less the gap after the last character
inline int shownWidth(Font f, int advance) { return advance > 0 ? advance - scaleOf(f) : 0; }

// ---- colour for the backdrop ---------------------------------------------------------------

void toHsv(float r, float g, float b, float &h, float &s, float &v)
{
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    v = mx;
    float d = mx - mn;
    s = mx > 0.0f ? d / mx : 0.0f;
    if (d <= 0.0f) { h = 0.0f; return; }
    if (mx == r) h = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) h = (b - r) / d + 2.0f;
    else h = (r - g) / d + 4.0f;
    h /= 6.0f;
}

void fromHsv(float h, float s, float v, float &r, float &g, float &b)
{
    float f = h * 6.0f;
    int i = (int)f;
    f -= i;
    float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
}

}  // namespace

// ---- the bands ---------------------------------------------------------------------------

uint16_t rgb565(uint8_t c) { return to565(RGB[c & 31]); }
Rgb pico(uint8_t c) { return RGB[c & 31]; }

bool begin()
{
    if (s_buf[0]) return true;
    for (int i = 0; i < 32; i++) s_pal[i] = to565(RGB[i]);
    for (auto &b : s_buf) b = (uint16_t *)heap_caps_malloc(BAND_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    s_corner = (uint8_t *)malloc(MAX_R * MAX_R);
    s_cornerR = -1;
    if (!s_buf[0] || !s_buf[1] || !s_corner) {
        end();
        return false;
    }
    return true;
}

void end()
{
    if (s_buf[0] || s_buf[1]) M5Cardputer.Display.waitDMA();     // a band may still be on its way
    for (auto &b : s_buf) {
        if (b) heap_caps_free(b);
        b = nullptr;
    }
    free(s_corner);
    s_corner = nullptr;
    s_cornerR = -1;
    s_inFrame = false;
}

bool ready() { return s_buf[0] != nullptr; }

void frameBegin(int y0, int y1)
{
    s_inFrame = false;
    if (!s_buf[0]) return;
    if (y0 < 0) y0 = 0;
    if (y1 > H) y1 = H;
    if (y0 >= y1) return;
    s_fy1 = y1;
    s_by0 = s_by1 = y0;
    s_painted = false;
    s_frameNo++;
    s_frameUs = micros();
#ifdef UI_PREVIEW
    uiPreviewFrameBegin(y0, y1);
#endif
    board::lockDisplay();
    M5Cardputer.Display.startWrite();
    s_inFrame = true;
}

bool frameBand()
{
    if (!s_inFrame) return false;
    auto &d = M5Cardputer.Display;
    if (s_painted) {                              // the band just painted goes out, as the display wants it
        if (s_overlay) {
            noClip();
            s_overlay();
        }
        int n = (s_by1 - s_by0) * W;
        uint16_t *p = s_px;
        for (int i = 0; i < n; i++) p[i] = (uint16_t)((p[i] << 8) | (p[i] >> 8));
        d.setAddrWindow(0, s_by0, W, s_by1 - s_by0);
        d.writePixelsDMA(p, n, false);
        s_which ^= 1;                             // (it is not touched again before the other has gone)
    }
    if (s_by1 >= s_fy1) {
        d.endWrite();
        board::unlockDisplay();
        s_inFrame = false;
#ifdef UI_PREVIEW
        uiPreviewFrame();
#endif
        return false;
    }
    s_by0 = s_by1;
    s_by1 = s_by0 + BAND < s_fy1 ? s_by0 + BAND : s_fy1;
    s_px = s_buf[s_which];
    s_painted = true;
    noClip();
    return true;
}

void clip(int x, int y, int w, int h)
{
    s_cx0 = x < 0 ? 0 : x;
    s_cx1 = x + w > W ? W : x + w;
    s_cy0 = y < s_by0 ? s_by0 : y;
    s_cy1 = y + h > s_by1 ? s_by1 : y + h;
    if (s_cx1 < s_cx0) s_cx1 = s_cx0;
    if (s_cy1 < s_cy0) s_cy1 = s_cy0;
    s_fadeL = s_fadeR = 0;
}

void noClip()
{
    s_cx0 = 0;
    s_cx1 = W;
    s_cy0 = s_by0;
    s_cy1 = s_by1;
    s_fadeL = s_fadeR = 0;
}

void fade(int left, int right)
{
    s_fadeL = left < 0 ? 0 : left;
    s_fadeR = right < 0 ? 0 : right;
}

void setOverlay(Overlay o) { s_overlay = o; }

uint32_t frameNo() { return s_frameNo; }

uint32_t msToFrame()
{
    uint32_t since = micros() - s_frameUs;
    return since >= FRAME_US ? 0 : (FRAME_US - since + 999) / 1000;
}

void waitFrame()
{
    uint32_t ms = msToFrame();
    if (ms) delay(ms);
}

bool bandHas(int y) { return s_inFrame && y >= s_by0 && y < s_by1; }

// ---- shapes -------------------------------------------------------------------------------

void fill(Rgb c)
{
    if (!s_inFrame) return;
    uint16_t col = to565(c);
    for (int y = s_cy0; y < s_cy1; y++) span(rowAt(y), s_cx0, s_cx1, col, 32);
}

void rect(int x, int y, int w, int h, Rgb c, int a)
{
    if (!s_inFrame) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + h > s_cy1 ? s_cy1 : y + h;
    uint16_t col = to565(c);
    int a32 = alpha32(a);
    for (int yy = y0; yy < y1; yy++) span(rowAt(yy), x, x + w, col, a32);
}

void round(int x, int y, int w, int h, int r, Rgb c, int a)
{
    if (!s_inFrame || w <= 0 || h <= 0) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + h > s_cy1 ? s_cy1 : y + h;
    if (y0 >= y1 || x >= s_cx1 || x + w <= s_cx0) return;
    r = fitRadius(r, w, h);
    const uint8_t *cov = corner(r);
    uint16_t col = to565(c);
    int a32 = alpha32(a);
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *dst = rowAt(yy);
        int t = yy - y < y + h - 1 - yy ? yy - y : y + h - 1 - yy;
        if (t >= r) {
            span(dst, x, x + w, col, a32);
            continue;
        }
        span(dst, x + r, x + w - r, col, a32);
        const uint8_t *cr = cov + t * r;
        for (int dx = 0; dx < r; dx++) {
            int ca = (cr[dx] * a32) >> 5;
            put(dst, x + dx, col, ca);
            put(dst, x + w - 1 - dx, col, ca);
        }
    }
}

void ring(int x, int y, int w, int h, int r, Rgb c, int a)
{
    if (!s_inFrame || w <= 1 || h <= 1) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + h > s_cy1 ? s_cy1 : y + h;
    if (y0 >= y1) return;
    r = fitRadius(r, w, h);
    if (r < 1) r = 1;
    uint16_t col = to565(c);
    int a32 = alpha32(a);
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *dst = rowAt(yy);
        int t = yy - y < y + h - 1 - yy ? yy - y : y + h - 1 - yy;
        if (t == 0) span(dst, x + r, x + w - r, col, a32);
        if (t >= r) {
            put(dst, x, col, a32);
            put(dst, x + w - 1, col, a32);
            continue;
        }
        for (int dx = 0; dx < r; dx++) {
            float cv = cornerCover(r, dx, t) - cornerCover(r - 1, dx - 1, t - 1);
            int ca = (int)(cv * a32 + 0.5f);
            put(dst, x + dx, col, ca);
            put(dst, x + w - 1 - dx, col, ca);
        }
    }
}

void gradient(int x, int y, int w, int h, int r, Rgb top, Rgb bottom, int a)
{
    if (!s_inFrame || w <= 0 || h <= 1) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + h > s_cy1 ? s_cy1 : y + h;
    int x0 = x < s_cx0 ? s_cx0 : x, x1 = x + w > s_cx1 ? s_cx1 : x + w;
    if (y0 >= y1 || x0 >= x1) return;
    r = fitRadius(r, w, h);
    const uint8_t *cov = corner(r);
    int a32 = alpha32(a);
    int tr = (top >> 16) & 255, tg = (top >> 8) & 255, tb = top & 255;
    int br = (bottom >> 16) & 255, bg = (bottom >> 8) & 255, bb = bottom & 255;
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *dst = rowAt(yy);
        int k = ((yy - y) << 8) / (h - 1);                          // 0..256 down the shape
        int r16 = (tr << 8) + (br - tr) * k, g16 = (tg << 8) + (bg - tg) * k, b16 = (tb << 8) + (bb - tb) * k;
        int t = yy - y < y + h - 1 - yy ? yy - y : y + h - 1 - yy;
        const uint8_t *bay = BAYER[yy & 3];
        for (int xx = x0; xx < x1; xx++) {
            int ca = a32;
            if (t < r) {
                int dx = xx - x < x + w - 1 - xx ? xx - x : x + w - 1 - xx;
                if (dx < r) ca = (cov[t * r + dx] * a32) >> 5;
            }
            if (ca <= 0) continue;
            int th = bay[xx & 3];
            int r5 = (r16 + (th << 7)) >> 11, g6 = (g16 + (th << 6)) >> 10, b5 = (b16 + (th << 7)) >> 11;
            uint16_t col = (uint16_t)(((r5 > 31 ? 31 : r5) << 11) | ((g6 > 63 ? 63 : g6) << 5) | (b5 > 31 ? 31 : b5));
            dst[xx] = ca >= 32 ? col : blend(dst[xx], col, ca);
        }
    }
}

void shadow(int x, int y, int w, int h, int r, int blur, int a)
{
    if (!s_inFrame || blur <= 0 || a <= 0) return;
    int y0 = y - blur < s_cy0 ? s_cy0 : y - blur, y1 = y + h + blur > s_cy1 ? s_cy1 : y + h + blur;
    int x0 = x - blur < s_cx0 ? s_cx0 : x - blur, x1 = x + w + blur > s_cx1 ? s_cx1 : x + w + blur;
    if (y0 >= y1 || x0 >= x1) return;
    r = fitRadius(r, w, h);
    // the distance from the shape: beyond the straight parts by q, around a corner by sqrt(qx2 + qy2) - r;
    // how dark at d: (1 - d / blur)^2
    const float hx = w * 0.5f - r, hy = h * 0.5f - r, cx = x + w * 0.5f, cy = y + h * 0.5f;
    const float inv = 1.0f / blur;
    const int a32 = alpha32(a);
    auto dark = [&](float d) { float k = 1.0f - d * inv; return k <= 0.0f ? 0 : (int)(k * k * a32 + 0.5f); };
    // beside a straight edge the distance is a whole number and a half: a table of them
    uint8_t side[32];
    const int nb = blur < 32 ? blur : 32;
    for (int k = 0; k < nb; k++) side[k] = (uint8_t)dark(k + 0.5f);
    for (int yy = y0; yy < y1; yy++) {
        uint16_t *dst = rowAt(yy);
        float qy = fabsf(yy + 0.5f - cy) - hy;
        if (qy <= 0.0f) {                         // beside the shape: its left and right edges
            for (int k = 0; k < nb; k++) {
                int xl = x - 1 - k, xr = x + w + k;
                if (side[k] && xl >= x0 && xl < x1) dst[xl] = blend(dst[xl], 0, side[k]);
                if (side[k] && xr >= x0 && xr < x1) dst[xr] = blend(dst[xr], 0, side[k]);
            }
            continue;
        }
        if (qy - r >= blur) continue;             // above or below all of it
        // over or under the straight part: one darkness for the row
        const int mid = qy > r ? dark(qy - r) : 0;   // (not inside the shape: it covers that)
        int m0 = x + r, m1 = x + w - r;           // where qx <= 0
        if (m0 < x0) m0 = x0;
        if (m1 > x1) m1 = x1;
        if (mid > 0)
            for (int xx = m0; xx < m1; xx++) dst[xx] = blend(dst[xx], 0, mid);
        // round the corners
        for (int xx = x0; xx < x1; xx++) {
            if (xx == m0 && m1 > m0) { xx = m1 - 1; continue; }
            float qx = fabsf(xx + 0.5f - cx) - hx;
            float d = (qx > 0.0f ? sqrtf(qx * qx + qy * qy) : qy) - r;
            if (d <= 0.0f) continue;
            int ca = dark(d);
            if (ca > 0) dst[xx] = blend(dst[xx], 0, ca);
        }
    }
}

// ---- the backdrop -------------------------------------------------------------------------------

Mesh meshOf(Rgb tl, Rgb tr, Rgb bl, Rgb br)
{
    Mesh m;
    const Rgb in[4] = {tl, tr, bl, br};
    for (int i = 0; i < 4; i++) {
        m.c[i][0] = (uint8_t)(in[i] >> 16);
        m.c[i][1] = (uint8_t)(in[i] >> 8);
        m.c[i][2] = (uint8_t)in[i];
    }
    return m;
}

Mesh meshMix(const Mesh &a, const Mesh &b, float t)
{
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    Mesh m;
    int k = (int)(t * 256.0f);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++) m.c[i][j] = (uint8_t)(a.c[i][j] + (((int)b.c[i][j] - a.c[i][j]) * k >> 8));
    return m;
}

Mesh meshFromCover(const uint8_t *px)
{
    // each quarter of the picture: its average colour, colourful pixels counting for more
    uint16_t count[4][32];        // (on the stack: kept nowhere once the label is read)
    memset(count, 0, sizeof count);
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) count[((y >> 6) << 1) | (x >> 6)][px[y * 128 + x] & 31]++;
    Mesh m;
    for (int q = 0; q < 4; q++) {
        float tr = 0, tg = 0, tb = 0, tw = 0;
        for (int i = 0; i < 32; i++) {
            if (!count[q][i]) continue;
            float r = ((RGB[i] >> 16) & 255) / 255.0f, g = ((RGB[i] >> 8) & 255) / 255.0f, b = (RGB[i] & 255) / 255.0f;
            float mx = r > g ? (r > b ? r : b) : (g > b ? g : b), mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            float w = count[q][i] * (1.0f + 3.0f * (mx - mn));
            tr += r * w; tg += g * w; tb += b * w; tw += w;
        }
        float r = tr / tw, g = tg / tw, b = tb / tw, h, s, v;
        toHsv(r, g, b, h, s, v);
        // deep and saturated: light enough to have a colour, dark enough for white text
        float s2 = s * 1.5f + 0.08f, v2 = 0.20f + 0.22f * (v * 1.4f > 1.0f ? 1.0f : v * 1.4f);
        if (s2 > 1.0f) s2 = 1.0f;
        fromHsv(h, s2, v2, r, g, b);
        // a picture with little colour leans on PICO-8's dark blue: never plain black
        float k = 0.35f + s * 1.2f;
        if (k > 1.0f) k = 1.0f;
        const float base[3] = {0.055f, 0.07f, 0.15f};
        m.c[q][0] = (uint8_t)(255.0f * (base[0] * (1 - k) + r * k));
        m.c[q][1] = (uint8_t)(255.0f * (base[1] * (1 - k) + g * k));
        m.c[q][2] = (uint8_t)(255.0f * (base[2] * (1 - k) + b * k));
    }
    return m;
}

void MeshEase::jump(const Mesh &m)
{
    for (int i = 0; i < 12; i++) v[i] = m.c[i / 3][i % 3];
    set = true;
}

bool MeshEase::step(const Mesh &target, float k)
{
    if (!set) {
        jump(target);
        return false;
    }
    bool moving = false;
    for (int i = 0; i < 12; i++) {
        float d = target.c[i / 3][i % 3] - v[i];
        if (d > 0.5f || d < -0.5f) {
            v[i] += d * k;
            moving = true;
        } else {
            v[i] += d;
        }
    }
    return moving;
}

Mesh MeshEase::now(float dim) const
{
    Mesh m;
    for (int i = 0; i < 12; i++) {
        float f = v[i] * dim + 0.5f;
        m.c[i / 3][i % 3] = (uint8_t)(f < 0.0f ? 0.0f : f > 255.0f ? 255.0f : f);
    }
    return m;
}

void backdrop(const Mesh &m)
{
    if (!s_inFrame) return;
    // The corners kept below 249 so that no channel can run over when dithered
    // (the meshes are all far darker): no checks per pixel.
    uint8_t c[4][3];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++) c[i][j] = m.c[i][j] > 248 ? 248 : m.c[i][j];
    for (int yy = s_cy0; yy < s_cy1; yy++) {
        uint16_t *dst = rowAt(yy);
        const int v = (yy << 8) / (H - 1);        // 0..256 down the screen
        int32_t val[3], step[3];
        for (int j = 0; j < 3; j++) {
            int32_t l = (c[0][j] << 16) + ((int32_t)c[2][j] - c[0][j]) * v * 256;
            int32_t rr = (c[1][j] << 16) + ((int32_t)c[3][j] - c[1][j]) * v * 256;
            step[j] = (rr - l) / (W - 1);
            val[j] = l + step[j] * s_cx0;
        }
        int32_t r = val[0], g = val[1], b = val[2];
        const int32_t sr = step[0], sg = step[1], sb = step[2];
        const uint8_t *bay = BAYER[yy & 3];
        // the ordered dither's four thresholds of this row, for 5 and 6 bits
        const int32_t t5[4] = {bay[0] << 15, bay[1] << 15, bay[2] << 15, bay[3] << 15};
        const int32_t t6[4] = {bay[0] << 14, bay[1] << 14, bay[2] << 14, bay[3] << 14};
#define UI_PX(k)                                                                                       \
    dst[xx + (k)] = (uint16_t)((((r + t5[((xx + (k)) & 3)]) >> 19) << 11) | (((g + t6[((xx + (k)) & 3)]) >> 18) << 5) | \
                               ((b + t5[((xx + (k)) & 3)]) >> 19));                                    \
    r += sr;                                                                                           \
    g += sg;                                                                                           \
    b += sb;
        int xx = s_cx0;
        for (; xx < s_cx1 && (xx & 3); xx++) { UI_PX(0) }
        for (; xx + 4 <= s_cx1; xx += 4) { UI_PX(0) UI_PX(1) UI_PX(2) UI_PX(3) }
        for (; xx < s_cx1; xx++) { UI_PX(0) }
#undef UI_PX
    }
}

// ---- pictures -------------------------------------------------------------------------------

void cover(int x, int y, const uint8_t *px, int r, int a)
{
    if (!s_inFrame || !px || a <= 0) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + 128 > s_cy1 ? s_cy1 : y + 128;
    int x0 = x < s_cx0 ? s_cx0 : x, x1 = x + 128 > s_cx1 ? s_cx1 : x + 128;
    if (y0 >= y1 || x0 >= x1) return;
    r = fitRadius(r, 128, 128);
    const uint8_t *cov = corner(r);
    int a32 = alpha32(a);
    for (int yy = y0; yy < y1; yy++) {
        const uint8_t *src = px + (yy - y) * 128;
        uint16_t *dst = rowAt(yy);
        int t = yy - y < y + 127 - yy ? yy - y : y + 127 - yy;
        if (a32 >= 32 && t >= r) {
            for (int xx = x0; xx < x1; xx++) dst[xx] = s_pal[src[xx - x] & 31];
            continue;
        }
        for (int xx = x0; xx < x1; xx++) {
            int ca = a32;
            if (t < r) {
                int dx = xx - x < x + 127 - xx ? xx - x : x + 127 - xx;
                if (dx < r) ca = (cov[t * r + dx] * a32) >> 5;
            }
            if (ca <= 0) continue;
            uint16_t c = s_pal[src[xx - x] & 31];
            dst[xx] = ca >= 32 ? c : blend(dst[xx], c, ca);
        }
    }
}

void sprite(int x, int y, int w, int h, const uint8_t *px, int scale, int a)
{
    if (!s_inFrame || a <= 0 || scale < 1) return;
    int y0 = y < s_cy0 ? s_cy0 : y, y1 = y + h * scale > s_cy1 ? s_cy1 : y + h * scale;
    int a32 = alpha32(a);
    for (int yy = y0; yy < y1; yy++) {
        const uint8_t *src = px + ((yy - y) / scale) * w;
        uint16_t *dst = rowAt(yy);
        for (int sx = 0; sx < w; sx++) {
            uint8_t c = src[sx];
            if (c == 255) continue;
            span(dst, x + sx * scale, x + (sx + 1) * scale, s_pal[c & 31], a32);
        }
    }
}

// ---- text ---------------------------------------------------------------------------------------

int text(Font f, int x, int y, const char *s, Rgb c, int a)
{
    return shownWidth(f, run(f, x, y, s, INT_MAX, true, c, a));
}

int textWidth(Font f, const char *s) { return shownWidth(f, run(f, 0, 0, s, INT_MAX, false, 0, 0)); }

int textRight(Font f, int xRight, int y, const char *s, Rgb c, int a)
{
    int w = textWidth(f, s);
    text(f, xRight - w, y, s, c, a);
    return w;
}

int textCentre(Font f, int xMid, int y, const char *s, Rgb c, int a)
{
    int w = textWidth(f, s);
    text(f, xMid - w / 2, y, s, c, a);
    return w;
}

int textFit(Font f, int x, int y, const char *s, int maxW, Rgb c, int a)
{
    int w = textWidth(f, s);
    if (w <= maxW) return text(f, x, y, s, c, a);
    static const char dots[] = "\xE2\x80\xA6";                    // … (PICO-8's own)
    int room = maxW - run(f, 0, 0, dots, INT_MAX, false, 0, 0) + scaleOf(f);
    // the longest start of s that leaves room for the dots (whole characters; one pass)
    const uint8_t *p = (const uint8_t *)s, *cut = p;
    const int sc = scaleOf(f);
    int pen = 0;
    while (*p) {
        const uint8_t *q = p;
        uint32_t cp = nextChar(q);
        if (cp >= 32) pen += advanceOf(p8char(cp)) * sc;
        if (pen > room) break;
        p = q;
        if (p[-1] != ' ') cut = p;                // (no space left hanging before the dots)
    }
    int used = run(f, x, y, s, (int)(cut - (const uint8_t *)s), true, c, a);
    used += run(f, x + used, y, dots, INT_MAX, true, c, a);
    return shownWidth(f, used);
}

int textWrap(Font f, int x, int y, int w, int lineH, int maxLines, const char *s, Rgb c, int a)
{
    const char *p = s;
    for (int line = 0; line < maxLines && *p; line++) {
        // as many words as fit
        const char *end = p, *scan = p;
        for (;;) {
            while (*scan && *scan != ' ' && *scan != '\n') scan++;
            if (shownWidth(f, run(f, 0, 0, p, (int)(scan - p), false, 0, 0)) > w && end > p) break;
            end = scan;
            if (*scan != ' ') break;
            while (*scan == ' ') scan++;
        }
        bool last = line == maxLines - 1 && *end && !(*end == '\n' && !end[1]);
        if (last) textFit(f, x, y, p, w, c, a);   // more than fits: the last line ends in dots
        else run(f, x, y, p, (int)(end - p), true, c, a);
        y += lineH;
        p = end;
        while (*p == ' ') p++;
        if (*p == '\n') p++;
    }
    return y;
}

int capHeight(Font f) { return 5 * scaleOf(f); }

int lineHeight(Font f) { return f == SMALL ? 9 : f == LIST ? 14 : 20; }

// ---- icons -------------------------------------------------------------------------------------

void icon(Icon i, int x, int y, Rgb c, int a)
{
    if (!s_inFrame || i >= IC_COUNT || a <= 0) return;
    const UiIconData &d = UI_ICON[i];
    uint8_t lut[16];
    alphaLut(lut, a);
    blit(UI_ICON_PX + d.at, d.w, d.h, x, y, to565(c), lut);
}

int textToDisplay(Font f, int x, int y, const char *s, Rgb c)
{
    auto &lcd = M5Cardputer.Display;
    const int sc = scaleOf(f), top = y - 5 * sc;
    const uint16_t col = to565(c);
    int pen = x;
    const uint8_t *p = (const uint8_t *)s;
    while (*p) {
        uint32_t cp = nextChar(p);
        if (cp < 32) continue;
        const uint8_t ch = p8char(cp);
        const int sx = (ch % 16) * 8, sy = (ch / 16) * 8, w = advanceOf(ch) - 1;
        for (int gy = 0; gy < 6; gy++)
            for (int gx = 0; gx < w; gx++) {
                const int px = sx + gx;
                const uint8_t b = font_map[(sy + gy) * 64 + (px >> 1)];
                bool on = ch == DOTS ? (gy == 4 && !(gx & 1)) : (((px & 1) ? b >> 4 : b) & 15) == 7;
                if (on) lcd.fillRect(pen + gx * sc, top + gy * sc, sc, sc, col);
            }
        pen += advanceOf(ch) * sc;
    }
    return pen > x ? pen - x - sc : 0;
}

void iconToDisplay(Icon i, int x, int y, Rgb c, int a)
{
    if (i >= IC_COUNT) return;
    const UiIconData &d = UI_ICON[i];
    const uint8_t *src = UI_ICON_PX + d.at;
    const int stride = (d.w + 1) >> 1;
    const int cr = (c >> 16) & 255, cg = (c >> 8) & 255, cb = c & 255;
    lgfx::rgb565_t row[32];
    auto &lcd = M5Cardputer.Display;
    for (int yy = 0; yy < d.h; yy++) {
        for (int xx = 0; xx < d.w && xx < 32; xx++) {
            int v = (xx & 1) ? src[yy * stride + (xx >> 1)] >> 4 : src[yy * stride + (xx >> 1)] & 15;
            int k = v * a / 15;                   // over black: the colour, that much of it
            row[xx] = lgfx::rgb565_t((uint8_t)(cr * k / 255), (uint8_t)(cg * k / 255), (uint8_t)(cb * k / 255));
        }
        lcd.pushImage(x, y + yy, d.w < 32 ? d.w : 32, 1, row);
    }
}

int iconW(Icon i) { return i < IC_COUNT ? UI_ICON[i].w : 0; }
int iconH(Icon i) { return i < IC_COUNT ? UI_ICON[i].h : 0; }

}  // namespace ui
