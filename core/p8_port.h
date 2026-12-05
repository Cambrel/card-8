/*
 * p8_port.h — what a machine running this PICO-8 core has to provide.
 *
 * The core is femto8 (MIT, github.com/benbaker76/femto8) with a third kind of
 * platform next to its SDL and DA1470x ones: P8_PORT. Build with -DP8_PORT and
 * implement the functions below. Two ports exist: host/ (a PC, headless, for
 * tests and measurements) and cardputer/ (the M5Stack Cardputer ADV).
 */
#ifndef P8_PORT_H
#define P8_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Time since start, microseconds; and a pause. */
uint64_t port_micros(void);
void     port_sleep_ms(unsigned ms);

/* The screen. port_frame() hands out the frame the next picture goes into;
 * it may wait until the display has taken the previous one. px always holds
 * 128x128 pixels, two a byte (the low nibble is the left pixel). Usually the
 * frame is "packed": px is PICO-8's own screen and pal says which colour each
 * of the 16 values shows. With screen modes (stretch, mirror, rotation), the
 * high-colour modes or a menu on top it is not: a pixel's colour is its
 * nibble, plus 16 when its bit in hi is set. Colours are 0..15 for PICO-8's
 * standard ones and 16..31 for its secret ones (128..143 in PICO-8 terms).
 * port_present() says the frame is complete; changed = false when it is
 * identical to the one before (the port may skip sending it); dirty says
 * which rows changed. */
typedef struct {
    uint8_t packed;
    uint8_t pal[16];
    uint8_t dirty[16];          /* bit y&7 of dirty[y>>3]: row y differs from the frame before */
    uint8_t px[128 * 64];
    uint8_t hi[128 * 16];       /* not packed: bit x&7 of hi[y*16 + x/8] = pixel x of row y is a secret colour */
} p8_frame_t;

p8_frame_t *port_frame(void);
void        port_present(bool changed);

/* The buttons held now for player 0 or 1: BUTTON_MASK_* bits of p8_input.h. */
uint16_t port_buttons(int player);
/* The next key typed (for stat(30)/stat(31) and text entry): its character
 * (p8scii) or 0 when none is waiting. */
int      port_key(unsigned *scancode, unsigned *mod);
/* Asked once a frame and every few thousand Lua instructions: true when the
 * player wants to leave the cart (back to the menu). */
bool     port_wants_quit(void);

/* Memory for loading (cart files, code text): the same place as Lua's, so on
 * a small machine all the big blocks share one pool. Free with port_tmp_free. */
void    *port_tmp_alloc(size_t n);
void    *port_tmp_realloc(void *p, size_t n);
void     port_tmp_free(void *p);

/* Read-only memory (flash) for compiled code, so it does not take RAM.
 * port_code_reset() comes before each cart's code is compiled (nothing put
 * before is used any more); port_code_put() copies n bytes there and returns
 * where they are now, or NULL (no room: they stay in RAM); port_code_owns()
 * says whether p points there. A port without such memory: NULL and 0.
 * port_code_strip(): 1 = compile without line numbers and local names (error
 * messages get vaguer, RAM is saved) - for when there is no such memory. */
void        port_code_reset(void);
const void *port_code_put(const void *data, size_t n);
int         port_code_owns(const void *p);
int         port_code_strip(void);

/* Memory for Lua. Same contract as lua_Alloc (nsize 0 = free). A port can put
 * a cap here so a cart that wants too much gets Lua's "not enough memory"
 * error instead of bringing the machine down. */
void    *port_lua_alloc(void *ud, void *ptr, size_t osize, size_t nsize);

#ifdef __cplusplus
}
#endif

#endif
