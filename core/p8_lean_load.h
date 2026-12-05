/* p8_lean_load.h — reading carts with little memory (see p8_lean_load.c). */
#ifndef P8_LEAN_LOAD_H
#define P8_LEAN_LOAD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Reads a .p8 or .p8.png. rom (0x4300 bytes) gets the cart's data, code a
 * malloc'd string with its code (free it), label 128x128 colour numbers
 * 0..31 (the cart's picture). Any of the three may be NULL: not wanted.
 * Returns 0, or -1 with the reason in p8_lean_error. */
int p8_lean_load(const char *path, uint8_t *rom, char **code, uint8_t *label);
extern const char *p8_lean_error;
/* When set, 32 KB (TINFL_LZ_DICT_SIZE) the loader may use as its window instead
 * of allocating one: PICO-8's upper RAM while a cart starts. */
extern uint8_t *p8_lean_window;

/* The same, with the cart's ROM (0x4300 bytes) written to rom_path and its
 * code (as text) to code_path instead of memory: less memory while loading. */
int p8_lean_load_files(const char *path, const char *rom_path, const char *code_path);

#ifdef __cplusplus
}
#endif

#endif
