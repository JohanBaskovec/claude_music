#!/usr/bin/env python3
"""
json2score.py — écrit une partition JSON (ly2notes.py) dans la notation texte du lecteur de flûte.
Les liaisons peuvent être reprises d'une interprétation mesurée (perf_analyze.py) : une note est
liée à la précédente quand le creux d'énergie réel entre les deux est faible.

Usage : json2score.py <score.json> <sortie.txt> [perf.json [seuil_dB=-5]]
Ordre joué : partie A, reprise de A (2de fin), partie B (comme dans tools/align.py, "reprise A").
"""
import json, sys

score = json.load(open(sys.argv[1]))
slurred = None
if len(sys.argv) > 3:
    thr = float(sys.argv[4]) if len(sys.argv) > 4 else -5.0
    perf = json.load(open(sys.argv[3]))['notes']
    slurred = [k > 0 and n.get('dip', -99) > thr for k, n in enumerate(perf)]

pos, q = [], 0.0
for n in score:
    pos.append(q)
    q += n['dur']
def take(lo, hi):
    return [dict(n, qpos=p) for n, p in zip(score, pos) if lo <= p < hi]
notes = take(0, 76) + take(76, 152) + take(152, 1e9)

NAMES = ['c', 'c#', 'd', 'eb', 'e', 'f', 'f#', 'g', 'g#', 'a', 'bb', 'b']
DUR = {4.0: ':1', 3.0: ':2.', 2.0: ':2', 1.5: ':4.', 1.0: ':4', 0.75: ':8.', 0.5: ':8',
       0.375: ':16.', 0.25: ':16', 0.125: ':32'}

out, played, acc, cur = [], 0, 0.0, None
for n in notes:
    pre, name, suf = '', 'r', ''
    if n['midi'] is not None:
        m = n['midi']
        name = NAMES[m % 12] + str(m // 12 - 1)
        if slurred is not None and played < len(slurred):
            here = slurred[played]
            nxt = played + 1 < len(slurred) and slurred[played + 1]
            if nxt and not here:
                pre = '('
            if here and not nxt:
                suf += ')'
        played += 1
        if n.get('fermata'):
            suf += '^'
    d = DUR[n['dur']]
    out.append(pre + name + (d if d != cur else '') + suf)
    cur = d
    acc += n['dur']
    if abs(acc - round(acc / 4) * 4) < 1e-6:
        out.append('|\n')
open(sys.argv[2], 'w').write(' '.join(out).replace('\n ', '\n') + '\n')
print(f'{played} notes', file=sys.stderr)
