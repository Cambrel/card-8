/* bbs.c — see bbs.h. */
#include "bbs.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "png_stream.h"

#define CELL_W 128
#define CELL_H 136
#define COLS 8

static const uint8_t PICO_RGB[32][3] = {
    {0x00, 0x00, 0x00}, {0x1d, 0x2b, 0x53}, {0x7e, 0x25, 0x53}, {0x00, 0x87, 0x51}, {0xab, 0x52, 0x36}, {0x5f, 0x57, 0x4f}, {0xc2, 0xc3, 0xc7}, {0xff, 0xf1, 0xe8},
    {0xff, 0x00, 0x4d}, {0xff, 0xa3, 0x00}, {0xff, 0xec, 0x27}, {0x00, 0xe4, 0x36}, {0x29, 0xad, 0xff}, {0x83, 0x76, 0x9c}, {0xff, 0x77, 0xa8}, {0xff, 0xcc, 0xaa},
    {0x29, 0x18, 0x14}, {0x11, 0x1d, 0x35}, {0x42, 0x21, 0x36}, {0x12, 0x53, 0x59}, {0x74, 0x2f, 0x29}, {0x49, 0x33, 0x3b}, {0xa2, 0x88, 0x79}, {0xf3, 0xef, 0x7d},
    {0xbe, 0x12, 0x50}, {0xff, 0x6c, 0x24}, {0xa8, 0xe7, 0x2e}, {0x00, 0xb5, 0x43}, {0x06, 0x5a, 0xb5}, {0x75, 0x46, 0x65}, {0xff, 0x6e, 0x59}, {0xff, 0x9d, 0x81}};

static uint8_t nearest(const uint8_t *rgb)
{
    int best = 0, bestd = 1 << 30;
    for (int i = 0; i < 32; i++) {
        int dr = rgb[0] - PICO_RGB[i][0], dg = rgb[1] - PICO_RGB[i][1], db = rgb[2] - PICO_RGB[i][2];
        int d = dr * dr + dg * dg + db * db;
        if (d < bestd) { bestd = d; best = i; }
    }
    return (uint8_t)best;
}

typedef struct {
    FILE *pics;
    bbs_page_t *page;
    uint8_t colour[256];          /* palette entry -> PICO-8 colour */
    uint8_t mapped[4096];
    int width;
} reader_t;

