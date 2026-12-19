/*
 * rapace.c — « Rapace », breakcore / IDM modulaire polyphonique et multi-tempos (Ré mineur).
 *
 * Inspiré par « Former Eagle » (album Your Face, 2015) de Venetian Snares :
 *   - Zéro sample, 100 % C pur, 100 % composé (aucun générateur aléatoire de mélodies ou de rythmes).
 *   - Chaque note possède un grain organique / analogique complexe :
 *       * s_grain_reed  : voix principale à 4 oscillateurs + wavefolder + 3 formants résonants
 *                         + micro-frottement d'archet/souffle + dérive de bande + peigne interne.
 *       * s_oxide_keys  : orgue-cloche sur bande oxydée (6 harmoniques, wow/flutter, grain de bande,
 *                         légère ring-mod à l'attaque, double passe-bande résonant).
 *       * s_comb_harp   : corde pincée Karplus-Strong excitée par bruit métallique + burst FM
 *                         avec dispersion allpass (harmoniques cristallines de cithare/piano préparé).
 *       * s_fold_lead   : lead modulaire hard-sync + wavefolding Chebyshev + FM audio-rate du filtre.
 *       * s_growl_bass  : basse analogique grondante à double pic de formant mobile + sub profond.
 *       * s_tape_choir  : chœur de bande fantomatique à 3 formants vocaux + souffle d'oxyde.
 *   - Batterie breakcore hallucinante, claquante et MÉLODIQUE, 100 % synthétisée (zéro sample) :
 *       * d_kick        : grosse caisse tendue, sèche et lourde (impact + corps + chaleur bande).
 *       * d_snare_snap  : caisse claire ultra-claquante (peau accordée + timbre multi-bande + rim).
 *       * d_comb_snare  : caisse claire breakcore à résonateur en peigne accordé — chante de vraies
 *                         mélodies et arpèges en triples/quadruples-croches !
 *       * d_mel_tom     : tom / tabla modulaire mélodique qui dialogue en contrepoint avec les synthés.
 *       * d_hat_razor   : charleston/ride bronze 8 partiels FM couplés avec choke instantané.
 *       * d_crash_slice : cymbale crash synthétisée (normale ou renversée dans le temps).
 *       * d_ring_perc   : percussion glitch ring-modulée strictement accordée sur la gamme.
 *       * d_drill_run   : cascades breakcore composées (32e/64e/128e) jouant des motifs harmoniques.
 *   - Pas de répétition mécanique, jamais de 4/4, et 6 changements de tempo & métrique en ~2:35 :
 *       I.   L'Envol lent          ( 92 BPM,  7/8 = 3+2+2, Ré mineur)
 *       II.  Serrage               (118 BPM, 11/8 = 3+3+3+2, Ré mineur -> Sib -> Solm -> La7)
 *       III. Vertige breakcore     (156 BPM,  9/8 = 2+2+2+3, Sol mineur + arrêt de bande)
 *       IV.  Chute en demi-temps   ( 78 BPM,  5/4 = 3+2,     Fa majeur / Ré mineur 9)
 *       V.   Batterie chantante    (134 BPM, 13/8 = 3+3+3+4, Ré dorien — batterie soliste !)
 *       VI.  Apothéose des serres  (172 BPM,  7/8 & 5/8,     Ré mineur climax + bitcrush chirurgical)
 *       VII. Coda — Plume brisée   ( 84 -> 64 BPM, 5/8 -> 7/8, ritardando final)
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bus de mixage séparés pour un impact breakcore chirurgical et une polyphonie lisible */
static Buffer b_kick, b_snare, b_meldrum, b_hats;
static Buffer b_bass, b_reed, b_keys, b_harp, b_lead, b_choir;

static double kick_secs[4096];
static int n_kicks;

static inline size_t sec_frame(double s)
{
    return s > 0.0 ? (size_t)(s * SR + 0.5) : 0;
}

static inline void put_pan(Buffer *b, size_t i, float v, float pan)
{
    buf_put(b, i, v * pan_l(pan), v * pan_r(pan));
}

/* Saturation asymétrique organique (ajoute des harmoniques paires façon bande / lampe) */
static inline float warm_sat(float x, float bias)
{
    float y = x + bias;
    float s = y / (1.0f + fabsf(y));
    float b = bias / (1.0f + fabsf(bias));
    return s - b;
}

/* Sidechain temporel en secondes (indépendant des changements de BPM !) */
static void duck_secs(Buffer *b, const double *k_sec, int n, float depth, double rel_sec)
{
    if (n <= 0) return;
    float *env = calloc(b->len, sizeof(float));
    if (!env) return;
    size_t rlen = (size_t)(rel_sec * SR);
    for (int k = 0; k < n; k++) {
        size_t s0 = sec_frame(k_sec[k]);
        for (size_t i = 0; i < rlen && s0 + i < b->len; i++) {
            float d = depth * expf(-4.5f * (float)i / (float)rlen);
            if (d > env[s0 + i]) env[s0 + i] = d;
        }
    }
    for (size_t i = 0; i < b->len; i++) {
        float g = 1.0f - env[i];
        b->l[i] *= g;
        b->r[i] *= g;
    }
    free(env);
}

/* ==================== 8 VOIX DE BATTERIE BREAKCORE MÉLODIQUE (100 % SYNTHÉTISÉES) ==================== */

/* 1. Grosse caisse breakcore tendue, lourde et sèche (impact + sub + léger grain bande) */
static void d_kick(double t_sec, float vel, float f_end, float punch)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(0.26 * SR);
    double ph = 0.0;
    SVF bp = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f_end + (185.0 + 90.0 * punch) * exp(-t * 58.0) + 75.0 * exp(-t * 280.0);
        float body = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 11.5));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        float nz = rnd();
        float beater = svf(&bp, nz, 1850.0f, 0.50f).bp * expf((float)(-t * 240.0)) * (0.42f + 0.25f * punch)
                     + svf(&hp, nz, 4500.0f, 0.25f).hp * expf((float)(-t * 420.0)) * 0.26f;
        float v = tanhf((body * 1.25f + beater) * (1.35f + 0.35f * punch)) * vel * 0.94f;
        if (t < 0.0007) v *= (float)(t / 0.0007);
        buf_put(&b_kick, s0 + i, v, v);
    }
    if (vel > 0.60f && n_kicks < 4096) kick_secs[n_kicks++] = t_sec;
}

/* 2. Caisse claire ultra-claquante (peau accordée + rim métallique + timbre multi-bande sec) */
static void d_snare_snap(double t_sec, float vel, int midi_tune, float wire_len, float pan)
{
    size_t s0 = sec_frame(t_sec);
    double dur = 0.14 + 0.14 * wire_len;
    size_t n = (size_t)(dur * SR);
    double f0 = mtof(midi_tune); /* ex. 50..62 (146..293 Hz) */
    double p1 = 0.0, p2 = 0.0, p3 = 0.0;
    SVF bp1 = { 0 }, bp2 = { 0 }, hp = { 0 }, rimf = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 0.62 * exp(-t * 125.0));
        float shell = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 30.0)) * 0.62f
                    + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 44.0)) * 0.32f
                    + sinf((float)(2.0 * PI * p3)) * expf((float)(-t * 58.0)) * 0.18f;
        p1 += f / SR;
        p2 += (f * 1.59) / SR;
        p3 += (f * 2.41) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;

        float nz = rnd();
        float decay = 18.0f - 8.5f * wire_len;
        float wire = svf(&bp1, nz, 2600.0f, 0.42f).bp * expf((float)(-t * decay)) * 0.78f
                   + svf(&bp2, nz, 5400.0f, 0.36f).bp * expf((float)(-t * (decay * 1.25f))) * 0.56f
                   + svf(&hp,  nz, 8800.0f, 0.25f).hp * expf((float)(-t * 65.0)) * 0.42f;
        float rim = svf(&rimf, i < 16 ? (nz * 0.6f + 0.5f) : 0.0f, 3600.0f, 0.80f).bp
                  * expf((float)(-t * 140.0)) * 0.72f;
        float v = tanhf((shell + wire + rim) * 1.72f) * vel * 0.84f;
        put_pan(&b_snare, s0 + i, v, pan);
    }
}

/* 3. Caisse claire breakcore à résonateur en peigne accordé (chante de vraies mélodies en claquant !) */
static void d_comb_snare(double t_sec, float vel, int midi, float feedback, float pan)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((0.16 + 0.22 * feedback) * SR);
    double dlen = SR / mtof(midi);
    if (dlen < 10.0) dlen = 10.0;
    if (dlen > 2040.0) dlen = 2040.0;
    float cbuf[2048] = { 0 };
    int pos = 0;
    float lp_prev = 0.0f;
    double p_body = 0.0;
    SVF hp = { 0 }, bp = { 0 };
    float fb = 0.74f + 0.21f * feedback;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float nz = rnd();
        float crack = svf(&bp, nz, 3200.0f, 0.35f).bp * expf((float)(-t * 52.0)) * 0.95f
                    + svf(&hp, nz, 6800.0f, 0.25f).hp * expf((float)(-t * 95.0)) * 0.48f;
        float body = sinf((float)(2.0 * PI * p_body)) * expf((float)(-t * 48.0)) * 0.52f;
        p_body += (210.0 * (1.0 + 0.5 * exp(-t * 120.0))) / SR;
        if (p_body >= 1.0) p_body -= 1.0;

        float exc = crack + body;
        double rp = pos - dlen;
        if (rp < 0.0) rp += 2048.0;
        int i0 = (int)rp, i1 = (i0 + 1) & 2047;
        float fr = (float)(rp - i0);
        float d = cbuf[i0] + fr * (cbuf[i1] - cbuf[i0]);
        /* Léger passe-bas dans la boucle pour un timbre boisé/métallique organique */
        lp_prev = lp_prev * 0.18f + d * 0.82f;
        float y = exc * 0.72f + lp_prev * fb;
        cbuf[pos] = tanhf(y * 1.15f);
        pos = (pos + 1) & 2047;

        float env = expf((float)(-t * (12.0 - 6.0 * feedback)));
        float out = tanhf((crack * 0.45f + y * 0.72f) * 1.35f) * env * vel * 0.68f;
        put_pan(&b_meldrum, s0 + i, out, pan);
    }
}

/* 4. Tom / tabla modulaire mélodique (peau résonante + wavefold organique, porte des contre-chants !) */
static void d_mel_tom(double t_sec, float vel, int midi, float bend, float pan)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(0.24 * SR);
    double f_end = mtof(midi);
    double p1 = 0.0, p2 = 0.0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f_end * (1.0 + bend * exp(-t * 38.0));
        float m1 = sinf((float)(2.0 * PI * p1));
        float m2 = sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 28.0)) * 0.34f;
        p1 += f / SR;
        p2 += (f * 1.585) / SR; /* mode circulaire de membrane tendue */
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;

        float skin = svf(&bp, rnd(), (float)(f_end * 4.2), 0.55f).bp * expf((float)(-t * 180.0)) * 0.48f;
        float env = (1.0f - expf((float)(-t * 900.0))) * expf((float)(-t * 14.5));
        float folded = sinf((m1 + m2) * (1.25f + 0.55f * expf((float)(-t * 25.0))));
        float v = warm_sat((folded * 0.80f + skin) * 1.35f, 0.08f) * env * vel * 0.76f;
        put_pan(&b_meldrum, s0 + i, v, pan);
    }
}

