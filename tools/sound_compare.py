#!/usr/bin/env python3
"""sound_compare.py — résume et compare des analyses sound_analyze.py (réel / modèle).
Usage : sound_compare.py nom:réel.json:modèle.json [...]"""
import json, sys
import numpy as np


def med(v):
    v = [x for x in v if x is not None and np.isfinite(x)]
    return f'{np.median(v):6.1f}' if v else '     —'


def summary(d):
    A = d['attacks']
    tg = [a for a in A if a['pre_h1'] < -12]          # attaques détachées (creux ou silence avant)
    R, V = d['releases'], d['vibrato']
    vv = [v for v in V if v['peak'] > 4]
    return {
        'n att.': f'{len(tg):6d}',
        'mont. H1 ms': med([a['rise'][0] for a in tg]),
        'mont. H2 ms': med([a['rise'][1] for a in tg]),
        'mont. H3 ms': med([a['rise'][2] for a in tg]),
        'H2-H1 début': med([a['h2_h1_early'] for a in tg]),
        'souffle att.': med([a['noise_burst'] for a in tg]),
        'souffle/H1': med([a['noise_sus_rel_h1'] for a in A]),
        'chute H1 ms': med([r['fall_ms'] for r in R]),
        'souffle fin': med([r['noise_end_db'] - r['h1_end_db'] for r in R]),
        '% vibrato': f'{100 * len(vv) / max(len(V), 1):6.0f}',
        'vib Hz': med([v['rate'] for v in vv]),
        'vib cents': med([v['cents_sd'] * 1.41 for v in vv]),
        'vib dB': med([v['db_sd'] * 1.41 for v in vv]),
        'corr h/a': med([v['corr'] for v in vv]),
        'n longues': f'{len(V):6d}',
        'salle 500': med([d['room']['decay_db_s'].get('350-700')]),
        'salle 1k': med([d['room']['decay_db_s'].get('700-1400')]),
        'salle 2k': med([d['room']['decay_db_s'].get('1400-2800')]),
        'salle 4k': med([d['room']['decay_db_s'].get('2800-5600')]),
        'corr L/R': med([d['room']['lr_corr_notes']]),
    }


rows = {}
for arg in sys.argv[1:]:
    name, r, m = arg.split(':')
    rows[name + ' réel'] = summary(json.load(open(r)))
    rows[name + ' modèle'] = summary(json.load(open(m)))
keys = list(next(iter(rows.values())).keys())
print(f'{"":18s}' + ''.join(f'{k[:12]:>13s}' for k in keys[:10]))
for n, r in rows.items():
    print(f'{n:18s}' + ''.join(f'{r[k]:>13s}' for k in keys[:10]))
print()
print(f'{"":18s}' + ''.join(f'{k[:12]:>13s}' for k in keys[10:]))
for n, r in rows.items():
    print(f'{n:18s}' + ''.join(f'{r[k]:>13s}' for k in keys[10:]))
