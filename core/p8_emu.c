/*
 * p8_emu.c
 *
 *  Created on: Dec 13, 2023
 *      Author: bbaker
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <math.h>
#include <assert.h>
#include "strtcpy.h"
#ifdef OS_FREERTOS
#include <FreeRTOS.h>
#include <task.h>
#include "retro_heap.h"
#include "ble_controller.h"
#endif
#include "p8_audio.h"
#include "p8_dialog.h"
#include "p8_emu.h"
#ifdef P8_PORT
#include "p8_lean_load.h"
#endif
#include "p8_input.h"
#include "p8_lua.h"
#include "p8_lua_helper.h"
#include "p8_overlay_helper.h"
#include "p8_parser.h"
#include "p8_pause_menu.h"

#if defined(SDL)
#include "SDL.h"
#elif defined(OS_FREERTOS)
#include "gdi.h"
#endif

#ifdef SDL
// ARGB
uint32_t m_colors[32] = {
    0x00000000, 0x001d2b53, 0x007e2553, 0x00008751, 0x00ab5236, 0x005f574f, 0x00c2c3c7, 0x00fff1e8,
    0x00ff004d, 0x00ffa300, 0x00ffec27, 0x0000e436, 0x0029adff, 0x0083769c, 0x00ff77a8, 0x00ffccaa,
    0x00291814, 0x00111D35, 0x00422136, 0x00125359, 0x00742F29, 0x0049333B, 0x00A28879, 0x00F3EF7D,
    0x00BE1250, 0x00FF6C24, 0x00A8E72E, 0x0000B54E, 0x00065AB5, 0x00754665, 0x00FF6E59, 0x00FF9D81};
#else
// RGB565
uint16_t m_colors[32] = {
    0x0000, 0x194a, 0x792a, 0x042a, 0xaa86, 0x5aa9, 0xc618, 0xff9d, 0xf809, 0xfd00, 0xff64, 0x0726, 0x2d7f, 0x83b3, 0xfbb5, 0xfe75,
    0x28c2, 0x10e6, 0x4106, 0x128b, 0x7165, 0x4987, 0xa44f, 0xf76f, 0xb88a, 0xfb64, 0xaf25, 0x05a9, 0x02d6, 0x722c, 0xfb6b, 0xfcf0};
#endif

// Convert 8-bit screen palette value to 5-bit color index.
static inline int color_index(uint8_t c)
{
    return ((c >> 3) & 0x10) | (c & 0xf);
}

static int p8_init_lcd(void);
static int p8_main_loop(void);
static void p8_reset_cart_and_screen(void);

uint8_t *m_memory = NULL;
uint8_t *m_cart_memory = NULL;
uint8_t *m_temp_cart_memory = NULL;
uint8_t *m_overlay_memory = NULL;
volatile int p8_start_progress;

uint8_t *p8_overlay(void)
{
    if (!m_overlay_memory) {
        m_overlay_memory = (uint8_t *)malloc(MEMORY_SCREEN_SIZE);
        if (m_overlay_memory)
            memset(m_overlay_memory, (OVERLAY_TRANSPARENT_COLOR << 4) | OVERLAY_TRANSPARENT_COLOR, MEMORY_SCREEN_SIZE);
    }
    return m_overlay_memory;
}
uint8_t *m_file_buffer = NULL;
uint8_t *m_decompression_buffer = NULL;
char    *m_lua_script  = NULL;
char    *m_temp_lua_script  = NULL;

unsigned m_fps = 30;
unsigned m_actual_fps = 0;
unsigned m_frames = 0;
bool m_no_frame_delay = false;
bool m_no_frame_skip = false;

p8_clock_t m_start_time;

static jmp_buf jmpbuf_restart;
static bool restart;
static bool cart_running = false;
static bool lua_running = false;
static bool quit_requested = false;
#ifdef P8_PORT
#ifndef P8_CODE_CACHE
#define P8_CODE_CACHE "p8code.tmp"
#endif
/* The running cart's code, kept in P8_CODE_CACHE so Lua can compile it from
 * there (and again on run()) without the text taking memory. */
static bool m_code_cached = false;

#ifndef P8_ROM_CACHE
#define P8_ROM_CACHE "p8rom.tmp"
#endif
/* The running cart's ROM in P8_ROM_CACHE (m_cart_memory is then NULL). */
static bool m_rom_cached = false;

static bool spill_rom(const uint8_t *rom)
{
    FILE *f = fopen(P8_ROM_CACHE, "wb");
    if (!f)
        return false;
    bool ok = fwrite(rom, 1, CART_MEMORY_SIZE, f) == CART_MEMORY_SIZE;
    ok = (fclose(f) == 0) && ok;
    return ok;
}

static bool spill_code(const char *text)
{
    FILE *f = fopen(P8_CODE_CACHE, "wb");
    if (!f)
        return false;
    size_t n = strlen(text);
    bool ok = fwrite(text, 1, n, f) == n;
    ok = (fclose(f) == 0) && ok;
    return ok;
}
#endif
static bool in_main_loop = false;

char m_current_cart_dir[PATH_MAX];
char m_current_cart_file_name[PATH_MAX];
char m_real_current_cart_file_name[PATH_MAX];
char m_breadcrumb[256];
char m_breadcrumb_cart_file_name[PATH_MAX];
char m_bbs_cart_id[256];
char m_param_string[256];
char m_clipboard[1024];

static bool skip_main_loop_if_no_callbacks = false;

#if defined(SDL)
SDL_Window *m_window = NULL;
SDL_Renderer *m_renderer = NULL;
SDL_Texture *m_texture = NULL;
SDL_Surface *m_output = NULL;
SDL_PixelFormat *m_format = NULL;
#elif defined(OS_FREERTOS)
SemaphoreHandle_t m_drawSemaphore;
#endif


static FILE *cartdata = NULL;
static bool cartdata_needs_flush = false;
/* What the file has, and when it was written: dset() every frame (scores,
 * timers) wrote to the SD card after every frame, and a write can take 100 ms.
 * Now it is written when it has changed, at most every 2 seconds, and when the
 * cart ends - as PICO-8 itself saves now and then. */
static uint8_t *cartdata_saved;           /* (only for carts that keep data: 256 bytes) */
static p8_clock_t cartdata_saved_at;
#define CARTDATA_SAVE_EVERY 2000000               /* microseconds (p8_clock on a port) */

static int m_initialized = 0;

const uint8_t io_icon[32] = {
    0x00, 0x77, 0x77, 0x77,
    0x00, 0x17, 0x11, 0x71,
    0x00, 0x17, 0x77, 0x71,
    0x00, 0x17, 0x77, 0x71,
    0x00, 0x17, 0x11, 0x71,
    0x00, 0x77, 0x77, 0x77,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
};

p8_clock_t p8_clock(void)
{
#if defined(P8_PORT)
    return port_micros();
#elif defined(OS_FREERTOS)
    return xTaskGetTickCount();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * UINT64_C(1000000) + ts.tv_nsec / UINT64_C(1000);
#endif
}

unsigned p8_clock_ms(p8_clock_t clocks)
{
#ifdef OS_FREERTOS
    return clocks * portTICK_PERIOD_MS;
#else
    return clocks / UINT64_C(1000);
#endif
}

p8_clock_t p8_clock_delta(p8_clock_t start, p8_clock_t end)
{
    return end - start;
}

static void p8_sleep(unsigned ms)
{
#if defined(P8_PORT)
    port_sleep_ms(ms);
#elif defined(OS_FREERTOS)
    vTaskDelay(pdMS_TO_TICKS(ms));
#else
    usleep(ms * 1000);
#endif
}

