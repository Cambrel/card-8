/* p8_lheap.h — a memory pool for Lua alone (TLSF: 4 bytes a block, no
 * poisoning, no locks), so a cart's thousands of small objects cost what
 * they are and Lua cannot fragment the rest of the machine's memory. */
#ifndef P8_LHEAP_H
#define P8_LHEAP_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the pool in mem (n bytes); more regions may be added. 0 = ok. */
int    p8_lheap_init(void *mem, size_t n);
int    p8_lheap_add(void *mem, size_t n);
/* Takes a region added with p8_lheap_add out again; only when nothing in it is
 * still in use (0 = done, -1 = in use or not a region). */
int    p8_lheap_remove(void *mem);
/* lua_Alloc */
void  *p8_lheap_alloc(void *ud, void *ptr, size_t osize, size_t nsize);
/* ordinary blocks from the same pool (NULL when it is full or not started) */
void  *p8_lheap_malloc(size_t n);
void  *p8_lheap_realloc(void *p, size_t n);
void   p8_lheap_free(void *p);
int    p8_lheap_owns(const void *p);  /* 1 = p is inside the pool */
int    p8_lheap_ready(void);
size_t p8_lheap_size(void);           /* what the pool can hold, all regions */
size_t p8_lheap_used(void);           /* taken now, with TLSF's own bytes */
size_t p8_lheap_peak(void);           /* the most taken at once since the last reset */
void   p8_lheap_reset_peak(void);
int    p8_lheap_check(void);          /* 0 = consistent */
void   p8_lheap_forget(void);         /* the pool is gone (its regions freed by the caller) */

#ifdef __cplusplus
}
#endif

#endif
