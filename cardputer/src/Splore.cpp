// Splore.cpp — see Splore.h. The BBS's listing is one long list on a shelf
// (Shelf.h), like the library: the page after the one being looked at is read
// in the background (a task on core 0, which is idle while you choose), so the
// list just goes on. Every page read is kept on the SD card - its carts and
// its labels - while its tab is shown, so going back up, and coming back from
// a game, need no network.
#include "Splore.h"

#ifndef P8_NO_SPLORE

#include <HTTPClient.h>
#include <Preferences.h>
#include <SD.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "Board.h"
#include "Brand.h"
#include "CodeFlash.h"
#include "Compat.h"
#include "Config.h"
#include "Menu.h"
#include "Shelf.h"
#include "Ui.h"

extern "C" {
#include "bbs.h"
#include "p8_lean_load.h"
}

namespace splore {

namespace {

using brand::INK;
using brand::SOFT;
using shelf::PX0;
using shelf::PX1;

int s_kind = BBS_FEATURED;        // the tab
String s_query;                   // the last search

// ---- the pages in memory: two in a row, the one being looked at and the next ----------------
bbs_page_t *s_win[2];             // pages s_first and s_first + 1 (the second may not be here yet)
int s_first;
int s_vis[2][BBS_PAGE], s_nvis[2], s_hidden;   // the carts shown (indexes), and how many are left out
int8_t s_saved[2][BBS_PAGE];      // already on the SD card: 1, not: 0, not looked yet: -1
int s_failed = -1;                // a page that could not be read (until asked again)
bool s_upAtTop;                   // up was pressed on the first entry: the page before is wanted
String s_failWhy;

inline bool full(const bbs_page_t *p) { return p && p->count == BBS_PAGE; }

String sdFull(const String &p) { return String(cfg::MOUNT) + p; }
String pagePath(int n, const char *ext) { return String(cfg::SPLORE) + "/p" + String(n) + ext; }

String cartPath(const bbs_cart_t &c)
{
    char fn[96];
    bbs_file_name(fn, sizeof fn, c.lid);
    return String(cfg::BBS) + "/" + fn;
}

// "featured" as the tab's name
String kindName(int kind)
{
    if (kind == BBS_SEARCH) return "\xE2\x80\x9C" + s_query + "\xE2\x80\x9D";       // “ ”
    if (kind == BBS_WIP) return "In progress";
    String n = bbs_kind_name(kind);
    if (n.length() && n[0] >= 'a' && n[0] <= 'z') n = String((char)(n[0] - 32)) + n.substring(1);
    return n;
}

// Leaves out the carts known not to play here (unless "h" asked for all).
void sortOut()
{
    s_hidden = 0;
    for (int w = 0; w < 2; w++) {
        s_nvis[w] = 0;
        if (!s_win[w]) continue;
        for (int i = 0; i < s_win[w]->count; i++) {
            if (compat::hidden(compat::forLid(s_win[w]->carts[i].lid))) {
                s_hidden++;
                if (!compat::showAll()) continue;
            }
            s_vis[w][s_nvis[w]++] = i;
        }
    }
}

void freeWindow()
{
    for (auto &p : s_win) {
        free(p);
        p = nullptr;
    }
    s_nvis[0] = s_nvis[1] = 0;
}

// ---- the list: the carts of both pages, then a page on its way (while there are more) -----

struct Page : shelf::Client {
    enum Kind { CART, MORE };
    bool hasMore() { return s_win[1] ? full(s_win[1]) : full(s_win[0]); }
    int morePage() { return s_first + (s_win[1] ? 2 : 1); }
    Kind kind(int i, int *w = nullptr, int *c = nullptr)
    {
        int ww = 0;
        if (i >= s_nvis[0]) {
            i -= s_nvis[0];
            ww = 1;
            if (!s_win[1] || i >= s_nvis[1]) return MORE;
        }
        if (w) *w = ww;
        if (c) *c = s_vis[ww][i];
        return CART;
    }
    const bbs_cart_t *cart(int i, int *w = nullptr, int *c = nullptr)
    {
        int ww, cc;
        if (i < 0 || i >= count() || kind(i, &ww, &cc) != CART) return nullptr;
        if (w) *w = ww;
        if (c) *c = cc;
        return &s_win[ww]->carts[cc];
    }
    // the entry showing page w's cart c, or the nearest after it still shown (-1: none)
    int entryOf(int w, int c)
    {
        int base = w ? s_nvis[0] : 0;
        for (int i = 0; i < s_nvis[w]; i++)
            if (s_vis[w][i] >= c) return base + i;
        return s_nvis[w] ? base + s_nvis[w] - 1 : -1;
    }

