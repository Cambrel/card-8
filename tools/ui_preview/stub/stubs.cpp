// stubs.cpp — the stand-ins' insides, the board (keys from a script) and the
// pictures written out at each ui::show().
#include <sys/stat.h>
#include <vector>

#include "Arduino.h"
#include "Board.h"
#include "CodeFlash.h"
#include "Emu.h"
#include "HTTPClient.h"
#include "M5Cardputer.h"
#include "SD.h"
#include "WiFi.h"

namespace fonts { F Font0; }
Cardputer_t M5Cardputer;
SD_t SD;
WiFi_t WiFi;

// Time only passes when something waits (delay, a key not coming) or a frame is
// shown: an animation runs here at exactly the frame rate below, whatever the PC's speed.
static uint32_t s_now = 1000;
uint32_t g_frameMs = 16;                          // (a frame painted and sent: about 14 ms on the device)
uint32_t millis() { return s_now; }
uint32_t micros() { return s_now * 1000; }
static void (*s_hook)();                          // what core 0 would be doing meanwhile
void delay(uint32_t ms)
{
    static uint32_t since;
    while (ms) {
        uint32_t step = ms < g_frameMs ? ms : g_frameMs;
        s_now += step;
        ms -= step;
        since += step;
        if (since >= g_frameMs) {
            since -= g_frameMs;
            if (s_hook) s_hook();
        }
    }
}

// ---- pictures --------------------------------------------------------------------
int g_shot;
static int &s_shot = g_shot;
const char *g_outDir = "/tmp/uiprev";
void M5Canvas::drawString(const char *s, int x, int y)
{
    for (int i = 0; s[i]; i++)                       // Font0: 6x8 a character; drawn as blocks
        for (int yy = 1; yy < 7; yy++)
            for (int xx = 0; xx < 5; xx++)
                if (s[i] != ' ' && (xx + yy) % 2 == 0) {
                    int X = x + i * 6 + xx, Y = y + yy;
                    if (X >= 0 && X < W && Y >= 0 && Y < H) px[Y * W + X] = ink;
                }
}
void Display_t::drawString(const char *s, int x, int y)
{
    for (int i = 0; s[i]; i++)
        for (int yy = 0; yy < 7; yy++)
            for (int xx = 0; xx < 5; xx++)
                if (s[i] != ' ' && (xx + yy) % 2 == 0) fillRect(x + i * 6 + xx, y + yy, 1, 1, ink);
}

