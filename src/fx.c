/* fx.c — effets appliqués sur des buffers entiers. */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

void fx_lowpass(Buffer *b, float hz)
{
    SVF l = { 0 }, r = { 0 };
    for (size_t i = 0; i < b->len; i++) {
        b->l[i] = svf(&l, b->l[i], hz, 0.29f).lp;
        b->r[i] = svf(&r, b->r[i], hz, 0.29f).lp;
    }
}

void fx_highpass(Buffer *b, float hz)
{
    SVF l = { 0 }, r = { 0 };
    for (size_t i = 0; i < b->len; i++) {
        b->l[i] = svf(&l, b->l[i], hz, 0.29f).hp;
        b->r[i] = svf(&r, b->r[i], hz, 0.29f).hp;
    }
}

/* ---------- Delay ping-pong ---------- */

void fx_delay(Buffer *b, double sec_l, double sec_r, float feedback, float mix, float damp_hz)
{
    size_t nl = (size_t)(sec_l * SR), nr = (size_t)(sec_r * SR);
    if (nl < 1) nl = 1;
    if (nr < 1) nr = 1;
    float *dl = calloc(nl, sizeof(float));
    float *dr = calloc(nr, sizeof(float));
    size_t il = 0, ir = 0;
    float lpl = 0.0f, lpr = 0.0f;
    float a = 1.0f - expf(-2.0f * (float)PI * damp_hz / SR);

    for (size_t i = 0; i < b->len; i++) {
        float yl = dl[il], yr = dr[ir];
        lpl += a * (yl - lpl);
        lpr += a * (yr - lpr);
        float in = 0.5f * (b->l[i] + b->r[i]);
        dl[il] = in + feedback * lpr; /* la gauche nourrit la droite, et inversement */
        dr[ir] = feedback * lpl;
        b->l[i] += mix * yl;
        b->r[i] += mix * yr;
        if (++il >= nl) il = 0;
        if (++ir >= nr) ir = 0;
    }
    free(dl);
    free(dr);
}

/* ---------- Réverbe (algorithme Freeverb de Jezar) ---------- */

typedef struct { float *buf; int size, idx; float store; } Comb;
typedef struct { float *buf; int size, idx; } Allpass;

static float comb_run(Comb *c, float x, float fb, float damp)
{
    float y = c->buf[c->idx];
    c->store = y * (1.0f - damp) + c->store * damp;
    c->buf[c->idx] = x + c->store * fb;
    if (++c->idx >= c->size) c->idx = 0;
    return y;
}

static float ap_run(Allpass *a, float x)
{
    float bo = a->buf[a->idx];
    a->buf[a->idx] = x + bo * 0.5f;
    if (++a->idx >= a->size) a->idx = 0;
    return bo - x;
}

