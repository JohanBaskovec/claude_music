#!/usr/bin/env python3
"""
noise_floor.py — le souffle appartient-il à la note ou à l'enregistrement ?
Spectre du bruit entre les harmoniques pendant les notes tenues, comparé au fond mesuré dans
les silences du même enregistrement (bande, salle) ; tout est rapporté à la fondamentale.
Usage : noise_floor.py <notes.json> <audio.wav> [diapason_cents]
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

BANDS = [(1000, 2000), (2000, 3000), (3000, 5000), (5000, 8000), (8000, 14000)]


def main():
    d = json.load(open(sys.argv[1]))
    notes = d['notes']
    tune = float(sys.argv[3]) if len(sys.argv) > 3 else d.get('tune_cents', 0.0)
    x, sr = read_wav(sys.argv[2])
    N = 4096
    w = np.hanning(N)
    f = np.fft.rfftfreq(N, 1 / sr)
    df = sr / N
    note_b, h1s = [], []
    for n in notes:
        if n['t_off'] - n['t_on'] < 0.3:
            continue
        c = int((n['t_on'] + n['t_off']) / 2 * sr)
        S = np.abs(np.fft.rfft(x[c - N // 2:c + N // 2] * w)) ** 2
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        ph = (f / f0) % 1.0
        between = (ph > 0.3) & (ph < 0.7)
        b1 = int(round(f0 / df))
        h1 = S[b1 - 2:b1 + 3].max()
        note_b.append([10 * np.log10(np.mean(S[between & (f >= a) & (f < b)]) / h1) for a, b in BANDS])
        h1s.append(h1)
    # silences : trames de 4096 dont l'énergie est 40 dB sous la médiane des notes
    E = []
    for i in range(0, len(x) - N, N // 2):
        E.append(np.sum(x[i:i + N] ** 2))
    E = np.array(E)
    thr = np.median(E) * 1e-4
    sil = [i for i, e in enumerate(E) if e < thr]
    h1m = np.median(h1s)
    if sil:
        Ss = np.mean([np.abs(np.fft.rfft(x[i * N // 2:i * N // 2 + N] * w)) ** 2 for i in sil], axis=0)
        sil_b = [10 * np.log10(np.mean(Ss[(f >= a) & (f < b)]) / h1m) for a, b in BANDS]
    else:
        sil_b = [np.nan] * len(BANDS)
    nb = np.median(note_b, axis=0)
    name = os.path.basename(sys.argv[2])
    print(f'{name:22s} notes ' + ' '.join(f'{v:6.1f}' for v in nb) +
          f'  | silences ({len(sil):3d}) ' + ' '.join(f'{v:6.1f}' for v in sil_b))


if __name__ == '__main__':
    print(f'{"":22s} bandes : ' + '  '.join(f'{a // 1000}-{b // 1000}k' for a, b in BANDS))
    main()
