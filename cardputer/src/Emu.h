// Emu.h — playing one cart: the PICO-8 core on core 1, its picture and sound
// on core 0, all the memory it needs taken when it starts and given back when
// the player leaves.
#pragma once
#include <Arduino.h>

namespace emu {

enum class Result {
    Left,           // the player left (esc, or "quit" in the pause menu)
    NoMemory,       // the cart needs more memory than the Cardputer has
    NoRoom,         // the emulator itself could not start (memory in pieces: restart)
    BadCart,        // the file could not be read as a cart
    Error,          // the cart stopped with a Lua error
};

// Plays the cart at path (an SD path such as "/pico8/carts/celeste.p8.png").
// When it ends badly, why says what happened, ready to show.
Result play(const char *path, String &why);

// Free memory now (for the menu's footer).
uint32_t freeBytes();
uint32_t largestBlock();

}  // namespace emu
