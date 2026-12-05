/*
 * host.c — the PICO-8 core on a PC, without a window: for tests and for
 * measuring what a cart costs before it goes near the Cardputer.
 *
 *   p8host CART [--frames N] [--keys SPEC] [--dump DIR] [--every K]
 *               [--wav FILE] [--cap BYTES] [--json FILE]
 *
 * Built 32-bit (-m32) so pointers and Lua's objects have the ESP32's sizes and
 * the memory figures carry over. Time is virtual: a frame takes exactly 1/30 s
 * (or 1/60), so runs are repeatable.
 *
 * --keys: frame ranges and the buttons held, e.g. "40-41:X,60-200:R,90-92:O"
 * (L R U D O X, P = pause; a single frame "70:O").
 */
#define _GNU_SOURCE
#include <malloc.h>
#include <sys/mman.h>
#include <stdio.h>
#include <execinfo.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "p8_port.h"
#include "p8_emu.h"
#include "p8_input.h"
#include "p8_lua.h"
#include "p8_audio.h"
#include "p8_lean_load.h"
#include "p8_lheap.h"

int parse_cart_file(const char *file_name, uint8_t *memory, uint8_t *file_buffer, uint8_t *decompression_buffer, char *lua_script_out, uint8_t *label_image);

const char *femto8_version = "1.0.00-port";
void render_sounds(int16_t *buffer, int total_samples);

/* ---- counters ----------------------------------------------------------- */
unsigned long long g_insns;                       /* incremented by the VM (P8_COUNT_INSN) */
static uint64_t frame_insns_start, max_frame_insns, max_frame_at;
static unsigned frames, changed_frames, max_frames = 300;
static size_t lua_now, lua_peak, lua_cap, lua_biggest, lua_peak_at_frame;
static unsigned long lua_allocs;
static long lua_blocks, lua_blocks_at_live;
static unsigned size_hist[64];
static size_t c_now, c_peak;
static int lua_refused;
static double audio_seconds_cpu;
static unsigned audio_samples;

/* ---- options ------------------------------------------------------------ */
static const char *dump_dir, *wav_path, *json_path;
static int gc_pause = 0, gc_stepmul = 0, live_every = 0;
static size_t live_max;
static char census[1024] = "\"census\":{}";
struct lua_State; extern struct lua_State *L;
void p8_lua_census(struct lua_State *L, char *out, int n);
static size_t compile_peak, frame_peak, load_pool_peak, compile_pool_peak;
static unsigned live_max_at;
static unsigned dump_every = 1, cycles = 1;
struct range { unsigned from, to; uint16_t mask; };
static struct range keys[256];
static int nkeys;

/* ---- time: virtual ------------------------------------------------------ */
static uint64_t vclock = 1000000;
/* P8HOST_SLOW=K: the clock also counts the work done, K times over (a CPU K times slower: for frame skipping) */
static double slow_k = -1, slow_start;
static double thread_us(void);
uint64_t port_micros(void)
{
    if (slow_k < 0) { slow_k = getenv("P8HOST_SLOW") ? atof(getenv("P8HOST_SLOW")) : 0; slow_start = thread_us(); }
    return vclock + (uint64_t)(slow_k > 0 ? (thread_us() - slow_start) * slow_k : 0);
}
void port_sleep_ms(unsigned ms) { vclock += (uint64_t)ms * 1000; }

/* ---- C heap, watched through --wrap ------------------------------------- */
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
static void c_add(void *p) { if (p) { c_now += malloc_usable_size(p); if (c_now > c_peak) c_peak = c_now; } }
static void c_sub(void *p) { if (p) { size_t n = malloc_usable_size(p); c_now = n > c_now ? 0 : c_now - n; } }
void *__wrap_malloc(size_t n) { void *p = __real_malloc(n); c_add(p); return p; }
void *__wrap_calloc(size_t a, size_t b) { void *p = __real_calloc(a, b); c_add(p); return p; }
void *__wrap_realloc(void *o, size_t n) { c_sub(o); void *p = __real_realloc(o, n); c_add(p ? p : (n ? o : NULL)); return p; }
void __wrap_free(void *p) { c_sub(p); __real_free(p); }
time_t __wrap_time(time_t *t) { if (t) *t = 1700000000; return 1700000000; }   /* same seed every run */

