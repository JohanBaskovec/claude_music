#!/usr/bin/env python3
"""Résume un JSON de flute_analyze.py par registre et nuance (et compare deux JSON)."""
import json, sys
import numpy as np

REG = [('grave 59-71', 59, 71), ('médium 72-83', 72, 83), ('aigu 84-96', 84, 96)]


def summarize(r):
    out = {}
    for dyn in ('pp', 'mf', 'ff'):
        for name, lo, hi in REG:
            sel = [x for x in r if x['vib'] == 'nonvib' and x['dyn'] == dyn and lo <= x['midi'] <= hi]
            if not sel:
                continue
            H = np.array([x['harm_db'] for x in sel])
            out[(dyn, name)] = {
                'n': len(sel),
                'harm': np.median(H, axis=0),
                'noise': np.median([x['noise_db'] for x in sel], axis=0),
                'rise': np.median([x['rise_s'] for x in sel if x['rise_s']]),
                'hrise': [np.median([x['harm_rise_s'][k] for x in sel if x['harm_rise_s'][k]]) for k in range(3)],
                'onset': np.median([x['onset_noise_db'] for x in sel]),
                'shim': np.median([x['shimmer_db'] for x in sel], axis=0),
                'pstd': np.median([x['pitch_std_cents'] for x in sel]),
                'astd': np.median([x['amp_std_db'] for x in sel]),
            }
    vib = [x for x in r if x['vib'] == 'vib']
    v = None
    if vib:
        v = {k: np.median([x[k] for x in vib]) for k in ('vib_rate_hz', 'vib_rate_amp_hz', 'vib_depth_cents', 'vib_depth_db')}
    return out, v


def show(path, other=None):
    a, va = summarize(json.load(open(path)))
    b, vb = summarize(json.load(open(other))) if other else ({}, None)
    for key, s in a.items():
        t = b.get(key)
        print(f'\n== {key[0]} {key[1]} ({s["n"]} notes)')
        print('  harmoniques H2..H8 (dB / H1) : ' + ' '.join(f'{v:6.1f}' for v in s['harm'][1:8]))
        if t: print('                       modèle : ' + ' '.join(f'{v:6.1f}' for v in t['harm'][1:8]))
        print('  souffle 0.5-2k / 2-5k / 5-10k : ' + ' '.join(f'{v:6.1f}' for v in s['noise']))
        if t: print('                       modèle : ' + ' '.join(f'{v:6.1f}' for v in t['noise']))
        line = f'  attaque {s["rise"]*1000:5.0f} ms (H1 {s["hrise"][0]*1000:4.0f} H2 {s["hrise"][1]*1000:4.0f} H3 {s["hrise"][2]*1000:4.0f}), souffle attaque {s["onset"]:+5.1f} dB, fluct. H1-4 ' + ' '.join(f'{v:.2f}' for v in s['shim']) + f' dB, hauteur ±{s["pstd"]:.1f} c, ampl ±{s["astd"]:.2f} dB'
        print(line)
        if t:
            print(f'  modèle  {t["rise"]*1000:5.0f} ms (H1 {t["hrise"][0]*1000:4.0f} H2 {t["hrise"][1]*1000:4.0f} H3 {t["hrise"][2]*1000:4.0f}), souffle attaque {t["onset"]:+5.1f} dB, fluct. H1-4 ' + ' '.join(f'{v:.2f}' for v in t['shim']) + f' dB, hauteur ±{t["pstd"]:.1f} c, ampl ±{t["astd"]:.2f} dB')
    if va:
        print('\nvibrato (mf) : ' + ', '.join(f'{k} {v:.2f}' for k, v in va.items()))
    if vb:
        print('      modèle : ' + ', '.join(f'{k} {v:.2f}' for k, v in vb.items()))


if __name__ == '__main__':
    show(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