    int count() override { return s_nvis[0] + (s_win[1] ? s_nvis[1] : 0) + (hasMore() ? 1 : 0); }
    const char *title(int i) override
    {
        const bbs_cart_t *c = cart(i);
        if (c) return c->title;
        static char t[24];
        snprintf(t, sizeof t, "Page %d", morePage() + 1);
        return t;
    }
    ui::Rgb colour(int i) override
    {
        const bbs_cart_t *c = cart(i);
        if (!c) return SOFT;
        return compat::hidden(compat::forLid(c->lid)) ? shelf::UNHIDDEN : INK;
    }
    int icon(int i) override { return cart(i) ? -1 : morePage() == s_failed ? ui::IC_WARN : ui::IC_DOWNLOAD; }
    ui::Rgb iconColour(int i) override { return morePage() == s_failed ? brand::RED : SOFT; }
    bool label(int i, uint8_t *px) override
    {
        int w, c;
        if (!cart(i, &w, &c)) return false;
        FILE *pics = fopen(sdFull(pagePath(s_first + w, ".pics")).c_str(), "rb");
        bool ok = pics && bbs_picture(pics, c, px) == 0;
        if (pics) fclose(pics);
        return ok;
    }
    bool isTile(int i) override { return !cart(i); }
    bool tileMoves(int i) override { return !cart(i) && morePage() != s_failed; }
    void tile(int i, int x, int y, int r, int a) override
    {
        // the next page: on its way (a bar), or what went wrong
        ui::round(x, y, 128, 128, r, 0xFFFFFF, a * 24 / 255);
        char t[24];
        snprintf(t, sizeof t, "Page %d", morePage() + 1);
        ui::text(ui::BIG, x + 11, y + 44, t, INK, a);
        if (morePage() == s_failed) {
            ui::icon(ui::IC_WARN, x + 12, y + 14, brand::RED, a);
            ui::textWrap(ui::SMALL, x + 12, y + 62, 106, ui::lineHeight(ui::SMALL), 5, s_failWhy.c_str(), SOFT, a * 225 / 255);
        } else {
            ui::icon(ui::IC_DOWNLOAD, x + 12, y + 14, SOFT, a * 210 / 255);
            ui::text(ui::SMALL, x + 12, y + 62, "On its way from the BBS", SOFT, a * 225 / 255);
            brand::bar(x + 12, shelf::TILE_BAR_Y + (y - shelf::COVER_Y), 104, -1.0f, millis(), a);
        }
    }
    const ui::Mesh &tileMesh(int) override { return brand::SPACE; }

    void top(int a, int dx) override
    {
        // the tab (left and right change it); the page; how many are left out
        int w = 0;
        int i = shelf::chosen();
        int page = cart(i, &w) ? s_first + w : morePage();
        char pg[16];
        snprintf(pg, sizeof pg, "p%d", page + 1);
        int right = PX1 + dx;
        right -= ui::textRight(ui::SMALL, right, shelf::TOP_Y, pg, SOFT, a * 165 / 255) + 6;
        if (s_hidden) {
            char h[8];
            snprintf(h, sizeof h, "%d", s_hidden);
            right -= ui::textRight(ui::SMALL, right, shelf::TOP_Y, h, SOFT, a * 165 / 255) + 2;
            right -= ui::iconW(compat::showAll() ? ui::IC_EYE : ui::IC_EYE_OFF);
            ui::icon(compat::showAll() ? ui::IC_EYE : ui::IC_EYE_OFF, right, 3, compat::showAll() ? shelf::UNHIDDEN : SOFT, a * 165 / 255);
            right -= 6;
        }
        int x = PX0 + dx;
        ui::icon(ui::IC_CHEV_L, x, 4, SOFT, a * 150 / 255);
        x += 9;
        x += ui::textFit(ui::SMALL, x, shelf::TOP_Y, kindName(s_kind).c_str(), right - x - 12, INK, a);
        ui::icon(ui::IC_CHEV_R, x + 4, 4, SOFT, a * 150 / 255);
    }

    void bottom(int a, int dx) override
    {
        int i = shelf::chosen(), w, c;
        if (cart(i, &w, &c)) brand::hint(PX0 + dx, shelf::BOTTOM_Y, ui::IC_ENTER, s_saved[w][c] == 1 ? "Play" : "Get", a);
        else if (count() && morePage() == s_failed) brand::hint(PX0 + dx, shelf::BOTTOM_Y, ui::IC_ENTER, "Again", a);
        brand::hint(PX1 + dx - brand::hintWidth("S", "Search"), shelf::BOTTOM_Y, "S", "Search", a);
    }

