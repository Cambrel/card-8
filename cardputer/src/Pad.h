// Pad.h — a Bluetooth pad or keyboard as more keys (builds with P8_BLE_PAD).
//
// The Cardputer's ESP32-S3 has Bluetooth Low Energy only: pads that speak it
// (Xbox Series X|S and One S, most small "BLE" pads, Bluetooth keyboards, a
// Steam Controller in its Bluetooth mode) can be used, pads that need classic
// Bluetooth (PlayStation's, the Switch's) can't, whatever is written here.
//
// It is in firmwares of its own (the -pad ones), because Bluetooth is not
// free: about 19 KB of the carts' memory is gone just for its being in the
// firmware, and a good deal more while it is on. In those it is a setting
// (Fn B), on to begin with; Bluetooth takes its memory at start-up and keeps
// it, so the Cardputer restarts to change it. Nothing here draws: the board
// passes on what there is to say.
#pragma once
#include <stdint.h>

namespace pad {

// What there is to say (board::OSD_PAD's value).
enum : uint8_t {
    SAY_NOTHING, SAY_OFF, SAY_ON, SAY_SEARCHING, SAY_READY, SAY_LOST, SAY_NEW, SAY_NOT_A_PAD,
    SAY_REFUSED,        // the pad it knew would not have it back: it has to be paired again
    SAY_FAILED,         // the last start-up died in Bluetooth: it has been switched off
    SAY_IN_MENU,        // it is changed in the menus, not in a game
    SAY_NONE,           // this version has no Bluetooth in it
};

bool built();                     // this version has it
bool wanted();                    // the setting
void setWanted(bool on);          // kept; it takes a restart to act on it
void begin();                     // at start-up: Bluetooth, if wanted
void forget();                    // forgets the pad it knew: the next one found is the one
bool ready();                     // one is connected
uint8_t held();                   // hid_report.h's HID_* held now
uint8_t takeMessage();            // SAY_* to show, once (SAY_NOTHING: nothing new)

}  // namespace pad
