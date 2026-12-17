#!/usr/bin/env python3
"""
traverso_table.py — construit src/traverso_table.h à partir de l'analyse d'un enregistrement
de traverso (perf_analyze.py) et de la table de l'Iowa (flûte moderne, src/flute_table.h).

 - Spectre "mf" : médiane, note par note (±1 demi-ton), des harmoniques H2..H8 mesurées dans
   l'enregistrement. Au-delà de H8 (sous le bruit de fond) : -4 dB par harmonique.
 - Variation avec la nuance : celle de l'Iowa, réduite à 20 %. Dans l'enregistrement, une note
   jouée plus fort n'est pas plus brillante (pente mesurée légèrement négative) ; on garde juste
   de quoi colorer les attaques, qui commencent "pp".
 - Justesse propre à chaque note (doigtés de fourche) : médiane en cents, centrée, ×0.8.

Usage : traverso_table.py <perf_réel.json> <src/flute_table.h> <sortie.h>
"""
import json, re, sys
import numpy as np

LO, HI, NH = 59, 96, 12
R = json.load(open(sys.argv[1]))['notes']
src = open(sys.argv[2]).read()
vals = [float(v) for v in re.findall(r'(-?\d+\.\d)f', src.split('= {', 1)[1])]
iowa = np.array(vals).reshape(3, HI - LO + 1, NH)

H = [n for n in R if 'harm' in n and None not in n['harm']]
hm = np.array([n['harm'] for n in H])
hmid = np.array([n['midi'] for n in H])
cents = np.array([n['cents'] for n in R if n.get('cents') is not None])
cmid = np.array([n['midi'] for n in R if n.get('cents') is not None])
center = np.median(cents)

table = np.zeros((3, HI - LO + 1, NH))
tune = np.zeros(HI - LO + 1)
lo_m, hi_m = hmid.min(), hmid.max()
raw = np.zeros((HI - LO + 1, 8))
for i, m in enumerate(range(LO, HI + 1)):
    mm = min(max(m, lo_m), hi_m)
    for width in (1, 2, 3, 5):
        sel = np.abs(hmid - mm) <= width
        if sel.sum() >= 8:
            break
    raw[i] = np.median(hm[sel], axis=0)
# lissage d'une note à l'autre (1/4, 1/2, 1/4) : pas de saut de timbre entre deux notes voisines
sm = raw.copy()
sm[1:-1] = 0.25 * raw[:-2] + 0.5 * raw[1:-1] + 0.25 * raw[2:]
for i, m in enumerate(range(LO, HI + 1)):
    mf = np.zeros(NH)
    mf[:8] = sm[i]
    mf[0] = 0.0
    for k in range(8, NH):
        mf[k] = mf[7] - 4.0 * (k - 7)
    for d in range(3):
        table[d, i] = np.maximum(mf + 0.2 * (iowa[d, i] - iowa[1, i]), -75.0)
        table[d, i, 0] = 0.0
    # justesse : la note elle-même si assez d'occurrences, sinon sa classe de hauteur
    v = cents[cmid == m]
    if len(v) < 6:
        v = cents[cmid % 12 == m % 12]
    tune[i] = 0.8 * (np.median(v) - center) if len(v) else 0.0

with open(sys.argv[3], 'w') as f:
    f.write('/* Généré par tools/traverso_table.py : traverso mesuré sur l\'enregistrement de la Partita\n'
            ' * BWV 1013 par Alex Murray (Wikimedia Commons, CC BY-SA), dynamique d\'après l\'Iowa.\n'
            ' * Ne pas éditer à la main.\n'
            ' * traverso_harm_db[nuance pp/mf/ff][note - FT_MIDI_LO][harmonique - 1] en dB / fondamentale,\n'
            ' * traverso_cents[note - FT_MIDI_LO] : justesse propre de chaque note (cents). */\n')
    f.write(f'static const float traverso_harm_db[3][{HI - LO + 1}][{NH}] = {{\n')
    for d in range(3):
        f.write('  {\n')
        for i in range(HI - LO + 1):
            f.write('    {' + ', '.join(f'{v:.1f}f' for v in table[d, i]) + f'}}, /* {LO + i} */\n')
        f.write('  },\n')
    f.write('};\n')
    f.write(f'static const float traverso_cents[{HI - LO + 1}] = {{\n    '
            + ', '.join(f'{v:.1f}f' for v in tune) + '\n};\n')
print('table écrite :', sys.argv[3], file=sys.stderr)
print('justesse :', ' '.join(f'{LO + i}:{v:+.0f}' for i, v in enumerate(tune)), file=sys.stderr)