    void over(int chosen) override
    {
        int w, n;
        const bbs_cart_t *c = cart(chosen, &w, &n);
        if (!c) return;
        const int x = shelf::COVER_X, y = shelf::COVER_Y;
        compat::Info info = compat::forLid(c->lid);
        if (compat::hidden(info)) {               // shown with "h": why it is normally left out
            shelf::whyChip(info.why);
        } else if (c->author[0]) {                // who made it
            char by[48];
            snprintf(by, sizeof by, "by %s", c->author);
            int bw = ui::textWidth(ui::SMALL, by);
            if (bw > 104) bw = 104;
            ui::round(x + 5, y + 106, bw + 14, 17, 8, 0x000000, 215);
            ui::ring(x + 5, y + 106, bw + 14, 17, 8, 0xFFFFFF, 34);
            ui::textFit(ui::SMALL, x + 12, y + 117, by, 104, INK, 235);
        }
        if (s_saved[w][n] == 1) {                 // already on the card
            ui::round(x + 105, y + 5, 18, 18, 9, 0x000000, 215);
            ui::ring(x + 105, y + 5, 18, 18, 9, 0xFFFFFF, 34);
            ui::icon(ui::IC_CHECK, x + 109, y + 10, brand::GREEN);
        }
    }

    void nothing(int a, int dx) override
    {
        if (count()) return;
        ui::text(ui::LIST, PX0 + 4 + dx, 72, "Nothing here", INK, a * 200 / 255);
    }
};
Page s_list;

// ---- a status screen ---------------------------------------------------------------

constexpr int BAR_X = 10, BAR_Y = 98, BAR_W = 220;

// The screen status() last put up (it is painted again when the volume display passes over it).
const char *s_stTitle = "";
String s_stLine;
bool s_stProblem, s_stWorking;

void paintStatus()
{
    ui::backdrop(s_stProblem ? brand::EMBER : brand::SPACE);
    if (s_stProblem) ui::icon(ui::IC_WARN, 10, 9, brand::RED);
    else if (!strcmp(s_stTitle, "Wi-Fi")) ui::icon(ui::IC_WIFI, 10, 12, brand::PINK);
    else ui::icon(ui::IC_PLANET, 9, 11, brand::PINK);
    ui::text(ui::BIG, 30, 24, s_stTitle, INK);
    ui::textWrap(ui::SMALL, 10, 44, 220, ui::lineHeight(ui::SMALL), 5, s_stLine.c_str(), INK, 235);
    if (s_stWorking) brand::bar(BAR_X, BAR_Y, BAR_W, -1.0f, 0);
    if (s_stProblem) {
        int w = brand::hint(10, 119, ui::IC_ENTER, "Try again");
        brand::hint(10 + w + 14, 119, "esc", "Leave");
    } else {
        brand::hint(10, 119, "esc", "Back");
    }
}

// working: a bar moves under the message until the next screen (core 0 draws it)
void status(const char *title, const String &line, bool problem = false, bool working = false)
{
    brand::stopAnimation();
    s_stTitle = title;
    s_stLine = line;
    s_stProblem = problem;
    s_stWorking = working;
    if (working) brand::toastOff();               // (core 0 paints only the bar's rows: nothing else may be moving)
    ui::frame(paintStatus);
    if (working) brand::busy(problem ? brand::EMBER : brand::SPACE, BAR_X, BAR_Y, BAR_W);
}

// A key, on the screen status() put up.
void statusKey(board::Key &k) { brand::waitKey(k, paintStatus); }

bool escPressed()
{
    board::Key k;
    while (board::nextKey(k, 0))
        if (k.ch == '`' || k.ch == board::K_ESC) return true;
    return false;
}

// ---- typing ---------------------------------------------------------------------------

bool askText(const char *title, const char *hint, String &value)
{
    brand::stopAnimation();
    board::flushKeys();
    bool caret = true, all = true;
    for (;;) {
        auto paint = [&] {
            ui::backdrop(brand::SPACE);
            ui::text(ui::BIG, 10, 24, title, INK);
            ui::text(ui::SMALL, 10, 42, hint, SOFT, 220);
            ui::round(10, 52, 220, 28, 9, 0xFFFFFF, 34);
            ui::ring(10, 52, 220, 28, 9, 0xFFFFFF, 60);
            // the end of what is typed is what shows when it is longer than the field
            int w = ui::textWidth(ui::LIST, value.c_str());
            int x = w > 196 ? 20 + 196 - w : 20;
            ui::clip(18, 52, 204, 28);
            ui::text(ui::LIST, x, 71, value.c_str(), INK);
            if (caret) ui::rect(x + w + 3, 60, 2, 12, brand::PINK);
            ui::noClip();
            int hw = brand::hint(10, 119, ui::IC_ENTER, "OK");
            brand::hint(10 + hw + 14, 119, "esc", "Cancel");
        };
        if (all) ui::frame(paint);
        else ui::frameRows(52, 80, paint);
        all = false;
        board::Key k;
        if (!brand::waitKey(k, paint, 520)) {     // the caret blinks
            caret = !caret;
            continue;
        }
        caret = true;
        if (k.ch == board::K_ENTER) return true;
        if (k.ch == board::K_ESC || (k.ch == '`' && !k.shift)) return false;
        if (k.ch == board::K_BACK) { if (value.length()) value.remove(value.length() - 1); continue; }
        if ((uint8_t)k.ch >= 32 && (uint8_t)k.ch < 127 && value.length() < 63) value += k.ch;
    }
}

// ---- Wi-Fi ------------------------------------------------------------------------------

bool waitConnected(const String &ssid)
{
    uint32_t start = millis();
    status("Wi-Fi", "Joining " + ssid, false, true);
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - start > 15000 || escPressed()) { brand::busyEnd(); return false; }
        delay(100);
    }
    brand::busyEnd();
    return true;
}

