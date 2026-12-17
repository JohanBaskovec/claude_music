#!/usr/bin/env python3
"""
attack_noise.py — le souffle des coups de langue, bande par bande.

Pour chaque attaque détachée (fondamentale au moins 10 dB sous son niveau tenu juste avant),
bruit entre les harmoniques (médiane des raies à plus de 0.3·f0 de tout harmonique) dans six
bandes, comparé à celui de la note tenue : excès maximal autour de l'attaque [-20, +40] ms,
instant de ce maximum, niveau du souffle tenu rapporté à la fondamentale. Avec --profil,
excès médian de -40 à +95 ms, toutes les 5 ms (le souffle précède-t-il le son ?).

Usage : attack_noise.py <notes.json> <audio.wav> [diapason_cents] [--profil]
        (notes : t_on, t_off, midi ; diapason lu dans le json à défaut)
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

BANDS = [(1000, 2000), (2000, 3000), (3000, 4000), (4000, 6000), (6000, 9000), (9000, 13000)]
NAMES = ['1-2k', '2-3k', '3-4k', '4-6k', '6-9k', '9-13k']


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    profil = '--profil' in sys.argv
    d = json.load(open(args[0]))
    notes = d['notes']
    tune = float(args[2]) if len(args) > 2 else d.get('tune_cents', 0.0)
    x, sr = read_wav(args[1])
    if x.ndim > 1:
        x = x.mean(1)
    win, nfft, hop = 1024, 4096, 0.0025
    w = np.hanning(win)
    f = np.fft.rfftfreq(nfft, 1 / sr)
    exc, peak, sus_rel, prof = [], [], [], []
    for k, n in enumerate(notes):
        if n['t_off'] - n['t_on'] < 0.18 or k == 0:
            continue
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        between = np.ones_like(f, bool)
        for h in range(1, 60):
            between &= np.abs(f - h * f0) > 0.3 * f0
        masks = [between & (f >= a) & (f < b) for a, b in BANDS]
        b1 = int(round(f0 * nfft / sr))
        ts = n['t_on'] - 0.05 + hop * np.arange(int((min(n['t_off'], n['t_on'] + 0.25) - n['t_on'] + 0.05) / hop))
        A = np.full((len(ts), len(BANDS)), np.nan)
        H1 = np.full(len(ts), np.nan)
        for j, t in enumerate(ts):
            c = int(t * sr)
            seg = x[c - win // 2:c + win // 2]
            if c - win // 2 < 0 or len(seg) < win:
                continue
            S = np.abs(np.fft.rfft(seg * w, nfft))
            A[j] = [20 * np.log10(np.median(S[m]) + 1e-9) for m in masks]
            H1[j] = 20 * np.log10(S[b1 - 2:b1 + 3].max() + 1e-9)
        tenu = ts > n['t_on'] + 0.08
        if tenu.sum() < 5:
            continue
        sus = np.nanmedian(A[tenu], 0)
        h1 = np.nanmedian(H1[tenu])
        if not np.nanmean(H1[ts < n['t_on'] - 0.025]) < h1 - 10:
            continue
        a = (ts > n['t_on'] - 0.02) & (ts < n['t_on'] + 0.04)
        exc.append(np.nanmax(A[a], 0) - sus)
        peak.append((ts[a][np.nanargmax(A[a], 0)] - n['t_on']) * 1000)
        sus_rel.append(sus - h1)
        if len(A) >= 60:
            prof.append(A[4:60] - sus)
    if not exc:
        print('aucune attaque détachée')
        return
    lab = os.path.basename(args[1])
    print('%-24s bandes        ' % lab + ' '.join('%6s' % s for s in NAMES))
    print('  %d attaques   excès (dB)    ' % len(exc) + ' '.join('%6.1f' % v for v in np.median(exc, 0)))
    print('                pic (ms)      ' + ' '.join('%6.0f' % v for v in np.median(peak, 0)))
    print('                tenu / H1     ' + ' '.join('%6.0f' % v for v in np.median(sus_rel, 0)))
    if profil and prof:
        P = np.median(np.array(prof), 0)
        print('  excès médian, de -40 à +95 ms par pas de 5 ms :')
        for bi in range(len(BANDS)):
            print('   %-6s ' % NAMES[bi] + ' '.join('%3.0f' % v for v in P[::2, bi]))


if __name__ == '__main__':
    main()
