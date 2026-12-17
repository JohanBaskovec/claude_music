/*
 * jazz.c — section rythmique acoustique : contrebasse en pizzicato et batterie aux baguettes.
 *
 * Tout est synthétisé (aucun échantillon) :
 *   - contrebasse : corde pincée en partiels (légère inharmonicité, position du pincement,
 *     partiels aigus qui s'éteignent plus vite, petite montée de hauteur à l'attaque),
 *     « toc » du doigt et mode d'air de la caisse ;
 *   - cymbales : une cymbale = un jeu fixe de quelques centaines de modes inharmoniques
 *     (résonateurs amortis), chaque coup les excite autrement ; les modes aigus « s'ouvrent »
 *     en quelques ms (le lavis qui suit le « ping »), plus le claquement de la baguette ;
 *   - caisse claire : modes d'une membrane circulaire + timbre (bruit filtré) ;
 *   - grosse caisse : membrane grave dont la hauteur retombe, plus la batte.
 * Temps en secondes (le swing est calculé par l'appelant).
 */
#include "synth.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static uint32_t jrng = 0x6A09E667u;
void jazz_seed(uint32_t s) { jrng = s ? s : 1u; }
static double jr(void) /* uniforme [-1, 1) */
{
    jrng ^= jrng << 13; jrng ^= jrng >> 17; jrng ^= jrng << 5;
    return jrng * (2.0 / 4294967296.0) - 1.0;
}
static double jg(void) { return (jr() + jr() + jr()); } /* ~gaussien, écart-type 1 */

static void put(Buffer *b, long i, float v, float pan)
{
    if (i >= 0 && (size_t)i < b->len) {
        b->l[i] += v * pan_l(pan);
        b->r[i] += v * pan_r(pan);
    }
}

/* ---------------------------------------------------------------- contrebasse ---- */

#define BASS_K 40

void jazz_bass(Buffer *b, double t, double dur, double midi, float vel, float pan)
{
    const double f0 = 440.0 * pow(2.0, (midi - 69.0) / 12.0);
    int K = (int)(4200.0 / f0);
    if (K > BASS_K) K = BASS_K;
    if (K < 1) K = 1;
    const double inh = 0.00012, beta = 0.21 + 0.03 * jr(); /* pincé près de la touche */
    double fk[BASS_K], g[BASS_K], m[BASS_K], c[BASS_K], s[BASS_K], norm = 0.0;
    const double bright = 1100.0 + 1500.0 * vel; /* pincer fort éclaircit */
    const double tau1 = 1.4 * pow(55.0 / f0, 0.25);
    for (int k = 0; k < K; k++) {
        int h = k + 1;
        fk[k] = h * f0 * sqrt(1.0 + inh * h * h);
        double a = fabs(sin(PI * h * beta)) / pow(h, 1.25);
        a /= 1.0 + pow(fk[k] / bright, 2.0);
        g[k] = a;
        norm += a * a;
        double tau = tau1 / (1.0 + fk[k] / 300.0);
        m[k] = exp(-1.0 / (tau * SR));
        c[k] = 1.0; s[k] = 0.0; /* phaseur : part de zéro (sinus) */
    }
    norm = 1.0 / sqrt(norm);
    const double rel = 0.03;
    const long i0 = (long)(t * SR), n = (long)((dur + 8.0 * rel) * SR);
    double cw[BASS_K], sw[BASS_K];
    SVF th = { 0 };
    double knock_c = 1.0, knock_s = 0.0;
    const double kw = 2.0 * PI * (98.0 + 4.0 * jr()) / SR, kmul = exp(-1.0 / (0.07 * SR));
    double knock_g = 1.0;
    for (long j = 0; j < n; j++) {
        double tt = (double)j / SR;
        if ((j & 31) == 0) {
            /* la corde monte un peu au moment du pincement, puis se pose */
            double glide = 1.0 + 0.006 * exp(-tt / 0.035);
            for (int k = 0; k < K; k++) {
                double w = 2.0 * PI * fk[k] * glide / SR;
                cw[k] = cos(w); sw[k] = sin(w);
                double r = 1.0 / sqrt(c[k] * c[k] + s[k] * s[k]);
                c[k] *= r; s[k] *= r;
            }
        }
        double y = 0.0;
        for (int k = 0; k < K; k++) {
            double nc = c[k] * cw[k] - s[k] * sw[k];
            s[k] = c[k] * sw[k] + s[k] * cw[k];
            c[k] = nc;
            y += g[k] * s[k];
            g[k] *= m[k];
        }
        y *= norm;
        /* attaque : le doigt quitte la corde en ~2 ms ; un peu plus de « punch » au début */
        double atk = (1.0 - exp(-tt / 0.0018)) * (0.75 + 0.25 * exp(-tt / 0.08));
        double env = tt < dur ? 1.0 : exp(-(tt - dur) / rel);
        /* le toc du doigt et la caisse qui répond */
        double thump = svf(&th, (float)jr(), 320.0f, 0.2f).lp * exp(-tt / 0.010) * 0.9;
        double nc = knock_c * cos(kw) - knock_s * sin(kw);
        knock_s = knock_c * sin(kw) + knock_s * cos(kw);
        knock_c = nc;
        double knock = knock_s * knock_g * 0.25;
        knock_g *= kmul;
        double v = (y * atk + (thump + knock) * vel) * env;
        v = tanh(1.6 * v) / 1.6; /* un peu de grain de corde */
        put(b, i0 + j, (float)(v * vel * 0.6), pan);
    }
}

