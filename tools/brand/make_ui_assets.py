"""make_ui_assets.py — the menus' icons, as data for flash.

    python3 tools/brand/make_ui_assets.py            # writes cardputer/src/ui_assets.h and ui_icons.h
    python3 tools/brand/make_ui_assets.py sheet.png  # ... and a picture of the icons

The type is PICO-8's own font (core/data/pico_font.h), which has no accents:
UI_FOLD here says which plain letter stands for each accented one (Latin-1 and
Latin Extended-A, Czech included), so "žluťoučký" shows as "zlutoucky".

Icons are drawn here, eight times too big, and scaled down to 4-bit masks.

Needs: pip install pillow
"""
import os
import sys
import unicodedata

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'cardputer', 'src', 'ui_assets.h')


def plain(cp):
    """an accented letter as the ASCII letter under it ('?' when there is none)"""
    special = {0xC6: 'A', 0xE6: 'a', 0xD0: 'D', 0xF0: 'd', 0xD8: 'O', 0xF8: 'o', 0xDE: 'T', 0xFE: 't', 0xDF: 's',
               0x110: 'D', 0x111: 'd', 0x126: 'H', 0x127: 'h', 0x131: 'i', 0x138: 'k', 0x141: 'L', 0x142: 'l',
               0x152: 'O', 0x153: 'o', 0x166: 'T', 0x167: 't', 0x17F: 's', 0xA0: ' ', 0xD7: 'x', 0xAD: '-'}
    if cp in special:
        return special[cp]
    base = unicodedata.normalize('NFD', chr(cp))[0]
    return base if 32 <= ord(base) < 127 else '?'


S = 8            # drawn this many times too big


def canvas(w, h):
    im = Image.new('L', (w * S, h * S), 0)
    return im, ImageDraw.Draw(im)


def P(*v):       # pixel coordinates -> canvas
    return [int(round(a * S)) for a in v]


def line(d, pts, w=1.5):
    pts = [(int(round(x * S)), int(round(y * S))) for x, y in pts]
    d.line(pts, fill=255, width=int(round(w * S)), joint='curve')
    r = w * S / 2
    for x, y in pts:
        d.ellipse((x - r, y - r, x + r, y + r), fill=255)


def ic_enter():
    im, d = canvas(10, 9)
    line(d, [(8.2, 1.2), (8.2, 5.4), (1.8, 5.4)], 1.5)
    line(d, [(4.0, 3.0), (1.6, 5.4), (4.0, 7.8)], 1.5)
    return im


def ic_globe():
    im, d = canvas(11, 11)
    d.ellipse(P(0.3, 0.3, 10.7, 10.7), fill=255)
    d.ellipse(P(1.6, 1.6, 9.4, 9.4), fill=0)
    d.ellipse(P(3.0, 0.9, 8.0, 10.1), outline=255, width=int(1.2 * S))
    d.rectangle(P(0.9, 4.9, 10.1, 6.1), fill=255)
    return im


def ic_search():
    im, d = canvas(10, 10)
    d.ellipse(P(0.4, 0.4, 7.2, 7.2), fill=255)
    d.ellipse(P(2.0, 2.0, 5.6, 5.6), fill=0)
    line(d, [(6.3, 6.3), (8.9, 8.9)], 1.7)
    return im


def ic_lock():
    im, d = canvas(8, 10)
    d.rounded_rectangle(P(1.6, 0.4, 6.4, 7.0), int(2.4 * S), outline=255, width=int(1.4 * S))
    d.rounded_rectangle(P(0.3, 4.2, 7.7, 9.7), int(1.2 * S), fill=255)
    return im


def ic_chev(left):
    im, d = canvas(5, 9)
    pts = [(3.8, 1.2), (1.2, 4.5), (3.8, 7.8)] if left else [(1.2, 1.2), (3.8, 4.5), (1.2, 7.8)]
    line(d, pts, 1.6)
    return im


def ic_check():
    im, d = canvas(10, 8)
    line(d, [(1.3, 4.2), (3.8, 6.6), (8.6, 1.4)], 1.7)
    return im


