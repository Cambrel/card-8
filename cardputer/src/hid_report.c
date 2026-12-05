/* hid_report.c — see hid_report.h. */
#include "hid_report.h"

#include <string.h>

enum { PAGE_DESKTOP = 0x01, PAGE_KEYS = 0x07, PAGE_BUTTONS = 0x09 };
enum { KIND_OTHER, KIND_PAD, KIND_KEYBOARD };   /* what the collection we are in describes */
#define MAX_USAGES 24

/* What a key is to us (0: nothing). Usage numbers are the USB keyboard page's. */
static uint8_t key_means(uint8_t usage, int keys)
{
    switch (usage) {
    case 0x50: return HID_LEFT;
    case 0x4F: return HID_RIGHT;
    case 0x52: return HID_UP;
    case 0x51: return HID_DOWN;
    }
    if (keys == HID_KEYS_STEAM) {
        switch (usage) {
        case 0x28: return HID_O;                    /* A sends Enter */
        case 0x29: return HID_X;                    /* B (and Start) send Esc */
        case 0x2B: return HID_START;                /* Back sends Tab */
        }
        return 0;
    }
    switch (usage) {
    case 0x1D: case 0x06: case 0x11: return HID_O;  /* z c n */
    case 0x1B: case 0x19: case 0x10: return HID_X;  /* x v m */
    case 0x28: case 0x13: return HID_START;         /* enter, p */
    case 0x29: return HID_BACK;                     /* esc */
    }
    return 0;
}

static bool key_of_ours(uint8_t usage)
{
    return key_means(usage, HID_KEYS_PLAIN) || key_means(usage, HID_KEYS_STEAM);
}

static hid_report_t *report_for(hid_map_t *m, uint8_t id)
{
    for (int i = 0; i < m->n; i++)
        if (m->r[i].id == id) return &m->r[i];
    if (m->n >= HID_MAX_REPORTS) return NULL;
    hid_report_t *r = &m->r[m->n++];
    memset(r, 0, sizeof *r);
    r->id = id;
    r->x.bit = r->y.bit = r->hat.bit = r->keys_bit = HID_NONE;
    for (int i = 0; i < 4; i++) r->dpad[i] = HID_NONE;
    for (int i = 0; i < HID_MAX_BUTTONS; i++) r->button[i] = HID_NONE;
    return r;
}

typedef struct {
    uint16_t page;
    int32_t lmin, lmax;
    uint32_t lmax_raw;          /* as written: "25 ff" is 255 when the minimum is 0 */
    uint32_t size, count;
    uint8_t id;
} globals_t;

typedef struct {
    uint32_t usage[MAX_USAGES];  /* page in the upper half when the item gave one */
    int n;
    uint32_t min, max;
    bool range;
} locals_t;

static void set_field(hid_field_t *f, uint16_t bit, const globals_t *g)
{
    if (f->bit != HID_NONE || g->size == 0 || g->size > 32) return;   /* the first one counts */
    f->bit = bit;
    f->size = (uint8_t)g->size;
    f->lmin = g->lmin;
    f->lmax = g->lmin >= 0 && g->lmax < g->lmin ? (int32_t)g->lmax_raw : g->lmax;
}

/* An Input item: count fields of size bits each, at the end of report g->id. */
static void input(hid_map_t *m, const globals_t *g, const locals_t *l, uint32_t flags, int kind)
{
    hid_report_t *r = report_for(m, g->id);
    if (!r) return;
    const uint32_t total = g->size * g->count;
    if (g->size > 32 || g->count > 1024 || r->bits + total > 0xFFF0) { r->bits = 0xFFF0; return; }   /* nonsense: nothing more of it */
    const uint16_t base = r->bits;
    r->bits = (uint16_t)(base + total);
    if ((flags & 1) || kind == KIND_OTHER) return;      /* padding; or a mouse's, a volume key's... */

    if (!(flags & 2)) {                                 /* an array: a keyboard's list of the keys held */
        uint32_t u = l->n ? l->usage[0] : l->range ? l->min : 0;
        uint16_t page = (u >> 16) ? (uint16_t)(u >> 16) : g->page;
        if (kind == KIND_KEYBOARD && page == PAGE_KEYS && g->size == 8 && r->keys_bit == HID_NONE) {
            r->keys_bit = base;
            r->keys_count = (uint8_t)(g->count > 16 ? 16 : g->count);
            r->keyboard = true;
        }
        return;
    }
    for (uint32_t i = 0; i < g->count; i++) {
        uint32_t u = 0;
        if (l->n) u = l->usage[i < (uint32_t)l->n ? i : (uint32_t)l->n - 1];
        else if (l->range) u = l->min + i <= l->max ? l->min + i : l->max;
        const uint16_t page = (u >> 16) ? (uint16_t)(u >> 16) : g->page;
        const uint16_t usage = (uint16_t)u;
        const uint16_t bit = (uint16_t)(base + i * g->size);
        if (kind == KIND_PAD) {
            if (page == PAGE_DESKTOP) {
                if (usage == 0x30) { set_field(&r->x, bit, g); r->pad = true; }
                else if (usage == 0x31) { set_field(&r->y, bit, g); r->pad = true; }
                else if (usage == 0x39) { set_field(&r->hat, bit, g); r->pad = true; }
                else if (usage >= 0x90 && usage <= 0x93 && g->size == 1) { r->dpad[usage - 0x90] = bit; r->pad = true; }
            } else if (page == PAGE_BUTTONS && usage >= 1 && usage <= HID_MAX_BUTTONS && g->size == 1) {
                if (r->button[usage - 1] == HID_NONE) r->button[usage - 1] = bit;
                if (usage > r->buttons) r->buttons = (uint8_t)usage;
                r->pad = true;
            }
        } else if (page == PAGE_KEYS && g->size == 1 && usage < 0xE0 && key_of_ours((uint8_t)usage)
                   && r->keybits < HID_MAX_KEYBITS) {    /* a keyboard with a bit for every key */
            r->keybit[r->keybits].bit = bit;
            r->keybit[r->keybits].usage = (uint8_t)usage;
            r->keybits++;
            r->keyboard = true;
        }
    }
}