bool chooseNetwork()
{
    status("Wi-Fi", "Looking for networks", false, true);
    int n = WiFi.scanNetworks();
    brand::busyEnd();
    if (n <= 0) {
        status("Wi-Fi", "No networks found.", true);
        board::Key k;
        statusKey(k);
        return k.ch == '`' || k.ch == board::K_ESC ? false : chooseNetwork();
    }
    int sel = 0, top = 0;
    const int rows = 4, rowH = 20, y0 = 34;
    for (;;) {
        auto paint = [&] {
            ui::backdrop(brand::SPACE);
            ui::icon(ui::IC_WIFI, 10, 12, brand::PINK);
            ui::text(ui::BIG, 30, 24, "Choose Wi-Fi", INK);
            for (int r = 0; r < rows && top + r < n; r++) {
                int i = top + r, y = y0 + r * rowH;
                if (i == sel) ui::round(6, y, 228, rowH, 10, 0xFFFFFF, 36);
                String ssid = WiFi.SSID(i);
                if (!ssid.length()) ssid = "(hidden)";
                ui::textFit(ui::LIST, 16, y + 15, ssid.c_str(), 166, INK, i == sel ? 255 : 150);
                int bars = WiFi.RSSI(i) > -55 ? 3 : WiFi.RSSI(i) > -70 ? 2 : 1;
                brand::signal(210, y + 6, bars, i == sel ? 255 : 150);
                if (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) ui::icon(ui::IC_LOCK, 194, y + 5, SOFT, i == sel ? 220 : 120);
            }
            if (n > rows) {                       // where in the list we are
                int span = rows * rowH - 4, h = span * rows / n, at = (span - h) * top / (n - rows);
                ui::round(236, y0 + 2 + at, 2, h, 1, 0xFFFFFF, 110);
            }
            int w = brand::hint(10, 119, ui::IC_ENTER, "Join");
            brand::hint(10 + w + 14, 119, "esc", "Back");
        };
        ui::frame(paint);
        board::Key k;
        brand::waitKey(k, paint);
        if (board::isUp(k) && sel > 0) sel--;
        else if (board::isDown(k) && sel < n - 1) sel++;
        else if (k.ch == '`' || k.ch == board::K_ESC) { WiFi.scanDelete(); return false; }
        else if (k.ch == board::K_ENTER) {
            String ssid = WiFi.SSID(sel), pass;
            bool open = WiFi.encryptionType(sel) == WIFI_AUTH_OPEN;
            WiFi.scanDelete();
            if (!open && !askText("Password", ("for " + ssid).c_str(), pass)) return chooseNetwork();
            WiFi.begin(ssid.c_str(), open ? nullptr : pass.c_str());
            if (waitConnected(ssid)) {
                Preferences p;
                p.begin("wifi", false);
                p.putString("ssid", ssid);
                p.putString("pass", pass);
                p.end();
                return true;
            }
            WiFi.disconnect();
            status("Wi-Fi", "Could not join " + ssid + ". Is the password right?", true);
            board::Key k2;
            statusKey(k2);
            if (k2.ch == '`' || k2.ch == board::K_ESC) return false;
            return chooseNetwork();
        }
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
    }
}

bool s_radioBegun;                // joining the saved network has begun (it goes on by itself)