/* the text in a cell's row, HTML entities undone, printable ASCII only */
static void take_text(const png_info_t *info, const uint8_t *row, int cx, char *out, size_t n)
{
    char raw[CELL_W + 1];
    int k = 0;
    for (int x = 0; x < CELL_W; x++) {
        uint8_t idx = row[cx * CELL_W + x];
        uint8_t c = info->palette_size ? info->palette[idx][0] : idx;
        if (!c) break;
        raw[k++] = (char)c;
    }
    raw[k] = 0;
    static const struct { const char *e; char c; } ent[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&#39;", '\''}, {"&#039;", '\''}};
    size_t o = 0;
    for (int i = 0; raw[i] && o + 1 < n;) {
        int done = 0;
        if (raw[i] == '&')
            for (unsigned e = 0; e < sizeof ent / sizeof ent[0]; e++) {
                size_t l = strlen(ent[e].e);
                if (!strncmp(raw + i, ent[e].e, l)) { out[o++] = ent[e].c; i += (int)l; done = 1; break; }
            }
        if (done) continue;
        unsigned char c = (unsigned char)raw[i++];
        out[o++] = (c >= 32 && c < 127) ? (char)c : '?';
    }
    out[o] = 0;
}

static int on_row(void *user, const png_info_t *info, int y, const uint8_t *row)
{
    reader_t *r = (reader_t *)user;
    if (y == 0)                   /* the palette is known now: each entry's nearest PICO-8 colour */
        for (int i = 0; i < 256; i++) r->colour[i] = info->palette_size ? nearest(info->palette[i]) : (uint8_t)(i & 31);
    int w = info->width < 4096 ? info->width : 4096;
    for (int x = 0; x < w; x++) r->mapped[x] = r->colour[row[x]];
    if (r->pics) fwrite(r->mapped, 1, (size_t)w, r->pics);
    int cy = y / CELL_H, line = y % CELL_H - 128;
    if (line < 1 || line > 3) return 0;
    for (int cx = 0; cx < COLS && cx * CELL_W + CELL_W <= w; cx++) {
        int i = cy * COLS + cx;
        if (i >= BBS_PAGE) continue;
        bbs_cart_t *c = &r->page->carts[i];
        if (line == 1) take_text(info, row, cx, c->title, sizeof c->title);
        else if (line == 2) take_text(info, row, cx, c->author, sizeof c->author);
        else take_text(info, row, cx, c->lid, sizeof c->lid);
    }
    return 0;
}

int bbs_read_listing(FILE *png, FILE *pics, bbs_page_t *page, const char **why)
{
    reader_t *rp = (reader_t *)calloc(1, sizeof *rp);   /* 4 KB of row: on the heap, only while reading */
    png_info_t info;
    memset(page, 0, sizeof *page);
    if (!rp) { *why = "not enough memory"; return -1; }
    rp->pics = pics;
    rp->page = page;
    int ret;
    ret = png_stream(png, &info, on_row, rp, why);
    free(rp);
    if (ret) return ret;
    if (info.width < CELL_W * COLS || info.height < CELL_H) { *why = "not a listing"; return -1; }
    /* the page is the carts up to the first empty cell */
    int n = 0;
    while (n < BBS_PAGE && page->carts[n].lid[0]) n++;
    page->count = n;
    return 0;
}

int bbs_picture(FILE *pics, int index, uint8_t *out)
{
    if (index < 0 || index >= BBS_PAGE) return -1;
    int cy = index / COLS, cx = index % COLS;
    for (int y = 0; y < 128; y++) {
        long at = ((long)(cy * CELL_H + y) * (CELL_W * COLS)) + cx * CELL_W;
        if (fseek(pics, at, SEEK_SET) || fread(out + y * 128, 1, 128, pics) != 128) return -1;
    }
    return 0;
}

static void url_encode(char *out, size_t n, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.') out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
    }
    out[o] = 0;
}

void bbs_listing_url(char *out, size_t n, int kind, int page, const char *query)
{
    char q[160] = "";
    const char *extra = "";
    int sub = 2;
    switch (kind) {
    case BBS_FEATURED: extra = "&orderby=featured"; break;
    case BBS_NEW: break;
    case BBS_WIP: sub = 3; break;
    case BBS_JAM: sub = 8; break;
    case BBS_SEARCH: {
        char enc[128];
        url_encode(enc, sizeof enc, query ? query : "");
        snprintf(q, sizeof q, "&search=%s", enc);
        extra = q;
        break; }
    }
    snprintf(out, n, "https://www.lexaloffle.com/bbs/cpost_lister3.php?max=%d&start_index=%d&cat=7&sub=%d%s&version=000208w&cfil=0",
             BBS_PAGE, page * BBS_PAGE, sub, extra);
}

void bbs_cart_url(char *out, size_t n, const char *lid)
{
    char enc[128];
    url_encode(enc, sizeof enc, lid);
    snprintf(out, n, "https://www.lexaloffle.com/bbs/get_cart.php?cat=7&play_src=2&lid=%s", enc);
}

void bbs_file_name(char *out, size_t n, const char *lid)
{
    size_t o = 0;
    for (; *lid && o + 8 < n; lid++) {
        unsigned char c = (unsigned char)*lid;
        out[o++] = (isalnum(c) || c == '-' || c == '_') ? (char)tolower(c) : '_';
    }
    if (!o) out[o++] = '_';
    out[o] = 0;
    strncat(out, ".p8.png", n - o - 1);
}

const char *bbs_kind_name(int kind)
{
    static const char *names[] = {"featured", "new", "work in progress", "jam", "search"};
    return kind >= 0 && kind < BBS_KINDS ? names[kind] : "";
}
