/* pad_test.c — the Bluetooth pad's report reader (cardputer/src/hid_report.c) on a PC.
 *   gcc -O1 -g -fsanitize=address,undefined -I ../../cardputer/src pad_test.c ../../cardputer/src/hid_report.c -o pad_test && ./pad_test
 * The first three report maps are what real controllers send, as dumped from
 * the devices and listed in xpadneo's documentation (docs/descriptors:
 * xbxs.md, xb1s_linux.md, xbe2_ble.md); the rest are written here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hid_report.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("  FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static size_t hex(const char *s, uint8_t *out, size_t max)
{
    size_t n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\n') s++;
        if (!s[0] || !s[1]) break;
        unsigned v;
        sscanf(s, "%2x", &v);
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

/* Xbox Series X|S controller (045E:0B13) over Bluetooth: 283 bytes */
static const char XBXS[] =
    "05 01 09 05 a1 01 85 01 09 01 a1 00 09 30 09 31 15 00 27 ff"
    "ff 00 00 95 02 75 10 81 02 c0 09 01 a1 00 09 32 09 35 15 00"
    "27 ff ff 00 00 95 02 75 10 81 02 c0 05 02 09 c5 15 00 26 ff"
    "03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03 05 02 09"
    "c4 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01"
    "81 03 05 01 09 39 15 01 25 08 35 00 46 3b 01 66 14 00 75 04"
    "95 01 81 42 75 04 95 01 15 00 25 00 35 00 45 00 65 00 81 03"
    "05 09 19 01 29 0f 15 00 25 01 75 01 95 0f 81 02 15 00 25 00"
    "75 01 95 01 81 03 05 0c 0a b2 00 15 00 25 01 95 01 75 01 81"
    "02 15 00 25 00 75 07 95 01 81 03 05 0f 09 21 85 03 a1 02 09"
    "97 15 00 25 01 75 04 95 01 91 02 15 00 25 00 75 04 95 01 91"
    "03 09 70 15 00 25 64 75 08 95 04 91 02 09 50 66 01 10 55 0e"
    "15 00 26 ff 00 75 08 95 01 91 02 09 a7 15 00 26 ff 00 75 08"
    "95 01 91 02 65 00 55 00 09 7c 15 00 26 ff 00 75 08 95 01 91"
    "02 c0 c0";

/* Xbox One S controller (045E:02FD) over Bluetooth: 335 bytes */
static const char XB1S[] =
    "05 01 09 05 a1 01 85 01 09 01 a1 00 09 30 09 31 15 00 27 ff"
    "ff 00 00 95 02 75 10 81 02 c0 09 01 a1 00 09 32 09 35 15 00"
    "27 ff ff 00 00 95 02 75 10 81 02 c0 05 02 09 c5 15 00 26 ff"
    "03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03 05 02 09"
    "c4 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01"
    "81 03 05 01 09 39 15 01 25 08 35 00 46 3b 01 66 14 00 75 04"
    "95 01 81 42 75 04 95 01 15 00 25 00 35 00 45 00 65 00 81 03"
    "05 09 19 01 29 0f 15 00 25 01 75 01 95 0f 81 02 15 00 25 00"
    "75 01 95 01 81 03 05 0c 0a 24 02 15 00 25 01 95 01 75 01 81"
    "02 15 00 25 00 75 07 95 01 81 03 05 0c 09 01 85 02 a1 01 05"
    "0c 0a 23 02 15 00 25 01 95 01 75 01 81 02 15 00 25 00 75 07"
    "95 01 81 03 c0 05 0f 09 21 85 03 a1 02 09 97 15 00 25 01 75"
    "04 95 01 91 02 15 00 25 00 75 04 95 01 91 03 09 70 15 00 25"
    "64 75 08 95 04 91 02 09 50 66 01 10 55 0e 15 00 26 ff 00 75"
    "08 95 01 91 02 09 a7 15 00 26 ff 00 75 08 95 01 91 02 65 00"
    "55 00 09 7c 15 00 26 ff 00 75 08 95 01 91 02 c0 05 06 09 20"
    "85 04 15 00 26 ff 00 75 08 95 01 81 02 c0 00";

