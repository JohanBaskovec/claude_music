#!/usr/bin/env python3
"""
fluct_analyze.py — ce qui bouge à l'intérieur d'une note tenue.

Pour chaque note de plus de 0.4 s, toutes les 5 ms : hauteur (cents, pic de H1 interpolé),
niveau de H1 (dB), timbre (H2-H1 et H3-H1, dB), entre +120 ms et la fin moins 100 ms.
Après retrait de la tendance linéaire, écart-type de chaque grandeur, réparti en trois
plages de vitesse : lente (< 3 Hz), vibrato (3–8 Hz), rapide (8–40 Hz). Médianes sur les notes.

Usage : fluct_analyze.py <notes.json> <audio.wav> [diapason_cents]
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

HOP = 0.005
RANGES = [(0.0, 3.0), (3.0, 8.0), (8.0, 40.0)]


def track(x, sr, t0, t1, f0):
    win, nfft = 2048, 16384
    w = np.hanning(win)
    ts = np.arange(t0, t1, HOP)
    out = []
    for t in ts:
        c = int(t * sr)
        seg = x[c - win // 2:c + win // 2]
        if c - win // 2 < 0 or len(seg) < win:
            return None
        S = np.abs(np.fft.rfft(seg * w, nfft))
        row = []
        for k in (1, 2, 3):
            b = int(round(k * f0 * nfft / sr))
            lo, hi = b - int(0.1 * f0 * nfft / sr), b + int(0.1 * f0 * nfft / sr) + 1
            i = lo + int(np.argmax(S[lo:hi]))
            a, bb, cc = np.log(S[i - 1:i + 2] + 1e-12)
            den = a - 2 * bb + cc
            d = 0.5 * (a - cc) / den if den != 0 else 0.0
            amp = 20 * (bb - 0.25 * (a - cc) * d) / np.log(10)
            row.append(((i + d) * sr / nfft / k, amp))
        out.append(row)
    return ts, np.array(out)


def band_sd(y, lo, hi):
    n = len(y)
    Y = np.fft.rfft(y * np.hanning(n))
    f = np.fft.rfftfreq(n, HOP)
    m = (f >= lo) & (f < hi)
    # énergie de la plage rapportée à celle du signal (fenêtre comprise)
    tot = np.sum(np.abs(Y) ** 2)
    return np.std(y) * np.sqrt(np.sum(np.abs(Y[m]) ** 2) / tot) if tot > 0 else 0.0


def main():
    d = json.load(open(sys.argv[1]))
    notes = d['notes']
    tune = float(sys.argv[3]) if len(sys.argv) > 3 else d.get('tune_cents', 0.0)
    x, sr = read_wav(sys.argv[2])
    if x.ndim > 1:
        x = x.mean(1)
    rows = []
    for n in notes:
        if n['t_off'] - n['t_on'] < 0.4:
            continue
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        r = track(x, sr, n['t_on'] + 0.12, n['t_off'] - 0.1, f0)
        if r is None or len(r[0]) < 30:
            continue
        ts, A = r
        cents = 1200 * np.log2(A[:, 0, 0] / f0)
        h1 = A[:, 0, 1]
        series = [cents, h1, A[:, 1, 1] - h1, A[:, 2, 1] - h1]
        vals = []
        for y in series:
            y = y - np.polyval(np.polyfit(ts, y, 1), ts)
            vals += [band_sd(y, lo, hi) for lo, hi in RANGES]
        rows.append(vals)
    if not rows:
        print('aucune note longue')
        return
    R = np.median(np.array(rows), 0)
    print('%-22s %d notes   écart-type (lent <3 Hz / vibrato 3–8 / rapide 8–40)' % (os.path.basename(sys.argv[2]), len(rows)))
    for i, nm in enumerate(['hauteur (cents)', 'niveau H1 (dB)', 'H2-H1 (dB)', 'H3-H1 (dB)']):
        print('   %-16s %6.2f %6.2f %6.2f' % (nm, R[3 * i], R[3 * i + 1], R[3 * i + 2]))


if __name__ == '__main__':
    main()
