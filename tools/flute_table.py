#!/usr/bin/env python3
"""
flute_table.py — construit src/flute_table.h (spectre harmonique mesuré) à partir
du JSON produit par flute_analyze.py sur les enregistrements de l'université de l'Iowa.

Pour chaque nuance (pp, mf, ff) et chaque note MIDI de 59 à 96 : niveau des 12 premières
harmoniques en dB relatif à la fondamentale, médiane des notes voisines (±2 demi-tons,
notes sans vibrato), plancher à -70 dB.

Usage : flute_table.py <real.json> <sortie.h>
"""
import json, sys
import numpy as np

LO, HI, NH = 59, 96, 12
r = [x for x in json.load(open(sys.argv[1])) if x['vib'] == 'nonvib']
table = np.zeros((3, HI - LO + 1, NH))
for d, dyn in enumerate(('pp', 'mf', 'ff')):
    notes = [x for x in r if x['dyn'] == dyn]
    for i, m in enumerate(range(LO, HI + 1)):
        for width in (2, 3, 5, 8):
            sel = [x['harm_db'][:NH] for x in notes if abs(x['midi'] - m) <= width]
            if len(sel) >= 3:
                break
        h = np.median(np.array(sel), axis=0)
        h[0] = 0.0
        table[d, i] = np.maximum(h, -70.0)

with open(sys.argv[2], 'w') as f:
    f.write('/* Généré par tools/flute_table.py à partir des notes de flûte de l\'University of Iowa\n'
            ' * Electronic Music Studios (Musical Instrument Samples). Ne pas éditer à la main.\n'
            ' * flute_harm_db[nuance pp/mf/ff][note - FT_MIDI_LO][harmonique - 1] en dB / fondamentale. */\n')
    f.write(f'#define FT_MIDI_LO {LO}\n#define FT_MIDI_HI {HI}\n#define FT_NH {NH}\n')
    f.write(f'static const float flute_harm_db[3][{HI - LO + 1}][{NH}] = {{\n')
    for d in range(3):
        f.write('  {\n')
        for i in range(HI - LO + 1):
            f.write('    {' + ', '.join(f'{v:.1f}f' for v in table[d, i]) + f'}}, /* {LO + i} */\n')
        f.write('  },\n')
    f.write('};\n')
print('table écrite :', sys.argv[2], file=sys.stderr)
