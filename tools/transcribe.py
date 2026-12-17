#!/usr/bin/env python3
"""
transcribe.py — transcrit un enregistrement de flûte seule (monophonique) en notes, sans partition.

Hauteur par somme harmonique sur une grille de 10 cents, diapason estimé sur tout le morceau,
puis notes = suites de trames de même demi-ton ; une note répétée est coupée au creux
d'énergie. Sortie compatible avec perf_analyze.py : {"tune_cents", "notes": [{midi, t_on, t_off}]}.

Usage : transcribe.py <audio.wav> <sortie.json>
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

WIN, NFFT, HOP = 2048, 8192, 220
M_LO, M_HI = 57.0, 100.0


def analyse(x, sr):
    w = np.hanning(WIN)
    n = (len(x) - WIN) // HOP
    grid = np.arange(M_LO, M_HI, 0.1)
    f0s = 440 * 2 ** ((grid - 69) / 12)
    hw = 0.8 ** np.arange(8)
    idx = [np.round(np.outer(f0s, np.arange(1, 9)) * NFFT / sr).astype(int)]
    idx = np.minimum(idx[0], NFFT // 2 - 2)
    pitch = np.full(n, np.nan)
    sal = np.zeros(n)
    rms = np.zeros(n)
    for i in range(n):
        seg = x[i * HOP:i * HOP + WIN]
        rms[i] = np.sqrt(np.mean(seg ** 2))
        S = np.abs(np.fft.rfft(seg * w, NFFT))
        Sm = np.maximum(np.maximum(S[:-2], S[1:-1]), S[2:])        # max sur ±1 bin
        Sm = np.concatenate([[S[0]], Sm, [S[-1]]])
        A = Sm[idx]                                                 # (grille, 8)
        # une harmonique ne compte que si la fondamentale candidate est présente (pas d'octave basse)
        s = (A * hw).sum(1) * np.minimum(1.0, A[:, 0] / (0.1 * A.max(1) + 1e-12))
        k = int(np.argmax(s))
        pitch[i] = grid[k]
        sal[i] = s[k] / (np.sqrt(np.sum(S ** 2)) + 1e-12)
    return pitch, sal, 20 * np.log10(rms + 1e-9)


def main():
    x, sr = read_wav(sys.argv[1])
    pitch, sal, db = analyse(x, sr)
    loud = db > np.percentile(db, 95) - 35
    voiced = loud & (sal > np.percentile(sal[loud], 20))
    # diapason : moyenne circulaire des écarts au demi-ton (en cents) des trames voisées
    c = (pitch[voiced] - 69) * 100
    tune = float(np.angle(np.mean(np.exp(2j * np.pi * c / 100))) * 100 / (2 * np.pi))
    q = np.where(voiced, np.round(pitch - tune / 100), -1).astype(int)
    # lissage médian (5 trames = 25 ms) pour ôter les trames isolées des transitions
    qs = q.copy()
    for i in range(2, len(q) - 2):
        v = q[i - 2:i + 3]
        vals, cnt = np.unique(v, return_counts=True)
        qs[i] = vals[np.argmax(cnt)]
    notes = []
    i = 0
    dt = HOP / sr
    while i < len(qs):
        j = i
        while j < len(qs) and qs[j] == qs[i]:
            j += 1
        if qs[i] >= 0 and (j - i) * dt >= 0.04:
            # note répétée : couper aux creux d'énergie marqués (> 6 dB sous les deux voisins)
            cuts = [i]
            e = db[i:j]
            for k in range(6, len(e) - 6):
                if e[k] == e[k - 6:k + 7].min() and e[k - 6:k].max() - e[k] > 6 and e[k + 1:k + 7].max() - e[k] > 6:
                    cuts.append(i + k)
            cuts.append(j)
            for a, b in zip(cuts[:-1], cuts[1:]):
                if (b - a) * dt >= 0.04:
                    notes.append({'midi': int(qs[i]), 't_on': (a * HOP + WIN / 2) / sr,
                                  't_off': (b * HOP + WIN / 2) / sr})
        i = j
    json.dump({'tune_cents': tune, 'notes': notes}, open(sys.argv[2], 'w'))
    print(f'{len(notes)} notes, diapason {tune:+.0f} cents, '
          f'{100 * voiced.mean():.0f} % de trames voisées', file=sys.stderr)


if __name__ == '__main__':
    main()
