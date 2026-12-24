/*
 * p8_lean_load.c — reading a cart with little memory, for machines without
 * PSRAM (the P8_PORT build).
 *
 * femto8 reads a whole cart into a 96 KB buffer and decodes a .p8.png into a
 * 131 KB image before taking the 32 KB it needs; on top of that come three
 * more 96 KB buffers. Here the file is read in small pieces instead:
 *   .p8.png  inflated a piece at a time (tinfl, a 32 KB window), unfiltered
 *            one row at a time; each pixel gives one byte of the cart.
 *            About 60 KB while loading.
 *   .p8      read line by line; only the code grows a buffer.
 * The code ends up in one malloc'd string of exactly its length (the caller
 * frees it once Lua has compiled it, with port_tmp_free on a port).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p8_emu.h"
#include "p8_lean_load.h"
#include "pico8.h"
#include "miniz.h"
#ifdef P8_PORT
#include "p8_port.h"
#define TMP_ALLOC(n)      port_tmp_alloc(n)
#define TMP_REALLOC(p, n) port_tmp_realloc(p, n)
#define TMP_FREE(p)       port_tmp_free(p)
#else
#define TMP_ALLOC(n)      TMP_ALLOC(n)
#define TMP_REALLOC(p, n) TMP_REALLOC(p, n)
#define TMP_FREE(p)       TMP_FREE(p)
#endif

void hex_to_bytes(uint8_t *memory, int mem_len, char *str, int str_len, int *write_length);
void read_sfx(uint8_t *dest, int dest_length, uint8_t *src, int read_length, int *write_length);
void read_music(uint8_t *dest, int dest_length, uint8_t *src, int read_length, int *write_length);
void p8_convert_utf8_to_p8scii(uint8_t *buffer, size_t len);

#define CODE_MAX     0x10000          /* PICO-8's limit on code, in characters */
#define ROM_CODE     0x4300           /* the compressed code follows the ROM in a .p8.png */
#define PNG_W        160
#define PNG_H        205

const char *p8_lean_error = "";
uint8_t *p8_lean_window;
extern volatile int p8_start_progress;   /* (p8_emu.h) */
static uint8_t *s_window_lent;

/* the inflater's 32 KB window: p8_lean_window when the caller lent one, else allocated */
static uint8_t *take_window(void)
{
    if (p8_lean_window) {
        s_window_lent = p8_lean_window;
        p8_lean_window = NULL;
        return s_window_lent;
    }
    return TMP_ALLOC(TINFL_LZ_DICT_SIZE);
}

/* p is inside the 32 KB the caller lent */
static int lent_holds(const void *q)
{
    const uint8_t *l = p8_lean_window ? p8_lean_window : s_window_lent;
    return q && l && (const uint8_t *)q >= l && (const uint8_t *)q < l + TINFL_LZ_DICT_SIZE;
}

static void give_window(uint8_t *w)
{
    if (!w) return;
    if (w == s_window_lent) { p8_lean_window = w; s_window_lent = NULL; }
    else TMP_FREE(w);
}

static int fail(const char *why)
{
    p8_lean_error = why;
    return -1;
}

/* ---- .p8.png ------------------------------------------------------------ */

struct png {
    FILE *f;
    uint32_t left;                    /* bytes left in the current IDAT chunk */
    bool ended;                       /* no more IDAT */
    uint8_t in[1024];
    /* rows */
    uint8_t row[1 + PNG_W * 4], prev[PNG_W * 4];
    int pos, y;
    /* where the bytes go */
    uint8_t *rom;
    uint8_t *packed;                  /* the compressed code, 0x3d00 bytes */
    uint8_t *label;
    int need;                         /* bytes of the cart wanted (stop after) */
    /* or straight to files (p8_lean_load_files): the ROM, then the packed code */
    FILE *rom_out, *packed_out;
    const char *packed_path;
    int rom_written, packed_written;
    bool io_failed;
};

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* the next chunk's header; false at the end of the file */
static bool png_chunk(FILE *f, uint32_t *len, char type[5])
{
    uint8_t h[8];
    if (fread(h, 1, 8, f) != 8) return false;
    *len = be32(h);
    memcpy(type, h + 4, 4);
    type[4] = 0;
    return true;
}

