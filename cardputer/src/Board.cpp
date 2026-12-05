// Board.cpp — see Board.h.
#include "Board.h"

#include <M5Cardputer.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>

#include "Pad.h"
#include "Top.h"
extern "C" {
#include "hid_report.h"
}

namespace board {

// PICO-8 buttons (p8_input.h's BUTTON_MASK_*; written out to keep the C core's
// headers out of C++)
enum : uint16_t {
    B_LEFT = 1, B_RIGHT = 2, B_UP = 4, B_DOWN = 8, B_O = 16, B_X = 32, B_PAUSE = 64, B_ESCAPE = 256,
};

static SemaphoreHandle_t s_display;
static QueueHandle_t s_keys;
static SPIClass s_sdSpi(FSPI);          // SPI2: the display has SPI3 (HSPI on the S3)
static bool s_sd;
static volatile uint16_t s_buttons[2];
static volatile Hook s_hook;
static uint64_t s_held;                 // keys held at the last look: bit y*14+x
static Preferences s_prefs;
static uint8_t s_volume = 128, s_bright = 160;
static bool s_fps;
static uint32_t s_osdUntil;

// ---- tilt -------------------------------------------------------------------
enum Tilt : uint8_t { T_OFF, T_LEVEL, T_LEARN_RIGHT, T_BACK_RIGHT, T_LEARN_UP, T_BACK_UP, T_ON };
static bool s_hasImu, s_tiltWanted;
static volatile bool s_tiltActive;      // a game runs
static volatile Tilt s_tilt = T_OFF;
// Learnt once (Preferences): the way gravity moves, in the sensor's own axes, when
// the Cardputer leans right - its left-right axis, however the chip sits - and
// whether "up" is leaning the top away (+1) or towards you (-1); 0: not learnt.
static float s_right[3];
static int8_t s_upSign;
static float s_level[3], s_sum[3], s_upDir[3];
static int s_levelN;
static uint16_t s_tiltButtons;
static uint32_t s_tiltAt, s_promptAt;
static bool s_announce;                 // say "tilt on" once level is known
static uint32_t s_bootFree;
static uint32_t s_restartAt;            // the pad was turned on or off: start again then
static volatile int8_t s_battery = -1;  // as of a moment ago (for a second screen)
static uint32_t s_batteryAt;
static uint8_t s_topSay;                // about the second screen, once there is someone to tell

static inline int keyBit(int x, int y) { return y * 14 + x; }
static inline bool down(uint64_t held, int x, int y) { return (held >> keyBit(x, y)) & 1; }

// ---- the keyboard -----------------------------------------------------------

static uint16_t player1(uint64_t h)
{
    uint16_t b = 0;
    if (down(h, 10, 3)) b |= B_LEFT;                          // ,
    if (down(h, 12, 3)) b |= B_RIGHT;                         // /
    if (down(h, 11, 2)) b |= B_UP;                            // ;
    if (down(h, 11, 3)) b |= B_DOWN;                          // .
    if (down(h, 3, 3) || down(h, 5, 3) || down(h, 8, 3)) b |= B_O;   // z c n
    if (down(h, 4, 3) || down(h, 6, 3) || down(h, 9, 3)) b |= B_X;   // x v m
    if (down(h, 13, 2) || down(h, 10, 1)) b |= B_PAUSE;       // enter, p
    if (down(h, 0, 0)) b |= B_ESCAPE;                         // ` (esc)
    return b;
}

static uint16_t player2(uint64_t h)
{
    uint16_t b = 0;
    if (down(h, 3, 2)) b |= B_LEFT;                           // s
    if (down(h, 5, 2)) b |= B_RIGHT;                          // f
    if (down(h, 3, 1)) b |= B_UP;                             // e
    if (down(h, 4, 2)) b |= B_DOWN;                           // d
    if (down(h, 0, 1) || down(h, 1, 2)) b |= B_O;             // tab, shift
    if (down(h, 2, 2) || down(h, 1, 1)) b |= B_X;             // a, q
    return b;
}

static volatile OsdFn s_osd;

// The volume or the brightness has changed: whoever draws it is told now, and
// told again a moment later that it may go.
static void osd(int what, int value)
{
    OsdFn f = s_osd;
    if (f) f(what, value);
    s_osdUntil = millis() + 1200;
}

static void tiltSay(int what)
{
    OsdFn f = s_osd;
    if (f) f(OSD_TILT, what);
    s_osdUntil = millis() + 1200;
}

static void padSay(int what)
{
    OsdFn f = s_osd;
    if (f) f(OSD_PAD, what);
    s_osdUntil = millis() + 1800;
}

static void topSay(int what)
{
    OsdFn f = s_osd;
    if (f) f(OSD_TOP, what);
    s_osdUntil = millis() + 1800;
}

// A Bluetooth pad's buttons (hid_report.h's HID_*) as the keys they stand for.
// In a game A and B are O and X, and Start is the pause menu; in the menus A
// is Enter and B is back.
static uint64_t padKeys(uint8_t b, bool inGame)
{
    uint64_t h = 0;
    if (!b) return 0;
    if (b & HID_LEFT) h |= 1ull << keyBit(10, 3);
    if (b & HID_RIGHT) h |= 1ull << keyBit(12, 3);
    if (b & HID_UP) h |= 1ull << keyBit(11, 2);
    if (b & HID_DOWN) h |= 1ull << keyBit(11, 3);
    if (b & HID_O) h |= inGame ? 1ull << keyBit(3, 3) : 1ull << keyBit(13, 2);    // z; enter
    if (b & HID_X) h |= inGame ? 1ull << keyBit(4, 3) : 1ull << keyBit(0, 0);     // x; `
    if (b & HID_START) h |= 1ull << keyBit(13, 2);                                // enter
    if (b & HID_BACK) h |= 1ull << keyBit(0, 0);                                  // `
    return h;
}

static void startLevel(bool announce)
{
    s_tilt = T_LEVEL;
    s_levelN = 0;
    s_sum[0] = s_sum[1] = s_sum[2] = 0;
    s_tiltButtons = 0;
    s_announce = announce;
}

static void setTilt(bool on)
{
    s_tiltWanted = on;
    s_prefs.putBool("tilt", on);
    if (on) startLevel(true);
    else {
        s_tilt = T_OFF;
        s_tiltButtons = 0;
    }
}

static void cross(const float *a, const float *b, float *out)
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static bool unit(float *v)
{
    float n = sqrtf(dot(v, v));
    if (n < 1e-3f) return false;
    for (int i = 0; i < 3; i++) v[i] /= n;
    return true;
}

// Up and down: across left-right and the way it is held (so it holds at any angle).
static void upFromLevel()
{
    cross(s_level, s_right, s_upDir);
    if (!unit(s_upDir)) s_upDir[0] = s_upDir[1] = s_upDir[2] = 0;
}

// One look at the sensor (every 10 ms while tilt is on): gravity, as a unit vector.
static void tiltLook(uint32_t now)
{
    float a[3];
    if (!M5.Imu.getAccel(&a[0], &a[1], &a[2])) return;
    float n = sqrtf(dot(a, a));
    if (n < 0.5f || n > 2.0f) return;           // shaken or falling: no sense of down
    float g[3] = {a[0] / n, a[1] / n, a[2] / n}, d[3];
    for (int i = 0; i < 3; i++) d[i] = g[i] - s_level[i];   // (its length: about the angle leant, in radians)
    const bool learning = s_tilt == T_LEARN_RIGHT || s_tilt == T_LEARN_UP || s_tilt == T_BACK_RIGHT || s_tilt == T_BACK_UP;
    if (learning && now - s_promptAt >= 1000) { // the prompts stay up while they are wanted
        s_promptAt = now;
        tiltSay(s_tilt == T_LEARN_UP || s_tilt == T_BACK_UP ? TILT_SAY_UP : TILT_SAY_RIGHT);
    }
    const bool still = dot(d, d) < 0.15f * 0.15f;
    switch (s_tilt) {
    case T_LEVEL:                               // level: how it is held, over a moment
        for (int i = 0; i < 3; i++) s_sum[i] += g[i];
        if (++s_levelN >= 25) {
            for (int i = 0; i < 3; i++) s_level[i] = s_sum[i];
            unit(s_level);
            if (!s_upSign) {
                s_tilt = T_LEARN_RIGHT;
                s_promptAt = now;
                tiltSay(TILT_SAY_RIGHT);
            } else {
                upFromLevel();
                s_tilt = T_ON;
                if (s_announce) tiltSay(TILT_ON);
            }
        }
        break;
    case T_LEARN_RIGHT:                         // a clear lean (20 degrees or so): that way is right
        if (dot(d, d) > 0.35f * 0.35f) {
            for (int i = 0; i < 3; i++) s_right[i] = d[i];
            unit(s_right);
            s_tilt = T_BACK_RIGHT;
        }
        break;
    case T_BACK_RIGHT:
        if (still) {
            upFromLevel();
            s_tilt = T_LEARN_UP;
            s_promptAt = now;
            tiltSay(TILT_SAY_UP);
        }
        break;
    case T_LEARN_UP: {                          // leaning the other way: which of its two sides is up
        float u = dot(d, s_upDir);
        if (fabsf(u) > 0.30f) {
            s_upSign = u > 0 ? 1 : -1;
            s_tilt = T_BACK_UP;
        }
        break;
    }
    case T_BACK_UP:
        if (still) {
            s_prefs.putFloat("tiltX", s_right[0]);
            s_prefs.putFloat("tiltY", s_right[1]);
            s_prefs.putFloat("tiltZ", s_right[2]);
            s_prefs.putChar("tiltU", s_upSign);
            s_tilt = T_ON;
            tiltSay(TILT_ON);
        }
        break;
    case T_ON: {                                // leaning past ~13 degrees presses; back under ~9 lets go
        const float on = 0.22f, off = 0.15f;
        const float r = dot(d, s_right), u = dot(d, s_upDir) * s_upSign;
        uint16_t b = s_tiltButtons;
        auto key = [&](uint16_t bit, bool press, bool release) { if (press) b |= bit; else if (release) b &= ~bit; };
        key(B_RIGHT, r > on, r < off);
        key(B_LEFT, r < -on, r > -off);
        key(B_UP, u > on, u < off);
        key(B_DOWN, u < -on, u > -off);
        s_tiltButtons = b;
        break;
    }
    default:
        break;
    }
}

static void clearOsd()
{
    OsdFn f = s_osd;
    if (f) f(OSD_NONE, 0);
}

// Fn + key: the board's own settings. True when it was one of them.
static bool fnKey(int x, int y)
{
    if (x == 11 && (y == 2 || y == 3)) {                      // Fn ; / Fn .  volume
        int v = s_volume + (y == 2 ? 32 : -32);
        s_volume = (uint8_t)constrain(v, 0, 255);
        M5Cardputer.Speaker.setVolume(s_volume);
        s_prefs.putUChar("vol", s_volume);
        osd(OSD_VOLUME, s_volume);
        return true;
    }
    if (y == 3 && (x == 10 || x == 12)) {                     // Fn , / Fn /  brightness
        int v = s_bright + (x == 12 ? 32 : -32);
        s_bright = (uint8_t)constrain(v, 16, 255);
        M5Cardputer.Display.setBrightness(s_bright);
        s_prefs.putUChar("bright", s_bright);
        osd(OSD_BRIGHTNESS, s_bright);
        return true;
    }
    if (y == 1 && x == 4) {                                   // Fn r  tilt: learn which way is which again
        if (!s_hasImu) tiltSay(TILT_NONE);
        else {
            s_upSign = 0;
            setTilt(true);
        }
        return true;
    }
    if (y == 1 && x == 5) {                                   // Fn t  tilt on / off
        if (!s_hasImu) tiltSay(TILT_NONE);
        else {
            setTilt(!s_tiltWanted);
            if (!s_tiltWanted) tiltSay(TILT_OFF);
        }
        return true;
    }
    if (y == 3 && x == 7) {                                   // Fn b  Bluetooth pad on / off
        if (!pad::built()) padSay(pad::SAY_NONE);
        else if (s_tiltActive) padSay(pad::SAY_IN_MENU);      // (it takes a restart: not in a game)
        else if (!s_restartAt) {
            const bool on = !pad::wanted();
            pad::setWanted(on);
            padSay(on ? pad::SAY_ON : pad::SAY_OFF);
            s_restartAt = millis() + 1300;                    // Bluetooth takes its memory at start-up, and keeps it
        }
        return true;
    }
    if (y == 2 && x == 6) {                                   // Fn g  another pad: the one it knew is forgotten
        if (!pad::built()) padSay(pad::SAY_NONE);
        else if (!pad::wanted()) padSay(pad::SAY_OFF);
        else pad::forget();
        return true;
    }
    if (y == 2 && x == 3) {                                   // Fn s  the second screen: the next kind of it
        if (s_tiltActive) topSay(top::SAY_IN_MENU);           // (it takes a restart: not in a game)
        else {
            topSay(top::next());
            s_restartAt = millis() + 1600;                    // (pressed again before then: the kind after)
        }
        return true;
    }
    if (y == 2 && x == 4) {                                   // Fn d  the second screen the other way up
        if (top::there()) { top::flip(); topSay(top::SAY_TURNED); }
        else topSay(top::SAY_NONE);
        return true;
    }
    if (y == 2 && x == 5) {                                   // Fn f  frame rate on / off
        s_fps = !s_fps;
        s_prefs.putBool("fps", s_fps);
        return true;
    }
    return false;
}

static void poll()
{
    M5Cardputer.update();
    uint64_t held = 0;
    for (const auto &p : M5Cardputer.Keyboard.keyList())
        if (p.x >= 0 && p.x < 14 && p.y >= 0 && p.y < 4) held |= 1ull << keyBit(p.x, p.y);
    held |= padKeys(pad::held(), s_tiltActive);
    const bool fn = down(held, 0, 2), shift = down(held, 1, 2), ctrl = down(held, 0, 3);
    const bool opt = down(held, 1, 3), alt = down(held, 2, 3);
    const uint64_t pressed = held & ~s_held;
    s_held = held;

    s_buttons[0] = fn ? 0 : player1(held) | (s_tiltActive && s_tilt == T_ON ? s_tiltButtons : 0);
    s_buttons[1] = fn ? 0 : player2(held);

    if (!pressed) return;
    for (int i = 0; i < 56; i++) {
        if (!((pressed >> i) & 1)) continue;
        int x = i % 14, y = i / 14;
        if ((y == 2 && x <= 1) || (y == 3 && x <= 2)) continue;   // fn, shift, ctrl, opt, alt alone
        if (fn && fnKey(x, y)) continue;
        Key k;
        const KeyValue_t &kv = _key_value_map[y][x];
        uint8_t c = (shift || ctrl) ? (uint8_t)kv.value_second : (uint8_t)kv.value_first;
        if (c == KEY_ENTER) c = K_ENTER;
        else if (c == KEY_BACKSPACE) c = K_BACK;
        else if (c == KEY_TAB) c = K_TAB;
        else if (fn && x == 0 && y == 0) c = K_ESC;
        k.ch = (char)c;
        k.x = (uint8_t)x;
        k.y = (uint8_t)y;
        k.fn = fn; k.shift = shift; k.ctrl = ctrl; k.alt = alt; k.opt = opt;
        xQueueSend(s_keys, &k, 0);
    }
}

// ---- the core-0 task ----------------------------------------------------------

static void ioTask(void *)
{
    uint32_t lastPoll = 0;
    for (;;) {
        uint32_t now = millis();
        if (now - lastPoll >= 5) {
            lastPoll = now;
            poll();
            if (s_osdUntil && (int32_t)(now - s_osdUntil) > 0) { s_osdUntil = 0; clearOsd(); }
            if (s_osd) if (uint8_t m = pad::takeMessage()) padSay(m);   // (once there is someone to tell)
            if (s_restartAt && (int32_t)(now - s_restartAt) > 0) ESP.restart();
            if (s_topSay && s_osd) { topSay(s_topSay); s_topSay = 0; }
            if (top::there() && (!s_batteryAt || now - s_batteryAt >= 20000)) {   // (asked from here, between two looks at the keys)
                s_batteryAt = now | 1;
                s_battery = (int8_t)batteryPercent();
            }
            // the sensor: while a game runs, or while tilt is being set up (not otherwise: it would only cost)
            if (s_tilt != T_OFF && (s_tiltActive || s_tilt != T_ON) && now - s_tiltAt >= 10) { s_tiltAt = now; tiltLook(now); }
        }
        Hook h = s_hook;
        if (h) h();
        else vTaskDelay(pdMS_TO_TICKS(3));
    }
}

void begin()
{
    auto m5cfg = M5.config();
    M5Cardputer.begin(m5cfg, true);              // true = the keyboard
    s_display = xSemaphoreCreateMutex();
    s_keys = xQueueCreate(16, sizeof(Key));

    s_prefs.begin("pico8", false);
    s_volume = s_prefs.getUChar("vol", 128);
    s_bright = s_prefs.getUChar("bright", 160);
    s_fps = s_prefs.getBool("fps", false);
    s_hasImu = M5.Imu.isEnabled();
    s_right[0] = s_prefs.getFloat("tiltX", 0);
    s_right[1] = s_prefs.getFloat("tiltY", 0);
    s_right[2] = s_prefs.getFloat("tiltZ", 0);
    s_upSign = unit(s_right) ? s_prefs.getChar("tiltU", 0) : 0;
    s_tiltWanted = s_hasImu && s_prefs.getBool("tilt", false);

    auto &d = M5Cardputer.Display;                // the library's own rotation is the right one
    d.setBrightness(s_bright);
    d.fillScreen(0x0000);

    // Sound: the speaker's own task on core 0 too (the rest as the board set it up),
    // above the io task (3): the io task sends pictures without pausing, and a
    // speaker task below it ran dry while it did (1.3: crackles and gaps).
    M5Cardputer.Speaker.end();
    auto sc = M5Cardputer.Speaker.config();
    sc.task_pinned_core = 0;
    sc.task_priority = 4;
    sc.dma_buf_count = 6;                         // 32 ms at 48 kHz (1.3: 4, 21 ms)
    M5Cardputer.Speaker.config(sc);
    M5Cardputer.Speaker.begin();
    M5Cardputer.Speaker.setVolume(s_volume);

    // SD card (its own SPI bus: SCK 40, MISO 39, MOSI 14, CS 12)
    s_sdSpi.begin(40, 39, 14, 12);
    // 3 files open at once at most (each one costs a 4 KB buffer for as long as the card is mounted)
    s_sd = SD.begin(12, s_sdSpi, 25000000, "/sd", 3);
    if (s_sd) {                                   // our folders (the core keeps the running cart's code in .cache)
        SD.mkdir("/pico8");
        SD.mkdir("/pico8/carts");
        SD.mkdir("/pico8/.cache");
    }

    // a second screen on the Grove port, if one answers: before what is free is measured, too
    {
        int port = (int)M5.Ex_I2C.getPort(), sda = M5.Ex_I2C.getSDA(), scl = M5.Ex_I2C.getSCL();
        if (sda < 0 || scl < 0) {                 // (not said: the Grove port's pins on every Cardputer)
            sda = 2;
            scl = 1;
            port = (int)M5.In_I2C.getPort() == 0 ? 1 : 0;
        }
        top::begin(port, sda, scl);
    }
    if (top::kind() > top::OFF && !top::there()) s_topSay = top::SAY_NOT_FOUND;   // it was named, and is not there
    pad::begin();                                 // Bluetooth, if it is wanted: before what is free is measured
    xTaskCreatePinnedToCore(ioTask, "io", 6144, nullptr, 3, nullptr, 0);
    s_bootFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

uint32_t bootFree() { return s_bootFree; }

bool sdReady() { return s_sd; }
void lockDisplay() { xSemaphoreTake(s_display, portMAX_DELAY); }
void unlockDisplay() { xSemaphoreGive(s_display); }

bool nextKey(Key &k, uint32_t waitMs)
{
    return xQueueReceive(s_keys, &k, pdMS_TO_TICKS(waitMs)) == pdTRUE;
}

void flushKeys() { xQueueReset(s_keys); }
uint16_t buttons(int player) { return player == 0 ? s_buttons[0] : player == 1 ? s_buttons[1] : 0; }
void setHook(Hook h) { s_hook = h; }
void setOsd(OsdFn f) { s_osd = f; }

bool hasTilt() { return s_hasImu; }
bool padOn() { return pad::built() && pad::wanted(); }
int batteryRecent() { return s_battery; }
bool tiltOn() { return s_tiltWanted; }

void setTiltActive(bool inGame)
{
    s_tiltActive = inGame;
    if (inGame && s_tiltWanted && (s_tilt == T_ON || s_tilt == T_OFF)) startLevel(false);   // level: as it is held now
}

uint8_t volume() { return s_volume; }
bool showFps() { return s_fps; }

int batteryPercent()
{
    int p = M5Cardputer.Power.getBatteryLevel();
    return p >= 0 && p <= 100 ? p : -1;
}

}  // namespace board
