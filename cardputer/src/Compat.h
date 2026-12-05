// Compat.h — the lists leave out the carts that can't be played on this
// Cardputer, learnt while it runs: a cart that runs out of memory, can't be
// read or stops with an error is remembered and hidden from then on (the cart
// list and Splore). Nothing is known beforehand; "h" shows them all again.
#pragma once
#include <Arduino.h>

namespace compat {

struct Info {
    bool hidden;
    const char *why;              // for showing (empty when it plays)
};

void load();                      // the remembered carts (when a list opens)

Info forPath(const String &path); // a cart on the SD card
Info forLid(const char *lid);     // a BBS cart (in Splore), by its id
inline bool hidden(const Info &i) { return i.hidden; }

// After a cart failed here ("memory" or "error"): hidden from then on.
void remember(const String &path, const char *reason);

// Carts that use PICO-8's upper 32 KB of RAM (0x8000-0xffff), seen here: they
// start with it kept as RAM (not lent to Lua). Not a filter.
bool usesUpper(const String &path);
void rememberUpper(const String &path);

// "h" in the lists: show the hidden carts too.
bool showAll();
void toggleShowAll();

}  // namespace compat
