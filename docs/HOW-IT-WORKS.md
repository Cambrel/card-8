# How it works

Notes on how Card-8 fits PICO-8 into an ESP32-S3 with no PSRAM. Most of this is
about memory, because that's what decides which carts run.

## Numbers

Measured on a PC with the core built 32-bit (so pointers and Lua objects are
the same size as on the ESP32), Celeste, 1800 frames:

| | femto8 originally | Card-8 |
|---|---|---|
| buffers | 501 KB | 74 KB |
| smallest Lua pool Celeste runs in | 256 KB peak | 65 KB (code in flash), ~105 KB without |
| work per frame (x86 instructions, incl. sound) | 5.0 M | 1.07 M |

Share of 473 BBS carts that fit, by memory free for Lua:

| free for Lua | 64 KB | 96 KB | 112 KB | 128 KB | 160 KB | 256 KB |
|---|---|---|---|---|---|---|
| 1.2 | 36% | 54% | 63% | 68% | 74% | 82% |
| 1.3 | 59% | 73% | 75% | 77% | 82% | 88% |
| 1.7 | 62% | 74% | 76% | 78% | 83% | 89% |
| 1.8 / 1.9 | 63% | 76% | 78% | 81% | 85% | 90% |

Even at 256 KB about one cart in ten doesn't fit. Big modern carts are built
for PICO-8's 2 MB.

## Loading

- `.p8.png` carts are inflated in pieces (miniz's tinfl, one 32 KB window) and
  unfiltered a row at a time. `.p8` is read line by line. Loading peaks at
  about 46 KB.
- The cart's code is unpacked to `/pico8/.cache/code.lua` and compiled from
  there, so the source text and the compiler are never in RAM at the same time.
- The 17 KB cart ROM (what `reload()` reads from) stays on the SD card in
  `/pico8/.cache/rom.bin`.
- Both code decompressors are bounds-checked, so a broken download is rejected
  instead of overflowing a buffer.

## Lua memory

- **Own allocator.** Lua gets a TLSF pool (4 bytes overhead per block) instead
  of the ESP-IDF heap, which adds poisoning to every allocation.
- **Incremental GC** (pause 100, step 1000). Celeste's peak drops from 256 KB
  to about 100 KB.
- **Code in flash.** Each function is written to flash right after it's
  compiled, and RAM only keeps a small header. Strings created by the compiler
  (constants, local names) and string constants longer than 40 characters go
  there too. It uses the `p8code` partition from the merged image, or the
  FAT/SPIFFS partition M5Launcher gives apps (it asks before using one that
  has files in it). Without flash space, carts are compiled without debug info
  instead.
- **Smaller tables.** Hash entries are 12 bytes instead of 20 (Lua 5.4 style
  layout with a 16-bit next index), about 17% less memory on the same carts.
- **Shapes for objects.** Tables with only named fields (`{x=1, y=2}`) store 8
  bytes per field. The field names are kept once in a shape shared by every
  table with the same fields in the same order. A table falls back to a normal
  hash table when it gets other keys or more than 16 names.
- **Upper RAM goes to Lua.** PICO-8's RAM from 0x8000 to 0xffff is only used by
  carts that ask for it. Until a cart touches it, it's part of Lua's pool. If a
  cart does touch it, the cart restarts with that RAM kept as RAM, and that's
  remembered in `/pico8/.cache/upper_ram.txt`.
- **`poke(a, ord(s, 1, n))` and friends.** `ord`, `unpack` and `peek` notice
  when their results go straight into `poke`/`poke2`/`poke4` and write them
  directly instead of pushing thousands of values on the Lua stack
  (`core/lua/lp8sink.h`).
- **Faster common paths.** `for x in all(t)` runs inside the VM without a
  function call, and `t.k` / `t.k = v` skip the metamethod lookup when there
  can't be one.

## Drawing and the display

- `rectfill`, `spr`, `map`, lines and circles are drawn a row (or 8 pixels in
  one 32-bit word) at a time instead of per pixel. Unusual cases (bit-plane
  masks, sprite fill patterns) still use the original code.
- Lua and drawing run on core 1. Keyboard, sound and the display run on core 0.
  A frame is handed over as PICO-8's 8 KB screen plus its palette, and core 0
  only sends rows that changed, by DMA.
- If a cart can't keep up, at most every other frame is skipped (like PICO-8)
  and below that the game just runs slower, so the picture never freezes.
- `dset()` writes are batched to at most every 2 seconds instead of every frame.
- The menus are drawn in 16-row bands with no full framebuffer, about 15 KB
  plus up to three cached labels. All of it is freed before a cart starts.

## Sound

The synth (`core/p8_audio.c`) is a rewrite. femto8's restarted every waveform
on each note (clicks), rounded pitch to whole samples (high notes up to ¾ of a
semitone sharp), and had no phaser, custom instruments or loops.

Now: notes last speed × 183 samples at 22050 Hz, pitch is within a cent,
waveforms keep their phase, volume changes are smoothed over 1 ms, all eight
waveforms and all effects work, custom instruments, loops and music flags work
as in PICO-8, and four loud channels are soft-limited instead of wrapping. It
was checked against test carts for pitch, note length, loops and patterns, and
on 158 BBS carts.

## Tests

`tools/run_tests.sh` builds the core for the PC (`host/`) and checks that:

- the loader reads every test cart exactly like femto8's parser
- Celeste plays 1800 frames in a 110 KB pool from both formats
- starting and stopping carts five times leaks nothing
- sending only changed rows gives a pixel-exact display
- Bluetooth pad reports decode to the right buttons (`tools/pad_test`)
- the top screen picture is right for every display size (`tools/top_test`)

Given an older `host/p8host`, `tools/same_as_before.sh` checks every cart still
draws and sounds the same, frame for frame.

`host/p8host CART` options: `--frames N`, `--keys "40-41:X,60-200:R"`,
`--dump DIR --every K`, `--wav FILE`, `--cap BYTES`, `--gc PAUSE,STEPMUL`,
`--live K`, `--cycles N`, `--flash KB`, `--strip`, `--loadtest CARTS...`,
`--code CART`, `--rom CART FILE`.

## Source layout

```
core/              femto8 plus the P8_PORT platform layer
  p8_lean_load.c   streaming cart loader
  p8_lheap.c       Lua's pool
  p8_audio.c       the synth
  lua/             Lua 5.2 with fix32 numbers
  tlsf/ miniz/ lexaloffle/
cardputer/src/     Board, Emu, Ui, Shelf, Menu, Splore, Brand, CodeFlash,
                   Compat, Pad + hid_report.c, Top + top_draw.c, bbs.c
host/              the core on a PC, for tests
tools/             tests, ui_preview, cart and asset scripts, release.sh
carts/             test carts
carts-local/       your own copies of games for the tests (not in the repo)
```