String savedNetwork(String *pass = nullptr)
{
    Preferences p;
    p.begin("wifi", true);
    String ssid = p.getString("ssid", "");
    if (pass) *pass = p.getString("pass", "");
    p.end();
    return ssid;
}

// Starts joining the saved network, and returns at once.
void radioOn()
{
    WiFi.mode(WIFI_STA);
    String pass, ssid = savedNetwork(&pass);
    if (ssid.length() && !s_radioBegun) {
        WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
        s_radioBegun = true;
    }
}

// On the network, or asked to choose one (screens of its own). False: not now.
bool online()
{
    if (WiFi.status() == WL_CONNECTED) return true;
    radioOn();
    String ssid = savedNetwork();
    if (ssid.length()) {
        if (waitConnected(ssid)) return true;
        WiFi.disconnect();
        s_radioBegun = false;
    }
    return chooseNetwork();
}

void radioOff()
{
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    s_radioBegun = false;
}

// ---- the BBS ----------------------------------------------------------------------------

// GET url into the SD file at path (through a temporary file). Empty: it worked.
// cancel: stops it between pieces; progress: how much has come (0..1).
String download(const char *url, const String &path, volatile bool *cancel, void (*progress)(float))
{
    WiFiClientSecure client;
    client.setInsecure();                         // public files; see README
    HTTPClient http;
    http.setTimeout(20000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(cfg::USER_AGENT);
    if (!http.begin(client, url)) return "Could not reach the BBS.";
    int code = http.GET();
    if (code != 200) {
        http.end();
        return code < 0 ? "No answer from the BBS (" + HTTPClient::errorToString(code) + ")." : "The BBS said " + String(code) + ".";
    }
    String tmp = path + ".part";
    SD.remove(tmp);
    File f = SD.open(tmp, FILE_WRITE);
    if (!f) { http.end(); return "Could not write to the SD card."; }
    int total = http.getSize(), n = 0;
    bool stopped = false;
    if (total > 0) {                              // its length is known: read it here and say how far
        auto *s = http.getStreamPtr();
        uint8_t buf[1024];
        uint32_t heard = millis();
        while (n < total && millis() - heard < 20000) {
            if (cancel && *cancel) { stopped = true; break; }
            int a = s->available();
            if (a <= 0) {
                if (!http.connected()) break;
                delay(2);
                continue;
            }
            int r = s->readBytes(buf, a < (int)sizeof buf ? a : (int)sizeof buf);
            if (r <= 0) continue;
            if (f.write(buf, r) != (size_t)r) { n = -1; break; }
            n += r;
            heard = millis();
            if (progress) progress((float)n / total);
        }
        if (n != total) n = 0;
    } else {
        n = http.writeToStream(&f);               // no length (chunked): the library undoes the chunks
    }
    f.close();
    http.end();
    if (stopped) { SD.remove(tmp); return "Stopped."; }
    if (n <= 0) { SD.remove(tmp); return "The download broke off."; }
    SD.remove(path);
    if (!SD.rename(tmp, path)) return "Could not save the file.";
    return "";
}

// with a screen saying so, and a bar
String fetch(const char *url, const String &path, const char *what)
{
    status("Splore", what, false, true);
    String err = download(url, path, nullptr, brand::busyProgress);
    brand::busyEnd();
    return err;
}

// Page n's listing image (pN.png) as its labels (pN.pics) and its carts
// (pN.page, written last: it being there means the page is all there).
String readPage(int n)
{
    String png = pagePath(n, ".png"), pics = pagePath(n, ".pics"), page = pagePath(n, ".page");
    bbs_page_t *p = (bbs_page_t *)malloc(sizeof *p);
    if (!p) { SD.remove(png); return "Not enough memory to read the page."; }
    FILE *in = fopen(sdFull(png).c_str(), "rb");
    FILE *out = fopen(sdFull(pics).c_str(), "wb");
    const char *why = "";
    int r = in && out ? bbs_read_listing(in, out, p, &why) : -1;
    if (in) fclose(in);
    if (out) fclose(out);
    SD.remove(png);
    String err;
    if (r) {
        err = String("Could not read the page: ") + (in && out ? why : "SD card") + ".";
    } else {
        String tmp = page + ".part";
        FILE *f = fopen(sdFull(tmp).c_str(), "wb");
        bool ok = f && fwrite(p, sizeof *p, 1, f) == 1;
        if (f) fclose(f);
        SD.remove(page);
        if (!ok || !SD.rename(tmp, page)) err = "Could not save the page on the SD card.";
    }
    free(p);
    return err;
}

bool cached(int n) { return n >= 0 && SD.exists(pagePath(n, ".page")) && SD.exists(pagePath(n, ".pics")); }

bbs_page_t *loadCached(int n)
{
    FILE *f = fopen(sdFull(pagePath(n, ".page")).c_str(), "rb");
    if (!f) return nullptr;
    bbs_page_t *p = (bbs_page_t *)malloc(sizeof *p);
    bool ok = p && fread(p, sizeof *p, 1, f) == 1 && p->count >= 0 && p->count <= BBS_PAGE;
    fclose(f);
    if (!ok) {
        free(p);
        return nullptr;
    }
    return p;
}

// The pages kept for the tab shown: gone when another is.
void clearCache()
{
    SD.mkdir(cfg::DIR);
    SD.mkdir(cfg::CACHE);
    SD.mkdir(cfg::SPLORE);
    static const char *const ext[] = {".page", ".pics", ".png", ".png.part", ".page.part"};
    for (int n = 0, misses = 0; misses < 3 && n < 1000; n++) {
        bool any = false;
        for (const char *e : ext) any = SD.remove(pagePath(n, e)) || any;
        misses = any ? 0 : misses + 1;
    }
    SD.remove(String(cfg::CACHE) + "/list.png");  // (1.0-1.9: one page at a time)
    SD.remove(String(cfg::CACHE) + "/pics.bin");
}

// ---- reading a page in the background --------------------------------------------------------
// One at a time, on core 0 below the keyboard and the sound; it only writes
// files (pN.*), which the list takes in when they are there.
enum { J_IDLE, J_RUNNING, J_DONE };
struct Job {
    volatile uint8_t state = J_IDLE;
    volatile bool cancel = false;
    int kind = 0, no = 0;
    String query, err;
} s_job;

void jobTask(void *)
{
    String err;
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && !s_job.cancel) {     // (back from a game, Wi-Fi is still joining)
        if (millis() - t0 > 20000) {
            err = "No Wi-Fi. Enter: try again.";
            break;
        }
        delay(100);
    }
    if (s_job.cancel) err = "Stopped.";
    if (!err.length()) {
        char url[320];
        bbs_listing_url(url, sizeof url, s_job.kind, s_job.no, s_job.query.c_str());
        err = download(url, pagePath(s_job.no, ".png"), &s_job.cancel, nullptr);
        if (!err.length()) err = s_job.cancel ? String("Stopped.") : readPage(s_job.no);
    }
    s_job.err = err;
    __sync_synchronize();
    s_job.state = J_DONE;
    vTaskDelete(nullptr);
}

