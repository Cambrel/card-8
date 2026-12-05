/* hid_report.h — what a Bluetooth pad or keyboard says, as PICO-8's buttons.
 *
 * A HID device describes its own reports (the "report map"): where in each
 * report the stick, the d-pad and the buttons are, and how wide. hid_parse()
 * reads that description once; hid_decode() then turns each report the device
 * sends into the buttons held. Nothing here knows any pad by name, and
 * nothing here needs Bluetooth: the PC tests run it (tools/pad_test). */
#ifndef HID_REPORT_H
#define HID_REPORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What is held. */
enum {
    HID_LEFT = 1, HID_RIGHT = 2, HID_UP = 4, HID_DOWN = 8,
    HID_O = 16,         /* a pad's A and Y; a keyboard's Z, C, N */
    HID_X = 32,         /* a pad's B and X; a keyboard's X, V, M */
    HID_START = 64,     /* a pad's Start / Menu; a keyboard's Enter, P */
    HID_BACK = 128,     /* a keyboard's Esc (pads have none: Start's menu has "quit") */
};

/* Keyboards that are really controllers send keys of their own choosing. */
enum {
    HID_KEYS_PLAIN,     /* a keyboard: the keys the Cardputer's own keyboard uses */
    HID_KEYS_STEAM,     /* a Steam Controller without Steam: A is Enter, B is Esc, Back is Tab */
};

#define HID_MAX_REPORTS 6       /* input reports a device may have (the rest are ignored) */
#define HID_MAX_BUTTONS 16
#define HID_MAX_KEYBITS 16      /* keys of ours on a keyboard that sends one bit a key */
#define HID_NONE 0xFFFF

typedef struct {
    uint16_t bit;               /* where in the report (HID_NONE: not there) */
    uint8_t size;               /* bits */
    int32_t lmin, lmax;         /* the values it takes */
} hid_field_t;

typedef struct {
    uint8_t id;                 /* the report's number (0: the device has only one) */
    bool pad, keyboard;         /* something of ours is in it */
    uint16_t bits;              /* its length */
    hid_field_t x, y, hat;
    uint16_t dpad[4];           /* up, down, right, left, as a bit each */
    uint16_t button[HID_MAX_BUTTONS];   /* button 1.. as a bit each */
    uint8_t buttons;            /* the highest button it has */
    uint16_t keys_bit;          /* a keyboard's list of keys held: where, */
    uint8_t keys_count;         /*   how many (a byte each) */
    struct { uint16_t bit; uint8_t usage; } keybit[HID_MAX_KEYBITS];
    uint8_t keybits;
} hid_report_t;

typedef struct {
    hid_report_t r[HID_MAX_REPORTS];
    int n;
} hid_map_t;

/* Reads a report map. True: it has a pad or a keyboard in it. */
bool hid_parse(const uint8_t *desc, size_t len, hid_map_t *map);

/* Report id is one this map can read (a pad's or a keyboard's). */
bool hid_wants(const hid_map_t *map, uint8_t id);

/* One report (without its id byte, as Bluetooth sends it): what is held, HID_*. */
uint8_t hid_decode(const hid_map_t *map, uint8_t id, const uint8_t *data, size_t len, int keys);

#ifdef __cplusplus
}
#endif

#endif