void fx_reverb(const Buffer *in, Buffer *out, float room, float damp, float width)
{
    static const int comb_t[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    static const int ap_t[4] = { 556, 441, 341, 225 };
    const int spread = 23;
    Comb cl[8], cr[8];
    Allpass al[4], ar[4];
    for (int k = 0; k < 8; k++) {
        cl[k] = (Comb){ calloc(comb_t[k], sizeof(float)), comb_t[k], 0, 0.0f };
        cr[k] = (Comb){ calloc(comb_t[k] + spread, sizeof(float)), comb_t[k] + spread, 0, 0.0f };
    }
    for (int k = 0; k < 4; k++) {
        al[k] = (Allpass){ calloc(ap_t[k], sizeof(float)), ap_t[k], 0 };
        ar[k] = (Allpass){ calloc(ap_t[k] + spread, sizeof(float)), ap_t[k] + spread, 0 };
    }
    float fb = room * 0.28f + 0.7f;
    float dmp = damp * 0.4f;
    float wet1 = width * 0.5f + 0.5f, wet2 = (1.0f - width) * 0.5f;
    size_t n = in->len < out->len ? in->len : out->len;

    for (size_t i = 0; i < n; i++) {
        float x = (in->l[i] + in->r[i]) * 0.015f;
        float ol = 0.0f, or_ = 0.0f;
        for (int k = 0; k < 8; k++) {
            ol += comb_run(&cl[k], x, fb, dmp);
            or_ += comb_run(&cr[k], x, fb, dmp);
        }
        for (int k = 0; k < 4; k++) {
            ol = ap_run(&al[k], ol);
            or_ = ap_run(&ar[k], or_);
        }
        out->l[i] += 3.0f * (ol * wet1 + or_ * wet2);
        out->r[i] += 3.0f * (or_ * wet1 + ol * wet2);
    }
    for (int k = 0; k < 8; k++) { free(cl[k].buf); free(cr[k].buf); }
    for (int k = 0; k < 4; k++) { free(al[k].buf); free(ar[k].buf); }
}

/* ---------- Réverbe à convolution (salle synthétique) ----------
 *
 * Freeverb (ci-dessus) a peu de modes, très étroits : sur un souffle bref
 * (l'attaque d'une flûte) sa queue « chante » sur des fréquences discrètes,
 * d'où un chuintement métallique. Ici la réponse impulsionnelle est un
 * bruit gaussien (densité d'échos maximale dès le départ), gauche et droite
 * indépendantes, dont chaque fréquence décroît exponentiellement avec son
 * propre temps de réverbération : rt60 aux médiums, un peu plus au grave,
 * de moins en moins à l'aigu (absorption des parois et de l'air, coupure
 * douce à hf Hz). Elle est fabriquée par synthèse spectrale (trames de
 * phases aléatoires, fenêtre de Hann, recouvrement 4x), puis convoluée par
 * FFT (recouvrement-addition ; G et D en un seul passage complexe). */

static void fft(double *re, double *im, int n, int inverse)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double a = 2.0 * PI / len * (inverse ? 1.0 : -1.0);
        double wr = cos(a), wi = sin(a);
        for (int i = 0; i < n; i += len) {
            double cr = 1.0, ci = 0.0;
            for (int k = 0; k < len / 2; k++) {
                int p = i + k, q = p + len / 2;
                double xr = re[q] * cr - im[q] * ci;
                double xi = re[q] * ci + im[q] * cr;
                re[q] = re[p] - xr; im[q] = im[p] - xi;
                re[p] += xr;        im[p] += xi;
                double t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
    if (inverse)
        for (int i = 0; i < n; i++) { re[i] /= n; im[i] /= n; }
}

static uint32_t hall_rng;
static double hall_gauss(void)
{
    double u, v;
    do {
        hall_rng ^= hall_rng << 13; hall_rng ^= hall_rng >> 17; hall_rng ^= hall_rng << 5;
        u = (hall_rng + 0.5) / 4294967296.0;
        hall_rng ^= hall_rng << 13; hall_rng ^= hall_rng >> 17; hall_rng ^= hall_rng << 5;
        v = (hall_rng + 0.5) / 4294967296.0;
    } while (u <= 0.0);
    return sqrt(-2.0 * log(u)) * cos(2.0 * PI * v);
}

/* Temps de réverbération à la fréquence f. */
static double hall_rt(double f, double rt60, double hf)
{
    return rt60 * (1.0 + 0.25 / (1.0 + (f / 200.0) * (f / 200.0))) / (1.0 + (f / hf) * (f / hf));
}

/* Réponse impulsionnelle d'un canal, énergie normalisée à 1. */
static void hall_ir(double *h, int len, double rt60, double hf)
{
    enum { NF = 1024, HOP = NF / 4 };
    double re[NF], im[NF], win[NF];
    for (int i = 0; i < NF; i++) win[i] = 0.5 - 0.5 * cos(2.0 * PI * i / NF);
    for (int i = 0; i < len; i++) h[i] = 0.0;
    for (int m = 0; m * HOP - NF / 2 < len; m++) {
        double tc = (double)m * HOP / SR;
        for (int k = 0; k <= NF / 2; k++) {
            double f = (double)k * SR / NF;
            double a = exp(-6.907755 * tc / hall_rt(f, rt60, hf));
            re[k] = a * hall_gauss();
            im[k] = (k == 0 || k == NF / 2) ? 0.0 : a * hall_gauss();
        }
        for (int k = 1; k < NF / 2; k++) { re[NF - k] = re[k]; im[NF - k] = -im[k]; }
        fft(re, im, NF, 1);
        int o = m * HOP - NF / 2;
        for (int i = 0; i < NF; i++)
            if (o + i >= 0 && o + i < len) h[o + i] += re[i] * win[i];
    }
    /* montée progressive du champ diffus (~20 ms), puis énergie unité */
    double e = 0.0;
    for (int i = 0; i < len; i++) {
        double t = (double)i / SR;
        h[i] *= 1.0 - exp(-t / 0.02);
        e += h[i] * h[i];
    }
    e = 1.0 / sqrt(e);
    for (int i = 0; i < len; i++) h[i] *= e;
}

void fx_hall(const Buffer *in, Buffer *out, float rt60, float hf, uint32_t seed)
{
    hall_rng = seed ? seed : 1u;
    int len = (int)(1.3 * rt60 * SR);          /* ~78 dB de décroissance aux médiums */
    int N = 1;
    while (N < 2 * len) N <<= 1;
    int B = N - len + 1;                        /* échantillons d'entrée par bloc */
    double *hr = malloc(sizeof(double) * N), *hi = malloc(sizeof(double) * N);
    double *xr = malloc(sizeof(double) * N), *xi = malloc(sizeof(double) * N);
    double *tmp = malloc(sizeof(double) * len);
    for (int i = 0; i < N; i++) hr[i] = hi[i] = 0.0;
    hall_ir(tmp, len, rt60, hf);
    for (int i = 0; i < len; i++) hr[i] = tmp[i];
    hall_ir(tmp, len, rt60, hf);
    for (int i = 0; i < len; i++) hi[i] = tmp[i];
    fft(hr, hi, N, 0);                          /* H = FFT(h_gauche + i h_droite) */

    size_t n = in->len < out->len ? in->len : out->len;
    for (size_t s = 0; s < n; s += (size_t)B) {
        for (int i = 0; i < N; i++) {
            size_t j = s + (size_t)i;
            xr[i] = (i < B && j < n) ? 0.5 * (in->l[j] + in->r[j]) : 0.0;
            xi[i] = 0.0;
        }
        fft(xr, xi, N, 0);
        for (int i = 0; i < N; i++) {
            double a = xr[i] * hr[i] - xi[i] * hi[i];
            double b = xr[i] * hi[i] + xi[i] * hr[i];
            xr[i] = a; xi[i] = b;
        }
        fft(xr, xi, N, 1);
        for (int i = 0; i < N && s + (size_t)i < out->len; i++) {
            out->l[s + i] += (float)xr[i];
            out->r[s + i] += (float)xi[i];
        }
    }
    free(hr); free(hi); free(xr); free(xi); free(tmp);
}

/* ---------- Sidechain ---------- */

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

void fx_duck(Buffer *b, const double *kick_beats, int n, float depth, double release_sec)
{
    double *k = malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
    for (int i = 0; i < n; i++) k[i] = beat_sec(kick_beats[i]);
    qsort(k, (size_t)n, sizeof(double), cmp_double);

    int ki = 0;
    double last = -1e9;
    const double att = 0.004;
    for (size_t i = 0; i < b->len; i++) {
        double t = (double)i / SR;
        while (ki < n && k[ki] <= t) last = k[ki++];
        double dt = t - last;
        double shape = dt < att ? dt / att : exp(-(dt - att) / release_sec);
        float g = 1.0f - depth * (float)shape;
        b->l[i] *= g;
        b->r[i] *= g;
    }
    free(k);
}

/* ---------- Fondu / mastering ---------- */

void fx_fade_out(Buffer *b, size_t start, size_t end)
{
    for (size_t i = start; i < b->len; i++) {
        float g = 0.0f;
        if (i < end) {
            float x = 1.0f - (float)(i - start) / (float)(end - start);
            g = x * x;
        }
        b->l[i] *= g;
        b->r[i] *= g;
    }
}

void fx_master(Buffer *b, float target_rms, float ceiling)
{
    /* nettoyage des infra-basses inaudibles qui mangent de la marge */
    fx_highpass(b, 28.0f);

    float rms = buf_rms(b);
    if (rms <= 0.0f) return;
    float g = target_rms / rms;
    for (size_t i = 0; i < b->len; i++) {
        b->l[i] = tanhf(b->l[i] * g);
        b->r[i] = tanhf(b->r[i] * g);
    }
    float p = buf_peak(b);
    if (p > 0.0f) {
        float s = ceiling / p;
        for (size_t i = 0; i < b->len; i++) {
            b->l[i] *= s;
            b->r[i] *= s;
        }
    }
}

/* ---------- Destruction ---------- */

void fx_drive(Buffer *b, float drive, float mix)
{
    float norm = 1.0f / tanhf(drive);
    for (size_t i = 0; i < b->len; i++) {
        b->l[i] += mix * (tanhf(b->l[i] * drive) * norm - b->l[i]);
        b->r[i] += mix * (tanhf(b->r[i] * drive) * norm - b->r[i]);
    }
}

void fx_crush(Buffer *b, size_t start, size_t end, int bits, int hold)
{
    if (end > b->len) end = b->len;
    float q = (float)(1 << (bits - 1));
    float hl = 0.0f, hr = 0.0f;
    for (size_t i = start; i < end; i++) {
        if ((i - start) % (size_t)hold == 0) {
            hl = roundf(b->l[i] * q) / q;
            hr = roundf(b->r[i] * q) / q;
        }
        b->l[i] = hl;
        b->r[i] = hr;
    }
}

void fx_tapestop(Buffer *b, size_t start, size_t len)
{
    if (start >= b->len) return;
    if (start + len > b->len) len = b->len - start;
    float *cl = malloc(sizeof(float) * len), *cr = malloc(sizeof(float) * len);
    for (size_t i = 0; i < len; i++) {
        cl[i] = b->l[start + i];
        cr[i] = b->r[start + i];
    }
    double pos = 0.0;
    for (size_t i = 0; i < len; i++) {
        double x = (double)i / (double)len;
        double speed = (1.0 - x) * (1.0 - x);
        size_t k = (size_t)pos;
        float fr = (float)(pos - (double)k);
        float l = 0.0f, r = 0.0f;
        if (k + 1 < len) {
            l = cl[k] + fr * (cl[k + 1] - cl[k]);
            r = cr[k] + fr * (cr[k + 1] - cr[k]);
        }
        float g = x > 0.9 ? (float)((1.0 - x) / 0.1) : 1.0f;
        b->l[start + i] = l * g;
        b->r[start + i] = r * g;
        pos += speed;
    }
    free(cl);
    free(cr);
}

void fx_normalize(Buffer *b, float peak)
{
    float p = buf_peak(b);
    if (p <= 0.0f) return;
    float g = peak / p;
    for (size_t i = 0; i < b->len; i++) {
        b->l[i] *= g;
        b->r[i] *= g;
    }
}
