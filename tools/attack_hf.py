#!/usr/bin/env python3
"""
attack_hf.py — l'aigu des attaques : énergie par bande (2–4, 4–6, 6–9, 9–14 kHz) juste après
chaque attaque détachée, comparée à la note tenue, et part "tonale" de ce bruit (concentrée sur
les harmoniques de la note, comme un souffle filtré par le tube) ou non (bruit blanc, "cymbale").

Usage : attack_hf.py <notes.json> <audio.wav> [diapason_cents]   (notes : t_on, t_off, midi)
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

BANDS = [(2000, 4000), (4000, 6000), (6000, 9000), (9000, 14000)]


def main():
    d = json.load(open(sys.argv[1]))
    notes = d['notes']
    tune = float(sys.argv[3]) if len(sys.argv) > 3 else d.get('tune_cents', 0.0)
    x, sr = read_wav(sys.argv[2])
    N = 1024
    w = np.hanning(N)
    f = np.fft.rfftfreq(N, 1 / sr)
    nf = 4096
    ff = np.fft.rfftfreq(nf, 1 / sr)

    def bands(t):
        c = int(t * sr)
        S = np.abs(np.fft.rfft(x[c - N // 2:c + N // 2] * w)) ** 2
        return np.array([10 * np.log10(S[(f >= a) & (f < b)].sum() + 1e-14) for a, b in BANDS]), S.sum()

    exc, lvl, tonal_a, tonal_s = [], [], [], []
    for k, n in enumerate(notes):
        L = n['t_off'] - n['t_on']
        if L < 0.15 or k == 0:
            continue
        # attaque détachée : creux d'au moins 10 dB juste avant
        e_pre = 10 * np.log10(np.sum(x[int((n['t_on'] - 0.03) * sr):int((n['t_on'] - 0.01) * sr)] ** 2) + 1e-12)
        e_mid = 10 * np.log10(np.sum(x[int((n['t_on'] + 0.08) * sr):int((n['t_on'] + 0.10) * sr)] ** 2) + 1e-12)
        if e_mid - e_pre < 10:
            continue
        sus, tot = bands(n['t_on'] + min(0.12, 0.6 * L))
        att = np.max([bands(n['t_on'] + dt)[0] for dt in np.arange(-0.01, 0.04, 0.005)], axis=0)
        exc.append(att - sus)
        lvl.append(sus - 10 * np.log10(tot + 1e-14))
        # tonalité du bruit 3–8 kHz à l'attaque : énergie près des harmoniques / entre elles
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        def tonal(t):
            c = int(t * sr)
            S = np.abs(np.fft.rfft(x[c - N // 2:c + N // 2] * w, nf)) ** 2
            m = (ff > 3000) & (ff < 8000)
            ph = (ff / f0) % 1.0
            near = m & ((ph < 0.12) | (ph > 0.88))
            far = m & (ph > 0.35) & (ph < 0.65)
            return 10 * np.log10(S[near].mean() / (S[far].mean() + 1e-20) + 1e-12)
        tonal_a.append(tonal(n['t_on'] + 0.01))
        tonal_s.append(tonal(n['t_on'] + min(0.12, 0.6 * L)))
    exc, lvl = np.array(exc), np.array(lvl)
    name = os.path.basename(sys.argv[2])
    print(f'{name:26s} n={len(exc):3d}  excès attaque/tenu (dB) ' +
          ' '.join(f'{a // 1000}-{b // 1000}k:{v:+5.1f}' for (a, b), v in zip(BANDS, np.median(exc, 0))) +
          '  | niveau tenu rel. ' + ' '.join(f'{v:5.1f}' for v in np.median(lvl, 0)) +
          f'  | tonalité 3-8k attaque {np.median(tonal_a):+5.1f} tenu {np.median(tonal_s):+5.1f}')


if __name__ == '__main__':
    main()