bool hid_parse(const uint8_t *d, size_t len, hid_map_t *m)
{
    globals_t g, stack[2];
    locals_t l;
    int sp = 0, depth = 0, kind = KIND_OTHER;
    memset(m, 0, sizeof *m);
    memset(&g, 0, sizeof g);
    memset(&l, 0, sizeof l);

    size_t i = 0;
    while (i < len) {
        const uint8_t b = d[i++];
        if (b == 0xFE) {                                 /* a long item: its length follows */
            if (i + 2 > len) break;
            i += 2 + (size_t)d[i];
            continue;
        }
        int n = b & 3;
        if (n == 3) n = 4;
        if (i + (size_t)n > len) break;
        uint32_t u = 0;
        for (int k = 0; k < n; k++) u |= (uint32_t)d[i + k] << (8 * k);
        const int32_t s = n == 1 ? (int8_t)u : n == 2 ? (int16_t)u : (int32_t)u;
        i += (size_t)n;

        switch (b & 0xFC) {
        /* global: stays until changed */
        case 0x04: g.page = (uint16_t)u; break;
        case 0x14: g.lmin = s; break;
        case 0x24: g.lmax = s; g.lmax_raw = u; break;
        case 0x74: g.size = u; break;
        case 0x84: g.id = (uint8_t)u; break;
        case 0x94: g.count = u; break;
        case 0xA4: if (sp < 2) stack[sp++] = g; break;
        case 0xB4: if (sp > 0) g = stack[--sp]; break;
        /* local: for the next main item only */
        case 0x08: if (l.n < MAX_USAGES) l.usage[l.n++] = u; break;   /* (4 bytes: the page is in it) */
        case 0x18: l.min = u; l.range = true; break;
        case 0x28: l.max = u; l.range = true; break;
        /* main */
        case 0xA0:                                       /* a collection: the outermost says what this is */
            if (depth == 0) {
                uint32_t us = l.n ? l.usage[l.n - 1] : 0;
                uint16_t page = (us >> 16) ? (uint16_t)(us >> 16) : g.page;
                uint16_t usage = (uint16_t)us;
                kind = page != PAGE_DESKTOP ? KIND_OTHER
                     : usage == 0x04 || usage == 0x05 || usage == 0x08 ? KIND_PAD      /* joystick, gamepad, multi-axis */
                     : usage == 0x06 || usage == 0x07 ? KIND_KEYBOARD                  /* keyboard, keypad */
                     : KIND_OTHER;
            }
            depth++;
            memset(&l, 0, sizeof l);
            break;
        case 0xC0:
            if (depth > 0 && --depth == 0) kind = KIND_OTHER;
            memset(&l, 0, sizeof l);
            break;
        case 0x80:
            input(m, &g, &l, u, kind);
            memset(&l, 0, sizeof l);
            break;
        case 0x90: case 0xB0:                            /* what it takes from us: not our business */
            memset(&l, 0, sizeof l);
            break;
        default:
            break;
        }
    }
    for (int k = 0; k < m->n; k++)
        if (m->r[k].pad || m->r[k].keyboard) return true;
    return false;
}

static const hid_report_t *find(const hid_map_t *m, uint8_t id)
{
    for (int i = 0; i < m->n; i++)
        if (m->r[i].id == id) return &m->r[i];
    return NULL;
}

bool hid_wants(const hid_map_t *m, uint8_t id)
{
    const hid_report_t *r = find(m, id);
    return r && (r->pad || r->keyboard);
}