/* ---- Lua's memory ------------------------------------------------------- */
void *port_lua_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    (void)ud;
    if (!ptr) osize = 0;
    if (nsize == 0) {
        if (ptr) { lua_blocks--; if (osize < 512) size_hist[osize / 8]--; }
        lua_now -= osize;
        if (ptr) memset(ptr, 0xdd, osize);   /* anything still using it reads junk at once */
        p8_lheap_alloc(ud, ptr, osize, 0);
        return NULL;
    }
    if (ptr && nsize < osize) memset((char *)ptr + nsize, 0xdd, osize - nsize);
    void *p = p8_lheap_alloc(ud, ptr, osize, nsize);
    if (!p) {
        lua_refused++;
        if (getenv("P8HOST_FAILBT")) {      /* who was refused: offsets from port_lua_alloc, for addr2line */
            void *bt[16]; int n = backtrace(bt, 16);
            fprintf(stderr, "refused %zu %zu:", nsize, osize);
            for (int i = 1; i < n; i++) fprintf(stderr, " %lx", (unsigned long)((char *)bt[i] - (char *)port_lua_alloc));
            fprintf(stderr, "\n");
        }
        return NULL;
    }
    if (!ptr) lua_blocks++;
    if (ptr && osize < 512) size_hist[osize / 8]--;
    if (nsize < 512) size_hist[nsize / 8]++;
    lua_now = lua_now - osize + nsize;
    lua_allocs++;
    if (nsize > lua_biggest) {
        lua_biggest = nsize;
        static long big_from = -1;
        if (big_from < 0) big_from = getenv("P8HOST_BIG") ? atol(getenv("P8HOST_BIG")) : 0;
        if (big_from && nsize >= (size_t)big_from) {      /* who asks for so much */
            void *bt[12]; int n = backtrace(bt, 12);
            fprintf(stderr, "big %zu (was %zu):\n", nsize, osize); backtrace_symbols_fd(bt, n, 2);
        }
    }
    if (lua_now > lua_peak) { lua_peak = lua_now; lua_peak_at_frame = frames; }
    if (lua_now > frame_peak) frame_peak = lua_now;
    return p;
}

/* ---- loading memory: Lua's pool when it exists (as on the Cardputer) ---- */
/* Like the Cardputer: with the pool running, only small blocks may come from
 * the general heap (it keeps just a small reserve beside the pool). */
void *port_tmp_alloc(size_t n)
{
    if (!p8_lheap_ready()) return malloc(n);
    void *p = p8_lheap_malloc(n);
    return p ? p : n <= 4096 ? malloc(n) : NULL;
}
void *port_tmp_realloc(void *p, size_t n)
{
    if (!p) return port_tmp_alloc(n);
    if (p8_lheap_owns(p)) return p8_lheap_realloc(p, n);
    return n <= 4096 || !p8_lheap_ready() ? realloc(p, n) : NULL;
}
void port_tmp_free(void *p) { if (!p) return; if (p8_lheap_owns(p)) p8_lheap_free(p); else free(p); }

/* ---- "flash" for compiled code: --flash KB. Read-only except while being
 * written, so anything that writes to code once it is there crashes the test. */
static uint8_t *flash;
static size_t flash_size, flash_used, flash_peak;
static int strip_debug;

