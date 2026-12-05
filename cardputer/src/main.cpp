// Card-8, an unofficial PICO-8-compatible player for the M5Stack Cardputer ADV. See README.md.
//
// Core 1 runs the menus and the emulator; core 0 the keyboard, the display
// and the sound (Board.cpp). A cart gets nearly all the memory while it runs
// and gives it all back when it ends.
#include <Arduino.h>
#include <M5Cardputer.h>
#include <Preferences.h>

#include "Board.h"
#include "Brand.h"
#include "CodeFlash.h"
#include "Compat.h"
#include "Config.h"
#include "Emu.h"
#include "Menu.h"
#include "Splore.h"
#include "Ui.h"

extern "C" {
#include "p8_lean_load.h"
}

// The emulator runs in Arduino's loop task: Lua and the core like a deeper stack than 8 KB.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static String s_pending;           // a cart to start right after booting (see below)
static bool s_backToSplore;        // the game that just ended was started from Splore

// Where the next game was started from, kept across a restart: after it, back there.
static void startedFrom(bool splore)
{
    Preferences p;
    p.begin("pico8", false);
    if (p.getBool("splore", false) != splore) p.putBool("splore", splore);
    p.end();
}

static bool startedFromSplore()
{
    Preferences p;
    p.begin("pico8", true);
    bool b = p.getBool("splore", false);
    p.end();
    return b;
}

void setup()
{
    board::begin();
    brand::begin();
    ui::begin();
    Preferences p;
    p.begin("pico8", false);
    s_pending = p.getString("launch", "");
    if (s_pending.length()) p.remove("launch");
    p.end();
    if (!s_pending.length()) {
        brand::splash();                          // while the rest starts (it waits for nothing)
        brand::splashProgress(0.25f);
    }
}

// What a cart's own error says, as a sentence.
static String sentence(String s)
{
    s.trim();
    if (s.length() && s[0] >= 'a' && s[0] <= 'z') s = String((char)(s[0] - 32)) + s.substring(1);
    return s;
}

void loop()
{
    static const char *const HIDDEN_NOW = "It is hidden from now on: the list's last line shows such carts again.";
    menu::Choice c{menu::Choice::Play, s_pending};
    bool resume = false;
    if (s_backToSplore) {
        // back from a game started in Splore: the same tab, page and cart
        s_backToSplore = false;
        c = {menu::Choice::Splore, ""};
        resume = true;
    } else if (s_pending.length()) {
        // A cart waiting from before a restart: straight to it, its label where the game will be.
        s_pending = "";
        menu::chose(c.path);
        codeflash::prepare();                     // (it may have to ask something first)
        uint8_t *label = (uint8_t *)malloc(128 * 128);
        bool has = label && p8_lean_load((String(cfg::MOUNT) + c.path).c_str(), nullptr, nullptr, label) == 0;
        brand::launch(brand::titleOf(c.path).c_str(), has ? label : nullptr);
        free(label);
    } else {
        c = menu::run();
        if (c.kind == menu::Choice::Play) startedFrom(false);
    }
    if (c.kind == menu::Choice::Splore) {
        String cart = splore::run(resume);        // empty: back to the list
        if (!cart.length()) return;
        menu::chose(cart);
        startedFrom(true);
        ui::end();
        // Wi-Fi is off again, but it can leave the memory in pieces. If a cart
        // might not find the room it would have after a fresh start, start
        // fresh: the cart is remembered and begins as soon as we are back.
        if (emu::freeBytes() + 24 * 1024 < board::bootFree() || emu::largestBlock() < 96 * 1024) {
            Preferences p;
            p.begin("pico8", false);
            p.putString("launch", cart);
            p.end();
            ESP.restart();
        }
        c.path = cart;
    }
    brand::stopAnimation();
    ui::end();                                    // the menus' memory goes to the cart
    String why;
    emu::Result r = emu::play(c.path.c_str(), why);
    s_backToSplore = startedFromSplore();         // (after what happened is said: back where it was started)
    why = sentence(why);
    switch (r) {
    case emu::Result::Left:
        break;
    case emu::Result::NoMemory:
        compat::remember(c.path, "memory");
        menu::showProblem("Out of memory",
                          String("This cart needs more memory than the Cardputer has (it has no PSRAM). ") + HIDDEN_NOW, why);
        break;
    case emu::Result::NoRoom:
        menu::showProblem("No room to start",
                          "The Cardputer's memory is in pieces. Turn it off and on again (or press reset) and try once more.", why);
        break;
    case emu::Result::BadCart:
        compat::remember(c.path, "error");
        menu::showProblem("Can't read this cart", HIDDEN_NOW, why);
        break;
    case emu::Result::Error:
        compat::remember(c.path, "error");
        menu::showProblem("The cart stopped", HIDDEN_NOW, why);
        break;
    }
}
