/* bbs.h — the PICO-8 BBS as Splore sees it.
 *
 * A listing page is one 1024x544 PNG: 32 carts in 4 rows of 8 cells, each cell
 * a 128x128 label with 8 rows of 128 pixels under it that spell text, one
 * character a pixel (its palette colour's red value): stats, title, author,
 * the cart's id, the id without its version. A cart is a .p8.png fetched by id. */
#ifndef BBS_H
#define BBS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BBS_PAGE 32

enum { BBS_FEATURED, BBS_NEW, BBS_WIP, BBS_JAM, BBS_SEARCH, BBS_KINDS };

typedef struct {
    char title[64];
    char author[32];
    char lid[64];
} bbs_cart_t;

typedef struct {
    int count;
    bbs_cart_t carts[BBS_PAGE];
} bbs_page_t;

/* Reads a listing image. Its pictures go to pics (as colour numbers 0..31,
 * 1024 bytes a row) for bbs_picture() to read back; the text to page. */
int bbs_read_listing(FILE *png, FILE *pics, bbs_page_t *page, const char **why);

/* The label of cart index (0..31) of the page last read, 128x128 colour numbers. */
int bbs_picture(FILE *pics, int index, uint8_t *out);

void bbs_listing_url(char *out, size_t n, int kind, int page, const char *query);
void bbs_cart_url(char *out, size_t n, const char *lid);
/* "<lid>.p8.png" with anything odd in the id made safe for a file name */
void bbs_file_name(char *out, size_t n, const char *lid);
const char *bbs_kind_name(int kind);

#ifdef __cplusplus
}
#endif

#endif