/* Xbox Elite Series 2 (045E:0B22) over Bluetooth LE, firmware 5.23: 464 bytes.
 * A pad (report 1) and a keyboard (report 5) in one device. */
static const char XBE2[] =
    "05 01 09 05 a1 01 85 01 09 01 a1 00 09 30 09 31 15 00 27 ff ff 00 00 95 02 75 10 81 02 c0 09 01"
    "a1 00 09 32 09 35 15 00 27 ff ff 00 00 95 02 75 10 81 02 c0 05 02 09 c5 15 00 26 ff 03 95 01 75"
    "0a 81 02 15 00 25 00 75 06 95 01 81 03 05 02 09 c4 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00"
    "75 06 95 01 81 03 05 01 09 39 15 01 25 08 35 00 46 3b 01 66 14 00 75 04 95 01 81 42 75 04 95 01"
    "15 00 25 00 35 00 45 00 65 00 81 03 05 09 19 01 29 0f 15 00 25 01 75 01 95 0f 81 02 15 00 25 00"
    "75 01 95 01 81 03 05 0c 0a b2 00 15 00 25 01 95 01 75 01 81 02 15 00 25 00 75 07 95 01 81 03 05"
    "0c 09 01 a1 01 0a 85 00 15 00 26 ff 00 95 01 75 08 81 02 0a 99 00 15 00 26 ff 00 95 01 75 04 81"
    "02 15 00 25 00 95 01 75 04 81 03 0a 81 00 15 00 26 ff 00 95 01 75 04 81 02 15 00 25 00 95 01 75"
    "04 81 03 c0 05 0f 09 21 85 03 a1 02 09 97 15 00 25 01 75 04 95 01 91 02 15 00 25 00 75 04 95 01"
    "91 03 09 70 15 00 25 64 75 08 95 04 91 02 09 50 66 01 10 55 0e 15 00 26 ff 00 75 08 95 01 91 02"
    "09 a7 15 00 26 ff 00 75 08 95 01 91 02 65 00 55 00 09 7c 15 00 26 ff 00 75 08 95 01 91 02 c0 05"
    "0c 09 01 85 0c a1 01 0a 9e 00 15 00 26 ff 00 95 01 75 08 81 02 0a a1 00 15 00 26 ff 00 95 01 75"
    "08 81 02 0a a2 00 15 00 26 ff 00 95 01 75 08 81 02 0a a3 00 15 00 26 ff 00 95 01 75 08 81 02 c0"
    "c0 05 01 09 06 a1 01 85 05 05 07 19 e0 29 e7 15 00 25 01 75 01 95 08 81 02 95 01 75 08 81 03 95"
    "06 75 08 15 00 25 65 05 07 19 00 29 65 81 00 c0";

/* the keyboard every keyboard can be (HID 1.11, appendix B.1): no report id */
static const char KEYBOARD[] =
    "05 01 09 06 a1 01 05 07 19 e0 29 e7 15 00 25 01 75 01 95 08 81 02 95 01 75 08 81 01 95 05 75 01"
    "05 08 19 01 29 05 91 02 95 01 75 03 91 01 95 06 75 08 15 00 25 65 05 07 19 00 29 65 81 00 c0";

/* a plain pad: X and Y as a byte each, a hat 0..7, ten buttons in a row */
static const char PLAIN[] =
    "05 01 09 05 a1 01 15 00 26 ff 00 75 08 95 02 09 30 09 31 81 02"
    "05 01 09 39 15 00 25 07 75 04 95 01 81 42 75 04 95 01 81 03"
    "05 09 19 01 29 0a 15 00 25 01 75 01 95 0a 81 02 75 06 95 01 81 03 c0";