void port_code_reset(void) { flash_used = 0; }
int port_code_strip(void) { return strip_debug; }
int port_code_owns(const void *p) { return flash && (const uint8_t *)p >= flash && (const uint8_t *)p < flash + flash_size; }
const void *port_code_put(const void *data, size_t n)
{
    size_t a = (n + 3) & ~(size_t)3;
    if (!flash || flash_used + a > flash_size) return NULL;
    mprotect(flash, flash_size, PROT_READ | PROT_WRITE);
    memcpy(flash + flash_used, data, n);
    mprotect(flash, flash_size, PROT_READ);
    const void *r = flash + flash_used;
    flash_used += a;
    if (flash_used > flash_peak) flash_peak = flash_used;
    return r;
}

/* ---- the core's cache files: one pair per process, removed at the end ---- */
#include <unistd.h>
static char code_path[64], rom_path[64];
const char *p8host_code_path(void) { if (!code_path[0]) snprintf(code_path, sizeof code_path, "/tmp/p8host_code_%d.lua", (int)getpid()); return code_path; }
const char *p8host_rom_path(void) { if (!rom_path[0]) snprintf(rom_path, sizeof rom_path, "/tmp/p8host_rom_%d.bin", (int)getpid()); return rom_path; }
static void remove_caches(void) { if (getenv("P8HOST_KEEP")) return; remove(p8host_code_path()); remove(p8host_rom_path()); }   /* P8HOST_KEEP: leave them, to read the code */

/* ---- memory trace (P8_TRACE=1) ---- */
void p8_trace(const char *where)
{
    if (!getenv("P8_TRACE")) return;
    fprintf(stderr, "%-16s pool used %6zu peak %6zu (lua %6zu)\n", where, p8_lheap_used(), p8_lheap_peak(), lua_now);
    p8_lheap_reset_peak();
}

/* ---- screen ------------------------------------------------------------- */
static p8_frame_t frame_buf;
static const uint32_t rgb[32] = {
    0x000000, 0x1d2b53, 0x7e2553, 0x008751, 0xab5236, 0x5f574f, 0xc2c3c7, 0xfff1e8,
    0xff004d, 0xffa300, 0xffec27, 0x00e436, 0x29adff, 0x83769c, 0xff77a8, 0xffccaa,
    0x291814, 0x111d35, 0x422136, 0x125359, 0x742f29, 0x49333b, 0xa28879, 0xf3ef7d,
    0xbe1250, 0xff6c24, 0xa8e72e, 0x00b54e, 0x065ab5, 0x754665, 0xff6e59, 0xff9d81};

p8_frame_t *port_frame(void) { return &frame_buf; }
static unsigned packed_frames;
static unsigned long rows_sent;
static uint8_t shown[128 * 128];      /* what a display that only takes dirty rows would show */

/* the colour of pixel i, whichever way the frame came */
static uint8_t frame_colour(int i)
{
    uint8_t b = frame_buf.px[i >> 1];
    uint8_t v = (i & 1) ? b >> 4 : b & 15;
    if (frame_buf.packed) return frame_buf.pal[v] & 31;
    int y = i >> 7, x = i & 127;
    return (uint8_t)(v | (((frame_buf.hi[y * 16 + (x >> 3)] >> (x & 7)) & 1) << 4));
}

static FILE *wav;
static void audio_frame(void)
{
    if (!wav) return;
    int fps = m_fps > 0 ? m_fps : 30;
    int n = SAMPLE_RATE / fps;
    static int16_t buf[SAMPLE_RATE / 15];
    struct timespec a, b;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &a);    /* (its own CPU time: not other processes') */
    render_sounds(buf, n);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &b);
    audio_seconds_cpu += (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) / 1e9;
    fwrite(buf, 2, n, wav);
    audio_samples += n;
}

/* P8HOST_FTIMES=FILE: each frame's emulation time (thread CPU, microseconds; the host's own work left out) */
static double thread_us(void) { struct timespec ts; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts); return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3; }
static double frame_started_us;
static FILE *ftimes;