/* 5. Charleston / ride bronze rasoir (8 partiels FM couplés + air haute fréquence + choke sec) */
static void d_hat_razor(double t_sec, float vel, double dur_sec, int choke, float pan)
{
    static const double ratios[8] = { 1.00, 1.31, 1.67, 2.09, 2.57, 3.19, 3.91, 4.73 };
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)(dur_sec * SR);
    double ph[8] = { 0 };
    double base = 1780.0;
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float m = 0.0f;
        float prev = 0.0f;
        for (int k = 0; k < 8; k++) {
            float s = sinf((float)(2.0 * PI * ph[k] + 0.65 * prev));
            prev = s;
            m += s * (1.0f / (1.0f + 0.18f * k));
            ph[k] += (base * ratios[k]) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float nz = rnd();
        float metal = svf(&bp, m * 0.22f, 7400.0f, 0.35f).bp;
        float air   = svf(&hp, nz, 9400.0f, 0.25f).hp * 0.48f;
        float env = expf((float)(-t * (choke ? 14.0 : (4.2 / fmax(dur_sec, 0.03)))));
        if (choke && i > n - 180 && n > 180)
            env *= (float)(n - i) / 180.0f;
        if (t < 0.0006) env *= (float)(t / 0.0006);
        put_pan(&b_hats, s0 + i, tanhf((metal + air) * 1.4f) * env * vel * 0.44f, pan);
    }
}

/* 6. Crash synthétisée (normale ou renversée dans le temps pour les appels breakcore) */
static void d_crash_slice(double t_sec, float vel, double dur_sec, int reverse, float pan)
{
    static const double freqs[7] = { 980.0, 1490.0, 2170.0, 3190.0, 4430.0, 6210.0, 8390.0 };
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)(dur_sec * SR);
    double ph[7] = { 0 };
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double u = (double)i / (double)(n > 1 ? n - 1 : 1);
        double t = (double)i / SR;
        float m = 0.0f;
        for (int k = 0; k < 7; k++) {
            m += sinf((float)(2.0 * PI * ph[k])) * 0.15f;
            ph[k] += freqs[k] * (1.0 + 0.005 * sin(2.0 * PI * (4.0 + k) * t)) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float nz = rnd();
        float s = svf(&hp, nz * 0.55f + m, 4200.0f, 0.28f).hp
                + svf(&bp, m, 2800.0f, 0.35f).bp * 0.6f;
        float env = reverse
            ? powf((float)u, 2.8f) * (u > 0.985 ? (float)((1.0 - u) / 0.015) : 1.0f)
            : expf((float)(-t * (3.2 / fmax(dur_sec, 0.15))));
        if (!reverse && t < 0.002) env *= (float)(t / 0.002);
        put_pan(&b_hats, s0 + i, tanhf(s * 1.3f) * env * vel * 0.46f, pan);
    }
}

/* 7. Percussion glitch ring-modulée strictement accordée sur la gamme */
static void d_ring_perc(double t_sec, float vel, int midi, float pan)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(0.095 * SR);
    double fc = mtof(midi), fm = fc * 1.41421;
    double pc = 0.0, pm = 0.0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float c = sinf((float)(2.0 * PI * pc));
        float m = sinf((float)(2.0 * PI * pm)) + svf(&bp, rnd(), (float)(fc * 2.0), 0.72f).bp * 0.65f;
        pc += fc / SR;
        pm += fm / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float env = (1.0f - expf((float)(-t * 1100.0))) * expf((float)(-t * 42.0));
        put_pan(&b_meldrum, s0 + i, tanhf(c * m * 1.8f) * env * vel * 0.54f, pan);
    }
}

/* 8. Cascade breakcore / drill'n'bass MÉLODIQUE composée (32e/64e/128e sur des hauteurs choisies) */
static void d_drill_run(double t_sec, double dur_sec, int count,
                        const int *midis, int n_midis, int mode,
                        float vel0, float vel1, float pan0, float pan1)
{
    for (int k = 0; k < count; k++) {
        double x = (double)k / (double)(count > 1 ? count - 1 : 1);
        double at = t_sec + dur_sec * x;
        float v = vel0 + (vel1 - vel0) * (float)x;
        float p = pan0 + (pan1 - pan0) * (float)x;
        int m = midis[k % n_midis];
        if (mode == 0) {
            /* Comb-snare mélodique pur (chante l'arpège en claquant !) */
            d_comb_snare(at, v, m, 0.58f + 0.25f * (float)x, p);
        } else if (mode == 1) {
            /* Alternance snare claquante + tom mélodique + ring glitch */
            if (k % 3 == 0)      d_snare_snap(at, v * 0.90f, m - 12, 0.22f, p);
            else if (k % 3 == 1) d_comb_snare(at, v * 0.92f, m, 0.72f, p);
            else                 d_ring_perc(at, v * 0.85f, m + 12, p);
        } else {
            /* Rafale serrée de charleston rasoir + comb-snare haute */
            d_hat_razor(at, v * 0.85f, 0.032, 1, p);
            if (k % 2 == 0) d_comb_snare(at, v * 0.75f, m + 12, 0.45f, -p);
        }
    }
}

/* ==================== 6 SYNTHÉS COMPLEXES À GRAIN ORGANIQUE / ANALOGIQUE ==================== */

/* A. Voix principale à grain incroyable (« Former Eagle ») :
 *    4 oscillateurs + wavefolder + 3 formants bois/voix + frottement d'archet + dérive de bande + peigne */
static void s_grain_reed(double t_sec, double dur_sec, int m_from, int m_to,
                         float vel, float pan, float grit)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.42;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.29, p3 = 0.63, p4 = 0.14;
    SVF f_body1 = { 0 }, f_body2 = { 0 }, f_body3 = { 0 }, f_bow = { 0 }, f_lp = { 0 };
    /* Micro-peigne interne (~1.7..3.4 ms) qui donne une texture de bois/boîte résonante unique à chaque note */
    float cbuf[256] = { 0 };
    int cpos = 0;
    int cdel = 70 + ((m_to * 17) & 95);
    double drift_ph = m_to * 1.17;
    float sh_val = 0.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        /* Micro-instabilité de bande + vibrato tardif + léger portamento expressif */
        double glide = exp(-t * 32.0);
        double vib = (t > 0.14 ? fmin((t - 0.14) / 0.24, 1.0) : 0.0) * 0.14 * sin(2.0 * PI * 5.2 * t);
        double flutter = 0.045 * sin(2.0 * PI * 11.7 * t + drift_ph)
                       + 0.028 * sin(2.0 * PI * 27.3 * t + drift_ph * 2.1);
        double f = mtof(m_to + (m_from - m_to) * glide + vib + flutter);

        /* Micro-grain d'oxyde (sample-and-hold subtil à ~2.2 kHz pour une rugosité analogique vivante) */
        if ((i % 20) == 0) sh_val = rnd();

        /* 4 oscillateurs : saw, PWM mouvante, sub-tri et quinte douce -> wavefolder léger */
        float o1 = osc_saw(&p1, f * 0.9975);
        float o2 = osc_pulse(&p2, f * 1.0028, 0.34 + 0.18 * sin(2.0 * PI * 2.3 * t + drift_ph));
        float o3 = osc_tri(&p3, f * 0.5) * 0.32f;
        float o4 = sinf((float)(2.0 * PI * p4)) * 0.22f;
        p4 += (f * 1.501) / SR;
        if (p4 >= 1.0) p4 -= 1.0;

        float raw = (o1 * 0.48f + o2 * 0.36f + o3 + o4);
        /* Wavefolding doux contrôlé par l'enveloppe + grain */
        float env = adsr(t, dur_sec, 0.014, 0.24, 0.66, rel);
        float fold_amt = 1.25f + (0.95f + 0.75f * grit) * env;
        float folded = sinf(raw * fold_amt) * 0.72f + raw * 0.28f;

        /* Frottement d'attaque (archet / anche boisée filtrée) + léger souffle d'oxyde */
        float bow = svf(&f_bow, rnd(), (float)(f * 3.1 + 900.0), 0.72f).bp
                  * (expf((float)(-t * 36.0)) * 0.42f + 0.055f * env);
        float src = folded + bow + sh_val * 0.032f * grit * env;

        /* 3 formants résonants parallèles (corps boisé + gorge + brillance nasale) */
        float fm1 = svf(&f_body1, src, 540.0f  + 180.0f * env, 0.56f).bp * 0.55f;
        float fm2 = svf(&f_body2, src, 1380.0f + 420.0f * grit, 0.60f).bp * 0.48f;
        float fm3 = svf(&f_body3, src, 2950.0f + 900.0f * env,  0.52f).bp * 0.34f;
        float core = svf(&f_lp, src, 1400.0f + 2400.0f * env + 900.0f * grit, 0.32f).lp * 0.58f;

        float mix = core + fm1 + fm2 + fm3;
        /* Micro-peigne interne pour l'espace et le grain physique */
        float del = cbuf[(cpos - cdel) & 255];
        cbuf[cpos] = mix;
        cpos = (cpos + 1) & 255;
        float out = warm_sat((mix * 0.82f + del * 0.24f) * (1.35f + 0.30f * grit), 0.10f);

        put_pan(&b_reed, s0 + i, out * env * vel * 0.44f, pan);
    }
}

/* B. Orgue-cloche sur bande oxydée (6 harmoniques + wow/flutter + attaque ring-mod + grain bande) */
static void s_oxide_keys(double t_sec, double dur_sec, int midi, float vel, float pan, float color)
{
    static const double harm[6] = { 1.0, 2.002, 2.997, 4.006, 5.42, 7.01 };
    static const float  w[6]    = { 0.52f, 0.32f, 0.22f, 0.14f, 0.09f, 0.06f };
    size_t s0 = sec_frame(t_sec);
    double rel = 0.55;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double ph[6] = { 0 }, pr = 0.0;
    double f0 = mtof(midi);
    SVF bp1 = { 0 }, bp2 = { 0 }, lp = { 0 };
    double seed_ph = midi * 0.83;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double wow = 1.0 + 0.0026 * sin(2.0 * PI * 3.1 * t + seed_ph)
                         + 0.0012 * sin(2.0 * PI * 14.3 * t + seed_ph * 1.7);
        float sum = 0.0f;
        for (int k = 0; k < 6; k++) {
            float dec = expf((float)(-t * (1.2 + 2.8 * k)));
            sum += sinf((float)(2.0 * PI * ph[k])) * w[k] * (0.35f + 0.65f * dec);
            ph[k] += (f0 * harm[k] * wow) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        /* Ring-mod cristalline brève à l'attaque (donne un « tac » métallique-organique unique) */
        float rmod = sinf((float)(2.0 * PI * pr)) * expf((float)(-t * 24.0)) * 0.42f;
        pr += (f0 * 2.71) / SR;
        if (pr >= 1.0) pr -= 1.0;

        float env = adsr(t, dur_sec, 0.004, 0.30, 0.48, rel);
        float tape_grit = svf(&bp1, rnd(), 2400.0f, 0.65f).bp * 0.065f * env;
        float sig = sum * (1.0f + rmod) + tape_grit;
        float body = svf(&lp, sig, 2100.0f + 2600.0f * color * env, 0.34f).lp
                   + svf(&bp2, sig, 1180.0f + 600.0f * color, 0.55f).bp * 0.40f;
        float out = warm_sat(body * 1.45f, 0.09f);
        put_pan(&b_keys, s0 + i, out * env * vel * 0.42f, pan);
    }
}

