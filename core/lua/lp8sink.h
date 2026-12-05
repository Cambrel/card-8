/*
** lp8sink.h — many values straight into RAM.
**
** poke(a, ord(s, 1, n)), poke(a, unpack(t)), poke(a, peek(b, n)): PICO-8 carts
** unpack data like this, n often in the thousands. Lua would put all n values on
** its stack first (8 bytes each, the stack doubling as it grows: 64-128 KB for a
** moment). ord, unpack and peek look at what their results go into; if it is
** poke, poke2 or poke4 they store values 2..n themselves, one at a time, and
** return the first alone: RAM ends the same, the stack never grows.
*/
#ifndef lp8sink_h
#define lp8sink_h

#include "lua.h"

/* the C function running now returns its results straight into another C
 * function's call as its arguments 2.. (f(x, this(...))): that function, with
 * x pushed; else NULL, nothing pushed (lapi.c) */
LUA_API lua_CFunction lua_resultsink (lua_State *L);

typedef struct p8_sink {
  int width;            /* 1, 2 or 4: poke, poke2 or poke4 */
  unsigned addr, count; /* where value 0 goes; how many values fit */
} p8_sink;

/* n values to come: 1 if they go into poke/poke2/poke4 (the RAM checked);
 * width: only into that one (0: any) */
int p8_sink_open (lua_State *L, unsigned n, p8_sink *s, int width);
/* value i (i >= 1) is on top of the stack: stored and popped */
void p8_sink_put (lua_State *L, p8_sink *s, unsigned i);
/* value i is the integer v (ord) */
void p8_sink_put_int (p8_sink *s, unsigned i, unsigned v);
/* all stored: what poke does after writing */
void p8_sink_close (lua_State *L, p8_sink *s);
/* peek(b, n) into poke(a, ...) of the same width: bytes [src, src + len) to
 * the sink's value 1 on, as poke would have after peek read them all */
void p8_sink_copy (p8_sink *s, unsigned src, unsigned have, unsigned n);

#endif