/* up to n bytes of the zlib stream, across IDAT chunks */
static size_t png_read(struct png *p, uint8_t *buf, size_t n)
{
    size_t got = 0;
    while (got < n && !p->ended) {
        if (p->left == 0) {
            uint32_t len; char type[5];
            fseek(p->f, 4, SEEK_CUR);                      /* the CRC of the chunk just read */
            for (;;) {
                if (!png_chunk(p->f, &len, type) || !strcmp(type, "IEND")) { p->ended = true; break; }
                if (!strcmp(type, "IDAT")) { p->left = len; break; }
                fseek(p->f, (long)len + 4, SEEK_CUR);
            }
            continue;
        }
        size_t want = n - got < p->left ? n - got : p->left;
        size_t r = fread(buf + got, 1, want, p->f);
        if (r == 0) { p->ended = true; break; }
        got += r;
        p->left -= (uint32_t)r;
    }
    return got;
}

static const uint8_t label_rgb[32][3] = {
    {0, 0, 0}, {28, 40, 80}, {124, 36, 80}, {0, 132, 80}, {168, 80, 52}, {92, 84, 76}, {192, 192, 196}, {252, 240, 232},
    {252, 0, 76}, {252, 160, 0}, {252, 236, 36}, {0, 228, 52}, {40, 172, 252}, {128, 116, 156}, {252, 116, 168}, {252, 204, 168},
    {40, 24, 20}, {16, 28, 52}, {64, 32, 52}, {16, 80, 88}, {116, 44, 40}, {72, 48, 56}, {160, 136, 120}, {240, 236, 124},
    {188, 16, 80}, {252, 108, 36}, {168, 228, 44}, {0, 180, 64}, {4, 88, 180}, {116, 68, 100}, {252, 108, 88}, {252, 156, 128}};

