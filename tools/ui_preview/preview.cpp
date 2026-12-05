// preview.cpp — the Cardputer's menus on a PC: each scene runs the real menu
// code against a scripted keyboard, and every frame it puts on the display is
// written out as a picture (animations frame by frame, 33 ms apart).
//   make && ./preview   (pictures in /tmp/uiprev; scenes.txt says which are whose; see shots.py)
#include <vector>

#include "Arduino.h"
#include "Board.h"
#include "Brand.h"
#include "Menu.h"
#include "Splore.h"
#include "Ui.h"
#include <M5Cardputer.h>
#include <Preferences.h>
#include <SD.h>

extern "C" {
#include "p8_port.h"
const char *femto8_version = "preview";
unsigned long long g_insns;
uint64_t port_micros(void) { return 0; }
void port_sleep_ms(unsigned) {}
p8_frame_t *port_frame(void) { static p8_frame_t f; return &f; }
void port_present(bool) {}
uint16_t port_buttons(int) { return 0; }
int port_key(unsigned *, unsigned *) { return 0; }
bool port_wants_quit(void) { return true; }
void *port_lua_alloc(void *, void *p, size_t, size_t n) { if (!n) { free(p); return NULL; } return realloc(p, n); }
void *port_tmp_alloc(size_t n) { return malloc(n); }
void *port_tmp_realloc(void *p, size_t n) { return realloc(p, n); }
void port_tmp_free(void *p) { free(p); }
}

extern std::vector<board::Key> g_script;
void script_restart();
extern const char *g_outDir;
extern int g_shot;
static FILE *s_scenes;

static board::Key key(char c, int x = 0, int y = 0) { board::Key k{}; k.ch = c; k.x = (uint8_t)x; k.y = (uint8_t)y; return k; }
static board::Key wait() { return board::Key{}; }
static board::Key fast(board::Key k) { k.opt = true; return k; }      // pressed while things still move
static const board::Key UP = key(';', 11, 2), DOWN = key('.', 11, 3), LEFT = key(',', 10, 3), RIGHT = key('/', 12, 3);
static const board::Key ENTER = key(board::K_ENTER, 13, 2), ESC = key('`', 0, 0), H = key('h', 6, 2), TAB = key(board::K_TAB, 0, 1);
static void type(const char *s) { for (; *s; s++) g_script.push_back(key(*s, 5, 1)); }
static void rest(int n = 30) { for (int i = 0; i < n; i++) g_script.push_back(wait()); }   // n waits of ~40 ms
static void press(std::initializer_list<board::Key> keys) { for (auto k : keys) { g_script.push_back(k); rest(); } }
static board::Key fn(board::Key k) { k.fn = true; return k; }         // with Fn held: the board's own (volume, brightness)
void previewOsd(int what, int value);
void snapDisplay();

static const char *s_only;      // ./preview NAME: only that scene (and the boot it needs)
static void scene(const char *name, void (*fn)())
{
    if (s_only && strcmp(name, s_only) && strcmp(name, "boot")) { g_script.clear(); return; }
    int first = g_shot;
    script_restart();
    try { fn(); } catch (int) {}
    g_script.clear();
    printf("scene %-12s frames %d..%d\n", name, first, g_shot - 1);
    fprintf(s_scenes, "%s %d %d\n", name, first, g_shot - 1);
}

