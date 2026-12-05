/*
** $Id: lfunc.c,v 2.30 2012/10/03 12:36:46 roberto Exp $
** Auxiliary functions to manipulate prototypes and closures
** See Copyright Notice in lua.h
*/


#include <stddef.h>

#define lfunc_c
#define LUA_CORE

#include "lua.h"

#include "lfunc.h"
#include "lgc.h"
#include "lmem.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"



Closure *luaF_newCclosure (lua_State *L, int n) {
  Closure *c = &luaC_newobj(L, LUA_TCCL, sizeCclosure(n), NULL, 0)->cl;
  c->c.nupvalues = cast_byte(n);
  return c;
}


Closure *luaF_newLclosure (lua_State *L, int n) {
  Closure *c = &luaC_newobj(L, LUA_TLCL, sizeLclosure(n), NULL, 0)->cl;
  c->l.p = NULL;
  c->l.nupvalues = cast_byte(n);
  while (n--) c->l.upvals[n] = NULL;
  return c;
}


UpVal *luaF_newupval (lua_State *L) {
  UpVal *uv = &luaC_newobj(L, LUA_TUPVAL, sizeof(UpVal), NULL, 0)->uv;
  uv->v = &uv->u.value;
  setnilvalue(uv->v);
  return uv;
}


UpVal *luaF_findupval (lua_State *L, StkId level) {
  global_State *g = G(L);
  GCObject **pp = &L->openupval;
  UpVal *p;
  UpVal *uv;
  while (*pp != NULL && (p = gco2uv(*pp))->v >= level) {
    GCObject *o = obj2gco(p);
    lua_assert(p->v != &p->u.value);
    lua_assert(!isold(o) || isold(obj2gco(L)));
    if (p->v == level) {  /* found a corresponding upvalue? */
      if (isdead(g, o))  /* is it dead? */
        changewhite(o);  /* resurrect it */
      return p;
    }
    pp = &p->next;
  }
  /* not found: create a new one */
  uv = &luaC_newobj(L, LUA_TUPVAL, sizeof(UpVal), pp, 0)->uv;
  uv->v = level;  /* current value lives in the stack */
  uv->u.l.prev = &g->uvhead;  /* double link it in `uvhead' list */
  uv->u.l.next = g->uvhead.u.l.next;
  uv->u.l.next->u.l.prev = uv;
  g->uvhead.u.l.next = uv;
  lua_assert(uv->u.l.next->u.l.prev == uv && uv->u.l.prev->u.l.next == uv);
  return uv;
}


static void unlinkupval (UpVal *uv) {
  lua_assert(uv->u.l.next->u.l.prev == uv && uv->u.l.prev->u.l.next == uv);
  uv->u.l.next->u.l.prev = uv->u.l.prev;  /* remove from `uvhead' list */
  uv->u.l.prev->u.l.next = uv->u.l.next;
}


void luaF_freeupval (lua_State *L, UpVal *uv) {
  if (uv->v != &uv->u.value)  /* is it open? */
    unlinkupval(uv);  /* remove from open list */
  luaM_free(L, uv);  /* free upvalue */
}


void luaF_close (lua_State *L, StkId level) {
  UpVal *uv;
  global_State *g = G(L);
  while (L->openupval != NULL && (uv = gco2uv(L->openupval))->v >= level) {
    GCObject *o = obj2gco(uv);
    lua_assert(!isblack(o) && uv->v != &uv->u.value);
    L->openupval = uv->next;  /* remove from `open' list */
    if (isdead(g, o))
      luaF_freeupval(L, uv);  /* free upvalue */
    else {
      unlinkupval(uv);  /* remove upvalue from 'uvhead' list */
      setobj(L, &uv->u.value, uv->v);  /* move value to upvalue slot */
      uv->v = &uv->u.value;  /* now current value lives here */
      gch(o)->next = g->allgc;  /* link upvalue into 'allgc' list */
      g->allgc = o;
      luaC_checkupvalcolor(g, uv);
    }
  }
}


Proto *luaF_newproto (lua_State *L) {
  Proto *f = &luaC_newobj(L, LUA_TPROTO, sizeof(Proto), NULL, 0)->p;
  f->k = NULL;
  f->sizek = 0;
  f->p = NULL;
  f->sizep = 0;
  f->code = NULL;
  f->cache = NULL;
  f->sizecode = 0;
  f->lineinfo = NULL;
  f->sizelineinfo = 0;
  f->upvalues = NULL;
  f->sizeupvalues = 0;
  f->numparams = 0;
  f->is_vararg = 0;
  f->maxstacksize = 0;
  f->locvars = NULL;
  f->sizelocvars = 0;
  f->linedefined = 0;
  f->lastlinedefined = 0;
  f->source = NULL;
  return f;
}


#ifdef P8_PORT
static luai_Sink sink_fn;
static int (*sink_owns)(const void *p);
static int sink_strip;

void luaF_setsink (luai_Sink sink, int (*owns)(const void *p), int strip) {
  sink_fn = sink;
  sink_owns = owns;
  sink_strip = strip;
}

int luaF_stripping (void) {
  return sink_strip;
}

static int sunk (const void *p) {
  return p != NULL && sink_owns != NULL && sink_owns(p);
}

/* one array to the sink; the RAM copy is freed once the sink has it */
static void *tosink (lua_State *L, void *arr, size_t n) {
  const void *c;
  if (arr == NULL || n == 0 || sink_fn == NULL || sunk(arr)) return arr;
  c = sink_fn(arr, n);
  if (c == NULL) return arr;
  luaM_freemem(L, arr, n);
  return (void *)c;
}

