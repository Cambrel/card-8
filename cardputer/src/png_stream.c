/* png_stream.c — see png_stream.h. */
#include "png_stream.h"

#include <stdlib.h>
#include <string.h>

#include "miniz.h"

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int chunk(FILE *f, uint32_t *len, char type[5])
{
    uint8_t h[8];
    if (fread(h, 1, 8, f) != 8) return 0;
    *len = be32(h);
    memcpy(type, h + 4, 4);
    type[4] = 0;
    return 1;
}

typedef struct {
    FILE *f;
    uint32_t left;                /* bytes left in the IDAT chunk being read */
    int ended;
    uint8_t in[1024];
} idat_t;

static size_t idat_read(idat_t *s, uint8_t *buf, size_t n)
{
    size_t got = 0;
    while (got < n && !s->ended) {
        if (s->left == 0) {
            uint32_t len; char type[5];
            fseek(s->f, 4, SEEK_CUR);                       /* the CRC */
            for (;;) {
                if (!chunk(s->f, &len, type) || !strcmp(type, "IEND")) { s->ended = 1; break; }
                if (!strcmp(type, "IDAT")) { s->left = len; break; }
                fseek(s->f, (long)len + 4, SEEK_CUR);
            }
            continue;
        }
        size_t want = n - got < s->left ? n - got : s->left;
        size_t r = fread(buf + got, 1, want, s->f);
        if (r == 0) { s->ended = 1; break; }
        got += r;
        s->left -= (uint32_t)r;
    }
    return got;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static int unfilter(uint8_t *r, const uint8_t *u, int n, int bpp, int type)
{
    switch (type) {
    case 0: break;
    case 1: for (int i = bpp; i < n; i++) r[i] += r[i - bpp]; break;
    case 2: for (int i = 0; i < n; i++) r[i] += u[i]; break;
    case 3: for (int i = 0; i < n; i++) r[i] += ((i >= bpp ? r[i - bpp] : 0) + u[i]) >> 1; break;
    case 4: for (int i = 0; i < n; i++) r[i] += paeth(i >= bpp ? r[i - bpp] : 0, u[i], i >= bpp ? u[i - bpp] : 0); break;
    default: return -1;
    }
    return 0;
}

int png_stream(FILE *f, png_info_t *info, png_row_fn row_fn, void *user, const char **why)
{
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t s[8], ih[13];
    uint32_t len; char type[5];
    *why = "";
    memset(info, 0, sizeof *info);
    if (fread(s, 1, 8, f) != 8 || memcmp(s, sig, 8)) { *why = "not a PNG"; return -1; }
    if (!chunk(f, &len, type) || strcmp(type, "IHDR") || len != 13 || fread(ih, 1, 13, f) != 13) { *why = "damaged PNG"; return -1; }
    fseek(f, 4, SEEK_CUR);
    info->width = (int)be32(ih);
    info->height = (int)be32(ih + 4);
    int depth = ih[8], colour = ih[9], interlace = ih[12];
    if (depth != 8 || interlace) { *why = "unsupported PNG (8-bit, not interlaced only)"; return -1; }
    switch (colour) {
    case 0: case 3: info->channels = 1; break;
    case 2: info->channels = 3; break;
    case 6: info->channels = 4; break;
    default: *why = "unsupported PNG colour type"; return -1;
    }
    if (info->width <= 0 || info->width > 4096 || info->height <= 0 || info->height > 4096) { *why = "PNG too large"; return -1; }

    for (;;) {                                                /* PLTE, then the first IDAT */
        if (!chunk(f, &len, type)) { *why = "no image data"; return -1; }
        if (!strcmp(type, "IDAT")) break;
        if (!strcmp(type, "PLTE") && len <= 768 && len % 3 == 0) {
            if (fread(info->palette, 1, len, f) != len) { *why = "damaged PNG"; return -1; }
            info->palette_size = (int)(len / 3);
            fseek(f, 4, SEEK_CUR);
        } else {
            fseek(f, (long)len + 4, SEEK_CUR);
        }
    }

    const int stride = info->width * info->channels;
    idat_t *src = (idat_t *)calloc(1, sizeof *src);
    tinfl_decompressor *inf = (tinfl_decompressor *)malloc(sizeof *inf);
    uint8_t *window = (uint8_t *)malloc(TINFL_LZ_DICT_SIZE);
    uint8_t *cur = (uint8_t *)malloc((size_t)stride + 1), *prev = (uint8_t *)calloc(1, (size_t)stride);
    int ret = 0, y = 0, pos = 0, stop = 0;
    if (!src || !inf || !window || !cur || !prev) { *why = "not enough memory"; ret = -1; goto out; }
    src->f = f;
    src->left = len;
    tinfl_init(inf);
    {
        size_t avail = 0, ofs = 0, win = 0;
        while (y < info->height && !stop) {
            if (avail == 0 && !src->ended) { avail = idat_read(src, src->in, sizeof src->in); ofs = 0; }
            size_t in_n = avail, out_n = TINFL_LZ_DICT_SIZE - win;
            tinfl_status st = tinfl_decompress(inf, src->in + ofs, &in_n, window, window + win, &out_n,
                                               TINFL_FLAG_PARSE_ZLIB_HEADER | (src->ended ? 0 : TINFL_FLAG_HAS_MORE_INPUT));
            ofs += in_n;
            avail -= in_n;
            for (size_t i = 0; i < out_n && y < info->height && !stop; i++) {
                cur[pos++] = window[win + i];
                if (pos == stride + 1) {
                    pos = 0;
                    if (unfilter(cur + 1, prev, stride, info->channels, cur[0])) { *why = "damaged PNG"; ret = -1; goto out; }
                    if (row_fn(user, info, y, cur + 1)) stop = 1;
                    memcpy(prev, cur + 1, (size_t)stride);
                    y++;
                }
            }
            win = (win + out_n) & (TINFL_LZ_DICT_SIZE - 1);
            if (st == TINFL_STATUS_DONE) break;
            if (st < 0) { *why = "damaged PNG"; ret = -1; goto out; }
            if (st == TINFL_STATUS_NEEDS_MORE_INPUT && avail == 0 && src->ended) break;
        }
        if (y < info->height && !stop) { *why = "PNG cut short"; ret = -1; }
    }
out:
    free(src); free(inf); free(window); free(cur); free(prev);
    return ret;
}