void startJob(int n)
{
    s_job.no = n;
    s_job.kind = s_kind;
    s_job.query = s_query;
    s_job.err = "";
    s_job.cancel = false;
    s_job.state = J_RUNNING;
    // HTTPS wants a deep stack; it is given back when the page is read
    if (xTaskCreatePinnedToCore(jobTask, "splore", 10240, nullptr, 1, nullptr, 0) != pdPASS) {
        s_job.err = "Not enough memory.";
        s_job.state = J_DONE;
    }
}

// Stops the background reading (it may take a moment: what says why we wait).
void stopJob(const char *what = nullptr)
{
    if (s_job.state == J_RUNNING) {
        s_job.cancel = true;
        if (what) status("Splore", what, false, true);
        while (s_job.state == J_RUNNING) delay(20);
        if (what) brand::busyEnd();
    }
    s_job.state = J_IDLE;
}

// ---- the window moving along the list ----------------------------------------------------

// The pages wanted are taken in, read or asked for; the window moves with the
// one chosen. Once a turn (it is quick: at most a 5 KB file read).
void keepUp()
{
    if (s_job.state == J_DONE) {                  // the background reading has ended
        const int n = s_job.no;
        if (s_job.err.length() && s_job.err != "Stopped." && !cached(n)) {
            s_failed = n;
            s_failWhy = s_job.err;
            shelf::repaint();
        }
        s_job.state = J_IDLE;
    }
    if (!s_win[0]) return;
    const int sel = shelf::chosen();

    // the page after: as soon as there is one
    if (!s_win[1] && full(s_win[0])) {
        const int want = s_first + 1;
        if (cached(want)) {
            if ((s_win[1] = loadCached(want))) {
                memset(s_saved[1], -1, sizeof s_saved[1]);
                sortOut();
                shelf::repaint();
            }
        } else if (s_job.state == J_IDLE && s_failed != want) {
            startJob(want);
        }
    }

    // into the second page: the first goes (kept on the card), the window moves on.
    // (Two entries in, or less when it shows fewer: moving back takes two entries'
    // more, so the window never swings to and fro.)
    if (s_win[1] && full(s_win[1]) && sel >= s_nvis[0] + (s_nvis[1] < 2 ? s_nvis[1] : 2)) {
        const int n = s_nvis[0];
        free(s_win[0]);
        s_win[0] = s_win[1];
        s_win[1] = nullptr;
        memcpy(s_saved[0], s_saved[1], sizeof s_saved[0]);
        memset(s_saved[1], -1, sizeof s_saved[1]);
        s_first++;
        sortOut();
        shelf::shift(-n);
        return;
    }

    // back up to the top of the first: the page before comes back (from the card)
    if (s_first > 0 && (sel < (s_nvis[0] < 2 ? s_nvis[0] : 2) || s_upAtTop)) {
        const int want = s_first - 1;
        if (cached(want)) {
            bbs_page_t *p = loadCached(want);
            if (!p) return;
            free(s_win[1]);
            s_win[1] = s_win[0];
            s_win[0] = p;
            memcpy(s_saved[1], s_saved[0], sizeof s_saved[1]);
            memset(s_saved[0], -1, sizeof s_saved[0]);
            s_first--;
            sortOut();
            shelf::shift(s_nvis[0]);
            if (s_upAtTop) shelf::move(-1);       // (the step up that was asked for)
            s_upAtTop = false;
        } else if (s_job.state == J_IDLE && s_failed != want) {
            startJob(want);                       // (only if the card lost it)
        }
    }
}