int main(int argc, char **argv)
{
    if (argc > 1) s_only = argv[1];
    char path[256];
    snprintf(path, sizeof path, "%s/scenes.txt", g_outDir);
    s_scenes = fopen(path, "w");
    // two carts failed here before: they are left out of the lists
    SD.mkdir("/pico8/.cache");
    SD.remove("/pico8/.cache/hidden.txt");
    File t = SD.open("/pico8/.cache/hidden.txt", FILE_APPEND);
    t.println("/pico8/carts/pentagram.p8.png\tmemory");
    t.println("/pico8/carts/picad.p8.png\terror");
    t.close();

    // starting up: the splash (its bar moved by "core 0"), then the library arriving
    g_script.clear();
    rest(20);
    scene("boot", [] {
        brand::begin();
        ui::begin();
        brand::splash();
        brand::splashProgress(0.6f);
        menu::run();
    });

    // the library: down the wheel a step at a time, a page, quickly, back up; a long name runs along
    g_script.clear();
    rest(12);
    press({DOWN, DOWN, DOWN});
    rest(140);                                    // (the long name has time to run)
    press({DOWN, DOWN});
    g_script.push_back(fast(UP)); g_script.push_back(fast(UP)); g_script.push_back(fast(UP)); g_script.push_back(fast(UP));
    rest();
    press({UP, UP});
    scene("library", [] { menu::run(); });

    // the carts left out: the list's last line, enter shows them (with why), enter hides them again
    g_script.clear();
    rest(12);
    press({RIGHT, RIGHT, ENTER, UP, UP, UP, UP, DOWN, DOWN, DOWN, DOWN, ENTER});
    scene("hidden", [] { menu::run(); });

    // a cart chosen: its label glides to where the game will be, the key hints come up
    g_script.clear();
    rest(12);
    press({UP, UP, UP, UP, UP, UP, DOWN, ENTER});
    scene("launch", [] { menu::Choice c = menu::run(); printf("  chose %s\n", c.path.c_str()); });

    // ... and back from the game: the label glides home
    g_script.clear();
    rest(40);
    scene("return", [] { menu::run(); });

    // a cart that ended badly; a question
    g_script.clear();
    g_script.push_back(wait());
    scene("problem", [] {
        menu::showProblem("Out of memory",
                          "This cart needs more memory than the Cardputer has (it has no PSRAM). It is hidden from now on: the list's last line shows such carts again.",
                          "Not enough memory. Lua had 112K and needed more. Free before the cart: 216K (the emulator takes about 100K of that). Code in flash.");
    });
    g_script.clear();
    g_script.push_back(wait());
    scene("question", [] {
        menu::confirm("Code in flash?", "Carts get much more memory when their code is kept in flash. The \"spiffs\" flash space (1024K) has another app's files in it, and they would be erased. Use it?");
    });

    // Splore from nothing: choose Wi-Fi, a password, featured; the carts left out; another tab; a search; a download
    g_script.clear();
    press({DOWN, UP, ENTER});
    type("pico8pico8");
    rest(20);
    g_script.push_back(ENTER);
    rest(12);
    // down the list into the second page (it is there already), and back up over the join
    for (int i = 0; i < 36; i++) { g_script.push_back(DOWN); rest(4); }
    rest(20);
    for (int i = 0; i < 8; i++) { g_script.push_back(UP); rest(4); }
    rest(20);
    press({RIGHT});
    press({DOWN, key('s', 3, 2)});
    type("celeste");
    rest(20);
    g_script.push_back(ENTER);
    rest(12);
    press({DOWN, UP, ENTER});
    scene("splore", [] {
        g_script.insert(g_script.begin(), wait());
        String c = splore::run();
        printf("  splore chose %s\n", c.c_str());
    });

    // back from the game started in Splore: the same tab, page and cart; the label glides home
    g_script.clear();
    rest(30);
    press({DOWN, DOWN});
    scene("splore_back", [] {
        brand::chromeShown = true;
        String c = splore::run(true);
        printf("  splore (back) chose %s\n", c.c_str());
    });

    // the BBS away for the next page: the tile says so; enter asks again (and it comes)
    g_script.clear();
    rest(10);
    for (int i = 0; i < 33; i++) { g_script.push_back(DOWN); rest(3); }
    rest(20);
    press({ENTER});
    rest(20);
    press({key('`', 0, 0)});
    scene("splore_more", [] {
        extern int g_failMore;
        g_failMore = 1;
        splore::run(false);
    });

    // the volume and the brightness: over the library (three presses, then left alone), over a question,
    // and in a game (straight on the display, under the key hints)
    g_script.clear();
    rest(12);
    g_script.push_back(fn(UP)); rest(6);
    g_script.push_back(fn(UP)); rest(6);
    g_script.push_back(fn(UP)); rest(60);
    g_script.push_back(fn(LEFT)); rest(60);
    scene("volume", [] { menu::run(); });
    g_script.clear();
    rest(4);
    g_script.push_back(fn(DOWN)); rest(50);
    scene("volume2", [] { menu::confirm("Code in flash?", "Carts get much more memory when their code is kept in flash. Use it?"); });
    scene("volume3", [] {
        ui::begin();
        brand::launch("Desert Drift", nullptr);
        ui::end();
        previewOsd(board::OSD_VOLUME, 160);
        snapDisplay();
        previewOsd(board::OSD_BRIGHTNESS, 96);
        snapDisplay();
        previewOsd(board::OSD_NONE, 0);
        snapDisplay();
        ui::begin();
    });

    // tilt: what it says over the library (right, up, on), and beside a game
    g_script.clear();
    rest(12);
    for (int i = 0; i < 3; i++) { g_script.push_back(fn(key('t', 5, 1))); rest(14); }
    rest(40);
    scene("tilt", [] { menu::run(); });
    scene("tilt2", [] {
        setenv("UI_TILT_ON", "1", 1);
        ui::begin();
        brand::launch("Desert Drift", nullptr);
        ui::end();
        previewOsd(board::OSD_TILT, board::TILT_SAY_RIGHT);
        snapDisplay();
        previewOsd(board::OSD_TILT, board::TILT_SAY_UP);
        snapDisplay();
        previewOsd(board::OSD_TILT, board::TILT_ON);
        snapDisplay();
        previewOsd(board::OSD_VOLUME, 200);
        snapDisplay();
        previewOsd(board::OSD_NONE, 0);
        snapDisplay();
        ui::begin();
        unsetenv("UI_TILT_ON");
    });

    // a Bluetooth pad: everything it can say over the library, and beside a game
    g_script.clear();
    rest(12);
    for (int i = 0; i < 11; i++) { g_script.push_back(fn(key('b', 7, 3))); rest(14); }
    rest(40);
    scene("pad", [] { menu::run(); });

    // a second screen: everything there is to say about it, likewise
    g_script.clear();
    rest(12);
    for (int i = 0; i < 14; i++) { g_script.push_back(fn(key('s', 3, 2))); rest(14); }
    rest(40);
    scene("top", [] { menu::run(); });
    scene("top2", [] {
        ui::begin();
        brand::launch("Desert Drift", nullptr);
        ui::end();
        for (int say = 0; say < 14; say++) {
            previewOsd(board::OSD_TOP, say < 10 ? say : 100 + say - 10);
            snapDisplay();
        }
        previewOsd(board::OSD_NONE, 0);
        snapDisplay();
        ui::begin();
    });
    scene("pad2", [] {
        ui::begin();
        brand::launch("Desert Drift", nullptr);
        ui::end();
        for (int say = 1; say <= 11; say++) {
            previewOsd(board::OSD_PAD, say);
            snapDisplay();
        }
        previewOsd(board::OSD_NONE, 0);
        snapDisplay();
        ui::begin();
    });

    // nothing on the card
    g_script.clear();
    rest(12);
    press({DOWN});
    scene("empty", [] {
        setenv("UI_SD_ROOT", "/tmp/uisd_empty", 1);
        SD.mkdir("/pico8");
        brand::chromeShown = false;
        menu::run();
    });
    fclose(s_scenes);
    return 0;
}
