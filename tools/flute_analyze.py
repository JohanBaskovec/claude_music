#!/usr/bin/env python3
"""
flute_analyze.py — mesure des notes de flûte isolées (vraies ou synthétisées).

Entrée : des WAV mono nommés comme la banque de l'université de l'Iowa,
  Flute.<nonvib|vib>.<pp|mf|ff>.<NoteDébut><NoteFin>.wav
  (une gamme chromatique de notes isolées séparées par des silences).
Sortie : un JSON avec, pour chaque note, le spectre harmonique, le niveau de souffle,
l'attaque, les fluctuations et (fichiers "vib") le vibrato.

Usage : flute_analyze.py <dossier> <sortie.json>
"""
import json, os, re, sys
import numpy as np

NOTE = {'C': 0, 'Db': 1, 'D': 2, 'Eb': 3, 'E': 4, 'F': 5, 'Gb': 6, 'G': 7, 'Ab': 8, 'A': 9, 'Bb': 10, 'B': 11}
NH = 12  # harmoniques mesurées


def name_to_midi(s):
    m = re.fullmatch(r'([A-G]b?)(\d)', s)
    return 12 * (int(m.group(2)) + 1) + NOTE[m.group(1)]


def parse_name(fn):
    m = re.match(r'Flute\.(nonvib|vib)\.(pp|mf|ff)\.([A-G]b?\d)([A-G]b?\d)?\.wav$', fn)
    if not m:
        return None
    lo = name_to_midi(m.group(3))
    hi = name_to_midi(m.group(4)) if m.group(4) else lo
    return m.group(1), m.group(2), lo, hi


def read_wav(path):
    import wave
    w = wave.open(path)
    sr = w.getframerate()
    ch = w.getnchannels()
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return x, sr


def segments(x, sr, thresh_db=-38, min_len=0.4, hop=0.005):
    """Repère les notes : enveloppe RMS au-dessus d'un seuil relatif au maximum."""
    h = int(hop * sr)
    n = len(x) // h
    env = np.sqrt(np.mean(x[:n * h].reshape(n, h) ** 2, axis=1) + 1e-12)
    db = 20 * np.log10(env / env.max())
    # seuil adaptatif : au moins 10 dB au-dessus du bruit de fond (utile en pp)
    thresh_db = max(thresh_db, np.percentile(db, 10) + 10)
    on = db > thresh_db
    segs, i = [], 0
    while i < n:
        if on[i]:
            j = i
            while j < n and (on[j] or (j + 40 < n and on[j:j + 40].any())):  # tolère 200 ms de creux
                j += 1
            if (j - i) * hop >= min_len:
                segs.append((i * h, j * h))
            i = j
        else:
            i += 1
    return segs, env, h


def f0_estimate(s, sr, expect):
    """Fréquence fondamentale par pic spectral autour de la valeur attendue."""
    N = 1 << 15
    seg = s[:N] if len(s) >= N else np.pad(s, (0, N - len(s)))
    S = np.abs(np.fft.rfft(seg * np.hanning(N)))
    f = np.fft.rfftfreq(N, 1 / sr)
    band = (f > expect * 0.8) & (f < expect * 1.25)
    k = np.argmax(S * band)
    if 0 < k < len(S) - 1:  # interpolation parabolique
        a, b, c = np.log(S[k - 1:k + 2] + 1e-12)
        k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return k * sr / N


def detect_midi(s, sr):
    """Hauteur réelle de la note (produit spectral harmonique), arrondie au demi-ton."""
    n = len(s)
    seg = s[int(0.3 * n):int(0.7 * n)]
    N = 1 << 15
    seg = seg[:N] if len(seg) >= N else np.pad(seg, (0, N - len(seg)))
    S = np.abs(np.fft.rfft(seg * np.hanning(N))) + 1e-9
    f = np.fft.rfftfreq(N, 1 / sr)
    hps = np.log(S.copy())
    for k in (2, 3):
        d = S[::k]
        hps[:len(d)] += 0.5 * np.log(d)
    m = (f > 230) & (f < 2300)
    f0 = f[np.argmax(np.where(m, hps, -np.inf))]
    # erreur d'octave fréquente dans le grave (H2 > H1) : vérifier la sous-octave
    def level(fq):
        w = (f > fq * 0.97) & (f < fq * 1.03)
        return S[w].max() if w.any() else 0
    if f0 / 2 > 230 and level(f0 / 2) > 0.1 * level(f0):
        f0 /= 2
    return int(round(69 + 12 * np.log2(f0 / 440)))