/* C. Corde pincée Karplus-Strong avec dispersion allpass (grain métallique-boisé de cithare préparée) */
static void s_comb_harp(double t_sec, double dur_sec, int midi, float vel, float pan, float bright)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.45) * SR);
    double dlen = SR / mtof(midi);
    if (dlen < 16.0) dlen = 16.0;
    if (dlen > 2040.0) dlen = 2040.0;
    float dl[2048] = { 0 };
    int pos = 0;
    float lp = 0.0f, ap_z = 0.0f;
    double p_fm = 0.0;
    SVF ex_f = { 0 };

    /* Excitation initiale : mélange bruit filtré + burst FM métallique */
    int exc_len = (int)dlen;
    for (int k = 0; k < exc_len && k < 2048; k++) {
        double tk = (double)k / SR;
        float nz = svf(&ex_f, rnd(), 1800.0f + 4200.0f * bright, 0.32f).lp;
        float fm = sinf((float)(2.0 * PI * p_fm)) * 0.45f;
        p_fm += (mtof(midi) * 2.5) / SR;
        dl[k] = (nz * 0.72f + fm * expf((float)(-tk * 120.0))) * 0.95f;
    }

    float damp = 0.14f + 0.22f * (1.0f - bright);
    float decay = 0.991f + 0.006f * fminf(1.0f, (float)dur_sec);
    float ap_c = 0.26f; /* dispersion allpass -> léger inharmonicité cristalline ! */

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double rp = pos - dlen;
        if (rp < 0.0) rp += 2048.0;
        int i0 = (int)rp, i1 = (i0 + 1) & 2047;
        float fr = (float)(rp - i0);
        float s = dl[i0] + fr * (dl[i1] - dl[i0]);

        lp = lp * damp + s * (1.0f - damp);
        float ap = -ap_c * lp + ap_z;
        ap_z = lp + ap_c * ap;

        dl[pos] = tanhf(ap * decay);
        pos = (pos + 1) & 2047;

        float gate = t < dur_sec ? 1.0f : expf((float)(-(t - dur_sec) * 9.0));
        put_pan(&b_harp, s0 + i, warm_sat(ap * 1.25f, 0.06f) * gate * vel * 0.44f, pan);
    }
}

/* D. Lead modulaire hard-sync + wavefolding Chebyshev + FM audio-rate du filtre (mordant & vivant) */
static void s_fold_lead(double t_sec, double dur_sec, int m_from, int m_to,
                        float vel, float pan, float bite)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.26;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p_master = 0.0, p_slave = 0.0, p_fm = 0.0;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 36.0);
        double vib = (t > 0.10 ? fmin((t - 0.10) / 0.18, 1.0) : 0.0) * 0.18 * sin(2.0 * PI * 6.0 * t);
        double f = mtof(m_to + (m_from - m_to) * gl + vib);

        /* Hard-sync : l'oscillateur esclave repart à 0 chaque fois que le maître boucle ! */
        double ratio = 1.0 + (1.2 + 1.8 * bite) * exp(-t * 8.0) + 0.35 * sin(2.0 * PI * 3.7 * t);
        p_master += f / SR;
        p_slave  += (f * ratio) / SR;
        if (p_master >= 1.0) { p_master -= 1.0; p_slave = p_master * ratio; }
        while (p_slave >= 1.0) p_slave -= 1.0;

        float sync_saw = (float)(2.0 * p_slave - 1.0);
        /* Wavefolding Chebyshev T3 : 4x^3 - 3x mélangé au signal de base */
        float x = sync_saw * (0.75f + 0.25f * bite);
        float cheb = (4.0f * x * x * x - 3.0f * x) * 0.45f + sync_saw * 0.55f;

        /* Audio-rate filter FM : ajoute un grain modulé organique sans fausser la hauteur ! */
        float fm_mod = sinf((float)(2.0 * PI * p_fm));
        p_fm += (f * 2.0) / SR;
        if (p_fm >= 1.0) p_fm -= 1.0;

        float env = adsr(t, dur_sec, 0.008, 0.18, 0.72, rel);
        float cut = 520.0f + 2600.0f * env + 1400.0f * expf((float)(-t * 10.0)) + 260.0f * bite * fm_mod;
        if (cut < 140.0f) cut = 140.0f;
        float lp = svf(&f1, cheb, cut, 0.58f).lp;
        lp = svf(&f2, lp, cut * 1.15f, 0.25f).lp;
        put_pan(&b_lead, s0 + i, warm_sat(lp * 1.55f, 0.12f) * env * vel * 0.40f, pan);
    }
}

/* E. Basse modulaire grondante à double pic de formant mobile + sub profond */
static void s_growl_bass(double t_sec, double dur_sec, int m_from, int m_to, float vel, float growl)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.08;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double ps = 0.0, pa = 0.0, pb = 0.37;
    SVF f_lp = { 0 }, f_fm1 = { 0 }, f_fm2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 32.0));
        float sub = osc_sine(&ps, f) * 0.72f;
        float grit = osc_saw(&pa, f * 0.998) * 0.55f
                   + osc_pulse(&pb, f * 1.002, 0.28 + 0.16 * sin(2.0 * PI * 4.2 * t)) * 0.45f;
        grit = sinf(grit * (1.3f + 1.1f * growl));

        float env = adsr(t, dur_sec, 0.005, 0.16, 0.78, rel);
        float c1 = 220.0f + (580.0f + 950.0f * growl) * expf((float)(-t * 9.0));
        float c2 = 740.0f + (1200.0f * growl) * (0.4f + 0.6f * expf((float)(-t * 14.0)));
        float throat = svf(&f_fm1, grit, c1, 0.62f).bp * 0.58f
                     + svf(&f_fm2, grit, c2, 0.56f).bp * 0.34f
                     + svf(&f_lp,  grit, 180.0f + 420.0f * env, 0.30f).lp * 0.45f;
        float v = warm_sat((sub + throat * (0.55f + 0.45f * growl)) * 1.32f, 0.08f) * env * vel * 0.76f;
        buf_put(&b_bass, s0 + i, v, v);
    }
}

/* F. Chœur de bande fantomatique à 3 formants vocaux + léger souffle d'oxyde */
static void s_tape_choir(double t_sec, double dur_sec, int midi, float vel, float pan, float open)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 1.25;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.07, p2 = 0.39, p3 = 0.71;
    double f0 = mtof(midi);
    SVF f1 = { 0 }, f2 = { 0 }, f3 = { 0 }, air = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double dr = 1.0 + 0.0028 * sin(2.0 * PI * 0.45 * t + midi * 0.9)
                        + 0.0010 * sin(2.0 * PI * 4.8 * t + midi);
        float s = (osc_saw(&p1, f0 * 0.995 * dr)
                 + osc_saw(&p2, f0 * 1.000 * dr)
                 + osc_saw(&p3, f0 * 1.006 * dr)) * 0.33f;
        float env = adsr(t, dur_sec, 0.42, 0.60, 0.78, rel);
        float breath = svf(&air, rnd(), 2600.0f, 0.45f).bp * 0.055f;
        float src = s + breath;
        /* Formants voyelle « o / a » qui s'ouvrent doucement */
        float v1 = svf(&f1, src, 420.0f  + 240.0f * open, 0.68f).bp * 0.65f;
        float v2 = svf(&f2, src, 960.0f  + 520.0f * open, 0.64f).bp * 0.45f;
        float v3 = svf(&f3, src, 2350.0f + 500.0f * open, 0.56f).bp * 0.25f;
        put_pan(&b_choir, s0 + i, warm_sat((v1 + v2 + v3) * 1.35f, 0.05f) * env * vel * 0.30f, pan);
    }
}

/* ==================== HELPERS DE COMPOSITION MULTI-TEMPOS ==================== */

static void play_choir_chord(double t0, double dur, const int notes[4], float vel, float open)
{
    for (int k = 0; k < 4; k++)
        s_tape_choir(t0, dur, notes[k], vel, -0.72f + 0.48f * k, open);
}

/* Note expressive datée en unités de double-croche (s) et durée (len) dans une mesure */
typedef struct { double s, len; int midi; float vel; } PNote;

/* ==================== LES 7 MOUVEMENTS (6 TEMPOS, 5 MÉTRIQUES IMPAIRES, ZÉRO 4/4) ==================== */

