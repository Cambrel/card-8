// Shelf.cpp — see Shelf.h.
#include "Shelf.h"

#include <math.h>

#include "Brand.h"
#include "Config.h"
#include "Top.h"

namespace shelf {

ui::Rgb Client::colour(int) { return brand::INK; }
ui::Rgb Client::iconColour(int) { return brand::PINK; }
const ui::Mesh &Client::tileMesh(int) { return brand::NIGHT; }

namespace {

using brand::INK;
using brand::SOFT;

constexpr int PITCH = ui::H;                      // labels are a strip: one to a screen
constexpr int MID = 66, ROW = 19;                 // the wheel: its middle line, its rows
constexpr int TEXT_X = PX0 + 4, TEXT_W = 86;      // a name in the lens
constexpr int MAX_SLOTS = 3;
constexpr uint32_t ARRIVE_MS = 280, LAUNCH_MS = 260;

Client *s_c;
int s_sel;
int s_dir = 1;                    // which way the wheel last went

// The labels in memory: the chosen cart's and the neighbours there is room for.
struct Slot {
    int entry = -1;
    bool ok = false;
    uint8_t *px = nullptr;
    ui::Mesh mesh;
    uint32_t shownAt = 0;         // when it came in (it fades in); 0: it was there already
};
Slot s_slot[MAX_SLOTS];
int s_slots;

// what moves
float s_pos;                      // where the wheel is, on its way to s_sel
ui::MeshEase s_back;              // the backdrop, on its way to the chosen label's colours
uint32_t s_stepAt, s_movedAt, s_restAt;
uint32_t s_arriveAt;              // the screen coming in...
bool s_fromGame;                  // ...from a game (its label glides back) or from nothing
uint32_t s_holdSince, s_nextRepeat;
int s_marqueeShown;               // where the running name was last painted
bool s_dirty;

inline int count() { return s_c ? s_c->count() : 0; }

// ---- labels ---------------------------------------------------------------------------------

Slot *slotOf(int entry)
{
    for (int i = 0; i < s_slots; i++)
        if (s_slot[i].px && s_slot[i].entry == entry) return &s_slot[i];
    return nullptr;
}

void loadInto(Slot &s, int entry)
{
    s.entry = entry;
    s.ok = false;
    s.shownAt = 0;
    if (!s.px || entry < 0 || entry >= count() || s_c->isTile(entry)) return;
    if (!s_c->label(entry, s.px)) return;
    for (int i = 0; i < 128 * 128 && !s.ok; i++) s.ok = s.px[i] != 0;      // (all black: it has no label)
    if (s.ok) s.mesh = ui::meshFromCover(s.px);
}

int s_told = -1;                  // the entry a second screen was last told of (Top.h), and its label then
const uint8_t *s_toldLabel;

inline bool isCart(int i) { return i >= 0 && i < count() && !s_c->isTile(i); }

// One label read, if one is wanted: the chosen cart's first, then the one the
// wheel is heading for, then the one behind. True if it read one.
bool loadOne()
{
    const int want[3] = {s_sel, s_sel + s_dir, s_sel - s_dir};
    for (int n = 0; n < s_slots && n < 3; n++) {
        int w = want[n];
        if (!isCart(w) || slotOf(w)) continue;
        for (int i = 0; i < s_slots; i++) {
            Slot &s = s_slot[i];
            if (!s.px) continue;
            bool wanted = false;
            for (int k = 0; k < s_slots && k < 3; k++) wanted = wanted || (s.entry == want[k] && isCart(want[k]));
            if (wanted) continue;
            loadInto(s, w);
            if (w == s_sel) s.shownAt = millis() | 1;
            return true;
        }
        return false;
    }
    return false;
}

ui::Mesh meshFor(int entry, const ui::Mesh &otherwise)
{
    if (entry < 0 || entry >= count()) return brand::NIGHT;
    if (s_c->isTile(entry)) return s_c->tileMesh(entry);
    Slot *s = slotOf(entry);
    if (!s) return otherwise;                     // not read yet: as it was
    return s->ok ? s->mesh : brand::NIGHT;
}

// ---- drawing ---------------------------------------------------------------------------------

// A frame's numbers, worked out once (painting runs once a band).
struct View {
    uint32_t now;
    float pos;
    ui::Mesh mesh;
    int panelA, panelDx;          // the panel: how solid, how far it has yet to slide in
    int coverX, coverR, coverA, shadowA;
    int chromeA;                  // the game's key hints (leaving for a game, or back from one)
    const char *chromeTitle;
    int marquee;                  // the chosen name, moved left by this
    int selW;                     // its width
    int thumbA;
    bool rest;                    // the wheel is still
};

int rowAlpha(float d)
{
    if (d < 0) d = -d;
    if (d < 1.0f) return 255 - (int)(d * 112.0f);
    if (d < 2.0f) return 143 - (int)((d - 1.0f) * 79.0f);
    if (d < 2.8f) return (int)((2.8f - d) * 80.0f);
    return 0;
}

void art(int entry, int x, int y, const View &v)
{
    if (y <= -128 - 8 || y >= ui::H) return;
    ui::shadow(x, y + 2, 128, 128, v.coverR, 6, v.shadowA);
    if (s_c->isTile(entry)) {
        s_c->tile(entry, x, y, v.coverR, v.coverA);
        return;
    }
    Slot *s = slotOf(entry);
    if (!s) {
        ui::round(x, y, 128, 128, v.coverR, 0xFFFFFF, v.coverA * 22 / 255);    // not read yet
        return;
    }
    if (!s->ok) {
        plainTile(x, y, v.coverR, v.coverA, "No label");
        return;
    }
    int a = v.coverA;
    if (s->shownAt) {
        uint32_t age = v.now - s->shownAt;
        if (age < 160) {
            ui::round(x, y, 128, 128, v.coverR, 0xFFFFFF, v.coverA * 22 / 255);
            a = a * (int)age / 160;
        }
    }
    ui::cover(x, y, s->px, v.coverR, a);
}

void row(int i, int x, int base, int a, const View &v)
{
    int ic = s_c->icon(i);
    if (ic >= 0) {
        ui::icon((ui::Icon)ic, x, base - (ui::iconH((ui::Icon)ic) + 10) / 2, s_c->iconColour(i), a);
        x += ui::iconW((ui::Icon)ic) + 4;
    }
    ui::Rgb c = s_c->colour(i);
    const char *t = s_c->title(i);
    if (i == s_sel && v.selW > TEXT_W) {          // too long for the lens: it runs along, thinning out where there is more
        const int over = v.selW - TEXT_W;
        ui::clip(x, 17, TEXT_X + TEXT_W - x, 100);
        ui::fade(v.marquee < 14 ? v.marquee : 14, over - v.marquee < 14 ? over - v.marquee : 14);
        ui::text(ui::LIST, x - v.marquee, base, t, c, a);
        ui::clip(PX0 - 4, 17, 104, 100);
    } else {
        ui::textFit(ui::LIST, x, base, t, TEXT_W - (x - TEXT_X), c, a);
    }
}

void panel(const View &v)
{
    const int a = v.panelA, dx = v.panelDx;
    if (a <= 0) return;
    s_c->top(a, dx);

    // the lens, and the names running through it
    ui::round(PX0 - 4 + dx, MID - 10, 102, 20, 10, 0xFFFFFF, a * 36 / 255);
    ui::clip(PX0 - 4, 17, 104, 100);
    int first = (int)floorf(v.pos) - 3;
    for (int i = first; i <= first + 7; i++) {
        if (i < 0 || i >= count()) continue;
        float d = i - v.pos;
        int ra = rowAlpha(d) * a / 255;
        if (ra <= 0) continue;
        row(i, TEXT_X + dx, MID + (int)lroundf(d * ROW) + 5, ra, v);
    }
    ui::noClip();
    if (v.thumbA > 0 && count() > 1) {            // where in the list we are, while it moves
        int span = 92, h = span * 5 / (count() + 4);
        if (h < 8) h = 8;
        int at = (int)((span - h) * v.pos / (count() - 1) + 0.5f);
        ui::round(238, 20 + at, 2, h, 1, 0xFFFFFF, v.thumbA * a / 255);
    }
    if (count() <= 1) s_c->nothing(a, dx);
    s_c->bottom(a, dx);
}

void paint(const View &v)
{
    ui::backdrop(v.mesh);
    if (v.chromeA > 0) brand::chrome(v.chromeTitle, v.chromeA);
    // the labels: the one the wheel is at, and the one it is leaving or reaching
    int at = (int)floorf(v.pos);
    for (int i = at; i <= at + 1; i++) {
        if (i < 0 || i >= count()) continue;
        art(i, v.coverX, COVER_Y + (int)lroundf((i - v.pos) * PITCH), v);
    }
    if (v.rest && v.panelA >= 255 && count()) s_c->over(s_sel);
    panel(v);
}

inline float smooth(float t) { return t <= 0 ? 0 : t >= 1 ? 1 : t * t * (3 - 2 * t); }

// ---- movement ---------------------------------------------------------------------------------

enum { STILL, LENS, ALL };        // how much of the screen has changed

// The chosen name, when it is too long for the lens: waits, runs to its end,
// waits, runs back.
int marqueeAt(int over, uint32_t sinceRest)
{
    if (over <= 0) return 0;
    const uint32_t wait = 1300, run = (uint32_t)over * 1000 / 30;     // 30 pixels a second: one every other frame
    uint32_t t = sinceRest % (2 * (wait + run));
    if (t < wait) return 0;
    if (t < wait + run) return (int)((t - wait) * 30 / 1000);
    if (t < 2 * wait + run) return over;
    return over - (int)((t - 2 * wait - run) * 30 / 1000);
}

// Moves everything on to now; says how much needs painting. v is filled for it.
int step(uint32_t now, View &v)
{
    float dt = (now - s_stepAt) * 0.001f;
    if (dt > 0.05f) dt = 0.05f;
    s_stepAt = now;
    int what = STILL;

    float d = s_sel - s_pos;
    if (fabsf(d) > 0.002f) {
        s_pos += d * (1.0f - expf(-dt / 0.062f));
        what = ALL;
        s_restAt = now;
    } else {
        s_pos = (float)s_sel;
    }
    int near = (int)lroundf(s_pos);
    ui::Mesh target = meshFor(near, s_back.now());
    if (s_back.step(target, 1.0f - expf(-dt / 0.14f))) what = ALL;

    v.now = now;
    v.pos = s_pos;
    v.mesh = s_back.now();
    v.rest = what != ALL;
    v.panelA = 255;
    v.panelDx = 0;
    v.coverX = COVER_X;
    v.coverR = COVER_R;
    v.coverA = 255;
    v.shadowA = 120;
    v.chromeA = 0;
    v.chromeTitle = "";

    // arriving: from a game its label glides back from the middle; else everything fades in
    uint32_t since = now - s_arriveAt;
    if (since < ARRIVE_MS) {
        float e = smooth((float)since / ARRIVE_MS);
        what = ALL;
        v.rest = false;
        v.panelA = (int)(255 * smooth((e - 0.25f) / 0.75f));
        v.panelDx = (int)((1 - e) * 12);
        if (s_fromGame) {
            v.coverX = cfg::SCREEN_X + (int)lroundf((COVER_X - cfg::SCREEN_X) * e);
            v.coverR = (int)(COVER_R * e);
            v.shadowA = (int)(120 * e);
            v.mesh = s_back.now(e);
            v.chromeA = (int)(255 * (1 - smooth(e / 0.5f)));
            v.chromeTitle = count() ? s_c->title(s_sel) : "";
        } else {
            v.coverA = (int)(255 * e);
            v.shadowA = (int)(120 * e);
        }
    }
    for (int i = 0; i < s_slots; i++) {           // a label fading in
        Slot &s = s_slot[i];
        if (!s.px || !s.shownAt) continue;
        if (s.entry == near && now - s.shownAt < 160) what = ALL;
        else if (now - s.shownAt >= 160) s.shownAt = 0;
    }

    // the list's thumb: there while the wheel moves, and a moment after
    uint32_t still = now - s_restAt;
    v.thumbA = still < 500 ? 110 : still < 800 ? (int)(110 * (800 - still) / 300) : 0;
    if (still >= 500 && still < 800) what = ALL;

    v.selW = 0;
    if (count()) {
        v.selW = ui::textWidth(ui::LIST, s_c->title(s_sel));
        int ic = s_c->icon(s_sel);
        if (ic >= 0) v.selW += ui::iconW((ui::Icon)ic) + 4;
    }
    v.marquee = 0;
    if (what != ALL && v.selW > TEXT_W) {
        v.marquee = marqueeAt(v.selW - TEXT_W, still);
        if (v.marquee != s_marqueeShown) what = LENS;
    }
    return what;
}

void setChosen(int i, uint32_t now)
{
    int n = count();
    if (i >= n) i = n - 1;
    if (i < 0) i = 0;
    if (i != s_sel) s_dir = i > s_sel ? 1 : -1;
    s_sel = i;
    s_movedAt = now;
}

}  // namespace

void whyChip(const char *why)
{
    const int x = COVER_X, y = COVER_Y;
    int w = ui::textWidth(ui::SMALL, why);
    if (w > 92) w = 92;
    ui::round(x + 5, y + 104, w + 31, 19, 9, 0x000000, 215);
    ui::ring(x + 5, y + 104, w + 31, 19, 9, 0xFFFFFF, 34);
    ui::icon(ui::IC_WARN, x + 11, y + 107, brand::RED);
    ui::textFit(ui::SMALL, x + 28, y + 116, why, 92, INK);
}

void plainTile(int x, int y, int r, int a, const char *says)
{
    ui::round(x, y, 128, 128, r, 0xFFFFFF, a * 24 / 255);
    brand::emblem(x + 32, y + 22, 2, a * 150 / 255);
    if (says) ui::textCentre(ui::SMALL, x + 64, y + 106, says, SOFT, a * 170 / 255);
}

void hiddenTile(int x, int y, int r, int a, int n, bool showing)
{
    ui::round(x, y, 128, 128, r, 0xFFFFFF, a * 24 / 255);
    if (showing) ui::icon(ui::IC_EYE, x + 12, y + 16, UNHIDDEN, a * 235 / 255);
    else ui::icon(ui::IC_EYE_OFF, x + 12, y + 16, SOFT, a * 210 / 255);
    char t[24];
    snprintf(t, sizeof t, showing ? "%d shown" : "%d hidden", n);
    ui::text(ui::BIG, x + 11, y + 54, t, INK, a);
    ui::textWrap(ui::SMALL, x + 12, y + 70, 106, ui::lineHeight(ui::SMALL), 5,
                 showing ? "The carts in pink failed on this Cardputer. Each says what went wrong."
                         : "Carts that ran out of memory or stopped with an error on this Cardputer.",
                 SOFT, a * 225 / 255);
}

void open(Client *c, int labels, int chosenEntry, bool fromGame)
{
    close();
    s_c = c;
    s_slots = labels < 1 ? 1 : labels > MAX_SLOTS ? MAX_SLOTS : labels;
    for (int i = 0; i < s_slots; i++) {
        s_slot[i].px = (uint8_t *)malloc(128 * 128);
        s_slot[i].entry = -1;
    }
    uint32_t now = millis();
    s_sel = -1;
    setChosen(chosenEntry, now);
    s_dir = 1;
    s_pos = (float)s_sel;
    if (isCart(s_sel)) loadInto(s_slot[0], s_sel);        // its label, before anything shows
    s_fromGame = fromGame && isCart(s_sel);
    s_back.jump(meshFor(s_sel, brand::NIGHT));
    now = millis();
    s_stepAt = s_arriveAt = now;
    s_restAt = now - 1000;
    s_holdSince = 0;
    s_dirty = true;
    s_told = -1;                                  // (a second screen is told again: a game may have been on it)
}

void close()
{
    for (auto &s : s_slot) {
        free(s.px);
        s.px = nullptr;
        s.entry = -1;
    }
    s_slots = 0;
    s_c = nullptr;
}

bool turn(board::Key &k)
{
    if (!s_c) return board::nextKey(k, 40);
    uint32_t now = millis();
    View v;
    int what = step(now, v);
    const bool toast = brand::toastMoves();       // the volume display, over the top rows
    // the chosen tile has something moving (a page on its way): its strip, 60 times a second
    const bool tileMoves = v.rest && v.panelA >= 255 && count() && s_c->isTile(s_sel) && s_c->tileMoves(s_sel);
    if (what == ALL || s_dirty || what == LENS) s_marqueeShown = v.marquee;
    if (what == ALL || s_dirty) {
        ui::frame([&] { paint(v); });
    } else {
        if (what == LENS) ui::frameRows(MID - 10, MID + 10, [&] { paint(v); });
        if (toast) ui::frameRows(0, brand::TOAST_ROWS, [&] { paint(v); });
        if (tileMoves && ui::msToFrame() == 0) {
            ui::frameRows(TILE_BAR_Y - 1, TILE_BAR_Y + 5, [&] { paint(v); });
        }
    }
    s_dirty = false;

    // a second screen, if there is one: the chosen cart, once the wheel is still (and again when its label is in)
    if (v.rest && count()) {
        const uint8_t *label = isCart(s_sel) ? chosenLabel() : nullptr;
        if (s_told != s_sel || s_toldLabel != label) {
            s_told = s_sel;
            s_toldLabel = label;
            top::show(s_c->title(s_sel), label, false);
        }
    }

    // a key held: the wheel keeps turning
    uint16_t held = board::buttons(0);
    bool up = held & 4, down = held & 8;
    if (up != down) {
        if (!s_holdSince) {
            s_holdSince = now | 1;
            s_nextRepeat = now + 380;
        } else if ((int32_t)(now - s_nextRepeat) >= 0) {
            setChosen(s_sel + (down ? 1 : -1), now);
            s_nextRepeat = now + 75;
        }
    } else {
        s_holdSince = 0;
    }

    // the next frame on time (60 a second) while anything moves; else a key, for a while
    const bool marquee = v.selW > TEXT_W;         // (a long name runs through the lens)
    const bool moving = what != STILL || toast || tileMoves || marquee || s_dirty;
    uint32_t wait = moving ? ui::msToFrame() : 40;
    if (board::nextKey(k, wait ? wait : 1)) return true;
    // at rest: the labels wanted next are read, one at a time
    if (what != ALL && now - s_movedAt > 90 && loadOne()) s_dirty = true;
    return false;
}

int chosen() { return s_sel; }

void move(int by) { setChosen(s_sel + by, millis()); }

void choose(int i)
{
    setChosen(i, millis());
    s_pos = (float)s_sel;
    s_dirty = true;
}

void listChanged()
{
    for (auto &s : s_slot) s.entry = -1;
    s_dirty = true;
}

void repaint() { s_dirty = true; }

void shift(int by)
{
    if (!s_c || !by) return;
    s_sel += by;
    s_pos += by;
    for (auto &s : s_slot)
        if (s.entry >= 0) s.entry = s.entry + by >= 0 ? s.entry + by : -1;
    if (s_sel < 0) s_sel = 0;
    if (s_sel >= count()) s_sel = count() - 1;
    s_dirty = true;
}

const uint8_t *chosenLabel()
{
    Slot *s = slotOf(s_sel);
    return s && s->ok ? s->px : nullptr;
}

void launch(const char *title)
{
    if (!s_c || !count()) return;
    s_pos = (float)s_sel;
    if (isCart(s_sel) && !slotOf(s_sel)) loadInto(s_slot[0], s_sel);
    Slot *s = slotOf(s_sel);
    const uint8_t *label = s && s->ok ? s->px : nullptr;
    View v;
    step(millis(), v);
    uint32_t t0 = millis();
    for (;;) {
        float e = smooth((float)(millis() - t0) / LAUNCH_MS);
        if (e >= 1.0f) break;
        v.panelA = (int)(255 * (1 - smooth(e / 0.45f)));
        v.panelDx = 0;
        v.coverX = COVER_X + (int)lroundf((cfg::SCREEN_X - COVER_X) * e);
        v.coverR = (int)(COVER_R * (1 - e));
        v.coverA = label ? 255 : (int)(255 * (1 - e));
        v.shadowA = (int)(120 * (1 - e));
        v.mesh = s_back.now(1 - e);
        v.chromeA = (int)(255 * smooth((e - 0.35f) / 0.65f));
        v.chromeTitle = title;
        v.rest = false;
        v.thumbA = 0;
        v.marquee = 0;
        ui::waitFrame();
        ui::frame([&] { paint(v); });
    }
    brand::launch(title, label);
}

}  // namespace shelf