def harmonic_frames(s, sr, f0, win=4096, hop=1024):
    """Amplitude de chaque harmonique, trame par trame, et énergie entre les harmoniques."""
    w = np.hanning(win)
    f = np.fft.rfftfreq(win, 1 / sr)
    df = f[1]
    amps, noise_bands = [], []
    edges = [(500, 2000), (2000, 5000), (5000, 10000)]
    for i in range(0, len(s) - win, hop):
        S = np.abs(np.fft.rfft(s[i:i + win] * w)) * 2 / w.sum()
        a = []
        harm_mask = np.zeros_like(S, dtype=bool)
        for k in range(1, NH + 1):
            fk = k * f0
            if fk > sr / 2 - 500:
                a.append(0.0)
                continue
            lo, hi = int((fk * 0.97) / df), int((fk * 1.03) / df) + 1
            a.append(S[lo:hi].max())
        for k in range(1, int((sr / 2) / f0) + 1):
            fk = k * f0
            lo, hi = int((fk - max(60, f0 * 0.12)) / df), int((fk + max(60, f0 * 0.12)) / df) + 1
            harm_mask[max(lo, 0):hi] = True
        nb = []
        for lo_f, hi_f in edges:
            m = (f >= lo_f) & (f < hi_f) & ~harm_mask
            # densité de bruit moyenne (amplitude RMS par bin)
            nb.append(np.sqrt(np.mean(S[m] ** 2)) if m.any() else 0.0)
        amps.append(a)
        noise_bands.append(nb)
    return np.array(amps), np.array(noise_bands)