/* Mvt I : L'Envol lent — 92 BPM, 7/8 (14 doubles-croches = 6+4+4), 8 mesures (0:00–0:18) */
static double mvt1_envol(double t0)
{
    const double step = (60.0 / 92.0) / 4.0; /* ~0.1630 s par double-croche */
    const double bar  = 14.0 * step;          /* ~2.283 s par mesure 7/8 */

    static const int ch[8][4] = {
        { 50, 57, 60, 64 }, /* Dm9    */
        { 46, 53, 57, 62 }, /* Bbmaj7 */
        { 43, 50, 53, 60 }, /* Gm11   */
        { 45, 52, 55, 61 }, /* A7     */
        { 50, 57, 60, 65 }, /* Dm7    */
        { 48, 55, 60, 64 }, /* C6/9   */
        { 46, 53, 57, 64 }, /* Bbmaj7#11 */
        { 45, 52, 58, 61 }, /* A7b9   */
    };
    static const int root[8] = { 38, 34, 43, 45, 38, 36, 34, 33 };

    /* Mélodie principale claire et profondément texturée — motif ADN : A4->F5->E5->C5->D5 */
    static const PNote mel[8][6] = {
        { {0,3,69,0.88f}, {3,3,77,0.96f}, {6,2,76,0.86f}, {8,3,72,0.82f}, {11,3,74,0.90f}, {0,0,0,0} },
        { {0,4,74,0.86f}, {4,2,77,0.92f}, {6,4,79,0.96f}, {10,2,77,0.84f},{12,2,74,0.80f}, {0,0,0,0} },
        { {0,3,72,0.86f}, {3,3,74,0.90f}, {6,3,70,0.88f}, {9,2,69,0.80f}, {11,3,67,0.84f}, {0,0,0,0} },
        { {0,4,69,0.86f}, {4,3,73,0.92f}, {7,3,76,0.94f}, {10,4,73,0.82f},{0,0,0,0},       {0,0,0,0} },
        { {0,3,69,0.90f}, {3,3,77,0.98f}, {6,2,81,1.00f}, {8,3,79,0.90f}, {11,3,77,0.86f}, {0,0,0,0} },
        { {0,4,76,0.92f}, {4,2,74,0.84f}, {6,4,72,0.88f}, {10,2,74,0.82f},{12,2,76,0.86f}, {0,0,0,0} },
        { {0,3,74,0.90f}, {3,3,77,0.96f}, {6,3,81,0.98f}, {9,2,79,0.88f}, {11,3,76,0.86f}, {0,0,0,0} },
        { {0,3,74,0.88f}, {3,3,73,0.90f}, {6,4,69,0.84f}, {10,4,70,0.86f},{0,0,0,0},       {0,0,0,0} },
    };

    /* Contre-chant indépendant à la cithare Karplus-Strong (jamais redondant !) */
    static const int harp_m[8][4] = {
        { 69, 72, 76, 81 }, { 70, 74, 77, 81 }, { 67, 70, 74, 79 }, { 69, 73, 76, 79 },
        { 72, 74, 77, 81 }, { 72, 76, 79, 84 }, { 70, 74, 79, 81 }, { 69, 73, 79, 82 },
    };
    /* Mélodie jouée directement par les toms & comb-snares de la batterie ! */
    static const int dm_seq[8][4] = {
        { 50, 57, 60, 62 }, { 46, 53, 57, 58 }, { 43, 50, 55, 58 }, { 45, 52, 57, 61 },
        { 50, 57, 62, 65 }, { 48, 55, 60, 64 }, { 46, 53, 57, 62 }, { 45, 52, 58, 61 },
    };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        play_choir_chord(tb, bar * 0.96, ch[b], 0.56f + 0.03f * b, 0.30f + 0.05f * b);

        /* Voix principale à grain incroyable */
        int prev_m = mel[b][0].midi;
        for (int k = 0; k < 6 && mel[b][k].len > 0; k++) {
            s_grain_reed(tb + mel[b][k].s * step, mel[b][k].len * step * 0.94,
                         prev_m, mel[b][k].midi, mel[b][k].vel, -0.18f, 0.45f + 0.06f * b);
            prev_m = mel[b][k].midi;
        }
        /* Contre-chant cithare Karplus-Strong à partir de la mesure 2 */
        if (b >= 2) {
            static const int hs[4] = { 2, 5, 9, 12 };
            for (int k = 0; k < 4; k++)
                s_comb_harp(tb + hs[k] * step, 3.2 * step, harp_m[b][k], 0.72f, (k & 1) ? 0.52f : -0.45f, 0.58f);
        }
        /* Basse grondante à partir de la mesure 1 */
        if (b >= 1) {
            s_growl_bass(tb, 5.6 * step, root[b], root[b], 0.84f, 0.42f + 0.06f * b);
            s_growl_bass(tb + 6 * step, 3.6 * step, root[b], root[b] + 7, 0.76f, 0.55f);
            s_growl_bass(tb + 10 * step, 3.6 * step, root[b] + 7, root[(b + 1) % 8], 0.80f, 0.62f);
        }

        /* ---- BATTERIE LENTE, CLAQUANTE & MÉLODIQUE EN 7/8 (chaque mesure unique !) ---- */
        if (b == 0) {
            /* Mesure 0 : impact seul + réponse mélodique de 2 toms */
            d_kick(tb, 0.92f, 44.0f, 0.65f);
            d_mel_tom(tb + 6 * step, 0.70f, dm_seq[b][1], 0.22f, 0.35f);
            d_mel_tom(tb + 10 * step, 0.74f, dm_seq[b][2], 0.18f, -0.35f);
            d_comb_snare(tb + 12 * step, 0.68f, dm_seq[b][3] + 12, 0.65f, 0.20f);
        } else {
            /* Grosse caisse lourde & syncopée */
            d_kick(tb, 0.98f, 44.0f, 0.75f);
            if (b % 2 == 1) d_kick(tb + 5 * step, 0.72f, 48.0f, 0.45f);
            else            d_kick(tb + 8 * step, 0.84f, 44.0f, 0.65f);
            if (b >= 4)     d_kick(tb + 11 * step, 0.76f, 46.0f, 0.55f);

            /* Caisses claires qui claquent fort dans un tempo lent */
            d_snare_snap(tb + 4 * step, 0.94f, dm_seq[b][0] + 6, 0.65f, -0.06f);
            d_snare_snap(tb + 10 * step, 0.96f, dm_seq[b][1], 0.52f, 0.08f);

            /* Contrepoint mélodique de la batterie elle-même (toms + comb-snares accordés) */
            d_mel_tom(tb + 2 * step, 0.72f, dm_seq[b][1], 0.25f, -0.48f);
            d_comb_snare(tb + 7 * step, 0.78f, dm_seq[b][2] + 12, 0.72f, 0.44f);
            d_mel_tom(tb + 9 * step, 0.70f, dm_seq[b][3], 0.18f, -0.38f);
            if (b % 2 == 0) d_ring_perc(tb + 13 * step, 0.68f, dm_seq[b][3] + 12, 0.58f);

            /* Charleston bronze rasoir avec chokes secs + rafales 1/32 */
            for (int s = 0; s < 14; s++) {
                if (s == 0 || s == 3 || s == 4 || s == 6 || s == 8 || s == 10 || s == 12)
                    d_hat_razor(tb + s * step, (s == 0 || s == 6 || s == 10) ? 0.80f : 0.48f,
                                (s == 12 && b % 2 == 1) ? 0.16 : 0.048, (s == 12), (s & 1) ? -0.45f : 0.45f);
            }
            /* Fills breakcore fulgurants dans la lenteur du 92 BPM ! */
            if (b == 3) {
                static const int f3[6] = { 69, 73, 76, 73, 69, 64 };
                d_drill_run(tb + 11 * step, 3.0 * step, 10, f3, 6, 0, 0.65f, 0.98f, -0.65f, 0.65f);
            } else if (b == 5) {
                static const int f5[4] = { 72, 76, 79, 84 };
                d_drill_run(tb + 7 * step, 2.0 * step, 6, f5, 4, 2, 0.60f, 0.90f, 0.55f, -0.55f);
            } else if (b == 7) {
                /* Grand appel renversé + cascade mélodique 64e vers le changement de tempo ! */
                d_crash_slice(tb + 6 * step, 0.78f, 4.0 * step, 1, 0.0f);
                static const int f7[8] = { 69, 70, 73, 76, 79, 81, 82, 85 };
                d_drill_run(tb + 10 * step, 4.0 * step, 14, f7, 8, 1, 0.68f, 1.05f, -0.75f, 0.75f);
            }
        }
    }
    return t0 + 8.0 * bar;
}

/* Mvt II : Serrage — 118 BPM, 11/8 (22 doubles-croches = 6+6+6+4), 8 mesures (0:18–0:41) */
static double mvt2_serrage(double t0)
{
    const double step = (60.0 / 118.0) / 4.0; /* ~0.1271 s */
    const double bar  = 22.0 * step;          /* ~2.797 s */

    static const int ch[8][4] = {
        { 50, 57, 60, 64 }, /* Dm9    */
        { 48, 55, 62, 64 }, /* C6/9   */
        { 46, 53, 57, 62 }, /* Bbmaj7 */
        { 45, 52, 55, 60 }, /* Am7    */
        { 43, 50, 53, 60 }, /* Gm9    */
        { 41, 48, 53, 57 }, /* Fmaj7  */
        { 40, 46, 50, 55 }, /* Em7b5  */
        { 45, 52, 58, 61 }, /* A7b9   */
    };
    static const int root[8] = { 38, 36, 34, 33, 43, 41, 40, 33 };

    /* Relais : l'orgue-cloche oxydé (s_oxide_keys) prend le thème développé en 11/8,
     * pendant que s_grain_reed tisse un contrepoint grave indépendant ! */
    static const PNote keys_m[8][7] = {
        { {0,3,74,0.88f},{3,3,77,0.92f},{6,3,81,0.96f},{9,3,79,0.88f},{12,3,76,0.86f},{15,3,77,0.84f},{18,4,74,0.82f} },
        { {0,3,76,0.90f},{3,3,79,0.94f},{6,3,84,0.98f},{9,3,83,0.90f},{12,3,79,0.88f},{15,3,76,0.84f},{18,4,74,0.82f} },
        { {0,3,74,0.88f},{3,3,77,0.94f},{6,4,81,0.96f},{10,2,79,0.86f},{12,3,77,0.88f},{15,3,74,0.82f},{18,4,70,0.84f} },
        { {0,4,72,0.88f},{4,2,74,0.82f},{6,4,76,0.92f},{10,2,79,0.90f},{12,3,76,0.86f},{15,3,72,0.82f},{18,4,71,0.80f} },
        { {0,3,70,0.88f},{3,3,74,0.92f},{6,3,79,0.96f},{9,3,77,0.88f},{12,3,74,0.86f},{15,3,72,0.84f},{18,4,70,0.82f} },
        { {0,3,69,0.86f},{3,3,72,0.90f},{6,3,77,0.94f},{9,3,76,0.88f},{12,3,72,0.86f},{15,3,69,0.82f},{18,4,67,0.80f} },
        { {0,3,67,0.86f},{3,3,70,0.90f},{6,3,74,0.94f},{9,3,76,0.92f},{12,4,79,0.96f},{16,2,76,0.86f},{18,4,74,0.88f} },
        { {0,3,73,0.92f},{3,3,76,0.96f},{6,3,79,0.98f},{9,3,82,1.00f},{12,4,81,0.94f},{16,2,79,0.88f},{18,4,76,0.90f} },
    };
    static const PNote reed_c[8][4] = {
        { {2,4,62,0.74f},{8,4,65,0.78f},{14,4,64,0.74f},{19,3,60,0.70f} },
        { {2,4,64,0.76f},{8,4,67,0.80f},{14,4,64,0.74f},{19,3,62,0.72f} },
        { {2,4,62,0.76f},{8,4,65,0.80f},{14,4,69,0.82f},{19,3,65,0.74f} },
        { {2,4,60,0.74f},{8,4,64,0.78f},{14,4,67,0.80f},{19,3,64,0.74f} },
        { {2,4,58,0.76f},{8,4,62,0.80f},{14,4,65,0.82f},{19,3,62,0.74f} },
        { {2,4,57,0.74f},{8,4,60,0.78f},{14,4,65,0.80f},{19,3,60,0.72f} },
        { {2,4,58,0.78f},{8,4,62,0.82f},{14,4,67,0.84f},{19,3,64,0.78f} },
        { {2,4,61,0.80f},{8,4,64,0.84f},{14,4,67,0.88f},{19,3,69,0.86f} },
    };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        if (b == 0) d_crash_slice(tb, 0.85f, 1.35, 0, -0.25f);
        play_choir_chord(tb, bar * 0.96, ch[b], 0.52f, 0.42f + 0.04f * b);

        /* Orgue-cloche oxydé au premier plan */
        for (int k = 0; k < 7; k++)
            s_oxide_keys(tb + keys_m[b][k].s * step, keys_m[b][k].len * step * 0.92,
                         keys_m[b][k].midi, keys_m[b][k].vel, 0.22f, 0.45f + 0.06f * b);

        /* Voix reed en contrepoint baryton dans les creux */
        int pm = reed_c[b][0].midi;
        for (int k = 0; k < 4; k++) {
            s_grain_reed(tb + reed_c[b][k].s * step, reed_c[b][k].len * step * 0.90,
                         pm, reed_c[b][k].midi, reed_c[b][k].vel, -0.34f, 0.65f);
            pm = reed_c[b][k].midi;
        }
        /* Cithare Karplus-Strong en contre-chant aigu léger */
        for (int k = 0; k < 4; k++)
            s_comb_harp(tb + (1 + k * 5) * step, 2.5 * step, ch[b][k] + 24, 0.56f, (k & 1) ? -0.62f : 0.62f, 0.68f);

        /* Basse modulaire grondante en 11/8 (6+6+6+4) */
        s_growl_bass(tb + 0 * step,  5.5 * step, root[b], root[b], 0.90f, 0.65f);
        s_growl_bass(tb + 6 * step,  5.5 * step, root[b], root[b] + 7, 0.84f, 0.72f);
        s_growl_bass(tb + 12 * step, 5.5 * step, root[b] + 7, root[b] + 10, 0.86f, 0.78f);
        s_growl_bass(tb + 18 * step, 3.6 * step, root[b] + 10, root[(b + 1) % 8], 0.88f, 0.82f);

        /* ---- BATTERIE 11/8 ULTRA-ARTICULÉE & MÉLODIQUE (6 + 6 + 6 + 4) ---- */
        d_kick(tb + 0 * step, 1.00f, 43.0f, 0.82f);
        d_kick(tb + ((b & 1) ? 5 : 6) * step, 0.82f, 46.0f, 0.65f);
        d_kick(tb + 12 * step, 0.92f, 43.0f, 0.78f);
        if (b >= 3) d_kick(tb + 17 * step, 0.78f, 48.0f, 0.60f);

        d_snare_snap(tb + 3 * step, 0.92f, ch[b][0] + 6, 0.45f, -0.10f);
        d_snare_snap(tb + 9 * step, 0.98f, ch[b][1],     0.58f,  0.10f);
        d_snare_snap(tb + 15 * step, 0.94f, ch[b][2] - 6, 0.42f, -0.08f);

        /* Phrase mélodique de la batterie sur les 4 derniers steps (18..21) + creux */
        d_mel_tom(tb + 7 * step, 0.76f, ch[b][1], 0.24f, -0.52f);
        d_comb_snare(tb + 11 * step, 0.82f, ch[b][2] + 12, 0.72f, 0.50f);
        d_mel_tom(tb + 18 * step, 0.80f, ch[b][2], 0.20f, -0.42f);
        d_comb_snare(tb + 20 * step, 0.84f, ch[b][3] + 12, 0.75f, 0.42f);

        for (int s = 0; s < 22; s++) {
            if (s % 2 == 0 || s == 5 || s == 11 || s == 19) {
                int open = (s == 10 || s == 18);
                d_hat_razor(tb + s * step, (s % 6 == 0) ? 0.82f : 0.48f,
                            open ? 0.14 : 0.042, open, (s & 1) ? 0.46f : -0.46f);
            }
        }
        /* Micro-rafales breakcore composées différentes sur les mesures 1, 3, 5, 7 ! */
        if (b == 1) {
            int r1[4] = { ch[b][0]+12, ch[b][1]+12, ch[b][2]+12, ch[b][3]+12 };
            d_drill_run(tb + 18 * step, 4.0 * step, 8, r1, 4, 0, 0.65f, 0.96f, -0.60f, 0.60f);
        } else if (b == 3) {
            int r3[5] = { 76, 74, 72, 69, 67 };
            d_drill_run(tb + 16 * step, 6.0 * step, 12, r3, 5, 1, 0.68f, 1.00f, 0.65f, -0.65f);
        } else if (b == 5) {
            int r5[4] = { 77, 76, 72, 69 };
            d_drill_run(tb + 9 * step, 3.0 * step, 8, r5, 4, 2, 0.62f, 0.94f, -0.55f, 0.55f);
        } else if (b == 7) {
            /* Escalade vertigineuse vers le 156 BPM en Sol mineur ! */
            d_crash_slice(tb + 12 * step, 0.84f, 5.0 * step, 1, 0.0f);
            int r7[6] = { 67, 70, 74, 77, 79, 82 };
            d_drill_run(tb + 17 * step, 5.0 * step, 16, r7, 6, 1, 0.72f, 1.08f, -0.78f, 0.78f);
        }
    }
    return t0 + 8.0 * bar;
}