/* a pad whose d-pad is four buttons of its own, and whose stick is signed */
static const char DPAD[] =
    "05 01 09 05 a1 01 05 01 09 90 09 91 09 92 09 93 15 00 25 01 75 01 95 04 81 02 75 04 95 01 81 03"
    "09 30 09 31 15 81 25 7f 75 08 95 02 81 02"
    "05 09 19 01 29 08 15 00 25 01 75 01 95 08 81 02 c0";

/* a mouse: none of it is ours (its X and Y are not a stick, its buttons not a pad's) */
static const char MOUSE[] =
    "05 01 09 02 a1 01 09 01 a1 00 05 09 19 01 29 03 15 00 25 01 95 03 75 01 81 02 95 01 75 05 81 01"
    "05 01 09 30 09 31 15 81 25 7f 75 08 95 02 81 06 c0 c0";

static uint8_t buf[600];
static hid_map_t map;

static uint8_t xbox(uint16_t x, uint16_t y, uint8_t hat, uint16_t buttons)
{
    uint8_t r[16] = {0};
    r[0] = x & 255; r[1] = x >> 8; r[2] = y & 255; r[3] = y >> 8;
    r[4] = 0x00; r[5] = 0x80; r[6] = 0x00; r[7] = 0x80;
    r[12] = hat; r[13] = buttons & 255; r[14] = buttons >> 8;
    return hid_decode(&map, 1, r, sizeof r, HID_KEYS_PLAIN);
}
#define BTN(n) (1u << ((n) - 1))

static void xbox_checks(void)
{
    const uint16_t C = 0x8000;
    CHECK(hid_wants(&map, 1));
    CHECK(!hid_wants(&map, 3));                 /* (what it takes from us: rumble) */
    CHECK(map.r[0].x.bit == 0 && map.r[0].x.size == 16 && map.r[0].x.lmax == 65535);
    CHECK(map.r[0].y.bit == 16);
    CHECK(map.r[0].hat.bit == 96 && map.r[0].hat.size == 4 && map.r[0].hat.lmin == 1 && map.r[0].hat.lmax == 8);
    CHECK(map.r[0].button[0] == 104 && map.r[0].button[14] == 118 && map.r[0].buttons == 15);
    CHECK(xbox(C, C, 0, 0) == 0);
    CHECK(xbox(C, C, 1, 0) == HID_UP);
    CHECK(xbox(C, C, 2, 0) == (HID_UP | HID_RIGHT));
    CHECK(xbox(C, C, 3, 0) == HID_RIGHT);
    CHECK(xbox(C, C, 4, 0) == (HID_RIGHT | HID_DOWN));
    CHECK(xbox(C, C, 5, 0) == HID_DOWN);
    CHECK(xbox(C, C, 6, 0) == (HID_DOWN | HID_LEFT));
    CHECK(xbox(C, C, 7, 0) == HID_LEFT);
    CHECK(xbox(C, C, 8, 0) == (HID_LEFT | HID_UP));
    CHECK(xbox(0, C, 0, 0) == HID_LEFT);
    CHECK(xbox(65535, C, 0, 0) == HID_RIGHT);
    CHECK(xbox(C, 0, 0, 0) == HID_UP);
    CHECK(xbox(C, 65535, 0, 0) == HID_DOWN);
    CHECK(xbox(C + 9000, C - 9000, 0, 0) == 0);            /* a stick not quite at rest */
    CHECK(xbox(C, C, 0, BTN(1)) == HID_O);                 /* A */
    CHECK(xbox(C, C, 0, BTN(2)) == HID_X);                 /* B */
    CHECK(xbox(C, C, 0, BTN(4)) == HID_X);                 /* X */
    CHECK(xbox(C, C, 0, BTN(5)) == HID_O);                 /* Y */
    CHECK(xbox(C, C, 0, BTN(12)) == HID_START);            /* Menu */
    CHECK(xbox(C, C, 0, BTN(7) | BTN(8) | BTN(11) | BTN(13) | BTN(14) | BTN(15)) == 0);   /* shoulders, View, Xbox, sticks */
    CHECK(xbox(0, 65535, 0, BTN(1) | BTN(2)) == (HID_LEFT | HID_DOWN | HID_O | HID_X));
}

