/* p8_lheap.c — see p8_lheap.h. */
#include "p8_lheap.h"
#include "tlsf.h"

static tlsf_t pool;
static size_t total, used, peak;
static struct { const char *lo, *hi; void *tlsf_pool; } regions[16];
static int nregions;

static void note_region(void *mem, size_t n, void *tp)
{
    if (nregions < 16) {
        regions[nregions].lo = (const char *)mem;
        regions[nregions].hi = (const char *)mem + n;
        regions[nregions].tlsf_pool = tp;
        nregions++;
    }
}

int p8_lheap_init(void *mem, size_t n)
{
    nregions = 0;
    pool = tlsf_create_with_pool(mem, n);
    if (!pool) return -1;
    note_region(mem, n, tlsf_get_pool(pool));
    total = n - tlsf_size() - tlsf_pool_overhead();
    used = peak = 0;
    return 0;
}

int p8_lheap_add(void *mem, size_t n)
{
    pool_t tp;
    if (!pool || nregions >= 16 || !(tp = tlsf_add_pool(pool, mem, n))) return -1;
    note_region(mem, n, tp);
    total += n - tlsf_pool_overhead();
    return 0;
}

static void count_used(void *ptr, size_t size, int is_used, void *user)
{
    (void)ptr; (void)size;
    if (is_used) ++*(int *)user;
}

int p8_lheap_remove(void *mem)
{
    for (int i = 1; i < nregions; i++) {          /* not the first: TLSF's own state is in it */
        if (regions[i].lo != (const char *)mem) continue;
        int in_use = 0;
        tlsf_walk_pool(regions[i].tlsf_pool, count_used, &in_use);
        if (in_use) return -1;
        tlsf_remove_pool(pool, regions[i].tlsf_pool);
        total -= (size_t)(regions[i].hi - regions[i].lo) - tlsf_pool_overhead();
        regions[i] = regions[--nregions];
        return 0;
    }
    return -1;
}

static size_t cost(void *p) { return p ? tlsf_block_size(p) + tlsf_alloc_overhead() : 0; }

void *p8_lheap_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    (void)ud; (void)osize;
    if (nsize == 0) {
        if (ptr) {
            used -= cost(ptr);
            tlsf_free(pool, ptr);
        }
        return NULL;
    }
    size_t was = cost(ptr);
    void *p = tlsf_realloc(pool, ptr, nsize);
    if (!p) return NULL;                  /* Lua collects everything it can and tries once more */
    used = used - was + cost(p);
    if (used > peak) peak = used;
    return p;
}

void *p8_lheap_malloc(size_t n) { return pool ? p8_lheap_alloc(NULL, NULL, 0, n ? n : 1) : NULL; }
void *p8_lheap_realloc(void *p, size_t n) { return pool ? p8_lheap_alloc(NULL, p, 0, n ? n : 1) : NULL; }
void p8_lheap_free(void *p) { if (p && pool) p8_lheap_alloc(NULL, p, 0, 0); }
int p8_lheap_ready(void) { return pool != NULL; }

int p8_lheap_owns(const void *p)
{
    for (int i = 0; i < nregions; i++)
        if ((const char *)p >= regions[i].lo && (const char *)p < regions[i].hi) return 1;
    return 0;
}

size_t p8_lheap_size(void) { return total; }
size_t p8_lheap_used(void) { return used; }
size_t p8_lheap_peak(void) { return peak; }
void p8_lheap_reset_peak(void) { peak = used; }
int p8_lheap_check(void) { return pool ? tlsf_check(pool) : -1; }

/* Stops using the pool (its regions are the caller's to free). */
void p8_lheap_forget(void)
{
    pool = NULL;
    nregions = 0;
    total = used = peak = 0;
}
