"""survey.py CARTS_DIR OUT.json — how BBS carts fare: does each run, how much
Lua memory does it need with its code in flash, how much work is a frame.

Every cart gets 900 frames (30 s) of generic play: buttons pressed now and
then, the directions held in turn. A cart that needs particular input to get
past its title is measured on whatever it reaches; numbers are a lower bound.
"""
import concurrent.futures as cf
import glob
import json
import os
import subprocess
import sys

HOST = os.environ.get('P8HOST') or os.path.join(os.path.dirname(__file__), '..', 'host', 'p8host')
KEYS = ('30-31:X,45-46:O,60-61:X,75-76:O,90-91:X,100-250:R,120-121:X,160-161:O,200-201:X,250-400:L,'
        '280-281:X,300-301:O,400-460:U,420-421:X,460-520:D,520-700:R,540-541:O,560-561:X,600-601:X,'
        '700-860:L,720-721:O,750-751:X,800-801:O')
# the whole pool, PICO-8's upper 32 KB of RAM included when the cart leaves it to Lua (p8host lends it)
CAPS_KB = [40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 128, 144, 160, 176, 192, 224, 256, 288, 320, 400, 512]
FRAMES = 900


def run(cart, cap_kb, extra=()):
    cmd = [HOST, cart, '--frames', str(FRAMES), '--gc', '100,1000', '--cap', str(cap_kb * 1024),
           '--keys', KEYS] + list(extra)
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=240)
    except subprocess.TimeoutExpired:
        return None, 'timeout'
    last = [l for l in p.stdout.splitlines() if l.startswith('{')]
    d = json.loads(last[-1]) if last else None
    err = ' '.join(l for l in p.stderr.splitlines() if l and not l.startswith('Loading'))[:200]
    return d, err


def ok(d):
    return d is not None and d.get('ok') and d.get('frames') == FRAMES


def measure(cart):
    r = {'cart': os.path.basename(cart)}
    d, err = run(cart, 4096, ['--flash', '1024'])
    r['runs'] = ok(d)
    r['error'] = '' if ok(d) else (err or 'stopped')
    if d:
        r['insns_per_frame'] = d['insns_per_frame']
        r['max_frame_insns'] = d['max_frame_insns']
        r['fps'] = d['fps']
        r['pc_ms_per_frame'] = round(1000 * d['pc_seconds'] / max(1, d['frames']), 3)
        r['flash_used'] = d.get('flash_used', 0)
        r['upper'] = bool(d.get('upper'))   # it uses RAM 0x8000-0xffff: no lending, it needs 32 KB more room
    if not r['runs']:
        return r
    # smallest pool it survives, code in flash: from a guess (an earlier survey), a step
    # at a time down or up; else a binary search over CAPS_KB
    fits = lambda i: ok(run(cart, CAPS_KB[i], ['--flash', '1024'])[0])
    g = GUESS.get(r['cart'])
    if g is not None:
        i = min(range(len(CAPS_KB)), key=lambda k: abs(CAPS_KB[k] - g))
        if fits(i):
            while i > 0 and fits(i - 1):
                i -= 1
        else:
            while i < len(CAPS_KB) - 1 and not fits(i + 1):
                i += 1
            i += 1
        r['min_kb_flash'] = CAPS_KB[i] if i < len(CAPS_KB) else None
        return r
    lo, hi = 0, len(CAPS_KB) - 1
    if not fits(hi):
        r['min_kb_flash'] = None
        return r
    while lo < hi:
        mid = (lo + hi) // 2
        if fits(mid):
            hi = mid
        else:
            lo = mid + 1
    r['min_kb_flash'] = CAPS_KB[lo]
    return r


GUESS = {}   # cart -> expected KB (survey.py CARTS OUT [GUESS_KB.json]: {cart: kb})


def main():
    if len(sys.argv) > 3:
        GUESS.update(json.load(open(sys.argv[3])))
    carts = sorted(glob.glob(os.path.join(sys.argv[1], '*.p8*')))
    out = []
    with cf.ThreadPoolExecutor(max_workers=int(os.environ.get('WORKERS', '8'))) as ex:
        for i, r in enumerate(ex.map(measure, carts)):
            out.append(r)
            print(f"{i + 1:3}/{len(carts)} {r['cart'][:40]:40} runs={r['runs']} min={r.get('min_kb_flash')} "
                  f"insns={r.get('insns_per_frame')} {r['error'][:60]}", flush=True)
    json.dump(out, open(sys.argv[2], 'w'), indent=1)


if __name__ == '__main__':
    main()