// The first page of the tab: in the foreground, with a bar.
String loadFirst()
{
    freeWindow();
    clearCache();
    s_first = 0;
    s_failed = -1;
    s_upAtTop = false;
    if (!online()) return "No Wi-Fi.";
    char url[320];
    bbs_listing_url(url, sizeof url, s_kind, 0, s_query.c_str());
    String err = fetch(url, pagePath(0, ".png"), ("Loading " + kindName(s_kind)).c_str());
    if (err.length()) return err;
    status("Splore", "Reading the page", false, true);
    err = readPage(0);
    brand::busyEnd();
    if (err.length()) return err;
    if (!(s_win[0] = loadCached(0))) return "Could not read the page from the SD card.";
    memset(s_saved, -1, sizeof s_saved);
    sortOut();
    return "";
}

// Where a game was started from: the tab, the page, the cart.
void rememberWhere(int page, int cart)
{
    FILE *f = fopen(sdFull(cfg::SPLORE_WHERE).c_str(), "w");
    if (!f) return;
    fprintf(f, "%d\n%s\n%d\n%d\n", s_kind, s_query.c_str(), page, cart);
    fclose(f);
}

// Back where the game was started from, out of the pages kept on the card. at: the entry.
bool restoreWhere(int &at)
{
    FILE *f = fopen(sdFull(cfg::SPLORE_WHERE).c_str(), "r");
    if (!f) return false;
    char line[4][80] = {};
    for (auto &l : line) {
        if (!fgets(l, sizeof l, f)) break;
        l[strcspn(l, "\r\n")] = 0;
    }
    fclose(f);
    const int kind = atoi(line[0]), page = atoi(line[2]), cart = atoi(line[3]);
    if (kind < 0 || kind >= BBS_KINDS || page < 0 || !cached(page)) return false;
    freeWindow();
    if (!(s_win[0] = loadCached(page))) return false;
    s_kind = kind;
    s_query = line[1];
    s_first = page;
    s_failed = -1;
    if (cached(page + 1)) s_win[1] = loadCached(page + 1);
    memset(s_saved, -1, sizeof s_saved);
    sortOut();
    at = s_list.entryOf(0, cart);                 // (or the next one shown: it may be hidden now)
    if (at < 0) at = 0;
    return true;
}

bool showError(const String &err)
{
    status("Splore", err, true);
    board::Key k;
    statusKey(k);
    return !(k.ch == '`' || k.ch == board::K_ESC);
}

}  // namespace

