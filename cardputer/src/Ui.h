// Ui.h — drawing the menus: true colour, smooth shapes, PICO-8's own type.
//
// There is no picture of the whole screen in memory. A frame is painted in
// bands of 16 rows: the screen's paint code runs once per band and draws
// everything; only what falls in the band is kept, and the band goes to the
// display (by DMA) while the next one is painted. Two bands, 15 KB, are all
// the memory the menus' drawing takes (the 8-bit canvas of 1.0-1.8 took 32 KB),
// and all of it is given back before a cart starts.
//
// Colours are 0xRRGGBB; a (alpha) is 0..255. Text is placed by its baseline.
#pragma once
#include <Arduino.h>

#include "ui_icons.h"

namespace ui {

typedef uint32_t Rgb;

constexpr int W = 240, H = 135;

enum Font : uint8_t { SMALL, LIST, BIG };          // PICO-8's font at 1, 2 and 3 times its size

// The backdrop: four colours, one a corner (top-left, top-right, bottom-left,
// bottom-right), blended across the screen.
struct Mesh {
    uint8_t c[4][3];
};
Mesh meshOf(Rgb tl, Rgb tr, Rgb bl, Rgb br);
Mesh meshMix(const Mesh &a, const Mesh &b, float t);
Mesh meshFromCover(const uint8_t *px);              // a 128x128 label's own colours, made deep

// A backdrop on its way from one mesh to another, a little each frame.
struct MeshEase {
    float v[12];
    bool set = false;
    void jump(const Mesh &m);
    bool step(const Mesh &target, float k);         // k: how much of the way now (0..1); true while it moves
    Mesh now(float dim = 1.0f) const;               // dim < 1: towards black
};

bool begin();                     // takes the two bands; false: no memory
void end();                       // gives them back (before a cart starts)
bool ready();

// ---- a frame ------------------------------------------------------------------------
// frame(paint): paint() is called once per band and must draw the whole screen
// each time (start with backdrop() or fill()). frameRows() repaints only some
// rows: whatever paint() draws there must be all that shows there.
void frameBegin(int y0 = 0, int y1 = H);
bool frameBand();                 // false: the frame is on the display
template <class F> inline void frame(F &&paint)
{
    frameBegin();
    while (frameBand()) paint();
}
template <class F> inline void frameRows(int y0, int y1, F &&paint)
{
    frameBegin(y0, y1);
    while (frameBand()) paint();
}

// Something drawn over every frame, after the screen's own paint code (the
// volume display): it is called once per band, like paint().
typedef void (*Overlay)();
void setOverlay(Overlay o);
uint32_t frameNo();               // another number for every frame begun

// Everything that moves is drawn 60 times a second (the display takes a whole
// frame in 13 ms at its 40 MHz; a frame is painted while it is being sent).
constexpr uint32_t FRAME_US = 16667;
uint32_t msToFrame();             // until the next frame is due, from when the last began (0: now)
void waitFrame();                 // ...waited
bool bandHas(int y);              // row y is in the band being painted

// ---- drawing (inside a frame) --------------------------------------------------------
void clip(int x, int y, int w, int h);              // nothing is drawn outside it...
void noClip();                                      // ...until this
// Type and icons thin out over this many pixels towards the clip's left and
// right edge (a name running through the lens); clip() and noClip() end it.
void fade(int left, int right);

void fill(Rgb c);
void backdrop(const Mesh &m);
void rect(int x, int y, int w, int h, Rgb c, int a = 255);
void round(int x, int y, int w, int h, int r, Rgb c, int a = 255);          // corners of radius r
void ring(int x, int y, int w, int h, int r, Rgb c, int a = 255);           // its outline, a pixel wide
void gradient(int x, int y, int w, int h, int r, Rgb top, Rgb bottom, int a = 255);
void shadow(int x, int y, int w, int h, int r, int blur, int a);            // soft, around that shape

// A 128x128 label (PICO-8 colour numbers 0..31), corners rounded by r.
void cover(int x, int y, const uint8_t *px, int r, int a = 255);
// Pixel art (colour numbers, 255: nothing), each pixel scale x scale.
void sprite(int x, int y, int w, int h, const uint8_t *px, int scale, int a = 255);

// Text (UTF-8). Each returns the width drawn, in pixels.
int text(Font f, int x, int y, const char *s, Rgb c, int a = 255);
int textWidth(Font f, const char *s);
int textFit(Font f, int x, int y, const char *s, int maxW, Rgb c, int a = 255);   // cut with "…" to fit
int textRight(Font f, int xRight, int y, const char *s, Rgb c, int a = 255);
int textCentre(Font f, int xMid, int y, const char *s, Rgb c, int a = 255);
// Wrapped at spaces to w; returns the baseline after the last line.
int textWrap(Font f, int x, int y, int w, int lineH, int maxLines, const char *s, Rgb c, int a = 255);
int capHeight(Font f);                              // 5, 10, 15: the letters stand on the baseline
int lineHeight(Font f);                             // lines of it, one under the other

void icon(Icon i, int x, int y, Rgb c, int a = 255);
int iconW(Icon i);
int iconH(Icon i);

// Straight to the display, over black, with no frame (while a cart plays):
void iconToDisplay(Icon i, int x, int y, Rgb c, int a = 255);
int textToDisplay(Font f, int x, int y, const char *s, Rgb c);   // (y: the baseline, as text())
// The PICO-8 colours (0..31), for anyone drawing straight to the display.
uint16_t rgb565(uint8_t c);
Rgb pico(uint8_t c);

}  // namespace ui