/* Mvt III : Vertige Breakcore — 156 BPM, 9/8 (18 doubles-croches = 4+4+4+6), Sol mineur, 12 mesures (0:41–1:02) */
static double mvt3_vertige(double t0, double *tapestop_at, double *tapestop_len)
{
    const double step = (60.0 / 156.0) / 4.0; /* ~0.09615 s */
    const double bar  = 18.0 * step;          /* ~1.731 s */

    static const int ch[12][4] = {
        { 55, 58, 62, 65 }, /* Gm7     */
        { 51, 55, 58, 62 }, /* Ebmaj7  */
        { 48, 55, 58, 62 }, /* Cm9     */
        { 50, 54, 57, 63 }, /* D7b9    */
        { 55, 58, 62, 69 }, /* Gm9     */
        { 53, 57, 60, 65 }, /* F/A     */
        { 46, 53, 57, 62 }, /* Bbmaj7  */
        { 49, 55, 58, 64 }, /* C#dim7  */
        { 50, 57, 60, 65 }, /* Dm7     */
        { 46, 53, 57, 64 }, /* Bbmaj7# */
        { 43, 50, 53, 58 }, /* Gm7     */
        { 45, 52, 55, 61 }, /* A7      */
    };
    static const int root[12] = { 43, 39, 36, 38, 43, 41, 34, 37, 38, 34, 43, 33 };

    /* Le lead modulaire hard-sync/wavefolder (s_fold_lead) déboule avec une phrase neuve en Sol mineur ! */
    static const PNote lead_m[12][6] = {
        { {0,4,74,0.92f},{4,4,82,0.98f},{8,4,81,0.92f},{12,3,77,0.88f},{15,3,79,0.90f},{0,0,0,0} },
        { {0,4,79,0.90f},{4,2,82,0.94f},{6,4,86,0.98f},{10,2,84,0.90f},{12,6,82,0.88f},{0,0,0,0} },
        { {0,4,79,0.90f},{4,4,77,0.86f},{8,4,74,0.88f},{12,3,75,0.86f},{15,3,72,0.84f},{0,0,0,0} },
        { {0,4,74,0.90f},{4,4,78,0.94f},{8,4,81,0.96f},{12,6,78,0.88f},{0,0,0,0},       {0,0,0,0} },
        { {0,3,74,0.92f},{3,1,77,0.84f},{4,4,82,0.98f},{8,4,86,1.00f},{12,3,84,0.94f},{15,3,82,0.90f} },
        { {0,4,81,0.94f},{4,4,79,0.90f},{8,4,77,0.88f},{12,3,74,0.84f},{15,3,72,0.82f},{0,0,0,0} },
        { {0,4,74,0.90f},{4,4,77,0.94f},{8,4,81,0.96f},{12,3,79,0.90f},{15,3,77,0.86f},{0,0,0,0} },
        { {0,4,76,0.92f},{4,4,79,0.96f},{8,4,82,0.98f},{12,6,85,1.00f},{0,0,0,0},       {0,0,0,0} },
        { {0,4,86,1.00f},{4,4,84,0.94f},{8,4,81,0.92f},{12,3,79,0.88f},{15,3,77,0.86f},{0,0,0,0} },
        { {0,4,74,0.92f},{4,4,77,0.94f},{8,4,81,0.96f},{12,6,76,0.88f},{0,0,0,0},       {0,0,0,0} },
        { {0,4,74,0.90f},{4,4,70,0.86f},{8,4,74,0.90f},{12,3,77,0.92f},{15,3,74,0.86f},{0,0,0,0} },
        { {0,4,73,0.92f},{4,4,76,0.96f},{8,4,79,0.98f},{12,6,73,0.90f},{0,0,0,0},       {0,0,0,0} },
    };

    for (int b = 0; b < 12; b++) {
        double tb = t0 + b * bar;
        if (b == 0 || b == 8) d_crash_slice(tb, 0.90f, 1.15, 0, (b == 0) ? 0.30f : -0.30f);
        play_choir_chord(tb, bar * 0.94, ch[b], 0.56f, 0.55f + 0.03f * b);

        /* Hard-sync / Chebyshev lead en dialogue polyphonique avec l'orgue-cloche oxydé ! */
        int pm = lead_m[b][0].midi;
        for (int k = 0; k < 6 && lead_m[b][k].len > 0; k++) {
            s_fold_lead(tb + lead_m[b][k].s * step, lead_m[b][k].len * step * 0.90,
                        pm, lead_m[b][k].midi, lead_m[b][k].vel, 0.24f, 0.55f + 0.03f * b);
            pm = lead_m[b][k].midi;
        }
        /* Contrepoint en hoquet de s_oxide_keys sur les temps 2, 6, 10, 14 */
        for (int k = 0; k < 4; k++)
            s_oxide_keys(tb + (2 + k * 4) * step, 2.2 * step, ch[b][k] + 12, 0.64f, -0.48f, 0.72f);

        /* Basse grondante véloce en 9/8 (4+4+4+6) */
        s_growl_bass(tb + 0 * step,  3.6 * step, root[b], root[b], 0.94f, 0.85f);
        s_growl_bass(tb + 4 * step,  3.6 * step, root[b], root[b] + 12, 0.84f, 0.90f);
        s_growl_bass(tb + 8 * step,  3.6 * step, root[b] + 12, root[b] + 7, 0.88f, 0.82f);
        s_growl_bass(tb + 12 * step, 5.4 * step, root[b] + 7, root[(b + 1) % 12], 0.90f, 0.92f);

        /* ---- BATTERIE BREAKCORE EFFRÉNÉE & MÉLODIQUE EN 9/8 (4+4+4+6) ---- */
        d_kick(tb + 0 * step, 1.02f, 42.0f, 0.92f);
        d_kick(tb + ((b % 3 == 0) ? 3 : 6) * step, 0.84f, 45.0f, 0.78f);
        d_kick(tb + 10 * step, 0.92f, 42.0f, 0.84f);
        if (b % 2 == 1) d_kick(tb + 15 * step, 0.82f, 46.0f, 0.72f);

        d_snare_snap(tb + 4 * step,  0.98f, ch[b][1],     0.55f, -0.08f);
        d_snare_snap(tb + 12 * step, 1.00f, ch[b][2] - 5, 0.62f,  0.08f);

        /* Comb-snares & toms mélodiques tissés dans la batterie breakcore ! */
        d_comb_snare(tb + 2 * step,  0.80f, ch[b][0] + 12, 0.68f, -0.52f);
        d_comb_snare(tb + 7 * step,  0.86f, ch[b][2] + 12, 0.76f,  0.48f);
        d_mel_tom(tb + 9 * step,     0.78f, ch[b][1],      0.28f, -0.40f);
        d_ring_perc(tb + 14 * step,  0.76f, ch[b][3] + 12, 0.56f);

        for (int s = 0; s < 18; s++) {
            float hv = (s == 0 || s == 4 || s == 8 || s == 12) ? 0.84f : 0.46f;
            if (s % 2 == 0 || (s == 7 || s == 11 || s == 17))
                d_hat_razor(tb + s * step, hv, (s == 16 && b % 2 == 0) ? 0.13 : 0.036,
                            (s == 16), (s & 1) ? -0.50f : 0.50f);
        }

        /* Fills breakcore virtuoses et mélodiques différents sur chaque cycle ! */
        int ar[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };
        if (b == 2 || b == 6) {
            d_drill_run(tb + 13 * step, 5.0 * step, 12, ar, 4, 0, 0.70f, 1.02f, -0.70f, 0.70f);
        } else if (b == 3 || b == 7) {
            int rev[4] = { ch[b][3] + 12, ch[b][2] + 12, ch[b][1] + 12, ch[b][0] + 12 };
            d_drill_run(tb + 12 * step, 6.0 * step, 16, rev, 4, 1, 0.74f, 1.06f, 0.72f, -0.72f);
        } else if (b == 9) {
            d_drill_run(tb + 8 * step, 4.0 * step, 10, ar, 4, 2, 0.66f, 0.96f, -0.60f, 0.60f);
        } else if (b == 11) {
            /* Avant la chute en demi-temps : rafale intense + arrêt de bande chirurgical sur la fin ! */
            d_drill_run(tb + 10 * step, 5.5 * step, 14, ar, 4, 1, 0.78f, 1.08f, -0.75f, 0.75f);
            *tapestop_at  = tb + 15.2 * step;
            *tapestop_len = 2.8 * step; /* ~270 ms de tape-stop sur la batterie ! */
        }
    }
    return t0 + 12.0 * bar;
}

