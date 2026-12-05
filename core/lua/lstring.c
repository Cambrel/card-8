/*
** $Id: lstring.c,v 2.26 2013/01/08 13:50:10 roberto Exp $
** String table (keeps all strings handled by Lua)
** See Copyright Notice in lua.h
*/


#include <string.h>

#define lstring_c
#define LUA_CORE

#include "lua.h"

#include "lmem.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"


/*
** Lua will use at most ~(2^LUAI_HASHLIMIT) bytes from a string to
** compute its hash
*/
#if !defined(LUAI_HASHLIMIT)
#define LUAI_HASHLIMIT		5
#endif


/*
** equality for long strings
*/
int luaS_eqlngstr (TString *a, TString *b) {
  size_t len = a->tsv.len;
  lua_assert(a->tsv.tt == LUA_TLNGSTR && b->tsv.tt == LUA_TLNGSTR);
  return (a == b) ||  /* same instance or... */
    ((len == b->tsv.len) &&  /* equal length and ... */
     (memcmp(getstr(a), getstr(b), len) == 0));  /* equal contents */
}


/*
** equality for strings
*/
int luaS_eqstr (TString *a, TString *b) {
  /* (only the parser asks.) PICO-8: while compiling, a name can have a copy in
   * RAM and one already in flash (lfunc.c): short strings equal by content */
  if (a == b) return 1;
  if (a->tsv.tt != b->tsv.tt) return 0;
  if (a->tsv.tt == LUA_TSHRSTR)
    return a->tsv.hash == b->tsv.hash && a->tsv.len == b->tsv.len &&
           memcmp(getstr(a), getstr(b), a->tsv.len) == 0;
  return luaS_eqlngstr(a, b);
}


unsigned int luaS_hash (const char *str, size_t l, unsigned int seed) {
  unsigned int h = seed ^ cast(unsigned int, l);
  size_t l1;
  size_t step = (l >> LUAI_HASHLIMIT) + 1;
  for (l1 = l; l1 >= step; l1 -= step)
    h = h ^ ((h<<5) + (h>>2) + cast_byte(str[l1 - 1]));
  return h;
}


/*
** resizes the string table
*/
void luaS_resize (lua_State *L, int newsize) {
  int i;
  stringtable *tb = &G(L)->strt;
  /* cannot resize while GC is traversing strings */
  luaC_runtilstate(L, ~bitmask(GCSsweepstring));
  if (newsize > tb->size) {
    luaM_reallocvector(L, tb->hash, tb->size, newsize, GCObject *);
    for (i = tb->size; i < newsize; i++) tb->hash[i] = NULL;
  }
  /* rehash */
  for (i=0; i<tb->size; i++) {
    GCObject *p = tb->hash[i];
    tb->hash[i] = NULL;
    while (p) {  /* for each node in the list */
      GCObject *next = gch(p)->next;  /* save next */
      unsigned int h = lmod(gco2ts(p)->hash, newsize);  /* new position */
      gch(p)->next = tb->hash[h];  /* chain it */
      tb->hash[h] = p;
      resetoldbit(p);  /* see MOVE OLD rule */
      p = next;
    }
  }
  if (newsize < tb->size) {
    /* shrinking slice must be empty */
    lua_assert(tb->hash[newsize] == NULL && tb->hash[tb->size - 1] == NULL);
    luaM_reallocvector(L, tb->hash, tb->size, newsize, GCObject *);
  }
  tb->size = newsize;
}


/*
** creates a new string object
*/
static TString *createstrobj (lua_State *L, const char *str, size_t l,
                              int tag, unsigned int h, GCObject **list) {
  TString *ts;
  size_t totalsize;  /* total size of TString object */
  totalsize = sizeof(TString) + ((l + 1) * sizeof(char));
  ts = &luaC_newobj(L, tag, totalsize, list, 0)->ts;
  ts->tsv.len = l;
  ts->tsv.hash = h;
  ts->tsv.extra = 0;
  if (G(L)->compiling) l_setbit(ts->tsv.marked, COMPILEDBIT);
  memcpy(ts+1, str, l*sizeof(char));
  ((char *)(ts+1))[l] = '\0';  /* ending 0 */
  return ts;
}


/*
** creates a new short string, inserting it into string table
*/
/*
** PICO-8: the table of short strings doubles when it can. When memory is
** short (or in pieces) it stays as it is - longer chains, a little slower -
** instead of stopping the cart over a lookup table.
*/
static void trygrow (lua_State *L) {
  global_State *g = G(L);
  stringtable *tb = &g->strt;
  int i, newsize = tb->size * 2;
  GCObject **nh;
  luaC_runtilstate(L, ~bitmask(GCSsweepstring));  /* as luaS_resize */
  nh = cast(GCObject **, (*g->frealloc)(g->ud, tb->hash,
           cast(size_t, tb->size) * sizeof(GCObject *),
           cast(size_t, newsize) * sizeof(GCObject *)));
  if (nh == NULL) return;  /* no room: as it is */
  g->GCdebt += cast(l_mem, newsize - tb->size) * sizeof(GCObject *);
  tb->hash = nh;
  for (i = tb->size; i < newsize; i++) tb->hash[i] = NULL;
  for (i = 0; i < tb->size; i++) {  /* rehash, as luaS_resize */
    GCObject *p = tb->hash[i];
    tb->hash[i] = NULL;
    while (p) {
      GCObject *next = gch(p)->next;
      unsigned int h = lmod(gco2ts(p)->hash, newsize);
      gch(p)->next = tb->hash[h];
      tb->hash[h] = p;
      resetoldbit(p);  /* see MOVE OLD rule */
      p = next;
    }
  }
  tb->size = newsize;
}