def ic_down():
    im, d = canvas(9, 10)
    line(d, [(4.5, 0.9), (4.5, 6.0)], 1.5)
    line(d, [(1.8, 3.8), (4.5, 6.4), (7.2, 3.8)], 1.5)
    line(d, [(1.0, 9.0), (8.0, 9.0)], 1.4)
    return im


def ic_warn():
    im, d = canvas(13, 12)
    d.polygon([tuple(P(6.5, 0.6)), tuple(P(12.5, 11.2)), tuple(P(0.5, 11.2))], fill=255)
    line(d, [(6.5, 0.9), (12.2, 10.9), (0.8, 10.9), (6.5, 0.9)], 1.2)
    d.rounded_rectangle(P(5.8, 3.9, 7.2, 7.9), int(0.6 * S), fill=0)
    d.ellipse(P(5.7, 8.6, 7.3, 10.2), fill=0)
    return im


def ic_sd():
    im, d = canvas(9, 11)
    d.polygon([tuple(P(*p)) for p in ((0.5, 1.4), (1.4, 0.5), (6.0, 0.5), (8.5, 3.0), (8.5, 9.6), (7.6, 10.5), (1.4, 10.5), (0.5, 9.6))], fill=255)
    for x in (2.0, 3.6, 5.2):
        d.rectangle(P(x, 1.6, x + 0.9, 3.8), fill=0)
    return im


def ic_speaker():
    im, d = canvas(10, 9)
    d.polygon([tuple(P(*p)) for p in ((0.4, 3.0), (2.4, 3.0), (5.0, 0.6), (5.0, 8.4), (2.4, 6.0), (0.4, 6.0))], fill=255)
    d.arc(P(3.4, 1.5, 9.4, 7.5), -50, 50, fill=255, width=int(1.3 * S))
    return im


def ic_play():
    im, d = canvas(7, 8)
    d.polygon([tuple(P(*p)) for p in ((0.8, 0.5), (6.5, 4.0), (0.8, 7.5))], fill=255)
    return im


def ic_o():
    im, d = canvas(9, 9)
    d.ellipse(P(0.4, 0.4, 8.6, 8.6), fill=255)
    d.ellipse(P(2.2, 2.2, 6.8, 6.8), fill=0)
    return im


def ic_x():
    im, d = canvas(9, 9)
    line(d, [(1.5, 1.5), (7.5, 7.5)], 1.9)
    line(d, [(7.5, 1.5), (1.5, 7.5)], 1.9)
    return im


def ic_tri(dx, dy):
    im, d = canvas(7, 7)
    pts = {(0, -1): ((3.5, 0.9), (6.4, 5.8), (0.6, 5.8)), (0, 1): ((0.6, 1.2), (6.4, 1.2), (3.5, 6.1)),
           (-1, 0): ((0.9, 3.5), (5.8, 0.6), (5.8, 6.4)), (1, 0): ((1.2, 0.6), (6.1, 3.5), (1.2, 6.4))}[(dx, dy)]
    d.polygon([tuple(P(*p)) for p in pts], fill=255)
    return im


def ic_back():
    im, d = canvas(9, 9)
    line(d, [(8.0, 4.5), (1.4, 4.5)], 1.5)
    line(d, [(4.2, 1.6), (1.3, 4.5), (4.2, 7.4)], 1.5)
    return im


def ic_wifi():
    im, d = canvas(12, 9)
    for r, w in ((8.2, 1.5), (5.3, 1.5)):
        d.arc(P(6 - r, 8.2 - r, 6 + r, 8.2 + r), 225, 315, fill=255, width=int(w * S))
    d.ellipse(P(4.8, 6.4, 7.2, 8.8), fill=255)
    return im


def ic_star():
    im, d = canvas(5, 5)
    d.polygon([tuple(P(*p)) for p in ((2.5, 0), (3.2, 1.8), (5, 2.5), (3.2, 3.2), (2.5, 5), (1.8, 3.2), (0, 2.5), (1.8, 1.8))], fill=255)
    return im


