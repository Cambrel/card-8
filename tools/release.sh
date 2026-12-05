#!/bin/sh
# release.sh — what a Card-8 release consists of, built into dist/card8-VERSION/:
#   card8-app-only.bin           for M5Launcher (with Splore)
#   card8-play-app-only.bin      for M5Launcher (no Wi-Fi: about 40 KB more for carts)
#   card8-pad-app-only.bin       the first with a Bluetooth pad
#   card8-play-pad-app-only.bin  the second with a Bluetooth pad
#   card8-merged.bin          bootloader + partitions + app, to flash at 0x0
#   card8-VERSION-src.zip     the source this was built from (no builds, no games)
#   LICENSE, THIRD-PARTY-NOTICES.md, CHANGELOG.md, INSTALL.txt, SHA256SUMS
# The version is the one in cardputer/src/Config.h.  PIO=... names another pio.
set -e
cd "$(dirname "$0")/.."

V=$(sed -n 's/^#define CARD8_VERSION "\(.*\)"$/\1/p' cardputer/src/Config.h)
[ -n "$V" ] || { echo "release: no CARD8_VERSION in cardputer/src/Config.h"; exit 1; }
grep -q "^## $V " CHANGELOG.md || { echo "release: CHANGELOG.md has no entry for $V"; exit 1; }
PIO=${PIO:-pio}
command -v "$PIO" >/dev/null || { echo "release: PlatformIO (pio) not found"; exit 1; }
OUT=dist/card8-$V
B=.pio/build

echo "Card-8 $V: building the four firmwares"
"$PIO" run -s -e cardputer-adv -e cardputer-adv-play -e cardputer-adv-pad -e cardputer-adv-play-pad

rm -rf "$OUT"
mkdir -p "$OUT"
cp $B/cardputer-adv/firmware.bin "$OUT/card8-app-only.bin"
cp $B/cardputer-adv-play/firmware.bin "$OUT/card8-play-app-only.bin"
cp $B/cardputer-adv-pad/firmware.bin "$OUT/card8-pad-app-only.bin"
cp $B/cardputer-adv-play-pad/firmware.bin "$OUT/card8-play-pad-app-only.bin"
BINS="card8-app-only.bin card8-play-app-only.bin card8-pad-app-only.bin card8-play-pad-app-only.bin"

# Each firmware must be the version it claims, under its own name.
for b in $BINS; do
  f="$OUT/$b"
  grep -a -q "$V (femto8 core)" "$f" || { echo "release: $f is not version $V"; exit 1; }
  grep -a -q "CARD-8" "$f" || { echo "release: $f does not carry the name"; exit 1; }
done
# The builds without Splore must have no network code in them...
for b in card8-play-app-only.bin card8-play-pad-app-only.bin; do
  if grep -a -q "cpost_lister" "$OUT/$b"; then echo "release: $b contains Splore"; exit 1; fi
done
# ...and Bluetooth must be in the -pad firmwares and nowhere else.
for b in card8-app-only.bin card8-play-app-only.bin; do
  if grep -a -q "NimBLE" "$OUT/$b"; then echo "release: $b contains Bluetooth"; exit 1; fi
done
for b in card8-pad-app-only.bin card8-play-pad-app-only.bin; do
  grep -a -q "NimBLE" "$OUT/$b" || { echo "release: $b has no Bluetooth in it"; exit 1; }
done

echo "the merged image (bootloader 0x0, partitions 0x8000, boot_app0 0xe000, app 0x10000)"
BOOT_APP0=${PLATFORMIO_CORE_DIR:-$HOME/.platformio}/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin
[ -f "$BOOT_APP0" ] || { echo "release: $BOOT_APP0 not found"; exit 1; }
"$PIO" pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 merge_bin -o "$OUT/card8-merged.bin" \
  0x0 $B/cardputer-adv/bootloader.bin \
  0x8000 $B/cardputer-adv/partitions.bin \
  0xe000 "$BOOT_APP0" \
  0x10000 $B/cardputer-adv/firmware.bin >/dev/null

echo "the source"
SRC=card8-$V-src
T=$(mktemp -d)
mkdir "$T/$SRC"
# everything but builds, the release folder and other people's games
tar -cf - \
  --exclude=./.pio --exclude=./dist --exclude=./.git --exclude=./host/build --exclude=./host/p8host --exclude=./cdata \
  --exclude=./tools/ui_preview/preview --exclude='./tools/ui_preview/*.o' --exclude=./tools/bbs_test/bbs_test \
  --exclude=./tools/pad_test/pad_test \
  --exclude=./tools/top_test/top_test \
  --exclude=__pycache__ --exclude='*.pyc' \
  --exclude='./carts-local/*.p8' --exclude='./carts-local/*.png' \
  . | tar -xf - -C "$T/$SRC"
if find "$T/$SRC/carts-local" -type f ! -name README.md | grep -q .; then
  echo "release: carts-local/ would be published"; rm -rf "$T"; exit 1
fi
( cd "$T" && zip -q -r -X "$SRC.zip" "$SRC" )
mv "$T/$SRC.zip" "$OUT/"
rm -rf "$T"

cp LICENSE THIRD-PARTY-NOTICES.md CHANGELOG.md "$OUT/"
cat > "$OUT/INSTALL.txt" <<EOF
Card-8 $V — an unofficial PICO-8-compatible player for the M5Stack Cardputer ADV.
Not made, endorsed or supported by Lexaloffle Games. PICO-8 is their trademark.

With M5Launcher
  Copy card8-app-only.bin to the SD card and install it from the Launcher.
  card8-play-app-only.bin is the same without Wi-Fi and Splore: carts get
  about 40 KB more memory.

With a Bluetooth pad or keyboard
  card8-pad-app-only.bin (with Splore) and card8-play-pad-app-only.bin
  (without Wi-Fi) are those two with Bluetooth in them. Bluetooth LE pads
  only: Xbox Series X|S and the like. PlayStation and Switch pads cannot
  work on this chip. Bluetooth takes memory from the carts even switched
  off, so take one of these only if you want a pad. Fn+B: pad on / off.
  Fn+G: pair another pad. More in the README.

With a top screen
  A small I2C display on the Grove port (an SSD1306 or SH1106 OLED, or
  M5Stack's Unit OLED, Mini OLED, Glass, Glass2 or LCD) shows the cart, the
  time played, the volume and the battery. All four files have it. Plug it
  in before switching on. Fn+S: which display (or off), in the menus.
  Fn+D: the other way up. More in the README.

Without a launcher
  esptool.py --chip esp32s3 write_flash 0x0 card8-merged.bin

Carts
  Put .p8 and .p8.png files in /pico8/carts on the SD card.

Check the files:  sha256sum -c SHA256SUMS
Keys, Splore, what fits and everything else: README.md in card8-$V-src.zip.
Licences: LICENSE (Card-8) and THIRD-PARTY-NOTICES.md (what it is built from).
EOF

( cd "$OUT" && sha256sum $BINS card8-merged.bin "$SRC.zip" > SHA256SUMS )
echo "Card-8 $V is in $OUT:"
ls -l "$OUT" | awk 'NR>1 {printf "  %9d  %s\n", $5, $9}'
