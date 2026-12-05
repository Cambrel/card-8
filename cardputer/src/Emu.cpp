// Emu.cpp — see Emu.h. Also the Cardputer's side of the core's p8_port.h.
#include "Emu.h"

#include <M5Cardputer.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include "Board.h"
#include "Brand.h"
#include "CodeFlash.h"
#include "Compat.h"
#include "Config.h"

extern "C" {
#include "p8_emu.h"
#include "p8_lheap.h"
#include "p8_lua.h"
#include "p8_port.h"
void render_sounds(int16_t *buffer, int total_samples);
}

namespace {

constexpr int ROWS_PER_CHUNK = 8;                 // rows converted and sent at a time
constexpr uint32_t CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

// What a session holds
p8_frame_t *s_frame;
uint16_t *s_lines[2];                             // RGB565 rows on their way to the display
int16_t *s_sound[3];
int s_soundNext;
SemaphoreHandle_t s_frameFree, s_frameReady, s_ioBusy;
volatile bool s_active, s_coreReady;

// Lua's pool: the regions taken from the heap
void *s_regions[4];
int s_regionCount;
bool s_poolTried;
uint32_t s_freeAtStart;                           // for the out-of-memory message

// Frame rate and how busy the cart keeps core 1
uint32_t s_frames, s_lastFrames;
uint64_t s_sleepUs, s_waitUs, s_statStart;
int s_fps = -1, s_cpu = -1;
bool s_fpsShown;

uint16_t s_rgb[32];                               // PICO-8's colours, bytes in the display's order

const uint32_t PICO_RGB[32] = {
    0x000000, 0x1d2b53, 0x7e2553, 0x008751, 0xab5236, 0x5f574f, 0xc2c3c7, 0xfff1e8,
    0xff004d, 0xffa300, 0xffec27, 0x00e436, 0x29adff, 0x83769c, 0xff77a8, 0xffccaa,
    0x291814, 0x111d35, 0x422136, 0x125359, 0x742f29, 0x49333b, 0xa28879, 0xf3ef7d,
    0xbe1250, 0xff6c24, 0xa8e72e, 0x00b543, 0x065ab5, 0x754665, 0xff6e59, 0xff9d81};

void makeColours()
{
    for (int i = 0; i < 32; i++) {
        uint32_t c = PICO_RGB[i];
        uint16_t v = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
        s_rgb[i] = (uint16_t)((v >> 8) | (v << 8));
    }
}

// ---- Lua's pool ----------------------------------------------------------------

// Everything free when the core asks Lua for its first bytes, less a reserve.
// The core's own buffers are already taken by then (p8_init allocates them first).
bool makePool()
{
    s_poolTried = true;
    const size_t reserve = cfg::RESERVE + (board::padOn() ? cfg::PAD_RESERVE : 0);
    for (int i = 0; i < 4; i++) {
        size_t freeNow = heap_caps_get_free_size(CAPS);
        size_t largest = heap_caps_get_largest_free_block(CAPS);
        if (freeNow <= reserve + 16384 || largest < 16384) break;
        size_t take = largest - 64;
        if (freeNow - take < reserve) take = freeNow - reserve;
        if (take < 16384) break;
        void *mem = heap_caps_malloc(take, CAPS);
        if (!mem) break;
        int r = s_regionCount == 0 ? p8_lheap_init(mem, take) : p8_lheap_add(mem, take);
        if (r != 0) { heap_caps_free(mem); break; }
        s_regions[s_regionCount++] = mem;
    }
    return s_regionCount > 0;
}

String memoryReport()
{
    const char *flash = codeflash::state() == codeflash::State::Ready ? "in flash"
                        : codeflash::state() == codeflash::State::Declined ? "in RAM (flash declined)"
                        : codeflash::state() == codeflash::State::Failed ? "in RAM (flash failed)"
                                                                         : "in RAM (no flash space)";
    char t[220];
    snprintf(t, sizeof t, "Lua had %uK and needed more. Free before the cart: %uK (the emulator takes about 100K of that). Code %s.",
             (unsigned)(p8_lheap_size() / 1024), (unsigned)(s_freeAtStart / 1024), flash);
    return t;
}

void dropPool()
{
    p8_lheap_forget();
    for (int i = 0; i < s_regionCount; i++) heap_caps_free(s_regions[i]);
    s_regionCount = 0;
    s_poolTried = false;
}

// ---- core 0: the picture and the sound ---------------------------------------------

void pumpSound();

void sendFrame()
{
    const p8_frame_t *f = s_frame;
    uint32_t lut[256];
    if (f->packed) {                              // two pixels per screen byte
        uint16_t pal[16];
        for (int i = 0; i < 16; i++) pal[i] = s_rgb[f->pal[i] & 31];
        for (int b = 0; b < 256; b++) lut[b] = (uint32_t)pal[b & 15] | ((uint32_t)pal[b >> 4] << 16);
    }
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.startWrite();
    int which = 0;
    for (int y = 0; y < 128;) {
        if (!(f->dirty[y >> 3] & (1 << (y & 7)))) { y++; continue; }
        int y1 = y;
        while (y1 < 128 && (f->dirty[y1 >> 3] & (1 << (y1 & 7)))) y1++;
        d.setAddrWindow(cfg::SCREEN_X, cfg::SCREEN_Y + y, 128, y1 - y);
        for (int r = y; r < y1; r += ROWS_PER_CHUNK) {
            int n = y1 - r < ROWS_PER_CHUNK ? y1 - r : ROWS_PER_CHUNK;
            uint16_t *out = s_lines[which];
            if (f->packed) {
                const uint8_t *src = f->px + r * 64;
                uint32_t *o32 = (uint32_t *)out;
                for (int i = 0; i < n * 64; i++) o32[i] = lut[src[i]];
            } else {                              // nibble, plus 16 where the row's hi bit is set
                for (int k = 0; k < n; k++) {
                    const uint8_t *src = f->px + (r + k) * 64, *hi = f->hi + (r + k) * 16;
                    uint16_t *o = out + k * 128;
                    for (int x = 0; x < 128; x++) {
                        uint8_t b = src[x >> 1];
                        uint8_t c = (uint8_t)(((x & 1) ? b >> 4 : b & 15) | (((hi[x >> 3] >> (x & 7)) & 1) << 4));
                        o[x] = s_rgb[c];
                    }
                }
            }
            d.writePixelsDMA(out, n * 128, false);
            which ^= 1;
            if (s_coreReady) pumpSound();         // (sound never waits for a whole picture)
        }
        y = y1;
    }
    d.endWrite();
    board::unlockDisplay();
}

void pumpSound()
{
    while (M5Cardputer.Speaker.isPlaying(0) < 2) {
        int16_t *b = s_sound[s_soundNext];
        s_soundNext = (s_soundNext + 1) % 3;
        render_sounds(b, cfg::AUDIO_BLOCK);
        if (!M5Cardputer.Speaker.playRaw(b, cfg::AUDIO_BLOCK, SAMPLE_RATE, false, 1, 0, false)) break;
    }
}

void drawFps()
{
    bool want = board::showFps();
    if (!want && !s_fpsShown) return;
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.fillRect(0, 122, 54, 12, 0x0000);
    if (want && s_fps >= 0) {
        d.setFont(&fonts::Font0);
        d.setTextDatum(top_left);
        d.setTextColor(s_cpu > 90 ? 0xF800 : 0x8410, 0x0000);
        char t[24];
        snprintf(t, sizeof t, "%dfps %d%%", s_fps, s_cpu);
        d.drawString(t, 2, 124);
    }
    board::unlockDisplay();
    s_fpsShown = want;
}

// Until a cart's first frame: a bar under the game following how far its start
// has got (the core's p8_start_progress), "loading" in the margin. Core 0 has
// nothing else to do then; from the first frame on it is never drawn again.
bool s_gotFrame;
float s_loadShown;
uint32_t s_loadDrawn;

void drawLoading()
{
    uint32_t now = millis();
    if (now - s_loadDrawn < 16) return;           // 60 a second
    s_loadDrawn = now;
    float target = p8_start_progress * 0.001f;
    if (target > 0.97f) target = 0.97f;           // the rest is the cart's own _init()
    if (target > s_loadShown) s_loadShown += (target - s_loadShown) * 0.2f + 0.001f;
    if (s_loadShown > target) s_loadShown = target;
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    brand::drawBar(56, 132, 128, 2, s_loadShown, now);
    if (!brand::chromeShown) {                    // (the launch screen says it in its own type)
        static const uint16_t pulse[] = {0x52AA, 0x7BCF, 0xA534, 0xC618, 0xA534, 0x7BCF};
        d.setFont(&fonts::Font0);
        d.setTextDatum(top_left);
        d.setTextColor(pulse[(now / 120) % 6], 0x0000);
        d.drawString("loading", 4, 116);
    }
    board::unlockDisplay();
}

void clearLoading()
{
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.fillRect(56, 131, 128, 4, 0x0000);
    d.fillRect(0, 114, 56, 12, 0x0000);
    board::unlockDisplay();
}

void ioHook()
{
    xSemaphoreTake(s_ioBusy, portMAX_DELAY);
    if (s_active) {
        if (xSemaphoreTake(s_frameReady, pdMS_TO_TICKS(2)) == pdTRUE) {
            if (!s_gotFrame) {                    // the cart's first frame: the loading screen goes
                s_gotFrame = true;
                clearLoading();
            }
            sendFrame();
            xSemaphoreGive(s_frameFree);
        } else if (!s_gotFrame) {
            drawLoading();
        }
        if (s_coreReady) pumpSound();
        static uint32_t lastFps;
        uint32_t now = millis();
        if (now - lastFps >= 500) { lastFps = now; drawFps(); }
    }
    xSemaphoreGive(s_ioBusy);
}

// The margins either side of the PICO-8 screen: which keys do what. Normally
// the launch screen has drawn them already, with the cart's label in the
// middle (brand::launch); this is for when nothing has.
void drawMargins(const char *name)
{
    if (brand::chromeShown) return;
    auto &d = M5Cardputer.Display;
    board::lockDisplay();
    d.fillScreen(0x0000);
    d.setFont(&fonts::Font0);
    d.setTextDatum(top_left);
    const uint16_t dim = 0x52AA, lit = 0xC618;
    d.setTextColor(lit, 0x0000);
    d.drawString("move", 4, 6);
    d.setTextColor(dim, 0x0000);
    d.drawString("; up", 4, 18);
    d.drawString(". down", 4, 28);
    d.drawString(", left", 4, 38);
    d.drawString("/ right", 4, 48);
    d.setTextColor(lit, 0x0000);
    d.drawString("buttons", 188, 6);
    d.setTextColor(dim, 0x0000);
    d.drawString("O: Z C N", 188, 18);
    d.drawString("X: X V M", 188, 28);
    d.drawString("ent menu", 188, 44);
    d.drawString("esc quit", 188, 54);
    d.drawString("fn ; . vol", 186, 70);
    String n = name;
    int slash = n.lastIndexOf('/');
    if (slash >= 0) n = n.substring(slash + 1);
    n.replace(".p8.png", "");
    n.replace(".p8", "");
    d.setTextColor(lit, 0x0000);
    if (n.length() > 9) n = n.substring(0, 8) + "~";
    d.drawString(n, 2, 100);
    board::unlockDisplay();
    brand::emblemToDisplay(56 + 32, 3 + 28, 2);   // no label: the logo
}

String errorText()
{
    const char *type = "error", *file = nullptr;
    int line = 0;
    char msg[160] = {0};
    lua_get_error(&type, msg, sizeof msg, &file, &line);
    String s = type;
    if (line > 0) s += " line " + String(line);
    s += ": ";
    s += msg;
    return s;
}

bool looksLikeMemory(const String &s)
{
    return s.indexOf("memory") >= 0;
}

extern "C" const char *p8_lean_error;

}  // namespace

