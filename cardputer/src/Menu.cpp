// Menu.cpp — see Menu.h. The library is a shelf (Shelf.h) of the carts on the
// SD card, with Splore's tile first.
#include "Menu.h"

#include <Preferences.h>
#include <SD.h>
#include <vector>

#include "Board.h"
#include "Brand.h"
#include "CodeFlash.h"
#include "Compat.h"
#include "Config.h"
#include "Emu.h"
#include "Shelf.h"
#include "Ui.h"

extern "C" {
#include "p8_lean_load.h"
}

namespace menu {

namespace {

using brand::INK;
using brand::SOFT;
using shelf::PX0;
using shelf::PX1;

constexpr int PAGE = 5;           // left / right move this many

std::vector<String> s_carts;      // SD paths, sorted by name: the ones shown
std::vector<String> s_titles;     // their names as shown
std::vector<bool> s_hid;          // shown only because "h" asked
int s_hidden;                     // carts left out (can't be played here)
String s_selPath;                 // the chosen cart, to find it again ("": Splore's tile)
int s_selEntry = -1;              // ...and where it was (if it is gone - hidden after failing - its neighbour)
bool s_known;                     // something has been chosen since starting up
int s_freeK, s_battery;
char s_hiddenLine[24];       // the list's last line when carts are left out
uint32_t s_statusAt;

bool endsWithNoCase(const String &s, const char *tail)
{
    String a = s;
    a.toLowerCase();
    return a.endsWith(tail);
}

void scanDir(const char *dir)
{
    File d = SD.open(dir);
    if (!d || !d.isDirectory()) return;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
        if (f.isDirectory()) continue;
        String n = f.name();
        n = n.substring(n.lastIndexOf('/') + 1);
        if (n.startsWith(".")) continue;
        if (endsWithNoCase(n, ".p8") || endsWithNoCase(n, ".p8.png")) s_carts.push_back(String(dir) + "/" + n);
        if (s_carts.size() >= 400) break;
    }
}

void scan()
{
    s_carts.clear();
    s_titles.clear();
    s_hid.clear();
    s_hidden = 0;
    if (!board::sdReady()) return;
    SD.mkdir(cfg::DIR);
    SD.mkdir(cfg::CARTS);
    scanDir(cfg::CARTS);
    scanDir(cfg::BBS);
    // by name, as shown
    std::vector<std::pair<String, String>> all;
    for (const auto &p : s_carts) {
        String key = brand::titleOf(p);
        key.toLowerCase();
        all.push_back({key, p});
    }
    std::sort(all.begin(), all.end(),
              [](const std::pair<String, String> &a, const std::pair<String, String> &b) { return a.first < b.first; });
    // leave out what can't be played here (unless "h" asked to see everything)
    compat::load();
    s_carts.clear();
    for (const auto &e : all) {
        bool hid = compat::hidden(compat::forPath(e.second));
        if (hid) {
            s_hidden++;
            if (!compat::showAll()) continue;
        }
        s_carts.push_back(e.second);
        s_titles.push_back(brand::titleOf(e.second));
        s_hid.push_back(hid);
    }
    snprintf(s_hiddenLine, sizeof s_hiddenLine, compat::showAll() ? "%d shown" : "%d hidden", s_hidden);
}

void sploreTile(int x, int y, int r, int a)
{
    ui::gradient(x, y, 128, 128, r, 0x263C86, 0x5C1D5A, a);
    static const uint8_t stars[][3] = {{15, 17, 1}, {44, 30, 0}, {100, 16, 1}, {116, 46, 0}, {24, 60, 0}, {70, 11, 0},
                                       {110, 88, 0}, {12, 78, 1}, {56, 52, 0}, {34, 12, 0}, {96, 76, 0}, {50, 72, 0}};
    for (const auto &s : stars) {
        if (s[2]) ui::icon(ui::IC_STAR, x + s[0], y + s[1], 0xFFFFFF, a * 210 / 255);
        else ui::rect(x + s[0], y + s[1], 1, 1, 0xFFFFFF, a * 150 / 255);
    }
    ui::gradient(x + 73, y + 27, 36, 36, 18, 0xFFCCAA, 0xFF6E9C, a);          // a planet...
    ui::icon(ui::IC_RING, x + 62, y + 30, 0xFFF1E8, a * 235 / 255);           // ...and its ring
    ui::text(ui::BIG, x + 11, y + 101, "Splore", INK, a);
    ui::text(ui::SMALL, x + 12, y + 115, "Carts from the BBS", SOFT, a * 220 / 255);
}

// The shelf's list: Splore's tile, the carts, and (when some are left out) a
// last line saying how many.
struct Library : shelf::Client {
    int carts() { return (int)s_carts.size(); }
    bool isHiddenLine(int i) { return s_hidden && i == 1 + carts(); }
    int count() override { return 1 + carts() + (s_hidden ? 1 : 0); }
    const char *title(int i) override { return i == 0 ? "Splore" : isHiddenLine(i) ? s_hiddenLine : s_titles[i - 1].c_str(); }
    ui::Rgb colour(int i) override { return isHiddenLine(i) ? SOFT : i > 0 && s_hid[i - 1] ? shelf::UNHIDDEN : INK; }
    int icon(int i) override
    {
        return i == 0 ? ui::IC_PLANET : !isHiddenLine(i) ? -1 : compat::showAll() ? ui::IC_EYE : ui::IC_EYE_OFF;
    }
    ui::Rgb iconColour(int i) override { return i == 0 ? brand::PINK : compat::showAll() ? shelf::UNHIDDEN : SOFT; }
    bool label(int i, uint8_t *px) override
    {
        String full = String(cfg::MOUNT) + s_carts[i - 1];
        return p8_lean_load(full.c_str(), nullptr, nullptr, px) == 0;
    }
    bool isTile(int i) override { return i == 0 || isHiddenLine(i); }
    void tile(int i, int x, int y, int r, int a) override
    {
        if (i == 0) sploreTile(x, y, r, a);
        else shelf::hiddenTile(x, y, r, a, s_hidden, compat::showAll());
    }
    const ui::Mesh &tileMesh(int i) override { return i == 0 ? brand::SPACE : brand::NIGHT; }