/* ---------------------------------------------------------------- cymbales ---- */

typedef struct {
    int nmodes, nvar, len;
    float gain;
    float *l, *r; /* nvar variantes stéréo, len échantillons chacune */
    float *tick_l, *tick_r;
} Cymbal;

static Cymbal ride_c, crash_c, hat_c;

/* Fabrique une cymbale : jeu de modes fixe (même cymbale à chaque coup), variantes = coups
 * différents (excitation et phases). fmin/fmax : étendue des modes ; fpk : pic du spectre ;
 * tau0 : durée de résonance (s) à 1 kHz ; rise : ouverture des modes aigus (s). */
static void cymbal_build(Cymbal *cy, uint32_t seed, int nmodes, double flo, double fhi, double fpk,
                         double tau0, double tau_exp, double rise, double secs, double pan, double width,
                         double tick, int nvar)
{
    uint32_t save = jrng;
    jrng = seed;
    double *f = malloc(sizeof(double) * nmodes), *tau = malloc(sizeof(double) * nmodes);
    double *a = malloc(sizeof(double) * nmodes), *p = malloc(sizeof(double) * nmodes);
    for (int i = 0; i < nmodes; i++) {
        double u = (jr() + 1.0) * 0.5;
        f[i] = flo * pow(fhi / flo, u);
        double oct = log2(f[i] / fpk);
        double db = oct < 0 ? 5.0 * oct : -4.0 * oct; /* +5 dB/oct jusqu'au pic, -4 après */
        a[i] = pow(10.0, (db + 4.0 * jg()) / 20.0);
        tau[i] = fmin(fmax(tau0 * pow(1000.0 / f[i], tau_exp), 0.02), 8.0);
        p[i] = fmin(fmax(pan + width * jr(), -1.0), 1.0);
    }
    cy->nmodes = nmodes; cy->nvar = nvar; cy->len = (int)(secs * SR); cy->gain = 1.0f;
    cy->l = calloc((size_t)nvar * cy->len, sizeof(float));
    cy->r = calloc((size_t)nvar * cy->len, sizeof(float));
    cy->tick_l = calloc((size_t)nvar * cy->len, sizeof(float));
    cy->tick_r = calloc((size_t)nvar * cy->len, sizeof(float));
    double norm = 0.0;
    for (int i = 0; i < nmodes; i++) norm += a[i] * a[i];
    norm = 1.0 / sqrt(norm);
    for (int v = 0; v < nvar; v++) {
        float *L = cy->l + (size_t)v * cy->len, *R = cy->r + (size_t)v * cy->len;
        for (int i = 0; i < nmodes; i++) {
            double w = 2.0 * PI * f[i] / SR, r = exp(-1.0 / (tau[i] * SR));
            double amp = a[i] * norm * (1.0 + 0.35 * jg() * 0.6), ph = PI * jr();
            /* résonateur amorti : y[n] = 2 r cos(w) y[n-1] - r² y[n-2] */
            double y1 = r * sin(ph - w), y2 = r * r * sin(ph - 2.0 * w), k2 = 2.0 * r * cos(w), rr = r * r;
            double ri = f[i] > 3000.0 ? rise * (f[i] - 3000.0) / 9000.0 : 0.0;
            double gl = pan_l((float)p[i]), gr = pan_r((float)p[i]);
            double d = ri > 0.0 ? 1.0 : 0.0, dm = ri > 0.0 ? exp(-1.0 / (ri * SR)) : 0.0;
            for (int j = 0; j < cy->len; j++) {
                double y = k2 * y1 - rr * y2;
                y2 = y1; y1 = y;
                double o = y * amp * (1.0 - d);
                d *= dm;
                L[j] += (float)(o * gl);
                R[j] += (float)(o * gr);
            }
        }
        /* fin propre */
        int fade = (int)(0.3 * SR);
        for (int j = cy->len - fade; j < cy->len; j++) {
            float g = (float)(cy->len - j) / fade;
            L[j] *= g; R[j] *= g;
        }
        /* claquement de la baguette : bruit aigu de 2 à 4 ms */
        float *TL = cy->tick_l + (size_t)v * cy->len, *TR = cy->tick_r + (size_t)v * cy->len;
        SVF hp = { 0 }, lp = { 0 };
        int tn = (int)(0.03 * SR);
        for (int j = 0; j < tn && j < cy->len; j++) {
            double tt = (double)j / SR;
            double x = svf(&lp, svf(&hp, (float)jr(), 2500.0f, 0.3f).hp, 11000.0f, 0.2f).lp;
            double o = x * exp(-tt / 0.0025) * tick;
            TL[j] += (float)(o * pan_l((float)pan));
            TR[j] += (float)(o * pan_r((float)pan));
        }
    }
    free(f); free(tau); free(a); free(p);
    jrng = save;
}

