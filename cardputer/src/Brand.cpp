// Brand.cpp — see Brand.h.
#include "Brand.h"

#include <M5Cardputer.h>
#include <math.h>

#include "Board.h"
#include "Config.h"
#include "Pad.h"
#include "Top.h"
#include "brand_data.h"

namespace brand {

bool chromeShown;

// (top-left, top-right, bottom-left, bottom-right)
const ui::Mesh NIGHT = ui::meshOf(0x141C3C, 0x101832, 0x0C1228, 0x161A3A);
const ui::Mesh SPACE = ui::meshOf(0x16224E, 0x1E1A4A, 0x121838, 0x34163E);
const ui::Mesh EMBER = ui::meshOf(0x3A1420, 0x2A1226, 0x1C0E1E, 0x30101A);
const ui::Mesh DUSK = ui::meshOf(0x2A1438, 0x141C40, 0x0E1430, 0x3A1630);

namespace {

// ---- the core-0 animator: one bar at a time ---------------------------------------------------
volatile bool s_on;                // animating
volatile bool s_inHook;            // core 0 is in the middle of a frame of it
volatile float s_target = -1.0f;   // < 0: not known
float s_shown;
bool s_isSplash;
ui::Mesh s_mesh;                   // what is behind the bar
int16_t s_x, s_y, s_w;
uint32_t s_last;

constexpr int SPLASH_BAR_X = 85, SPLASH_BAR_Y = 121, SPLASH_BAR_W = 70;

// the name, in the logo's lettering: red, cyan, then itself, each a pixel further up and left
void wordmark(int x, int y)
{
    for (int k = 2; k >= 0; k--) {
        const ui::Rgb behind = k == 2 ? 0xFF003C : 0x00F0FF;
        ui::icon(ui::IC_WORD, x + k, y + k, k ? behind : INK);
        ui::icon(ui::IC_WORD_8, x + k, y + k, k ? behind : 0xFCEE0A);
    }
}

void paintSplash(float p, uint32_t ms)
{
    ui::backdrop(DUSK);
    emblem(88, 7, 2);
    wordmark(120 - ui::iconW(ui::IC_WORD) / 2, 75);
    ui::textCentre(ui::SMALL, 120, 112, "unofficial PICO-8 player", SOFT, 210);
    bar(SPLASH_BAR_X, SPLASH_BAR_Y, SPLASH_BAR_W, p, ms);
    ui::textRight(ui::SMALL, 235, 130, cfg::VERSION, SOFT, 110);
}

void animate()
{
    s_inHook = true;
    if (s_on) {
        uint32_t now = millis(), us = micros();
        if (us - s_last >= ui::FRAME_US - 500) {  // 60 a second
            s_last = us;
            float t = s_target;
            if (t >= 0.0f) {
                if (s_shown < 0.0f) s_shown = 0.0f;
                if (t > s_shown) s_shown += (t - s_shown) * 0.2f + 0.002f;   // eases, never goes back
                if (s_shown > t) s_shown = t;
            }
            float p = t < 0.0f ? -1.0f : s_shown;
            // only the bar's rows are painted again
            if (s_isSplash) ui::frameRows(s_y - 1, s_y + 5, [&] { paintSplash(p, now); });
            else ui::frameRows(s_y - 1, s_y + 5, [&] {
                ui::backdrop(s_mesh);
                bar(s_x, s_y, s_w, p, now);
            });
        }
    }
    s_inHook = false;
    vTaskDelay(pdMS_TO_TICKS(1));                 // (core 0 also reads the keyboard, every 5 ms)
}

void start(int x, int y, int w, float target)
{
    s_x = x; s_y = y; s_w = w;
    s_target = target;
    s_shown = target < 0.0f ? -1.0f : 0.0f;
    s_last = 0;
    s_on = true;
    board::setHook(animate);
}

void stop()
{
    if (!s_on) return;
    s_on = false;
    board::setHook(nullptr);
    while (s_inHook) delay(1);                    // core 0 finishes the frame it is drawing
}

inline uint8_t emblemPx(int x, int y) { return BRAND_EMBLEM[y * BRAND_EMBLEM_W + x]; }

constexpr int KEY_H = 13;

// the cap itself: a little glass
void cap(int x, int y, int w, int a)
{
    ui::round(x, y, w, KEY_H, 3, 0xFFFFFF, a * 40 / 255);
    ui::ring(x, y, w, KEY_H, 3, 0xFFFFFF, a * 46 / 255);
}

// ---- the volume and the brightness ------------------------------------------------------------
// Core 0 says what there is to show (osdChanged); in the menus core 1 draws it
// with its frames, as a pill that comes down over the screen.
// It takes the place of a shelf's top line (top right: no label, no title is under it).
constexpr int TOAST_W = 102, TOAST_H = 18, TOAST_X = 136, TOAST_Y = 1;
constexpr int TOAST_BAR_X = TOAST_X + 28, TOAST_BAR_W = TOAST_W - 28 - 12;
constexpr uint32_t TOAST_IN = 150, TOAST_SHOW = 1100, TOAST_OUT = 220;

volatile uint8_t s_toastWhat;     // board::OSD_*
volatile uint8_t s_toastValue;
volatile uint32_t s_toastAt;      // the last change
volatile uint32_t s_toastFrom;    // when it came up
volatile int16_t s_toastStart;    // the bar starts from here (>= 0: core 1 has yet to take it)
int16_t s_known[6] = {-1, -1, -1, -1, -1, -1};    // the value last shown of each (core 0's)
float s_toastBar;                 // the bar, on its way to the value

struct Look {                     // what it looks like at one moment
    int16_t a, dy, fill;
    uint8_t what, value;
    bool operator!=(const Look &o) const { return a != o.a || dy != o.dy || fill != o.fill || what != o.what || value != o.value; }
};

// What tilt says (board::TILT_*), and the arrow after it
const char *tiltText(int v)
{
    switch (v) {
    case board::TILT_ON: return "Tilt on";
    case board::TILT_OFF: return "Tilt off";
    case board::TILT_SAY_RIGHT: return "Tilt it right";
    case board::TILT_SAY_UP: return "Tilt it up";
    default: return "No tilt sensor";
    }
}
int tiltArrow(int v) { return v == board::TILT_SAY_RIGHT ? ui::IC_RIGHT : v == board::TILT_SAY_UP ? ui::IC_UP : -1; }

// What the Bluetooth pad says (pad::SAY_*): in the menus, and short for a game's margin
const char *padText(int v, bool margin)
{
    switch (v) {
    case pad::SAY_OFF: return margin ? "off" : "Pad off";
    case pad::SAY_ON: return margin ? "on" : "Pad on";
    case pad::SAY_SEARCHING: return margin ? "looking" : "Looking for a pad";
    case pad::SAY_READY: return margin ? "ready" : "Pad ready";
    case pad::SAY_LOST: return margin ? "lost" : "Pad lost";
    case pad::SAY_NEW: return margin ? "new one" : "Looking for a new pad";
    case pad::SAY_NOT_A_PAD: return margin ? "not a pad" : "That is not a pad";
    case pad::SAY_REFUSED: return margin ? "pair again" : "Pad: pair it again";
    case pad::SAY_FAILED: return margin ? "failed: off" : "Pad failed: off";
    case pad::SAY_IN_MENU: return margin ? "in the menu" : "Pad: in the menu";
    default: return margin ? "none here" : "No Bluetooth here";
    }
}
// What the board says about a second screen (a kind of top::, or its SAY_*)
const char *topText(int v, bool margin)
{
    switch (v) {
    case top::AUTO: return margin ? "any" : "Top: any screen";
    case top::OFF: return margin ? "off" : "Top: off";
    case top::OLED_128x64: return margin ? "oled 128x64" : "Top: OLED 128x64";
    case top::OLED_128x32: return margin ? "oled 128x32" : "Top: OLED 128x32";
    case top::OLED_SH1106: return margin ? "oled sh1106" : "Top: OLED SH1106";
    case top::UNIT_OLED: return margin ? "unit oled" : "Top: Unit OLED";
    case top::UNIT_MINI_OLED: return margin ? "mini oled" : "Top: Unit Mini OLED";
    case top::UNIT_GLASS: return margin ? "unit glass" : "Top: Unit Glass";
    case top::UNIT_GLASS2: return margin ? "unit glass2" : "Top: Unit Glass2";
    case top::UNIT_LCD: return margin ? "unit lcd" : "Top: Unit LCD";
    case top::SAY_NOT_FOUND: return margin ? "not found" : "Top: not found";
    case top::SAY_IN_MENU: return margin ? "in the menu" : "Top: in the menu";
    case top::SAY_TURNED: return margin ? "turned" : "Top: turned round";
    default: return margin ? "none here" : "Top: none plugged in";
    }
}
Look s_look, s_onScreen;          // this frame's; what the display has
uint32_t s_lookFrame = 0xFFFFFFFF;

Look lookAt(uint32_t now)
{
    Look l{0, 0, 0, 0, 0};
    const uint8_t what = s_toastWhat;
    if (!what) return l;
    const uint32_t age = now - s_toastAt, in = now - s_toastFrom;
    if (age >= TOAST_SHOW + TOAST_OUT) return l;
    float e = in >= TOAST_IN ? 1.0f : (float)in / TOAST_IN;
    e = 1.0f - (1.0f - e) * (1.0f - e);                                   // arrives slowing down
    const float out = age <= TOAST_SHOW ? 1.0f : 1.0f - (float)(age - TOAST_SHOW) / TOAST_OUT;
    l.a = (int16_t)(255.0f * e * out);
    if (l.a <= 0) return Look{0, 0, 0, 0, 0};
    l.value = what == board::OSD_TILT || what == board::OSD_PAD || what == board::OSD_TOP ? s_toastValue : 0;
    l.dy = (int16_t)lroundf((e - 1.0f) * 8.0f);
    l.fill = (int16_t)lroundf(s_toastBar * TOAST_BAR_W / 255.0f);
    l.what = what;
    return l;
}

// Over every frame of the menus (ui's overlay): once per band.
void toastOverlay()
{
    if (ui::frameNo() != s_lookFrame) {           // a frame has one look, whatever the time its bands are painted
        s_lookFrame = ui::frameNo();
        s_look = lookAt(millis());
    }
    const Look &l = s_look;
    if (ui::bandHas(TOAST_Y + TOAST_H / 2)) s_onScreen = l;
    if (l.a <= 0) return;
    const int y = TOAST_Y + l.dy;
    ui::shadow(TOAST_X, y + 1, TOAST_W, TOAST_H, TOAST_H / 2, 4, l.a * 120 / 255);
    ui::round(TOAST_X, y, TOAST_W, TOAST_H, TOAST_H / 2, 0x0E1020, l.a);
    ui::ring(TOAST_X, y, TOAST_W, TOAST_H, TOAST_H / 2, 0xFFFFFF, l.a * 44 / 255);
    if (l.what == board::OSD_TILT) {              // tilt: what it says, not a bar
        ui::icon(ui::IC_TILT, TOAST_X + 8, y + 4, PINK, l.a);
        int x = TOAST_X + 25;
        x += ui::text(ui::SMALL, x, y + 12, tiltText(l.value), INK, l.a) + 4;
        int arrow = tiltArrow(l.value);
        if (arrow >= 0) ui::icon((ui::Icon)arrow, x, y + 6, PINK, l.a);
        return;
    }
    if (l.what == board::OSD_PAD) {               // the pad: what it says
        ui::text(ui::SMALL, TOAST_X + 10, y + 12, padText(l.value, false), l.value == pad::SAY_READY ? GREEN : INK, l.a);
        return;
    }
    if (l.what == board::OSD_TOP) {               // the second screen
        ui::text(ui::SMALL, TOAST_X + 10, y + 12, topText(l.value, false), INK, l.a);
        return;
    }
    if (l.what == board::OSD_VOLUME) ui::icon(ui::IC_SPEAKER, TOAST_X + 10, y + 5, INK, l.a);
    else ui::icon(ui::IC_SUN, TOAST_X + 9, y + 4, INK, l.a);
    ui::round(TOAST_BAR_X, y + 7, TOAST_BAR_W, 4, 2, 0xFFFFFF, l.a * 46 / 255);
    if (l.fill > 0) ui::round(TOAST_BAR_X, y + 7, l.fill < 4 ? 4 : l.fill, 4, 2, PINK, l.a);
}

// In a game: the volume in the right margin under the key hints, what tilt
// says in the left one under the arrows; straight on the display.
constexpr int OSD_X = 188, OSD_Y = 123, OSD_W = 48, OSD_H = 12;
constexpr int TILT_X = 0, TILT_Y = 96, TILT_W = 56, TILT_H = 24;

void osdToDisplay(int what, int value)
{
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.startWrite();
    const bool says = what == board::OSD_PAD || what == board::OSD_TOP;
    if (what == board::OSD_TILT || says || !what) d.fillRect(TILT_X, TILT_Y, TILT_W, TILT_H, 0x0000);
    if (says) {                                   // where tilt speaks: the left margin
        const bool isPad = what == board::OSD_PAD;
        ui::textToDisplay(ui::SMALL, 4, TILT_Y + 9, isPad ? "Pad" : "Top", SOFT);
        ui::textToDisplay(ui::SMALL, 4, TILT_Y + 20, isPad ? padText(value, true) : topText(value, true),
                          isPad && value == pad::SAY_READY ? GREEN : INK);
        d.endWrite();
        board::unlockDisplay();
        return;
    }
    if (what == board::OSD_TILT) {
        ui::iconToDisplay(ui::IC_TILT, 4, TILT_Y + 1, PINK, 235);
        ui::textToDisplay(ui::SMALL, 20, TILT_Y + 9, "Tilt", SOFT);
        const char *line = value == board::TILT_ON ? "on" : value == board::TILT_OFF ? "off"
                         : value == board::TILT_SAY_RIGHT ? "it right" : value == board::TILT_SAY_UP ? "it up" : "no sensor";
        int w = ui::textToDisplay(ui::SMALL, 4, TILT_Y + 20, line, value == board::TILT_ON ? GREEN : INK);
        int arrow = tiltArrow(value);
        if (arrow >= 0) ui::iconToDisplay((ui::Icon)arrow, 4 + w + 3, TILT_Y + 14, PINK, 255);
        d.endWrite();
        board::unlockDisplay();
        return;
    }
    d.fillRect(OSD_X, OSD_Y, OSD_W, OSD_H, 0x0000);
    if (what) {
        const bool vol = what == board::OSD_VOLUME;
        ui::iconToDisplay(vol ? ui::IC_SPEAKER : ui::IC_SUN, OSD_X + (vol ? 1 : 0), OSD_Y + (vol ? 1 : 0), SOFT, 235);
        const int bx = OSD_X + 16, bw = OSD_W - 16, fill = (value * bw + 127) / 255;
        d.fillRect(bx, OSD_Y + 4, bw, 3, d.color565(0x2A, 0x2A, 0x34));
        if (fill > 0) d.fillRect(bx, OSD_Y + 4, fill, 3, ui::rgb565(14));
    }
    d.endWrite();
    board::unlockDisplay();
}

// From the board (core 0): the volume or the brightness is another now, or its moment is over.
void osdChanged(int what, int value)
{
    if (!ui::ready()) {                           // a cart has the screen
        osdToDisplay(what, value);
        if (what) s_known[what] = (int16_t)value;
        return;
    }
    if (!what) return;                            // (in the menus it goes by its own clock)
    const uint32_t now = millis();
    const bool showing = s_toastWhat == what && now - s_toastAt < TOAST_SHOW + TOAST_OUT;
    if (!showing) {
        s_toastStart = s_known[what] >= 0 ? s_known[what] : (int16_t)value;
        s_toastFrom = now;
    }
    s_known[what] = (int16_t)value;
    s_toastValue = (uint8_t)value;
    s_toastAt = now;
    s_toastWhat = (uint8_t)what;
}

}  // namespace

void begin()
{
    ui::setOverlay(toastOverlay);
    board::setOsd(osdChanged);
}

bool toastMoves()
{
    if (!ui::ready()) return false;
    const uint32_t now = millis();
    if (s_toastWhat) {
        if (now - s_toastAt >= TOAST_SHOW + TOAST_OUT) {
            s_toastWhat = 0;                      // its moment is over
        } else {
            if (s_toastStart >= 0) {              // just up: the bar runs from where it was
                s_toastBar = s_toastStart;
                s_toastStart = -1;
            }
            const float to = s_toastValue;
            s_toastBar = fabsf(to - s_toastBar) < 1.0f ? to : s_toastBar + (to - s_toastBar) * 0.4f;
        }
    }
    return lookAt(now) != s_onScreen;
}

void toastOff()
{
    s_toastWhat = 0;
    s_toastStart = -1;
}

// ---- pieces ---------------------------------------------------------------------------------------

void emblem(int x, int y, int scale, int a) { ui::sprite(x, y, BRAND_EMBLEM_W, BRAND_EMBLEM_H, BRAND_EMBLEM, scale, a); }

void smallEmblem(int x, int y, int a) { ui::sprite(x, y, BRAND_SMALL_W, BRAND_SMALL_H, BRAND_SMALL, 1, a); }

int key(int x, int y, const char *legend, int a)
{
    int tw = ui::textWidth(ui::SMALL, legend);
    int w = tw + 8 < KEY_H ? KEY_H : tw + 8;
    cap(x, y, w, a);
    ui::text(ui::SMALL, x + (w - tw + 1) / 2, y + 9, legend, INK, a * 235 / 255);
    return w;
}

int key(int x, int y, ui::Icon legend, int a)
{
    int w = ui::iconW(legend) + 6 < KEY_H ? KEY_H : ui::iconW(legend) + 6;
    cap(x, y, w, a);
    ui::icon(legend, x + (w - ui::iconW(legend)) / 2, y + (KEY_H - ui::iconH(legend) + 1) / 2, INK, a * 235 / 255);
    return w;
}

int hint(int x, int y, const char *legend, const char *does, int a)
{
    int w = key(x, y, legend, a);
    return w + 4 + ui::text(ui::SMALL, x + w + 4, y + 9, does, INK, a * 215 / 255);
}

int hint(int x, int y, ui::Icon legend, const char *does, int a)
{
    int w = key(x, y, legend, a);
    return w + 4 + ui::text(ui::SMALL, x + w + 4, y + 9, does, INK, a * 215 / 255);
}

int hintWidth(const char *legend, const char *does)
{
    int tw = ui::textWidth(ui::SMALL, legend);
    return (tw + 8 < KEY_H ? KEY_H : tw + 8) + 4 + ui::textWidth(ui::SMALL, does);
}

void battery(int x, int y, int percent, int a)
{
    ui::Rgb c = percent >= 0 && percent < 20 ? RED : INK;
    ui::ring(x, y, 15, 9, 3, c, a * 170 / 255);
    ui::round(x + 15, y + 3, 2, 3, 1, c, a * 170 / 255);
    if (percent < 0) return;
    int w = (11 * (percent > 100 ? 100 : percent) + 50) / 100;
    if (w < 2) w = 2;
    ui::round(x + 2, y + 2, w, 5, 1, c, a);
}

void signal(int x, int y, int bars, int a)
{
    for (int b = 0; b < 3; b++) {
        int h = 3 + b * 3;
        ui::round(x + b * 5, y + 9 - h, 3, h, 1, INK, b < bars ? a : a * 60 / 255);
    }
}

void bar(int x, int y, int w, float progress, uint32_t ms, int a)
{
    ui::round(x, y, w, 4, 2, 0xFFFFFF, a * 38 / 255);
    if (progress < 0.0f) {                        // not known: a third of it, to and fro, slowing at the ends
        int seg = w / 3, span = w - seg;
        float t = (ms % 1600) / 800.0f;
        if (t > 1.0f) t = 2.0f - t;
        t = t * t * (3.0f - 2.0f * t);
        ui::round(x + (int)(t * span + 0.5f), y, seg, 4, 2, PINK, a);
        return;
    }
    if (progress > 1.0f) progress = 1.0f;
    int fill = (int)(progress * w + 0.5f);
    if (fill < 4) fill = 4;
    ui::round(x, y, fill, 4, 2, PINK, a);
    if (fill > 12) {                              // a light running along what is done
        int at = (int)((ms % 1400) * (fill + 24) / 1400) - 12;
        ui::clip(x, y, fill, 4);
        ui::round(x + at, y, 12, 4, 2, 0xFFFFFF, a * 120 / 255);
        ui::noClip();
    }
}

// The game's picture is 128x128 at (56, 3): 56 pixels either side of it.
void chrome(const char *title, int a)
{
    const int soft = a * 150 / 255;
    // left: the cart, and the keys that move (the arrows printed on them)
    ui::textWrap(ui::SMALL, 4, 11, 50, ui::lineHeight(ui::SMALL), 2, title, INK, a * 225 / 255);
    key(21, 43, ui::IC_UP, a);
    key(6, 58, ui::IC_LEFT, a);
    key(21, 58, ui::IC_DOWN, a);
    key(36, 58, ui::IC_RIGHT, a);
    ui::textCentre(ui::SMALL, 28, 85, "Move", SOFT, soft);
    // right: the two buttons, the way out...
    ui::icon(ui::IC_O, 190, 9, PINK, a * 230 / 255);
    key(204, 7, "Z", a);
    key(220, 7, "C", a);
    ui::icon(ui::IC_X, 190, 27, PINK, a * 230 / 255);
    key(204, 25, "X", a);
    key(220, 25, "V", a);
    int w = key(188, 47, ui::IC_ENTER, a);
    ui::text(ui::SMALL, 188 + w + 4, 57, "Menu", SOFT, a * 190 / 255);
    w = key(188, 64, "esc", a);
    ui::text(ui::SMALL, 188 + w + 4, 74, "Quit", SOFT, a * 190 / 255);
    // ...and what Fn does: with the arrows louder and quieter, darker and lighter; with T, tilt
    ui::icon(ui::IC_SPEAKER, 189, 84, SOFT, soft);
    int x = 204 + ui::text(ui::SMALL, 204, 91, "fn", SOFT, soft) + 4;
    ui::icon(ui::IC_UP, x, 85, SOFT, soft);
    ui::icon(ui::IC_DOWN, x + 9, 85, SOFT, soft);
    ui::icon(ui::IC_SUN, 188, 96, SOFT, soft);
    ui::text(ui::SMALL, 204, 104, "fn", SOFT, soft);
    ui::icon(ui::IC_LEFT, x, 98, SOFT, soft);
    ui::icon(ui::IC_RIGHT, x + 9, 98, SOFT, soft);
    if (board::hasTilt()) {
        const bool on = board::tiltOn();
        ui::icon(ui::IC_TILT, 188, 109, on ? PINK : SOFT, on ? a * 230 / 255 : soft);
        ui::text(ui::SMALL, 204, 117, "fn T", on ? INK : SOFT, on ? a * 225 / 255 : soft);
    }
}

String titleOf(const String &path)
{
    String n = path.substring(path.lastIndexOf('/') + 1);
    String low = n;
    low.toLowerCase();
    if (low.endsWith(".p8.png")) n = n.substring(0, n.length() - 7);
    else if (low.endsWith(".p8")) n = n.substring(0, n.length() - 3);
    if (path.startsWith(cfg::BBS)) {              // the BBS's ids end in a version: "celeste-12"
        int dash = n.lastIndexOf('-');
        bool digits = dash > 0 && dash < (int)n.length() - 1;
        for (unsigned i = dash + 1; digits && i < n.length(); i++) digits = n[i] >= '0' && n[i] <= '9';
        if (digits) n = n.substring(0, dash);
    }
    String out;
    bool start = true;
    for (unsigned i = 0; i < n.length(); i++) {
        char c = n[i];
        if (c == '_' || c == '-' || c == ' ') {
            if (out.length() && !start) out += ' ';
            start = true;
            continue;
        }
        if (start && c >= 'a' && c <= 'z') c = (char)(c - 32);
        out += c;
        start = false;
    }
    out.trim();
    return out.length() ? out : n;
}

// ---- the boot splash ---------------------------------------------------------------------------------

void splash()
{
    if (!ui::ready()) return;
    stop();
    ui::frame([] { paintSplash(0.03f, 0); });
    s_isSplash = true;
    start(SPLASH_BAR_X, SPLASH_BAR_Y, SPLASH_BAR_W, 0.05f);
}

void splashProgress(float p)
{
    if (s_on && s_isSplash && p > s_target) s_target = p;
}

void splashEnd()
{
    if (!s_on || !s_isSplash) return;
    s_target = 1.0f;                              // a last glimpse of it full
    uint32_t t = millis();
    while (s_shown < 0.99f && millis() - t < 120) delay(5);
    stop();
    s_isSplash = false;
}

// ---- a bar while core 1 waits ----------------------------------------------------------------------

void busy(const ui::Mesh &m, int x, int y, int w)
{
    stop();
    s_isSplash = false;
    s_mesh = m;
    start(x, y, w, -1.0f);
}

void busyProgress(float p)
{
    if (!s_on || s_isSplash) return;
    if (p < 0.0f) p = 0.0f;
    if (p > 1.0f) p = 1.0f;
    if (s_shown < 0.0f) s_shown = 0.0f;
    s_target = p;
}

void busyEnd() { stop(); }

void stopAnimation() { stop(); }

// ---- a cart about to start ------------------------------------------------------------------------

void launch(const char *title, const uint8_t *label)
{
    stop();
    top::show(title, label, true);                // a second screen, if there is one: this is the game now
    if (!ui::ready()) return;
    toastOff();                                   // (nothing of the menus stays on the screen)
    ui::frame([&] {
        ui::fill(0x000000);
        chrome(title);
        if (label) ui::cover(cfg::SCREEN_X, cfg::SCREEN_Y, label, 0);
        else emblem(cfg::SCREEN_X + 32, cfg::SCREEN_Y + 28, 2);
    });
    chromeShown = true;
}

// ---- onto the display --------------------------------------------------------------------------------

void emblemToDisplay(int x, int y, int scale)
{
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.startWrite();
    for (int yy = 0; yy < BRAND_EMBLEM_H; yy++) {
        int xx = 0;
        while (xx < BRAND_EMBLEM_W) {             // runs of one colour: few transfers
            uint8_t c = emblemPx(xx, yy);
            int run = 1;
            while (xx + run < BRAND_EMBLEM_W && emblemPx(xx + run, yy) == c) run++;
            if (c != 255) d.fillRect(x + xx * scale, y + yy * scale, run * scale, scale, ui::rgb565(c));
            xx += run;
        }
    }
    d.endWrite();
    board::unlockDisplay();
}

void drawBar(int x, int y, int w, int h, float progress, uint32_t ms)
{
    auto &d = M5Cardputer.Display;
    const uint16_t track = ui::rgb565(1), ink = ui::rgb565(14), light = ui::rgb565(15), white = ui::rgb565(7);
    d.startWrite();
    if (progress < 0.0f) {                        // not known: a third of the bar sliding to and fro
        int seg = w / 3;
        int span = w - seg;
        int t = (int)(ms % 1600);
        int pos = t < 800 ? t * span / 800 : (1600 - t) * span / 800;
        d.fillRect(x, y, pos, h, track);
        d.fillRect(x + pos, y, seg, h, ink);
        d.fillRect(x + pos + seg, y, w - pos - seg, h, track);
        d.fillRect(x + pos + seg / 2 - 2, y, 4, h, light);
    } else {
        if (progress > 1.0f) progress = 1.0f;
        int fill = (int)(progress * w + 0.5f);
        d.fillRect(x, y, fill, h, ink);
        d.fillRect(x + fill, y, w - fill, h, track);
        if (fill > 8) {                           // a light running along what is done
            int glint = (int)((ms % 1200) * (fill + 16) / 1200) - 8;
            int gx = glint < 0 ? 0 : glint, gw = (glint + 8 > fill ? fill : glint + 8) - gx;
            if (gw > 0) d.fillRect(x + gx, y, gw, h, light);
            if (gw > 2) d.fillRect(x + gx + gw / 2 - 1, y, 2, h, white);
        }
    }
    d.endWrite();
}

}  // namespace brand
