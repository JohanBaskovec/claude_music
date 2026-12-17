#!/usr/bin/env python3
"""
breath_motion.py — le souffle bouge-t-il avec les notes ?

Un bruit immobile est entendu comme une source à part (un « bruit blanc » de fond) ; un bruit
qui monte et descend avec les notes se fond dans le jeu. Au-dessus de 5 kHz, il n'y a presque
plus que du souffle (pas d'harmoniques ni de réverbération de note) : c'est là qu'on le lit sans
ambiguïté. Autour de chaque attaque, trajectoire médiane (dB) du souffle aigu (5–10 kHz), de la
zone de présence (2–4,5 kHz) et de la note (300–2500 Hz), recalée sur la montée la plus raide
de la note, rapportée au corps de la note précédente (-150..-90 ms). Notes détachées et liées
(« slur » lu dans le json).

Usage : breath_motion.py <notes.json> <audio.wav>
"""
import json, sys
import numpy as np
sys.path.insert(0, '/home/user/claude_music/tools')
from align import read_wav
notes = json.load(open(sys.argv[1]))['notes']
x, sr = read_wav(sys.argv[2]); x = x.mean(1) if x.ndim > 1 else x
x = x.astype(np.float64)
X = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1/sr)
H = 110  # 2.5 ms
def env(lo, hi):
    y = np.fft.irfft(X * ((f >= lo) & (f < hi)), len(x)); n = len(y)//H
    e = (y[:n*H]**2).reshape(n, H).mean(1)
    return 10*np.log10(np.convolve(e, np.ones(4)/4, 'same') + 1e-20)
bands = [('5-10k', 5000, 10000), ('2-4.5k', 2000, 4500), ('note', 300, 2500)]
E = {b[0]: env(b[1], b[2]) for b in bands}
t = (np.arange(len(E['note'])) + 0.5) * H / sr
offs = np.arange(-0.12, 0.2001, 0.02)
out = {'détachées': {b[0]: [] for b in bands}, 'liées': {b[0]: [] for b in bands}}
for k in range(1, len(notes) - 1):
    n, p = notes[k], notes[k-1]
    if n['t_off'] - n['t_on'] < 0.2 or p['t_off'] - p['t_on'] < 0.2: continue
    i0, i1 = np.searchsorted(t, n['t_on'] - 0.03), np.searchsorted(t, n['t_on'] + 0.05)
    d = np.diff(E['note'][i0:i1+1]); ta = t[i0 + np.argmax(d)]
    key = 'liées' if n.get('slur', 0) else 'détachées'
    for b in E:
        ref = np.median(E[b][(t > ta - 0.15) & (t < ta - 0.09)])
        out[key][b].append(np.interp(ta + offs, t, E[b]) - ref)
print('%-16s ms: ' % sys.argv[2].split('/')[-1][:16] + ' '.join('%4d' % round(o*1000) for o in offs))
for key in out:
    for b in E:
        a = np.array(out[key][b])
        if len(a) < 5: continue
        print('  %-9s %-6s %3d ' % (key, b, len(a)) + ' '.join('%4.1f' % v for v in np.median(a, 0)))
