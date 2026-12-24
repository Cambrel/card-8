![Card-8](docs/logo.png)

# Card-8

Unofficial PICO-8 cart player for the **M5Stack Cardputer ADV**.

Plays `.p8` and `.p8.png` carts from the SD card, and can browse and download
carts from the PICO-8 BBS over Wi-Fi (Splore). Runs on the stock Cardputer ADV
(ESP32-S3, 8 MB flash, no PSRAM). Celeste runs well with memory to spare.

> Card-8 is a third-party project. It is not made or endorsed by Lexaloffle
> Games and it is not PICO-8 - there are no editors, and not every cart will
> run. PICO-8 is a trademark of Lexaloffle Games. If you like these games,
> [buy PICO-8](https://www.lexaloffle.com/pico-8.php).

![The cart list](docs/screenshots/menu.png)

![Rustwing running](docs/screenshots/game.png)

![The top screen on a 128x64 OLED](docs/screenshots/top-screen.png)

*The cart list, a game (Rustwing), and the top screen on a 128x64 OLED.
Captured from the PC build of the same code.*

The emulator is based on [femto8](https://github.com/benbaker76/femto8), heavily
reworked to fit in about 300 KB of RAM and run roughly 5x faster. Versions 1.0
to 1.9 were called "PICO-8 for Cardputer".

## Features

- Plays carts from `/pico8/carts` on the SD card
- Splore: browse featured / new / WIP / jam carts and search the BBS
- Full PICO-8 sound (rewritten synth: all waveforms, effects, custom instruments, music)
- Tilt controls using the ADV's motion sensor
- Bluetooth LE gamepads and keyboards (Xbox Series X|S and others)
- Optional second "top screen" on the Grove port (small I2C OLEDs, M5Stack units)
- Carts that can't run on the Cardputer get hidden automatically after they fail

## Install

Download the files from the [latest release](../../releases/latest).

**With M5Launcher:** copy one of the `-app-only.bin` files to the SD card and
install it from the launcher.

**Without M5Launcher:** flash the merged image over USB (this replaces whatever
is on the Cardputer):

```
esptool.py --chip esp32s3 write_flash 0x0 card8-merged.bin
```

| File | Splore (Wi-Fi) | Bluetooth pad | Notes |
|---|:---:|:---:|---|
| `card8-app-only.bin` | yes | no | normal version |
| `card8-play-app-only.bin` | no | no | ~40 KB more memory for carts |
| `card8-pad-app-only.bin` | yes | yes | ~19 KB less memory |
| `card8-play-pad-app-only.bin` | no | yes | pad, no Wi-Fi |
| `card8-merged.bin` | yes | no | full image for USB flashing |

Bluetooth takes memory even when it's off, so it only lives in the `-pad`
builds. If a cart says "out of memory", try `card8-play-app-only.bin`.

Put carts in `/pico8/carts`. Downloads from Splore go to `/pico8/bbs`. Both
show up in the list. Upgrading from 1.x: just install over it, carts, saves and
settings stay where they are.

## Controls

| Action | Keys |
|---|---|
| Move | `;` `.` `,` `/` (the arrow keys) |
| O button | `Z`, `C` or `N` |
| X button | `X`, `V` or `M` |
| Pause menu | `Enter` or `P` |
| Quit cart | `` ` `` (Esc) |
| Volume | `Fn` + `;` / `.` |
| Brightness | `Fn` + `,` / `/` |
| FPS / CPU load | `Fn` + `F` |
| Tilt on/off, recalibrate | `Fn` + `T`, `Fn` + `R` |
| Bluetooth pad on/off, pair new pad | `Fn` + `B`, `Fn` + `G` (pad builds) |
| Top screen type, flip it | `Fn` + `S`, `Fn` + `D` |
| Player 2 | `E` `S` `D` `F` move, `Tab`/`Shift` O, `A`/`Q` X |

In the cart list: `;` `.` to scroll, `,` `/` jumps five, `Enter` plays, `H`
shows or hides hidden carts. Splore is the first entry in the list (or press
`Tab`).

## Tilt

Press `Fn` + `T` to turn it on. The first time it asks you to tilt the
Cardputer right and then up, so it knows how the sensor is mounted and which
way you call "up". `Fn` + `R` redoes that. However you're holding it when a
game starts counts as level. Tilting past about 13 degrees presses that
direction. Only on the ADV (the original Cardputer has no sensor).

## Bluetooth pad

Only in the `-pad` builds. `Fn` + `B` in the menu turns it on or off (the
Cardputer restarts).

Put your pad in pairing mode (Xbox: hold the pair button until the logo
flashes fast). Card-8 grabs the first pad or keyboard it sees in pairing mode
and remembers it, so after that it reconnects on its own. `Fn` + `G` forgets it
and pairs a new one.

| Pad | In game | In menus |
|---|---|---|
| D-pad / left stick | move | scroll |
| A, Y | O | open |
| B, X | X | back |
| Start / Menu | pause menu | open |

**Works:** Bluetooth LE pads and keyboards - Xbox Series X|S, Xbox One (1708)
and Elite 2 on controller firmware 5.x, most pads sold as "BLE", and the Steam
Controller in Bluetooth mode. There's no whitelist; it reads the pad's own HID
descriptor, so unknown pads usually work too.

**Doesn't work:** PlayStation, Switch, Wii and most 8BitDo pads. They use
classic Bluetooth, which the ESP32-S3 doesn't have.

Wi-Fi and Bluetooth share one radio, so if Splore is slow in the pad build,
turn the pad off while browsing. If Bluetooth ever crashes on startup, the
next boot comes up with the pad switched off.

## Top screen

You can plug a small display into the Grove port and it shows the current
cart's label (in black and white), its name, play time, volume and battery.
With nothing plugged in it costs nothing.

| Display | Size | Auto-detected |
|---|---|---|
| SSD1306 OLED 0.96" | 128x64 | yes |
| SSD1306 OLED 0.91" | 128x32 | usually |
| SH1106 OLED 1.3" | 128x64 | usually |
| M5Stack Unit OLED | 128x64 | usually |
| M5Stack Unit Mini OLED | 72x40 | no, pick it with `Fn` + `S` |
| M5Stack Unit Glass | 128x64 | yes |
| M5Stack Unit Glass2 | 128x64 | as a plain OLED, pick it if the picture is off |
| M5Stack Unit LCD | 240x135 | yes |

Wiring for a bare OLED module: GND to G, VCC to 5V, SDA to G2, SCL to G1. The
port gives 5 V, so make sure your module takes 5 V. Plug it in before turning
the Cardputer on, it's only detected at boot.

If the picture is garbled, press `Fn` + `S` in the menu to cycle through the
display types (the Cardputer restarts after a moment). `Fn` + `D` flips it.

It's an info screen, not a mirror of the game: the Grove port is I2C and far
too slow to send game frames.

## Splore

First time: pick your Wi-Fi network and enter the password (it's saved on the
Cardputer). Then:

- `,` `/` switch between featured, new, WIP, jam and search
- `;` `.` scroll (the next page loads in the background)
- `S` search
- `H` show/hide carts that won't run here
- `Enter` download and play (a green tick means you already have it)
- `` ` `` back to your carts

Wi-Fi is turned off before a cart starts to free up memory. When you quit the
cart you're back where you were. Pages are cached on the SD card, so going back
doesn't hit the network again.

Downloads use HTTPS, but the certificate isn't checked (there's no certificate
store on the device).

Note: this is my own Splore client, not Lexaloffle's. Their
[terms of use](https://www.lexaloffle.com/info.php?page=tos) ask third-party
clients to get permission, which Card-8 doesn't have. It identifies itself as
`Card-8` to the BBS, caches everything and downloads each cart only once. If
you'd rather not use it, `card8-play-app-only.bin` has no network code at all.
Carts belong to their authors.

## Memory

The Cardputer has no PSRAM, so memory is the limit, not speed. PICO-8 lets a
cart use up to 2 MB of Lua memory; here it gets whatever is left after the
emulator, which is a lot less. The top-right corner of the list shows free memory.

In a test of 473 BBS carts, roughly three quarters fit. Small and classic carts (Celeste,
most jam games, most older carts) are fine. Big modern carts often aren't.
A cart that runs out of memory just stops with "out of memory" and gets hidden
from the list. Delete `/pico8/.cache/hidden.txt` to give hidden carts another try.

To make more carts fit, compiled code, long strings and debug info are written
to flash instead of RAM, tables are stored more compactly, and PICO-8's unused
upper 32 KB of RAM is lent to Lua. The details are in
[docs/HOW-IT-WORKS.md](docs/HOW-IT-WORKS.md).

## Building

Needs [PlatformIO](https://platformio.org/).

```
pio run -e cardputer-adv            # main build
pio run -e cardputer-adv-play       # no Wi-Fi
pio run -e cardputer-adv-pad        # with Bluetooth pad
pio run -e cardputer-adv-play-pad   # pad, no Wi-Fi
tools/run_tests.sh                  # PC tests (needs gcc-multilib)
tools/release.sh                    # builds everything into dist/
```

Version and name are set in `cardputer/src/Config.h`.

`host/` builds the emulator core for a PC, which is what the tests use. Tests
that need real games look for them in `carts-local/` and skip if they aren't
there (other people's carts aren't included in this repo). `tools/ui_preview`
renders the menus on a PC frame by frame.

## Not supported (yet)

- `#include` in `.p8` files
- Mouse and devkit keyboard
- Saving `.p8.png` with `cstore()` (`.p8` works)
- Two Bluetooth pads, rumble
- Mirroring the game on the top screen, SPI displays

## License

MIT, see `LICENSE`. Third-party parts keep their own licenses, listed in
`THIRD-PARTY-NOTICES.md`: femto8 (MIT), Lua 5.2 (MIT), ZEPTO-8 functions
(WTFPL), miniz (MIT), TLSF (BSD), lodepng (zlib), PICO-8 font (CC0,
Lexaloffle), PICO-8 code compression routines (Lexaloffle, modified with bounds
checks), M5Stack libraries (MIT), Arduino-ESP32 (LGPL 2.1).

No carts are included. PICO-8 is a trademark of Lexaloffle Games.
