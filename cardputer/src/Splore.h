// Splore.h — browsing the PICO-8 BBS over Wi-Fi; carts are saved to the SD card.
#pragma once
#include <Arduino.h>

namespace splore {

// Browses until the player picks a cart (its SD path is returned, already
// downloaded) or leaves (empty). resume: back where the last cart was started
// from (the tab, the page, the cart), if the pages are still on the SD card.
String run(bool resume = false);

}  // namespace splore
