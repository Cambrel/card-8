/* png_stream.h — reading a PNG a row at a time, with about 50 KB of memory
 * whatever the image's size (miniz's inflater, one 32 KB window, two rows).
 * 8 bits a channel, not interlaced; grey, RGB, palette or RGBA. */
#ifndef PNG_STREAM_H
#define PNG_STREAM_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int width, height;
    int channels;                 /* bytes a pixel: 1 (grey or palette), 3 (RGB), 4 (RGBA) */
    int palette_size;             /* colours in the palette (palette images) */
    uint8_t palette[256][3];
} png_info_t;

/* Called for each row, top to bottom, with the row's unfiltered bytes.
 * Return non-zero to stop early (png_stream then returns 0). */
typedef int (*png_row_fn)(void *user, const png_info_t *info, int y, const uint8_t *row);

/* Returns 0, or -1 with the reason in *why. */
int png_stream(FILE *f, png_info_t *info, png_row_fn row, void *user, const char **why);

#ifdef __cplusplus
}
#endif

#endif
