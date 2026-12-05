// Brand.h — the look, in one place: the system's colours, the logo (an original
// cartridge emblem, pixel art kept in flash), the pieces every screen is built
// from (key caps, the battery, the bar), the boot splash, the bar that moves
// while something slow happens, and the key hints either side of a game.
//
// The rule of the look: pixels belong to the games (labels, the emblem); what
// the system itself draws - type, shapes, movement - is smooth.
//
// Animation never costs a cart anything. In the menus it is drawn by whichever
// core is idle (core 0 while core 1 waits on the SD card or the network), and
// only ever while you would be waiting or choosing anyway; nothing of it runs
// while a cart plays, and all its memory is given back before one starts.
#pragma once
#include <Arduino.h>

#include "Board.h"
#include "Ui.h"

namespace brand {

// Once, after board::begin(): from then on the volume and the brightness (Fn
// with the arrows) are shown - in the menus as a pill that comes down over the
// screen, in a game as a small bar in the right margin.
void begin();

// ---- the system's colours ---------------------------------------------------------------
constexpr ui::Rgb INK = 0xFFF1E8;                 // type: PICO-8's own warm white
constexpr ui::Rgb SOFT = 0xC9C4E0;                // second-rank type
constexpr ui::Rgb PINK = 0xFF77A8;                // what moves or is chosen: PICO-8's pink
constexpr ui::Rgb RED = 0xFF4D6D;                 // something wrong
constexpr ui::Rgb GREEN = 0x4BE38A;               // something saved
extern const ui::Mesh NIGHT;                      // backdrops: a cart without colours of its own,
extern const ui::Mesh SPACE;                      // Splore,
extern const ui::Mesh EMBER;                      // a problem,
extern const ui::Mesh DUSK;                       // the splash

// ---- pieces (inside a ui frame) ---------------------------------------------------------
void emblem(int x, int y, int scale, int a = 255);    // 32x32 per scale
void smallEmblem(int x, int y, int a = 255);          // 12x12

// A key cap with its legend, its top at y; returns its width.
int key(int x, int y, const char *legend, int a = 255);
int key(int x, int y, ui::Icon legend, int a = 255);
// A key cap and what the key does ("[enter] Play"); returns the width of both.
int hint(int x, int y, const char *legend, const char *does, int a = 255);
int hint(int x, int y, ui::Icon legend, const char *does, int a = 255);
int hintWidth(const char *legend, const char *does);

void battery(int x, int y, int percent, int a = 255); // 17x9
void signal(int x, int y, int bars, int a = 255);     // Wi-Fi strength: 0..3 of three bars, 13x9

// A 4-pixel bar: progress 0..1 with a light running along it; < 0: not known, a
// piece of it sliding to and fro. ms: the time (it is what moves it).
void bar(int x, int y, int w, float progress, uint32_t ms, int a = 255);

// The key hints either side of the game's picture (on black), and the cart's name.
void chrome(const char *title, int a = 255);

// ---- the boot splash ----------------------------------------------------------------------
void splash();                                   // the logo; its bar moves until splashEnd()
void splashProgress(float p);                    // how far starting up has got
void splashEnd();

// ---- a bar that moves while core 1 waits (Wi-Fi, downloads) ------------------------------
// The screen must already be shown, with nothing but backdrop m in the bar's rows.
void busy(const ui::Mesh &m, int x, int y, int w);
void busyProgress(float p);                      // 0..1 once it is known
void busyEnd();                                  // stops it (returns when core 0 has)
void stopAnimation();                            // whatever moves

// ---- the volume and the brightness, over the menus -----------------------------------------
// The pill is drawn over every frame by itself; when it moves and nothing else
// does, its rows want painting again: toastMoves() says so (ask once a turn).
constexpr int TOAST_ROWS = 32;                   // it lives in rows [0, TOAST_ROWS), top right
bool toastMoves();
void toastOff();                                 // gone at once (the screen is handed to someone else)

// Waits for a key on a screen where nothing else moves; paint is the screen.
// forMs: at most that long (false: no key came); 0: for as long as it takes.
template <class F> bool waitKey(board::Key &k, F &&paint, uint32_t forMs = 0)
{
    for (uint32_t t0 = millis();;) {
        bool moves = toastMoves();
        if (moves) ui::frameRows(0, TOAST_ROWS, paint);
        uint32_t wait = moves ? ui::msToFrame() : 50;
        if (board::nextKey(k, wait ? wait : 1)) return true;
        if (forMs && millis() - t0 >= forMs) return false;
    }
}

// ---- a cart about to start ------------------------------------------------------------------
// The last frame before the emulator takes over: the key hints and, where the
// game will be, its label (or the logo). Emu leaves all of it alone and draws
// its loading bar under it.
void launch(const char *title, const uint8_t *label);
extern bool chromeShown;                         // launch() has drawn it (Emu asks, once)

// The name to show for a cart file: "desert-drift.p8.png" is "Desert Drift".
String titleOf(const String &path);

// ---- straight onto the display (no ui: while a cart loads) ----------------------------------
void drawBar(int x, int y, int w, int h, float progress, uint32_t ms);
void emblemToDisplay(int x, int y, int scale);

}  // namespace brand