static void cymbal_hit(Buffer *b, const Cymbal *cy, double t, float vel, double bright)
{
    int v = (int)((jr() + 1.0) * 0.5 * cy->nvar);
    if (v >= cy->nvar) v = cy->nvar - 1;
    const float *L = cy->l + (size_t)v * cy->len, *R = cy->r + (size_t)v * cy->len;
    const float *TL = cy->tick_l + (size_t)v * cy->len, *TR = cy->tick_r + (size_t)v * cy->len;
    long i0 = (long)(t * SR);
    /* frappé fort : plus d'aigu (un passe-haut doux mélangé), et le claquement suit vel² */
    double gt = vel * vel * bright;
    vel *= cy->gain;
    gt *= cy->gain;
    SVF hl = { 0 }, hr = { 0 };
    for (int j = 0; j < cy->len; j++) {
        long i = i0 + j;
        if (i < 0 || (size_t)i >= b->len) continue;
        float l = L[j], r = R[j];
        float l2 = svf(&hl, l, 4000.0f, 0.29f).hp, r2 = svf(&hr, r, 4000.0f, 0.29f).hp;
        b->l[i] += vel * (0.75f * l + 0.25f * (float)(vel * 2.0) * l2) + (float)gt * TL[j];
        b->r[i] += vel * (0.75f * r + 0.25f * (float)(vel * 2.0) * r2) + (float)gt * TR[j];
    }
}

void jazz_drums_init(void)
{
    if (ride_c.l) return;
    /* ride 20" : modes de 350 Hz à 15 kHz, pic vers 3,5 kHz, longue résonance */
    cymbal_build(&ride_c, 0xA11CE5u, 220, 350.0, 15000.0, 3500.0, 3.2, 0.55, 0.010, 4.5, 0.35, 0.25, 0.5, 6);
    /* crash 17" : plus claire, plus courte, lavis plus large */
    cymbal_build(&crash_c, 0xC0FFEEu, 200, 300.0, 16000.0, 5000.0, 2.2, 0.45, 0.018, 4.5, -0.4, 0.35, 0.6, 3);
    /* charleston fermée : les deux cymbales se plaquent, presque pas de résonance */
    cymbal_build(&hat_c, 0x5EED5u, 90, 450.0, 15000.0, 6000.0, 0.045, 0.2, 0.003, 0.3, -0.35, 0.1, 0.3, 4);
    /* équilibre du kit (mesuré en LUFS, motif de jeu typique) : la ride au niveau de la
     * contrebasse qui marche, la charleston ~10 dB dessous, la caisse claire qui commente
     * ~8 dB dessous, la grosse caisse « plume » à peine audible */
    ride_c.gain = 0.14f;
    crash_c.gain = 0.2f;
    hat_c.gain = 0.5f;
}