    void top(int a, int dx) override
    {
        // the mark; free memory (how a cart will fare) and the battery
        brand::smallEmblem(PX0 + dx, 2, a);
        char m[12];
        snprintf(m, sizeof m, "%dK", s_freeK);
        int right = PX1 + dx;
        if (s_battery >= 0) {
            brand::battery(right - 17, 4, s_battery, a);
            right -= 22;
        }
        ui::textRight(ui::SMALL, right, shelf::TOP_Y, m, SOFT, a * 165 / 255);
    }

    void bottom(int a, int dx) override
    {
        int i = shelf::chosen();
        const char *does = i == 0 ? "Open" : isHiddenLine(i) ? (compat::showAll() ? "Hide them" : "Show them") : "Play";
        brand::hint(PX0 + dx, shelf::BOTTOM_Y, ui::IC_ENTER, does, a);
    }

    void over(int chosen) override
    {
        // shown with "h": why this cart is normally left out
        if (chosen < 1 || chosen > carts() || !s_hid[chosen - 1]) return;
        shelf::whyChip(compat::forPath(s_carts[chosen - 1]).why);
    }

    void nothing(int a, int dx) override
    {
        if (!board::sdReady()) {
            ui::text(ui::LIST, PX0 + 4 + dx, 91, "No SD card", brand::RED, a);
            ui::text(ui::SMALL, PX0 + 4 + dx, 104, "Carts play from it", SOFT, a * 200 / 255);
        } else {
            ui::text(ui::LIST, PX0 + 4 + dx, 91, "No carts yet", INK, a * 200 / 255);
            ui::text(ui::SMALL, PX0 + 4 + dx, 104, "Add to /pico8/carts", SOFT, a * 200 / 255);
        }
    }
};
Library s_library;

// What the top line says: the memory a cart will find free. The menu's own
// (the labels, the bands of the screen) is given back before a cart starts, so
// it is counted as free here; 48 KB is kept off, as 1.0-1.8 did by showing the
// number with their own 48 KB still taken (README: "that number less 40 KB").
void status()
{
    const int mine = 3 * 16384 + 2 * 7680;
    int k = ((int)emu::freeBytes() + mine - 48 * 1024) / 1024;
    s_freeK = k < 0 ? 0 : k;
    s_battery = board::batteryPercent();
    s_statusAt = millis();
}

// Everything the list holds, given back before a cart starts (scan() fills it again).
void drop()
{
    shelf::close();
    std::vector<String>().swap(s_carts);
    std::vector<String>().swap(s_titles);
    std::vector<bool>().swap(s_hid);
}

int entryOf(const String &path, int otherwise)
{
    for (size_t i = 0; i < s_carts.size(); i++)
        if (s_carts[i] == path) return (int)i + 1;
    return otherwise;
}

}  // namespace

void chose(const String &path)
{
    s_selPath = path;
    s_known = true;
    Preferences p;
    p.begin("pico8", false);
    if (p.getString("last", "") != path) p.putString("last", path);
    p.end();
}

