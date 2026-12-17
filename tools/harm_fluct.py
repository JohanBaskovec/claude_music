#!/usr/bin/env python3
"""
harm_fluct.py — les harmoniques aiguës bougent-elles ensemble, ou chacune de son côté ?

Dans une vraie flûte, toutes les harmoniques ont une même cause (le jet d'air) : leurs
fluctuations sont liées. Des harmoniques aiguës qui scintillent chacune indépendamment
sonnent comme un MP3 très compressé (des aigus qui « grouillent »).

Pour chaque note de plus de 0.4 s, toutes les 10 ms, entre +120 ms et la fin moins 100 ms :
niveau de chaque harmonique Hk (dB), tant qu'elle dépasse le bruit entre les raies de 12 dB.
Après retrait de la tendance linéaire :
  - écart-type de Hk-H1 (la couleur bouge-t-elle à cet endroit du spectre ?) ;
  - corrélation des fluctuations de Hk et Hk+1 (bougent-elles ensemble ?).
Médianes sur les notes, par harmonique.

Usage : harm_fluct.py <notes.json> <audio.wav> [diapason_cents]
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from align import read_wav

K = 12
HOP = 0.01


def main():
    d = json.load(open(sys.argv[1])); notes = d['notes']
    tune = float(sys.argv[3]) if len(sys.argv) > 3 else d.get('tune_cents', 0.0)
    x, sr = read_wav(sys.argv[2])
    if x.ndim > 1:
        x = x.mean(1)
    win, nfft = 2048, 8192
    w = np.hanning(win)
    f = np.fft.rfftfreq(nfft, 1 / sr)
    SD = [[] for _ in range(K)]
    CO = [[] for _ in range(K)]
    for n in notes:
        if n['t_off'] - n['t_on'] < 0.4:
            continue
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        ts = np.arange(n['t_on'] + 0.12, n['t_off'] - 0.1, HOP)
        if len(ts) < 20:
            continue
        c = (ts * sr).astype(int)
        if c[0] - win // 2 < 0 or c[-1] + win // 2 > len(x):
            continue
        S = np.abs(np.fft.rfft(x[c[:, None] + np.arange(-win // 2, win // 2)] * w, nfft, axis=1)) ** 2
        dist = np.abs(f / f0 - np.round(f / f0)) * f0
        A = np.full((len(ts), K), np.nan); ok = np.zeros(K, bool)
        for k in range(1, K + 1):
            if k * f0 > 15000:
                break
            m = np.abs(f - k * f0) < 0.15 * f0
            A[:, k - 1] = 10 * np.log10(S[:, m].max(1) + 1e-15)
            nb = (np.abs(f - k * f0) < 1.0 * f0) & (dist > 0.3 * f0)
            noise = 10 * np.log10(np.median(S[:, nb], 1) * len(m.nonzero()[0]) + 1e-15)
            ok[k - 1] = np.median(A[:, k - 1] - noise) > 12
        tt = ts - ts.mean()
        D = A - np.outer(tt, [np.polyfit(tt, A[:, j], 1)[0] if ok[j] else 0 for j in range(K)])
        D = D - D.mean(0)
        for j in range(1, K):
            if ok[j] and ok[0]:
                SD[j].append(np.std(D[:, j] - D[:, 0]))
            if j + 1 < K and ok[j] and ok[j + 1]:
                CO[j].append(np.corrcoef(D[:, j], D[:, j + 1])[0, 1])
    lab = os.path.basename(sys.argv[2])
    print('%-22s harmonique        ' % lab + ' '.join('%5d' % (k + 1) for k in range(1, K)))
    print('   écart-type Hk-H1 (dB)       ' + ' '.join('%5.1f' % np.median(v) if len(v) >= 5 else '    -' for v in SD[1:]))
    print('   corrélation Hk / Hk+1       ' + ' '.join('%5.2f' % np.median(v) if len(v) >= 5 else '    -' for v in CO[1:]))
    print('   (notes)                     ' + ' '.join('%5d' % len(v) for v in SD[1:]))


if __name__ == '__main__':
    main()
