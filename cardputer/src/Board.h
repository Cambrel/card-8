// Board.h — the Cardputer's display, SD card, keyboard and speaker, and the
// task on core 0 that looks after them (the emulator has core 1 to itself).
#pragma once
#include <Arduino.h>

namespace board {

// What a key press says, for menus and typing.
struct Key {
    char ch;            // the character ('a', 'A', ';' ...), or one of the codes below
    uint8_t x, y;       // where on the keyboard: column 0..13, row 0..3
    bool fn, shift, ctrl, alt, opt;
};
enum : char { K_ENTER = '\r', K_BACK = '\b', K_TAB = '\t', K_ESC = 27 };

// The arrows printed on the keys: ; up, . down, , left, / right.
inline bool isUp(const Key &k)    { return k.y == 2 && k.x == 11; }
inline bool isDown(const Key &k)  { return k.y == 3 && k.x == 11; }
inline bool isLeft(const Key &k)  { return k.y == 3 && k.x == 10; }
inline bool isRight(const Key &k) { return k.y == 3 && k.x == 12; }

void begin();                     // everything, and starts the core-0 task
bool sdReady();

// The display has one user at a time (the menus on core 1, frames on core 0).
void lockDisplay();
void unlockDisplay();

// The next key pressed (false after waitMs with none). Keys held with Fn
// that the board uses itself (volume, brightness, fps) do not arrive here.
bool nextKey(Key &k, uint32_t waitMs);
void flushKeys();

// PICO-8 buttons held now (BUTTON_MASK_* bits of p8_input.h) for player 0 / 1.
uint16_t buttons(int player);

// Something run on core 0 between keyboard reads (the emulator's frames and sound).
typedef void (*Hook)();
void setHook(Hook h);

// The volume and the brightness (Fn with the arrows) are shown by whoever asks
// to be told. Called on core 0: what is OSD_VOLUME or OSD_BRIGHTNESS with the
// new value, 0..255, or OSD_TILT with one of TILT_*; a moment later OSD_NONE:
// it may go. (A tilt prompt comes again every second while it is wanted.)
enum { OSD_NONE, OSD_VOLUME, OSD_BRIGHTNESS, OSD_TILT, OSD_PAD,     // (OSD_PAD's value: pad::SAY_*, Pad.h)
       OSD_TOP };                                                    // (OSD_TOP's: a kind of top:: or its SAY_*, Top.h)
enum { TILT_OFF, TILT_ON, TILT_SAY_RIGHT, TILT_SAY_UP, TILT_NONE };

// Tilt (Fn T; the ADV's 6-axis sensor): leaning the Cardputer presses the
// arrows for player 1, in games. The first time (and after Fn R) it learns
// which way is which (TILT_SAY_RIGHT, TILT_SAY_UP: "tilt it right", "tilt it
// up"); level is how it is held when a game starts.
bool hasTilt();                   // there is a sensor (not on the first Cardputer)
bool tiltOn();
void setTiltActive(bool inGame);  // a game runs: its start is level, and tilt presses its arrows
typedef void (*OsdFn)(int what, int value);
void setOsd(OsdFn f);

// A Bluetooth pad or keyboard, in the firmwares that have it (Pad.h): Fn B on /
// off, in the menus; Fn G: another pad.
// Its buttons arrive as the keys they stand for: the arrows, O and X and the
// pause menu in a game; the arrows, Enter and back in the menus.
bool padOn();                     // the setting is on (and this version has Bluetooth)

// Settings the Fn keys change; kept across restarts.
uint8_t volume();
bool showFps();
int batteryPercent();             // -1: not known
int batteryRecent();              // the same as of a moment ago, without asking (kept only for a second screen)
uint32_t bootFree();              // free memory just after starting up

}  // namespace board
