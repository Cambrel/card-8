# Changelog

## 2.3 - 2026-12-24

- New logo: an 8 with a pixel sunset in it, and new lettering on the start
  screen.
- Fixed: `.p8` carts with a label showed "no label" in the menu (`.p8.png` carts
  were fine).

## 2.2 - 2026-12-03

- Top screen: a small display on the Grove port shows the cart's label, name,
  play time, volume and battery. Supports SSD1306 (128x64, 128x32) and SH1106
  OLEDs, M5Stack Unit OLED, Mini OLED, Glass, Glass2 and Unit LCD.
- `Fn` + `S` picks the display type, `Fn` + `D` flips it.
- Nothing changes with no display plugged in.

## 2.1 - 2026-12-03

- Bluetooth LE pads and keyboards in two new builds: `card8-pad-app-only.bin`
  and `card8-play-pad-app-only.bin`.
- Works with Xbox Series X|S, Xbox One / Elite 2 on firmware 5.x, generic BLE
  pads, BLE keyboards and the Steam Controller in Bluetooth mode. Pads are read
  from their HID descriptor, no whitelist.
- `Fn` + `B` turns the pad on/off, `Fn` + `G` pairs a new one.
- If Bluetooth crashes on startup, the next boot turns the pad off.
- The normal builds have no Bluetooth and keep the same free memory as 2.0.

## 2.0 - 2026-12-03

First public release. Renamed from "PICO-8 for Cardputer" to Card-8.

- Install over 1.x, carts/saves/settings stay in `/pico8`.
- New file names (`card8-*.bin`) and a `SHA256SUMS` file.
- Splore identifies itself to the BBS as `Card-8/2.0`.
- MIT license and `THIRD-PARTY-NOTICES.md`.
- Other people's carts removed from the source; tests look in `carts-local/`.

## 1.9

- Busy games are faster: `all()` loops and table field access take a shortcut,
  lines and circles are drawn by rows (up to 39% less work per frame).
- Frame skipping fixed: the picture no longer freezes on heavy scenes.
- `dset()` no longer writes to the SD card every frame.
- New menu look: label shelf, scrolling name wheel, animated launch, 60 fps UI.

## 1.8

- Objects with named fields use less memory (shared shapes).
- Compiler strings and names go to flash with the code.

## 1.7

- `poke(a, ord(...))`-style data unpacking no longer needs a huge Lua stack.
- Long string constants go to flash.
- Fixed big maps (`0x5f57` map width), `stat(120/121)`, `dget`/`dset` out of
  range, `split` corrupting its input.

## 1.4

- New sound synth: correct pitch, no clicks, all waveforms and effects, custom
  instruments, loops and music.

## 1.3

- Smaller Lua tables (about 17% less memory).
- PICO-8's upper 32 KB RAM is lent to Lua until a cart uses it.
- Fixes: built-in names as variables, `sub(s, -3)`, `\` and `>><` metamethods,
  `spr` without height, several crashes on `nil` arguments, out-of-range
  `peek`/`poke`, `cartdata` path escape.

## 1.0 - 1.2

- Port of femto8 to the Cardputer.
