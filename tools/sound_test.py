"""sound_test.py HOST - the synth against what PICO-8 does: every pitch within
2 cents, a custom instrument transposed right, loops / sfx(-2) / an 8-note SFX's
length, and music patterns changing on time and looping back (tools/sound/*.p8)."""
import json, os, subprocess, sys, tempfile, wave

import numpy as np

HOST = sys.argv[1]
HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sound')
fails = []


def run(cart, frames):
    w = tempfile.mktemp(suffix='.wav')
    p = subprocess.run([HOST, os.path.join(HERE, cart), '--frames', str(frames), '--wav', w], capture_output=True, text=True)
    out = [l for l in p.stdout.splitlines() if not l.startswith('{')]
    wv = wave.open(w)
    a = np.frombuffer(wv.readframes(wv.getnframes()), dtype=np.int16).astype(float)
    sr = wv.getframerate()
    os.remove(w)
    return out, a, sr


def pitch(seg, sr):
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 18))
    return np.argmax(spec) * sr / (1 << 18)


_, a, sr = run('pitch.p8', 300)
note = 32 * 183 * sr // 22050
for i, k in enumerate([0, 12, 24, 33, 45, 57, 60, 63]):
    seg = a[i * note + note // 4:(i + 1) * note - note // 4]
    cents = 1200 * np.log2(pitch(seg, sr) / (440 * 2 ** ((k - 33) / 12)))
    if abs(cents) > 2:
        fails.append('pitch %d is %+.0f cents' % (k, cents))

_, a, sr = run('instrument.p8', 60)
f = pitch(a[2000:16000], sr)
if abs(1200 * np.log2(f / 523.25)) > 3:
    fails.append('custom instrument at %.1f Hz, not 523.3' % f)

out, _, _ = run('behave.p8', 620)
text = '\n'.join(out)
if 'loop notes 0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,4,4,5,5,6,6,7,7,4' not in text:
    fails.append('loop: ' + text[:120])
if ',29,29,30,30,31,31,-1,' not in text:
    fails.append('sfx(-2) did not let the loop run out')
if 'ended after 32 frames (want 32)' not in text:
    fails.append('an 8-note SFX lasted the wrong time')
if 'patterns 0@1,1@64,0@128,1@192' not in text:
    fails.append('music: ' + text[-160:])

print('\n'.join('  FAILED: ' + f for f in fails) if fails else '  ok: pitch, instrument, loops, lengths, patterns')
sys.exit(1 if fails else 0)