int p8_init()
{
    assert(!m_initialized);

    srand((unsigned int)time(NULL));

#ifdef SDL
    m_memory = (uint8_t *)malloc(MEMORY_SIZE);
    m_cart_memory = (uint8_t *)malloc(CART_MEMORY_SIZE);
    m_overlay_memory = (uint8_t *)malloc(MEMORY_SCREEN_SIZE);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0)
    {
        printf("Error on SDL_Init().\n");
        return 1;
    }

    SDL_ShowCursor(SDL_DISABLE);

    /* Create SDL2 window/renderer/texture and an output surface we render into. */
    m_window = SDL_CreateWindow("femto-8", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               SCREEN_WIDTH, SCREEN_HEIGHT, SDL_WINDOW_SHOWN);
    if (!m_window) {
        fprintf(stderr, "Error creating SDL window.\n");
        return 1;
    }
    m_renderer = SDL_CreateRenderer(m_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!m_renderer)
        m_renderer = SDL_CreateRenderer(m_window, -1, 0);
    if (!m_renderer) {
        SDL_DestroyWindow(m_window);
        m_window = NULL;
        fprintf(stderr, "Error creating SDL renderer.\n");
        return 1;
    }

    /* Texture at native P8 resolution; we'll update it from the output surface. */
    m_output = SDL_CreateRGBSurfaceWithFormat(0, P8_WIDTH, P8_HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!m_output) {
        SDL_DestroyRenderer(m_renderer);
        m_renderer = NULL;
        SDL_DestroyWindow(m_window);
        m_window = NULL;
        fprintf(stderr, "Error creating SDL output surface.\n");
        return 1;
    }
    m_texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, P8_WIDTH, P8_HEIGHT);
    if (!m_texture) {
        SDL_FreeSurface(m_output);
        m_output = NULL;
        SDL_DestroyRenderer(m_renderer);
        m_renderer = NULL;
        SDL_DestroyWindow(m_window);
        m_window = NULL;
        fprintf(stderr, "Error creating SDL texture.\n");
        return 1;
    }
    m_format = m_output->format;

    SDL_SetWindowTitle(m_window, "femto-8");
#endif
#ifdef OS_FREERTOS
    m_drawSemaphore = xSemaphoreCreateBinary();

    xSemaphoreGive(m_drawSemaphore);
#endif

#ifdef P8_PORT
    /* Only what a running cart needs. Loading takes its memory while it runs
     * (p8_lean_load.c); the code text lives only until Lua has compiled it,
     * and the cart's ROM is kept in a file when it can be (p8_load). */
    m_memory = (uint8_t *)malloc(MEMORY_SIZE);
    m_cart_memory = NULL;
    m_rom_cached = false;
    m_overlay_memory = NULL;              /* 8 KB only while the pause menu or a dialog shows */
    if (!m_memory) {
#else
    m_memory = (uint8_t *)malloc(MEMORY_SIZE);
    m_cart_memory = (uint8_t *)malloc(CART_MEMORY_SIZE);
    m_temp_cart_memory = (uint8_t *)malloc(CART_MEMORY_SIZE);
    m_overlay_memory = (uint8_t *)malloc(MEMORY_SCREEN_SIZE);
    m_file_buffer = (uint8_t *)malloc(FILE_BUFFER_SIZE);
    m_decompression_buffer = (uint8_t *)malloc(DECOMPRESSION_BUFFER_SIZE);
    m_lua_script  = (char *)malloc(LUA_SCRIPT_SIZE);
    m_temp_lua_script  = (char *)malloc(LUA_SCRIPT_SIZE);

    if (!m_memory || !m_cart_memory || !m_overlay_memory || !m_file_buffer || !m_decompression_buffer || !m_lua_script || !m_temp_lua_script) {
#endif
        fputs("Out of memory\n", stderr);
        free(m_memory);
        free(m_cart_memory);
        free(m_temp_cart_memory);
        free(m_overlay_memory);
        free(m_file_buffer);
        free(m_decompression_buffer);
        free(m_lua_script);
        free(m_temp_lua_script);
        m_memory = NULL;
        m_cart_memory = NULL;
        m_temp_cart_memory = NULL;
        m_overlay_memory = NULL;
        m_file_buffer = NULL;
        m_decompression_buffer = NULL;
        m_lua_script = NULL;
        m_temp_lua_script = NULL;
        return 1;
    }

    memset(m_memory, 0, MEMORY_SIZE);
    if (m_cart_memory)                    /* a port keeps it in a file instead */
        memset(m_cart_memory, 0, CART_MEMORY_SIZE);
    if (m_overlay_memory)
        memset(m_overlay_memory, (OVERLAY_TRANSPARENT_COLOR << 4) | OVERLAY_TRANSPARENT_COLOR, MEMORY_SCREEN_SIZE);
    if (m_lua_script)
        m_lua_script[0] = '\0';
    m_real_current_cart_file_name[0] = '\0';
    m_breadcrumb_cart_file_name[0] = '\0';
    m_breadcrumb[0] = '\0';

#ifdef ENABLE_AUDIO
    audio_init();
#endif

    p8_init_lcd();
    p8_init_input();

    int ret = lua_load_api();
    if (ret != 0) {
        m_initialized = 1;                /* so p8_shutdown gives the buffers back */
        p8_shutdown();
        return ret;
    }

    m_initialized = 1;

    return 0;
}

static int p8_init_lcd(void)
{
#ifdef OS_FREERTOS
    gdi_set_layer_start(HW_LCDC_LAYER_0, 0, 0);

    gdi_set_layer_enable(HW_LCDC_LAYER_0, true);

    uint16_t *fb = (uint16_t *)gdi_get_frame_buffer_addr(HW_LCDC_LAYER_0);

    gdi_set_layer_src(HW_LCDC_LAYER_0, fb, SCREEN_WIDTH, SCREEN_HEIGHT, GDI_FORMAT_RGB565);
#endif

    return 0;
}

static void p8_wait_for_any_key(void)
{
    int x, y;
    cursor_get(&x, &y);
    y = scroll(y, GLYPH_HEIGHT);
    draw_simple_text("press any key...", 0, y, 7);
    cursor_set(0, y + GLYPH_HEIGHT, -1);
    p8_flip();
    while (!p8_is_quit_requested()) {
#if defined(P8_PORT)
        p8_flip();                        /* wait at the frame rate, not flat out (and the PC build counts frames) */
#endif
        p8_update_input();
        unsigned scancode = 0, keymod = 0;
        uint8_t keypress = 0;
        if (p8_get_next_keypress(&scancode, &keypress, &keymod))
            break;
    }
}