static uint8_t label_colour(const uint8_t *px)
{
    uint8_t r = px[0] & 0xfc, g = px[1] & 0xfc, b = px[2] & 0xfc;
    for (int i = 0; i < 32; i++)
        if (label_rgb[i][0] == r && label_rgb[i][1] == g && label_rgb[i][2] == b) return (uint8_t)i;
    return 0;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* a whole row has arrived: unfilter it and take its bytes */
static int png_row(struct png *p)
{
    uint8_t *r = p->row + 1;
    const uint8_t *u = p->prev;
    const int n = PNG_W * 4;
    switch (p->row[0]) {
    case 0: break;
    case 1: for (int i = 4; i < n; i++) r[i] += r[i - 4]; break;
    case 2: for (int i = 0; i < n; i++) r[i] += u[i]; break;
    case 3: for (int i = 0; i < n; i++) r[i] += ((i >= 4 ? r[i - 4] : 0) + u[i]) >> 1; break;
    case 4: for (int i = 0; i < n; i++) r[i] += paeth(i >= 4 ? r[i - 4] : 0, u[i], i >= 4 ? u[i - 4] : 0); break;
    default: return fail("bad PNG row filter");
    }
    int base = p->y * PNG_W;
    uint8_t bytes[PNG_W];
    for (int x = 0; x < PNG_W; x++) {
        const uint8_t *px = r + x * 4;
        uint8_t b = (uint8_t)((px[3] & 3) << 6 | (px[0] & 3) << 4 | (px[1] & 3) << 2 | (px[2] & 3));
        bytes[x] = b;
        int at = base + x;
        if (at < ROM_CODE) { if (p->rom) p->rom[at] = b; }
        else if (at < 0x8000) { if (p->packed) p->packed[at - ROM_CODE] = b; }
    }
    if (p->rom_out && base < ROM_CODE) {            /* files: the ROM part of this row */
        int n = base + PNG_W <= ROM_CODE ? PNG_W : ROM_CODE - base;
        if (fwrite(bytes, 1, (size_t)n, p->rom_out) != (size_t)n) p->io_failed = true;
        p->rom_written += n;
        if (p->rom_written >= ROM_CODE) {          /* done: one file open at a time beside the cart */
            if (fclose(p->rom_out) != 0) p->io_failed = true;
            p->rom_out = NULL;
        }
    }
    if (p->packed_path && base + PNG_W > ROM_CODE && base < 0x8000) {   /* files: the packed code */
        if (!p->packed_out && !p->io_failed && p->packed_written == 0) {
            p->packed_out = fopen(p->packed_path, "wb");
            if (!p->packed_out) p->io_failed = true;
        }
        if (p->packed_out) {
            int from = base < ROM_CODE ? ROM_CODE - base : 0;
            int to = base + PNG_W <= 0x8000 ? PNG_W : 0x8000 - base;
            if (fwrite(bytes + from, 1, (size_t)(to - from), p->packed_out) != (size_t)(to - from)) p->io_failed = true;
            p->packed_written += to - from;
        }
    }
    if (p->label && p->y >= 24 && p->y < 24 + 128)
        for (int x = 0; x < 128; x++)
            p->label[(p->y - 24) * 128 + x] = label_colour(r + (16 + x) * 4);
    memcpy(p->prev, r, n);
    p->y++;
    p8_start_progress = 40 + p->y * 520 / PNG_H;     /* (a port's loading bar) */
    return 0;
}

static int load_png(FILE *f, uint8_t *rom, char **code, uint8_t *label)
{
    uint8_t sig[8];
    uint32_t len; char type[5];
    if (fread(sig, 1, 8, f) != 8) return fail("cannot read the file");
    if (!png_chunk(f, &len, type) || strcmp(type, "IHDR") || len != 13) return fail("not a PICO-8 cart image");
    uint8_t ih[13];
    if (fread(ih, 1, 13, f) != 13) return fail("cannot read the file");
    if (be32(ih) != PNG_W || be32(ih + 4) != PNG_H || ih[8] != 8 || ih[9] != 6 || ih[12] != 0)
        return fail("not a PICO-8 cart image (wrong size or format)");
    fseek(f, 4, SEEK_CUR);
    for (;;) {                                     /* find the first IDAT */
        if (!png_chunk(f, &len, type)) return fail("no image data");
        if (!strcmp(type, "IDAT")) break;
        fseek(f, (long)len + 4, SEEK_CUR);
    }

    struct png *p = TMP_ALLOC(sizeof *p);
    if (p) memset(p, 0, sizeof *p);
    tinfl_decompressor *inf = TMP_ALLOC(sizeof *inf);
    uint8_t *window = take_window();
    uint8_t *packed = code ? TMP_ALLOC(0x8000 - ROM_CODE) : NULL;
    int ret = 0;
    if (!p || !inf || !window || (code && !packed)) { ret = fail("not enough memory to load"); goto out; }
    p->f = f;
    p->left = len;
    p->rom = rom;
    p->packed = packed;
    p->label = label;
    p->need = 0;                                   /* rows needed for what was asked */
    if (rom) p->need = (ROM_CODE + PNG_W - 1) / PNG_W;
    if (label && p->need < 24 + 128) p->need = 24 + 128;
    if (code) p->need = PNG_H;

    tinfl_init(inf);
    size_t in_avail = 0, in_ofs = 0, win_ofs = 0;
    for (;;) {
        if (in_avail == 0 && !p->ended) {
            in_avail = png_read(p, p->in, sizeof p->in);
            in_ofs = 0;
        }
        size_t in_n = in_avail, out_n = TINFL_LZ_DICT_SIZE - win_ofs;
        tinfl_status st = tinfl_decompress(inf, p->in + in_ofs, &in_n, window, window + win_ofs, &out_n,
                                           TINFL_FLAG_PARSE_ZLIB_HEADER | (p->ended ? 0 : TINFL_FLAG_HAS_MORE_INPUT));
        in_ofs += in_n;
        in_avail -= in_n;
        for (size_t i = 0; i < out_n && p->y < PNG_H; i++) {
            p->row[p->pos++] = window[win_ofs + i];
            if (p->pos == (int)sizeof p->row) {
                p->pos = 0;
                if ((ret = png_row(p)) != 0) goto out;
            }
        }
        win_ofs = (win_ofs + out_n) & (TINFL_LZ_DICT_SIZE - 1);
        if (p->y >= p->need) break;
        if (st == TINFL_STATUS_DONE) break;
        if (st < 0) { ret = fail("damaged cart image"); goto out; }
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && in_avail == 0 && p->ended) { ret = fail("cart image cut short"); goto out; }
    }
    if (p->y < p->need) { ret = fail("cart image cut short"); goto out; }

    give_window(window); window = NULL;                   /* make room before unpacking the code */
    TMP_FREE(inf); inf = NULL;
    if (code) {
        /* both compressed formats say how long the code is: room for just that */
        int fmt = is_compressed_format_header(packed);
        size_t len = fmt ? (size_t)(packed[4] * 256 + packed[5]) : 0x3d00;
        char *text = TMP_ALLOC(len + 1);
        if (!text) { ret = fail("not enough memory for the code"); goto out; }
        memset(text, 0, len + 1);
        if (pico8_code_section_decompress(packed, (uint8_t *)text, (int)len + 1) < 0) {   /* -1: damaged (else a length or 0) */
            TMP_FREE(text);
            ret = fail("damaged code in the cart");
            goto out;
        }
        text[len] = 0;
        TMP_FREE(packed); packed = NULL;
        size_t n = strlen(text);
        char *fit = TMP_REALLOC(text, n + 1);
        *code = fit ? fit : text;
    }
out:
    TMP_FREE(packed);
    give_window(window);
    TMP_FREE(inf);
    TMP_FREE(p);
    return ret;
}

