#!/bin/sh
# same_as_before.sh REF_BINARY NEW_BINARY — every test cart, 400 frames of scripted
# NEW_ARGS: options for the new one only (e.g. "--flash 512"). The frames (every 5th; every one for drawtest) and the sound must come out identical.
# Carts: the test carts in carts/, and whatever games are in carts-local/ (not published; see its README).
REF=$1; NEW=$2; CARTS=$(dirname "$0")/../carts; LOCAL=$(dirname "$0")/../carts-local
K="20-21:X,40-41:O,60-120:R,130-200:L,150-151:X,210-260:U,270-330:D,300-301:O,340-345:X,350-379:R,360-361:O,385:P,392-393:D"
T=$(mktemp -d); bad=0
for c in "$CARTS"/*.p8 "$CARTS"/*.png "$LOCAL"/*.p8 "$LOCAL"/*.png; do
  [ -f "$c" ] || continue
  b=$(basename "$c")
  mkdir -p "$T/a/$b" "$T/b/$b"
  E=5; case "$b" in drawtest*|romtest*) E=1;; esac
  timeout 120 "$REF" "$c" --frames 400 --gc 100,1000 --keys "$K" --dump "$T/a/$b" --every $E --wav "$T/a/$b.wav" >/dev/null 2>&1
  timeout 120 "$NEW" "$c" --frames 400 --gc 100,1000 $NEW_ARGS --keys "$K" --dump "$T/b/$b" --every $E --wav "$T/b/$b.wav" >/dev/null 2>&1
  n=0; d=0
  for f in "$T/a/$b"/*.ppm; do n=$((n+1)); cmp -s "$f" "$T/b/$b/$(basename "$f")" || d=$((d+1)); done
  w=same; cmp -s "$T/a/$b.wav" "$T/b/$b.wav" || w=DIFFERENT
  [ $d -eq 0 ] && [ $w = same ] || bad=1
  echo "$b: $n frames, $d different, sound $w"
done
rm -rf "$T"
exit $bad