int p8_load(const char *file_name, const char *param, const char *bbs_cart_id, const char *breadcrumb)
{
    assert(m_initialized);

    p8_show_io_icon(true);

    printf("Loading %s\n", file_name);
#ifdef P8_PORT
    /* Best: the ROM and the code go straight to their cache files, and while
     * the cart is read only the inflater's memory is in use. */
    p8_start_progress = 20;
    /* the loader's 32 KB window: the upper RAM, unused until the cart runs */
    p8_lean_window = m_upper_lent ? NULL : m_memory + 0x8000;
    int lean = p8_lean_load_files(file_name, P8_ROM_CACHE, P8_CODE_CACHE);
    p8_start_progress = 600;
    p8_lean_window = NULL;
    if (!m_upper_lent)
        memset(m_memory + 0x8000, 0, 0x8000);   /* as the cart finds it */
    if (lean == 0) {
        free(m_cart_memory);
        m_cart_memory = NULL;
        m_rom_cached = true;
        port_tmp_free(m_lua_script);
        m_lua_script = NULL;
        m_code_cached = true;
    } else {
        /* No card to write to (or a damaged cart, which fails here too):
         * the cart's data now; its code too unless a cart is running (then
         * Lua's memory is still full of the old one: p8_run reads the code
         * once the old cart is gone). */
        uint8_t *rom = (uint8_t *)port_tmp_alloc(CART_MEMORY_SIZE);
        char *code = NULL;
        if (!rom) {
            p8_show_io_icon(false);
            return -1;
        }
        memset(rom, 0, CART_MEMORY_SIZE);
        if (p8_lean_load(file_name, rom, cart_running ? NULL : &code, NULL) != 0) {
            fprintf(stderr, "%s: %s\n", file_name, p8_lean_error);
            port_tmp_free(rom);
            p8_show_io_icon(false);
            return -1;
        }
        /* the ROM goes to its file; only without one does it stay in memory */
        if (spill_rom(rom)) {
            free(m_cart_memory);
            m_cart_memory = NULL;
            m_rom_cached = true;
        } else {
            m_rom_cached = false;
            if (!m_cart_memory)
                m_cart_memory = (uint8_t *)malloc(CART_MEMORY_SIZE);
            if (!m_cart_memory) {
                port_tmp_free(rom);
                port_tmp_free(code);
                p8_lean_error = "not enough memory for the cart's data";
                p8_show_io_icon(false);
                return -1;
            }
            memcpy(m_cart_memory, rom, CART_MEMORY_SIZE);
        }
        port_tmp_free(rom);
        port_tmp_free(m_lua_script);
        m_lua_script = code;
        m_code_cached = false;            /* a new cart: the cached code is not its */
    }
#else
    memset(m_temp_cart_memory, 0, CART_MEMORY_SIZE);
    if (parse_cart_file(file_name, m_temp_cart_memory, m_file_buffer, m_decompression_buffer, m_lua_script, NULL) != 0) {
        p8_show_io_icon(false);
        return -1;
    }

    memcpy(m_cart_memory, m_temp_cart_memory, CART_MEMORY_SIZE);
#endif
    strtcpy(m_param_string, param ? param : "", sizeof(m_param_string));
    strtcpy(m_breadcrumb, breadcrumb ? breadcrumb : "", sizeof(m_breadcrumb));
    strtcpy(m_breadcrumb_cart_file_name, m_real_current_cart_file_name, sizeof(m_breadcrumb_cart_file_name));

    strtcpy(m_real_current_cart_file_name, file_name, sizeof(m_real_current_cart_file_name));
    if (bbs_cart_id) {
        m_current_cart_file_name[0] = '\0';
    } else {
        strtcpy(m_current_cart_file_name, file_name, sizeof(m_current_cart_file_name));
        const char *last_slash = strrchr(file_name, '/');
        if (last_slash) {
            size_t dir_len = last_slash - file_name;
            if (dir_len >= sizeof(m_current_cart_dir))
                dir_len = sizeof(m_current_cart_dir) - 1;
            memcpy(m_current_cart_dir, file_name, dir_len);
            m_current_cart_dir[dir_len] = '\0';
        } else {
            strtcpy(m_current_cart_dir, ".", sizeof(m_current_cart_dir));
        }
    }

    if (!cart_running)
        p8_reset_cart();

    p8_show_io_icon(false);
    return 0;
}

int p8_load_ram(uint8_t *buffer, int size)
{
    assert(m_initialized);

    p8_show_io_icon(true);

#ifdef P8_PORT
    (void)buffer; (void)size;
    int ret = -1;                                   /* carts come from files here */
#else
    int ret = parse_cart_ram(buffer, size, m_cart_memory, m_decompression_buffer, m_lua_script, NULL);
#endif

    p8_show_io_icon(false);
    return ret;
}

int p8_run(void)
{
    assert(m_initialized);
#ifndef P8_PORT
    assert(m_lua_script);
#endif

    if (lua_running) {
        restart = true;
        longjmp(jmpbuf_restart, 1);
    } else if (cart_running) {
        p8_restart();
        // should not be reachable
        abort();
    }

#ifdef P8_PORT
    quit_requested = false;           /* a port runs one cart after another */
#endif
    if (setjmp(jmpbuf_restart)) {
        cart_running = false;
        if (!restart) {
            p8_reset_cart_and_screen();
            return 0;
        }
        restart = false;
    }
    assert(!lua_running && !cart_running);

    p8_reset_cart_and_screen();

    cart_running = true;
    m_start_time = p8_clock();

#ifdef P8_PORT
    /* The Lua state is fresh now (p8_reset_cart_and_screen): the code text,
     * if it was dropped after the last compile, comes back from the file. */
    if (!m_lua_script && !m_code_cached && p8_lean_load(m_real_current_cart_file_name, NULL, &m_lua_script, NULL) != 0) {
        fprintf(stderr, "%s: %s\n", m_real_current_cart_file_name, p8_lean_error);
        cart_running = false;
        return -1;
    }
    if (m_lua_script && spill_code(m_lua_script)) {
        port_tmp_free(m_lua_script);      /* compiled from the file instead: the text's room goes to Lua */
        m_lua_script = NULL;
        m_code_cached = true;
    }
#ifdef P8_TRACE_MEMORY
    P8_TRACE_MEMORY("before compile");
#endif
    port_code_reset();                    /* this compile's code may go to flash from the start */
    int ret = m_code_cached ? lua_init_script_file(m_current_cart_file_name, P8_CODE_CACHE)
                            : lua_init_script(m_current_cart_file_name, m_lua_script);
    if (ret == -1 && m_code_cached) {     /* the file went away: read the cart again next time */
        m_code_cached = false;
    }
#else
    int ret = lua_init_script(m_current_cart_file_name, m_lua_script);
#endif
#ifdef P8_PORT
    /* Compiled (or failed with its message already taken): the text is not
     * needed while the cart runs, and on a small machine its room is. */
#ifdef P8_TRACE_MEMORY
    P8_TRACE_MEMORY("after compile");
#endif
    if (ret == 0) {
        port_tmp_free(m_lua_script);
        m_lua_script = NULL;
        p8_lua_collect();
    }
#ifdef P8_TRACE_MEMORY
    P8_TRACE_MEMORY("after collect");
#endif
#endif
    if (ret != 0) {
        cart_running = false;
        return ret;
    }

    ret = lua_init();
    if (ret != 0) {
        cart_running = false;
        return ret;
    }

    if (lua_has_main_loop_callbacks()) {
        ret = p8_main_loop();
        if (ret != 0) {
            cart_running = false;
            return ret;
        }
    } else if (!skip_main_loop_if_no_callbacks) {
        p8_wait_for_any_key();
    }

    cart_running = false;

    p8_reset_cart_and_screen();

    return 0;
}