/* Mvt IV : Chute en Demi-Temps — 78 BPM, 5/4 (20 doubles-croches = 6+6+4+4), Fa maj / Dm9, 6 mesures (1:02–1:25) */
static double mvt4_demitemps(double t0)
{
    const double step = (60.0 / 78.0) / 4.0; /* ~0.1923 s — LENT, MASSIF, RESPIRANT */
    const double bar  = 20.0 * step;         /* ~3.846 s */

    static const int ch[6][4] = {
        { 53, 57, 60, 64 }, /* Fmaj7  */
        { 50, 57, 60, 64 }, /* Dm9    */
        { 46, 53, 57, 62 }, /* Bbmaj7 */
        { 48, 53, 55, 62 }, /* Csus4  */
        { 43, 50, 53, 60 }, /* Gm9    */
        { 45, 52, 57, 61 }, /* A7     */
    };
    static const int root[6] = { 41, 38, 34, 36, 43, 33 };

    /* Augmentation lyrique du motif ADN par s_grain_reed au-dessus d'une polyphonie à 4 voix */
    static const PNote reed_m[6][5] = {
        { {0,6,72,0.88f},{6,4,77,0.96f},{10,4,76,0.90f},{14,6,72,0.86f},{0,0,0,0} },
        { {0,6,69,0.90f},{6,4,77,0.98f},{10,3,76,0.90f},{13,3,74,0.88f},{16,4,72,0.84f} },
        { {0,6,74,0.92f},{6,6,81,0.98f},{12,4,79,0.90f},{16,4,77,0.86f},{0,0,0,0} },
        { {0,6,76,0.92f},{6,4,74,0.86f},{10,4,72,0.88f},{14,6,74,0.84f},{0,0,0,0} },
        { {0,5,70,0.88f},{5,5,74,0.94f},{10,4,79,0.96f},{14,6,77,0.90f},{0,0,0,0} },
        { {0,6,76,0.92f},{6,4,73,0.94f},{10,4,69,0.88f},{14,6,73,0.90f},{0,0,0,0} },
    };

    for (int b = 0; b < 6; b++) {
        double tb = t0 + b * bar;
        play_choir_chord(tb, bar * 0.98, ch[b], 0.76f, 0.35f + 0.08f * b);

        /* Voix principale reed (grain tactile lent) */
        int pm = reed_m[b][0].midi;
        for (int k = 0; k < 5 && reed_m[b][k].len > 0; k++) {
            s_grain_reed(tb + reed_m[b][k].s * step, reed_m[b][k].len * step * 0.95,
                         pm, reed_m[b][k].midi, reed_m[b][k].vel, -0.16f, 0.50f + 0.06f * b);
            pm = reed_m[b][k].midi;
        }
        /* Cithare Karplus-Strong en arpège lent cristallin sur 5/4 */
        static const int hpos[6] = { 0, 3, 6, 10, 13, 16 };
        for (int k = 0; k < 6; k++)
            s_comb_harp(tb + hpos[k] * step, 4.0 * step, ch[b][k % 4] + (k >= 4 ? 24 : 12),
                        0.66f, (k & 1) ? 0.56f : -0.52f, 0.62f);

        /* Orgue-cloche oxydé doux sur les temps 8 et 16 */
        s_oxide_keys(tb + 8 * step, 4.5 * step, ch[b][3] + 12, 0.54f, 0.38f, 0.38f);
        s_oxide_keys(tb + 16 * step, 3.8 * step, ch[b][2] + 12, 0.50f, -0.38f, 0.42f);

        /* Basse profonde et chaude en demi-temps */
        s_growl_bass(tb, 11.2 * step, root[b], root[b], 0.88f, 0.32f);
        s_growl_bass(tb + 12 * step, 7.6 * step, root[b], root[(b + 1) % 6], 0.80f, 0.48f);

        /* ---- BATTERIE COLOSSALE LENTE (78 BPM) + MICRO-RAFALES FULGURANTES EN 1/64 ! ---- */
        d_kick(tb + 0 * step, 1.05f, 40.0f, 0.92f);
        d_kick(tb + 9 * step, 0.84f, 43.0f, 0.65f);
        d_kick(tb + 12 * step, 0.94f, 40.0f, 0.82f);

        /* Caisses claires qui claquent comme des coups de fouet dans le grand espace du 5/4 */
        d_snare_snap(tb + 6 * step,  1.02f, ch[b][1],     0.85f, -0.05f);
        d_snare_snap(tb + 16 * step, 0.98f, ch[b][2] - 5, 0.78f,  0.06f);

        /* Dialogue mélodique lent de toms & comb-snares */
        d_mel_tom(tb + 3 * step,  0.80f, ch[b][0],      0.30f, -0.52f);
        d_comb_snare(tb + 11 * step, 0.82f, ch[b][3] + 12, 0.82f, 0.52f);
        d_mel_tom(tb + 14 * step, 0.78f, ch[b][2],      0.22f, -0.45f);

        /* Contraste Venetian Snares pur : rafales 1/64 ultra-rapides qui zèbrent le tempo lent ! */
        int ar[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };
        if (b == 1) {
            d_drill_run(tb + 17.5 * step, 2.5 * step, 12, ar, 4, 0, 0.56f, 0.96f, -0.68f, 0.68f);
        } else if (b == 2) {
            d_drill_run(tb + 4.5 * step, 1.5 * step, 8, ar, 4, 2, 0.54f, 0.88f, 0.60f, -0.60f);
        } else if (b == 3) {
            int desc[4] = { ch[b][3] + 12, ch[b][2] + 12, ch[b][1] + 12, ch[b][0] + 12 };
            d_drill_run(tb + 17.0 * step, 3.0 * step, 14, desc, 4, 1, 0.64f, 1.00f, 0.70f, -0.70f);
        } else if (b == 4) {
            d_drill_run(tb + 7.5 * step, 1.5 * step, 8, ar, 4, 0, 0.62f, 0.92f, -0.58f, 0.58f);
        } else if (b == 5) {
            /* Réveil brutal vers le 134 BPM en 13/8 ! */
            d_crash_slice(tb + 12 * step, 0.82f, 4.0 * step, 1, 0.0f);
            d_drill_run(tb + 16 * step, 4.0 * step, 18, ar, 4, 1, 0.65f, 1.06f, -0.78f, 0.78f);
        }

        for (int s = 0; s < 20; s += 2)
            d_hat_razor(tb + s * step, (s == 0 || s == 6 || s == 12) ? 0.76f : 0.42f,
                        (s == 18) ? 0.22 : 0.055, (s == 18), (s % 4 == 0) ? -0.45f : 0.45f);
    }
    return t0 + 6.0 * bar;
}

