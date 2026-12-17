#!/usr/bin/env python3
"""
sound_analyze.py — ce que perf_analyze.py ne mesure pas : forme fine des attaques et des fins de
note (harmonique par harmonique, et le souffle), vibrato des notes longues, salle (décroissance
par bande après les fins de phrase) et image stéréo.

Entrée : notes {midi, t_on, t_off} (transcribe.py, ou perf_render.py pour un rendu du modèle).
Usage : sound_analyze.py <notes.json> <audio_stéréo.wav> <sortie.json> [diapason_cents]
"""
import json, os, sys, wave
import numpy as np

SR = 44100


def read_stereo(p):
    w = wave.open(p)
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768
    ch = w.getnchannels()
    x = x.reshape(-1, ch)
    if ch == 1:
        x = np.repeat(x, 2, axis=1)
    return x


def hz(m, tune):
    return 440 * 2 ** ((m + tune / 100 - 69) / 12)


def harm_track(x, t0, t1, f0, hop=0.0025, win=1024, nh=4):
    """amplitudes (dB) des harmoniques 1..nh et du souffle (médiane 2–6 kHz hors harmoniques)."""
    w = np.hanning(win)
    nfft = 4096
    f = np.fft.rfftfreq(nfft, 1 / SR)
    mask = (f > 2000) & (f < 6000)
    for k in range(1, 40):
        mask &= np.abs(f - k * f0) > 0.3 * f0
    ts = np.arange(t0, t1, hop)
    out = np.full((len(ts), nh + 1), -140.0)
    for j, t in enumerate(ts):
        c = int(t * SR)
        seg = x[c - win // 2:c + win // 2]
        if len(seg) < win:
            continue
        S = np.abs(np.fft.rfft(seg * w, nfft))
        for k in range(nh):
            b = int(round((k + 1) * f0 * nfft / SR))
            out[j, k] = 20 * np.log10(S[b - 2:b + 3].max() + 1e-9)
        out[j, nh] = 20 * np.log10(np.median(S[mask]) + 1e-9)
    return ts, out


def rise_time(curve, ts, t_on, sus):
    """temps (ms) pour passer de -20 dB à -3 dB du niveau tenu, après t_on - 30 ms."""
    rel = curve - sus
    a = np.nonzero((ts >= t_on - 0.03) & (rel > -20))[0]
    if not len(a):
        return None
    b = np.nonzero((ts >= ts[a[0]]) & (rel > -3))[0]
    return float((ts[b[0]] - ts[a[0]]) * 1000) if len(b) else None


def attacks(xm, notes, tune):
    res = []
    for k, n in enumerate(notes):
        L = n['t_off'] - n['t_on']
        if L < 0.18:
            continue
        prev_end = notes[k - 1]['t_off'] if k else -1
        f0 = hz(n['midi'], tune)
        ts, A = harm_track(xm, n['t_on'] - 0.05, min(n['t_off'], n['t_on'] + 0.25), f0)
        sus_m = (ts > n['t_on'] + 0.08)
        if sus_m.sum() < 5:
            continue
        sus = np.median(A[sus_m], axis=0)
        pre = A[(ts < n['t_on'] - 0.025)].mean(0) - sus     # avant l'attaque (creux ou silence)
        r = {'midi': n['midi'], 'gap': n['t_on'] - prev_end, 'pre_h1': float(pre[0]),
             'rise': [rise_time(A[:, h], ts, n['t_on'], sus[h]) for h in range(3)],
             # souffle à l'attaque : excès maximal dans [-20, +40] ms par rapport au souffle tenu
             'noise_burst': float(A[(ts > n['t_on'] - 0.02) & (ts < n['t_on'] + 0.04), 4].max() - sus[4]),
             'noise_sus_rel_h1': float(sus[4] - sus[0]),
             'h2_h1_early': None}
        # timbre au tout début : H2 - H1 entre +5 et +25 ms, comparé au tenu
        e = (ts > n['t_on'] + 0.005) & (ts < n['t_on'] + 0.025)
        if e.any():
            r['h2_h1_early'] = float(np.mean(A[e, 1] - A[e, 0]) - (sus[1] - sus[0]))
        res.append(r)
    return res


def releases(xm, notes, tune):
    """fins de note suivies d'un silence (>150 ms) : vitesse de chute de H1 et du souffle."""
    res = []
    for k, n in enumerate(notes):
        nxt = notes[k + 1]['t_on'] if k + 1 < len(notes) else n['t_off'] + 1
        if nxt - n['t_off'] < 0.15 or n['t_off'] - n['t_on'] < 0.2:
            continue
        f0 = hz(n['midi'], tune)
        ts, A = harm_track(xm, n['t_off'] - 0.2, n['t_off'] + 0.15, f0)
        sus = np.median(A[ts < n['t_off'] - 0.1], axis=0)
        rel = A - sus
        # temps de -3 à -20 dB pour H1
        a = np.nonzero((ts > n['t_off'] - 0.12) & (rel[:, 0] < -3))[0]
        if not len(a):
            continue
        b = np.nonzero((ts > ts[a[0]]) & (rel[:, 0] < -20))[0]
        res.append({'midi': n['midi'], 'fall_ms': float((ts[b[0]] - ts[a[0]]) * 1000) if len(b) else None,
                    'h1_end_db': float(rel[-1, 0]), 'noise_end_db': float(rel[-1, 4])})
    return res


def vibrato(xm, notes, tune):
    res = []
    for n in notes:
        L = n['t_off'] - n['t_on']
        if L < 0.6:
            continue
        f0 = hz(n['midi'], tune)
        ts, A = harm_track(xm, n['t_on'] + 0.1, n['t_off'] - 0.08, f0, hop=0.005, win=2048, nh=1)
        # hauteur fine : pic de H1 interpolé, en cents
        cents = []
        w = np.hanning(2048)
        for t in ts:
            c = int(t * SR)
            S = np.abs(np.fft.rfft(xm[c - 1024:c + 1024] * w, 16384))
            b0 = int(round(f0 * 16384 / SR))
            b = b0 - 6 + int(np.argmax(S[b0 - 6:b0 + 7]))
            a_, b_, c_ = np.log(S[b - 1:b + 2] + 1e-12)
            den = a_ - 2 * b_ + c_
            p = 0.5 * (a_ - c_) / den if den < 0 else 0
            cents.append(1200 * np.log2((b + p) * SR / 16384 / f0))
        cents = np.array(cents)
        amp = A[:, 0]
        if len(cents) < 40:
            continue
        tt = np.arange(len(cents))
        cd = cents - np.polyval(np.polyfit(tt, cents, 2), tt)
        ad = amp - np.polyval(np.polyfit(tt, amp, 2), tt)
        F = np.abs(np.fft.rfft(cd * np.hanning(len(cd)), 1024))
        fr = np.fft.rfftfreq(1024, 0.005)
        band = (fr > 3) & (fr < 9)
        kk = np.argmax(F * band)
        peak_ratio = F[kk] / (np.median(F[(fr > 1) & (fr < 20)]) + 1e-9)
        # corrélation hauteur / amplitude (en phase ou non)
        corr = float(np.corrcoef(cd, ad)[0, 1])
        res.append({'midi': n['midi'], 'dur': L, 'rate': float(fr[kk]), 'peak': float(peak_ratio),
                    'cents_sd': float(cd.std()), 'db_sd': float(ad.std()), 'corr': corr})
    return res


def room(x, notes):
    """décroissance (dB/s) par octave dans les 250 ms après une fin de phrase, et cohérence L/R."""
    from numpy.fft import rfft, rfftfreq
    bands = [(350, 700), (700, 1400), (1400, 2800), (2800, 5600)]
    slopes = {b: [] for b in bands}
    xm = x.mean(1)
    for k, n in enumerate(notes):
        nxt = notes[k + 1]['t_on'] if k + 1 < len(notes) else len(xm) / SR
        if nxt - n['t_off'] < 0.4:
            continue
        t0 = n['t_off'] + 0.04
        ts = np.arange(t0, t0 + 0.25, 0.01)
        E = []
        for t in ts:
            c = int(t * SR)
            S = np.abs(rfft(xm[c:c + 1024] * np.hanning(1024))) ** 2
            f = rfftfreq(1024, 1 / SR)
            E.append([10 * np.log10(S[(f >= a) & (f < b)].sum() + 1e-12) for a, b in bands])
        E = np.array(E)
        for j, b in enumerate(bands):
            slopes[b].append(float(np.polyfit(ts, E[:, j], 1)[0]))
    # cohérence stéréo pendant les notes tenues
    seg = []
    for n in notes:
        if n['t_off'] - n['t_on'] > 0.3:
            a, b = int((n['t_on'] + 0.1) * SR), int((n['t_off'] - 0.05) * SR)
            seg.append(np.corrcoef(x[a:b, 0], x[a:b, 1])[0, 1])
    return {'decay_db_s': {f'{a}-{b}': (float(np.median(v)) if v else None) for (a, b), v in slopes.items()},
            'n_tails': len(slopes[bands[0]]),
            'lr_corr_notes': float(np.median(seg)) if seg else None}


def main():
    d = json.load(open(sys.argv[1]))
    notes = d['notes']
    tune = float(sys.argv[4]) if len(sys.argv) > 4 else d.get('tune_cents', 0.0)
    x = read_stereo(sys.argv[2])
    xm = x.mean(1)
    out = {'attacks': attacks(xm, notes, tune), 'releases': releases(xm, notes, tune),
           'vibrato': vibrato(xm, notes, tune), 'room': room(x, notes)}
    json.dump(out, open(sys.argv[3], 'w'))


if __name__ == '__main__':
    main()