def analyze_note(s, sr, midi, vib):
    expect = 440 * 2 ** ((midi - 69) / 12)
    # partie tenue : de 30 % à 75 % de la note
    n = len(s)
    sus = s[int(0.3 * n):int(0.75 * n)]
    f0 = f0_estimate(sus, sr, expect)
    amps, nb = harmonic_frames(sus, sr, f0)
    if len(amps) < 4:
        return None
    a_mean = np.sqrt(np.mean(amps ** 2, axis=0))
    h_db = 20 * np.log10(a_mean / a_mean[0] + 1e-9)
    nb_db = 20 * np.log10(np.sqrt(np.mean(nb ** 2, axis=0)) / a_mean[0] + 1e-9)
    # fluctuations des harmoniques (dB, écart-type) sur la tenue
    with np.errstate(divide='ignore'):
        a_db = 20 * np.log10(amps[:, :4] + 1e-9)
    # écart à une moyenne glissante de 15 trames (~350 ms), bords exclus
    shimmer = []
    for k in range(4):
        col = a_db[:, k]
        if len(col) < 20:
            shimmer.append(0.0)
            continue
        smooth = np.convolve(col, np.ones(15) / 15, 'valid')
        shimmer.append(float(np.std(col[7:7 + len(smooth)] - smooth)))

    # attaque : temps de 10 % à 90 % de l'amplitude tenue, pour l'enveloppe globale et H1..H3
    hop = 256
    att = s[:int(min(n, 0.6 * sr))]
    env = np.array([np.sqrt(np.mean(att[i:i + 512] ** 2)) for i in range(0, len(att) - 512, hop)])
    steady = np.sqrt(np.mean(sus ** 2))
    def rise(e, ref):
        i10 = np.argmax(e > 0.1 * ref)
        i90 = np.argmax(e > 0.9 * ref)
        return float((i90 - i10) * hop / sr) if i90 > i10 else None
    t_rise = rise(env, steady)
    # par harmonique, trames de 1024 (23 ms) pour la résolution
    win = 2048
    hh = []
    for i in range(0, len(att) - win, hop):
        S = np.abs(np.fft.rfft(att[i:i + win] * np.hanning(win))) * 2 / np.hanning(win).sum()
        fr = np.fft.rfftfreq(win, 1 / sr)
        row = []
        for k in (1, 2, 3):
            m = (fr > k * f0 * 0.94) & (fr < k * f0 * 1.06)
            row.append(S[m].max() if m.any() else 0)
        hh.append(row)
    hh = np.array(hh)
    h_rise = [rise(hh[:, k], a_mean[k]) for k in range(3)] if len(hh) else [None] * 3
    # souffle à l'attaque : bruit 2–10 kHz dans les 40 premières ms vs tenue
    first = s[:int(0.04 * sr)]
    def hf(z):
        Z = np.abs(np.fft.rfft(z * np.hanning(len(z)))) ** 2
        fz = np.fft.rfftfreq(len(z), 1 / sr)
        return Z[(fz > 2000) & (fz < 10000)].sum() / len(z)
    onset_noise = 10 * np.log10((hf(first) + 1e-15) / (hf(sus[:len(first)]) + 1e-15))

    # suivi fin de la hauteur et de l'amplitude (vibrato, dérive)
    win, hop2 = 2048, 441  # 10 ms
    track_f, track_a = [], []
    for i in range(0, len(sus) - win, hop2):
        seg = sus[i:i + win]
        N = 1 << 14
        S = np.abs(np.fft.rfft(np.pad(seg * np.hanning(win), (0, N - win))))
        fr = np.fft.rfftfreq(N, 1 / sr)
        m = (fr > f0 * 0.9) & (fr < f0 * 1.1)
        k = int(np.argmax(S * m))
        if k < 1:
            continue
        a_, b_, c_ = np.log(S[k - 1:k + 2] + 1e-12)
        kk = k + 0.5 * (a_ - c_) / (a_ - 2 * b_ + c_)
        track_f.append(kk * sr / N)
        track_a.append(np.sqrt(np.mean(seg ** 2)))
    tf = 1200 * np.log2(np.clip(np.array(track_f), 1, None) / f0)
    tf = tf[np.abs(tf - np.median(tf)) < 100]
    ta = 20 * np.log10(np.array(track_a) / np.mean(track_a))
    out = {
        'midi': midi, 'f0': float(f0), 'cents_off': float(1200 * np.log2(f0 / expect)),
        'harm_db': [float(v) for v in h_db],
        'noise_db': [float(v) for v in nb_db],  # bandes 0.5–2k, 2–5k, 5–10k, relatif à H1 (par bin)
        'shimmer_db': shimmer,
        'rise_s': t_rise, 'harm_rise_s': h_rise, 'onset_noise_db': float(onset_noise),
        'pitch_std_cents': float(np.std(tf)), 'amp_std_db': float(np.std(ta)),
        'dur_s': n / sr,
    }
    if vib:
        fs = 1 / (hop2 / sr)
        def peak(x):
            x = x - np.mean(x)
            N = 4096
            X = np.abs(np.fft.rfft(x * np.hanning(len(x)), N))
            fr = np.fft.rfftfreq(N, 1 / fs)
            m = (fr > 3) & (fr < 9)
            k = np.argmax(X * m)
            return float(fr[k])
        out['vib_rate_hz'] = peak(tf)
        out['vib_rate_amp_hz'] = peak(ta)
        out['vib_depth_cents'] = float(np.std(tf) * np.sqrt(2))  # amplitude crête d'un sinus
        out['vib_depth_db'] = float(np.std(ta) * np.sqrt(2))
    return out


def main():
    d, outp = sys.argv[1], sys.argv[2]
    res = []
    for fn in sorted(os.listdir(d)):
        p = parse_name(fn)
        if not p:
            continue
        vib, dyn, lo, hi = p
        x, sr = read_wav(os.path.join(d, fn))
        segs, _, _ = segments(x, sr)
        expected = hi - lo + 1
        if len(segs) != expected:
            print(f'{fn}: {len(segs)} notes trouvées, {expected} attendues', file=sys.stderr)
        for a, b in segs:
            midi = detect_midi(x[a:b], sr)
            if not (lo - 2 <= midi <= hi + 2):
                print(f'{fn}: note {midi} hors plage, ignorée', file=sys.stderr)
                continue
            r = analyze_note(x[a:b], sr, midi, vib == 'vib')
            if r:
                r.update({'file': fn, 'vib': vib, 'dyn': dyn})
                res.append(r)
    json.dump(res, open(outp, 'w'), indent=1)
    print(f'{len(res)} notes analysées -> {outp}', file=sys.stderr)


if __name__ == '__main__':
    main()