/* The same with the ROM and the code going to files: while the image is
 * read only the inflater's memory is in use (about 46 KB); then the packed
 * code is read back and unpacked into exactly its own length. */
static int load_png_files(FILE *f, const char *rom_path, const char *code_path)
{
    uint8_t sig[8];
    uint32_t len; char type[5];
    if (fread(sig, 1, 8, f) != 8) return fail("cannot read the file");
    if (!png_chunk(f, &len, type) || strcmp(type, "IHDR") || len != 13) return fail("not a PICO-8 cart image");
    uint8_t ih[13];
    if (fread(ih, 1, 13, f) != 13) return fail("cannot read the file");
    if (be32(ih) != PNG_W || be32(ih + 4) != PNG_H || ih[8] != 8 || ih[9] != 6 || ih[12] != 0)
        return fail("not a PICO-8 cart image (wrong size or format)");
    fseek(f, 4, SEEK_CUR);
    for (;;) {
        if (!png_chunk(f, &len, type)) return fail("no image data");
        if (!strcmp(type, "IDAT")) break;
        fseek(f, (long)len + 4, SEEK_CUR);
    }

    struct png *p = TMP_ALLOC(sizeof *p);
    if (p) memset(p, 0, sizeof *p);
    tinfl_decompressor *inf = TMP_ALLOC(sizeof *inf);
    uint8_t *window = take_window();
    uint8_t *packed = NULL;
    char *text = NULL;
    int ret = 0;
    if (!p || !inf || !window) { ret = fail("not enough memory to load"); goto out; }
    p->f = f;
    p->left = len;
    p->need = PNG_H;
    p->packed_path = code_path;
    p->rom_out = fopen(rom_path, "wb");
    if (!p->rom_out) { ret = fail("cannot write the cart's data to the sd card"); goto out; }

    tinfl_init(inf);
    size_t in_avail = 0, in_ofs = 0, win_ofs = 0;
    for (;;) {
        if (in_avail == 0 && !p->ended) {
            in_avail = png_read(p, p->in, sizeof p->in);
            in_ofs = 0;
        }
        size_t in_n = in_avail, out_n = TINFL_LZ_DICT_SIZE - win_ofs;
        tinfl_status st = tinfl_decompress(inf, p->in + in_ofs, &in_n, window, window + win_ofs, &out_n,
                                           TINFL_FLAG_PARSE_ZLIB_HEADER | (p->ended ? 0 : TINFL_FLAG_HAS_MORE_INPUT));
        in_ofs += in_n;
        in_avail -= in_n;
        for (size_t i = 0; i < out_n && p->y < PNG_H; i++) {
            p->row[p->pos++] = window[win_ofs + i];
            if (p->pos == (int)sizeof p->row) {
                p->pos = 0;
                if ((ret = png_row(p)) != 0) goto out;
            }
        }
        win_ofs = (win_ofs + out_n) & (TINFL_LZ_DICT_SIZE - 1);
        if (p->y >= p->need) break;
        if (st == TINFL_STATUS_DONE) break;
        if (st < 0) { ret = fail("damaged cart image"); goto out; }
        if (st == TINFL_STATUS_NEEDS_MORE_INPUT && in_avail == 0 && p->ended) { ret = fail("cart image cut short"); goto out; }
    }
    if (p->y < p->need) { ret = fail("cart image cut short"); goto out; }
    if (p->packed_out && fclose(p->packed_out) != 0) p->io_failed = true;
    p->packed_out = NULL;
    if (p->io_failed || p->rom_written != ROM_CODE || p->packed_written != 0x8000 - ROM_CODE) {
        ret = fail("cannot write the cart to the sd card");
        goto out;
    }

    give_window(window); window = NULL;              /* now the code: the packed bytes back, unpacked */
    TMP_FREE(inf); inf = NULL;
    TMP_FREE(p); p = NULL;
    /* the lent 32 KB, when there is one, holds the packed code and, if it fits after
     * it, the unpacked code too */
    uint8_t *lent = p8_lean_window;
    {
        packed = lent ? lent : TMP_ALLOC(0x8000 - ROM_CODE);
        FILE *pf = packed ? fopen(code_path, "rb") : NULL;
        size_t got = pf ? fread(packed, 1, 0x8000 - ROM_CODE, pf) : 0;
        if (pf) fclose(pf);
        if (!packed) { ret = fail("not enough memory for the code"); goto out; }
        if (got != 0x8000 - ROM_CODE) { ret = fail("cannot read the cart back from the sd card"); goto out; }
        int fmt = is_compressed_format_header(packed);
        size_t n = fmt ? (size_t)(packed[4] * 256 + packed[5]) : 0x3d00;
        text = lent && n + 1 <= TINFL_LZ_DICT_SIZE - (0x8000 - ROM_CODE) ? (char *)lent + (0x8000 - ROM_CODE)
                                                                         : TMP_ALLOC(n + 1);
        if (!text) { ret = fail("not enough memory for the code"); goto out; }
        memset(text, 0, n + 1);
        if (pico8_code_section_decompress(packed, (uint8_t *)text, (int)n + 1) < 0) { ret = fail("damaged code in the cart"); goto out; }
        text[n] = 0;
        if (packed != lent) TMP_FREE(packed);
        packed = NULL;
        FILE *cf = fopen(code_path, "wb");
        size_t tl = strlen(text);
        bool ok = cf && fwrite(text, 1, tl, cf) == tl;
        if (cf && fclose(cf) != 0) ok = false;
        if (!ok) ret = fail("cannot write the cart's code to the sd card");
    }
out:
    if (p && p->rom_out) fclose(p->rom_out);
    if (p && p->packed_out) fclose(p->packed_out);
    if (!lent_holds(text)) TMP_FREE(text);
    if (!lent_holds(packed)) TMP_FREE(packed);
    give_window(window);
    TMP_FREE(inf);
    TMP_FREE(p);
    return ret;
}

