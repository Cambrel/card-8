"""make_brand.py - the logo: pixel art kept here as text, turned into
cardputer/src/brand_data.h (flash, PICO-8 colour indices) and, with --preview,
a picture of it (tools/brand/preview_emblem.png). The name's lettering is in
make_ui_assets.py; the screens themselves: tools/ui_preview.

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

# The 8 of Card-8: a white 8 whose two holes are windows on one picture, a sunset
# above and its reflection in the sea below. 32 x 32, and 12 x 12 for title bars.
SKY = ["222222222222", "222222222222", "88888aa88888", "888aaaaaa888", "88aaaaaaaa88", "99aaaaaaaa99", "9aaaaaaaaaa9"]
SEA = ["1aaaaaaaaaa1", "111111111111", "c11aaaaaa11c", "111111111111", "111199991111", "1cc1111111c1", "111118811111",
       "1111111cc111"]


def draw_emblem():
    g = [['.'] * 32 for _ in range(32)]
    x0, x1, y0, y1, waist = 6, 25, 2, 27, 14           # the 8, and the row it is narrowest at

    def inside(x, y):
        if not (x0 <= x <= x1 and y0 <= y <= y1): return False
        in_x = min(x - x0, x1 - x)
        if in_x + min(y - y0, y1 - y) < 2: return False        # the corners cut off
        return in_x >= 2 - abs(y - waist)                      # the nick at the waist

    for y in range(32):                                # its shadow, then itself
        for x in range(32):
            if inside(x - 1, y - 1): g[y][x] = '2'
    for y in range(32):
        for x in range(32):
            if inside(x, y): g[y][x] = '7'
    for rows, top in ((SKY, 6), (SEA, 16)):
        for y, r in enumerate(rows):
            for x, c in enumerate(r): g[top + y][10 + x] = c
    return [''.join(r) for r in g]


def draw_small():
    return ["..7777777...",
            ".777777777..",
            ".7788a8877..",
            ".778aaa8772.",
            ".779aaa9772.",
            "..777777722.",
            ".777777777..",
            ".771aaa1772.",
            ".7711911772.",
            ".7777777772.",
            "..777777722.",
            "...2222222.."]


EMBLEM = draw_emblem()
SMALL = draw_small()

def fix(rows, w, h):
    """rows to exactly w x h, '.' padded (hand-drawn rows drift)"""
    rows = [(r + '.' * w)[:w] for r in rows][:h]
    return rows + ['.' * w] * (h - len(rows))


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
    with open(OUT, 'w') as f:
        f.write('// brand_data.h - made by tools/brand/make_brand.py (edit the pixel art there).\n')
        f.write('// PICO-8 colour indices, 255 = see-through; in flash.\n#pragma once\n#include <stdint.h>\n\n')
        f.write('#define BRAND_EMBLEM_W 32\n#define BRAND_EMBLEM_H 32\n' + c_array('BRAND_EMBLEM', em) + '\n')
        f.write('#define BRAND_SMALL_W 12\n#define BRAND_SMALL_H 12\n' + c_array('BRAND_SMALL', sm) + '\n')
    print('wrote', OUT)


def preview():
    from PIL import Image
    big = Image.new('RGB', (48, 34), PAL[1])           # both, on dark blue
    for rows, x0, y0 in ((fix(EMBLEM, 32, 32), 1, 1), (fix(SMALL, 12, 12), 34, 11)):
        for y, r in enumerate(rows):
            for x, ch in enumerate(r):
                if ch != '.': big.putpixel((x0 + x, y0 + y), PAL[int(ch, 16)])
    big.resize((480, 340), Image.NEAREST).save(os.path.join(HERE, 'preview_emblem.png'))
    print('preview in', HERE)


if __name__ == '__main__':
    write_header()
    if '--preview' in sys.argv:
        preview()
