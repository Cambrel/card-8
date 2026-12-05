/* bbs_test.c — the listing parser against real BBS pages (PC). Prints each cart and
 * writes every label as a PPM, to compare with the image itself.
 *   bbs_test LISTING.png OUTDIR */
#include <stdio.h>
#include <stdlib.h>
#include "bbs.h"

int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    FILE *png = fopen(argv[1], "rb");
    char path[512];
    snprintf(path, sizeof path, "%s/pics.bin", argv[2]);
    FILE *pics = fopen(path, "w+b");
    if (!png || !pics) return 2;
    static bbs_page_t page;
    const char *why;
    if (bbs_read_listing(png, pics, &page, &why)) { printf("failed: %s\n", why); return 1; }
    printf("%d carts\n", page.count);
    static uint8_t lab[128 * 128];
    for (int i = 0; i < page.count; i++) {
        char fn[96];
        bbs_file_name(fn, sizeof fn, page.carts[i].lid);
        printf("%2d | %s | %s | %s | %s\n", i, page.carts[i].title, page.carts[i].author, page.carts[i].lid, fn);
        if (bbs_picture(pics, i, lab)) { printf("picture %d failed\n", i); return 1; }
        snprintf(path, sizeof path, "%s/p%02d.raw", argv[2], i);
        FILE *o = fopen(path, "wb");
        fwrite(lab, 1, sizeof lab, o);
        fclose(o);
    }
    char url[512];
    for (int k = 0; k < BBS_KINDS; k++) { bbs_listing_url(url, sizeof url, k, 1, "celeste classic"); printf("%s: %s\n", bbs_kind_name(k), url); }
    bbs_cart_url(url, sizeof url, "15133");
    printf("cart: %s\n", url);
    return 0;
}