/* ---- .p8 ---------------------------------------------------------------- */

enum { S_HEAD, S_LUA, S_GFX, S_GFF, S_LABEL, S_MAP, S_SFX, S_MUSIC, S_OTHER };

static int section(const char *line, size_t n)
{
    static const struct { const char *name; int s; } names[] = {
        {"__lua__", S_LUA}, {"__gfx__", S_GFX}, {"__gff__", S_GFF}, {"__label__", S_LABEL},
        {"__map__", S_MAP}, {"__sfx__", S_SFX}, {"__music__", S_MUSIC}};
    if (n < 2 || line[0] != '_' || line[1] != '_') return -1;
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t l = strlen(names[i].name);
        if (n >= l && !memcmp(line, names[i].name, l)) return names[i].s;
    }
    /* other sections (__gfx8__, __meta:...__, ...) are skipped */
    size_t i = 2;
    while (i < n && line[i] != ' ' && line[i] != '\t') i++;
    return i >= 4 && line[i - 1] == '_' && line[i - 2] == '_' ? S_OTHER : -1;
}

static int load_p8(FILE *f, uint8_t *rom, char **code, uint8_t *label)
{
    char line[400];
    size_t ln = 0;
    int s = S_HEAD, music = 0;
    bool seen_head = false;
    int at = 0;                                    /* where the current section has got to */
    char *text = NULL;
    size_t tn = 0, tcap = 0, tline = 0;            /* the code, and where its current line starts */
    uint8_t tmp[180];
    uint8_t *mem = rom;                            /* NULL: just the code */
    if (mem) memset(mem, 0, 0x4300);
    if (label) memset(label, 0, 128 * 128);

    int c;
    bool more = true;
    while (more) {
        c = getc(f);
        if (c == EOF) { more = false; c = '\n'; }
        if (s == S_LUA && code) {                  /* code: straight into the text */
            if (tn + 1 >= tcap) {
                size_t ncap = tcap ? tcap * 2 : 16384;
                if (ncap > 4 * CODE_MAX) { TMP_FREE(text); return fail("code too long"); }
                char *t = TMP_REALLOC(text, ncap);
                if (!t) { TMP_FREE(text); return fail("not enough memory for the code"); }
                text = t; tcap = ncap;
            }
            if (c != '\n') { text[tn++] = (char)c; continue; }
            size_t n = tn - tline;
            if (n && text[tn - 1] == '\r') n--;
            int ns = section(text + tline, n);
            if (ns >= 0) { tn = tline; s = ns; at = 0; continue; }   /* the header line is not code */
            if (more) text[tn++] = '\n';                             /* no newline invented at the end */
            tline = tn;
            continue;
        }
        if (c != '\n') { if (ln < sizeof line - 1) line[ln++] = (char)c; continue; }
        if (ln && line[ln - 1] == '\r') ln--;
        line[ln] = 0;
        int ns = s == S_HEAD && !seen_head ? -1 : section(line, ln);
        if (s == S_HEAD && !strncmp(line, "pico-8 cartridge", 16)) seen_head = true;
        if (ns >= 0) { s = ns; at = 0; ln = 0; tline = tn; continue; }
        int w = 0;
        if (!mem && s != S_LABEL) { ln = 0; continue; }   /* (a label is still read when asked for alone) */
        switch (s) {
        case S_GFX:
            hex_to_bytes(mem + MEMORY_SPRITES + at, 0x4300 - (MEMORY_SPRITES + at), line, (int)ln, &w); at += w; break;
        case S_GFF:
            hex_to_bytes(mem + MEMORY_SPRITEFLAGS + at, 0x4300 - (MEMORY_SPRITEFLAGS + at), line, (int)ln, &w); at += w; break;
        case S_MAP:
            hex_to_bytes(mem + MEMORY_MAP + at, 0x4300 - (MEMORY_MAP + at), line, (int)ln, &w); at += w; break;
        case S_LABEL:
            if (label && at < 128) {
                int x = 0;
                for (size_t i = 0; i < ln && x < 128; i++) {
                    char ch = line[i];
                    int v = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'v' ? ch - 'a' + 10 : -1;
                    if (v >= 0) label[at * 128 + x++] = (uint8_t)v;
                }
                if (x) at++;
            }
            break;
        case S_SFX: {
            int r = 0;
            hex_to_bytes(tmp, sizeof tmp, line, (int)ln, &r);
            if (r > 0 && MEMORY_SFX + at < 0x4300) { read_sfx(mem + MEMORY_SFX + at, 0x4300 - (MEMORY_SFX + at), tmp, r, &w); at += w; }
            break; }
        case S_MUSIC: {
            int r = 0;
            hex_to_bytes(tmp, sizeof tmp, line, (int)ln, &r);
            if (r > 0 && MEMORY_MUSIC + at < MEMORY_MUSIC + MEMORY_MUSIC_SIZE) {
                read_music(mem + MEMORY_MUSIC + at, MEMORY_MUSIC_SIZE - at, tmp, r, &w); at += w; music += w;
            }
            break; }
        default: break;
        }
        ln = 0;
    }
    if (!seen_head) { TMP_FREE(text); return fail("not a PICO-8 cart (no header)"); }

    if (mem) {
    for (int i = MEMORY_SPRITES; i < MEMORY_SPRITES + MEMORY_SPRITES_SIZE; i++) mem[i] = NIBBLE_SWAP(mem[i]);
    for (int i = MEMORY_SPRITES_MAP; i < MEMORY_SPRITES_MAP + MEMORY_SPRITES_MAP_SIZE; i++) mem[i] = NIBBLE_SWAP(mem[i]);
    for (int i = MEMORY_MUSIC + music; i + 3 < MEMORY_MUSIC + MEMORY_MUSIC_SIZE; i += 4) {
        mem[i] = 0x41; mem[i + 1] = 0x42; mem[i + 2] = 0x43; mem[i + 3] = 0x44;
    }
    }

    if (code) {
        if (!text) { text = TMP_ALLOC(1); tn = 0; if (!text) return fail("not enough memory for the code"); }
        text[tn] = 0;
        p8_convert_utf8_to_p8scii((uint8_t *)text, tn);
        size_t n = strlen(text);
        if (n > CODE_MAX) { TMP_FREE(text); return fail("code too long"); }
        char *fit = TMP_REALLOC(text, n + 1);
        *code = fit ? fit : text;
    }
    return 0;
}