void snapDisplay()
{
    static FILE *times;                           // when each picture was taken (for animations at their real pace)
    if (!times) {
        char tp[256];
        snprintf(tp, sizeof tp, "%s/times.txt", g_outDir);
        times = fopen(tp, "w");
    }
    if (times) { fprintf(times, "%d %u\n", s_shot, s_now); fflush(times); }
    char path[256];
    snprintf(path, sizeof path, "%s/s%03d.ppm", g_outDir, s_shot++);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6 240 135 255\n");
    for (int i = 0; i < 240 * 135; i++) {
        uint16_t c = M5Cardputer.Display.fb[i];
        uint8_t b[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
        fwrite(b, 1, 3, f);
    }
    fclose(f);
}

// A whole screen painted lately: something big is moving (the script's keys wait for it).
static uint32_t s_fullAt;
void uiPreviewFrameBegin(int y0, int y1) { if (y0 == 0 && y1 == 135) s_fullAt = s_now; }

// every frame Ui.cpp puts on the display: a picture, and a frame's worth of time
void uiPreviewFrame()
{
    if (g_shot > 20000) { fprintf(stderr, "preview: more than 20000 frames: stopped\n"); exit(1); }
    snapDisplay();
    s_now += g_frameMs;
}

void M5Canvas::pushSprite(int, int)               // onto the display, as on the device, then a picture
{
    for (int i = 0; i < W * H && i < 240 * 135; i++) {
        uint32_t c = pal[px[i]];
        M5Cardputer.Display.fb[i] = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
    }
    snapDisplay();
}

// ---- the SD card: a folder ----------------------------------------------------------
static std::string root() { const char *r = getenv("UI_SD_ROOT"); return r ? r : "/tmp/uisd"; }
File SD_t::open(const String &p, const char *mode)
{
    File f;
    f.path = root() + p.s;
    f.nm = p.s.substr(p.s.rfind('/') + 1);
    struct stat st;
    if (!strcmp(mode, "r") && stat(f.path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        f.dir = f.ok = true;
        DIR *d = opendir(f.path.c_str());
        for (dirent *e; (e = readdir(d));) if (e->d_name[0] != '.' || strlen(e->d_name) > 2) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) f.entries.push_back(e->d_name);
        closedir(d);
        std::sort(f.entries.begin(), f.entries.end());
        return f;
    }
    f.f = fopen(f.path.c_str(), !strcmp(mode, "r") ? "rb" : !strcmp(mode, "a") ? "ab" : "wb");
    f.ok = f.f != nullptr;
    return f;
}
File File::openNextFile() { if (next >= entries.size()) return File(); return SD.open(String((path.substr(root().size()) + "/" + entries[next++]))); }
int File::available() { if (!f) return 0; int c = fgetc(f); if (c == EOF) return 0; ungetc(c, f); return 1; }
String File::readStringUntil(char c) { std::string s; int ch; while ((ch = fgetc(f)) != EOF && ch != c) s += (char)ch; return String(s); }
void File::println(const String &s) { if (f) fprintf(f, "%s\n", s.c_str()); }
void File::print(const String &s) { if (f) fputs(s.c_str(), f); }
void File::print(char c) { if (f) fputc(c, f); }
void File::close() { if (f) fclose(f); f = nullptr; }
bool SD_t::mkdir(const String &p) { return ::mkdir((root() + p.s).c_str(), 0777) == 0; }
bool SD_t::exists(const String &p) { struct stat st; return stat((root() + p.s).c_str(), &st) == 0; }
bool SD_t::remove(const String &p) { return ::remove((root() + p.s).c_str()) == 0; }
bool SD_t::rename(const String &a, const String &b) { return ::rename((root() + a.s).c_str(), (root() + b.s).c_str()) == 0; }

// ---- Wi-Fi and the BBS ---------------------------------------------------------------
static bool s_wifiOk;
void WiFi_t::begin(const char *ssid, const char *pass) { s_wifiOk = !strcmp(ssid, "home") && pass && !strcmp(pass, "pico8pico8"); }
int WiFi_t::status() { return s_wifiOk ? WL_CONNECTED : WL_DISCONNECTED; }
int g_failMore;                                     // pages after the first don't come this many times (the BBS is away)
int HTTPClient::GET()
{
    if (g_failMore > 0 && u.find("start_index=0&") == std::string::npos && u.find("get_cart") == std::string::npos) { g_failMore--; return 503; }
    const char *dir = getenv("UI_BBS_DIR");
    std::string d = dir ? dir : "/tmp/bbs";
    if (u.find("get_cart.php") != std::string::npos) file = d + "/dl_celeste.p8.png";
    else if (u.find("orderby=featured") != std::string::npos) file = d + "/q.png";
    else if (u.find("search=") != std::string::npos) file = d + "/q.png";
    else file = d + "/list.png";
    return 200;
}
int HTTPClient::writeToStream(File *f)
{
    FILE *in = fopen(file.c_str(), "rb");
    if (!in) return -1;
    char buf[4096]; size_t n, total = 0;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) { fwrite(buf, 1, n, f->f); total += n; }
    fclose(in);
    return (int)total;
}

// ---- the board: keys from a script -------------------------------------------------
std::vector<board::Key> g_script;   // ch 0 = wait (nextKey times out)
static size_t s_at;
void script_restart() { s_at = 0; }
namespace board {
void begin() {}
bool sdReady() { return true; }
void lockDisplay() {}
void unlockDisplay() {}
// The script's keys arrive when the screen is waiting for one (waitMs > 1), so
// every animation is seen to its end; a key marked opt arrives at once, in the
// middle of whatever moves (someone pressing fast). A wait() lets time pass.
static OsdFn s_osdFn;
static int s_vol = 128, s_bright = 160;
void setOsd(OsdFn f) { s_osdFn = f; }
bool nextKey(Key &k, uint32_t waitMs)
{
    if (s_at >= g_script.size()) throw 1;           // the script is over: the scene ends
    Key next = g_script[s_at];
    if (next.fn && next.ch == 't') {                // Fn T: tilt, as the board would tell it (asks right, then up, then on)
        static int step;
        s_at++;
        static const int says[] = {TILT_SAY_RIGHT, TILT_SAY_UP, TILT_ON, TILT_OFF};
        if (s_osdFn) s_osdFn(OSD_TILT, says[step++ % 4]);
        return false;
    }
    if (next.fn && next.ch == 's') {                // Fn S: what there is to say about a second screen, likewise
        static int step;
        s_at++;
        const int n = step++ % 14;
        if (s_osdFn) s_osdFn(OSD_TOP, n < 10 ? n : 100 + n - 10);
        return false;
    }
    if (next.fn && next.ch == 'b') {                // Fn B: what a Bluetooth pad says, one after the other
        static int step;
        s_at++;
        if (s_osdFn) s_osdFn(OSD_PAD, 1 + step++ % 11);
        return false;
    }
    if (next.fn) {                                  // Fn with an arrow: the board keeps it (volume, brightness)
        s_at++;
        if (isUp(next) || isDown(next)) {
            s_vol += isUp(next) ? 32 : -32;
            s_vol = s_vol < 0 ? 0 : s_vol > 255 ? 255 : s_vol;
            if (s_osdFn) s_osdFn(OSD_VOLUME, s_vol);
        } else {
            s_bright += isRight(next) ? 32 : -32;
            s_bright = s_bright < 16 ? 16 : s_bright > 255 ? 255 : s_bright;
            if (s_osdFn) s_osdFn(OSD_BRIGHTNESS, s_bright);
        }
        return false;
    }
    bool isWait = !next.ch && !next.x && !next.y;
    const bool moving = s_now - s_fullAt < 40;        // a whole screen was painted a moment ago
    if (moving && !next.opt) {                        // ...the script waits until it is still
        s_now += waitMs ? waitMs : 1;
        return false;
    }
    if (isWait) {                                     // a wait is 40 ms of the screen waiting, however it waits
        static uint32_t waited;
        uint32_t ms = waitMs ? waitMs : 1;
        s_now += ms;
        waited += ms;
        if (waited >= 40) { waited = 0; s_at++; }
        return false;
    }
    if (!waitMs) return false;                        // (only looking: a key comes to a screen that waits)
    s_at++;
    k = next;
    k.opt = false;
    return true;
}
void flushKeys() {}
uint16_t buttons(int) { return 0; }
void setHook(Hook h)                              // what core 0 draws while core 1 waits: a frame now, more in delay()
{
    s_hook = h;
    if (!h) return;
    s_now += 40;
    h();
}
bool hasTilt() { return true; }
bool tiltOn() { return getenv("UI_TILT_ON") != nullptr; }
void setTiltActive(bool) {}
uint8_t volume() { return 128; }
}  // namespace board
void previewOsd(int what, int value) { if (board::s_osdFn) board::s_osdFn(what, value); }