/* Mvt V : Batterie Chantante — 134 BPM, 13/8 (26 doubles-croches = 6+6+6+8), Ré dorien, 8 mesures (1:25–1:48) */
static double mvt5_batterie_chantante(double t0)
{
    const double step = (60.0 / 134.0) / 4.0; /* ~0.1119 s */
    const double bar  = 26.0 * step;          /* ~2.910 s */

    static const int ch[8][4] = {
        { 50, 57, 60, 64 }, /* Dm9    */
        { 52, 55, 59, 62 }, /* Em7    */
        { 53, 57, 60, 64 }, /* Fmaj7  */
        { 55, 59, 62, 64 }, /* G6     */
        { 46, 53, 57, 62 }, /* Bbmaj7 */
        { 45, 52, 55, 60 }, /* Am7    */
        { 43, 50, 53, 60 }, /* Gm9    */
        { 45, 52, 58, 61 }, /* A7b9   */
    };
    static const int root[8] = { 38, 40, 41, 43, 34, 33, 43, 33 };

    /* MÉLODIE SOLISTE JOUÉE PAR LA BATTERIE ELLE-MÊME (comb-snares + toms + ring-percs) ! */
    static const int dmel[8][8] = {
        { 62, 69, 72, 74, 72, 69, 65, 64 },
        { 64, 67, 71, 74, 71, 67, 64, 62 },
        { 65, 69, 72, 76, 74, 72, 69, 65 },
        { 67, 71, 74, 76, 74, 71, 69, 67 },
        { 62, 65, 69, 74, 72, 69, 65, 62 },
        { 60, 64, 67, 72, 71, 67, 64, 60 },
        { 58, 62, 65, 70, 72, 70, 67, 65 },
        { 61, 64, 67, 70, 73, 76, 79, 81 },
    };
    static const int dpos[8] = { 0, 3, 6, 9, 12, 16, 19, 22 };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        if (b == 0) d_crash_slice(tb, 0.88f, 1.25, 0, 0.25f);
        play_choir_chord(tb, bar * 0.94, ch[b], 0.48f + 0.04f * b, 0.45f + 0.05f * b);

        /* Accords staccato d'orgue-cloche oxydé qui ponctuent le 13/8 (steps 0, 6, 12, 18) */
        static const int ks[4] = { 0, 6, 12, 18 };
        for (int k = 0; k < 4; k++) {
            s_oxide_keys(tb + ks[k] * step, 2.2 * step, ch[b][k] + 12, 0.72f, (k & 1) ? 0.46f : -0.46f, 0.65f);
            s_comb_harp(tb + (ks[k] + 2) * step, 2.0 * step, ch[b][(k + 2) % 4] + 24, 0.60f, (k & 1) ? -0.58f : 0.58f, 0.75f);
        }

        /* Dès la mesure 4, s_fold_lead entre en hoquet avec la batterie mélodique ! */
        if (b >= 4) {
            int pm = dmel[b][0] + 12;
            for (int k = 0; k < 4; k++) {
                int m = dmel[b][k * 2] + 12;
                s_fold_lead(tb + (dpos[k * 2] + 1) * step, 2.6 * step, pm, m, 0.78f + 0.04f * (b - 4),
                            0.28f, 0.68f);
                pm = m;
            }
        }

        /* Basse grondante en 13/8 (6+6+6+8) */
        s_growl_bass(tb + 0 * step,  5.4 * step, root[b], root[b], 0.94f, 0.78f);
        s_growl_bass(tb + 6 * step,  5.4 * step, root[b], root[b] + 7, 0.88f, 0.85f);
        s_growl_bass(tb + 12 * step, 5.4 * step, root[b] + 7, root[b] + 10, 0.90f, 0.88f);
        s_growl_bass(tb + 18 * step, 3.6 * step, root[b] + 10, root[b] + 12, 0.86f, 0.92f);
        s_growl_bass(tb + 22 * step, 3.6 * step, root[b] + 12, root[(b + 1) % 8], 0.92f, 0.95f);

        /* ---- LA BATTERIE MÈNE LA DANSE EN 13/8 ! ---- */
        d_kick(tb + 0 * step,  1.04f, 42.0f, 0.90f);
        d_kick(tb + 6 * step,  0.88f, 44.0f, 0.76f);
        d_kick(tb + 12 * step, 0.96f, 42.0f, 0.86f);
        d_kick(tb + 18 * step, 0.90f, 45.0f, 0.80f);
        if (b % 2 == 1) d_kick(tb + 21 * step, 0.78f, 48.0f, 0.68f);

        d_snare_snap(tb + 4 * step,  0.98f, ch[b][0] + 5, 0.52f, -0.10f);
        d_snare_snap(tb + 10 * step, 0.96f, ch[b][1],     0.48f,  0.10f);
        d_snare_snap(tb + 16 * step, 0.98f, ch[b][2] - 4, 0.56f, -0.06f);
        d_snare_snap(tb + 23 * step, 0.94f, ch[b][3] - 7, 0.45f,  0.08f);

        /* Ligne mélodique complète jouée par comb-snares, toms et ring-percs ! */
        for (int k = 0; k < 8; k++) {
            double at = tb + dpos[k] * step;
            float p = -0.56f + 0.16f * k;
            if (k % 3 == 0)      d_comb_snare(at, 0.92f, dmel[b][k], 0.82f, p);
            else if (k % 3 == 1) d_mel_tom(at,    0.88f, dmel[b][k] - 12, 0.24f, -p);
            else                 d_ring_perc(at,  0.80f, dmel[b][k], p * 0.8f);
        }

        for (int s = 0; s < 26; s++) {
            if (s % 2 == 0 || s == 7 || s == 15 || s == 25)
                d_hat_razor(tb + s * step, (s % 6 == 0) ? 0.82f : 0.46f,
                            (s == 24) ? 0.14 : 0.038, (s == 24), (s & 1) ? -0.48f : 0.48f);
        }

        if (b == 3) {
            d_drill_run(tb + 21 * step, 5.0 * step, 14, dmel[b] + 2, 6, 0, 0.72f, 1.04f, -0.72f, 0.72f);
        } else if (b == 5) {
            d_drill_run(tb + 18 * step, 4.0 * step, 10, dmel[b], 6, 2, 0.68f, 0.98f, 0.65f, -0.65f);
        } else if (b == 7) {
            d_crash_slice(tb + 16 * step, 0.88f, 5.0 * step, 1, 0.0f);
            d_drill_run(tb + 20 * step, 6.0 * step, 18, dmel[b], 8, 1, 0.76f, 1.10f, -0.80f, 0.80f);
        }
    }
    return t0 + 8.0 * bar;
}

/* Mvt VI : Apothéose des Serres — 172 BPM, 7/8 (14 steps) avec coups de fouet 5/8 (10 steps) aux mesures 7 & 15 */
static double mvt6_apotheose(double t0, double *crush_at, double *crush_len)
{
    const double step = (60.0 / 172.0) / 4.0; /* ~0.0872 s — FULGURANT ! */

    static const int ch[16][4] = {
        { 50, 57, 60, 64 }, { 46, 53, 57, 62 }, { 43, 50, 53, 60 }, { 45, 52, 58, 61 },
        { 50, 57, 60, 65 }, { 48, 55, 60, 64 }, { 46, 53, 57, 64 }, { 45, 52, 58, 61 },
        { 50, 57, 62, 65 }, { 53, 57, 60, 64 }, { 46, 53, 57, 62 }, { 43, 50, 55, 58 },
        { 48, 55, 58, 62 }, { 46, 53, 57, 64 }, { 43, 50, 53, 60 }, { 45, 52, 58, 61 },
    };
    static const int root[16] = { 38,34,43,33, 38,36,34,33, 38,41,34,43, 36,34,43,33 };

    /* Retour transfiguré du motif ADN à l'octave haute + développement continu sur 16 mesures ! */
    static const int top_m[16][4] = {
        { 81, 89, 88, 84 }, { 86, 89, 91, 86 }, { 84, 86, 82, 79 }, { 81, 85, 88, 85 },
        { 81, 89, 93, 91 }, { 88, 86, 84, 88 }, { 86, 89, 93, 91 }, { 86, 85, 81, 82 },
        { 86, 89, 93, 89 }, { 88, 91, 89, 84 }, { 86, 89, 86, 81 }, { 82, 86, 84, 79 },
        { 84, 86, 88, 84 }, { 86, 89, 93, 91 }, { 89, 86, 82, 79 }, { 85, 88, 91, 85 },
    };
    static const int mid_m[16][4] = {
        { 74, 77, 76, 72 }, { 74, 77, 81, 77 }, { 70, 74, 77, 74 }, { 73, 76, 79, 76 },
        { 74, 77, 81, 79 }, { 76, 79, 84, 79 }, { 74, 77, 81, 76 }, { 73, 76, 79, 73 },
        { 77, 81, 84, 81 }, { 76, 79, 84, 81 }, { 74, 77, 81, 77 }, { 70, 74, 79, 74 },
        { 72, 76, 79, 76 }, { 74, 77, 81, 79 }, { 70, 74, 77, 74 }, { 73, 76, 79, 82 },
    };

    double t = t0;
    for (int b = 0; b < 16; b++) {
        int nsteps = (b == 7 || b == 15) ? 10 : 14; /* 5/8 coup de fouet sur les mesures 7 & 15 ! */
        double bar = nsteps * step;
        if (b == 0 || b == 8) d_crash_slice(t, 0.95f, 1.10, 0, (b == 0) ? -0.35f : 0.35f);
        play_choir_chord(t, bar * 0.94, ch[b], 0.72f, 0.78f);

        /* Polyphonie totale à 4 voix : s_grain_reed (aigu), s_fold_lead (médium), s_comb_harp, s_growl_bass */
        static const int p14[4] = { 0, 4, 8, 11 };
        static const int p10[4] = { 0, 3, 6, 8 };
        const int *pos = (nsteps == 10) ? p10 : p14;

        int pr = top_m[b][0] - 12, pl = mid_m[b][0];
        for (int k = 0; k < 4; k++) {
            double dur_n = ((k < 3 ? pos[k + 1] : nsteps) - pos[k]) * step * 0.92;
            int tm = top_m[b][k] - 12; /* registre médium-aigu chaleureux et très texturé (A4..A5) */
            s_grain_reed(t + pos[k] * step, dur_n, pr, tm, 0.90f, -0.34f, 0.85f);
            s_fold_lead(t + pos[k] * step, dur_n * 0.88, pl, mid_m[b][k], 0.80f, 0.34f, 0.78f);
            s_comb_harp(t + (pos[k] + 1) * step, dur_n, ch[b][k] + 24, 0.64f, (k & 1) ? -0.66f : 0.66f, 0.82f);
            pr = tm;
            pl = mid_m[b][k];
        }

        s_growl_bass(t, 3.6 * step, root[b], root[b], 0.98f, 0.96f);
        s_growl_bass(t + 4 * step, 3.6 * step, root[b], root[b] + 7, 0.92f, 0.94f);
        if (nsteps == 14) {
            s_growl_bass(t + 8 * step, 3.2 * step, root[b] + 7, root[b] + 12, 0.94f, 0.98f);
            s_growl_bass(t + 11 * step, 2.8 * step, root[b] + 12, root[(b + 1) % 16], 0.96f, 1.00f);
        } else {
            s_growl_bass(t + 8 * step, 1.8 * step, root[b] + 7, root[(b + 1) % 16], 0.96f, 1.00f);
        }

        /* ---- BARRAGE BREAKCORE VIRTUOSE & MÉLODIQUE À 172 BPM ! ---- */
        d_kick(t + 0 * step, 1.05f, 42.0f, 0.98f);
        d_kick(t + ((b & 1) ? 2 : 3) * step, 0.84f, 45.0f, 0.82f);
        if (nsteps == 14) {
            d_kick(t + 8 * step, 0.96f, 42.0f, 0.92f);
            if (b % 3 != 2) d_kick(t + 13 * step, 0.86f, 46.0f, 0.80f);
        } else {
            d_kick(t + 6 * step, 0.94f, 43.0f, 0.88f);
        }

        d_snare_snap(t + 4 * step, 1.02f, ch[b][1], 0.58f, -0.06f);
        if (nsteps == 14) d_snare_snap(t + 10 * step, 1.04f, ch[b][2] - 4, 0.62f, 0.06f);
        else              d_snare_snap(t + 8 * step,  1.04f, ch[b][2],     0.50f, 0.08f);

        /* Comb-snares & toms chantants à pleine vitesse */
        d_comb_snare(t + 2 * step, 0.86f, mid_m[b][1], 0.78f, -0.55f);
        d_mel_tom(t + 6 * step,    0.84f, ch[b][2],    0.26f,  0.50f);
        if (nsteps == 14) {
            d_comb_snare(t + 12 * step, 0.90f, mid_m[b][3], 0.80f, 0.55f);
            d_ring_perc(t + 9 * step,   0.80f, top_m[b][2], -0.60f);
        }

        for (int s = 0; s < nsteps; s++)
            d_hat_razor(t + s * step, (s == 0 || s == 4 || s == 8) ? 0.86f : 0.46f,
                        (s == nsteps - 2) ? 0.12 : 0.032, (s == nsteps - 2), (s & 1) ? -0.52f : 0.52f);

        /* Fills breakcore explosifs & mélodiques sur les mesures 3, 7 (5/8!), 11, 13, 15 (5/8!) */
        if (b == 3 || b == 11) {
            d_drill_run(t + 10 * step, 4.0 * step, 14, mid_m[b], 4, 0, 0.74f, 1.06f, -0.75f, 0.75f);
        } else if (b == 7) {
            d_drill_run(t + 5 * step, 5.0 * step, 16, top_m[b], 4, 1, 0.78f, 1.10f, 0.78f, -0.78f);
        } else if (b == 13) {
            d_drill_run(t + 8 * step, 4.0 * step, 12, mid_m[b], 4, 2, 0.72f, 1.02f, -0.65f, 0.65f);
        } else if (b == 15) {
            /* Climax absolu : cascade descendante + flash bitcrush chirurgical de 160 ms ! */
            d_drill_run(t + 4 * step, 6.0 * step, 20, top_m[b], 4, 1, 0.82f, 1.12f, -0.82f, 0.82f);
            *crush_at  = t + 7.2 * step;
            *crush_len = 2.0 * step;
        }
        t += bar;
    }
    return t;
}