int p8_lean_load(const char *path, uint8_t *rom, char **code, uint8_t *label)
{
    if (code) *code = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return fail("cannot open the file");
    uint8_t sig[8] = {0};
    size_t n = fread(sig, 1, 8, f);
    rewind(f);
    static const uint8_t png_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    int ret = n == 8 && !memcmp(sig, png_sig, 8) ? load_png(f, rom, code, label) : load_p8(f, rom, code, label);
    fclose(f);
    return ret;
}

int p8_lean_load_files(const char *path, const char *rom_path, const char *code_path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return fail("cannot open the file");
    uint8_t sig[8] = {0};
    size_t n = fread(sig, 1, 8, f);
    rewind(f);
    static const uint8_t png_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    int ret;
    if (n == 8 && !memcmp(sig, png_sig, 8)) {
        ret = load_png_files(f, rom_path, code_path);
    } else {
        /* a .p8 is read as before, then its two parts written out */
        uint8_t *rom = TMP_ALLOC(ROM_CODE);
        char *code = NULL;
        ret = rom ? load_p8(f, rom, &code, NULL) : fail("not enough memory to load");
        if (ret == 0) {
            FILE *rf = fopen(rom_path, "wb");
            bool ok = rf && fwrite(rom, 1, ROM_CODE, rf) == ROM_CODE;
            if (rf && fclose(rf) != 0) ok = false;
            TMP_FREE(rom);
            rom = NULL;
            FILE *cf = ok ? fopen(code_path, "wb") : NULL;
            size_t tl = strlen(code);
            ok = ok && cf && fwrite(code, 1, tl, cf) == tl;
            if (cf && fclose(cf) != 0) ok = false;
            if (!ok) ret = fail("cannot write the cart to the sd card");
        }
        TMP_FREE(rom);
        TMP_FREE(code);
    }
    fclose(f);
    return ret;
}
