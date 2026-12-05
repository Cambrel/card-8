// Menu.h — the library: the carts on the SD card as a wheel of names beside
// the chosen one's label, and the way into Splore.
#pragma once
#include <Arduino.h>

namespace menu {

struct Choice {
    enum Kind { Play, Splore } kind;
    String path;                  // SD path of the cart, for Play
};

// Shows the carts until the player picks something. A cart picked: its label
// has glided to where the game will be, with the key hints round it.
Choice run();

// After a cart has ended badly: what happened (and, smaller, the details), until a key.
void showProblem(const char *title, const String &message, const String &detail = String());

// A cart is about to be played that was not picked here (Splore's, or one
// waiting from before a restart): the library opens on it next time.
void chose(const String &path);

// A yes/no question (y or enter: yes; n or esc: no).
bool confirm(const char *title, const String &message);

}  // namespace menu
