// Top.h — a second screen, above the Cardputer's own: a small display plugged
// into the Grove port (I2C: G2 is SDA, G1 is SCL). It shows the cart being
// played, or the one chosen in the list: its label in black and white, its
// name, how long it has been played, the volume, the battery (top_draw.h
// draws all of it; this only finds the display and sends the picture).
//
// With nothing plugged in it costs nothing: it is looked for once, at
// start-up, and when nothing answers there is no task and no memory taken.
// Found, it has a task of its own on core 0, below the one that draws the
// game: the game never waits for the second screen.
#pragma once
#include <stdint.h>

namespace top {

// What is plugged in (the setting; Fn S moves it on).
enum : uint8_t {
    AUTO,               // whatever answers, as well as it can be told apart
    OFF,
    OLED_128x64,        // SSD1306, the usual 0.96 inch one
    OLED_128x32,        // SSD1306, the short one
    OLED_SH1106,        // SH1106, the usual 1.3 inch one
    UNIT_OLED,          // M5Stack Unit OLED (SH1107)
    UNIT_MINI_OLED,     // M5Stack Unit Mini OLED (72x40)
    UNIT_GLASS,         // M5Stack Unit Glass
    UNIT_GLASS2,        // M5Stack Unit Glass2
    UNIT_LCD,           // M5Stack Unit LCD (colour)
    KINDS,
};
// More that the board has to say about it (board::OSD_TOP's value, after the kinds).
enum : uint8_t { SAY_NOT_FOUND = 100, SAY_IN_MENU, SAY_NONE, SAY_TURNED };

void begin(int port, int sda, int scl);   // at start-up: the display the setting names, if it answers
bool there();                     // one was found
uint8_t kind();                   // the setting
uint8_t next();                   // the setting moved on by one, and kept (a restart acts on it)
void flip();                      // the other way up, at once, and kept
// The cart chosen or played: its name, its label (128x128 PICO-8 colour
// numbers, or nullptr: Card-8's emblem instead). Nothing of them is kept
// beyond the call.
void show(const char *title, const uint8_t *label, bool inGame);

}  // namespace top