def ic_ring():
    """Splore's planet has a ring: an ellipse tilted 20 degrees, drawn for a planet
    36 pixels across in the middle of this picture. Its far half is hidden where
    the planet is in front of it."""
    w, h, tilt = 58, 30, -20
    big = Image.new('L', (w * S, h * S), 0)
    for front in (True, False):
        layer = Image.new('L', (w * S * 2, w * S * 2), 0)
        d = ImageDraw.Draw(layer)
        cx = cy = w * S
        rx, ry = 27.5 * S, 7.5 * S
        d.arc((cx - rx, cy - ry, cx + rx, cy + ry), 0 if front else 180, 180 if front else 360, fill=255, width=int(2.4 * S))
        layer = layer.rotate(-tilt, Image.BICUBIC)
        layer = layer.crop((cx - w * S // 2, cy - h * S // 2, cx + w * S // 2, cy + h * S // 2))
        if not front:                                # behind the planet: only what shows beside it
            hole = Image.new('L', layer.size, 255)
            r = 18.6 * S
            ImageDraw.Draw(hole).ellipse((w * S / 2 - r, h * S / 2 - r, w * S / 2 + r, h * S / 2 + r), fill=0)
            layer = Image.composite(layer, Image.new('L', layer.size, 0), hole)
        big = Image.composite(Image.new('L', big.size, 255), big, layer)
    return big


def ic_big_chev(left):
    im, d = canvas(16, 28)
    pts = [(12.5, 3), (3.5, 14), (12.5, 25)] if left else [(3.5, 3), (12.5, 14), (3.5, 25)]
    line(d, pts, 3.4)
    return im


def ic_eye_off():
    im, d = canvas(15, 11)
    d.ellipse(P(0.3, 1.2, 14.7, 9.8), outline=255, width=int(1.4 * S))
    d.ellipse(P(5.2, 3.2, 9.8, 7.8), fill=255)
    cut = Image.new('L', im.size, 0)
    ImageDraw.Draw(cut).line([tuple(P(2.0, 11.0)), tuple(P(13.6, -0.6))], fill=255, width=int(3.2 * S))
    im = Image.composite(Image.new('L', im.size, 0), im, cut)
    line(ImageDraw.Draw(im), [(2.6, 10.2), (12.6, 0.6)], 1.4)
    return im


def ic_eye():
    im, d = canvas(15, 11)
    d.ellipse(P(0.3, 1.2, 14.7, 9.8), outline=255, width=int(1.4 * S))
    d.ellipse(P(5.2, 3.2, 9.8, 7.8), fill=255)
    return im


def ic_sun():
    im, d = canvas(11, 11)
    d.ellipse(P(3.1, 3.1, 7.9, 7.9), fill=255)
    import math
    for k in range(8):
        a = k * math.pi / 4
        line(d, [(5.5 + 4.1 * math.cos(a), 5.5 + 4.1 * math.sin(a)), (5.5 + 5.0 * math.cos(a), 5.5 + 5.0 * math.sin(a))], 1.1)
    return im


def ic_planet():
    """Splore's mark in the list: the tile's ringed planet, small."""
    from PIL import ImageChops
    w, h = 15, 12
    cx, cy, r = 7.5, 6.0, 3.4
    im, d = canvas(w, h)
    d.ellipse(P(cx - r, cy - r, cx + r, cy + r), fill=255)

    def ring(start, end, width):
        size = w * S * 2
        c = size // 2
        layer = Image.new('L', (size, size), 0)
        rx, ry = 6.9 * S, 2.1 * S
        ImageDraw.Draw(layer).arc((c - rx, c - ry, c + rx, c + ry), start, end, fill=255, width=max(1, int(round(width * S))))
        layer = layer.rotate(22, Image.BICUBIC)
        x0, y0 = c - int(cx * S), c - int(cy * S)
        return layer.crop((x0, y0, x0 + w * S, y0 + h * S))

    beside = Image.new('L', im.size, 255)                       # the far half shows only beside the planet
    ImageDraw.Draw(beside).ellipse(P(cx - r - 0.7, cy - r - 0.7, cx + r + 0.7, cy + r + 0.7), fill=0)
    im = ImageChops.lighter(im, ImageChops.multiply(ring(180, 360, 1.15), beside))
    im = ImageChops.subtract(im, ImageChops.multiply(ring(0, 180, 2.6), ImageChops.invert(beside)))   # a gap where it crosses
    im = ImageChops.lighter(im, ring(0, 180, 1.15))
    return im


def ic_tilt():
    """the Cardputer, leaning"""
    w, h = 13, 11
    big = Image.new('L', (w * S * 3, h * S * 3), 0)
    d = ImageDraw.Draw(big)
    cx, cy = big.width // 2, big.height // 2
    d.rounded_rectangle((cx - 5.6 * S, cy - 3.4 * S, cx + 5.6 * S, cy + 3.4 * S), radius=int(1.4 * S), outline=255, width=int(1.4 * S))
    d.rectangle((cx - 3.4 * S, cy - 1.6 * S, cx + 1.0 * S, cy + 1.2 * S), fill=255)      # its screen
    big = big.rotate(-22, Image.BICUBIC, center=(cx, cy))
    return big.crop((cx - w * S // 2, cy - h * S // 2, cx - w * S // 2 + w * S, cy - h * S // 2 + h * S))


# The name, as the logo has it: letters cut out of cards, leaning. Two masks the
# same size (the letters, and the 8 in its own colour); Brand.cpp draws them
# three times, a pixel apart, for the cyan and red behind them.
WORD_H = 22


def ic_word(eight):
    n = 1.9                                            # the cut corners; a letter is 7 x 10
    win, leg = [(2.4, 2.5), (4.6, 2.5), (4.6, 4.5), (2.4, 4.5)], [(2.4, 6.7), (4.6, 6.7), (4.6, 10.1), (2.4, 10.1)]
    letters = {
        'C': ([(0, 0), (7 - n, 0), (7, n), (7, 10), (0, 10)], [[(2.4, 2.5), (7.1, 2.5), (7.1, 7.5), (2.4, 7.5)]], 7),
        'A': ([(n, 0), (7 - n, 0), (7, n), (7, 10), (0, 10), (0, n)], [win, leg], 7),
        'R': ([(0, 0), (7 - n, 0), (7, n), (7, 4.7), (6.1, 5.6), (7, 6.5), (7, 10), (0, 10)], [win, leg], 7),
        'D': ([(0, 0), (7 - n, 0), (7, n), (7, 10 - n), (7 - n, 10), (0, 10)], [[(2.4, 2.5), (4.6, 2.5), (4.6, 7.5), (2.4, 7.5)]], 7),
        '-': ([(0, 3.9), (3.4, 3.9), (3.4, 6.1), (0, 6.1)], [], 3.4),
        '8': ([(0, 0), (7 - n, 0), (7, n), (7, 4.1), (6.1, 5), (7, 5.9), (7, 10), (0, 10), (0, 5.9), (0.9, 5), (0, 4.1)],
              [[(2.4, 2.3), (4.6, 2.3), (4.6, 3.9), (2.4, 3.9)], [(2.4, 6.1), (4.6, 6.1), (4.6, 7.9), (2.4, 7.9)]], 7)}
    u, gap, lean = WORD_H / 10, 0.9, 0.13
    im, d = canvas(int((5 * 7 + 3.4 + 5 * gap + 10 * lean) * u + 1), WORD_H)
    x = 0
    for ch in 'CARD-8':
        body, holes, adv = letters[ch]
        if (ch == '8') == eight:
            for i, shape in enumerate([body] + holes):
                d.polygon([tuple(P((x + a + lean * (10 - b)) * u, b * u)) for a, b in shape], fill=0 if i else 255)
        x += adv + gap
    return im


ICONS = [
    ('ENTER', ic_enter), ('GLOBE', ic_globe), ('SEARCH', ic_search), ('LOCK', ic_lock),
    ('CHEV_L', lambda: ic_chev(True)), ('CHEV_R', lambda: ic_chev(False)), ('CHECK', ic_check),
    ('DOWNLOAD', ic_down), ('WARN', ic_warn), ('SD', ic_sd), ('SPEAKER', ic_speaker), ('PLAY', ic_play),
    ('O', ic_o), ('X', ic_x), ('UP', lambda: ic_tri(0, -1)), ('DOWN', lambda: ic_tri(0, 1)),
    ('LEFT', lambda: ic_tri(-1, 0)), ('RIGHT', lambda: ic_tri(1, 0)), ('BACK', ic_back), ('WIFI', ic_wifi),
    ('STAR', ic_star), ('RING', ic_ring), ('BIG_L', lambda: ic_big_chev(True)), ('BIG_R', lambda: ic_big_chev(False)),
    ('EYE_OFF', ic_eye_off), ('SUN', ic_sun), ('PLANET', ic_planet), ('EYE', ic_eye), ('TILT', ic_tilt),
    ('WORD', lambda: ic_word(False)), ('WORD_8', lambda: ic_word(True)),
]


def icon_rows(im):
    w, h = im.width // S, im.height // S
    small = im.resize((w, h), Image.BOX)
    return w, h, [[min(15, (small.getpixel((x, y)) + 8) // 17) for x in range(w)] for y in range(h)]


# ---- writing it out --------------------------------------------------------------------

def pack(rows):
    out = bytearray()
    for r in rows:
        for i in range(0, len(r), 2):
            out.append(r[i] | ((r[i + 1] if i + 1 < len(r) else 0) << 4))
    return out


def c_bytes(name, data):
    lines = [f'static const uint8_t {name}[{len(data)}] = {{']
    for i in range(0, len(data), 32):
        lines.append('    ' + ','.join(str(b) for b in data[i:i + 32]) + ',')
    lines.append('};')
    return '\n'.join(lines)


def main():
    icons = [(n, *icon_rows(fn())) for n, fn in ICONS]
    o = ['// ui_assets.h — made by tools/brand/make_ui_assets.py: do not edit.',
         '// The menus\' icons (4 bits a pixel) and the plain letter for each accented one, kept in flash.',
         '#pragma once', '#include <stdint.h>', '',
         'struct UiIconData { uint16_t at; uint8_t w, h; };', '']
    fold = ''.join(plain(cp) for cp in range(0xA0, 0x180))
    o.append('// U+00A0..U+017F: the letter PICO-8\'s font shows for it')
    o.append('static const char UI_FOLD[%d] = {' % len(fold))
    for i in range(0, len(fold), 32):
        o.append('    ' + ' '.join("'%s'," % ('\\\'' if c == "'" else '\\\\' if c == '\\' else c) for c in fold[i:i + 32]))
    o.append('};')
    o.append('')
    data = bytearray()
    table = []
    for n, w, h, rows in icons:
        table.append((len(data), w, h))
        data += pack(rows)
    o.append(c_bytes('UI_ICON_PX', data))
    o.append(f'static const UiIconData UI_ICON[{len(icons)}] = {{' + ' '.join('{%d,%d,%d},' % t for t in table) + '};')
    o.append('')
    open(OUT, 'w').write('\n'.join(o))
    # the icons' names, for everyone (the data above is for Ui.cpp alone)
    names = ['// ui_icons.h — made by tools/brand/make_ui_assets.py: do not edit.', '#pragma once', '',
             'namespace ui {', 'enum Icon : unsigned char { ' + ', '.join(f'IC_{n}' for n, *_ in icons) + ', IC_COUNT };',
             '}  // namespace ui', '']
    open(os.path.join(os.path.dirname(OUT), 'ui_icons.h'), 'w').write('\n'.join(names))
    print(f'{os.path.relpath(OUT)}: {len(data) + len(fold) + 4 * len(icons)} bytes of flash; {len(icons)} icons')
    if len(sys.argv) > 1:
        sheet(icons, sys.argv[1])


def sheet(icons, path):
    im = Image.new('RGB', (240, 86), (16, 22, 44))
    x, y = 4, 4
    for n, w, h, rows in icons:
        if x + w > 236:
            x, y = 4, y + 26
        for yy in range(h):
            for xx in range(w):
                a = rows[yy][xx]
                if a:
                    b = im.getpixel((x + xx, y + yy))
                    im.putpixel((x + xx, y + yy), tuple((b[i] * (15 - a) + 255 * a) // 15 for i in range(3)))
        x += w + 4
    im.resize((960, 344), Image.NEAREST).save(path)


if __name__ == '__main__':
    main()
