// Top.cpp — see Top.h.
//
// (M5Unified's header is kept out of this file on purpose: with the unit
// displays' headers before it, M5Unified looks for them itself at start-up
// and takes them as displays of its own.)
#include "Top.h"

#include <Arduino.h>
#include <M5GFX.h>
#include <M5UnitGLASS.h>
#include <M5UnitGLASS2.h>
#include <M5UnitLCD.h>
#include <M5UnitMiniOLED.h>
#include <M5UnitOLED.h>
#include <Preferences.h>

#include "Board.h"
#include "Config.h"
#include "Pad.h"
#include "brand_data.h"

extern "C" {
#include "top_draw.h"
}

namespace top {

namespace {

constexpr uint32_t FREQ = 400000;

// A plain OLED module (not one of M5Stack's units), on M5GFX's own panels.
class PlainOled : public lgfx::LGFX_Device {
    lgfx::Bus_I2C _bus;
    lgfx::Panel_Device *_panel = nullptr;

public:
    PlainOled(uint8_t kind, int port, int sda, int scl, int addr)
    {
        auto b = _bus.config();
        b.freq_write = FREQ;
        b.freq_read = FREQ;
        b.pin_scl = scl;
        b.pin_sda = sda;
        b.i2c_port = port;
        b.i2c_addr = addr;
        b.prefix_cmd = 0x00;
        b.prefix_data = 0x40;
        b.prefix_len = 1;
        _bus.config(b);
        if (kind == OLED_SH1106) {                // 132 columns of memory, the middle 128 of them seen
            auto p = new lgfx::Panel_SH110x();
            auto c = p->config();
            c.memory_width = 132;
            c.panel_width = 128;
            c.memory_height = c.panel_height = 64;
            c.offset_x = 2;
            c.bus_shared = false;
            p->config(c);
            _panel = p;
        } else {
            auto p = new lgfx::Panel_SSD1306();
            auto c = p->config();
            c.bus_shared = false;
            if (kind == OLED_128x32) {
                c.memory_height = c.panel_height = 32;
                p->setComPins(0x02);
            }
            p->config(c);
            _panel = p;
        }
        _panel->bus(&_bus);
        setPanel(_panel);
    }
    ~PlainOled() { delete _panel; }