int main(void)
{
    size_t n;

    printf("Xbox Series X|S\n");
    n = hex(XBXS, buf, sizeof buf);
    CHECK(n == 283);
    CHECK(hid_parse(buf, n, &map));
    CHECK(map.r[0].bits == 128);
    xbox_checks();
    {   /* a report the controller really sent (Menu held, sticks at rest) */
        uint8_t r[16];
        CHECK(hex("eb7e5f80eb7f85800000000000000800", r, 16) == 16);
        CHECK(hid_decode(&map, 1, r, 16, HID_KEYS_PLAIN) == HID_START);
        CHECK(hex("eb7e5f80eb7f85800000000000000400", r, 16) == 16);   /* View: nothing of ours */
        CHECK(hid_decode(&map, 1, r, 16, HID_KEYS_PLAIN) == 0);
        CHECK(hid_decode(&map, 1, r, 3, HID_KEYS_PLAIN) == 0);        /* cut short: nothing, and no reading past it */
        CHECK(hid_decode(&map, 9, r, 16, HID_KEYS_PLAIN) == 0);       /* a report it never described */
    }

    printf("Xbox One S\n");
    n = hex(XB1S, buf, sizeof buf);
    CHECK(n == 335);
    CHECK(hid_parse(buf, n, &map));
    xbox_checks();
    CHECK(!hid_wants(&map, 2) && !hid_wants(&map, 4));

    printf("Xbox Elite Series 2 (a pad and a keyboard in one)\n");
    n = hex(XBE2, buf, sizeof buf);
    CHECK(n == 464);
    CHECK(hid_parse(buf, n, &map));
    xbox_checks();
    CHECK(hid_wants(&map, 5) && !hid_wants(&map, 0x0c));
    {
        uint8_t k[8] = {0, 0, 0x52, 0x1b, 0, 0, 0, 0};                  /* up and x */
        CHECK(hid_decode(&map, 5, k, 8, HID_KEYS_PLAIN) == (HID_UP | HID_X));
    }

    printf("a keyboard\n");
    n = hex(KEYBOARD, buf, sizeof buf);
    CHECK(n == 63);
    CHECK(hid_parse(buf, n, &map));
    CHECK(hid_wants(&map, 0) && map.r[0].keys_bit == 16 && map.r[0].keys_count == 6);
    {
        uint8_t k[8] = {0};
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_PLAIN) == 0);
        k[2] = 0x50; k[3] = 0x1d;                                       /* left, z */
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_PLAIN) == (HID_LEFT | HID_O));
        k[2] = 0x4f; k[3] = 0x51; k[4] = 0x19; k[5] = 0x28;            /* right, down, v, enter */
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_PLAIN) == (HID_RIGHT | HID_DOWN | HID_X | HID_START));
        memset(k, 0, 8); k[2] = 0x29;                                   /* esc */
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_PLAIN) == HID_BACK);
        k[0] = 0xff; k[2] = 0x04;                                       /* every modifier, and "a": not ours */
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_PLAIN) == 0);
        /* a Steam Controller without Steam: A is Enter, B is Esc, Back is Tab, the stick is the arrows */
        memset(k, 0, 8); k[2] = 0x28; k[3] = 0x52;
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_STEAM) == (HID_O | HID_UP));
        k[2] = 0x29; k[3] = 0x2b;
        CHECK(hid_decode(&map, 0, k, 8, HID_KEYS_STEAM) == (HID_X | HID_START));
    }

    printf("a plain pad (ten buttons in a row, hat from 0)\n");
    n = hex(PLAIN, buf, sizeof buf);
    CHECK(hid_parse(buf, n, &map));
    CHECK(map.r[0].bits == 40 && map.r[0].buttons == 10);
    {
        uint8_t r[5] = {0x80, 0x80, 0x0f, 0, 0};                        /* at rest (hat 15: nothing) */
        CHECK(hid_decode(&map, 0, r, 5, 0) == 0);
        r[2] = 0x00; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_UP);
        r[2] = 0x06; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_LEFT);
        r[2] = 0x08; CHECK(hid_decode(&map, 0, r, 5, 0) == 0);          /* 8: outside 0..7 */
        r[2] = 0x0f;
        r[0] = 0x00; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_LEFT);
        r[0] = 0xff; r[1] = 0xff; CHECK(hid_decode(&map, 0, r, 5, 0) == (HID_RIGHT | HID_DOWN));
        r[0] = r[1] = 0x80;
        r[3] = 0x01; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_O);      /* 1: A */
        r[3] = 0x02; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_X);      /* 2: B */
        r[3] = 0x04; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_X);      /* 3: X */
        r[3] = 0x08; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_O);      /* 4: Y */
        r[3] = 0x30; CHECK(hid_decode(&map, 0, r, 5, 0) == 0);          /* 5, 6: shoulders */
        r[3] = 0x80; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_START);  /* 8 */
        r[3] = 0; r[4] = 0x02; CHECK(hid_decode(&map, 0, r, 5, 0) == HID_START);   /* 10 */
    }

    printf("a pad with a d-pad of four buttons and a signed stick\n");
    n = hex(DPAD, buf, sizeof buf);
    CHECK(hid_parse(buf, n, &map));
    {
        uint8_t r[4] = {0, 0, 0, 0};
        CHECK(hid_decode(&map, 0, r, 4, 0) == 0);
        r[0] = 1; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_UP);
        r[0] = 2; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_DOWN);
        r[0] = 4; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_RIGHT);
        r[0] = 8; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_LEFT);
        r[0] = 0;
        r[1] = 0x81; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_LEFT);   /* -127 */
        r[1] = 0x7f; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_RIGHT);
        r[1] = 0x10; r[2] = 0x90; CHECK(hid_decode(&map, 0, r, 4, 0) == HID_UP);    /* y -112 */
        r[2] = 0xf0; CHECK(hid_decode(&map, 0, r, 4, 0) == 0);          /* y -16: at rest */
    }

    printf("a mouse is not a pad\n");
    n = hex(MOUSE, buf, sizeof buf);
    CHECK(!hid_parse(buf, n, &map));
    {
        uint8_t r[3] = {0x07, 0x7f, 0x7f};
        CHECK(hid_decode(&map, 0, r, 3, 0) == 0);
    }

    printf("damaged and random report maps: read without harm\n");
    CHECK(!hid_parse(NULL, 0, &map));
    n = hex(XBXS, buf, sizeof buf);
    for (size_t cut = 0; cut < n; cut++) {                              /* every way of being cut short */
        hid_parse(buf, cut, &map);
        uint8_t r[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        for (int id = 0; id < 6; id++) hid_decode(&map, (uint8_t)id, r, sizeof r, 0);
    }
    srand(8);
    static const uint8_t ITEMS[] = {0x05, 0x09, 0x15, 0x25, 0x26, 0x27, 0x75, 0x95, 0x81, 0x85, 0xa1, 0xc0, 0x19, 0x29, 0xa4, 0xb4, 0xfe, 0x0b, 0x17, 0x91};
    for (int round = 0; round < 200000; round++) {
        size_t len = (size_t)(rand() % 96);
        uint8_t *d = malloc(len ? len : 1);                             /* its own block: reading past it is caught */
        for (size_t k = 0; k < len; k++) d[k] = rand() % 3 ? ITEMS[rand() % sizeof ITEMS] : (uint8_t)rand();
        hid_parse(d, len, &map);
        size_t rl = (size_t)(rand() % 20);
        uint8_t *r = malloc(rl ? rl : 1);
        for (size_t k = 0; k < rl; k++) r[k] = (uint8_t)rand();
        for (int k = 0; k < map.n; k++) hid_decode(&map, map.r[k].id, r, rl, rand() & 1);
        free(r);
        free(d);
    }
    checks++;

    printf("pad_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