// ---- p8_port.h -----------------------------------------------------------------------

extern "C" {

const char *femto8_version = CARD8_VERSION " (femto8 core)";   // shown by the pause menu's "show version"

uint64_t port_micros(void) { return (uint64_t)esp_timer_get_time(); }

void port_sleep_ms(unsigned ms)
{
    s_sleepUs += (uint64_t)ms * 1000;
    vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1));
}

p8_frame_t *port_frame(void)
{
    uint64_t t = esp_timer_get_time();
    xSemaphoreTake(s_frameFree, portMAX_DELAY);
    s_waitUs += esp_timer_get_time() - t;
    return s_frame;
}

void port_present(bool changed)
{
    xSemaphoreGive(changed ? s_frameReady : s_frameFree);
    s_frames++;
    uint64_t now = esp_timer_get_time();
    uint64_t span = now - s_statStart;
    if (span >= 1000000) {
        s_fps = (int)((s_frames - s_lastFrames) * 1000000ull / span);
        uint64_t idle = s_sleepUs + s_waitUs;
        s_cpu = idle >= span ? 0 : (int)((span - idle) * 100 / span);
        s_lastFrames = s_frames;
        s_sleepUs = s_waitUs = 0;
        s_statStart = now;
    }
}

uint16_t port_buttons(int player) { return board::buttons(player); }