void port_present(bool changed)
{
    double now_us = thread_us();
    if (!ftimes && getenv("P8HOST_FTIMES")) ftimes = fopen(getenv("P8HOST_FTIMES"), "w");
    if (ftimes && slow_k > 0) { static uint64_t last; uint64_t v = port_micros(); if (last) fprintf(ftimes, "%llu\n", (unsigned long long)(v - last)); last = v; }
    else if (ftimes && frame_started_us > 0) fprintf(ftimes, "%.1f\n", now_us - frame_started_us);
    if (frames < 4) { if (frame_peak > compile_peak) compile_peak = frame_peak; }
    if (frames == 0) { compile_pool_peak = p8_lheap_peak(); p8_lheap_reset_peak(); }
    if (getenv("P8_TRACE") && frames % 100 == 0) { char w[32]; snprintf(w, sizeof w, "frame %u", frames); p8_trace(w); }
    frame_peak = lua_now;
    uint64_t used = g_insns - frame_insns_start;
    if (used > max_frame_insns) { max_frame_insns = used; max_frame_at = frames; }
    frame_insns_start = g_insns;
    if (changed) changed_frames++;
    if (frame_buf.packed) packed_frames++;
    if (changed)                          /* a display taking only the dirty rows must end up right */
        for (int y = 0; y < 128; y++)
            if (frame_buf.dirty[y >> 3] & (1 << (y & 7))) {
                rows_sent++;
                for (int x = 0; x < 128; x++) shown[y * 128 + x] = frame_colour(y * 128 + x);
            }
    for (int i = 0; i < 128 * 128; i++)
        if (shown[i] != frame_colour(i)) { fprintf(stderr, "frame %u: dirty rows missed pixel %d\n", frames, i); exit(3); }
    if (dump_dir && frames % dump_every == 0) {
        char path[512];
        snprintf(path, sizeof path, "%s/f%05u.ppm", dump_dir, frames);
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6 128 128 255\n");
            for (int i = 0; i < P8_WIDTH * P8_HEIGHT; i++) {
                uint32_t c = rgb[frame_colour(i)];
                uint8_t px[3] = { c >> 16, c >> 8, c };
                fwrite(px, 1, 3, f);
            }
            fclose(f);
        }
    }
    audio_frame();
    if (live_every && frames % live_every == 0) {
        p8_lua_collect();
        if (getenv("P8HOST_CURVE")) fprintf(stderr, "live %d %zu\n", frames, (size_t)lua_now);
        if (lua_now > live_max) { live_max = lua_now; live_max_at = frames; p8_lua_census(L, census, sizeof census); lua_blocks_at_live = lua_blocks;
            if (getenv("P8_HIST")) { fprintf(stderr, "blocks %ld:", lua_blocks); for (int i = 0; i < 64; i++) if (size_hist[i]) fprintf(stderr, " %d:%u", i * 8, size_hist[i]); fprintf(stderr, "\n"); } }
    }
    frames++;
    frame_started_us = thread_us();       /* (the next frame's own work starts here) */
}

/* ---- buttons ------------------------------------------------------------ */
uint16_t port_buttons(int player)
{
    if (player) return 0;
    uint16_t m = 0;
    for (int i = 0; i < nkeys; i++)
        if (frames >= keys[i].from && frames <= keys[i].to) m |= keys[i].mask;
    return m;
}
int port_key(unsigned *sc, unsigned *mod) { (void)sc; (void)mod; return 0; }
bool port_wants_quit(void) { return frames >= max_frames; }

static void parse_keys(const char *s)
{
    while (*s && nkeys < 256) {
        unsigned a, b;
        int used = 0;
        if (sscanf(s, "%u-%u:%n", &a, &b, &used) == 2 && used) {}
        else if (sscanf(s, "%u:%n", &a, &used) == 1 && used) b = a;
        else { fprintf(stderr, "bad --keys at '%s'\n", s); exit(2); }
        s += used;
        uint16_t m = 0;
        for (; *s && *s != ','; s++) {
            switch (*s) {
            case 'L': m |= BUTTON_MASK_LEFT; break;
            case 'R': m |= BUTTON_MASK_RIGHT; break;
            case 'U': m |= BUTTON_MASK_UP; break;
            case 'D': m |= BUTTON_MASK_DOWN; break;
            case 'O': m |= BUTTON_MASK_ACTION1; break;
            case 'X': m |= BUTTON_MASK_ACTION2; break;
            case 'P': m |= BUTTON_MASK_PAUSE; break;
            }
        }
        if (*s == ',') s++;
        keys[nkeys++] = (struct range){ a, b, m };
    }
}

