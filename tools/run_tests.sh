#!/bin/sh
# run_tests.sh — everything that can be checked without a Cardputer.
#   tools/run_tests.sh [REFERENCE_P8HOST]
# With a reference binary (an earlier host/p8host), every test cart must also
# draw and sound exactly as it did with it.
set -e
cd "$(dirname "$0")/.."
ok() { echo "  ok: $*"; }

# Games other people made are not part of this repository. Tests that play them
# look in carts-local/ (see its README) and are skipped when they aren't there.
all_carts() { ls carts/*.p8 carts/*.png carts-local/*.p8 carts-local/*.png 2>/dev/null; }
have() { for f in "$@"; do [ -f "$f" ] || return 1; done; }
skip() { echo "  skipped: needs $* (see carts-local/README.md)"; }
CEL=carts-local/celeste.p8
CELPNG=carts-local/celeste.p8.png

echo "PC build of the core"
make -s -C host >/dev/null
H=host/p8host

echo "loading: the lean loader against femto8's own parser (ROM, code, label; each alone too)"
n=$($H --loadtest $(all_carts) | grep -c '"code_same":true,"code_first_diff":-1,"code_len":[0-9]*,"label_same":true,"parts_alone_ok":true')
total=$(all_carts | wc -l)
[ "$n" -eq "$total" ] || { echo "  FAILED: $n of $total carts load the same"; exit 1; }
ok "$n carts"

echo "Celeste in a 110 KB Lua pool (its ROM passes through the pool while loading), 1800 frames of play"
K="30-31:X,60-62:X,90-400:R,110-112:O,150-152:O,200-202:X,300-900:R,320-322:X,400-402:O,900-1800:L,950-952:O,1000-1002:X"
if have $CEL $CELPNG; then
for c in $CEL $CELPNG; do
  $H $c --frames 1800 --gc 100,1000 --cap 110000 --keys "$K" 2>/dev/null | tail -1 | grep -q '"ok":true,"frames":1800' || { echo "  FAILED: $c"; exit 1; }
done
ok "both formats"
else skip $CEL $CELPNG; fi

echo "with its code in (write-protected) flash, Celeste plays in an 82 KB pool, 32 KB of it PICO-8's upper RAM"
if have $CELPNG; then
for c in $CELPNG; do
  $H $c --frames 1800 --gc 100,1000 --cap 84000 --flash 512 --keys "$K" 2>/dev/null | tail -1 | grep -q '"ok":true,"frames":1800' || { echo "  FAILED: $c"; exit 1; }
done
ok "yes"
else skip $CELPNG; fi

echo "poke(a, ord(s,1,n)) / unpack(t) / peek(b,n) straight into RAM: the same bytes as one value at a time"
$H carts/sinktest.p8 --frames 3 2>/dev/null | grep -q "sinktest 50 passed, 0 failed" || { echo "  FAILED"; exit 1; }
ok "50 cases"

echo "1.7: the map's width, cartdata's 64 numbers, stat(120), long string constants (in flash and not)"
for a in "" "--flash 512"; do
  $H carts/fixtest17.p8 --frames 30 $a 2>/dev/null | grep -q "fixtest17 0 failed" || { echo "  FAILED ($a)"; exit 1; }
done
ok "yes"

echo "1.8: tables of names (shapes): fields, pairs, next, lists, metatables, weak tables, collection"
for a in "" "--flash 512"; do
  $H carts/shapetest.p8 --frames 60 $a 2>/dev/null | grep -q "shapetest 0 failed" || { echo "  FAILED ($a)"; exit 1; }
done
ok "yes"

echo "a cart using RAM 0x8000-0xffff (memset, the screen moved there, @) starts again with it, once"
$H carts/uppertest.p8 --frames 200 --cap 120000 --keys "$K" 2>/dev/null | tail -1 | grep -q '"ok":true,"frames":200,.*"upper":true,"lent":false' || { echo "  FAILED"; exit 1; }
lent=0
for c in carts/drawtest.p8 $CEL carts-local/picad.p8.png; do
  have $c || continue
  $H $c --frames 200 --keys "$K" 2>/dev/null | tail -1 | grep -q '"upper":false,"lent":true' || { echo "  FAILED: $c had the RAM back"; exit 1; }
  lent=$((lent+1))
done
ok "yes, and $lent other carts keep it lent"

echo "starting, playing and stopping five times: nothing may be left behind"
LEAK=carts/drawtest.p8; have $CEL && LEAK=$CEL
$H $LEAK --frames 100 --cycles 5 --keys "30-31:X" 2>/dev/null | tail -1 | grep -q '"ok":true' || { echo "  FAILED"; exit 1; }
ok "no leaks ($LEAK)"

echo "the synth: pitches, a custom instrument, loops, SFX lengths, music patterns (needs python3 with numpy)"
if python3 -c "import numpy" 2>/dev/null; then
  python3 tools/sound_test.py "$H" || { echo "  FAILED"; exit 1; }
else
  echo "  skipped: no numpy"
fi

echo "every test cart runs 400 frames (a display taking only changed rows stays exact)"
for c in $(all_carts); do
  $H $c --frames 400 --gc 100,1000 --keys "20-21:X,40-41:O,60-120:R,130-200:L" >/dev/null 2>&1 || { echo "  FAILED: $c"; exit 1; }
done
ok "all"

echo "every test cart with its code in flash and no debug info (writing to code in flash would crash)"
for c in $(all_carts); do
  $H $c --frames 400 --gc 100,1000 --flash 512 --keys "20-21:X,40-41:O,60-120:R,130-200:L" >/dev/null 2>&1 || { echo "  FAILED: $c"; exit 1; }
  $H $c --frames 400 --gc 100,1000 --strip --keys "20-21:X,40-41:O,60-120:R,130-200:L" >/dev/null 2>&1 || { echo "  FAILED (stripped): $c"; exit 1; }
done
ok "all"

if [ -n "$1" ]; then
  echo "the same pictures and sound as $1"
  tools/same_as_before.sh "$1" "$H" | grep -v " 0 different, sound same" && exit 1 || true
  ok "identical"
  echo "and the same with code in flash (Super Oval prints its own memory use, which is lower: skipped)"
  NEW_ARGS="--flash 512" tools/same_as_before.sh "$1" "$H" | grep -v " 0 different, sound same" | grep -v "^super-oval" && exit 1 || true
  ok "identical"
fi

echo "a Bluetooth pad's reports: real Xbox report maps, a keyboard, plain pads, a mouse, damaged ones"
gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I cardputer/src \
  -o tools/pad_test/pad_test tools/pad_test/pad_test.c cardputer/src/hid_report.c
tools/pad_test/pad_test | tail -1 | grep -q ", 0 failed" || { tools/pad_test/pad_test | grep -E "FAILED|failed"; exit 1; }
ok "$(tools/pad_test/pad_test | tail -1)"

echo "a second screen's picture: every size of display, labels as black and white, damaged states"
gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I cardputer/src \
  -o tools/top_test/top_test tools/top_test/top_test.c cardputer/src/top_draw.c
tools/top_test/top_test | tail -1 | grep -q ", 0 failed" || { tools/top_test/top_test | grep -E "FAILED|failed"; exit 1; }
ok "$(tools/top_test/top_test | tail -1)"

# Asked for only (CARD8_TEST_BBS=1): the tests don't call on the BBS by themselves.
echo "Splore's listing reader (one page from the BBS; only with CARD8_TEST_BBS=1)"
if [ -n "$CARD8_TEST_BBS" ]; then
make -s -C tools/bbs_test >/dev/null 2>&1 || gcc -O2 -I cardputer/src -I core/miniz -o tools/bbs_test/bbs_test tools/bbs_test/bbs_test.c cardputer/src/bbs.c cardputer/src/png_stream.c core/miniz/miniz_tinfl.c
T=$(mktemp -d)
if curl -sS -m 20 -A "Card-8-tests (unofficial third-party player)" -o "$T/list.png" "https://www.lexaloffle.com/bbs/cpost_lister3.php?max=32&start_index=0&cat=7&sub=2&orderby=featured&version=000208w&cfil=0" 2>/dev/null; then
  tools/bbs_test/bbs_test "$T/list.png" "$T" | head -1 | grep -q "32 carts" && ok "a featured page reads as 32 carts" || { echo "  FAILED"; exit 1; }
else
  echo "  skipped: no answer"
fi
rm -rf "$T"
else
  echo "  skipped"
fi
echo "all passed"
