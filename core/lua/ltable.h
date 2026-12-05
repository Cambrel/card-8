/*
** $Id: ltable.h,v 2.16.1.1 2013/04/12 18:48:47 roberto Exp roberto $
** Lua tables (hash)
** See Copyright Notice in lua.h
*/

#ifndef ltable_h
#define ltable_h

#include <stddef.h>
#include "lobject.h"


#define gnode(t,i)	(&(t)->node[i])
#define gval(n)		(&(n)->i_val)
#define gnext(n)	((n)->u.next)          /* index of the chain's next node, NOCHAIN at its end */
#define NOCHAIN		(-1)
#define MAXHBITS	15                    /* hash parts up to 2^15 nodes (gnext is a short) */

/* the key of a node (not a TValue: see Node in lobject.h) */
#define keytt(n)		((n)->u.key_tt)
#define keyval(n)		((n)->u.key_val)
#define keyisnil(n)		(keytt(n) == LUA_TNIL)
#define keyisdead(n)		(keytt(n) == LUA_TDEADKEY)
#define keyiscollectable(n)	(keytt(n) & BIT_ISCOLLECTABLE)
#define gckey(n)		(keyval(n).gc)
#define setkeydead(n)		(keytt(n) = LUA_TDEADKEY)    /* keeps the object, for 'next' */
#define setnodekey(n,obj) \
  { Node *n_ = (n); const TValue *io_ = (obj); n_->u.key_val = io_->value_; n_->u.key_tt = io_->tt_; }
#define getnodekey(obj,n) \
  { TValue *io_ = (obj); const Node *n_ = (n); io_->value_ = n_->u.key_val; io_->tt_ = n_->u.key_tt; }

#define invalidateTMcache(t)	((t)->flags = 0)

/* the node, given the value of a table entry (the value is at its start) */
#define nodefromval(v)	cast(Node *, (v))


/*
** PICO-8: shapes. A table whose hash part holds only short-string keys (an
** object: x, y, dx, spr...) keeps its values alone, in the order the keys
** came; the keys are in its Shape, which every table with the same keys in
** the same order shares. 8 bytes an entry instead of a 12-byte node in a
** power-of-two array. Anything else turns it into an ordinary hash table.
*/
#define MAXSHAPEKEYS	16

typedef struct KeyArr {   /* keys, shared along a chain of shapes */
  lu_byte fill;           /* how many are taken */
  TString *k[MAXSHAPEKEYS];
} KeyArr;

typedef struct Shape {
  struct Shape *next;     /* all shapes (global_State 'shapes') */
  struct Shape *parent;
  struct Shape *kids;     /* shapes one key longer */
  struct Shape *sib;      /* the next of its parent's kids */
  KeyArr *keys;           /* its keys are keys->k[0 .. n-1] */
  lu_int32 bloom;         /* bit (hash & 31) of each of its keys */
  lu_byte n;              /* number of keys */
  lu_byte owner;          /* it allocated 'keys' */
  lu_byte mark;           /* a table used it this GC cycle (global_State 'shapemark') */
} Shape;

typedef struct ShapedPart {   /* t->node of a shaped table */
  Shape *shape;
  TValue v[1];            /* t->lsizenode of them; v[i] is keys->k[i]'s value */
} ShapedPart;

#define isshaped(t)	((t)->lastfree == NULL)
#define spart(t)	cast(ShapedPart *, (t)->node)
#define partsize(cap)	(offsetof(ShapedPart, v) + cast(size_t, (cap)) * sizeof(TValue))

LUAI_FUNC TString *luaH_strkey (Table *t, const TValue *v);
LUAI_FUNC void luaH_shapehint (lua_State *L, Table *t, int n);
LUAI_FUNC void luaH_freeshapes (lua_State *L);
LUAI_FUNC void luaH_sweepshapes (lua_State *L);

LUAI_FUNC const TValue *luaH_getint (Table *t, int key);
LUAI_FUNC void luaH_setint (lua_State *L, Table *t, int key, TValue *value);
LUAI_FUNC const TValue *luaH_getstr (Table *t, TString *key);
LUAI_FUNC const TValue *luaH_get (Table *t, const TValue *key);
LUAI_FUNC TValue *luaH_newkey (lua_State *L, Table *t, const TValue *key);
LUAI_FUNC TValue *luaH_set (lua_State *L, Table *t, const TValue *key);
LUAI_FUNC Table *luaH_new (lua_State *L);
LUAI_FUNC void luaH_resize (lua_State *L, Table *t, int nasize, int nhsize);
LUAI_FUNC void luaH_resizearray (lua_State *L, Table *t, int nasize);
LUAI_FUNC void luaH_free (lua_State *L, Table *t);
LUAI_FUNC int luaH_next (lua_State *L, Table *t, StkId key);
LUAI_FUNC int luaH_getn (Table *t);


#if defined(LUA_DEBUG)
LUAI_FUNC Node *luaH_mainposition (const Table *t, const TValue *key);
LUAI_FUNC int luaH_isdummy (Node *n);
#endif


#endif
