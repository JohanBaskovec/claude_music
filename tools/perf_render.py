#!/usr/bin/env python3
"""
perf_render.py — fait rejouer par le modèle une interprétation mesurée (perf_analyze.py) :
mêmes attaques, mêmes durées, mêmes nuances relatives, notes liées là où le creux d'énergie
réel est faible. Seuls le timbre et les transitions diffèrent : on compare ce que fait le modèle.

Usage : perf_render.py <perf.json> <notes.txt> <aligné_modèle.json> [seuil_liaison_dB=-5]
Le fichier notes.txt se joue avec tools/render_notes (option "a" pour articuler).
"""
import json, sys
import numpy as np

d = json.load(open(sys.argv[1]))
thr = float(sys.argv[4]) if len(sys.argv) > 4 else -5.0
notes = d['notes']
t0 = notes[0]['t_on2'] - 0.5
med = np.median([n['level'] for n in notes])
lines, out = [], []
for k, n in enumerate(notes):
    start = n['t_on2'] - t0
    dur = n['t_off2'] - n['t_on2']
    # vrai silence après la note (respiration, soupir) : la note s'arrête où elle s'arrêtait
    if k + 1 < len(notes) and 't_off' in n and notes[k + 1]['t_on'] - n['t_off'] > 0.08:
        dur = max(0.05, n['t_off'] - n['t_on2'])
    dyn = 0.6 * 10 ** (np.clip(n['level'] - med, -15, 10) / (20 * 1.35))
    slur = int(k > 0 and n.get('dip', -99) > thr)
    lines.append(f"{start:.4f} {dur:.4f} {n['midi']} {dyn:.3f} {slur}")
    out.append({'midi': n['midi'], 'dur': n.get('dur'), 'qpos': n.get('qpos'),
                't_on': start, 't_off': start + dur})
open(sys.argv[2], 'w').write('\n'.join(lines) + '\n')
json.dump({'notes': out}, open(sys.argv[3], 'w'))
print(f"{len(lines)} notes, {sum(int(l.split()[-1]) for l in lines)} liées", file=sys.stderr)