int p8_shutdown()
{
    if (!m_initialized)
        return 0;

#ifdef ENABLE_AUDIO
    audio_close();
#endif

    lua_shutdown_api();

    p8_close_cartdata();

#ifdef SDL
    if (m_texture) { SDL_DestroyTexture(m_texture); m_texture = NULL; }
    if (m_renderer) { SDL_DestroyRenderer(m_renderer); m_renderer = NULL; }
    if (m_window) { SDL_DestroyWindow(m_window); m_window = NULL; }
    if (m_output) { SDL_FreeSurface(m_output); m_output = NULL; }
    SDL_Quit();
#endif

    free(m_cart_memory);
    free(m_temp_cart_memory);
#ifdef P8_PORT
    port_tmp_free(m_lua_script);          /* (before m_memory: it may sit in the RAM lent to Lua) */
    m_lua_script = NULL;
#endif
    p8_upper_reclaim();                   /* (lua_shutdown_api tried: only if something was still in it) */
    if (m_upper_lent) {
        fprintf(stderr, "ram 0x8000-0xffff still in use in Lua's pool\n");
        m_upper_lent = false;
    }
    free(m_memory);
    free(m_overlay_memory);
    free(m_file_buffer);
    free(m_decompression_buffer);
#ifdef P8_PORT
    port_tmp_free(m_lua_script);
#else
    free(m_lua_script);
#endif
#ifdef P8_PORT
    m_rom_cached = false;
    m_code_cached = false;
#endif
    free(m_temp_lua_script);
    m_cart_memory = NULL;
    m_memory = NULL;
    m_overlay_memory = NULL;
    m_file_buffer = NULL;
    m_decompression_buffer = NULL;
    m_lua_script = NULL;
    m_temp_lua_script = NULL;

    m_initialized = 0;

    return 0;
}

#if defined(SDL) || defined(P8_PORT)
// Map output pixel (ox, oy) to source framebuffer pixel (sx, sy) based on
// the screen transform mode at 0x5f2c.
static void screen_transform_pixel(uint8_t mode, int ox, int oy, int *sx, int *sy)
{
    switch (mode) {
    default:
    case 0: // normal
        *sx = ox; *sy = oy;
        break;
    case 1: // horizontal stretch: 64x128 → 128x128
        *sx = ox >> 1; *sy = oy;
        break;
    case 2: // vertical stretch: 128x64 → 128x128
        *sx = ox; *sy = oy >> 1;
        break;
    case 3: // both stretch: 64x64 → 128x128
        *sx = ox >> 1; *sy = oy >> 1;
        break;
    case 5: // horizontal mirror: left half mirrored to right
        *sx = (ox < 64) ? ox : (127 - ox); *sy = oy;
        break;
    case 6: // vertical mirror: top half mirrored to bottom
        *sx = ox; *sy = (oy < 64) ? oy : (127 - oy);
        break;
    case 7: // both mirror: top-left quarter mirrored to all
        *sx = (ox < 64) ? ox : (127 - ox);
        *sy = (oy < 64) ? oy : (127 - oy);
        break;
    case 129: // horizontal flip
        *sx = 127 - ox; *sy = oy;
        break;
    case 130: // vertical flip
        *sx = ox; *sy = 127 - oy;
        break;
    case 131: // both flip (180 degree rotation)
        *sx = 127 - ox; *sy = 127 - oy;
        break;
    case 133: // clockwise 90 degree rotation
        *sx = 127 - oy; *sy = ox;
        break;
    case 134: // 180 degree rotation
        *sx = 127 - ox; *sy = 127 - oy;
        break;
    case 135: // counterclockwise 90 degree rotation
        *sx = oy; *sy = 127 - ox;
        break;
    }
}

// Resolve palette for a framebuffer pixel given the high-color mode.
// pix_index is the raw 4-bit pixel value, sy is the source scanline,
// sx is the source x coordinate.
static uint8_t high_color_resolve(uint8_t hc_mode, uint8_t pix_index, int sx, int sy)
{
    if (hc_mode == 0x10) {
        // Per-line palette swap: use secondary palette if bit set in bitfield
        uint8_t bf = m_memory[0x5f70 + (sy >> 3)];
        if (bf & (1 << (sy & 7)))
            return color_get(PALTYPE_SECONDARY, pix_index);
        return color_get(PALTYPE_SCREEN, pix_index);
    }
    if (hc_mode == 0x20) {
        // 5-bitplane mode: requires 0x5f2c == 1 (horizontal stretch).
        // If the corresponding pixel in the hidden right half (sx+64) is
        // non-zero, use secondary palette.
        int hidden_offset = (m_memory[MEMORY_SCREEN_PHYS] << 8) + ((sx + 64) >> 1) + sy * 64;
        uint8_t hidden_val = m_memory[hidden_offset];
        uint8_t hidden_pix = IS_EVEN(sx + 64) ? (hidden_val & 0xF) : (hidden_val >> 4);
        if (hidden_pix != 0)
            return color_get(PALTYPE_SECONDARY, pix_index);
        return color_get(PALTYPE_SCREEN, pix_index);
    }
    if ((hc_mode & 0xf0) == 0x30) {
        // Gradient fill: replace color n with per-section gradient
        uint8_t replace_color = hc_mode & 0x0f;
        uint8_t screen_index = color_get(PALTYPE_SCREEN, pix_index);
        if ((screen_index & 0x0f) == replace_color) {
            int section = sy >> 3;
            uint8_t bf = m_memory[0x5f70 + (sy >> 3)];
            if (bf & (1 << (sy & 7)))
                section = (section + 1) & 0x0f;
            return color_get(PALTYPE_SECONDARY, section);
        }
        return screen_index;
    }
    return color_get(PALTYPE_SCREEN, pix_index);
}
#endif

#if defined(P8_PORT)
/* The screen, for a port (p8_port.h). The usual frame is just the 8 KB
 * screen and its palette, copied (the port turns it into display pixels,
 * on the Cardputer on the other core); screen modes, high-colour modes and
 * menus are worked out here, pixel by pixel. Either way it notices whether
 * anything changed, so a frame identical to the last need not be sent. */
static bool overlay_in_use(void)
{
    const uint32_t *ov32 = (const uint32_t *)m_overlay_memory;
    if (!ov32)
        return false;
    for (int i = 0; i < MEMORY_SCREEN_SIZE / 4; i++)
        if (ov32[i] != 0)                 /* OVERLAY_TRANSPARENT_COLOR is 0 */
            return true;
#ifdef P8_PORT
    free(m_overlay_memory);               /* all clear again: the 8 KB back until it is drawn on */
    m_overlay_memory = NULL;
#endif
    return false;
}

