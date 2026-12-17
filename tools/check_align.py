#!/usr/bin/env python3
"""check_align.py — vérifie un alignement : tempo par tranche et hauteur au centre de chaque note."""
import json, sys
import numpy as np
sys.path.insert(0, __import__('os').path.dirname(__file__))
from align import read_wav, TUNE

d = json.load(open(sys.argv[1]))
x, sr = read_wav(sys.argv[2])
notes = d['notes']

def salience(seg, midi):
    N = 1 << 14
    S = np.abs(np.fft.rfft(np.pad(seg * np.hanning(len(seg)), (0, max(0, N - len(seg))))[:N]))
    f = np.fft.rfftfreq(N, 1 / sr)
    tot = 0
    for k in range(1, 6):
        fk = 440 * 2 ** ((midi + TUNE / 100 - 69) / 12) * k
        m = (f > fk * 2 ** (-0.4 / 12)) & (f < fk * 2 ** (0.4 / 12))
        if m.any():
            tot += S[m].max() / k
    return tot

ok = 0
cands = (-12, -2, -1, 0, 1, 2, 12)
bad = []
for i, n in enumerate(notes):
    a, b = n['t_on'], n['t_off']
    L = b - a
    seg = x[int((a + 0.3 * L) * sr):int((a + 0.8 * L) * sr)]
    if len(seg) < 512:
        continue
    sal = [salience(seg, n['midi'] + c) for c in cands]
    best = cands[int(np.argmax(sal))]
    # une octave au-dessus détectée = souvent la 2e harmonique dominante (grave) : acceptée
    if best == 0 or (best == 12 and n['midi'] < 67):
        ok += 1
    else:
        bad.append(i)
print(f"hauteur conforme : {100 * ok / len(notes):.1f} % des {len(notes)} notes")
q = np.cumsum([0] + [n['dur'] for n in notes])
tempos = []
for k in range(0, len(notes) - 64, 64):
    dt = notes[k + 64]['t_on'] - notes[k]['t_on']
    tempos.append((q[k + 64] - q[k]) / dt * 60)
print('tempo (noires/min) par tranche de 4 mesures :', ' '.join(f'{t:.0f}' for t in tempos))
runs = np.split(bad, np.where(np.diff(bad) > 3)[0] + 1) if bad else []
print('zones suspectes (notes consécutives fausses) :', [(int(r[0]), int(r[-1])) for r in runs if len(r) >= 4][:15])
