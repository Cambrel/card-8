"""make_brand.py - the logo: pixel art kept here as text, turned into
cardputer/src/brand_data.h (flash, PICO-8 colour indices) and, with --preview,
mock-ups of the screens that use it (tools/brand/preview_*.png).

Colours are PICO-8's: 0 black 1 dark blue 2 purple 3 dark green 4 brown
5 dark grey 6 light grey 7 white 8 red 9 orange a yellow b green c blue
d lavender e pink f peach; '.' is see-through."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'cardputer', 'src', 'brand_data.h')

PAL = [(0, 0, 0), (29, 43, 83), (126, 37, 83), (0, 135, 81), (171, 82, 54), (95, 87, 79), (194, 195, 199),
       (255, 241, 232), (255, 0, 77), (255, 163, 0), (255, 236, 39), (0, 228, 54), (41, 173, 255),
       (131, 118, 156), (255, 119, 168), (255, 204, 170)]

# A game cartridge, drawn from shapes (crisp edges): a light body with a bevel and
# a cut corner, a vent, a window with a sunset over two rows of hills, a dark
# plate with a play mark, gold contacts. 32 x 32, and 12 x 12 for title bars.
import math


def draw_emblem():
    g = [['.'] * 32 for _ in range(32)]

    def put(x, y, c):
        if 0 <= x < 32 and 0 <= y < 32: g[y][x] = c

    x0, x1, y0, y1 = 4, 27, 1, 26
    cut = 4                                            # the top right corner
    def inside(x, y):
        return x0 <= x <= x1 and y0 <= y <= y1 and not (x > x1 - cut and y < y0 + (x - (x1 - cut)))
    for y in range(32):
        for x in range(32):
            if inside(x, y):
                edge = not (inside(x - 1, y) and inside(x + 1, y) and inside(x, y - 1) and inside(x, y + 1))
                put(x, y, '0' if edge else '6')
    for y in range(y0 + 1, y1):                        # bevel: light top left, dark bottom right
        for x in range(x0 + 1, x1):
            if g[y][x] != '6': continue
            if g[y][x - 1] == '0' or g[y - 1][x] == '0': put(x, y, '7')
            elif g[y][x + 1] == '0' or g[y + 1][x] == '0' or g[y - 1][x + 1] == '0': put(x, y, 'd')
    for x in range(8, 19, 2): put(x, 3, 'd')           # the vent

    wx0, wx1, wy0, wy1 = 7, 24, 5, 17                  # the window, its frame
    for y in range(wy0, wy1 + 1):
        for x in range(wx0, wx1 + 1):
            put(x, y, '0' if x in (wx0, wx1) or y in (wy0, wy1) else '2')
    sky = {6: '2', 7: '2', 8: '8', 9: '8', 10: '9', 11: '9', 12: '9', 13: '9', 14: '9', 15: '9', 16: '9'}
    for y in range(wy0 + 1, wy1):
        for x in range(wx0 + 1, wx1): put(x, y, sky[y])
    cx, cy, r = 15.5, 11.5, 3.6                        # the sun
    for y in range(wy0 + 1, wy1):
        for x in range(wx0 + 1, wx1):
            if (x - cx) ** 2 + (y - cy) ** 2 <= r * r: put(x, y, 'a' if y < 11 else 'a')
    for x in range(wx0 + 1, wx1):                      # hills: purple behind, dark blue in front
        back = 12 + round(1.2 * math.sin(x * 0.55 + 1.0))
        front = 14 + round(1.0 * math.sin(x * 0.8 + 2.4))
        for y in range(back, wy1): put(x, y, '2')
        for y in range(front, wy1): put(x, y, '1')

    for y in range(19, 24):                            # the plate
        for x in range(10, 22):
            corner = (x in (10, 21)) and (y in (19, 23))
            if not corner: put(x, y, '1')
    for y, w in ((19, 1), (20, 2), (21, 3), (22, 2), (23, 1)):   # the play mark
        for x in range(14, 14 + w): put(x, y, '7')

    for x in range(7, 25):                             # contacts
        put(x, 27, '0')
        put(x, 28, 'a' if x % 2 == 0 else '0')
        put(x, 29, '9' if x % 2 == 0 else '0')
        put(x, 30, '0')
    return [''.join(r) for r in g]


def draw_small():
    g = [['.'] * 12 for _ in range(12)]
    def put(x, y, c):
        if 0 <= x < 12 and 0 <= y < 12: g[y][x] = c
    for y in range(0, 10):
        for x in range(1, 11):
            edge = x in (1, 10) or y in (0, 9) or (x == 10 and y == 1) or (x == 9 and y == 0)
            if x == 10 and y == 0: continue
            put(x, y, '0' if edge else '6')
    for x in range(2, 9): put(x, 1, '7')
    for y in range(2, 8): put(2, y, '7')
    rows = {3: '22222', 4: '88a88', 5: '99a99', 6: '11911'}
    for x in range(3, 9):
        put(x, 2, '0'); put(x, 7, '0')
    for y, cols in rows.items():
        put(3, y, '0'); put(9, y, '0') if False else None
        for i, c in enumerate(cols): put(4 + i, y, c)
        put(9, y, '0')
    for y in range(2, 8): put(3, y, '0'); put(9, y, '0')
    for x in range(3, 9): put(x, 8, 'd')
    for x in range(2, 10):
        put(x, 10, 'a' if x % 2 == 0 else '0')
        put(x, 11, '0')
    return [''.join(r) for r in g]


EMBLEM = draw_emblem()
SMALL = draw_small()

# The wordmark's letters: bold, 7 high (one PICO-8 font row is 5).
FONT = {
    'C': [".####", "##...", "##...", "##...", "##...", "##...", ".####"],
    'A': [".####.", "##..##", "##..##", "######", "##..##", "##..##", "##..##"],
    'R': ["#####.", "##..##", "##..##", "#####.", "##.##.", "##..##", "##..##"],
    'D': ["#####.", "##..##", "##..##", "##..##", "##..##", "##..##", "#####."],
    '-': ["....", "....", "....", "####", "....", "....", "...."],
    '8': [".####.", "##..##", "##..##", ".####.", "##..##", "##..##", ".####."],
    ' ': ["..", "..", "..", "..", "..", "..", ".."],
}
WORD = "CARD-8"


def fix(rows, w, h):
    """rows to exactly w x h, '.' padded (hand-drawn rows drift)"""
    rows = [(r + '.' * w)[:w] for r in rows][:h]
    return rows + ['.' * w] * (h - len(rows))


def word_bitmap(text):
    cols = []
    for i, ch in enumerate(text):
        g = FONT[ch]
        if i: cols.append(['.'] * 7)
        for x in range(len(g[0])):
            cols.append([g[y][x] for y in range(7)])
    return [''.join(c[y] for c in cols) for y in range(7)]


def idx(ch):
    return 255 if ch == '.' else int(ch, 16)


def c_array(name, rows):
    vals = [idx(ch) for r in rows for ch in r]
    lines = []
    for i in range(0, len(vals), 32):
        lines.append('    ' + ', '.join('%d' % v for v in vals[i:i + 32]) + ',')
    return 'static const uint8_t %s[] = {\n%s\n};\n' % (name, '\n'.join(lines))


def write_header():
    em = fix(EMBLEM, 32, 32)
    sm = fix(SMALL, 12, 12)
    wd = word_bitmap(WORD)
    with open(OUT, 'w') as f:
        f.write('// brand_data.h - made by tools/brand/make_brand.py (edit the pixel art there).\n')
        f.write('// PICO-8 colour indices, 255 = see-through; in flash.\n#pragma once\n#include <stdint.h>\n\n')
        f.write('#define BRAND_EMBLEM_W 32\n#define BRAND_EMBLEM_H 32\n' + c_array('BRAND_EMBLEM', em) + '\n')
        f.write('#define BRAND_SMALL_W 12\n#define BRAND_SMALL_H 12\n' + c_array('BRAND_SMALL', sm) + '\n')
        f.write('// "%s": 1 = ink\n#define BRAND_WORD_W %d\n#define BRAND_WORD_H 7\n' % (WORD, len(wd[0])))
        f.write(c_array('BRAND_WORD', [''.join('1' if ch == '#' else '.' for ch in r) for r in wd]).replace('255', '0'))
    print('wrote', OUT)


# ---- mock-ups --------------------------------------------------------------------------

def preview():
    from PIL import Image
    em = fix(EMBLEM, 32, 32)
    sm = fix(SMALL, 12, 12)
    wd = word_bitmap(WORD)

    def blit(img, rows, x0, y0, s=1, ink=None):
        for y, r in enumerate(rows):
            for x, ch in enumerate(r):
                if ch in '.': continue
                c = PAL[ink] if ink is not None else PAL[int(ch, 16)]
                for dy in range(s):
                    for dx in range(s):
                        img.putpixel((x0 + x * s + dx, y0 + y * s + dy), c)

    def word(img, x, y, s):
        rows = [r.replace('#', '1') for r in wd]
        blit(img, rows, x + s, y + s, s, ink=2)      # shadow
        blit(img, rows, x, y, s, ink=7)

    # the boot splash
    img = Image.new('RGB', (240, 135), PAL[0])
    blit(img, em, 120 - 32, 10, 2)
    ww = len(wd[0]) * 2
    word(img, 120 - ww // 2, 82, 2)
    # a progress bar, half way, with its shimmer
    for x in range(40, 200):
        img.putpixel((x, 116), PAL[1]); img.putpixel((x, 117), PAL[1])
    for x in range(40, 120):
        c = PAL[14] if not (100 <= x < 110) else PAL[15]
        img.putpixel((x, 116), c); img.putpixel((x, 117), c)
    img.resize((960, 540), Image.NEAREST).save(os.path.join(HERE, 'preview_splash.png'))

    # the emblem alone, big
    big = Image.new('RGB', (34, 34), PAL[1])
    blit(big, em, 1, 1, 1)
    big.resize((340, 340), Image.NEAREST).save(os.path.join(HERE, 'preview_emblem.png'))

    # the menu's title bar
    bar = Image.new('RGB', (106, 18), PAL[0])
    blit(bar, sm, 2, 3, 1)
    word(bar, 18, 5, 1)
    bar.resize((636, 108), Image.NEAREST).save(os.path.join(HERE, 'preview_title.png'))
    print('previews in', HERE)


if __name__ == '__main__':
    write_header()
    if '--preview' in sys.argv:
        preview()