int port_key(unsigned *scancode, unsigned *mod)
{
    board::Key k;
    if (!board::nextKey(k, 0)) return 0;
    if (scancode) *scancode = 0;
    if (mod) *mod = k.shift ? 1u : 0u;
    char c = k.ch;
    if (c == board::K_ENTER) return '\r';
    return (unsigned char)c ? (unsigned char)c : ' ';
}

bool port_wants_quit(void) { return (board::buttons(0) & 256) != 0; }   // esc held

void *port_lua_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    if (!s_poolTried) makePool();
    if (s_regionCount == 0) {                     // no pool: the heap itself, as a last resort
        if (nsize == 0) { free(ptr); return nullptr; }
        return realloc(ptr, nsize);
    }
    return p8_lheap_alloc(ud, ptr, osize, nsize);
}

void *port_tmp_alloc(size_t n)
{
    void *p = p8_lheap_ready() ? p8_lheap_malloc(n) : nullptr;
    return p ? p : malloc(n);
}

void *port_tmp_realloc(void *p, size_t n)
{
    if (!p) return port_tmp_alloc(n);
    if (p8_lheap_owns(p)) return p8_lheap_realloc(p, n);
    return realloc(p, n);
}

void port_tmp_free(void *p)
{
    if (!p) return;
    if (p8_lheap_owns(p)) p8_lheap_free(p);
    else free(p);
}

}  // extern "C"