void jazz_ride(Buffer *b, double t, float vel) { cymbal_hit(b, &ride_c, t, vel, 1.0); }
void jazz_crash(Buffer *b, double t, float vel) { cymbal_hit(b, &crash_c, t, vel, 0.8); }

/* charleston au pied : le « tchic » des deux cymbales qui se referment */
void jazz_hat_foot(Buffer *b, double t, float vel)
{
    cymbal_hit(b, &hat_c, t, vel * 0.8f, 0.2);
    long i0 = (long)(t * SR);
    SVF bp = { 0 }, lp = { 0 };
    for (int j = 0; j < (int)(0.06 * SR); j++) {
        double tt = (double)j / SR;
        double chick = svf(&bp, (float)jr(), 3200.0f, 0.55f).bp * exp(-tt / 0.012) * 0.35;
        double thud = svf(&lp, (float)jr(), 400.0f, 0.3f).lp * exp(-tt / 0.008) * 0.5;
        double e = 1.0 - exp(-tt / 0.0015);
        put(b, i0 + j, (float)((chick + thud) * e * vel * 0.5), -0.35f);
    }
}

/* ---------------------------------------------------------------- fûts ---- */

void jazz_snare(Buffer *b, double t, float vel)
{
    static const double ratio[6] = { 1.0, 1.59, 2.14, 2.30, 2.65, 2.92 };
    static const double amp[6] = { 1.0, 0.55, 0.45, 0.3, 0.28, 0.22 };
    static const double tau[6] = { 0.11, 0.07, 0.05, 0.045, 0.04, 0.035 };
    const double f1 = 205.0 * (1.0 + 0.015 * jr());
    double ph[6] = { 0 };
    const long i0 = (long)(t * SR), n = (long)(0.45 * SR);
    SVF w1 = { 0 }, w2 = { 0 }, ck = { 0 };
    const double wire = 0.55 + 0.45 * vel, wtau = 0.07 + 0.08 * vel;
    for (long j = 0; j < n; j++) {
        double tt = (double)j / SR;
        double bump = 1.0 + 0.04 * exp(-tt / 0.012);
        double head = 0.0;
        for (int k = 0; k < 6; k++) {
            ph[k] += f1 * ratio[k] * bump / SR;
            head += amp[k] * sin(2.0 * PI * ph[k]) * exp(-tt / tau[k]);
        }
        double nz = jr();
        double wires = svf(&w2, svf(&w1, (float)nz, 1800.0f, 0.2f).hp, 7500.0f, 0.2f).lp;
        double we = (1.0 - exp(-tt / 0.002)) * exp(-tt / wtau);
        double click = svf(&ck, (float)nz, 3000.0f, 0.2f).hp * exp(-tt / 0.0012);
        double v = head * 0.45 * (1.0 - exp(-tt / 0.0008)) + wires * we * wire * 1.1 + click * 0.5;
        put(b, i0 + j, (float)(v * vel * 0.8), -0.05f);
    }
}

void jazz_kick(Buffer *b, double t, float vel)
{
    const long i0 = (long)(t * SR), n = (long)(0.5 * SR);
    double ph = 0.0, ph2 = 0.0;
    SVF bt = { 0 };
    for (long j = 0; j < n; j++) {
        double tt = (double)j / SR;
        double f = 62.0 + 22.0 * exp(-tt / 0.02);
        ph += f / SR; ph2 += 1.59 * f / SR;
        double body = sin(2.0 * PI * ph) * exp(-tt / 0.17) + 0.3 * sin(2.0 * PI * ph2) * exp(-tt / 0.06);
        double beater = svf(&bt, (float)jr(), 1800.0f, 0.2f).lp * exp(-tt / 0.004);
        double v = body * (1.0 - exp(-tt / 0.001)) + beater * 0.6;
        put(b, i0 + j, (float)(v * vel * 0.7), 0.0f);
    }
}