void p8_render()
{
    p8_frame_t *f = port_frame();
    const uint8_t transform = m_memory[MEMORY_SCREEN_TRANSFORM];
    const uint8_t hc_mode = m_memory[MEMORY_HIGH_COLOUR_MODE];
    unsigned base = (unsigned)m_memory[MEMORY_SCREEN_PHYS] << 8;
    if (base > MEMORY_SIZE - MEMORY_SCREEN_SIZE)
        base = MEMORY_SIZE - MEMORY_SCREEN_SIZE;
    const uint8_t *screen = &m_memory[base];
    const bool overlay = overlay_in_use();
    uint32_t all = 0;                     /* every row changed (mode or palette changed) */
    uint32_t any = 0;

    if (transform == 0 && hc_mode == 0 && !overlay) {
        if (!f->packed)
            all = 1;
        f->packed = 1;
        for (int i = 0; i < 16; i++) {
            uint8_t c = (uint8_t)color_index(color_get(PALTYPE_SCREEN, i));
            all |= f->pal[i] ^ c;
            f->pal[i] = c;
        }
        uint32_t *o32 = (uint32_t *)f->px;
        for (int y = 0; y < P8_HEIGHT; y++) {
            uint32_t d = 0;
            for (int i = y * 16; i < y * 16 + 16; i++) {
                uint32_t w;
                memcpy(&w, screen + i * 4, 4);
                d |= o32[i] ^ w;
                o32[i] = w;
            }
            if (d || all) f->dirty[y >> 3] |= (uint8_t)(1 << (y & 7));
            else f->dirty[y >> 3] &= (uint8_t)~(1 << (y & 7));
            any |= d;
        }
        port_present((any | all) != 0);
        return;
    }

    if (f->packed)
        all = 1;
    f->packed = 0;
    for (int y = 0; y < P8_HEIGHT; y++) {
        uint32_t d = 0;
        uint8_t *row = f->px + y * 64, *hrow = f->hi + y * 16;
        uint8_t hb[16] = {0};
        for (int x = 0; x < P8_WIDTH; x += 2) {
            uint8_t c[2];
            for (int k = 0; k < 2; k++) {
                int px = x + k, sx, sy;
                screen_transform_pixel(transform, px, y, &sx, &sy);
                uint8_t value = m_memory[base + (sx >> 1) + sy * 64];
                uint8_t pix = IS_EVEN(sx) ? value & 0xF : value >> 4;
                uint8_t index = hc_mode ? high_color_resolve(hc_mode, pix, sx, sy) : color_get(PALTYPE_SCREEN, pix);
                c[k] = (uint8_t)color_index(index);
                if (overlay) {
                    uint8_t ov = m_overlay_memory[(px >> 1) + y * 64];
                    uint8_t pc = IS_EVEN(px) ? (ov & 0xF) : (ov >> 4);
                    if (pc != OVERLAY_TRANSPARENT_COLOR)
                        c[k] = (uint8_t)color_index(pc);
                }
                if (c[k] & 16)
                    hb[px >> 3] |= (uint8_t)(1 << (px & 7));
            }
            uint8_t b = (uint8_t)((c[0] & 15) | ((c[1] & 15) << 4));
            d |= row[x >> 1] ^ b;
            row[x >> 1] = b;
        }
        for (int i = 0; i < 16; i++) {
            d |= hrow[i] ^ hb[i];
            hrow[i] = hb[i];
        }
        if (d || all) f->dirty[y >> 3] |= (uint8_t)(1 << (y & 7));
        else f->dirty[y >> 3] &= (uint8_t)~(1 << (y & 7));
        any |= d;
    }
    port_present((any | all) != 0);
}

#elif defined(SDL)