/* --loadtest: the lean loader must give exactly what femto8's own parser gives */
static int load_test(const char *cart)
{
    static uint8_t rom_a[CART_MEMORY_SIZE], rom_b[0x4300], lab_a[0x4000], lab_b[0x4000];
    uint8_t *fb = malloc(FILE_BUFFER_SIZE), *db = malloc(DECOMPRESSION_BUFFER_SIZE);
    char *code_a = malloc(LUA_SCRIPT_SIZE), *code_b = NULL;
    memset(rom_a, 0, sizeof rom_a);
    size_t before = c_now, peak0 = c_peak;
    if (parse_cart_file(cart, rom_a, fb, db, code_a, lab_a) != 0) { printf("{\"cart\":\"%s\",\"femto8\":\"failed\"}\n", cart); return 1; }
    c_peak = c_now = before;
    int r = p8_lean_load(cart, rom_b, &code_b, lab_b);
    size_t lean_peak = c_peak - before;
    c_peak = peak0;
    if (r) { printf("{\"cart\":\"%s\",\"lean\":\"%s\"}\n", cart, p8_lean_error); return 1; }
    int rom_diff = -1;
    for (int i = 0; i < 0x4300; i++) if (rom_a[i] != rom_b[i]) { rom_diff = i; break; }
    int code_same = !strcmp(code_a, code_b);
    int code_diff = -1;
    if (!code_same) for (int i = 0;; i++) if (code_a[i] != code_b[i]) { code_diff = i; break; }
    int lab_same = !memcmp(lab_a, lab_b, sizeof lab_a);
    char *code_c = NULL;
    uint8_t rom_c[0x4300];
    int r2 = p8_lean_load(cart, NULL, &code_c, NULL);
    int r3 = p8_lean_load(cart, rom_c, NULL, NULL);
    static uint8_t lab_c[0x4000];
    int r4 = p8_lean_load(cart, NULL, NULL, lab_c);
    int only_ok = !r2 && !r3 && !r4 && !strcmp(code_c, code_b) && !memcmp(rom_c, rom_b, 0x4300) && !memcmp(lab_c, lab_b, 0x4000);
    printf("{\"cart\":\"%s\",\"rom_first_diff\":%d,\"code_same\":%s,\"code_first_diff\":%d,\"code_len\":%zu,\"label_same\":%s,\"parts_alone_ok\":%s,\"lean_peak\":%zu}\n",
        cart, rom_diff, code_same ? "true" : "false", code_diff, strlen(code_b), lab_same ? "true" : "false", only_ok ? "true" : "false", lean_peak);
    if (code_diff >= 0) printf("  femto8: %.40s\n  lean:   %.40s\n", code_a + code_diff, code_b + code_diff);
    free(code_b); free(code_c); free(fb); free(db); free(code_a);
    return rom_diff == -1 && code_same && lab_same && only_ok ? 0 : 1;
}

/* RAM 0x8000-0xffff goes into Lua's pool unless --no-lend; --cap is then the whole
 * pool with it, as a Cardputer measures it. A cart that reaches for that RAM runs
 * again from the start without it (--upper-again, as the Cardputer does). */