/* size bits at bit (false: the report is too short to have them) */
static bool bits_at(const uint8_t *d, size_t len, uint16_t bit, uint8_t size, uint32_t *out)
{
    if (bit == HID_NONE || size == 0 || size > 32 || (size_t)bit + size > len * 8) return false;
    uint64_t v = 0;
    const size_t first = bit / 8, last = (bit + size - 1) / 8;
    for (size_t k = first; k <= last; k++) v |= (uint64_t)d[k] << (8 * (k - first));
    v >>= bit % 8;
    *out = size == 32 ? (uint32_t)v : (uint32_t)(v & ((1ull << size) - 1));
    return true;
}

static bool value_at(const uint8_t *d, size_t len, const hid_field_t *f, int64_t *out)
{
    uint32_t raw;
    if (!bits_at(d, len, f->bit, f->size, &raw)) return false;
    if (f->lmin < 0 && f->size < 32 && (raw >> (f->size - 1)) & 1) *out = (int64_t)raw - ((int64_t)1 << f->size);
    else if (f->lmin < 0) *out = (int32_t)raw;
    else *out = raw;
    return true;
}

static bool bit_set(const uint8_t *d, size_t len, uint16_t bit)
{
    uint32_t v;
    return bits_at(d, len, bit, 1, &v) && v;
}

/* A stick's axis: -1 past half way to its low end, +1 past half way to its high end. */
static int lean(const uint8_t *d, size_t len, const hid_field_t *f)
{
    int64_t v;
    if (!value_at(d, len, f, &v)) return 0;
    const int64_t span = (int64_t)f->lmax - f->lmin;
    if (span <= 0 || v < f->lmin || v > f->lmax) return 0;
    if ((v - f->lmin) * 4 < span) return -1;
    if ((v - f->lmin) * 4 > span * 3) return 1;
    return 0;
}

uint8_t hid_decode(const hid_map_t *m, uint8_t id, const uint8_t *d, size_t len, int keys)
{
    const hid_report_t *r = find(m, id);
    uint8_t out = 0;
    if (!r || !d) return 0;

    if (r->pad) {
        int a = lean(d, len, &r->x);
        if (a < 0) out |= HID_LEFT; else if (a > 0) out |= HID_RIGHT;
        a = lean(d, len, &r->y);                         /* (down is the high end) */
        if (a < 0) out |= HID_UP; else if (a > 0) out |= HID_DOWN;

        int64_t h;
        if (value_at(d, len, &r->hat, &h) && h >= r->hat.lmin && h <= r->hat.lmax) {
            /* clockwise from up; a value outside its range is "nothing held" */
            static const uint8_t EIGHT[8] = {HID_UP, HID_UP | HID_RIGHT, HID_RIGHT, HID_RIGHT | HID_DOWN,
                                             HID_DOWN, HID_DOWN | HID_LEFT, HID_LEFT, HID_LEFT | HID_UP};
            const int64_t k = h - r->hat.lmin, ways = (int64_t)r->hat.lmax - r->hat.lmin + 1;
            if (ways == 8) out |= EIGHT[k];
            else if (ways == 4) out |= EIGHT[k * 2];
        }
        if (bit_set(d, len, r->dpad[0])) out |= HID_UP;
        if (bit_set(d, len, r->dpad[1])) out |= HID_DOWN;
        if (bit_set(d, len, r->dpad[2])) out |= HID_RIGHT;
        if (bit_set(d, len, r->dpad[3])) out |= HID_LEFT;

        /* Two ways pads number their buttons. With 13 or more, as Android names
         * them: A B (C) X Y (Z) L1 R1 L2 R2 Select Start. With fewer, in a row:
         * A B X Y L1 R1, then Start as 8 (Xbox's old way) or 10 (PlayStation's).
         * As PICO-8 itself has it: A and Y are O, B and X are X. */
#define BTN(n) bit_set(d, len, r->button[(n) - 1])
        if (r->buttons >= 13) {
            if (BTN(1) || BTN(5)) out |= HID_O;
            if (BTN(2) || BTN(4)) out |= HID_X;
            if (BTN(12)) out |= HID_START;
        } else {
            if (BTN(1) || BTN(4)) out |= HID_O;
            if (BTN(2) || BTN(3)) out |= HID_X;
            if (BTN(8) || BTN(10)) out |= HID_START;
        }
#undef BTN
    }

    if (r->keyboard) {
        for (int k = 0; k < r->keys_count; k++) {
            uint32_t u;
            if (bits_at(d, len, (uint16_t)(r->keys_bit + 8 * k), 8, &u)) out |= key_means((uint8_t)u, keys);
        }
        for (int k = 0; k < r->keybits; k++)
            if (bit_set(d, len, r->keybit[k].bit)) out |= key_means(r->keybit[k].usage, keys);
    }
    return out;
}
