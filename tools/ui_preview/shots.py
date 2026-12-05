"""shots.py OUT.png [frames...] — the preview's pictures side by side, at 3x.
A frame is a number, a range "10-20" (every one), or "10-200/8" (every 8th).
With no frames: the last frame of each scene (scenes.txt)."""
import os, sys
from PIL import Image
D = '/tmp/uiprev'
def frames(args):
    out = []
    for a in args:
        step = 1
        if '/' in a: a, s = a.split('/'); step = int(s)
        if '-' in a:
            lo, hi = a.split('-'); out += list(range(int(lo), int(hi) + 1, step))
        else: out.append(int(a))
    return out
fs = frames(sys.argv[2:])
if not fs:
    fs = [int(l.split()[2]) for l in open(os.path.join(D, 'scenes.txt'))]
cols = int(os.environ.get('COLS', '3'))
zoom = int(os.environ.get('ZOOM', '3'))
rows = (len(fs) + cols - 1) // cols
sheet = Image.new('RGB', (cols * 244, rows * 139), (60, 60, 60))
for i, f in enumerate(fs):
    sheet.paste(Image.open('%s/s%03d.ppm' % (D, f)), ((i % cols) * 244 + 2, (i // cols) * 139 + 2))
sheet.resize((sheet.width * zoom, sheet.height * zoom), Image.NEAREST).save(sys.argv[1])
