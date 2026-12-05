// M5Cardputer.h — a stand-in: the canvas the menus draw into, written out as pictures.
#pragma once
#include "Arduino.h"
#include <vector>
namespace fonts { struct F {}; extern F Font0; }
enum { top_left = 0, middle_center = 4 };
namespace lgfx { struct rgb565_t { uint16_t v = 0; rgb565_t() {} rgb565_t(uint16_t c) : v(c) {}
    rgb565_t(uint8_t r, uint8_t g, uint8_t b) : v((uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))) {} }; }
// The display: a real 240x135 picture now (what is drawn straight onto it shows in the shots).
struct Display_t {
    uint16_t fb[240 * 135] = {0};
    uint16_t ink = 0xFFFF;
    void fillRect(int x, int y, int w, int h, uint16_t c)
    {
        for (int yy = y; yy < y + h; yy++)
            for (int xx = x; xx < x + w; xx++)
                if (xx >= 0 && xx < 240 && yy >= 0 && yy < 135) fb[yy * 240 + xx] = c;
    }
    void fillScreen(uint16_t c) { fillRect(0, 0, 240, 135, c); }
    static uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
    void startWrite() {}
    void endWrite() {}
    void pushImage(int x, int y, int w, int h, const lgfx::rgb565_t *p)
    {
        for (int yy = 0; yy < h; yy++)
            for (int xx = 0; xx < w; xx++)
                if (x + xx >= 0 && x + xx < 240 && y + yy >= 0 && y + yy < 135) fb[(y + yy) * 240 + x + xx] = p[yy * w + xx].v;
    }
    void setFont(const fonts::F *) {}
    void setTextDatum(int) {}
    void setTextColor(uint16_t c, uint16_t = 0) { ink = c; }
    void drawString(const char *s, int x, int y);   // stub: 6x8 blocks, as the canvas's
    void drawString(const String &s, int x, int y) { drawString(s.c_str(), x, y); }
    // a window and pixels poured into it, bytes swapped as the panel wants them (Ui.cpp's bands)
    int wx = 0, wy = 0, ww = 1, wh = 1, wi = 0;
    void setAddrWindow(int x, int y, int w, int h) { wx = x; wy = y; ww = w; wh = h; wi = 0; }
    void writePixelsDMA(const uint16_t *p, int n, bool)
    {
        for (int i = 0; i < n; i++, wi++) {
            int X = wx + wi % ww, Y = wy + wi / ww;
            if (X >= 0 && X < 240 && Y >= 0 && Y < 135) fb[Y * 240 + X] = (uint16_t)((p[i] << 8) | (p[i] >> 8));
        }
    }
    void waitDMA() {}
};
void snapDisplay();                                 // the display as the next picture
class M5Canvas {
public:
    explicit M5Canvas(Display_t *) {}
    void setColorDepth(int) {}
    bool createSprite(int w, int h) { W = w; H = h; px.assign(w * h, 0); return true; }
    void createPalette() {}
    void setPaletteColor(int i, uint32_t rgb) { if (i < 256) pal[i] = rgb; }
    void *getBuffer() { return px.data(); }
    void deleteSprite() { px.clear(); }
    void setFont(const fonts::F *) {}
    void setTextDatum(int) {}
    void setTextColor(uint8_t c) { ink = c; }
    void drawString(const char *s, int x, int y);   // stub: 6x8 blocks per character (Font0's size)
    void pushSprite(int, int);                      // stub: writes the next picture
    int W = 0, H = 0;
    std::vector<uint8_t> px;
    uint32_t pal[256] = {0};
    uint8_t ink = 7;
};
struct Cardputer_t { Display_t Display; };
extern Cardputer_t M5Cardputer;
