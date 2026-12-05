/*
** $Id: lfunc.h,v 2.8 2012/05/08 13:53:33 roberto Exp $
** Auxiliary functions to manipulate prototypes and closures
** See Copyright Notice in lua.h
*/

#ifndef lfunc_h
#define lfunc_h


#include "lobject.h"


#define sizeCclosure(n)	(cast(int, sizeof(CClosure)) + \
                         cast(int, sizeof(TValue)*((n)-1)))

#define sizeLclosure(n)	(cast(int, sizeof(LClosure)) + \
                         cast(int, sizeof(TValue *)*((n)-1)))


LUAI_FUNC Proto *luaF_newproto (lua_State *L);
LUAI_FUNC Closure *luaF_newCclosure (lua_State *L, int nelems);
LUAI_FUNC Closure *luaF_newLclosure (lua_State *L, int nelems);
LUAI_FUNC UpVal *luaF_newupval (lua_State *L);
LUAI_FUNC UpVal *luaF_findupval (lua_State *L, StkId level);
LUAI_FUNC void luaF_close (lua_State *L, StkId level);
LUAI_FUNC void luaF_freeproto (lua_State *L, Proto *f);
LUAI_FUNC void luaF_freeupval (lua_State *L, UpVal *uv);
LUAI_FUNC const char *luaF_getlocalname (const Proto *func, int local_number,
                                         int pc);


#ifdef P8_PORT
/* PICO-8 port: compiled code out of RAM. When a function is finished
** compiling, its arrays (code, constants, inner functions, upvalue and debug
** information) are handed to sink, which copies them somewhere read-only
** (flash) and returns the copy, or NULL to keep them in RAM; owns says which
** pointers are such copies (never freed). strip: drop line numbers and local
** variable names (they only make error messages better). */
typedef const void *(*luai_Sink)(const void *data, size_t n);
LUAI_FUNC void luaF_setsink (luai_Sink sink, int (*owns)(const void *p), int strip);
LUAI_FUNC void luaF_finish (lua_State *L, Proto *f);
LUAI_FUNC int luaF_stripping (void);
#endif

#endif