static TString *newshrstr (lua_State *L, const char *str, size_t l,
                                       unsigned int h) {
  GCObject **list;  /* (pointer to) list where it will be inserted */
  stringtable *tb = &G(L)->strt;
  TString *s;
  if (tb->nuse >= cast(lu_int32, tb->size) && tb->size <= MAX_INT/2)
    trygrow(L);  /* too crowded */
  list = &tb->hash[lmod(h, tb->size)];
  s = createstrobj(L, str, l, LUA_TSHRSTR, h, list);
  tb->nuse++;
  return s;
}


/*
** checks whether short string exists and reuses it or creates a new one
*/
/*
** PICO-8: the short strings a cart's code was compiled with (constants, names)
** are moved to flash with it (lfunc.c). They stay unique: this index, in RAM,
** is looked in before the string table, so the same text always comes back
** as the flash string once there is one.
*/
TString *luaS_flashfind (global_State *g, const char *str, size_t l,
                         unsigned int h) {
  int i;
  if (g->fstr == NULL) return NULL;
  for (i = cast_int(h & cast(unsigned int, g->fsize - 1)); g->fstr[i] != NULL;
       i = (i + 1) & (g->fsize - 1)) {
    TString *ts = g->fstr[i];
    if (ts->tsv.hash == h && ts->tsv.len == l &&
        memcmp(str, getstr(ts), l * sizeof(char)) == 0)
      return ts;
  }
  return NULL;
}


/* room for one more (kept at most 3/4 full); 0 if there is no memory for it */
int luaS_flashroom (lua_State *L) {
  global_State *g = G(L);
  int i, n;
  TString **nf;
  if ((g->fcount + 1) * 4 <= g->fsize * 3) return 1;
  n = g->fsize ? g->fsize * 2 : 64;
  nf = cast(TString **, (*g->frealloc)(g->ud, NULL, 0, cast(size_t, n) * sizeof(TString *)));
  if (nf == NULL) return 0;
  g->GCdebt += cast(l_mem, n) * sizeof(TString *);
  for (i = 0; i < n; i++) nf[i] = NULL;
  for (i = 0; i < g->fsize; i++) {
    TString *ts = g->fstr[i];
    if (ts != NULL) {
      int j = cast_int(ts->tsv.hash & cast(unsigned int, n - 1));
      while (nf[j] != NULL) j = (j + 1) & (n - 1);
      nf[j] = ts;
    }
  }
  if (g->fstr) {
    (*g->frealloc)(g->ud, g->fstr, cast(size_t, g->fsize) * sizeof(TString *), 0);
    g->GCdebt -= cast(l_mem, g->fsize) * sizeof(TString *);
  }
  g->fstr = nf;
  g->fsize = n;
  return 1;
}


void luaS_flashadd (lua_State *L, TString *ts) {
  global_State *g = G(L);
  int i = cast_int(ts->tsv.hash & cast(unsigned int, g->fsize - 1));
  while (g->fstr[i] != NULL) i = (i + 1) & (g->fsize - 1);
  g->fstr[i] = ts;
  g->fcount++;
}


static TString *internshrstr (lua_State *L, const char *str, size_t l) {
  GCObject *o;
  global_State *g = G(L);
  unsigned int h = luaS_hash(str, l, g->seed);
  TString *f = luaS_flashfind(g, str, l, h);
  if (f != NULL) return f;
  for (o = g->strt.hash[lmod(h, g->strt.size)];
       o != NULL;
       o = gch(o)->next) {
    TString *ts = rawgco2ts(o);
    if (h == ts->tsv.hash &&
        l == ts->tsv.len &&
        (memcmp(str, getstr(ts), l * sizeof(char)) == 0)) {
      if (isdead(G(L), o))  /* string is dead (but was not collected yet)? */
        changewhite(o);  /* resurrect it */
      return ts;
    }
  }
  return newshrstr(L, str, l, h);  /* not found; create a new string */
}


/*
** new string (with explicit length)
*/
TString *luaS_newlstr (lua_State *L, const char *str, size_t l) {
  if (l <= LUAI_MAXSHORTLEN)  /* short string? */
    return internshrstr(L, str, l);
  else {
    if (l + 1 > (MAX_SIZET - sizeof(TString))/sizeof(char))
      luaM_toobig(L);
    return createstrobj(L, str, l, LUA_TLNGSTR, G(L)->seed, NULL);
  }
}


/*
** new zero-terminated string
*/
TString *luaS_new (lua_State *L, const char *str) {
  return luaS_newlstr(L, str, strlen(str));
}


Udata *luaS_newudata (lua_State *L, size_t s, Table *e) {
  Udata *u;
  if (s > MAX_SIZET - sizeof(Udata))
    luaM_toobig(L);
  u = &luaC_newobj(L, LUA_TUSERDATA, sizeof(Udata) + s, NULL, 0)->u;
  u->uv.len = s;
  u->uv.metatable = NULL;
  u->uv.env = e;
  return u;
}