String run(bool resume)
{
    ui::begin();
    if (!board::sdReady()) {
        menu::showProblem("Splore", "Splore saves carts to the SD card. Put one in and try again.");
        return "";
    }
    compat::load();
    String chosen;
    bool fromGame = brand::chromeShown;           // (a game's last screen is still up: its label glides back)
    brand::chromeShown = false;
    bool open = false, reload = true;
    int at = 0;
    if (resume && restoreWhere(at)) {
        radioOn();                                // (joins while you look; the next page waits for it)
        reload = false;
    } else {
        fromGame = false;
        WiFi.mode(WIFI_STA);
        if (!online()) goto out;
    }

    for (;;) {
        if (reload) {
            stopJob("Stopping the download");
            shelf::close();                       // (its labels' memory is free while a page loads)
            open = false;
            String err = loadFirst();
            if (err.length()) {
                if (!showError(err)) goto out;
                continue;
            }
            reload = false;
            at = 0;
        }
        if (!open) {
            // two labels in memory here (the library keeps three): Wi-Fi needs the room
            shelf::open(&s_list, 2, at, fromGame);
            open = true;
            fromGame = false;
        }
        board::Key k;
        const bool key = shelf::turn(k);
        keepUp();
        if (!key) {
            // at rest: is the chosen cart on the card already?
            int w, c;
            const bbs_cart_t *cart = s_list.cart(shelf::chosen(), &w, &c);
            if (cart && s_saved[w][c] < 0) {
                s_saved[w][c] = SD.exists(cartPath(*cart)) ? 1 : 0;
                shelf::repaint();
            }
            continue;
        }
        const int sel = shelf::chosen();
        int w = 0, c = 0;
        const bbs_cart_t *cart = s_list.cart(sel, &w, &c);
        const bool enter = k.ch == board::K_ENTER || k.ch == 'z' || k.ch == 'x';
        if (board::isUp(k)) {
            if (sel == 0 && s_first > 0) {        // at the top: the page before (asked for again if it failed)
                s_upAtTop = true;
                s_failed = -1;
            }
            shelf::move(-1);
        } else if (board::isDown(k)) {
            shelf::move(1);
        } else if (board::isLeft(k) || board::isRight(k)) {
            int step = board::isRight(k) ? 1 : -1, kinds = s_query.length() ? BBS_KINDS : BBS_KINDS - 1;
            s_kind = (s_kind + step + kinds) % kinds;
            reload = true;
        } else if (k.ch == 's' || k.ch == 'S' || k.ch == board::K_TAB) {
            String q = s_query;
            if (askText("Search", "A cart's name, or part of it", q) && q.length()) {
                s_query = q;
                s_kind = BBS_SEARCH;
                reload = true;
            } else {
                shelf::repaint();
            }
        } else if (k.ch == '`' || k.ch == board::K_ESC) {
            goto out;
        } else if (k.ch == 'h' || k.ch == 'H') {
            // show / hide the carts that can't be played; stay on the same cart
            if (!s_hidden) continue;
            compat::toggleShowAll();
            sortOut();
            shelf::listChanged();
            int to = cart ? s_list.entryOf(w, c) : s_list.count() - 1;
            shelf::choose(to < 0 ? 0 : to);
        } else if (enter && !cart && s_list.count()) {
            // the next page could not be read: again (joining a network first, if that was it)
            if (s_failed >= 0) {
                s_failed = -1;
                if (WiFi.status() != WL_CONNECTED) online();
                shelf::repaint();                 // (the tile is on its way again)
            }
        } else if (enter && cart) {
            String path = cartPath(*cart);
            bool fetched = false;
            if (!SD.exists(path)) {
                const String what = String("Getting ") + cart->title;
                stopJob(what.c_str());            // (one download at a time)
                if (!online()) {
                    shelf::repaint();
                    continue;
                }
                SD.mkdir(cfg::BBS);
                char url[256];
                bbs_cart_url(url, sizeof url, cart->lid);
                String err = fetch(url, path, what.c_str());
                if (!err.length() && p8_lean_load((String(cfg::MOUNT) + path).c_str(), nullptr, nullptr, nullptr) != 0) {
                    SD.remove(path);
                    err = "That download is not a cart.";
                }
                if (err.length()) {
                    if (!showError(err)) goto out;
                    shelf::repaint();
                    continue;
                }
                fetched = true;
            }
            rememberWhere(s_first + w, c);        // (the game ends here again)
            stopJob();
            codeflash::prepare();                 // it may have to ask something first: here, not over the game
            // its label to where the game will be: gliding there from the list, or straight after a download
            if (fetched) brand::launch(cart->title, shelf::chosenLabel());
            else shelf::launch(cart->title);
            chosen = path;
            goto out;
        }
    }

out:
    stopJob("Stopping the download");
    brand::busyEnd();
    radioOff();
    shelf::close();
    freeWindow();
    board::flushKeys();
    return chosen;
}

}  // namespace splore

#else  // P8_NO_SPLORE: the build without Wi-Fi, which leaves its memory to the carts

#include "Menu.h"

namespace splore {
String run(bool)
{
    menu::showProblem("No Splore here", "This version has no Wi-Fi, so carts get about 40K more memory.",
                      "For Splore, install card8-app-only.bin instead.");
    return "";
}
}  // namespace splore

#endif