    // What the panels' own start-up leaves at a 128-row or 64-row display's values.
    void settle(uint8_t kind)
    {
        startWrite();
        if (kind == OLED_128x32) {
            writeCommand(0xA8); writeCommand(0x1F);       // 32 rows are driven
        } else if (kind == OLED_SH1106) {
            writeCommand(0xA8); writeCommand(0x3F);       // 64 rows
            writeCommand(0xD3); writeCommand(0x00);       // from the first
        }
        endWrite();
    }
};

lgfx::LGFX_Device *s_dev;              // the display (nullptr: there is none, and nothing below is used)
uint8_t s_kind = AUTO;                 // the setting
uint8_t s_is;                          // what the display was taken for
bool s_flip;
int s_layout;
bool s_colour;
uint8_t *s_bits;                       // the picture
top_state_t *s_state;                  // what it shows (the task's)
uint32_t *s_rowSum;                    // each row as it was last sent
TaskHandle_t s_task;
SemaphoreHandle_t s_lock;              // the next cart, between whoever names it and the task

struct Next {                          // the cart named, until the task takes it
    char title[40];
    uint8_t art[TOP_ART_BYTES];
    uint8_t tint;
    bool inGame, fresh;
} *s_next;
volatile bool s_flipNow;

bool answers(int port, int addr)
{
    return lgfx::i2c::beginTransaction(port, addr, 100000, false).has_value() && lgfx::i2c::endTransaction(port).has_value();
}

// What is at 0x3C, by what its status says of it (as far as that goes: the
// same few chips answer there, and the picture is right or Fn S says which).
uint8_t guess(int port)
{
    const uint8_t reg = 0x00;
    uint8_t status = 0;
    if (!lgfx::i2c::transactionWriteRead(port, 0x3C, &reg, 1, &status, 1, 100000).has_value()) return OLED_128x64;
    switch (status & 0x0F) {
    case 0x08: return OLED_SH1106;
    case 0x07: case 0x0F: return UNIT_OLED;       // an SH1107: on this port, M5Stack's unit
    case 0x03: return OLED_128x32;
    default: return OLED_128x64;
    }
}

lgfx::LGFX_Device *make(uint8_t kind, int port, int sda, int scl, int addr)
{
    switch (kind) {
    case UNIT_OLED: return new M5UnitOLED((uint8_t)sda, (uint8_t)scl, FREQ, (int8_t)port, (uint8_t)addr);
    case UNIT_MINI_OLED: return new M5UnitMiniOLED((uint8_t)sda, (uint8_t)scl, FREQ, (int8_t)port, (uint8_t)addr);
    case UNIT_GLASS: return new M5UnitGLASS((uint8_t)sda, (uint8_t)scl, FREQ, (int8_t)port, (uint8_t)addr);
    case UNIT_GLASS2: return new M5UnitGLASS2((uint8_t)sda, (uint8_t)scl, FREQ, (int8_t)port, (uint8_t)addr);
    case UNIT_LCD: return new M5UnitLCD((uint8_t)sda, (uint8_t)scl, FREQ, (int8_t)port, (uint8_t)addr);
    default: return new PlainOled(kind, port, sda, scl, addr);
    }
}

uint32_t sumOf(const uint8_t *p, int n)            // (FNV-1a: two rows alike in it are the same row)
{
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

// The picture to the display: the rows that are not what was last sent.
void send(uint16_t tint, bool all)
{
    const int w = top_width(s_layout), h = top_height(s_layout), stride = top_stride(s_layout);
    const uint16_t ink = top_palette[7], paper = 0x0000;
    bool any = false;
    s_dev->startWrite();
    for (int y = 0; y < h; y++) {
        const uint8_t *row = s_bits + y * stride;
        const uint32_t sum = sumOf(row, stride);
        if (!all && sum == s_rowSum[y]) continue;
        s_rowSum[y] = sum;
        any = true;
        if (s_colour) {                           // the label in a colour of its own, the writing in white
            s_dev->drawBitmap(0, y, row, TOP_TINT_X, 1, tint, paper);
            s_dev->drawBitmap(TOP_TINT_X, y, row + TOP_TINT_X / 8, w - TOP_TINT_X, 1, ink, paper);
            vTaskDelay(1);                        // (each row goes down the wire as it is drawn: others get a turn)
        } else {
            s_dev->drawBitmap(0, y, row, w, 1, (uint16_t)0xFFFF, paper);
        }
    }
    s_dev->endWrite();
    if (any) s_dev->display();
}

// Core 0, below the task that draws the game and makes its sound: twice a
// second (or when a cart is named) it draws what there is to show, and sends
// what changed. Sending takes its time (I2C); nobody waits for it.
void task(void *)
{
    top_state_t &s = *s_state;
    uint32_t since = millis();
    uint16_t tint = top_palette[7];
    bool all = true;
    strlcpy(s.version, cfg::VERSION, sizeof s.version);
    s.battery = -1;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
        xSemaphoreTake(s_lock, portMAX_DELAY);
        if (s_next->fresh) {
            s_next->fresh = false;
            if (s_next->inGame && !s.in_game) since = millis();
            memcpy(s.title, s_next->title, sizeof s.title);
            memcpy(s.art, s_next->art, sizeof s.art);
            s.has_art = true;
            s.in_game = s_next->inGame;
            if (tint != top_palette[s_next->tint & 31]) { tint = top_palette[s_next->tint & 31]; all = true; }
        }
        xSemaphoreGive(s_lock);
        if (s_flipNow) {
            s_flipNow = false;
            s_dev->setRotation(s_dev->getRotation() ^ 2);
            all = true;
        }
        s.minutes = s.in_game ? (int16_t)((millis() - since) / 60000u) : 0;
        s.volume = board::volume();
        s.pad = pad::ready();
        s.tilt = s.in_game && board::tiltOn();
        s.battery = (int8_t)board::batteryRecent();
        top_draw(&s, s_layout, s_bits);
        send(tint, all);
        all = false;
        vTaskDelay(pdMS_TO_TICKS(30));            // (however fast carts are named, never one picture after another without a pause)
    }
}

}  // namespace

bool there() { return s_dev != nullptr; }
uint8_t kind() { return s_kind; }

uint8_t next()
{
    s_kind = (uint8_t)((s_kind + 1) % KINDS);
    Preferences p;
    p.begin("pico8", false);
    p.putUChar("top", s_kind);
    p.end();
    return s_kind;
}

void flip()
{
    if (!s_dev) return;
    s_flip = !s_flip;
    Preferences p;
    p.begin("pico8", false);
    p.putBool("topFlip", s_flip);
    p.end();
    s_flipNow = true;
    xTaskNotifyGive(s_task);
}

void show(const char *title, const uint8_t *label, bool inGame)
{
    if (!s_dev) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    top_title(s_next->title, title);
    s_next->tint = (uint8_t)(label ? top_art(label, 128, s_next->art) : top_art(BRAND_EMBLEM, BRAND_EMBLEM_W, s_next->art));
    if (!label) s_next->tint = 14;                // (the emblem: Card-8's pink)
    s_next->inGame = inGame;
    s_next->fresh = true;
    xSemaphoreGive(s_lock);
    xTaskNotifyGive(s_task);
}

void begin(int port, int sda, int scl)
{
    Preferences p;
    p.begin("pico8", true);
    s_kind = p.getUChar("top", AUTO);
    s_flip = p.getBool("topFlip", false);
    p.end();
    if (s_kind >= KINDS) s_kind = AUTO;
    if (s_kind == OFF || sda < 0 || scl < 0 || port < 0) return;

    // who answers, and so what it is taken for
    if (!lgfx::i2c::init(port, sda, scl).has_value()) return;
    const bool at3C = answers(port, 0x3C), at3D = answers(port, 0x3D), at3E = answers(port, 0x3E);
    int addr = 0;
    s_is = s_kind;
    if (s_kind == AUTO) {
        if (at3E) { s_is = UNIT_LCD; addr = 0x3E; }
        else if (at3D) { s_is = UNIT_GLASS; addr = 0x3D; }
        else if (at3C) { s_is = guess(port); addr = 0x3C; }
    } else if (s_kind == UNIT_LCD) {
        addr = at3E ? 0x3E : 0;
    } else if (s_kind == UNIT_GLASS) {
        addr = at3D ? 0x3D : 0;
    } else {
        addr = at3C ? 0x3C : at3D ? 0x3D : 0;     // (plain modules can be set to either)
    }
    if (!addr) return;                            // nothing there: nothing taken

    lgfx::LGFX_Device *dev = make(s_is, port, sda, scl, addr);
    bool ok = dev && dev->init();
    if (!ok && s_kind == AUTO && s_is == UNIT_GLASS) {   // no Glass would start there: a plain OLED set to 0x3D, then
        delete dev;
        s_is = OLED_128x64;
        dev = make(s_is, port, sda, scl, addr);
        ok = dev && dev->init();
    }
    if (!ok) {
        delete dev;
        return;
    }
    if (s_is == OLED_128x32 || s_is == OLED_SH1106) static_cast<PlainOled *>(dev)->settle(s_is);
    if (dev->width() < dev->height()) dev->setRotation(dev->getRotation() ^ 1);   // lying on its side
    if (s_flip) dev->setRotation(dev->getRotation() ^ 2);
    dev->setBrightness(160);
    s_colour = s_is == UNIT_LCD;
    s_layout = dev->width() >= 240 ? TOP_240x135 : dev->width() < 128 ? TOP_72x40 : dev->height() < 64 ? TOP_128x32 : TOP_128x64;

    const int h = top_height(s_layout);
    s_bits = (uint8_t *)malloc((size_t)(top_stride(s_layout) * h));
    s_rowSum = (uint32_t *)calloc((size_t)h, sizeof(uint32_t));
    s_next = (Next *)calloc(1, sizeof(Next));
    s_state = (top_state_t *)calloc(1, sizeof(top_state_t));
    s_lock = xSemaphoreCreateMutex();
    if (!s_bits || !s_rowSum || !s_next || !s_state || !s_lock) return;
    top_art(BRAND_EMBLEM, BRAND_EMBLEM_W, s_next->art);  // until a cart is named: Card-8 itself
    s_next->tint = 14;
    s_next->fresh = true;
    s_dev = dev;                                  // (from here on there is one: show() and flip() reach the task)
    if (xTaskCreatePinnedToCore(task, "top", 4096, nullptr, 1, &s_task, 0) != pdPASS) s_dev = nullptr;
}

}  // namespace top
