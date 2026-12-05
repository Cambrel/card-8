// Config.h — Card-8, an unofficial PICO-8-compatible player for the Cardputer:
// names, places and numbers in one spot.
#pragma once
#include <stdint.h>

namespace cfg {

// The version, once: the splash, the pause menu's "show version" and what Splore
// tells the BBS it is all come from here (and tools/release.sh reads this line).
#define CARD8_VERSION "2.2"
constexpr const char *NAME = "Card-8";
constexpr const char *VERSION = CARD8_VERSION;
// Splore says plainly what it is: a third-party player, not PICO-8 itself.
constexpr const char *USER_AGENT = "Card-8/" CARD8_VERSION " (unofficial third-party player; M5Stack Cardputer)";

// The SD card. Arduino's SD library mounts it at /sd, so C code (the
// emulator core) reaches the same files as "/sd/...".
constexpr const char *MOUNT = "/sd";
constexpr const char *DIR = "/pico8";                 // everything of ours (Arduino SD paths)
constexpr const char *CARTS = "/pico8/carts";         // carts to play: .p8 and .p8.png
constexpr const char *BBS = "/pico8/bbs";             // carts Splore has downloaded
constexpr const char *CACHE = "/pico8/.cache";        // what we keep for ourselves
constexpr const char *SPLORE = "/pico8/.cache/splore";        // Splore's pages read (their carts, their labels)
constexpr const char *SPLORE_WHERE = "/pico8/.cache/splore/where.txt";   // the cart a game was started from
constexpr const char *HIDDEN = "/pico8/.cache/hidden.txt";      // carts that failed here: path, tab, why
constexpr const char *OLD_LISTS[] = {"/pico8/.cache/no_play.txt", "/pico8/.cache/too_big_2.txt"};   // 1.0-1.5: removed
constexpr const char *UPPER = "/pico8/.cache/upper_ram.txt";    // carts that use RAM 0x8000-0xffff

// Where the 128x128 PICO-8 screen sits on the 240x135 display.
constexpr int SCREEN_X = 56;
constexpr int SCREEN_Y = 3;

// Memory left outside Lua's pool while a cart runs (an open file on the SD
// card, the speaker). Loading and reload() borrow from the pool itself.
constexpr uint32_t RESERVE = 12 * 1024;
// More of it with a Bluetooth pad on: a pad that comes back in the middle of a
// game is asked what it is again, which takes memory for a moment.
constexpr uint32_t PAD_RESERVE = 8 * 1024;

// Sound: blocks of this many samples at the core's rate, three in turn.
constexpr int AUDIO_BLOCK = 512;               // 23 ms of sound at a time; two queued (1.3: 384)

}  // namespace cfg
