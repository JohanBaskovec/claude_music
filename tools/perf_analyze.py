#!/usr/bin/env python3
"""
perf_analyze.py — mesure une interprétation à partir d'un alignement (tools/align.py).

Pour chaque note : attaque affinée, creux d'énergie et durée de la transition avec la note
précédente, niveau, justesse (cents), stabilité de hauteur, harmoniques H1..H8, bruit.
La même analyse s'applique à un rendu du modèle : on compare des mesures faites de la même façon.

Usage : perf_analyze.py <aligné.json> <audio.wav> <sortie.json>
Variable TUNE_CENTS : diapason de l'enregistrement (cents / La 440).
"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from align import read_wav

TUNE = float(os.environ.get('TUNE_CENTS', '0'))
WIN, NFFT, HOP = 2048, 8192, 220          # 46 ms, bins de 5,4 Hz, pas de 5 ms


def hz(midi):
    return 440 * 2 ** ((midi + TUNE / 100 - 69) / 12)


class Audio:
    def __init__(self, x, sr):
        self.x, self.sr = x, sr
        self.w = np.hanning(WIN)
        self.f = np.fft.rfftfreq(NFFT, 1 / sr)
        h = self.h = int(0.005 * sr)
        n = len(x) // h
        e = np.sqrt(np.mean(x[:n * h].reshape(n, h) ** 2, axis=1))
        e = np.convolve(e, np.ones(2) / 2, mode='same')        # 10 ms
        self.env_db = 20 * np.log10(e + 1e-7)

    def env(self, t0, t1):
        a, b = int(t0 * self.sr / self.h), int(t1 * self.sr / self.h)
        a, b = max(a, 0), min(b, len(self.env_db))
        return self.env_db[a:b] if b > a else np.array([-140.0])

    def spec(self, t):
        c = int(t * self.sr)
        seg = self.x[max(c - WIN // 2, 0):c + WIN // 2]
        if len(seg) < WIN:
            seg = np.pad(seg, (0, WIN - len(seg)))
        return np.abs(np.fft.rfft(seg * self.w, NFFT))

    def sal(self, S, midi, nh=5):
        f0 = hz(midi)
        tot = 0.0
        for k in range(1, nh + 1):
            i = int(round(k * f0 * NFFT / self.sr))
            if i + 2 < len(S):
                tot += S[i - 1:i + 2].max() / k
        return tot + 1e-9

    def f0(self, S, midi):
        """hauteur fine (cents par rapport à la note écrite) par la 1re ou 2e harmonique."""
        best = None
        for k in (1, 2):
            fk = k * hz(midi)
            m = (self.f > fk * 2 ** (-0.6 / 12)) & (self.f < fk * 2 ** (0.6 / 12))
            idx = np.nonzero(m)[0]
            i = idx[np.argmax(S[idx])]
            if best is None or S[i] > best[0]:
                a, b, c = np.log(S[i - 1:i + 2] + 1e-12)
                den = a - 2 * b + c
                p = float(np.clip(0.5 * (a - c) / den, -0.5, 0.5)) if den < 0 else 0.0
                best = (S[i], (i + p) * self.sr / NFFT / k)
        return 1200 * np.log2(best[1] / hz(midi))


def refine_onsets(A, notes):
    """attaque = instant où la note suivante devient plus saillante que la précédente."""
    for k in range(1, len(notes)):
        p, n = notes[k - 1], notes[k]
        t = n['t_on']
        if p['midi'] == n['midi']:
            ts = np.arange(t - 0.06, t + 0.04, 0.005)
            e = [A.env(u, u + 0.005)[0] for u in ts]
            n['t_on2'] = float(ts[int(np.argmin(e))])
            continue
        ts = np.arange(t - 0.07, t + 0.07, 0.0025)
        d = np.array([np.log(A.sal(S, n['midi']) / A.sal(S, p['midi'])) for S in map(A.spec, ts)])
        cross = np.nonzero((d[:-1] < 0) & (d[1:] >= 0))[0]
        if len(cross):
            c = cross[np.argmin(np.abs(ts[cross] - t))]
            n['t_on2'] = float(ts[c] + 0.0025 * (-d[c]) / (d[c + 1] - d[c]))
        else:
            n['t_on2'] = t
    notes[0]['t_on2'] = notes[0]['t_on']
    for k in range(len(notes)):
        nxt = notes[k + 1]['t_on2'] if k + 1 < len(notes) else notes[k]['t_off']
        notes[k]['t_off2'] = max(nxt, notes[k]['t_on2'] + 0.02)


def note_features(A, n):
    a, b = n['t_on2'], n['t_off2']
    L = b - a
    e = A.env(a + 0.25 * L, b - 0.25 * L)
    n['level'] = float(np.median(e))
    ts = np.arange(a + 0.2 * L, b - 0.2 * L, 0.005)
    if len(ts) >= 3:
        c = np.array([A.f0(A.spec(u), n['midi']) for u in ts])
        c = c[np.isfinite(c)]
        if len(c) >= 3:
            n['cents'] = float(np.median(c))
            n['cents_sd'] = float(np.std(np.diff(c)) / np.sqrt(2))
    if L > 0.16:
        S = A.spec(a + 0.5 * L)
        f0 = hz(n['midi'] + n.get('cents', 0) / 100)
        H = []
        for k in range(1, 9):
            i = int(round(k * f0 * NFFT / A.sr))
            H.append(float(20 * np.log10(S[i - 2:i + 3].max() + 1e-9)) if i + 3 < len(S) else None)
        n['harm'] = [h - H[0] if h is not None else None for h in H]
        # bruit : médiane du spectre à mi-chemin entre harmoniques, 1–6 kHz, relatif à H1
        mids = [(k + 0.5) * f0 for k in range(1, 40) if 1000 < (k + 0.5) * f0 < 6000]
        if mids:
            v = [S[int(round(m * NFFT / A.sr))] for m in mids]
            n['noise'] = float(20 * np.log10(np.median(v) + 1e-9) - H[0])


def transitions(A, notes):
    for k in range(1, len(notes)):
        p, n = notes[k - 1], notes[k]
        t = n['t_on2']
        lo = A.env(t - 0.05, t + 0.03)
        ref = 0.5 * (p.get('level', -60) + n.get('level', -60))
        n['dip'] = float(lo.min() - ref)          # creux d'énergie (dB, négatif)
        if p['midi'] != n['midi']:
            # durée pendant laquelle aucune des deux notes ne domine nettement (rapport < 6 dB)
            ts = np.arange(t - 0.05, t + 0.05, 0.0025)
            d = np.array([20 * np.log10(A.sal(S, n['midi']) / A.sal(S, p['midi'])) for S in map(A.spec, ts)])
            n['trans_ms'] = float(np.sum(np.abs(d) < 6) * 2.5)


def gaps(A, notes):
    """silences (respirations) : l'enveloppe tombe 20 dB sous le niveau des notes voisines."""
    out = []
    for k in range(1, len(notes)):
        p, n = notes[k - 1], notes[k]
        ref = 0.5 * (p.get('level', -60) + n.get('level', -60))
        t0 = p['t_on2'] + 0.3 * (p['t_off2'] - p['t_on2'])
        e = A.env(t0, n['t_on2'] + 0.02)
        low = np.nonzero(e < ref - 20)[0]
        if len(low) * A.h / A.sr >= 0.06:
            out.append({'before': k, 'qpos': n.get('qpos'), 'dur': len(low) * A.h / A.sr,
                        'start': float(t0 + low[0] * A.h / A.sr)})
    return out


def main():
    d = json.load(open(sys.argv[1]))
    x, sr = read_wav(sys.argv[2])
    A = Audio(x, sr)
    notes = d['notes']
    refine_onsets(A, notes)
    for n in notes:
        note_features(A, n)
    transitions(A, notes)
    json.dump({'notes': notes, 'gaps': gaps(A, notes)}, open(sys.argv[3], 'w'))


if __name__ == '__main__':
    main()
