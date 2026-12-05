/* top_test.c — the second screen's pictures (cardputer/src/top_draw.c) on a PC.
 *   gcc -O1 -g -fsanitize=address,undefined -I ../../cardputer/src top_test.c ../../cardputer/src/top_draw.c -o top_test
 *   ./top_test [DIR]     with DIR: every picture is written there too (PGM), to look at
 * Each bitmap is drawn into a block of exactly its size, so a pixel drawn
 * outside it stops the test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "top_draw.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("  FAILED line %d: %s\n", __LINE__, #c); } } while (0)

static const char *s_dir;
static const char *const NAME[TOP_LAYOUTS] = {"128x64", "128x32", "72x40", "240x135"};

static int lit(const uint8_t *bits, int layout, int x0, int y0, int x1, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (bits[y * top_stride(layout) + (x >> 3)] & (0x80 >> (x & 7))) n++;
    return n;
}

static uint8_t *draw(const top_state_t *s, int layout, const char *what)
{
    const size_t size = (size_t)(top_stride(layout) * top_height(layout));
    uint8_t *bits = malloc(size);
    memset(bits, 0xAA, size);
    top_draw(s, layout, bits);
    if (s_dir && what) {
        char path[300];
        snprintf(path, sizeof path, "%s/%s-%s.pgm", s_dir, NAME[layout], what);
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P5\n%d %d\n255\n", top_width(layout), top_height(layout));
            for (int y = 0; y < top_height(layout); y++)
                for (int x = 0; x < top_width(layout); x++)
                    fputc(bits[y * top_stride(layout) + (x >> 3)] & (0x80 >> (x & 7)) ? 255 : 0, f);
            fclose(f);
        }
    }
    return bits;
}

/* a label to look at: a sky in bands, a sun, hills, the ground */
static void label(uint8_t *px)
{
    static const uint8_t SKY[] = {1, 1, 2, 2, 8, 9, 10};
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) {
            uint8_t c = SKY[y * 7 / 128];
            int dx = x - 88, dy = y - 44;
            if (dx * dx + dy * dy < 20 * 20) c = 7;
            int hill = 92 - (x % 48 < 24 ? x % 48 : 48 - x % 48);
            if (y > hill) c = 13;
            if (y > 100) c = (uint8_t)(((x / 8 + y / 8) & 1) ? 3 : 11);
            px[y * 128 + x] = c;
        }
}