static int lend = 1, upper_again;

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--rom")) {      /* the cart's 0x4300 bytes of data, raw */
        static uint8_t rom[0x4300];
        FILE *o;
        if (p8_lean_load(argv[2], rom, NULL, NULL) || !(o = fopen(argv[3], "wb"))) { fprintf(stderr, "can't read\n"); return 1; }
        fwrite(rom, 1, sizeof rom, o);
        fclose(o);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--code")) {     /* the cart's Lua, as text */
        char *code = NULL;
        if (p8_lean_load(argv[2], NULL, &code, NULL) || !code) { fprintf(stderr, "can't read\n"); return 1; }
        fputs(code, stdout);
        free(code);
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "--loadtest")) {
        int bad = 0;
        for (int i = 2; i < argc; i++) bad |= load_test(argv[i]);
        return bad;
    }
    const char *cart = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--keys") && i + 1 < argc) parse_keys(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump_dir = argv[++i];
        else if (!strcmp(argv[i], "--every") && i + 1 < argc) dump_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--cap") && i + 1 < argc) lua_cap = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--json") && i + 1 < argc) json_path = argv[++i];
        else if (!strcmp(argv[i], "--gc") && i + 1 < argc) sscanf(argv[++i], "%d,%d", &gc_pause, &gc_stepmul);
        else if (!strcmp(argv[i], "--live") && i + 1 < argc) live_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) cycles = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--flash") && i + 1 < argc) flash_size = (size_t)atoi(argv[++i]) * 1024;
        else if (!strcmp(argv[i], "--strip")) strip_debug = 1;
        else if (!strcmp(argv[i], "--no-lend")) lend = 0;
        else if (!strcmp(argv[i], "--upper-again")) { lend = 0; upper_again = 1; }
        else cart = argv[i];
    }
    if (!cart) { fprintf(stderr, "usage: p8host CART [options]\n"); return 2; }
    atexit(remove_caches);
    if (dump_dir) mkdir(dump_dir, 0777);
    if (wav_path) {
        wav = fopen(wav_path, "wb");
        if (wav) fseek(wav, 44, SEEK_SET);
    }

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    {   /* Lua's pool: --cap bytes (what a Cardputer might have), else plenty */
        size_t n = lua_cap ? lua_cap : 8u << 20, piece = 1000000;   /* a TLSF region holds up to 1 MB */
        if (lend && lua_cap && n > 0x8000 + 4096) n -= 0x8000;        /* the rest: the RAM, lent once Lua starts */
        p8_upper_allow(lend);
        for (size_t done = 0; done < n; done += piece) {
            size_t k = n - done < piece ? n - done : piece;
            void *mem = __real_malloc(k);
            if (!mem || (done ? p8_lheap_add(mem, k) : p8_lheap_init(mem, k))) { fprintf(stderr, "no pool\n"); return 1; }
        }
    }
    if (flash_size) {
        flash = mmap(NULL, flash_size, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (flash == MAP_FAILED) { fprintf(stderr, "no flash\n"); return 1; }
    }
    if (gc_pause) p8_lua_gc_tune(gc_pause, gc_stepmul ? gc_stepmul : 200);
    size_t c_start = c_now, c_after_init = 0, c_after_load = 0, lua_after_load = 0;
    int ret = 0;
    for (unsigned cycle = 0; cycle < cycles; cycle++) {
        /* --cycles: start, play and stop the whole emulator again (the Cardputer does,
         * to make room for Wi-Fi): everything must come back */
        if (cycle) {
            p8_shutdown();
            if (c_now != c_start || p8_lheap_used() != 0) {
                fprintf(stderr, "cycle %u: C heap %zu (was %zu), Lua pool %zu still used\n", cycle, c_now, c_start, p8_lheap_used());
                return 1;
            }
            frames = 0;
        }
        if (p8_init() != 0) { fprintf(stderr, "init failed\n"); return 1; }
        c_after_init = c_now;
        if (p8_load(cart, NULL, NULL, NULL) != 0) { fprintf(stderr, "load failed\n"); return 1; }
        c_after_load = c_now; lua_after_load = lua_now;
        load_pool_peak = p8_lheap_peak();       /* loading: before any compiling */
        p8_lheap_reset_peak();
        ret = p8_run();
        if (ret != 0 && p8_upper_wanted() && !upper_again) {
            /* again from the start, the RAM kept for the cart (a new process: all counters fresh) */
            char **args = calloc((size_t)argc + 2, sizeof *args);
            for (int i = 0; i < argc; i++) args[i] = argv[i];
            args[argc] = "--upper-again";
            fflush(stdout); fflush(stderr);
            remove_caches();
            execv("/proc/self/exe", args);
            perror("execv");
            return 1;
        }
        if (ret != 0) lua_print_error();
        if (cycles > 1) {           /* the next cart after this one, without a shutdown */
            frames = 0;
            if (p8_load(cart, NULL, NULL, NULL) != 0 || p8_run() != 0) { fprintf(stderr, "second run failed\n"); return 1; }
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double secs = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;

    if (wav) {
        uint32_t data = audio_samples * 2, riff = data + 36, sr = SAMPLE_RATE, br = SAMPLE_RATE * 2;
        uint16_t one = 1, bits = 16, align = 2;
        fseek(wav, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, wav); fwrite(&riff, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav);
        uint32_t sixteen = 16; fwrite(&sixteen, 4, 1, wav);
        fwrite(&one, 2, 1, wav); fwrite(&one, 2, 1, wav); fwrite(&sr, 4, 1, wav); fwrite(&br, 4, 1, wav);
        fwrite(&align, 2, 1, wav); fwrite(&bits, 2, 1, wav);
        fwrite("data", 1, 4, wav); fwrite(&data, 4, 1, wav);
        fclose(wav);
    }

    char out[3072];
    snprintf(out, sizeof out,
        "{\"cart\":\"%s\",\"ok\":%s,\"frames\":%u,\"changed\":%u,\"packed\":%u,\"rows_sent\":%lu,\"fps\":%d,"
        "\"insns\":%llu,\"insns_per_frame\":%llu,\"max_frame_insns\":%llu,\"max_at\":%llu,"
        "\"lua_peak\":%zu,\"lua_peak_at\":%zu,\"lua_end\":%zu,\"lua_after_load\":%zu,\"lua_biggest\":%zu,"
        "\"lua_allocs\":%lu,\"lua_refused\":%d,\"pool_peak\":%zu,\"pool_ok\":%s,\"flash_used\":%zu,\"load_pool_peak\":%zu,\"compile_pool_peak\":%zu,"
        "\"c_after_init\":%zu,\"c_after_load\":%zu,\"c_peak\":%zu,"
        "\"live_max\":%zu,\"live_max_at\":%u,\"live_blocks\":%ld,\"script_len\":%zu,\"compile_peak\":%zu,\"upper\":%s,\"lent\":%s,%s,\"pc_seconds\":%.3f,\"audio_cpu_per_s\":%.4f}\n",
        cart, ret == 0 ? "true" : "false", frames, changed_frames, packed_frames, rows_sent, m_fps,
        (unsigned long long)g_insns, (unsigned long long)(frames ? g_insns / frames : 0),
        (unsigned long long)max_frame_insns, (unsigned long long)max_frame_at,
        lua_peak, lua_peak_at_frame, lua_now, lua_after_load, lua_biggest, lua_allocs, lua_refused, p8_lheap_peak(), p8_lheap_check() == 0 ? "true" : "false", flash_peak, load_pool_peak, compile_pool_peak,
        c_after_init, c_after_load, c_peak,
        live_max, live_max_at, lua_blocks_at_live, m_lua_script ? strlen(m_lua_script) : 0, compile_peak, upper_again ? "true" : "false", lend ? "true" : "false", census, secs, audio_samples ? audio_seconds_cpu / ((double)audio_samples / SAMPLE_RATE) : 0.0);
    fputs(out, stdout);
    if (json_path) { FILE *f = fopen(json_path, "w"); if (f) { fputs(out, f); fclose(f); } }
    p8_shutdown();
    return ret == 0 ? 0 : 1;
}