// A second screen: what it would be sent each time a cart is named, in every
// size there is (topNN-SIZE.pgm beside the frames; tops.txt says which is which).
#include "Top.h"
#include "brand_data.h"
#include "Config.h"
extern "C" {
#include "top_draw.h"
}
namespace top {
void show(const char *title, const uint8_t *label, bool inGame)
{
    static int n;
    static const char *const SIZE[TOP_LAYOUTS] = {"128x64", "128x32", "72x40", "240x135"};
    static uint8_t bits[TOP_MAX_BYTES];
    top_state_t s;
    memset(&s, 0, sizeof s);
    top_title(s.title, title);
    const int tint = label ? top_art(label, 128, s.art) : top_art(BRAND_EMBLEM, BRAND_EMBLEM_W, s.art);
    s.has_art = true;
    s.in_game = inGame;
    s.minutes = inGame ? 7 : 0;
    s.battery = 87;
    s.volume = 128;
    strcpy(s.version, CARD8_VERSION);
    char path[300];
    snprintf(path, sizeof path, "%s/tops.txt", g_outDir);
    FILE *list = fopen(path, n ? "a" : "w");
    if (list) { fprintf(list, "%d %s %s tint %d (%s)\n", n, inGame ? "game" : "list", label ? "label" : "emblem", tint, s.title); fclose(list); }
    for (int l = 0; l < TOP_LAYOUTS; l++) {
        top_draw(&s, l, bits);
        snprintf(path, sizeof path, "%s/top%02d-%s.pgm", g_outDir, n, SIZE[l]);
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        fprintf(f, "P5\n%d %d\n255\n", top_width(l), top_height(l));
        for (int y = 0; y < top_height(l); y++)
            for (int x = 0; x < top_width(l); x++)
                fputc(bits[y * top_stride(l) + (x >> 3)] & (0x80 >> (x & 7)) ? 255 : 0, f);
        fclose(f);
    }
    n++;
}
}  // namespace top
namespace board {
bool showFps() { return false; }
int batteryPercent() { return 87; }
uint32_t bootFree() { return 300 * 1024; }
}  // namespace board
namespace emu {
uint32_t freeBytes() { return 216 * 1024; }
uint32_t largestBlock() { return 190 * 1024; }
}  // namespace emu
namespace codeflash {
State prepare() { return State::Ready; }
State state() { return State::Ready; }
const char *partitionLabel() { return "p8code"; }
void end() {}
}  // namespace codeflash

// The core (linked for the labels) since 1.2 also wants these from its platform: code
// stays in RAM here, and the cache paths are never used by the screens.
extern "C" {
void port_code_reset(void) {}
const void *port_code_put(const void *, size_t) { return nullptr; }
int port_code_owns(const void *) { return 0; }
int port_code_strip(void) { return 0; }
void p8_trace(const char *) {}
const char *p8host_code_path(void) { return "/tmp/ui_preview_code.lua"; }
const char *p8host_rom_path(void) { return "/tmp/ui_preview_rom.bin"; }
}
