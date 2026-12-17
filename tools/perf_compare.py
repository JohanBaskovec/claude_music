#!/usr/bin/env python3
"""
perf_compare.py — compare deux analyses perf_analyze.py (réel / modèle) note à note.
Usage : perf_compare.py <réel.json> <modèle.json> [seuil_liaison_dB=-5]
"""
import json, sys
import numpy as np

R = json.load(open(sys.argv[1]))['notes']
M = json.load(open(sys.argv[2]))['notes']
thr = float(sys.argv[3]) if len(sys.argv) > 3 else -5.0
assert len(R) == len(M)


def pct(v, p=(10, 25, 50, 75, 90)):
    v = np.array([x for x in v if x is not None and np.isfinite(x)])
    return ' '.join(f'{x:6.1f}' for x in np.percentile(v, p)) + f'   (n={len(v)})' if len(v) else '—'


def row(name, fr, fm):
    print(f'{name}\n   réel   : {pct(fr)}\n   modèle : {pct(fm)}')


print('centiles 10 25 50 75 90\n')
sl = [k for k in range(1, len(R)) if R[k]['dip'] > thr]
tg = [k for k in range(1, len(R)) if R[k]['dip'] <= thr]
row('creux (dB), notes détachées', [R[k]['dip'] for k in tg], [M[k]['dip'] for k in tg])
row('creux (dB), notes liées', [R[k]['dip'] for k in sl], [M[k]['dip'] for k in sl])
row('transition (ms), détachées', [R[k].get('trans_ms') for k in tg], [M[k].get('trans_ms') for k in tg])
row('transition (ms), liées', [R[k].get('trans_ms') for k in sl], [M[k].get('trans_ms') for k in sl])
lr = np.array([n['level'] for n in R]); lm = np.array([n['level'] for n in M])
row('niveau rel. (dB)', lr - np.median(lr), lm - np.median(lm))
mid = np.array([n['midi'] for n in R])
print(f"pente niveau / hauteur (dB par octave) : réel {12 * np.polyfit(mid, lr, 1)[0]:.1f}  "
      f"modèle {12 * np.polyfit(mid, lm, 1)[0]:.1f}")
row('justesse (cents)', [n.get('cents') for n in R], [n.get('cents') for n in M])
row('instabilité de hauteur (cents, trame à trame)', [n.get('cents_sd') for n in R], [n.get('cents_sd') for n in M])

print('\njustesse moyenne par classe de hauteur (réel, cents) :')
names = 'do do# ré mib mi fa fa# sol sol# la sib si'.split()
for pc in range(12):
    v = [n['cents'] for n in R if n['midi'] % 12 == pc and n.get('cents') is not None]
    if len(v) > 4:
        print(f'  {names[pc]:4s} {np.median(v):+6.1f}  (n={len(v)})')

print('\nharmoniques (dB / H1), médiane par registre :   H2    H3    H4    H5    H6    H7    H8 | bruit')
for lo, hi in ((62, 69), (69, 76), (76, 83), (83, 96)):
    for lab, D in (('réel', R), ('modèle', M)):
        h = np.array([n['harm'] for n in D if 'harm' in n and lo <= n['midi'] < hi and None not in n['harm']])
        nz = [n['noise'] for n in D if 'noise' in n and lo <= n['midi'] < hi]
        if len(h):
            print(f'  midi {lo}-{hi - 1} {lab:7s}' + ''.join(f'{x:6.1f}' for x in np.median(h, 0)[1:])
                  + f' | {np.median(nz):6.1f}  (n={len(h)})')
