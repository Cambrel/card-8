/* top_draw.h — what a second screen shows, drawn a bit a pixel.
 *
 * A small display plugged into the Cardputer's Grove port shows the cart being
 * played (or chosen): its label, made into black and white, its name, how long
 * it has been played, the volume and the battery. Everything is drawn here,
 * into a plain bitmap, for whichever size the display has; Top.cpp only sends
 * the bitmap. Nothing here needs a Cardputer: the PC tests draw every size
 * (tools/top_test). */
#ifndef TOP_DRAW_H
#define TOP_DRAW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The sizes there are (a display is one of these, lying on its side). */
enum {
    TOP_128x64,         /* most small OLEDs */
    TOP_128x32,         /* the short ones */
    TOP_72x40,          /* M5Stack's Unit Mini OLED */
    TOP_240x135,        /* M5Stack's Unit LCD (colour: it is tinted as it is sent) */
    TOP_LAYOUTS
};

#define TOP_ART 64                      /* the label, as kept: 64x64, a bit a pixel */
#define TOP_ART_BYTES (TOP_ART * TOP_ART / 8)
#define TOP_MAX_BYTES (30 * 135)        /* the largest bitmap (240x135) */
#define TOP_TINT_X 136                  /* on the colour display: left of this is the label */

typedef struct {
    char title[40];                     /* the cart (plain characters: top_title() makes them so) */
    char version[8];                    /* Card-8's own, for the list */
    uint8_t art[TOP_ART_BYTES];         /* its label (rows of 8 bytes, the left pixel the high bit) */
    bool has_art;
    bool in_game;                       /* a cart runs; else it is only chosen */
    bool pad, tilt;                     /* a Bluetooth pad is connected; tilt is on */
    int16_t minutes;                    /* played so far */
    int8_t battery;                     /* 0..100; -1: not known */
    uint8_t volume;                     /* 0..255 */
} top_state_t;

int top_width(int layout);
int top_height(int layout);
int top_stride(int layout);             /* bytes a row */

/* The picture: top_stride() * top_height() bytes, the left pixel the high bit. */
void top_draw(const top_state_t *s, int layout, uint8_t *bits);

/* A label (side 128) or the emblem (side 32), PICO-8 colour numbers (255: nothing
 * there), as 64x64 black and white. Returns the colour most of its light is in
 * (a PICO-8 colour number), for tinting it on a colour display. */
int top_art(const uint8_t *px, int side, uint8_t *art);

/* A name as this font can write it: capitals, no accents, at most 39 characters. */
void top_title(char *dst, const char *src);

extern const uint16_t top_palette[32];  /* PICO-8's colours as RGB565 */

#ifdef __cplusplus
}
#endif

#endif