Choice run()
{
    ui::begin();
    brand::splashProgress(0.4f);                  // (at boot: the splash is still up)
    scan();
    brand::splashProgress(0.8f);

    // where we were: the cart last chosen (before a restart: last played), else the first one
    int at = 0;
    if (!s_known) {
        Preferences p;
        p.begin("pico8", true);
        s_selPath = p.getString("last", "");
        p.end();
        at = s_carts.empty() ? 0 : 1;
    }
    if (s_selEntry >= 0) at = s_selEntry < s_library.count() ? s_selEntry : s_library.count() - 1;
    at = s_selPath.length() ? entryOf(s_selPath, at) : at;
    s_known = true;
    bool fromGame = brand::chromeShown;
    brand::chromeShown = false;
    shelf::open(&s_library, 3, at, fromGame);     // (reads the chosen label: the splash, or the game, still shows)
    status();
    brand::splashEnd();
    board::flushKeys();

    for (;;) {
        board::Key k;
        if (!shelf::turn(k)) {
            if (millis() - s_statusAt > 20000) {
                status();
                shelf::repaint();
            }
            continue;
        }
        const int sel = shelf::chosen();
        const bool enter = k.ch == board::K_ENTER || k.ch == 'z' || k.ch == 'x';
        if (board::isUp(k)) shelf::move(-1);
        else if (board::isDown(k)) shelf::move(1);
        else if (board::isLeft(k)) shelf::move(-PAGE);
        else if (board::isRight(k)) shelf::move(PAGE);
        else if (k.ch == 'h' || k.ch == 'H' || (enter && s_library.isHiddenLine(sel))) {
            // show / hide the carts that can't be played; stay on the same cart, or on the line that says so
            bool onLine = s_library.isHiddenLine(sel);
            String was = sel > 0 && !onLine ? s_carts[sel - 1] : String();
            if (!s_hidden) continue;
            compat::toggleShowAll();
            scan();
            shelf::listChanged();
            int to = sel >= s_library.count() ? s_library.count() - 1 : sel;
            shelf::choose(onLine ? s_library.count() - 1 : was.length() ? entryOf(was, to) : 0);
        } else if (k.ch == board::K_TAB || (enter && sel == 0)) {
            s_selPath = sel > 0 && sel <= s_library.carts() ? s_carts[sel - 1] : String();
            s_selEntry = sel;
            drop();
            return {Choice::Splore, ""};
        } else if (enter) {
            String path = s_carts[sel - 1], title = s_titles[sel - 1];
            chose(path);
            s_selEntry = sel;
            codeflash::prepare();                 // it may have to ask something first: here, not over the game
            shelf::launch(title.c_str());
            drop();
            return {Choice::Play, path};
        }
    }
}

// ---- messages ---------------------------------------------------------------------------------

void showProblem(const char *title, const String &message, const String &detail)
{
    brand::stopAnimation();
    ui::begin();
    brand::chromeShown = false;
    auto paint = [&] {
        ui::backdrop(brand::EMBER);
        ui::icon(ui::IC_WARN, 10, 9, brand::RED);
        ui::text(ui::BIG, 30, 24, title, INK);
        const int lh = ui::lineHeight(ui::SMALL);
        int y = ui::textWrap(ui::SMALL, 10, 41, 220, lh, detail.length() ? 5 : 8, message.c_str(), INK, 235);
        if (detail.length()) ui::textWrap(ui::SMALL, 10, y + 5, 220, lh, (112 - y) / lh, detail.c_str(), SOFT, 170);
        brand::hint(10, 119, ui::IC_ENTER, "OK");
    };
    ui::frame(paint);
    board::flushKeys();
    board::Key k;
    brand::waitKey(k, paint);
}

bool confirm(const char *title, const String &message)
{
    brand::stopAnimation();
    bool had = ui::ready();
    ui::begin();
    brand::chromeShown = false;
    auto paint = [&] {
        ui::backdrop(brand::SPACE);
        ui::text(ui::BIG, 10, 24, title, INK);
        ui::textWrap(ui::SMALL, 10, 41, 220, ui::lineHeight(ui::SMALL), 8, message.c_str(), INK, 235);
        int w = brand::hint(10, 119, "Y", "Yes");
        brand::hint(10 + w + 14, 119, "N", "No");
    };
    ui::frame(paint);
    board::flushKeys();
    bool yes = false;
    for (;;) {
        board::Key k;
        brand::waitKey(k, paint);
        if (k.ch == 'y' || k.ch == 'Y' || k.ch == board::K_ENTER) { yes = true; break; }
        if (k.ch == 'n' || k.ch == 'N' || k.ch == '`' || k.ch == board::K_ESC) break;
    }
    if (!had) ui::end();                          // as it was: a cart may be about to start
    return yes;
}

}  // namespace menu