int main(int argc, char **argv)
{
    s_dir = argc > 1 ? argv[1] : NULL;
    static uint8_t px[128 * 128];
    top_state_t s;

    printf("sizes\n");
    for (int l = 0; l < TOP_LAYOUTS; l++) CHECK(top_stride(l) * top_height(l) <= TOP_MAX_BYTES);
    CHECK(top_stride(TOP_240x135) * top_height(TOP_240x135) == TOP_MAX_BYTES);
    CHECK(TOP_TINT_X % 8 == 0);

    printf("names\n");
    {
        char t[40];
        top_title(t, "desert_drift");
        CHECK(!strcmp(t, "DESERT DRIFT"));
        top_title(t, "  two   spaces  ");
        CHECK(!strcmp(t, "TWO SPACES"));
        top_title(t, "caf\xC3\xA9 \xE2\x98\x85");                 /* an accent, a star: one "?" each */
        CHECK(!strcmp(t, "CAF? ?"));
        top_title(t, "a name that is a good deal longer than the thirty-nine characters there are");
        CHECK(strlen(t) == 39);
        top_title(t, NULL);
        CHECK(!strcmp(t, ""));
        top_title(t, "");
        CHECK(!strcmp(t, ""));
    }

    printf("a label as black and white\n");
    memset(&s, 0, sizeof s);
    memset(px, 0, sizeof px);
    CHECK(top_art(px, 128, s.art) == 7 && lit(s.art, TOP_128x64, 0, 0, 0, 0) == 0);
    {
        int n = 0;
        for (int i = 0; i < TOP_ART_BYTES; i++) n += s.art[i] != 0;
        CHECK(n == 0);                                              /* all black stays black */
        memset(px, 7, sizeof px);
        top_art(px, 128, s.art);
        for (n = 0, argc = 0; argc < TOP_ART_BYTES; argc++) n += s.art[argc] == 0xFF;
        CHECK(n == TOP_ART_BYTES);                                  /* all white is all lit */
        memset(px, 255, sizeof px);                                 /* nothing there at all */
        top_art(px, 128, s.art);
        for (n = 0, argc = 0; argc < TOP_ART_BYTES; argc++) n += s.art[argc] != 0;
        CHECK(n == 0);
        for (int i = 0; i < 128 * 128; i++) px[i] = (uint8_t)(i % 128 < 64 ? 0 : 7);   /* black | white */
        top_art(px, 128, s.art);
        for (n = 0, argc = 0; argc < TOP_ART; argc++) n += s.art[argc * 8 + 3] == 0 && s.art[argc * 8 + 4] == 0xFF;
        CHECK(n == TOP_ART);                                        /* the edge is where it was */
        for (int i = 0; i < 128 * 128; i++) px[i] = (uint8_t)(i % 128 < 100 ? 12 : 1);  /* mostly light blue */
        CHECK(top_art(px, 128, s.art) == 12);
        /* red lines on purple (as light as each other, nearly): they still come apart */
        for (int i = 0; i < 128 * 128; i++) px[i] = (uint8_t)(i / 128 < 16 ? 0 : i / 128 >= 64 && i / 128 < 72 ? 8 : 2);
        CHECK(top_art(px, 128, s.art) == 14);                       /* (dark purple shows as its lighter relative) */
        CHECK(s.art[4 * 8] == 0 && s.art[33 * 8] == 0xFF && s.art[34 * 8 + 7] == 0xFF);   /* black; the lines all lit */
        for (n = 0, argc = 0; argc < 8; argc++) n += __builtin_popcount(s.art[20 * 8 + argc]) + __builtin_popcount(s.art[21 * 8 + argc]);
        CHECK(n > 32 && n < 96);                                    /* the purple between the two */
        /* nearly all dark, a title in thin grey letters: the letters stay */
        memset(px, 0, sizeof px);
        for (int x = 20; x < 100; x++) px[60 * 128 + x] = 13;
        CHECK(top_art(px, 128, s.art) == 13);
        for (n = 0, argc = 10; argc < 50; argc++) n += s.art[30 * 8 + (argc >> 3)] >> (7 - (argc & 7)) & 1;
        CHECK(n == 40);
        static uint8_t small[32 * 32];
        memset(small, 255, sizeof small);
        for (int y = 8; y < 24; y++) for (int x = 8; x < 24; x++) small[y * 32 + x] = 7;
        top_art(small, 32, s.art);                                  /* the emblem's size: each pixel twice */
        CHECK(s.art[16 * 8 + 2] == 0xFF && s.art[15 * 8 + 2] == 0 && s.art[47 * 8 + 5] == 0xFF && s.art[48 * 8 + 5] == 0);
    }

    printf("every size, with and without each thing\n");
    memset(&s, 0, sizeof s);
    label(px);
    const int tint = top_art(px, 128, s.art);
    CHECK(tint >= 0 && tint < 32);
    s.has_art = true;
    s.in_game = true;
    top_title(s.title, "Desert Drift");
    strcpy(s.version, "2.2");
    s.minutes = 12;
    s.battery = 87;
    s.volume = 160;
    for (int l = 0; l < TOP_LAYOUTS; l++) {
        uint8_t *b = draw(&s, l, "1-game");
        CHECK(lit(b, l, 0, 0, top_width(l), top_height(l)) > 60);
        free(b);
        top_state_t t = s;
        t.pad = t.tilt = true;
        t.minutes = 0;
        t.battery = 100;
        t.volume = 255;
        top_title(t.title, "The Legend of the Longest Name Ever Put on a Cartridge");
        free(draw(&t, l, "2-long-name-pad-tilt"));
        t = s;
        t.in_game = false;
        t.has_art = false;
        t.battery = -1;
        t.volume = 0;
        top_title(t.title, "Celeste");
        b = draw(&t, l, "3-list-no-label");
        if (l == TOP_128x64) CHECK(lit(b, l, 0, 0, 64, 64) == 0);   /* no label: nothing where it would be */
        free(b);
        t = s;
        t.minutes = 725;
        t.battery = 4;
        t.volume = 32;
        top_title(t.title, "");
        free(draw(&t, l, "4-no-name-12-hours"));
    }
    {   /* on the colour display the label keeps to its side, the writing to the other */
        top_state_t t = s;
        memset(t.art, 0xFF, sizeof t.art);
        t.title[0] = 0;
        uint8_t *b = draw(&t, TOP_240x135, NULL);
        CHECK(lit(b, TOP_240x135, 4, 3, 132, 131) == 128 * 128);
        t.has_art = false;
        top_title(t.title, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
        t.pad = t.tilt = true;
        free(b);
        b = draw(&t, TOP_240x135, NULL);
        CHECK(lit(b, TOP_240x135, 0, 0, TOP_TINT_X, 135) == 0);
        free(b);
    }

    printf("anything at all: drawn without harm\n");
    srand(22);
    for (int round = 0; round < 60000; round++) {
        top_state_t t;
        for (size_t i = 0; i < sizeof t; i++) ((uint8_t *)&t)[i] = (uint8_t)rand();
        t.title[rand() % 40] = 0;
        t.title[39] = 0;
        t.version[rand() % 8] = 0;
        t.version[7] = 0;
        t.has_art = rand() & 1; t.in_game = rand() & 1; t.pad = rand() & 1; t.tilt = rand() & 1;
        t.minutes = (int16_t)(rand() % 40000 - 100);
        t.battery = (int8_t)(rand() % 140 - 20);
        free(draw(&t, rand() % TOP_LAYOUTS, NULL));
        if (round % 200 == 0) {
            const int side = rand() & 1 ? 128 : 32;
            uint8_t *p = malloc((size_t)(side * side)), *a = malloc(TOP_ART_BYTES);
            for (int i = 0; i < side * side; i++) p[i] = (uint8_t)rand();
            const int c = top_art(p, side, a);
            if (c < 0 || c > 31) fails++;
            char name[40], raw[80];
            for (size_t i = 0; i < sizeof raw; i++) raw[i] = (char)rand();
            raw[rand() % 80] = 0; raw[79] = 0;
            top_title(name, raw);
            if (strlen(name) > 39) fails++;
            free(p); free(a);
        }
    }
    checks++;

    printf("top_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
