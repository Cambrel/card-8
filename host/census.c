/* census.c — what Lua's heap holds, by kind (PC test build only). */
#include "lua.h"
#include "lstate.h"
#include "lobject.h"
#include "lfunc.h"
#include "lstring.h"
#include "ltable.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

void p8_lua_census(lua_State *L, char *out, int n)
{
    global_State *g = G(L);
    size_t proto = 0, code = 0, line = 0, k = 0, locv = 0, upd = 0, subp = 0, tab = 0, tarr = 0, tnode = 0,
           lcl = 0, ccl = 0, upv = 0, str = 0, ud = 0, th = 0;
    int nproto = 0, ntab = 0, nstr = 0, ninsn = 0, nlng = 0, nshapedt = 0;
    size_t lng = 0;
    for (GCObject *o = g->allgc; o; o = gch(o)->next) {
        switch (gch(o)->tt) {
        case LUA_TPROTO: {
            Proto *f = gco2p(o); nproto++;
            proto += sizeof(Proto); code += f->sizecode * sizeof(Instruction); ninsn += f->sizecode;
            line += f->sizelineinfo * sizeof(lu_line); k += f->sizek * sizeof(TValue);
            locv += f->sizelocvars * sizeof(LocVar); upd += f->sizeupvalues * sizeof(Upvaldesc);
            subp += f->sizep * sizeof(Proto *);
            break; }
        case LUA_TTABLE: {
            Table *t = gco2t(o); ntab++;
            tab += sizeof(Table); tarr += t->sizearray * sizeof(TValue);
            if (isshaped(t)) { tnode += partsize(t->lsizenode); nshapedt++; }
            else if (t->lastfree || t->lsizenode) tnode += sizenode(t) * sizeof(Node);
            break; }
        case LUA_TLCL: lcl += sizeLclosure(gco2lcl(o)->nupvalues); break;
        case LUA_TCCL: ccl += sizeCclosure(gco2ccl(o)->nupvalues); break;
        case LUA_TUPVAL: upv += sizeof(UpVal); break;
        case LUA_TUSERDATA: ud += sizeudata(gco2u(o)); break;
        case LUA_TTHREAD: th += sizeof(lua_State) + gco2th(o)->stacksize * sizeof(TValue); break;
        case LUA_TLNGSTR: nlng++; lng += sizestring(gco2ts(o)); break;
        }
    }
    if (getenv("P8HOST_SHAPES")) {   /* how full the hash parts are, and which globals hold many tables */
        static int hist[17][70];        /* [log2 size][keys used] */
        memset(hist, 0, sizeof hist);
        for (GCObject *o = g->allgc; o; o = gch(o)->next) {
            if (gch(o)->tt != LUA_TTABLE) continue;
            Table *t = gco2t(o);
            if (isshaped(t)) continue;
            if (!(t->lastfree || t->lsizenode)) { hist[16][0]++; continue; }
            int used = 0;
            for (int j = 0; j < sizenode(t); j++) if (!ttisnil(gval(gnode(t, j)))) used++;
            if (t->lsizenode < 16 && used < 70) hist[t->lsizenode][used]++;
        }
        fprintf(stderr, "no hash: %d\n", hist[16][0]);
        for (int b = 0; b < 16; b++)
            for (int u = 0; u < 70; u++) if (hist[b][u]) fprintf(stderr, "hash %5d slots, %2d used: %d\n", 1 << b, u, hist[b][u]);
        const TValue *G_ = luaH_getint(hvalue(&g->l_registry), LUA_RIDX_GLOBALS);
        Table *gt = hvalue(G_);
        for (int j = 0; j < sizenode(gt); j++) {
            Node *nd = gnode(gt, j);
            if (!ttistable(gval(nd))) continue;
            Table *a = hvalue(gval(nd));
            int n = 0;
            for (int i = 0; i < a->sizearray; i++) if (ttistable(&a->array[i])) n++;
            TValue key; getnodekey(&key, nd);
            if (n > 20 && ttisstring(&key)) fprintf(stderr, "global %s: %d tables\n", getstr(rawtsvalue(&key)), n);
        }
    }
    /* what two layouts would save: shapes (small tables keyed only by short strings
     * keep values only, 8 bytes each, capacity in steps of 4; the keys shared) and
     * right-sized hashes (no power-of-two rounding) */
    size_t save_shape = 0, save_exact = 0; int nshaped = 0;
    for (GCObject *o = g->allgc; o; o = gch(o)->next) {
        if (gch(o)->tt != LUA_TTABLE) continue;
        Table *t = gco2t(o);
        if (isshaped(t) || !(t->lastfree || t->lsizenode)) continue;
        int used = 0, strs = 1;
        for (int j = 0; j < sizenode(t); j++) {
            Node *nd = gnode(t, j);
            if (ttisnil(gval(nd))) continue;
            used++;
            if (keytt(nd) != ctb(LUA_TSHRSTR)) strs = 0;
        }
        size_t now = (size_t)sizenode(t) * sizeof(Node);
        save_exact += (size_t)(sizenode(t) - used) * sizeof(Node);
        if (strs && used <= 32 && !(t->metatable && gfasttm(g, t->metatable, TM_MODE))) {
            int cap = (used + 3) & ~3;
            if (now > (size_t)cap * sizeof(TValue)) save_shape += now - (size_t)cap * sizeof(TValue);
            nshaped++;
        }
    }
    size_t aslack = 0;                   /* array slots past the last value */
    for (GCObject *o = g->allgc; o; o = gch(o)->next) {
        if (gch(o)->tt != LUA_TTABLE) continue;
        Table *t = gco2t(o);
        int last = t->sizearray;
        while (last > 0 && ttisnil(&t->array[last - 1])) last--;
        aslack += (size_t)(t->sizearray - last) * sizeof(TValue);
    }
    size_t klong = 0; int nklong = 0;    /* long strings that are constants of some function */
    for (GCObject *o = g->allgc; o; o = gch(o)->next) {
        if (gch(o)->tt != LUA_TPROTO) continue;
        Proto *f = gco2p(o);
        for (int i = 0; i < f->sizek; i++)
            if (ttype(&f->k[i]) == LUA_TLNGSTR) { klong += sizestring(&rawtsvalue(&f->k[i])->tsv); nklong++; }
    }
    /* short strings only functions refer to (constants, names of locals and
     * upvalues, the source): what moving them to flash could save */
    size_t kshort = 0; int nkshort = 0;
    {
        static void *seen[65536]; int nseen = 0;
        for (GCObject *o = g->allgc; o; o = gch(o)->next) {
            if (gch(o)->tt != LUA_TPROTO) continue;
            Proto *f = gco2p(o);
            for (int i = 0; i < f->sizek + f->sizelocvars + f->sizeupvalues; i++) {
                TString *ts = NULL;
                if (i < f->sizek) { if (ttisshrstring(&f->k[i])) ts = rawtsvalue(&f->k[i]); }
                else if (i < f->sizek + f->sizelocvars) ts = f->locvars[i - f->sizek].varname;
                else ts = f->upvalues[i - f->sizek - f->sizelocvars].name;
                if (!ts || ts->tsv.tt != LUA_TSHRSTR) continue;
                int dup = 0;
                for (int j = 0; j < nseen; j++) if (seen[j] == ts) { dup = 1; break; }
                if (dup || nseen >= 65536) continue;
                seen[nseen++] = ts;
                kshort += sizestring(&ts->tsv) + 4 + sizeof(GCObject *); nkshort++;
            }
        }
    }
    for (int i = 0; i < g->strt.size; i++)
        for (GCObject *o = g->strt.hash[i]; o; o = gch(o)->next) { nstr++; str += sizestring(gco2ts(o)); }
    str += g->strt.size * sizeof(GCObject *);
    snprintf(out, n,
        "\"census\":{\"protos\":%d,\"insns\":%d,\"proto_hdr\":%zu,\"code\":%zu,\"lineinfo\":%zu,\"consts\":%zu,"
        "\"locvars\":%zu,\"upvaldesc\":%zu,\"subp\":%zu,\"tables\":%d,\"table_hdr\":%zu,\"arrays\":%zu,\"nodes\":%zu,"
        "\"lclosures\":%zu,\"cclosures\":%zu,\"upvals\":%zu,\"strings\":%d,\"string_bytes\":%zu,\"userdata\":%zu,\"threads\":%zu,\"long_strings\":%d,\"long_bytes\":%zu,\"save_shape\":%zu,\"save_exact\":%zu,\"shaped\":%d,\"k_long\":%zu,\"k_long_n\":%d,\"aslack\":%zu,\"k_short\":%zu,\"k_short_n\":%d,\"shaped_tables\":%d,\"shape_bytes\":%u}",
        nproto, ninsn, proto, code, line, k, locv, upd, subp, ntab, tab, tarr, tnode, lcl, ccl, upv, nstr, str, ud, th, nlng, lng, save_shape, save_exact, nshaped, klong, nklong, aslack, kshort, nkshort, nshapedt, (unsigned)g->shapebytes);
}
