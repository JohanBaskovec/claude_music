#!/usr/bin/env python3
"""
align.py — aligne une partition (JSON de ly2notes.py) sur un enregistrement monophonique.

Essaie plusieurs hypothèses de reprises, garde celle dont les hauteurs collent le mieux,
puis affine chaque début de note. Sortie : JSON des notes avec t_on / t_off (secondes).

Méthode : la partition est jouée à tempo constant par le modèle de flûte (référence dont on
connaît chaque instant), puis alignée sur l'enregistrement (tools/dtw2.c).

Variable TUNE_CENTS : diapason de l'enregistrement (cents / La 440).

Usage : align.py <score.json> <audio.wav> <dossier des exécutables dtw2/render_notes> <sortie.json> <dossier tmp>
"""
import json, os, subprocess, sys
import numpy as np

HOP, WIN = 441, 4096           # 10 ms, 93 ms
M_LO, M_HI = 55, 109           # bandes d'un demi-ton, sol3 .. do#8
# diapason de l'enregistrement, en cents par rapport à La 440 (ex. -115 : La ≈ 412 Hz)
TUNE = float(os.environ.get('TUNE_CENTS', '0'))


def read_wav(p):
    import wave
    w = wave.open(p)
    x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(float) / 32768
    if w.getnchannels() > 1:
        x = x.reshape(-1, w.getnchannels()).mean(axis=1)
    return x, w.getframerate()


def variants(score):
    pos, q = [], 0.0
    for n in score:
        pos.append(q)
        q += n['dur']
    def take(lo, hi):
        return [dict(n, qpos=p) for n, p in zip(score, pos) if lo <= p < hi]
    a1 = take(0, 76)          # partie A + 1re fin
    a2 = take(76, 152)        # partie A + 2de fin (avec la reprise développée)
    b = take(152, 1e9)
    return {
        'sans reprise': take(76, 152) + b,
        'reprise A': a1 + a2 + b,
        'reprises A et B': a1 + a2 + b + b,
    }


def features(x, sr, hop):
    """Spectre en demi-tons, compressé et "blanchi" (on retire le fond de chaque trame)."""
    f = np.fft.rfftfreq(WIN, 1 / sr)
    mid = 69 + 12 * np.log2(np.maximum(f, 1) / 440)
    bins = np.round(mid).astype(int)
    valid = (bins >= M_LO) & (bins < M_HI)
    w = np.hanning(WIN)
    n = (len(x) - WIN) // hop
    out = np.zeros((n, M_HI - M_LO), dtype=np.float32)
    for i in range(n):
        S = np.abs(np.fft.rfft(x[i * hop:i * hop + WIN] * w))
        out[i] = np.bincount(bins[valid] - M_LO, weights=S[valid], minlength=M_HI - M_LO)
    out = np.log1p(1000 * out / (out.max() + 1e-9))
    out = np.maximum(out - np.median(out, axis=1, keepdims=True), 0)
    return out.astype(np.float32)


def leading_silence(x, sr):
    h = int(0.01 * sr)
    n = len(x) // h
    env = np.sqrt(np.mean(x[:n * h].reshape(n, h) ** 2, axis=1))
    thr = env.max() * 10 ** (-35 / 20)
    on = np.nonzero(env > thr)[0]
    return on[0] * 0.01, (on[-1] + 1) * 0.01


def main():
    score_p, wav_p, tools_dir, out_p, tmp = sys.argv[1:6]
    os.makedirs(tmp, exist_ok=True)
    HOP2 = 882  # 20 ms
    x, sr = read_wav(wav_p)
    t0, t1 = leading_silence(x, sr)
    X = features(x, sr, HOP2)
    X.tofile(os.path.join(tmp, 'X.bin'))
    score = json.load(open(score_p))
    results = []
    for name, notes in variants(score).items():
        Q = sum(n['dur'] for n in notes)
        qsec = (t1 - t0) / Q
        q = 0.0
        lines = []
        for n in notes:
            if n['midi'] is not None:
                lines.append(f"{t0 + q * qsec:.4f} {n['dur'] * qsec * 0.97:.4f} {n['midi'] + TUNE / 100:.3f} 0.6 0")
            n['t_ref'] = t0 + q * qsec
            q += n['dur']
        open(os.path.join(tmp, 'ref.txt'), 'w').write('\n'.join(lines) + '\n')
        subprocess.run([os.path.join(tools_dir, 'render_notes'), os.path.join(tmp, 'ref.txt'),
                        os.path.join(tmp, 'ref.wav')], check=True)
        y, _ = read_wav(os.path.join(tmp, 'ref.wav'))
        Y = features(y, sr, HOP2)
        Y.tofile(os.path.join(tmp, 'Y.bin'))
        N, M = len(X), len(Y)
        Wd = int(0.15 * max(N, M))
        r = subprocess.run([os.path.join(tools_dir, 'dtw2'), os.path.join(tmp, 'X.bin'), str(N),
                            os.path.join(tmp, 'Y.bin'), str(M), str(X.shape[1]), str(Wd),
                            os.path.join(tmp, 'path.txt')], capture_output=True, text=True)
        if r.returncode:
            print(f'{name}: échec ({r.stderr.strip()})', file=sys.stderr)
            continue
        cost = float(r.stderr.split(':')[1])
        path = np.loadtxt(os.path.join(tmp, 'path.txt'), dtype=int)
        # pour chaque trame de référence, première trame réelle correspondante
        first_i = np.full(M, -1)
        for i, j in path[::-1]:
            first_i[j] = i
        def to_real(t):
            j = min(max(int(round((t * sr - WIN / 2) / HOP2)), 0), M - 1)
            return (first_i[j] * HOP2 + WIN / 2) / sr
        aligned = []
        for k, n in enumerate(notes):
            t_on = to_real(n['t_ref'])
            t_next = to_real(notes[k + 1]['t_ref']) if k + 1 < len(notes) else t1
            aligned.append(dict(n, t_on=t_on, t_off=t_next))
        print(f'{name:16s} : {len(notes)} notes, coût moyen {cost:.4f}', file=sys.stderr)
        results.append((cost, name, aligned))
    cost, name, aligned = min(results, key=lambda r: r[0])
    print(f'retenu : {name}', file=sys.stderr)
    json.dump({'variant': name, 'cost': cost, 'notes': [n for n in aligned if n['midi'] is not None]},
              open(out_p, 'w'))


if __name__ == '__main__':
    main()