void p8_render()
{
    sprintf(m_str_buffer, "%d", (int)m_actual_fps);
    draw_simple_text(m_str_buffer, 0, 0, 1);

    uint32_t *output = m_output->pixels;
    uint8_t transform = m_memory[MEMORY_SCREEN_TRANSFORM];
    uint8_t hc_mode = m_memory[MEMORY_HIGH_COLOUR_MODE];

    for (int y = 0; y < P8_HEIGHT; y++)
    {
        for (int x = 0; x < P8_WIDTH; x++)
        {
            int sx, sy;
            screen_transform_pixel(transform, x, y, &sx, &sy);
            int screen_offset = (m_memory[MEMORY_SCREEN_PHYS] << 8) + (sx >> 1) + sy * 64;
            uint8_t value = m_memory[screen_offset];
            uint8_t pix = IS_EVEN(sx) ? value & 0xF : value >> 4;
            uint8_t index;
            if (hc_mode != 0)
                index = high_color_resolve(hc_mode, pix, sx, sy);
            else
                index = color_get(PALTYPE_SCREEN, pix);
            uint32_t color = m_colors[color_index(index)];

            output[x + (y * P8_WIDTH)] = color;
        }
    }

    uint8_t *overlay_mem = m_overlay_memory ? m_overlay_memory : p8_overlay();
    if (!overlay_mem) return;

    for (int y = 0; y < P8_HEIGHT; y++)
    {
        for (int x = 0; x < P8_WIDTH; x++)
        {
            int overlay_offset = (x >> 1) + y * 64;
            uint8_t value = overlay_mem[overlay_offset];
            uint8_t pixel_color = IS_EVEN(x) ? (value & 0xF) : (value >> 4);

            if (pixel_color != OVERLAY_TRANSPARENT_COLOR)
            {
                uint32_t color = m_colors[color_index(pixel_color)];
                output[x + (y * P8_WIDTH)] = color;
            }
        }
    }

    SDL_Rect rectDest = {0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
#ifdef SDL
    if (m_texture && m_renderer) {
        SDL_UpdateTexture(m_texture, NULL, m_output->pixels, m_output->pitch);
        SDL_RenderClear(m_renderer);
        SDL_RenderCopy(m_renderer, m_texture, NULL, &rectDest);
        SDL_RenderPresent(m_renderer);
    }
#else
    (void)rectDest;
#endif
}
#else

void draw_complete(bool underflow, void *user_data)
{
    xSemaphoreGive(m_drawSemaphore);
}

void p8_render()
{
    if (xSemaphoreTake(m_drawSemaphore, portMAX_DELAY) != pdTRUE)
        return;

    sprintf(m_str_buffer, "%d", (int)m_actual_fps);
    draw_text(m_str_buffer, strlen(m_str_buffer), 0, 0, 1, 0, false, NULL, NULL, NULL);

    uint16_t *output = gdi_get_frame_buffer_addr(HW_LCDC_LAYER_0);
    uint8_t *screen_mem = &m_memory[(m_memory[MEMORY_SCREEN_PHYS] << 8)];
    uint8_t *pal = &m_memory[MEMORY_PALETTES + PALTYPE_SCREEN * 16];

    for (int y = 1; y <= 128; y++)
    {
        if (y & 0x7)
        {
            uint16_t *top = output;
            uint16_t *bottom = output + 240;

            for (int x = 0; x < 128; x += 8)
            {

                uint8_t left = (*screen_mem) & 0xF;
                uint8_t right = (*screen_mem) >> 4;

                uint8_t index_left = pal[left];
                uint8_t index_right = color_pal[right];

                uint16_t c_left = m_colors[color_index(index_left)];
                uint16_t c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                *bottom++ = c_left;
                *bottom++ = c_left;
                *bottom++ = c_right;
                *bottom++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                *bottom++ = c_left;
                *bottom++ = c_left;
                *bottom++ = c_right;
                *bottom++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                *bottom++ = c_left;
                *bottom++ = c_left;
                *bottom++ = c_right;
                *bottom++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;

                *bottom++ = c_left;
                *bottom++ = c_right;
                *bottom++ = c_right;

                screen_mem++;
            }

            output += 480;
        }
        else
        {
            uint16_t *top = output;

            for (int x = 0; x < 128; x += 8)
            {

                uint8_t left = (*screen_mem) & 0xF;
                uint8_t right = (*screen_mem) >> 4;

                uint8_t index_left = pal[left];
                uint8_t index_right = pal[right];

                uint16_t c_left = m_colors[color_index(index_left)];
                uint16_t c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;
                *top++ = c_right;

                screen_mem++;

                left = (*screen_mem) & 0xF;
                right = (*screen_mem) >> 4;

                index_left = pal[left];
                index_right = pal[right];

                c_left = m_colors[color_index(index_left)];
                c_right = m_colors[color_index(index_right)];

                *top++ = c_left;
                *top++ = c_left;
                *top++ = c_right;

                screen_mem++;
            }

            output += 240;
        }
    }

    output = gdi_get_frame_buffer_addr(HW_LCDC_LAYER_0);

    for (int y = 1; y <= P8_HEIGHT; y++)
    {
        if (y & 0x7)
        {
            uint16_t *top = output;

            for (int x = 0; x < 128; x += 2)
            {
                int overlay_offset = (x >> 1) + (y - 1) * 64;
                uint8_t value = m_overlay_memory[overlay_offset];
                uint8_t left = value & 0xF;
                uint8_t right = value >> 4;

                if (left != OVERLAY_TRANSPARENT_COLOR)
                {
                    uint16_t c_left = m_colors[color_index(left)];
                    *top = c_left;
                    *(top + 1) = c_left;
                }
                top += 2;

                if (right != OVERLAY_TRANSPARENT_COLOR)
                {
                    uint16_t c_right = m_colors[color_index(right)];
                    *top = c_right;
                    *(top + 1) = c_right;
                }
                top += 2;
            }

            output += 240;
        }
    }

    gdi_display_update_async(draw_complete, NULL);
}
#endif

static void p8_post_flip(void)
{
    p8_flush_cartdata();
    p8_update_input();
    p8_check_for_pause();
    m_frames++;
}

void p8_flip()
{
    p8_render();

    unsigned elapsed_time = p8_elapsed_time();
    const unsigned target_frame_time = 1000 / m_fps;
    int sleep_time = target_frame_time - elapsed_time;
    if (sleep_time < 0 || m_no_frame_delay)
        sleep_time = 0;
    if (elapsed_time + sleep_time > 0)
        m_actual_fps = 1000 / (elapsed_time + sleep_time);
    else
        m_actual_fps = 9999;

    if (sleep_time > 0)
        p8_sleep(sleep_time);

    m_start_time = p8_clock();

    p8_post_flip();
}

void p8_check_for_next_frame()
{
    unsigned elapsed_time = p8_elapsed_time();
    const unsigned target_frame_time = 1000 / m_fps;
    int remaining_time = target_frame_time - elapsed_time;
    if (remaining_time < 0) {
        if (in_main_loop)
            p8_check_for_pause();
        else
            p8_flip();
    }
}

/* A cart that can't keep up skips at most one draw in a row (a 60 fps game is
 * drawn at 30, a 30 fps one at 15, as PICO-8 does); slower still, it runs a
 * little slower instead. femto8 skipped up to a second of draws in a row: on a
 * busy screen the picture stood still, then jumped. */
#define MAX_SKIPPED_DRAWS 1

static int p8_main_loop()
{
    int time_debt = 0;                    /* ms of work more than the frames had (negative: less) */
    unsigned updates_since_last_flip = 0;
    unsigned counted = 0;                 /* ms since the last flip already in time_debt */

    in_main_loop = true;
    for (;;)
    {
        const int target_frame_time = 1000 / m_fps;

        int ret = lua_update();
        if (ret != 0) {
            in_main_loop = false;
            return ret;
        }
        updates_since_last_flip++;

        unsigned elapsed = p8_elapsed_time();         /* since the last flip */
        time_debt += (int)(elapsed - counted);        /* (femto8 added all of it again after each skipped draw) */
        counted = elapsed;

        if (time_debt < target_frame_time || updates_since_last_flip > MAX_SKIPPED_DRAWS || m_no_frame_skip) {
            ret = lua_draw();
            if (ret != 0) {
                in_main_loop = false;
                return ret;
            }
            time_debt += (int)(p8_elapsed_time() - counted);

            p8_flip();                    /* (waits if the frame was early) */
            counted = 0;

            time_debt -= target_frame_time;
            if (time_debt > target_frame_time) time_debt = target_frame_time;   /* behind by more: it goes slower */
            if (time_debt < -target_frame_time) time_debt = -target_frame_time;

            updates_since_last_flip = 0;
        } else {
            p8_post_flip();

            time_debt -= target_frame_time;
        }
    }
}

unsigned p8_elapsed_time(void)
{
    p8_clock_t now = p8_clock();
    unsigned elapsed_time;
    if (m_start_time == 0)
        elapsed_time = 0;
    else
        elapsed_time = p8_clock_ms(p8_clock_delta(m_start_time, now));
    return elapsed_time;
}

void p8_check_for_pause(void)
{
    if (!m_dialog_showing) {
        if (cart_running || lua_running) {
            if ((m_buttonsp[0] & BUTTON_MASK_ESCAPE) != 0)
                p8_abort();
        }
        if (cart_running) {
            if ((m_buttonsp[0] & BUTTON_MASK_PAUSE) != 0)
                p8_show_pause_menu();
        }
    }
}

void p8_seed_rng_state(uint32_t seed)
{
    uint32_t hi, lo;

    if (seed == 0) {
        hi = 0x60009755;
        lo = 0xdeadbeef;
    } else {
        seed &= 0x7fffffff;

        // seed is already a full 32-bit fix32 value; use it directly.
        hi = seed ^ 0xbead29ba;
        lo = seed;
    }

    for (int i = 0; i < 32; i++) {
        hi = (hi << 16) | (hi >> 16);
        hi += lo;
        lo += hi;
    }

    m_memory[MEMORY_RNG_STATE] = hi & 0xFF;
    m_memory[MEMORY_RNG_STATE + 1] = (hi >> 8) & 0xFF;
    m_memory[MEMORY_RNG_STATE + 2] = (hi >> 16) & 0xFF;
    m_memory[MEMORY_RNG_STATE + 3] = (hi >> 24) & 0xFF;
    m_memory[MEMORY_RNG_STATE + 4] = lo & 0xFF;
    m_memory[MEMORY_RNG_STATE + 5] = (lo >> 8) & 0xFF;
    m_memory[MEMORY_RNG_STATE + 6] = (lo >> 16) & 0xFF;
    m_memory[MEMORY_RNG_STATE + 7] = (lo >> 24) & 0xFF;
}

void p8_reset(void)
{
    uint8_t cursor_x = m_memory[MEMORY_CURSOR];
    uint8_t cursor_y = m_memory[MEMORY_CURSOR + 1];
    memset(m_memory + MEMORY_DRAWSTATE, 0, MEMORY_DRAWSTATE_SIZE);
    memset(m_memory + MEMORY_HARDWARESTATE, 0, MEMORY_HARDWARESTATE_SIZE);
    m_memory[MEMORY_SCREEN_PHYS] = 0x60;
    m_memory[MEMORY_MAP_START] = 0x20;
    m_memory[MEMORY_MAP_WIDTH] = 128;
    m_memory[MEMORY_RW_MASK] = 0xff;
    pencolor_set(6);
    reset_color();
    clip_set(0, 0, P8_WIDTH, P8_HEIGHT);
    // time(NULL) is a plain integer; shift left 16 to make it a fix32 integer.
    p8_seed_rng_state((uint32_t)time(NULL) << 16);
    m_memory[MEMORY_CURSOR] = cursor_x;
    m_memory[MEMORY_CURSOR + 1] = cursor_y;
}

static void p8_common_reset_cart()
{
    p8_close_cartdata();
#ifdef ENABLE_AUDIO
    audio_stop();
#endif
    if (!lua_running) {
        lua_shutdown_api();
        lua_load_api();
    }
    p8_reset();
    m_frames = 0;
    p8_reset_input();
    p8_update_input();
}

void p8_new_cart(void)
{
    assert(!cart_running);
    m_current_cart_file_name[0] = '\0';
    m_real_current_cart_file_name[0] = '\0';
#ifdef P8_PORT
    m_rom_cached = false;
    if (!m_cart_memory)
        m_cart_memory = (uint8_t *)malloc(CART_MEMORY_SIZE);
#endif
    if (m_cart_memory)
        memset(m_cart_memory, 0, CART_MEMORY_SIZE);
    memset(m_memory, 0, CART_MEMORY_SIZE);
    p8_common_reset_cart();
}

void p8_reset_cart(void)
{
    p8_rom_read(0, m_memory, CART_MEMORY_SIZE);
    p8_common_reset_cart();
}

void p8_rom_read(unsigned offset, uint8_t *dest, unsigned len)
{
    if (offset >= CART_MEMORY_SIZE || len == 0)
        return;
    if (len > CART_MEMORY_SIZE - offset)
        len = CART_MEMORY_SIZE - offset;
    if (m_cart_memory) {
        memcpy(dest, m_cart_memory + offset, len);
        return;
    }
    size_t got = 0;
#ifdef P8_PORT
    if (m_rom_cached) {
        FILE *f = fopen(P8_ROM_CACHE, "rb");
        if (f) {
            if (fseek(f, (long)offset, SEEK_SET) == 0)
                got = fread(dest, 1, len, f);
            fclose(f);
        }
    }
#endif
    if (got < len)
        memset(dest + got, 0, len - got);
}

void p8_rom_write(unsigned offset, const uint8_t *src, unsigned len)
{
    if (offset >= CART_MEMORY_SIZE || len == 0)
        return;
    if (len > CART_MEMORY_SIZE - offset)
        len = CART_MEMORY_SIZE - offset;
    if (m_cart_memory) {
        memcpy(m_cart_memory + offset, src, len);
        return;
    }
#ifdef P8_PORT
    if (m_rom_cached) {
        FILE *f = fopen(P8_ROM_CACHE, "r+b");
        if (f) {
            if (fseek(f, (long)offset, SEEK_SET) == 0)
                fwrite(src, 1, len, f);
            fclose(f);
        }
    }
#endif
}

static void p8_reset_cart_and_screen(void)
{
    p8_reset_cart();
    memset(m_memory + MEMORY_SCREEN, 0, MEMORY_SCREEN_SIZE);
    m_memory[MEMORY_CURSOR] = 0;
    m_memory[MEMORY_CURSOR + 1] = 0;
}

void __attribute__ ((noreturn)) p8_abort()
{
    assert(cart_running);
    longjmp(jmpbuf_restart, 1);
}

void __attribute__ ((noreturn)) p8_restart()
{
    assert(cart_running);
    restart = true;
    p8_abort();
}

void p8_quit()
{
    quit_requested = true;
    if (cart_running || lua_running)
        p8_abort();
}

bool p8_is_cart_running(void)
{
    return cart_running;
}

bool p8_is_quit_requested(void)
{
    return quit_requested;
}

int p8_make_full_path(char *ret, int ret_size, const char *dir_path, const char *file_name)
{
    if (!ret || !dir_path || !file_name || ret_size < 3) {
        errno = EINVAL;
        return -1;
    }

    if (strcmp(file_name, "..") == 0) {
        if (strcmp(dir_path, ".") == 0) {
            ret[0] = '.';
            ret[1] = '.';
            ret[2] = '\0';
        } else {
            char *slash = strrchr(dir_path, '/');
            if (!slash)
                slash = strrchr(dir_path, '\\');
            if ((slash && strcmp(slash, "..") == 0) ||
                (!slash && strcmp(dir_path, "..") == 0)) {
                int written = snprintf(ret, ret_size, "%s/%s", dir_path, file_name);
                if (written < 0 || (size_t)written >= (size_t)ret_size)
                    return -1;
            } else if (slash && slash[1] == '\0' && dir_path[1] == ':' && slash==dir_path+2) {
                // If going up a directory from the root of a drive,
                // go up to the list of drives rather than the current
                // directory of the drive.
                // i.e. "C:\" -> "" rather than "C:\" -> "C:"
                ret[0] = '\0';
            } else if (slash && dir_path[1] == ':' && slash==dir_path+2) {
                // If going up to the root of the drive don't erase
                // the trailing slash.
                if (slash - dir_path + 2 > (size_t)ret_size) {
                    errno = ENAMETOOLONG;
                    return -1;
                }
                memcpy(ret, dir_path, slash + 1 - dir_path);
                ret[slash + 1 - dir_path] = '\0';
            } else if (slash && slash==dir_path) {
                ret[0] = '/';
                ret[1] = '\0';
            } else if (slash) {
                // Go up one directory
                if (slash - dir_path + 1 > (size_t)ret_size) {
                    errno = ENAMETOOLONG;
                    return -1;
                }
                memcpy(ret, dir_path, slash - dir_path);
                ret[slash - dir_path] = '\0';
            } else if (dir_path[0] == '\0') {
                ret[0] = '\0';
            } else {
                ret[0] = '.';
                ret[1] = '\0';
            }
        }
    } else if (dir_path[0] == '\0' || strcmp(dir_path, ".") == 0) {
        if (strtcpy(ret, file_name, ret_size) == -1)
            return -1;
    } else {
        // Build full path with dir/file
        int written = snprintf(ret, ret_size, "%s/%s", dir_path, file_name);
        if (written < 0 || (size_t)written >= (size_t)ret_size)
            return -1;
    }
    return 0;
}

int p8_resolve_relative_path(char *dest_filename, const char *src_filename, size_t dest_size, bool for_cstore)
{
    if (src_filename[0] == '/' || src_filename[1] == ':')
        return strtcpy(dest_filename, src_filename, dest_size);

    if (!m_current_cart_dir[0])
        return strtcpy(dest_filename, src_filename, dest_size);

    for (int pass=1;pass<=(for_cstore?1:2);pass++) {
        const char *cart_dir = (pass == 1) ? DEFAULT_CARTS_PATH : m_current_cart_dir;
        int ret = snprintf(dest_filename, dest_size, "%s/%s", cart_dir, src_filename);
        if (pass == (for_cstore ? 1 : 2) || access(dest_filename, F_OK) == 0)
            return (ret > 0 && (size_t)ret < dest_size) ? ret : -1;
    }

    return -1;
}

void p8_set_skip_main_loop_if_no_callbacks(bool skip)
{
    skip_main_loop_if_no_callbacks = skip;
}

bool p8_get_skip_main_loop_if_no_callbacks(void)
{
    return skip_main_loop_if_no_callbacks;
}

bool p8_open_cartdata(const char *id)
{
    if (cartdata)
        return false;
    /* a name, as PICO-8 takes it: no nil (femto8 crashed), and nothing that leaves the folder */
    size_t idlen = id ? strlen(id) : 0;
    if (idlen == 0 || idlen > 64)
        return false;
    for (const char *c = id; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
            return false;
    int ret = MKDIR(CARTDATA_PATH);
    if (ret == -1 && errno != EEXIST) {
        return false;
    }
    char *path = alloca(strlen(CARTDATA_PATH) + 1 + strlen(id) + 1);
    sprintf(path, "%s/%s", CARTDATA_PATH, id);
    cartdata = fopen(path, "r+b");
    if (!cartdata) {
        cartdata = fopen(path, "w+b");
        if (!cartdata) {
            return false;
        }
    }
    fseek(cartdata, 0, SEEK_SET);
    uint8_t *dst = m_memory + MEMORY_CARTDATA;
    size_t n = fread(dst, 1, 0x100, cartdata);
    if (n < 0x100) {
        memset(dst + n, 0, 0x100 - n);
    }
    if (!cartdata_saved) cartdata_saved = (uint8_t *)malloc(0x100);
    if (cartdata_saved) memcpy(cartdata_saved, dst, 0x100);
    cartdata_saved_at = p8_clock();
    return true;
}

static void write_cartdata(void)
{
    fseek(cartdata, 0, SEEK_SET);
    fwrite(m_memory + MEMORY_CARTDATA, 0x100, 1, cartdata);
    fflush(cartdata);
    if (cartdata_saved) memcpy(cartdata_saved, m_memory + MEMORY_CARTDATA, 0x100);
    cartdata_saved_at = p8_clock();
}

/* After each frame: written if it has changed and the last write was a while ago. */
void p8_flush_cartdata(void)
{
    if (!cartdata || !cartdata_needs_flush) return;
    if (cartdata_saved && !memcmp(cartdata_saved, m_memory + MEMORY_CARTDATA, 0x100)) {
        cartdata_needs_flush = false;             /* the same again: nothing to write */
        return;
    }
    if (p8_clock() - cartdata_saved_at < CARTDATA_SAVE_EVERY) return;   /* (later) */
    cartdata_needs_flush = false;
    write_cartdata();
}

void p8_delayed_flush_cartdata(void)
{
    cartdata_needs_flush = true;
}

void p8_close_cartdata(void)
{
    if (cartdata) {
        if (!cartdata_saved || memcmp(cartdata_saved, m_memory + MEMORY_CARTDATA, 0x100)) write_cartdata();   /* the last of it */
        fclose(cartdata);
        free(cartdata_saved);
        cartdata_saved = NULL;
        cartdata = NULL;
    }
}

void p8_show_io_icon(bool show)
{
    if (show) {
        overlay_draw_icon(io_icon, P8_WIDTH - 8, 0);
    } else {
        overlay_draw_rectfill(P8_WIDTH - 8, 0, P8_WIDTH-1, 7, OVERLAY_TRANSPARENT_COLOR);
        p8_dialog_draw_stack();
    }
    p8_flip();
}

/* Wraps text into multiple lines, breaking at spaces when possible.
 * Returns the number of lines (1 to max_lines).
 * Each output line is null-terminated.
 * output_lines is assumed to be: char output_lines[max_lines][max_chars_per_line+1]
 */
int wrap_text(const char *text, int max_lines, int max_chars_per_line, char *output_lines)
{
    int text_len = (int)strlen(text);
    int output_line_count = 0;
    int text_pos = 0;

    /* Handle empty string case */
    if (text_len == 0) {
        output_lines[0] = '\0';
        return 1;
    }

    while (text_pos < text_len && output_line_count < max_lines) {
        char *line = output_lines + (output_line_count * (max_chars_per_line + 1));
        int line_len = 0;
        int space_pos = -1;

        /* Find where to break: look for space within max_chars_per_line */
        while (text_pos + line_len < text_len && line_len < max_chars_per_line) {
            if (text[text_pos + line_len] == ' ') {
                space_pos = line_len;
            }
            line_len++;
        }

        /* If text needs more lines than max_lines, truncate */
        if (output_line_count >= max_lines - 1 && text_pos + line_len < text_len) {
            /* Copy remaining text truncated to max_chars_per_line */
            int copy_len = max_chars_per_line;
            if (copy_len > text_len - text_pos)
                copy_len = text_len - text_pos;
            memcpy(line, text + text_pos, copy_len);
            line[copy_len] = '\0';
            output_line_count++;
            break;
        }

        /* If we reached end of text */
        if (text_pos + line_len >= text_len) {
            int copy_len = text_len - text_pos;
            memcpy(line, text + text_pos, copy_len);
            line[copy_len] = '\0';
            output_line_count++;
            break;
        }

        /* We hit max_chars_per_line boundary */
        if (space_pos >= 0) {
            /* Break at last space */
            memcpy(line, text + text_pos, space_pos);
            line[space_pos] = '\0';
            /* Skip the space */
            text_pos += space_pos + 1;
        } else {
            /* Force break after max_chars_per_line */
            memcpy(line, text + text_pos, max_chars_per_line);
            line[max_chars_per_line] = '\0';
            text_pos += max_chars_per_line;
        }

        output_line_count++;
    }

    return output_line_count;
}

void p8_show_error_dialog(const char **lines, int line_count, p8_error_severity_t severity)
{
    assert(line_count <= 4);

    char wrapped_lines[16][29];
    p8_dialog_control_t controls[18];
    int control_count = 0;

    /* Add label controls for each line, wrapping if necessary */
    for (int i = 0; i < line_count; i++) {
        if (!lines[i][0])
            continue;
        fprintf(stderr, "%s\n", lines[i]);

        int num_wrapped = wrap_text(lines[i], 16 - control_count, 28, &wrapped_lines[control_count][0]);
        for (int j = 0; j < num_wrapped; j++) {
            controls[control_count] = (p8_dialog_control_t)DIALOG_LABEL(wrapped_lines[control_count]);
            control_count++;
        }
    }

    /* Add spacing and button bar */
    controls[control_count++] = (p8_dialog_control_t)DIALOG_SPACING();
    controls[control_count++] = (p8_dialog_control_t)DIALOG_BUTTONBAR_OK_ONLY();

    p8_dialog_t error_dialog;
    const char *title = (severity == P8_ERROR_WARNING) ? "warning" : "error";
    p8_dialog_init(&error_dialog, title, controls, control_count, 120);
    p8_dialog_run(&error_dialog);
    p8_dialog_cleanup(&error_dialog);
}

/* The name the pause menu's "show version" gives: this port's own (Card-8 is femto8
 * made lean; its version string says so), femto8's anywhere else. */
#ifdef P8_PORT
#define P8_VERSION_NAME "Card-8"
#else
#define P8_VERSION_NAME "femto8"
#endif

void p8_show_version_dialog(void)
{
    extern const char *femto8_version;
    char femto8_version_string[50];
    snprintf(femto8_version_string, sizeof femto8_version_string, P8_VERSION_NAME " %s", femto8_version);

    p8_dialog_control_t controls[] = {
        DIALOG_LABEL(femto8_version_string),
        DIALOG_SPACING(),
        DIALOG_BUTTONBAR_OK_ONLY()
    };

    p8_dialog_t dialog;
    p8_dialog_init(&dialog, P8_VERSION_NAME " version", controls, sizeof(controls) / sizeof(controls[0]), 0);
    p8_dialog_run(&dialog);
    p8_dialog_cleanup(&dialog);
}

void p8_show_lua_error_dialog(void)
{
    const char *err_type;
    char err_msg[256];
    char position[33];
    int lineno = 0;
    err_msg[0] = '\0';
    lua_get_error(&err_type, err_msg, sizeof(err_msg), NULL, &lineno);
    snprintf(position, sizeof(position), "at line %d", lineno);

    const char *lines[] = {
        err_type ? err_type : "",
        err_msg,
        position
    };
    p8_show_error_dialog(lines, 3, P8_ERROR_ERROR);
}


/* Clipboard functions */
void p8_clipboard_set(const char *text)
{
#if defined(SDL)
    SDL_SetClipboardText(text);
#else
    strtcpy(m_clipboard, text, sizeof(m_clipboard));
#endif
}

char *p8_clipboard_get(void)
{
    char *text;
#if defined(SDL)
    char *clip_text = SDL_GetClipboardText();
    if (clip_text) {
        text = strdup(clip_text);
        SDL_free(clip_text);
    } else {
        text = strdup("");
    }
#else
    text = strdup(m_clipboard);
#endif
    return text;
}