/* PICO-8 carts keep levels, graphics and text in long string constants: those
 * go with the code. The copy there is never marked (made black and fixed: the
 * collector writes only to white objects), is in no list, and has its hash
 * (tables would write it); the one in RAM is freed with the parse. */
static void longstrings_tosink (lua_State *L, Proto *f) {
  int i;
  UNUSED(L);
  for (i = 0; i < f->sizek; i++) {
    TValue *o = &f->k[i];
    if (ttislngstring(o)) {
      TString *ts = rawtsvalue(o);
      GCObject *next = ts->tsv.next;
      lu_byte marked = ts->tsv.marked;
      const void *c;
      if (sunk(ts)) continue;
      if (ts->tsv.extra == 0) {   /* as ltable.c's mainposition would */
        ts->tsv.hash = luaS_hash(getstr(ts), ts->tsv.len, ts->tsv.hash);
        ts->tsv.extra = 1;
      }
      ts->tsv.next = NULL;
      ts->tsv.marked = bitmask(BLACKBIT) | bitmask(FIXEDBIT);
      c = sink_fn(ts, sizestring(&ts->tsv));
      ts->tsv.next = next;
      ts->tsv.marked = marked;
      if (c != NULL) val_(o).gc = cast(GCObject *, cast(void *, c));
    }
  }
}

/* a short string made while compiling, to flash (once: the index finds it
 * after that); anything else, or no room, as it is */
static TString *shortstring_tosink (lua_State *L, TString *ts) {
  global_State *g = G(L);
  TString *c;
  GCObject *next;
  lu_byte marked;
  if (ts == NULL || ts->tsv.tt != LUA_TSHRSTR || sunk(ts)) return ts;
  c = luaS_flashfind(g, getstr(ts), ts->tsv.len, ts->tsv.hash);
  if (c != NULL) return c;
  if (!testbit(ts->tsv.marked, COMPILEDBIT) || g->fstr_off || !luaS_flashroom(L))
    return ts;
  next = ts->tsv.next;
  marked = ts->tsv.marked;
  ts->tsv.next = NULL;
  ts->tsv.marked = bitmask(BLACKBIT) | bitmask(FIXEDBIT);   /* never marked, never swept */
  c = cast(TString *, cast(void *, sink_fn(ts, sizestring(&ts->tsv))));
  ts->tsv.next = next;
  ts->tsv.marked = marked;
  if (c == NULL) {   /* flash full: none from now on, so every copy stays one string */
    g->fstr_off = 1;
    return ts;
  }
  luaS_flashadd(L, c);
  return c;
}

static void shortstrings_tosink (lua_State *L, Proto *f) {
  int i;
  for (i = 0; i < f->sizek; i++) {
    TValue *o = &f->k[i];
    if (ttisshrstring(o)) val_(o).gc = cast(GCObject *, shortstring_tosink(L, rawtsvalue(o)));
  }
  for (i = 0; i < f->sizelocvars; i++)
    f->locvars[i].varname = shortstring_tosink(L, f->locvars[i].varname);
  for (i = 0; i < f->sizeupvalues; i++)
    f->upvalues[i].name = shortstring_tosink(L, f->upvalues[i].name);
}

void luaF_finish (lua_State *L, Proto *f) {
  if (sink_fn != NULL && !sunk(f->k)) longstrings_tosink(L, f);
  if (sink_fn != NULL && !sunk(f->k) && !sunk(f->locvars) && !sunk(f->upvalues))
    shortstrings_tosink(L, f);
  if (sink_strip) {
    int i;
    luaM_freearray(L, f->locvars, f->sizelocvars);
    f->locvars = NULL;
    f->sizelocvars = 0;
    for (i = 0; i < f->sizeupvalues; i++) f->upvalues[i].name = NULL;
  }
  f->code = (Instruction *)tosink(L, f->code, f->sizecode * sizeof(Instruction));
  f->k = (TValue *)tosink(L, f->k, f->sizek * sizeof(TValue));
  f->p = (Proto **)tosink(L, f->p, f->sizep * sizeof(Proto *));
  f->lineinfo = (lu_line *)tosink(L, f->lineinfo, f->sizelineinfo * sizeof(lu_line));
  f->locvars = (LocVar *)tosink(L, f->locvars, f->sizelocvars * sizeof(LocVar));
  f->upvalues = (Upvaldesc *)tosink(L, f->upvalues, f->sizeupvalues * sizeof(Upvaldesc));
}
#define freearr(L, a, n) { if (!sunk(a)) luaM_freearray(L, a, n); }
#else
#define freearr(L, a, n) luaM_freearray(L, a, n)
#endif

void luaF_freeproto (lua_State *L, Proto *f) {
  freearr(L, f->code, f->sizecode);
  freearr(L, f->p, f->sizep);
  freearr(L, f->k, f->sizek);
  freearr(L, f->lineinfo, f->sizelineinfo);
  freearr(L, f->locvars, f->sizelocvars);
  freearr(L, f->upvalues, f->sizeupvalues);
  luaM_free(L, f);
}


/*
** Look for n-th local variable at line `line' in function `func'.
** Returns NULL if not found.
*/
const char *luaF_getlocalname (const Proto *f, int local_number, int pc) {
  int i;
  for (i = 0; i<f->sizelocvars && f->locvars[i].startpc <= pc; i++) {
    if (pc < f->locvars[i].endpc) {  /* is variable active? */
      local_number--;
      if (local_number == 0)
        return getstr(f->locvars[i].varname);
    }
  }
  return NULL;  /* not found */
}

