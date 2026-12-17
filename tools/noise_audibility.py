#!/usr/bin/env python3
"""
noise_audibility.py — le souffle s'entend-il À PART de la note ? (un petit modèle d'oreille)

Une mesure de niveau dit combien de souffle il y a ; elle ne dit pas si l'oreille l'entend comme
un bruit séparé (la « cymbale », le « batteur ») ou comme une partie de la note. Ce qui décide,
c'est le masquage : un bruit n'est entendu à part que s'il dépasse le seuil de masquage créé par
la note elle-même (même principe que les codeurs MP3).

À chaque trame (fenêtre 23 ms, pas 5 ms), dans chaque bande critique (1 Bark) :
  - bruit  : percentile bas du spectre de la bande (les creux entre les raies, quelle que soit la
             note, même celle d'avant qui résonne encore), corrigé pour un bruit gaussien ;
  - son    : le reste de l'énergie de la bande (les harmoniques) ;
  - seuil  : excitation du son étalée sur les bandes voisines (fonction d'étalement de
             Schroeder), moins l'indice de masquage d'un son tonal (14.5 + z dB, Johnston),
             masquage temporel « vers l'avant » (le son qui vient de s'arrêter masque encore
             un peu), et seuil absolu d'audition (niveau calé : 90e centile des trames à 78 dB SPL).
  - excès  : bruit au-dessus du seuil, en dB, sommé sur les bandes.

Pour chaque attaque détachée, le temps est compté depuis l'instant où la fondamentale franchit
-10 dB de son niveau tenu (même repère pour le réel et le modèle) : courbe médiane de l'excès de
-40 à +100 ms, rapportée à celui de la note tenue ; pic d'attaque ; « traîne » (+30 à +70 ms : le
souffle qui reste audible une fois la note partie, comme un balai sur une cymbale) ; et leur
dispersion (une attaque sur dix qui « claque » suffit à faire un batteur).

Avec --toutes : pour CHAQUE début de note (notes rapides comprises ; « slur » lu dans le json),
souffle audible de -50 à +80 ms rapporté à sa médiane locale : un batteur, c'est un souffle qui
monte et retombe d'un coup à chaque note. Avec --bandes : le détail par bande critique.

Usage : noise_audibility.py <notes.json> <audio.wav> [diapason_cents] [--toutes | --bandes]
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from align import read_wav

WIN, NFFT, HOP = 1024, 4096, 0.005
PCT = 20.0


def bark(f):
    return 13 * np.arctan(0.00076 * f) + 3.5 * np.arctan((f / 7500.0) ** 2)


def abs_threshold(f):
    f = np.maximum(f, 20.0) / 1000.0
    return 3.64 * f ** -0.8 - 6.5 * np.exp(-0.6 * (f - 3.3) ** 2) + 1e-3 * f ** 4


class Ear:
    def __init__(self, sr):
        self.sr = sr
        self.w = np.hanning(WIN)
        f = np.fft.rfftfreq(NFFT, 1 / sr)
        z = bark(f)
        self.nb = int(np.floor(bark(16000.0)))
        self.band = [np.where((z >= b) & (z < b + 1) & (f > 50))[0] for b in range(self.nb)]
        self.zc = np.arange(self.nb) + 0.5
        fc = np.array([f[ix].mean() if len(ix) else 0 for ix in self.band])
        self.ath = abs_threshold(fc)
        dz = self.zc[:, None] - self.zc[None, :]          # [maskee, masker]
        self.spread = 10 ** ((15.81 + 7.5 * (dz + 0.474) - 17.5 * np.sqrt(1 + (dz + 0.474) ** 2)) / 10)
        self.offset = 10 ** (-(14.5 + self.zc) / 10)
        # percentile d'une puissance exponentielle (bruit gaussien) -> moyenne
        self.kp = 1.0 / -np.log(1 - PCT / 100.0)

    def frames(self, x, t0, t1):
        ts = np.arange(t0, t1, HOP)
        c = (ts * self.sr).astype(int)
        ok = (c - WIN // 2 >= 0) & (c + WIN // 2 <= len(x))
        ts, c = ts[ok], c[ok]
        tot = np.zeros((len(ts), self.nb)); noi = np.zeros_like(tot)
        for a in range(0, len(ts), 1000):   # par paquets (mémoire)
            idx = c[a:a + 1000, None] + np.arange(-WIN // 2, WIN // 2)[None, :]
            S = np.abs(np.fft.rfft(x[idx] * self.w, NFFT, axis=1)) ** 2
            for b, ix in enumerate(self.band):
                if len(ix) == 0:
                    continue
                tot[a:a + 1000, b] = S[:, ix].sum(1)
                noi[a:a + 1000, b] = np.minimum(np.percentile(S[:, ix], PCT, axis=1) * self.kp * len(ix),
                                                tot[a:a + 1000, b])
        return ts, tot, noi

    def excess(self, tot, noi, cal_db):
        g = 10 ** (cal_db / 10)
        tone = np.maximum(tot - noi, 0) * g
        noi = noi * g
        E = tone @ self.spread.T
        M = E * self.offset[None, :]
        # masquage vers l'avant : ~10 dB sous le simultané, puis -2 dB toutes les 5 ms
        Md = 10 * np.log10(M + 1e-12)
        fwd = np.full(self.nb, -200.0)
        for j in range(len(Md)):
            fwd = np.maximum(Md[j] - 10.0, fwd - 2.0)
            Md[j] = np.maximum(Md[j], fwd)
        thr = np.maximum(Md, self.ath[None, :])
        Nd = 10 * np.log10(noi + 1e-12)
        return np.maximum(Nd - thr, 0).sum(1), Nd - thr


def all_onsets(ear, x, sr, notes, cal, lab):
    """Le souffle audible « bat-il » au rythme des notes ? Pour chaque début de note (rapides
    comprises), excès de souffle audible de -50 à +80 ms, rapporté à la médiane locale (±250 ms).
    Un batteur, c'est un souffle qui monte et retombe à chaque note."""
    _, tot, noi = ear.frames(x, 0.05, len(x) / sr - 0.05)
    ts = 0.05 + HOP * np.arange(len(tot))
    ex, _ = ear.excess(tot, noi, cal)
    offs = np.arange(-0.05, 0.0801, 0.01)
    groups = {'courtes détachées': [], 'longues détachées': [], 'liées': []}
    for k, n in enumerate(notes):
        if k == 0:
            continue
        gap = n['t_on'] - notes[k - 1]['t_off']
        dur = n['t_off'] - n['t_on']
        sl = n.get('slur', 1 if gap < 0.005 else 0)
        key = 'liées' if sl else ('courtes détachées' if dur < 0.2 else 'longues détachées')
        loc = ex[(ts > n['t_on'] - 0.25) & (ts < n['t_on'] + 0.25)]
        if len(loc) < 20:
            continue
        groups[key].append(np.interp(n['t_on'] + offs, ts, ex) - np.median(loc))
    print('%-22s souffle audible au rythme des notes (dB·bandes vs médiane locale), -50..+80 ms /10 ms' % lab)
    for key, g in groups.items():
        if len(g) < 5:
            continue
        g = np.array(g)
        sw = g.max(1) - g.min(1)
        print('   %-18s %4d  ' % (key, len(g)) + ' '.join('%4.0f' % v for v in np.median(g, 0))
              + '  | amplitude p50 %4.0f p90 %4.0f' % tuple(np.percentile(sw, [50, 90])))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    d = json.load(open(args[0])); notes = d['notes']
    x, sr = read_wav(args[1])
    if x.ndim > 1:
        x = x.mean(1)
    ear = Ear(sr)
    # calage du niveau d'écoute : 90e centile des trames (énergie totale) à 78 dB SPL
    _, tot, _ = ear.frames(x, 0.05, len(x) / sr - 0.05)
    lev = 10 * np.log10(tot.sum(1) + 1e-12)
    cal = 78.0 - np.percentile(lev, 90)
    if '--toutes' in sys.argv:
        all_onsets(ear, x, sr, notes, cal, os.path.basename(args[1]))
        return
    tune = float(args[2]) if len(args) > 2 else d.get('tune_cents', 0.0)
    f = np.fft.rfftfreq(NFFT, 1 / sr)
    offs = np.arange(-0.04, 0.1001, 0.01)
    curves, peaks, tails, sus_all, bpk, btl = [], [], [], [], [], []
    for k, n in enumerate(notes):
        if k == 0 or n['t_off'] - n['t_on'] < 0.22:
            continue
        ts, tot, noi = ear.frames(x, n['t_on'] - 0.09, min(n['t_off'] - 0.02, n['t_on'] + 0.35))
        if len(ts) < 50:
            continue
        # instant où la fondamentale franchit -10 dB de son niveau tenu (même repère réel / modèle)
        f0 = 440 * 2 ** ((n['midi'] + tune / 100 - 69) / 12)
        c = (ts * sr).astype(int)
        idx = c[:, None] + np.arange(-WIN // 2, WIN // 2)[None, :]
        S = np.abs(np.fft.rfft(x[idx] * ear.w, NFFT, axis=1)) ** 2
        h1 = 10 * np.log10(S[:, (f > 0.8 * f0) & (f < 1.2 * f0)].sum(1) + 1e-12)
        ten = ts > n['t_on'] + 0.12
        h1 -= np.median(h1[ten])
        if not h1[0] < -10:
            continue   # pas une attaque détachée
        j = int(np.argmax(h1 > -10))
        if j == 0:
            continue
        tc = ts[j - 1] + HOP * (-10 - h1[j - 1]) / (h1[j] - h1[j - 1])
        ex, nmr = ear.excess(tot, noi, cal)
        s = np.median(ex[ten])
        bs = np.median(nmr[ten], 0)
        at = lambda o: nmr[np.argmin(abs(ts - tc - o))]
        bpk.append(np.max([at(o) for o in (-0.02, -0.01, 0.0, 0.01)], 0) - bs)
        btl.append(np.mean([at(o) for o in (0.03, 0.04, 0.05, 0.06, 0.07)], 0) - bs)
        e = np.interp(tc + offs, ts, ex) - s
        curves.append(e)
        peaks.append(e[offs <= 0.03].max())
        tails.append(e[(offs >= 0.03) & (offs <= 0.07)].mean())
        sus_all.append(s)
    C = np.median(np.array(curves), 0)
    lab = os.path.basename(args[1])
    print('%-22s %3d attaques | souffle tenu audible %5.1f | pic d\'attaque p50 %5.1f p90 %5.1f | traîne +30..70 ms p50 %5.1f p90 %5.1f'
          % (lab, len(peaks), np.median(sus_all), *np.percentile(peaks, [50, 90]), *np.percentile(tails, [50, 90])))
    print('   excès médian (dB·bandes) de -40 à +100 ms autour du départ de la note : '
          + ' '.join('%4.0f' % v for v in C))
    if '--bandes' in sys.argv:
        print('   par bande (Bark %s) : bruit - seuil, rapporté au tenu' % ' '.join('%3d' % b for b in range(ear.nb)))
        print('     pic    ' + ' '.join('%3.0f' % v for v in np.median(bpk, 0)))
        print('     traîne ' + ' '.join('%3.0f' % v for v in np.median(btl, 0)))

if __name__ == '__main__':
    main()
