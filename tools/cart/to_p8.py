"""to_p8.py CART.p8.png OUT.p8 [CODE.lua] — a .png cart as a .p8 text cart (for
debugging: change its code and run it on the PC build). Needs host/p8host."""
import os, subprocess, sys, tempfile

HOST = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'host', 'p8host')


def main():
    src, out = sys.argv[1], sys.argv[2]
    code = open(sys.argv[3], encoding='latin-1').read() if len(sys.argv) > 3 else \
        subprocess.run([HOST, '--code', src], capture_output=True, check=True).stdout.decode('latin-1')
    with tempfile.NamedTemporaryFile(suffix='.rom') as f:
        subprocess.run([HOST, '--rom', src, f.name], check=True)
        rom = open(f.name, 'rb').read()
    lines = ['pico-8 cartridge // http://www.pico-8.com', 'version 41', '__lua__', code.rstrip('\n')]
    lines.append('__gfx__')       # 128 rows of 128 pixels, low nibble first
    for y in range(128):
        row = rom[y * 64:(y + 1) * 64]
        lines.append(''.join('%x%x' % (b & 15, b >> 4) for b in row))
    lines.append('__gff__')
    lines += [rom[0x3000 + i * 128:0x3000 + (i + 1) * 128].hex() for i in range(2)]
    lines.append('__map__')       # the upper half of the map shares the sprite memory
    lines += [rom[0x2000 + y * 128:0x2000 + (y + 1) * 128].hex() for y in range(32)]
    lines.append('__sfx__')       # 64 sfx: editor mode, speed, loop start, loop end, then 32 notes
    for i in range(64):
        b = rom[0x3200 + i * 68:0x3200 + (i + 1) * 68]
        notes = ''
        for n in range(32):
            v = b[n * 2] | (b[n * 2 + 1] << 8)
            pitch, wave, vol, eff, custom = v & 63, (v >> 6) & 7, (v >> 9) & 7, (v >> 12) & 7, v >> 15
            notes += '%02x%x%x%x' % (pitch, wave + (8 if custom else 0), vol, eff)
        lines.append('%02x%02x%02x%02x' % (b[64], b[65], b[66], b[67]) + notes)
    lines.append('__music__')     # flags, then four channels
    for i in range(64):
        b = rom[0x3100 + i * 4:0x3100 + (i + 1) * 4]
        flags = (b[0] >> 7) | ((b[1] >> 7) << 1) | ((b[2] >> 7) << 2) | ((b[3] >> 7) << 3)
        lines.append('%02x %s' % (flags, ''.join('%02x' % (c & 127) for c in b)))
    open(out, 'w', encoding='latin-1').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    main()
