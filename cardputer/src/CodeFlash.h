// CodeFlash.h — flash for compiled cart code, so it does not take RAM.
//
// A cart's functions, once compiled, are written to a data partition and Lua
// runs them from there (the core's port_code_* functions). The partition is
// "p8code" if there is one, else the biggest FAT/SPIFFS data partition (the
// one M5Launcher gives apps): used straight away when it is empty or already
// ours, after asking when another app's files are in it.
#pragma once
#include <Arduino.h>

namespace codeflash {

enum class State {
    Ready,          // compiled code goes to flash
    NoPartition,    // no data partition big enough
    Declined,       // there is one, but the player said no (this time)
    Failed,         // it could not be used (mapping or erasing failed)
};

// Before a cart starts (on core 1, menus allowed: it may ask).
State prepare();
State state();
const char *partitionLabel();     // "" when none

// After a cart: the flash is unmapped (its pointers are no longer valid).
void end();

}  // namespace codeflash