// ---- a session ---------------------------------------------------------------------

namespace emu {

uint32_t freeBytes() { return heap_caps_get_free_size(CAPS); }
uint32_t largestBlock() { return heap_caps_get_largest_free_block(CAPS); }

static void freeSession()
{
    heap_caps_free(s_frame); s_frame = nullptr;
    for (auto &l : s_lines) { heap_caps_free(l); l = nullptr; }
    for (auto &b : s_sound) { heap_caps_free(b); b = nullptr; }
}

Result play(const char *path, String &why)
{
    codeflash::prepare();                         // may ask first; before anything is allocated
    s_freeAtStart = heap_caps_get_free_size(CAPS);
    makeColours();
    if (!s_frameFree) {
        s_frameFree = xSemaphoreCreateBinary();
        s_frameReady = xSemaphoreCreateBinary();
        s_ioBusy = xSemaphoreCreateMutex();
    }
    s_frame = (p8_frame_t *)heap_caps_calloc(1, sizeof(p8_frame_t), CAPS);
    for (auto &l : s_lines) l = (uint16_t *)heap_caps_malloc(128 * ROWS_PER_CHUNK * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    for (auto &b : s_sound) b = (int16_t *)heap_caps_calloc(cfg::AUDIO_BLOCK, 2, CAPS);
    if (!s_frame || !s_lines[0] || !s_lines[1] || !s_sound[0] || !s_sound[1] || !s_sound[2]) {
        freeSession();
        codeflash::end();
        why = "not enough memory to start";
        return Result::NoRoom;
    }
    memset(s_frame->dirty, 0xff, sizeof s_frame->dirty);
    xSemaphoreTake(s_frameReady, 0);
    xSemaphoreTake(s_frameFree, 0);
    xSemaphoreGive(s_frameFree);
    s_frames = s_lastFrames = 0;
    s_sleepUs = s_waitUs = 0;
    s_statStart = esp_timer_get_time();
    s_fps = s_cpu = -1;
    s_fpsShown = true;
    M5Cardputer.Speaker.setChannelVolume(0, 255);

    s_gotFrame = false;
    s_loadShown = 0.0f;
    s_loadDrawn = 0;
    p8_start_progress = 0;
    drawMargins(path);
    board::flushKeys();
    s_active = true;
    board::setTiltActive(true);                   // (how it is held now is level)
    board::setHook(ioHook);

    Result res = Result::Left;
    String full = String(cfg::MOUNT) + path;
    // PICO-8's upper 32 KB of RAM goes to Lua unless this cart is known to use it;
    // a cart that reaches for it while it is lent starts again, once, with it.
    bool lend = !compat::usesUpper(path);
    for (;;) {
        p8_upper_allow(lend);
        res = Result::Left;
        why = "";
        if (p8_init() != 0) {
            why = "not enough memory to start";
            res = Result::NoRoom;
        } else {
            s_coreReady = true;
            if (p8_load(full.c_str(), nullptr, nullptr, nullptr) != 0) {
                why = p8_lean_error;
                res = looksLikeMemory(why) ? Result::NoMemory : Result::BadCart;
            } else {
                int ret = p8_run();
                if (ret == -1) {                      // its code could not be read again from the card
                    why = String("could not read the cart's code: ") + p8_lean_error;
                    res = looksLikeMemory(why) ? Result::NoMemory : Result::BadCart;
                } else if (ret != 0) {
                    why = errorText();
                    res = ret == 4 /* LUA_ERRMEM */ || looksLikeMemory(why) ? Result::NoMemory : Result::Error;
                }
            }
        }
        if (!lend || !p8_upper_wanted()) break;
        compat::rememberUpper(path);              // from now on it starts with its RAM
        lend = false;
        s_coreReady = false;                      // core 0 leaves the core alone...
        xSemaphoreTake(s_ioBusy, portMAX_DELAY);  // ...once it is done with this round
        xSemaphoreGive(s_ioBusy);
        p8_shutdown();
        codeflash::end();
        dropPool();
        codeflash::prepare();                     // (asks nothing now: the answer is kept)
    }

    if (res == Result::NoMemory) why += " " + memoryReport();
    if (res == Result::NoRoom) why += " (free before the cart: " + String((unsigned)(s_freeAtStart / 1024)) + "k)";

    // Stop core 0 using any of it, then give everything back.
    s_active = false;
    board::setHook(nullptr);
    board::setTiltActive(false);
    s_coreReady = false;
    xSemaphoreTake(s_ioBusy, portMAX_DELAY);       // core 0 finished whatever it was doing
    xSemaphoreGive(s_ioBusy);
    M5Cardputer.Speaker.stop();
    p8_shutdown();
    codeflash::end();                             // after every function in flash is gone
    dropPool();
    freeSession();
    board::flushKeys();
    return res;
}

}  // namespace emu
