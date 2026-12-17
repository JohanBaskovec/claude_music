#!/usr/bin/env python3
"""
noise_texture.py — à quoi ressemble le souffle d'une note tenue, une fois le son retiré ?

Pour chaque note tenue (≥ 0.35 s), fenêtres de ~60 ms : on estime la période exacte, on
rééchantillonne à K points par période et on retire la partie périodique (moyenne synchrone).
Le reste est le souffle (plus la salle et les petites fluctuations de hauteur). On mesure :

  - pulsation : le souffle est-il plus fort à un moment précis de chaque période ?
    profondeur de modulation de son énergie au rythme de la note (0 = bruit constant,
    1 = énergie qui varie de ±100 %), par bande ;
  - peigne : le souffle est-il concentré autour des harmoniques (filtré par le tube) ?
    énergie à moins de 0.2·f0 d'un harmonique / énergie à mi-chemin, en dB, par bande ;
  - niveau : énergie du souffle rapportée à celle du son, par bande.

Usage : noise_texture.py <notes.json> <audio.wav> [diapason_cents]
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

K = 256                     # points par période après rééchantillonnage
BANDS = [(1000, 3000), (3000, 6000), (6000, 10000)]
NAMES = ['1-3k', '3-6k', '6-10k']


def refine_f0(seg, sr, f0):
    """période par autocorrélation, au voisinage de la valeur attendue."""
    seg = seg - seg.mean()
    n = len(seg)
    S = np.fft.rfft(seg, 2 * n)
    ac = np.fft.irfft(np.abs(S) ** 2)[:n]
    T = sr / f0
    lo, hi = int(T * 0.94), int(T * 1.06) + 2
    if hi + 1 >= n:
        return None
    i = lo + int(np.argmax(ac[lo:hi]))
    a, b, c = ac[i - 1], ac[i], ac[i + 1]
    den = a - 2 * b + c
    d = 0.5 * (a - c) / den if den != 0 else 0.0
    return sr / (i + d)


def window_stats(x, sr, t0, dur, f0):
    c0 = int(t0 * sr)
    seg = x[c0:c0 + int(dur * sr)]
    f0 = refine_f0(seg, sr, f0)
    if f0 is None:
        return None
    P = int(len(seg) * f0 / sr) - 1
    if P < 8:
        return None
    tt = np.arange(P * K) / (K * f0)                      # instants des points rééchantillonnés
    y = np.interp(tt * sr, np.arange(len(seg)), seg)
    M = y.reshape(P, K)
    per = M.mean(0)
    R = (M - per).ravel()
    fs2 = K * f0
    # fenêtre de Hann : sans elle, les fuites spectrales des harmoniques (vibrato, dérive de
    # hauteur dans la fenêtre) débordent jusqu'à mi-chemin et imitent un souffle pulsé
    hw = np.hanning(len(R))
    Rf = np.fft.rfft(R * hw)
    fr = np.fft.rfftfreq(len(R), 1 / fs2)
    Pf = np.fft.rfft(np.tile(per, P) * hw)
    shift = int(round(-np.angle(np.fft.rfft(per)[1]) / (2 * np.pi) * K)) % K
    h = fr / f0
    frac = np.abs(h - np.round(h))
    out = []
    for a, b in BANDS:
        if b > fs2 / 2:
            out.append(None)
            continue
        m = (fr >= a) & (fr < b)
        near = m & (frac > 1.0 / P) & (frac < 0.2)
        mid = m & (frac > 0.3)
        comb = 10 * np.log10(np.mean(np.abs(Rf[near]) ** 2) / np.mean(np.abs(Rf[mid]) ** 2))
        # énergie du souffle au fil de la période, mesurée à mi-chemin entre les harmoniques
        # seulement (près d'eux, les petites fluctuations du son lui-même imitent un souffle pulsé)
        Z = np.zeros_like(Rf)
        Z[mid] = Rf[mid]
        rb = np.fft.irfft(Z, len(R)).reshape(P, K)
        E = (rb ** 2).mean(0)
        E = np.roll(E, -shift) / E.mean()     # phase 0 = crête de la fondamentale
        lvl = 10 * np.log10(np.sum(np.abs(Rf[m]) ** 2) / (np.sum(np.abs(Pf[m]) ** 2) + 1e-20) + 1e-20)
        out.append((comb, lvl, E))
    return out


def main():
    d = json.load(open(sys.argv[1]))
    notes = d['notes']
    tune = float(sys.argv[3]) if len(sys.argv) > 3 else d.get('tune_cents', 0.0)
    x, sr = read_wav(sys.argv[2])
    if x.ndim > 1:
        x = x.mean(1)
    res = [[] for _ in BANDS]
    rng = np.random.default_rng(0)
    for n in notes:
        L = n['t_off'] - n['t_on']
        if L < 0.35:
            continue
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        t = n['t_on'] + 0.12
        while t + 0.06 < min(n["t_off"] - 0.08, n["t_on"] + float(os.environ.get("NT_MAX", "0.6"))):
            s = window_stats(x, sr, t, 0.06, f0)
            if s:
                for i, v in enumerate(s):
                    if v:
                        res[i].append(v)
            t += 0.03
    print('%-22s %7s %9s %9s %12s %8s   profil sur la période (16 pas, phase 0 = crête de H1)'
          % (os.path.basename(sys.argv[2]), 'bande', 'pulsation', '(hasard)', 'peigne (dB)', 'niveau'))
    for i, nm in enumerate(NAMES):
        if not res[i]:
            continue
        comb = np.median([r[0] for r in res[i]])
        lvl = np.median([r[1] for r in res[i]])
        # moyenne des profils recalés sur la phase de la note ; témoin : profils décalés au hasard
        Em = np.mean([r[2] for r in res[i]], 0)
        En = np.mean([np.roll(r[2], rng.integers(K)) for r in res[i]], 0)
        dep = lambda E: 2 * np.abs(np.fft.rfft(E)[1:4]).max() / np.abs(np.fft.rfft(E)[0])
        prof = Em.reshape(16, -1).mean(1)
        print('%-22s %7s %9.2f %9.2f %12.1f %8.1f   %s   (%d fenêtres)'
              % ('', nm, dep(Em), dep(En), comb, lvl, ' '.join('%3.0f' % (100 * (v - 1)) for v in prof), len(res[i])))


if __name__ == '__main__':
    main()