/* Mvt VII : Coda — Plume Brisée (84 BPM -> ritardando jusqu'à 64 BPM, 5/8 -> 7/8, 6 mesures + extinction) */
static double mvt7_coda(double t0)
{
    static const double bpms[6] = { 84.0, 82.0, 78.0, 74.0, 69.0, 64.0 };
    static const int ch[6][4] = {
        { 50, 57, 60, 64 }, /* Dm9    */
        { 46, 53, 57, 62 }, /* Bbmaj7 */
        { 43, 50, 53, 60 }, /* Gm9    */
        { 45, 52, 57, 61 }, /* A7     */
        { 46, 53, 57, 64 }, /* Bbmaj7#*/
        { 50, 57, 60, 64 }, /* Dm9    */
    };
    static const PNote coda_m[6][4] = {
        { {0,3,69,0.84f},{3,3,77,0.92f},{6,2,76,0.82f},{8,2,72,0.78f} },
        { {0,4,74,0.84f},{4,3,77,0.88f},{7,3,74,0.80f},{0,0,0,0}      },
        { {0,3,72,0.82f},{3,3,74,0.86f},{6,4,70,0.80f},{0,0,0,0}      },
        { {0,3,69,0.80f},{3,3,73,0.86f},{6,4,76,0.84f},{0,0,0,0}      },
        { {0,4,74,0.82f},{4,4,81,0.88f},{8,6,76,0.80f},{0,0,0,0}      },
        { {0,4,74,0.78f},{4,4,77,0.82f},{8,6,76,0.76f},{0,0,0,0}      },
    };

    double t = t0;
    for (int b = 0; b < 6; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        int nsteps = (b < 4) ? 10 : 14; /* 5/8 puis retour au 7/8 apaisé ! */
        double bar = nsteps * step;
        float fade = 1.0f - 0.11f * b;

        if (b == 0) d_crash_slice(t, 0.85f, 1.80, 0, 0.0f);
        play_choir_chord(t, bar * 1.02, ch[b], 0.68f * fade, 0.35f - 0.04f * b);

        int pm = coda_m[b][0].midi;
        for (int k = 0; k < 4 && coda_m[b][k].len > 0; k++) {
            s_grain_reed(t + coda_m[b][k].s * step, coda_m[b][k].len * step * 0.96,
                         pm, coda_m[b][k].midi, coda_m[b][k].vel * fade, -0.14f, 0.38f);
            pm = coda_m[b][k].midi;
        }
        for (int k = 0; k < 3; k++)
            s_comb_harp(t + (2 + k * 3) * step, 3.8 * step, ch[b][k + 1] + 12, 0.56f * fade,
                        (k & 1) ? 0.52f : -0.48f, 0.52f);

        if (b < 5) s_growl_bass(t, bar * 0.85, ch[b][0] - 12, ch[b][0] - 12, 0.72f * fade, 0.25f);

        /* Derniers gestes de batterie lente et mélodique qui s'effacent progressivement */
        if (b < 4) {
            d_kick(t, 0.92f * fade, 40.0f, 0.65f);
            d_snare_snap(t + 4 * step, 0.82f * fade, ch[b][1], 0.75f, -0.05f);
            d_mel_tom(t + 7 * step, 0.72f * fade, ch[b][2], 0.20f, 0.45f);
            d_hat_razor(t + 2 * step, 0.45f * fade, 0.06, 0, -0.40f);
            d_hat_razor(t + 6 * step, 0.48f * fade, 0.09, 1,  0.40f);
            if (b == 2) {
                int ar[4] = { 67, 70, 74, 79 };
                d_drill_run(t + 7.5 * step, 2.5 * step, 10, ar, 4, 0, 0.42f, 0.72f, -0.60f, 0.60f);
            }
        } else if (b == 4) {
            d_kick(t, 0.65f, 40.0f, 0.40f);
            d_comb_snare(t + 8 * step, 0.58f, 76, 0.88f, 0.35f);
            d_mel_tom(t + 11 * step, 0.52f, 69, 0.16f, -0.35f);
        }
        t += bar;
    }

    /* Accord final suspendu Dm9 profondément texturé + ultime battement d'aile au peigne */
    play_choir_chord(t, 4.6, ch[5], 0.62f, 0.22f);
    s_grain_reed(t, 4.4, 74, 74, 0.64f, -0.22f, 0.30f);
    s_oxide_keys(t + 0.06, 4.2, 81, 0.52f, 0.24f, 0.30f);
    s_comb_harp(t + 0.45, 3.8, 76, 0.48f, -0.45f, 0.42f);
    s_comb_harp(t + 1.05, 3.4, 86, 0.44f,  0.45f, 0.38f);
    d_comb_snare(t + 1.65, 0.38f, 74, 0.90f, 0.0f);
    return t + 5.6;
}

/* ==================== ASSEMBLAGE & MIXAGE BREAKCORE / CONCERT ==================== */

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "rapace.wav";
    rnd_seed(20150724); /* Date de sortie de « Your Face » ! */

    /* Allocation généreuse (~175 s max), rognée exactement à song_end après génération */
    size_t max_frames = (size_t)(180.0 * SR);
    Buffer *buses[] = {
        &b_kick, &b_snare, &b_meldrum, &b_hats,
        &b_bass, &b_reed, &b_keys, &b_harp, &b_lead, &b_choir
    };
    for (int i = 0; i < 10; i++) *buses[i] = buf_new(max_frames);

    double ts_at = 0.0, ts_len = 0.0;
    double cr_at = 0.0, cr_len = 0.0;

    double t = 0.25; /* petite respiration initiale */
    double t1 = mvt1_envol(t);
    double t2 = mvt2_serrage(t1);
    double t3 = mvt3_vertige(t2, &ts_at, &ts_len);
    double t4 = mvt4_demitemps(t3);
    double t5 = mvt5_batterie_chantante(t4);
    double t6 = mvt6_apotheose(t5, &cr_at, &cr_len);
    double t_end = mvt7_coda(t6);

    fprintf(stderr, "rapace — repères : I 0:00 | II %.1fs | III %.1fs | IV %.1fs | V %.1fs | VI %.1fs | VII %.1fs | fin %.1fs\n",
            t1, t2, t3, t4, t5, t6, t_end);

    size_t song_end = sec_frame(t_end);
    if (song_end > max_frames) song_end = max_frames;

    /* Effets breakcore chirurgicaux sur la batterie (jamais aléatoires !) */
    if (ts_len > 0.0) {
        size_t s0 = sec_frame(ts_at), sl = sec_frame(ts_len);
        fx_tapestop(&b_snare, s0, sl);
        fx_tapestop(&b_meldrum, s0, sl);
        fx_tapestop(&b_hats, s0, sl);
    }
    if (cr_len > 0.0) {
        size_t s0 = sec_frame(cr_at), s1 = sec_frame(cr_at + cr_len);
        fx_crush(&b_snare, s0, s1, 6, 4);
        fx_crush(&b_meldrum, s0, s1, 7, 3);
        fx_crush(&b_hats, s0, s1, 6, 4);
    }

    Buffer master = buf_new(max_frames), send_room = buf_new(max_frames), send_hall = buf_new(max_frames);

    /* Batterie en avant, claquante, sèche et tranchante ! */
    fx_drive(&b_kick, 1.24f, 0.38f);
    buf_mix(&master, &b_kick, 1.04f);

    fx_highpass(&b_snare, 120.0f);
    fx_drive(&b_snare, 1.42f, 0.45f);
    buf_mix(&master, &b_snare, 1.08f);
    buf_mix(&send_room, &b_snare, 0.30f);

    fx_highpass(&b_meldrum, 90.0f);
    fx_delay(&b_meldrum, 0.145, 0.215, 0.26f, 0.22f, 4400.0f);
    buf_mix(&master, &b_meldrum, 1.06f);
    buf_mix(&send_room, &b_meldrum, 0.34f);

    fx_highpass(&b_hats, 2200.0f);
    buf_mix(&master, &b_hats, 0.78f);
    buf_mix(&send_room, &b_hats, 0.18f);

    /* Basse creusée par le kick (sidechain temporel multi-BPM) */
    duck_secs(&b_bass, kick_secs, n_kicks, 0.42f, 0.085);
    buf_mix(&master, &b_bass, 0.76f);

    /* Synthés texturés : chacun dans son espace stéréo et spectral */
    fx_highpass(&b_reed, 150.0f);
    fx_delay(&b_reed, 0.24, 0.36, 0.32f, 0.24f, 4200.0f);
    buf_mix(&master, &b_reed, 0.92f);
    buf_mix(&send_hall, &b_reed, 0.42f);

    fx_highpass(&b_keys, 180.0f);
    fx_delay(&b_keys, 0.19, 0.29, 0.30f, 0.24f, 4600.0f);
    buf_mix(&master, &b_keys, 0.84f);
    buf_mix(&send_hall, &b_keys, 0.36f);

    fx_highpass(&b_harp, 260.0f);
    fx_delay(&b_harp, 0.17, 0.25, 0.34f, 0.28f, 5400.0f);
    buf_mix(&master, &b_harp, 0.78f);
    buf_mix(&send_hall, &b_harp, 0.44f);

    fx_highpass(&b_lead, 200.0f);
    fx_delay(&b_lead, 0.22, 0.31, 0.30f, 0.24f, 3800.0f);
    buf_mix(&master, &b_lead, 0.80f);
    buf_mix(&send_hall, &b_lead, 0.34f);

    fx_highpass(&b_choir, 140.0f);
    buf_mix(&master, &b_choir, 0.78f);
    buf_mix(&send_hall, &b_choir, 0.62f);

    /* Pièce courte serrée pour faire claquer la batterie + grand hall soyeux pour les synthés */
    Buffer wet_r = buf_new(max_frames), wet_h = buf_new(max_frames);
    fx_highpass(&send_room, 260.0f);
    fx_hall(&send_room, &wet_r, 0.62f, 5600.0f, 303);
    buf_mix(&master, &wet_r, 0.24f);

    fx_highpass(&send_hall, 220.0f);
    fx_hall(&send_hall, &wet_h, 2.55f, 4600.0f, 707);
    buf_mix(&master, &wet_h, 0.32f);

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(2.2 * SR), song_end);
    fx_master(&master, 0.185f, 0.96f);

    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < 10; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_room); buf_free(&send_hall);
    buf_free(&wet_r); buf_free(&wet_h);
    return rc;
}
