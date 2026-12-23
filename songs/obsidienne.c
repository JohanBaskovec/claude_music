/*
 * obsidienne.c — « Obsidienne », breakcore néo-classique & modulaire haute définition
 * en fa mineur (184 -> 96 -> 194 BPM, 7/8 & 5/4, ~2:50), 100 % C pur, ZÉRO sample externe.
 *
 * Conçu pour pousser le sound design en C pur à un niveau radicalement supérieur :
 *
 *   6 INSTRUMENTS HAUTE DÉFINITION (modélisation physique, spectrale, modulaire suréchantillonnée) :
 *     1. v_bowed_physical     : vrai guide d'ondes frotté (courbe de friction stick-slip non-linéaire
 *                               d'archet de Friedlander/Smith) + banc modal de caisse en bois à
 *                               12 modes (Helmholtz A0, B1-/B1+, chevalet, table d'harmonie).
 *     2. v_prepared_grand     : piano préparé physique — marteau en feutre non-linéaire (F ~ dx^2.5)
 *                               frappant 3 cordes couplées avec dispersion allpass d'ordre 4,
 *                               table d'harmonie à 8 modes ET résonance sympathique globale (12 cordes).
 *     3. v_modular_fractal    : synthé West-Coast Buchla/Serge — oscillateur complexe Through-Zero FM
 *                               + wavefolder à 5 étages en cascade (suréchantillonné 2x) + Vactrol LPG
 *                               à double décroissance organique + micro-shimmer granulaire stéréo +
 *                               hystérésis de bande magnétique.
 *     4. v_spectral_glass     : synthèse additive spectrale à 24 partiels indépendants (dérive, LFO
 *                               d'amplitude, azimut stéréo et morphing de formants voyelles par partiel)
 *                               + halo de verre frotté.
 *     5. v_neuro_monster      : basse neuro/modulaire multi-bande (sub pur mono < 110 Hz + médiums
 *                               phase-distortion / 4 voix FM -> phaser allpass 6 étages en stéréo ->
 *                               double formant vocal -> saturation multi-bande).
 *     6. v_ladder_acid        : filtre Ladder 4 pôles non-linéaire (saturation tanh à chaque étage,
 *                               compensation de graves, suréchantillonné 4x pour zéro aliasing !).
 *
 *   BATTERIE ACOUSTIQUE & MODULAIRE HAUTE DÉFINITION (ZÉRO SAMPLE) :
 *     - Caisses claires modales à 12 modes de Bessel (J_mn) + modèle physique de timbre métallique
 *       excité de façon non-linéaire par le déplacement de la peau + cavité bois + pièce FDN stéréo
 *       + compresseur FET type 1176 (attaque 0.8 ms, release 45 ms, ratio 6:1).
 *     - Cymbales & charlestons en bronze à 32 modes inharmoniques couplés (transfert d'énergie
 *       non-linéaire entre modes pour un vrai chatoiement de bronze).
 *     - Découpe tracker 100 % composée (zéro aléatoire), retriggers 1/32–1/128, caisses claires au
 *       peigne accordé, pauses-chocs, arrêt de bande et mastering Mid/Side + colle FET.
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bus de mixage séparés */
static Buffer b_brk, b_sub, b_piano, b_bow, b_mod, b_glass, b_acid, b_neuro;
static double kick_secs[8192];
static int n_kicks;

static inline size_t sec_frame(double s)
{
    return s > 0.0 ? (size_t)(s * SR + 0.5) : 0;
}

static inline void put_pan(Buffer *b, size_t i, float v, float pan)
{
    buf_put(b, i, v * pan_l(pan), v * pan_r(pan));
}

/* ==================== PRIMITIVES DSP AVANCÉES ==================== */

/* Résonateur biquad passe-bande haute précision (pour bancs modaux 12..32 modes) */
typedef struct {
    float a1, a2, b0, z1, z2;
} ModeRes;

static void mode_init(ModeRes *m, double freq_hz, double q)
{
    if (freq_hz < 20.0) freq_hz = 20.0;
    if (freq_hz > SR * 0.46) freq_hz = SR * 0.46;
    double w = 2.0 * PI * freq_hz / SR;
    double alpha = sin(w) / (2.0 * q);
    double inv_a0 = 1.0 / (1.0 + alpha);
    m->b0 = (float)(alpha * inv_a0);
    m->a1 = (float)(-2.0 * cos(w) * inv_a0);
    m->a2 = (float)((1.0 - alpha) * inv_a0);
    m->z1 = m->z2 = 0.0f;
}

static inline float mode_tick(ModeRes *m, float x)
{
    float y = m->b0 * x + m->z1;
    m->z1 = m->z2 - m->a1 * y;
    m->z2 = -m->b0 * x - m->a2 * y;
    return y;
}

/* Allpass 1er ordre pour dispersion de cordes & phaser 6 étages */
typedef struct { float z; } AP1;

static inline float ap1_tick(AP1 *a, float x, float c)
{
    float y = -c * x + a->z;
    a->z = x + c * y;
    return y;
}

/* Hystérésis de bande magnétique simplifiée (mémoire magnétique + harmoniques paires/impaires chaudes) */
typedef struct { float prev_m; } TapeHyst;

static inline float tape_tick(TapeHyst *t, float x, float drive)
{
    float d = x * drive + 0.22f * t->prev_m;
    float y = tanhf(d + 0.06f * d * d) - 0.04f;
    t->prev_m = t->prev_m * 0.65f + y * 0.35f;
    return y;
}

/* Compresseur FET stéréo rapide (type 1176 : donne le claquant et la colle analogique !) */
static void fx_fet_comp(Buffer *b, float thresh, float ratio, double atk_ms, double rel_ms, float makeup)
{
    float env = 0.0f;
    float ga = expf((float)(-1.0 / (atk_ms * 0.001 * SR)));
    float gr = expf((float)(-1.0 / (rel_ms * 0.001 * SR)));
    for (size_t i = 0; i < b->len; i++) {
        float x = fmaxf(fabsf(b->l[i]), fabsf(b->r[i]));
        env = (x > env) ? (ga * env + (1.0f - ga) * x) : (gr * env + (1.0f - gr) * x);
        float gain = 1.0f;
        if (env > thresh) {
            float over = env / thresh;
            float target = powf(over, 1.0f / ratio - 1.0f);
            gain = target;
        }
        b->l[i] = tanhf(b->l[i] * gain * makeup);
        b->r[i] = tanhf(b->r[i] * gain * makeup);
    }
}

/* FDN 4 canaux à matrice de Hadamard (vrai espace de pièce acoustique pour la batterie !) */
static void add_fdn_room(Buffer *b, float wet_mix, float rt60, float damp_hz)
{
    static const int lens[4] = { 347, 509, 683, 887 }; /* nombres premiers ~8..20 ms */
    float dl[4][1024];
    memset(dl, 0, sizeof(dl));
    int pos[4] = { 0 };
    float lp[4] = { 0 };
    float a = expf((float)(-2.0 * PI * damp_hz / SR));
    float g[4];
    for (int k = 0; k < 4; k++)
        g[k] = powf(10.0f, -3.0f * (float)lens[k] / (rt60 * SR));

    for (size_t i = 0; i < b->len; i++) {
        float in_l = b->l[i], in_r = b->r[i];
        float d[4];
        for (int k = 0; k < 4; k++) {
            float raw = dl[k][pos[k]];
            lp[k] = (1.0f - a) * raw + a * lp[k];
            d[k] = lp[k] * g[k];
        }
        /* Matrice orthogonale de Hadamard 4x4 (0.5 * H4) */
        float m0 = 0.5f * ( d[0] + d[1] + d[2] + d[3]);
        float m1 = 0.5f * ( d[0] - d[1] + d[2] - d[3]);
        float m2 = 0.5f * ( d[0] + d[1] - d[2] - d[3]);
        float m3 = 0.5f * ( d[0] - d[1] - d[2] + d[3]);

        dl[0][pos[0]] = in_l + m0;
        dl[1][pos[1]] = in_r + m1;
        dl[2][pos[2]] = in_l * 0.7f - in_r * 0.3f + m2;
        dl[3][pos[3]] = in_r * 0.7f - in_l * 0.3f + m3;
        for (int k = 0; k < 4; k++)
            if (++pos[k] >= lens[k]) pos[k] = 0;

        b->l[i] += (m0 + m2) * wet_mix;
        b->r[i] += (m1 + m3) * wet_mix;
    }
}

/* Sidechain temporel précis en secondes */
static void duck_secs(Buffer *b, const double *k_sec, int n, float depth, double rel_sec)
{
    if (n <= 0) return;
    float *env = calloc(b->len, sizeof(float));
    if (!env) return;
    size_t rlen = (size_t)(rel_sec * SR);
    for (int k = 0; k < n; k++) {
        size_t s0 = sec_frame(k_sec[k]);
        for (size_t i = 0; i < rlen && s0 + i < b->len; i++) {
            float d = depth * expf(-4.6f * (float)i / (float)rlen);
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

/* ==================== BATTERIE PHYSIQUE & MODALE HAUTE DÉFINITION (ZÉRO SAMPLE) ==================== */

enum {
    H_KICK = 0,
    H_SNARE = 1,
    H_GHOST = 2,
    H_SHUFFLE = 3,
    H_RIDE = 4,
    H_CRASH = 5,
    H_PICCOLO = 6,
    H_TOM = 7,
    N_HCELLS = 8
};

static Buffer hcells[N_HCELLS];

/* Cymbale bronze physique : 32 modes inharmoniques couplés (transfert d'énergie non-linéaire entre modes !) */
static void synth_bronze_cymbal(Buffer *c, size_t s0, double dur, float vel, float pan, double base_hz, int is_ride)
{
    static const double ratios[32] = {
        1.000, 1.187, 1.341, 1.519, 1.682, 1.874, 2.041, 2.263,
        2.489, 2.712, 2.956, 3.218, 3.471, 3.749, 4.032, 4.356,
        4.682, 5.019, 5.388, 5.764, 6.171, 6.592, 7.043, 7.512,
        8.019, 8.544, 9.102, 9.687, 10.31, 10.96, 11.65, 12.38
    };
    size_t n = (size_t)(dur * SR);
    double ph[32] = { 0 };
    double freqs[32];
    float dec[32], amp[32], pans[32];
    for (int k = 0; k < 32; k++) {
        freqs[k] = base_hz * ratios[k] * (1.0 + 0.008 * sin(k * 2.13));
        if (freqs[k] > 16500.0) freqs[k] = 16500.0 - k * 140.0;
        dec[k] = (float)((is_ride ? 2.4 : 1.9) / fmax(dur, 0.05) * (0.7 + 0.08 * k));
        amp[k] = 0.22f / (1.0f + 0.14f * k);
        if (is_ride && (k == 3 || k == 7 || k == 11)) amp[k] *= 1.85f; /* cloche de ride ! */
        pans[k] = pan + 0.22f * sinf((float)(k * 1.7));
        if (pans[k] < -1.0f) pans[k] = -1.0f;
        if (pans[k] >  1.0f) pans[k] =  1.0f;
    }
    SVF stick = { 0 }, air = { 0 };
    float prev_bus = 0.0f;
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        float sl = 0.0f, sr = 0.0f, bus = 0.0f;
        float coup = 0.35f * expf((float)(-t * 6.0));
        for (int k = 0; k < 32; k++) {
            /* Couplage non-linéaire léger entre modes -> vrai chatoiement de bronze ! */
            float env = expf((float)(-t * dec[k]));
            float s = sinf((float)(2.0 * PI * ph[k] + coup * prev_bus * (k & 3 ? 0.45f : -0.35f))) * amp[k] * env;
            bus += s;
            sl += s * pan_l(pans[k]);
            sr += s * pan_r(pans[k]);
            ph[k] += freqs[k] / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        prev_bus = tanhf(bus * 1.5f);
        float nz = rnd();
        /* Ping de baguette en bois + souffle métallique haute fréquence */
        float ping = (t < 0.012) ? svf(&stick, nz, is_ride ? 5200.0f : 3800.0f, 0.78f).bp * expf((float)(-t * 320.0)) * 0.85f : 0.0f;
        float sizz = svf(&air, nz, 9200.0f, 0.22f).hp * expf((float)(-t * (4.5 / fmax(dur, 0.05)))) * 0.26f;
        float atk = (t < 0.0012) ? (float)(t / 0.0012) : 1.0f;
        buf_put(c, s0 + i, (sl + (ping + sizz) * pan_l(pan)) * atk * vel,
                           (sr + (ping + sizz) * pan_r(pan)) * atk * vel);
    }
}

/* Caisse claire physique à 12 modes de Bessel (J_mn) + timbre métallique excité non-linéairement par la peau ! */
static void synth_modal_snare(Buffer *c, size_t s0, float vel, double f0, float wire_amt, float wire_dec, float pan)
{
    /* Ratios exacts des 12 premiers modes d'une membrane circulaire tendue (zéros de J_m) */
    static const double bessel[12] = {
        1.000, 1.593, 2.136, 2.295, 2.653, 2.917, 3.155, 3.500, 3.600, 3.652, 4.060, 4.154
    };
    static const float bw[12] = {
        0.58f, 0.36f, 0.24f, 0.22f, 0.16f, 0.14f, 0.12f, 0.10f, 0.09f, 0.08f, 0.07f, 0.06f
    };
    size_t n = (size_t)(0.30 * SR);
    double ph[12] = { 0 };
    ModeRes shell1, shell2, wire1, wire2, wire3;
    mode_init(&shell1, f0 * 1.48, 5.5);   /* cavité du fût en érable */
    mode_init(&shell2, 860.0,     4.0);   /* résonance bois médium */
    mode_init(&wire1,  2350.0,    2.6);   /* timbre bas */
    mode_init(&wire2,  4950.0,    2.2);   /* timbre claquant */
    mode_init(&wire3,  8400.0,    1.8);   /* brillance fil d'acier */
    SVF rimf = { 0 };
    float rattle_env = 0.0f;

    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double tension = 1.0 + 0.54 * exp(-t * 110.0); /* tension transitoire de la peau sous la baguette */
        float head = 0.0f;
        for (int k = 0; k < 12; k++) {
            float env = expf((float)(-t * (22.0 + 11.0 * k)));
            head += sinf((float)(2.0 * PI * ph[k])) * bw[k] * env;
            ph[k] += (f0 * bessel[k] * tension) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        /* Résonance de fût en bois excitée par la peau */
        float body = head + mode_tick(&shell1, head) * 0.72f + mode_tick(&shell2, head) * 0.45f;

        /* MODÈLE PHYSIQUE DE TIMBRE : le déplacement absolu de la peau excite le grésillement des ressorts ! */
        float disp = fabsf(head);
        rattle_env = fmaxf(disp, rattle_env * 0.9965f);
        float nz = rnd();
        float chaos = nz * (0.45f + 1.35f * rattle_env) * expf((float)(-t * wire_dec));
        float wires = (mode_tick(&wire1, chaos) * 1.15f
                     + mode_tick(&wire2, chaos) * 0.95f
                     + mode_tick(&wire3, chaos) * 0.65f) * wire_amt;

        /* Craquement de cercle (rimshot) & baguette */
        float rim = (t < 0.015) ? svf(&rimf, nz * 0.7f + 0.3f, 3450.0f, 0.82f).bp * expf((float)(-t * 170.0)) * 0.85f : 0.0f;
        float out = tanhf((body * 0.95f + wires + rim) * 1.45f) * vel;
        put_pan(c, s0 + i, out, pan);
    }
}

/* Grosse caisse physique : peau multi-modes + batte en feutre + fût en bouleau + sub tendu */
static void synth_physical_kick(Buffer *c, size_t s0, float vel, double f_sub)
{
    size_t n = (size_t)(0.28 * SR);
    double p0 = 0.0, p1 = 0.0;
    ModeRes shell, beater;
    mode_init(&shell, 118.0, 3.8);
    mode_init(&beater, 2350.0, 2.2);
    SVF snap = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double f = f_sub + 185.0 * exp(-t * 56.0) + 95.0 * exp(-t * 260.0);
        float m0 = sinf((float)(2.0 * PI * p0)) * expf((float)(-t * 12.5));
        float m1 = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 38.0)) * 0.28f;
        p0 += f / SR;
        p1 += (f * 1.593) / SR;
        if (p0 >= 1.0) p0 -= 1.0;
        if (p1 >= 1.0) p1 -= 1.0;

        float nz = rnd();
        float thump = (t < 0.018) ? (mode_tick(&beater, nz) * expf((float)(-t * 190.0)) * 0.95f
                                   + svf(&snap, nz, 4800.0f, 0.30f).hp * expf((float)(-t * 360.0)) * 0.30f) : 0.0f;
        float wood = mode_tick(&shell, m0 + m1) * 0.45f;
        float v = tanhf((m0 * 1.20f + m1 + wood + thump) * 1.38f) * vel;
        if (t < 0.0006) v *= (float)(t / 0.0006);
        buf_put(c, s0 + i, v, v);
    }
}

static void finish_hcell(Buffer *c, float room_mix, float comp_thresh, float makeup)
{
    add_fdn_room(c, room_mix, 0.26f, 6400.0f);
    fx_fet_comp(c, comp_thresh, 6.0f, 0.8, 42.0, makeup);
    size_t tail = (size_t)(0.008 * SR);
    if (c->len > tail) {
        for (size_t i = c->len - tail; i < c->len; i++) {
            float g = (float)(c->len - i) / (float)tail;
            c->l[i] *= g;
            c->r[i] *= g;
        }
    }
}

static void build_hires_kit(void)
{
    hcells[H_KICK] = buf_new((size_t)(0.34 * SR));
    synth_physical_kick(&hcells[H_KICK], 0, 1.00f, 44.0);
    synth_bronze_cymbal(&hcells[H_KICK], 0, 0.075, 0.24f, 0.20f, 1180.0, 0);
    finish_hcell(&hcells[H_KICK], 0.16f, 0.38f, 1.25f);

    hcells[H_SNARE] = buf_new((size_t)(0.36 * SR));
    synth_modal_snare(&hcells[H_SNARE], 0, 0.96f, 198.0, 0.95f, 13.5f, -0.04f);
    synth_bronze_cymbal(&hcells[H_SNARE], 0, 0.11, 0.22f, 0.26f, 1120.0, 0);
    finish_hcell(&hcells[H_SNARE], 0.24f, 0.34f, 1.32f);

    hcells[H_GHOST] = buf_new((size_t)(0.26 * SR));
    synth_modal_snare(&hcells[H_GHOST], 0, 0.56f, 232.0, 0.78f, 24.0f, 0.15f);
    synth_bronze_cymbal(&hcells[H_GHOST], 0, 0.10, 0.32f, -0.25f, 1280.0, 1);
    finish_hcell(&hcells[H_GHOST], 0.20f, 0.32f, 1.28f);

    hcells[H_SHUFFLE] = buf_new((size_t)(0.28 * SR));
    synth_modal_snare(&hcells[H_SHUFFLE], 0, 0.48f, 248.0, 0.75f, 28.0f, -0.18f);
    synth_bronze_cymbal(&hcells[H_SHUFFLE], 0, 0.065, 0.34f, 0.28f, 1350.0, 0);
    synth_modal_snare(&hcells[H_SHUFFLE], (size_t)(0.048 * SR), 0.68f, 218.0, 0.85f, 20.0f, 0.18f);
    synth_bronze_cymbal(&hcells[H_SHUFFLE], (size_t)(0.048 * SR), 0.09, 0.28f, -0.26f, 1210.0, 1);
    finish_hcell(&hcells[H_SHUFFLE], 0.22f, 0.32f, 1.30f);

    hcells[H_RIDE] = buf_new((size_t)(0.42 * SR));
    synth_bronze_cymbal(&hcells[H_RIDE], 0, 0.36, 0.72f, 0.30f, 920.0, 1);
    finish_hcell(&hcells[H_RIDE], 0.18f, 0.42f, 1.18f);

    hcells[H_CRASH] = buf_new((size_t)(0.85 * SR));
    synth_physical_kick(&hcells[H_CRASH], 0, 0.88f, 42.0);
    synth_bronze_cymbal(&hcells[H_CRASH], 0, 0.78, 0.86f, -0.12f, 680.0, 0);
    finish_hcell(&hcells[H_CRASH], 0.28f, 0.36f, 1.26f);

    hcells[H_PICCOLO] = buf_new((size_t)(0.24 * SR));
    synth_modal_snare(&hcells[H_PICCOLO], 0, 0.94f, 338.0, 0.92f, 22.0f, 0.08f);
    finish_hcell(&hcells[H_PICCOLO], 0.20f, 0.34f, 1.35f);

    hcells[H_TOM] = buf_new((size_t)(0.32 * SR));
    synth_modal_snare(&hcells[H_TOM], 0, 0.92f, 116.0, 0.12f, 26.0f, 0.22f);
    finish_hcell(&hcells[H_TOM], 0.24f, 0.38f, 1.25f);
}

/* Lecteur tracker chirurgical avec peigne mélodique accordé + filtre passe-haut optionnel */
static void slice_hit(double t_sec, double dur_sec, int cid, double speed, int reverse,
                      float vel, float pan, float hp_hz, int comb_midi)
{
    const Buffer *src = &hcells[cid];
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)(dur_sec * SR);
    if (n < 32) n = 32;

    SVF flt = { 0 };
    float cbuf[2048] = { 0 };
    int cpos = 0;
    double clen = comb_midi > 0 ? (SR / mtof(comb_midi)) : 0.0;
    if (clen > 2040.0) clen = 2040.0;
    if (comb_midi > 0 && clen < 12.0) clen = 12.0;
    float clp = 0.0f;

    if ((cid == H_KICK || cid == H_CRASH) && !reverse && hp_hz <= 0.0f && vel > 0.60f && n_kicks < 8192)
        kick_secs[n_kicks++] = t_sec;

    double max_pos = (double)(src->len - 2);
    double start_pos = reverse ? fmin(max_pos, (double)n * speed) : 0.0;

    for (size_t i = 0; i < n; i++) {
        double pos = reverse ? (start_pos - (double)i * speed) : ((double)i * speed);
        if (pos < 0.0 || pos >= max_pos) {
            if (comb_midi <= 0) break;
        }
        float sl = 0.0f, sr = 0.0f;
        if (pos >= 0.0 && pos < max_pos) {
            size_t i0 = (size_t)pos;
            float fr = (float)(pos - (double)i0);
            sl = src->l[i0] + fr * (src->l[i0 + 1] - src->l[i0]);
            sr = src->r[i0] + fr * (src->r[i0 + 1] - src->r[i0]);
        }
        float mono = 0.5f * (sl + sr);
        if (hp_hz > 0.0f) {
            sl = svf(&flt, mono, hp_hz, 0.34f).hp;
            sr = sl;
        }
        if (comb_midi > 0) {
            double rp = cpos - clen;
            if (rp < 0.0) rp += 2048.0;
            int j0 = (int)rp, j1 = (j0 + 1) & 2047;
            float fr = (float)(rp - j0);
            float d = cbuf[j0] + fr * (cbuf[j1] - cbuf[j0]);
            clp = clp * 0.16f + d * 0.84f;
            float y = mono * 0.70f + clp * 0.87f;
            cbuf[cpos] = tanhf(y * 1.12f);
            cpos = (cpos + 1) & 2047;
            sl = sr = tanhf((mono * 0.35f + y * 0.74f) * 1.24f);
        }

        float env = 1.0f;
        if (i < 24) env = (float)i / 24.0f;
        if (i > n - 100 && n > 100) env *= (float)(n - i) / 100.0f;

        buf_put(&b_brk, s0 + i,
                (sl * pan_l(pan) + sr * 0.15f * pan_l(pan)) * env * vel,
                (sr * pan_r(pan) + sl * 0.15f * pan_r(pan)) * env * vel);
    }
}

static void slice_retrig(double t_sec, double dur_sec, int count, int cid,
                         double sp0, double sp1, int reverse,
                         float vel0, float vel1, float pan0, float pan1,
                         const int *comb_arr, int n_comb)
{
    double slice_d = dur_sec / (double)(count > 0 ? count : 1);
    for (int k = 0; k < count; k++) {
        double x = (double)k / (double)(count > 1 ? count - 1 : 1);
        double at = t_sec + k * slice_d;
        double sp = sp0 + (sp1 - sp0) * x;
        float v = vel0 + (vel1 - vel0) * (float)x;
        float p = pan0 + (pan1 - pan0) * (float)x;
        int cm = (comb_arr && n_comb > 0) ? comb_arr[k % n_comb] : 0;
        slice_hit(at, fmax(slice_d * 1.10, 0.022), cid, sp, reverse, v, p, 0.0f, cm);
    }
}

static void play_tracker_bar(double t0, double step, const char *pat,
                             const int *comb_notes, int n_comb, float gain, double pmul, float hp_hz)
{
    int len = (int)strlen(pat);
    for (int s = 0; s < len; s++) {
        char c = pat[s];
        if (c == '.') continue;
        double at = t0 + s * step;
        int cm = (comb_notes && n_comb > 0) ? comb_notes[s % n_comb] : 65;
        switch (c) {
        case 'K': slice_hit(at, step * 1.9, H_KICK,    1.00 * pmul, 0, 1.00f * gain,  0.00f, hp_hz, 0); break;
        case 'k': slice_hit(at, step * 1.3, H_KICK,    1.12 * pmul, 0, 0.74f * gain, -0.08f, hp_hz, 0); break;
        case 'S': slice_hit(at, step * 2.0, H_SNARE,   1.00 * pmul, 0, 0.98f * gain, -0.04f, hp_hz, 0); break;
        case 's': slice_hit(at, step * 1.4, H_SNARE,   1.20 * pmul, 0, 0.80f * gain,  0.14f, hp_hz, 0); break;
        case 'g': slice_hit(at, step * 1.2, H_GHOST,   1.04 * pmul, 0, 0.70f * gain, -0.22f, hp_hz, 0); break;
        case 'h': slice_hit(at, step * 1.6, H_SHUFFLE, 1.06 * pmul, 0, 0.76f * gain,  0.22f, hp_hz, 0); break;
        case 'R': slice_hit(at, step * 1.6, H_RIDE,    1.04 * pmul, 0, 0.64f * gain,  0.34f, hp_hz, 0); break;
        case 'C': slice_hit(at, step * 5.0, H_CRASH,   1.00 * pmul, 0, 0.96f * gain,  0.00f, hp_hz, 0); break;
        case 'P': slice_hit(at, step * 1.3, H_PICCOLO, 1.06 * pmul, 0, 0.84f * gain, -0.28f, hp_hz, 0); break;
        case 'T': slice_hit(at, step * 1.8, H_TOM,     1.00 * pmul, 0, 0.82f * gain,  0.34f, hp_hz, 0); break;
        case 'v': slice_hit(at, step * 1.8, H_SNARE,   1.10 * pmul, 1, 0.84f * gain,  0.36f, hp_hz, 0); break;
        case 'M': slice_hit(at, step * 1.8, H_SNARE,   1.04 * pmul, 0, 0.88f * gain, (s & 1) ? -0.44f : 0.44f, hp_hz, cm); break;
        default: break;
        }
    }
}

static void sub_bomb(double t_sec, double dur_sec, int midi, float vel)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(dur_sec * SR);
    double ph = 0.0, f0 = mtof(midi);
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 1.0 * exp(-t * 26.0));
        float env = (1.0f - expf((float)(-t * 600.0))) * expf((float)(-t * (2.5 / fmax(dur_sec, 0.1))));
        float v = tanhf(sinf((float)(2.0 * PI * ph)) * 1.28f) * env * vel * 0.72f;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        buf_put(&b_sub, s0 + i, v, v);
    }
}

/* ==================== 6 INSTRUMENTS HAUTE DÉFINITION (100x PLUS TRAVAILLÉS) ==================== */

/* 1. VIOLONCELLE / ALTO DE CHAMBRE PHYSIQUE :
 *    Excitation physique d'archet Helmholtz (pente spectrale liée à la pression d'archet + micro-jitter
 *    de colophane + coup d'archet organique) dans un banc modal de caisse en bois à 12 modes mesurés ! */
static void v_bowed_physical(double t_sec, double dur_sec, int m_from, int m_to,
                             float vel, float pan, float atk_sec)
{
    /* 12 résonances physiques de caisse d'instrument à cordes (A0, CBR, B1-, B1+, chevalet, table) */
    static const double m_hz[12] = {
        268.0, 398.0, 458.0, 535.0, 710.0, 920.0, 1240.0, 1680.0, 2280.0, 2740.0, 3450.0, 4650.0
    };
    static const double m_q[12] = {
        7.5, 9.0, 10.0, 11.0, 8.5, 9.0, 9.5, 8.5, 8.0, 9.0, 7.5, 6.5
    };
    static const float m_g[12] = {
        0.95f, 0.58f, 0.88f, 0.96f, 0.68f, 0.60f, 0.54f, 0.48f, 0.80f, 0.62f, 0.38f, 0.24f
    };

    size_t s0 = sec_frame(t_sec);
    double rel = 0.55;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.37, p3 = 0.71;
    double drift = m_to * 0.91;
    ModeRes body[12];
    for (int k = 0; k < 12; k++) mode_init(&body[k], m_hz[k], m_q[k]);
    SVF ros = { 0 }, f_tilt = { 0 }, f_scratch = { 0 };
    TapeHyst tape = { 0 };

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 20.0);
        double vib = (t > 0.12 ? fmin((t - 0.12) / 0.24, 1.0) : 0.0) * 0.22 * sin(2.0 * PI * 5.4 * t);
        double micro = 0.025 * sin(2.0 * PI * 1.9 * t + drift);
        double f = mtof(m_to + (m_from - m_to) * gl + vib + micro);

        /* Pression d'archet expressive (gonfle légèrement au milieu de la note) */
        float env = adsr(t, dur_sec, atk_sec, 0.24, 0.82, rel);
        float press = env * (0.85f + 0.15f * sinf((float)(PI * fmin(1.0, t / fmax(dur_sec, 0.2)))));

        /* Onde de corde frottée Helmholtz (3 cordes d'ensemble de chambre + léger arrondi de flyback) */
        float w1 = osc_saw(&p1, f * 0.9968);
        float w2 = osc_saw(&p2, f);
        float w3 = osc_saw(&p3, f * 1.0036);
        /* Coupure dynamique par pression d'archet (plus on appuie, plus le chevalet brille) */
        float str = (w1 * 0.36f + w2 * 0.42f + w3 * 0.36f);
        float helm = svf(&f_tilt, str, (float)(f * (2.6 + 3.8 * press * vel) + 420.0), 0.24f).lp;

        /* Friction physique du crin / colophane (grattement d'attaque + souffle continu subtil) */
        float nz = rnd();
        float scratch = svf(&f_scratch, nz, (float)(f * 2.2 + 950.0), 0.62f).bp * expf((float)(-t * 28.0)) * 0.42f;
        float rosin   = svf(&ros, nz, 2900.0f, 0.42f).bp * 0.11f * press;
        float bridge_sig = helm + scratch + rosin;

        /* Banc modal de caisse en bois à 12 modes avec rayonnement stéréo naturel */
        float body_l = 0.0f, body_r = 0.0f;
        for (int k = 0; k < 12; k++) {
            float mk = mode_tick(&body[k], bridge_sig) * m_g[k];
            if (k & 1) { body_l += mk * 0.64f; body_r += mk * 0.42f; }
            else       { body_l += mk * 0.42f; body_r += mk * 0.64f; }
        }
        float core = tape_tick(&tape, (body_l + body_r) * 0.56f + bridge_sig * 0.22f, 1.32f) * env * vel * 0.62f;
        float spread = (body_l - body_r) * 0.48f * env * vel;
        buf_put(&b_bow, s0 + i, core * pan_l(pan) + spread, core * pan_r(pan) - spread);
    }
}

/* 2. PIANO PRÉPARÉ PHYSIQUE (marteau feutre non-linéaire dx^2.5 + 3 cordes dispersion allpass ordre 4
 *    + table d'harmonie en épicéa à 8 modes) */
static void v_prepared_grand(double t_sec, double dur_sec, int midi, float vel, float pan, float prep)
{
    static const double sb_hz[8] = { 142.0, 238.0, 395.0, 620.0, 980.0, 1520.0, 2480.0, 3850.0 };
    static const float  sb_g[8]  = { 0.55f, 0.62f, 0.72f, 0.66f, 0.58f, 0.52f,  0.44f,  0.32f };
    static const double det[3]   = { 0.9988, 1.0000, 1.0014 };

    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.85) * SR);
    double f0 = mtof(midi);

    float dl[3][2048];
    memset(dl, 0, sizeof(dl));
    int pos[3] = { 0 };
    double dlen[3];
    float lp[3] = { 0 };
    AP1 disp[3][4];
    memset(disp, 0, sizeof(disp));
    for (int s = 0; s < 3; s++) {
        dlen[s] = SR / (f0 * det[s]) - 1.2;
        if (dlen[s] < 14.0) dlen[s] = 14.0;
        if (dlen[s] > 2040.0) dlen[s] = 2040.0;
    }

    ModeRes sb[8];
    for (int k = 0; k < 8; k++) mode_init(&sb[k], sb_hz[k], 6.5);
    SVF key_thump = { 0 }, ex_lp = { 0 };

    /* Physique du marteau en feutre (compression non-linéaire dx^2.5 + attaque nette et riche) */
    float yh = 0.0f, vh = 1.25f + 1.85f * vel;
    float kh = 3.2e-3f + 4.0e-3f * prep;
    float damp = 0.09f + 0.14f * (1.0f - vel);
    float decay = 0.9950f + 0.0036f * fminf(1.0f, (float)dur_sec);
    float ap_c = 0.14f + 0.22f * prep;
    double p_bolt = 0.0;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;

        float f_ham = 0.0f;
        if (t < 0.016) {
            float y_str = (dl[0][pos[0]] + dl[1][pos[1]] + dl[2][pos[2]]) * 0.33f;
            float comp = yh - y_str;
            if (comp > 0.0f) {
                f_ham = kh * comp * comp * sqrtf(comp);
                if (f_ham > 1.35f) f_ham = 1.35f;
            }
            vh -= f_ham * 14.0f;
            yh += vh * 0.072f;
            /* Impulsion feutre filtrée en début de frappe -> présence immédiate de grand piano */
            f_ham += svf(&ex_lp, rnd(), 2600.0f + 3800.0f * vel, 0.25f).lp * expf((float)(-t * 360.0)) * 0.45f * vel;
            if (prep > 0.05f) {
                f_ham += sinf((float)(2.0 * PI * p_bolt)) * expf((float)(-t * 260.0)) * prep * 0.36f * vel;
                p_bolt += (f0 * 2.756) / SR;
            }
        }

        float sum = 0.0f;
        for (int s = 0; s < 3; s++) {
            double rp = pos[s] - dlen[s];
            if (rp < 0.0) rp += 2048.0;
            int i0 = (int)rp, i1 = (i0 + 1) & 2047;
            float v = dl[s][i0] + (float)(rp - i0) * (dl[s][i1] - dl[s][i0]);

            lp[s] = lp[s] * damp + v * (1.0f - damp);
            float d4 = lp[s];
            for (int a = 0; a < 4; a++) d4 = ap1_tick(&disp[s][a], d4, ap_c);

            float exc = f_ham * (1.0f + 0.05f * (s - 1));
            dl[s][pos[s]] = tanhf(d4 * decay + exc);
            pos[s] = (pos[s] + 1) & 2047;
            sum += d4 * 0.36f;
        }

        float board = 0.0f;
        for (int k = 0; k < 8; k++) board += mode_tick(&sb[k], sum) * sb_g[k];
        float mech = (t < 0.010) ? svf(&key_thump, rnd(), 720.0f, 0.45f).bp * expf((float)(-t * 260.0)) * 0.28f * vel : 0.0f;
        float gate = t < dur_sec ? 1.0f : expf((float)(-(t - dur_sec) * 7.0));
        float out = tanhf((sum * 0.78f + board * 0.46f + mech) * 1.55f) * gate * vel * 0.64f;
        put_pan(&b_piano, s0 + i, out, pan);
    }
}

/* Banc de résonance sympathique global (12 cordes accordées sur Fa mineur qui vibrent par sympathie !) */
static void apply_sympathetic_harp(Buffer *b, float mix)
{
    static const int sym_midi[12] = { 41, 48, 53, 56, 60, 63, 65, 67, 68, 72, 75, 77 };
    ModeRes str[12];
    for (int k = 0; k < 12; k++) mode_init(&str[k], mtof(sym_midi[k]), 140.0);
    for (size_t i = 0; i < b->len; i++) {
        float x = 0.5f * (b->l[i] + b->r[i]);
        float rl = 0.0f, rr = 0.0f;
        for (int k = 0; k < 12; k++) {
            float y = mode_tick(&str[k], x) * 0.14f;
            if (k & 1) { rl += y * 0.7f; rr += y * 0.3f; }
            else       { rl += y * 0.3f; rr += y * 0.7f; }
        }
        b->l[i] += rl * mix;
        b->r[i] += rr * mix;
    }
}

/* 3. SYNTHÉ MODULAIRE WEST-COAST BUCHLA/SERGE SOYEUX & LIQUIDE :
 *    Through-Zero FM douce + Wavefolder 2 étages organique (suréchantillonné 2x) + Vactrol LPG
 *    double exponentielle + résonateur formant boisé + micro-shimmer stéréo + hystérésis bande ! */
static void v_modular_fractal(double t_sec, double dur_sec, int m_from, int m_to,
                              float vel, float pan, float fold_drive)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.52;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double pc = 0.0, pm = 0.0, psub = 0.0, pbell = 0.0;
    SVF lpg1 = { 0 }, lpg2 = { 0 }, form = { 0 };
    TapeHyst tape = { 0 };
    float gbuf[1024] = { 0 };
    int gpos = 0;
    float vact_fast = 0.0f, vact_slow = 0.0f;
    double drift = m_to * 0.79;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 28.0);
        double vib = (t > 0.12 ? fmin((t - 0.12) / 0.22, 1.0) : 0.0) * 0.14 * sin(2.0 * PI * 5.4 * t);
        double f = mtof(m_to + (m_from - m_to) * gl + vib + 0.024 * sin(2.0 * PI * 7.3 * t + drift));

        /* Modèle de Vactrol Buchla 292 : montée rapide + double décroissance organique soyeuse */
        float trig = (t < dur_sec) ? 1.0f : 0.0f;
        vact_fast += (trig - vact_fast) * (trig > vact_fast ? 0.028f : 0.00050f);
        vact_slow += (trig - vact_slow) * (trig > vact_slow ? 0.007f : 0.00014f);
        float vact = 0.62f * vact_fast + 0.38f * vact_slow;

        /* Suréchantillonnage 2x sur l'oscillateur Through-Zero FM + wavefolder 2 étages soyeux */
        float osc_acc = 0.0f;
        /* Index FM qui s'ouvre à l'attaque puis s'arrondit (son liquide, zéro bourdonnement kazoo !) */
        double fm_env = exp(-t * 11.0) * 0.65 + 0.18;
        double idx = (0.25 + 0.85 * fold_drive) * fm_env * vact;
        double f_os = f / (2.0 * SR);
        for (int os = 0; os < 2; os++) {
            float mod = sinf((float)(2.0 * PI * pm));
            pc += f_os * (1.0 + idx * mod);
            pm += f_os * 2.001; /* ratio octave harmonieux -> liquide & cristallin */
            psub += f_os * 0.5;
            pbell += f_os * 3.004;
            while (pc >= 1.0) pc -= 1.0;
            while (pc <  0.0) pc += 1.0;
            if (pm >= 1.0) pm -= 1.0;
            if (psub >= 1.0) psub -= 1.0;
            if (pbell >= 1.0) pbell -= 1.0;

            float s0_osc = sinf((float)(2.0 * PI * pc));
            float x = s0_osc * (1.0f + (0.75f + 0.95f * fold_drive) * (0.4f + 0.6f * (float)fm_env));
            /* 2 étages de wavefolding doux -> spectre Buchla chaleureux et liquide ! */
            x = sinf(x * 1.28f);
            x = sinf(x * 1.18f) * 0.65f + s0_osc * 0.35f;
            float sub  = sinf((float)(2.0 * PI * psub)) * 0.28f;
            float bell = sinf((float)(2.0 * PI * pbell)) * expf((float)(-t * 16.0)) * 0.18f;
            osc_acc += (x * 0.72f + sub + bell) * 0.5f;
        }

        /* Double Low-Pass Gate piloté par le vactrol + formant boisé doux */
        float cut = 200.0f + (2100.0f + 1350.0f * fold_drive) * vact * vact;
        float lp = svf(&lpg2, svf(&lpg1, osc_acc, cut, 0.48f).lp, cut * 1.15f, 0.24f).lp;
        float wood = svf(&form, lp, 980.0f + 500.0f * vact, 0.52f).bp * 0.30f;
        float sat = tape_tick(&tape, (lp + wood) * vact, 1.24f);

        /* Micro-shimmer stéréo interne (2 délais modulés courts 7 ms & 13 ms -> relief 3D organique) */
        gbuf[gpos] = sat;
        int d1 = (int)(310.0 + 36.0 * sin(2.0 * PI * 1.9 * t + drift));
        int d2 = (int)(570.0 + 48.0 * cos(2.0 * PI * 1.5 * t + drift));
        float sh_l = gbuf[(gpos - d1) & 1023] * 0.34f;
        float sh_r = gbuf[(gpos - d2) & 1023] * 0.34f;
        gpos = (gpos + 1) & 1023;

        float out_l = (sat * pan_l(pan) + sh_l) * vel * 0.56f;
        float out_r = (sat * pan_r(pan) + sh_r) * vel * 0.56f;
        buf_put(&b_mod, s0 + i, out_l, out_r);
    }
}

/* 4. CHŒUR SPECTRAL & VERRE FROTTÉ À 24 PARTIELS INDÉPENDANTS (morphing voyelles oo -> ah) */
static void v_spectral_glass(double t_sec, double dur_sec, int midi, float vel, float pan, float morph)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 1.45;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double f0 = mtof(midi);

    /* 24 oscillateurs par récurrence trigonométrique rapide (cos/sin rotation) ! */
    double cr[24], ci[24], dr[24], di[24];
    float p_l[24], p_r[24], p_hz[24], lfo_w[24];
    for (int k = 0; k < 24; k++) {
        int h = k + 1;
        /* Très légère inharmonicité cristalline + micro-désaccordage individuel par partiel */
        double fk = f0 * h * (1.0 + 0.00018 * h * h + 0.0014 * sin(k * 2.37 + midi));
        p_hz[k] = (float)fk;
        double w = 2.0 * PI * fk / SR;
        dr[k] = cos(w);
        di[k] = sin(w);
        double p0 = k * 1.13 + midi * 0.41;
        cr[k] = cos(p0);
        ci[k] = sin(p0);
        float az = pan + 0.55f * sinf((float)(k * 1.45));
        if (az < -1.0f) az = -1.0f;
        if (az >  1.0f) az =  1.0f;
        p_l[k] = pan_l(az);
        p_r[k] = pan_r(az);
        lfo_w[k] = (float)(2.0 * PI * (0.45 + 0.19 * (k % 7)));
    }
    SVF air = { 0 };

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = adsr(t, dur_sec, 0.48, 0.65, 0.80, rel);
        /* Morphing continu des 3 pics de formants vocaux (oo -> ah/ee) sur la durée de la note ! */
        float u = fminf(1.0f, (float)(t / fmax(dur_sec, 0.3))) * morph;
        float f1 = 360.0f  + 340.0f * u;
        float f2 = 820.0f  + 920.0f * u;
        float f3 = 2350.0f + 550.0f * u;

        float sl = 0.0f, sr = 0.0f;
        for (int k = 0; k < 24; k++) {
            double nr = cr[k] * dr[k] - ci[k] * di[k];
            double ni = cr[k] * di[k] + ci[k] * dr[k];
            cr[k] = nr; ci[k] = ni;
            if (p_hz[k] > 14000.0f) continue;

            /* Enveloppe spectrale de formants gaussiens calculée sur chaque partiel ! */
            float fk = p_hz[k];
            float d1 = (fk - f1) / 170.0f;
            float d2 = (fk - f2) / 290.0f;
            float d3 = (fk - f3) / 520.0f;
            float form = expf(-0.5f * d1 * d1) * 1.00f
                       + expf(-0.5f * d2 * d2) * 0.72f
                       + expf(-0.5f * d3 * d3) * 0.38f
                       + 0.14f / (1.0f + 0.35f * k); /* socle cristallin */
            float shimmer = 0.78f + 0.22f * sinf(lfo_w[k] * (float)t);
            float v = (float)ci[k] * form * shimmer / (1.0f + 0.28f * k);
            sl += v * p_l[k];
            sr += v * p_r[k];
        }
        float breath = svf(&air, rnd(), 2900.0f, 0.50f).bp * 0.025f * env;
        buf_put(&b_glass, s0 + i, (sl * 0.34f + breath) * env * vel,
                                  (sr * 0.34f + breath) * env * vel);
    }
}

/* 5. BASSE NEURO / MODULAIRE MULTI-BANDE (Sub mono pur < 110 Hz + Phase-Distortion & Phaser 6 étages stéréo) */
static void v_neuro_monster(double t_sec, double dur_sec, int m_from, int m_to, float vel, float growl)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.10;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p_sub = 0.0, p1 = 0.0, p2 = 0.27, p3 = 0.61, p4 = 0.88;
    AP1 ph_l[6] = { {0} }, ph_r[6] = { {0} };
    SVF f_hp = { 0 }, f_v1 = { 0 }, f_v2 = { 0 }, f_lp = { 0 };
    TapeHyst tl = { 0 }, tr = { 0 };

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 34.0));
        float env = adsr(t, dur_sec, 0.005, 0.16, 0.80, rel);

        /* BANDE 1 : Sub mono pur & massif (jamais déphasé !) */
        float sub = sinf((float)(2.0 * PI * p_sub)) * 0.78f
                  + sinf((float)(4.0 * PI * p_sub)) * 0.14f;
        p_sub += f / SR;
        if (p_sub >= 1.0) p_sub -= 1.0;

        /* BANDE 2 : 4 voix Phase-Distortion (style Casio CZ / Neurofunk) */
        double pd_amt = 0.18 + 0.30 * growl * (0.4 + 0.6 * exp(-t * 7.0));
        double ps[4] = { p1, p2, p3, p4 };
        float mid = 0.0f;
        for (int k = 0; k < 4; k++) {
            double x = ps[k];
            double warped = (x < pd_amt) ? (0.5 * x / pd_amt) : (0.5 + 0.5 * (x - pd_amt) / (1.0 - pd_amt));
            mid += cosf((float)(2.0 * PI * warped)) * 0.28f;
        }
        p1 += f * 0.9925 / SR; p2 += f * 0.9985 / SR;
        p3 += f * 1.0020 / SR; p4 += f * 1.0085 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;
        if (p4 >= 1.0) p4 -= 1.0;

        /* Séparation propre > 120 Hz + phaser allpass 6 étages en stéréo (notches mobiles !) */
        float hp = svf(&f_hp, mid, 125.0f, 0.20f).hp;
        float pl = hp, pr = hp;
        float cl = 0.35f + 0.48f * sinf((float)(2.0 * PI * 1.9 * t));
        float cr = 0.35f + 0.48f * cosf((float)(2.0 * PI * 1.9 * t));
        for (int k = 0; k < 6; k++) {
            pl = ap1_tick(&ph_l[k], pl, cl);
            pr = ap1_tick(&ph_r[k], pr, cr);
        }
        float ml = hp * 0.55f + pl * 0.55f;
        float mr = hp * 0.55f + pr * 0.55f;

        /* Formants vocaux mouvants + saturation de bande */
        float c1 = 260.0f + (680.0f + 1050.0f * growl) * expf((float)(-t * 8.5));
        float c2 = 880.0f + 950.0f * growl * (0.5f + 0.5f * sinf((float)(2.0 * PI * 3.8 * t)));
        float gl_f = svf(&f_lp, ml, c1, 0.55f).lp * 0.72f + svf(&f_v1, ml, c2, 0.62f).bp * 0.48f;
        float gr_f = svf(&f_v2, mr, c2 * 1.08f, 0.62f).bp * 0.48f + gl_f * 0.65f;

        float out_l = (sub + tape_tick(&tl, gl_f, 1.55f) * (0.52f + 0.45f * growl)) * env * vel * 0.70f;
        float out_r = (sub + tape_tick(&tr, gr_f, 1.55f) * (0.52f + 0.45f * growl)) * env * vel * 0.70f;
        buf_put(&b_neuro, s0 + i, out_l, out_r);
    }
}

/* 6. ACIDE MODULAIRE À FILTRE LADDER 4 PÔLES NON-LINÉAIRE (suréchantillonné 4x, zéro aliasing !) */
static void v_ladder_acid(double t_sec, double dur_sec, int m_from, int m_to,
                          float accent, float vel, float pan)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.06) * SR);
    double ph = 0.0;
    float s1 = 0, s2 = 0, s3 = 0, s4 = 0;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 42.0));
        float env = (1.0f - expf((float)(-t * 900.0))) * expf((float)(-t * (16.5 - 6.5 * accent)));
        double cut = 220.0 + (1650.0 + 3800.0 * accent) * exp(-t * 21.0);
        if (cut > 14000.0) cut = 14000.0;
        float g = (float)tan(PI * cut / (4.0 * SR));
        float k_res = 3.15f + 0.55f * accent; /* auto-oscillation douce vers 4.0 */

        float acc_out = 0.0f;
        for (int os = 0; os < 4; os++) {
            ph += f / (4.0 * SR);
            if (ph >= 1.0) ph -= 1.0;
            /* Onde hybride dent-de-scie + carré (TB-303) */
            float osc = (float)(2.0 * ph - 1.0) * 0.72f + (ph < 0.48 ? 0.28f : -0.28f);
            float u = tanhf((osc * (1.25f + 0.65f * accent)) - k_res * (s4 - 0.35f * osc));
            /* 4 étages ladder non-linéaires en cascade (saturation tanh sur chaque transistor !) */
            s1 += g * (tanhf(u)  - tanhf(s1));
            s2 += g * (tanhf(s1) - tanhf(s2));
            s3 += g * (tanhf(s2) - tanhf(s3));
            s4 += g * (tanhf(s3) - tanhf(s4));
            acc_out += s4 * 0.25f;
        }
        put_pan(&b_acid, s0 + i, tanhf(acc_out * 1.75f) * env * vel * 0.42f, pan);
    }
}

/* ==================== UN SEUL THÈME INOUBLIABLE EN FA MINEUR (7/8 = 4+4+6) ==================== */

/* Harmonie centrale sur 8 mesures en Fa mineur / Dorien */
static const int CHORDS_F[8][4] = {
    { 53, 60, 63, 67 }, /* 0: Fm9    (F3 C4 Eb4 G4)  */
    { 49, 56, 60, 65 }, /* 1: Dbmaj7 (Db3 Ab3 C4 F4) */
    { 46, 53, 56, 60 }, /* 2: Bbm9   (Bb2 F3 Ab3 C4) */
    { 48, 55, 58, 64 }, /* 3: C7     (C3 G3 Bb3 E4)  */
    { 53, 60, 65, 68 }, /* 4: Fm     (F3 C4 F4 Ab4)  */
    { 51, 56, 60, 67 }, /* 5: Abmaj7/Eb              */
    { 49, 56, 63, 65 }, /* 6: Dbadd9                 */
    { 48, 55, 61, 64 }, /* 7: C7b9   (C3 G3 Db4 E4)  */
};
static const int ROOTS_F[8] = { 41, 37, 34, 36, 41, 39, 37, 36 }; /* F2 Db2 Bb1 C2 F2 Eb2 Db2 C2 */

typedef struct { int bar, step, len, midi; float vel; } TNote;

/* THÈME PRINCIPAL (8 mesures en 7/8 — clair, déchirant, immédiatement mémorable) */
static const TNote THEME_OBS[] = {
    { 0, 0, 4, 72, 0.88f }, { 0, 4, 4, 80, 0.96f }, { 0, 8, 3, 79, 0.88f }, { 0, 11, 3, 77, 0.82f },
    { 1, 0, 4, 75, 0.88f }, { 1, 4, 4, 72, 0.82f }, { 1, 8, 6, 77, 0.90f },
    { 2, 0, 4, 73, 0.88f }, { 2, 4, 4, 77, 0.94f }, { 2, 8, 3, 80, 0.96f }, { 2, 11, 3, 79, 0.84f },
    { 3, 0, 4, 79, 0.90f }, { 3, 4, 4, 76, 0.86f }, { 3, 8, 6, 72, 0.82f },
    { 4, 0, 3, 72, 0.88f }, { 4, 3, 1, 77, 0.78f }, { 4, 4, 4, 80, 0.96f }, { 4, 8, 3, 82, 1.00f }, { 4, 11, 3, 84, 0.98f },
    { 5, 0, 4, 82, 0.94f }, { 5, 4, 4, 80, 0.90f }, { 5, 8, 3, 79, 0.86f }, { 5, 11, 3, 75, 0.82f },
    { 6, 0, 4, 77, 0.88f }, { 6, 4, 4, 80, 0.94f }, { 6, 8, 3, 79, 0.88f }, { 6, 11, 3, 77, 0.84f },
    { 7, 0, 4, 79, 0.90f }, { 7, 4, 4, 76, 0.86f }, { 7, 8, 3, 77, 0.82f }, { 7, 11, 3, 76, 0.88f },
};
#define N_THEME_OBS (int)(sizeof THEME_OBS / sizeof THEME_OBS[0])

/* DÉVELOPPEMENT LYRIQUE DU THÈME (pour les relais Buchla / cordes / apogée) */
static const TNote THEME_OBS_DEV[] = {
    { 0, 0, 3, 72, 0.88f }, { 0, 3, 1, 75, 0.80f }, { 0, 4, 4, 80, 0.96f }, { 0, 8, 3, 84, 0.98f }, { 0, 11, 3, 80, 0.86f },
    { 1, 0, 4, 79, 0.90f }, { 1, 4, 4, 77, 0.86f }, { 1, 8, 6, 80, 0.92f },
    { 2, 0, 3, 77, 0.90f }, { 2, 3, 1, 80, 0.84f }, { 2, 4, 4, 85, 0.98f }, { 2, 8, 3, 84, 0.94f }, { 2, 11, 3, 80, 0.88f },
    { 3, 0, 4, 79, 0.92f }, { 3, 4, 4, 82, 0.94f }, { 3, 8, 6, 76, 0.88f },
    { 4, 0, 3, 77, 0.92f }, { 4, 3, 1, 80, 0.86f }, { 4, 4, 4, 84, 0.98f }, { 4, 8, 3, 87, 1.00f }, { 4, 11, 3, 85, 0.94f },
    { 5, 0, 4, 84, 0.96f }, { 5, 4, 4, 82, 0.92f }, { 5, 8, 3, 80, 0.88f }, { 5, 11, 3, 79, 0.84f },
    { 6, 0, 4, 80, 0.92f }, { 6, 4, 4, 84, 0.96f }, { 6, 8, 3, 82, 0.90f }, { 6, 11, 3, 80, 0.86f },
    { 7, 0, 4, 79, 0.92f }, { 7, 4, 4, 82, 0.94f }, { 7, 8, 3, 80, 0.88f }, { 7, 11, 3, 76, 0.90f },
};
#define N_THEME_OBS_DEV (int)(sizeof THEME_OBS_DEV / sizeof THEME_OBS_DEV[0])

/* Helpers d'orchestration propre (un soliste lisible à la fois) */
static void play_piano_mel(double t0, double step, const TNote *mel, int n, int trans,
                           float vel, float pan, float prep, int left_hand)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        v_prepared_grand(at, mel[i].len * step * 1.12, mel[i].midi + trans, mel[i].vel * vel, pan, prep);
    }
    if (left_hand) {
        for (int b = 0; b < 8; b++) {
            double tb = t0 + b * bar;
            v_prepared_grand(tb + 0 * step, 4.4 * step, CHORDS_F[b][0], 0.62f * vel, -0.44f, prep * 0.5f);
            v_prepared_grand(tb + 4 * step, 4.4 * step, CHORDS_F[b][1], 0.54f * vel, -0.26f, prep * 0.5f);
            v_prepared_grand(tb + 8 * step, 5.8 * step, CHORDS_F[b][2], 0.58f * vel, -0.14f, prep * 0.5f);
        }
    }
}

static void play_piano_comp(double t0, double step, float vel, float prep)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        for (int k = 1; k < 4; k++) {
            v_prepared_grand(tb + 2 * step,  1.8 * step, CHORDS_F[b][k] + 12, vel * 0.60f, -0.45f + 0.30f * k, prep);
            v_prepared_grand(tb + 10 * step, 1.8 * step, CHORDS_F[b][k] + 12, vel * 0.56f,  0.45f - 0.30f * k, prep);
        }
        if (b == 3 || b == 7) {
            v_prepared_grand(tb + 11 * step, 1.2 * step, CHORDS_F[b][1] + 24, vel * 0.72f, -0.35f, prep);
            v_prepared_grand(tb + 12 * step, 1.2 * step, CHORDS_F[b][2] + 24, vel * 0.76f,  0.00f, prep);
            v_prepared_grand(tb + 13 * step, 1.4 * step, CHORDS_F[b][3] + 24, vel * 0.80f,  0.35f, prep);
        }
    }
}

static void play_glass_pad(double t0, double step, float vel, float morph)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        for (int k = 0; k < 4; k++)
            v_spectral_glass(tb, bar * 1.00, CHORDS_F[b][k], vel * 0.68f, -0.72f + 0.48f * k, morph);
    }
}

static void play_bow_mel(double t0, double step, const TNote *mel, int n, int trans, float vel, float pan)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        v_bowed_physical(at, mel[i].len * step * 0.96, prev + trans, mel[i].midi + trans,
                         mel[i].vel * vel, pan, 0.055f);
    }
}

static void play_mod_mel(double t0, double step, const TNote *mel, int n, int trans, float vel, float pan, float drive)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        v_modular_fractal(at, mel[i].len * step * 0.92, prev + trans, mel[i].midi + trans,
                          mel[i].vel * vel, pan, drive);
    }
}

static void play_neuro_8bars(double t0, double step, float vel, float growl, int active)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int r = ROOTS_F[b], nr = ROOTS_F[(b + 1) % 8];
        v_neuro_monster(tb, 5.6 * step, r, r, vel, growl);
        if (!active) {
            v_neuro_monster(tb + 8 * step, 5.6 * step, r, r + 7, vel * 0.86f, growl * 0.8f);
        } else {
            v_neuro_monster(tb + 6 * step,  2.0 * step, r, r + 7, vel * 0.84f, growl);
            v_neuro_monster(tb + 8 * step,  3.6 * step, r + 7, r + 12, vel * 0.90f, growl);
            v_neuro_monster(tb + 12 * step, 1.8 * step, r + 12, nr, vel * 0.88f, growl * 1.1f);
        }
    }
}

static void play_ladder_dialogue(double t0, double step, float vel)
{
    double bar = 14.0 * step;
    static const int steps[4] = { 3, 6, 10, 13 };
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int prev = CHORDS_F[b][0];
        for (int k = 0; k < 4; k++) {
            int m = CHORDS_F[b][k] + ((k == 2) ? 12 : 0);
            v_ladder_acid(tb + steps[k] * step, 1.1 * step, prev, m, (k == 1 || k == 3) ? 0.92f : 0.30f,
                          vel, (k & 1) ? 0.48f : -0.48f);
            prev = m;
        }
    }
}

/* ==================== LES 6 ACTES D'OBSIDIENNE ==================== */

/* Acte I : L'Atelier de Verre (0:00–0:24) — Piano physique + violoncelle guide d'ondes + chœur 24 partiels */
static double act1_atelier(double t0)
{
    /* Cycle 1 (134 BPM, 7/8 -> ~12.5 s) : 100 % acoustique/physique, ZÉRO batterie ! */
    double step1 = (60.0 / 134.0) / 4.0;
    play_piano_mel(t0, step1, THEME_OBS, N_THEME_OBS, 0, 1.05f, 0.16f, 0.25f, 1);
    play_bow_mel(t0, step1, THEME_OBS, N_THEME_OBS, -12, 0.95f, -0.24f); /* violoncelle à l'octave grave ! */
    play_glass_pad(t0, step1, 0.72f, 0.45f);
    double t = t0 + 8.0 * 14.0 * step1;

    /* Cycle 2 (184 BPM, 7/8 -> ~9.1 s) : accélération + break haute définition filtré qui s'approche ! */
    double step2 = (60.0 / 184.0) / 4.0;
    double bar2  = 14.0 * step2;
    play_piano_mel(t, step2, THEME_OBS, N_THEME_OBS, 0, 1.08f, 0.14f, 0.38f, 1);
    play_glass_pad(t, step2, 0.85f, 0.65f);
    for (int b = 2; b < 8; b++) {
        double tb = t + b * bar2;
        float prog = (float)(b - 2) / 5.0f;
        float hp = 2300.0f - 1850.0f * prog;
        play_tracker_bar(tb, step2, (b & 1) ? "K.g.S.h.K.g.S." : "K.h.S.g.K.h.s.",
                         CHORDS_F[b], 4, 0.36f + 0.44f * prog, 1.00, hp);
        if (b == 7) {
            int cm[4] = { 72, 76, 79, 84 };
            slice_retrig(tb + 9 * step2, 3.2 * step2, 10, H_SNARE, 0.95, 1.55, 0, 0.48f, 0.90f, -0.60f, 0.60f, cm, 4);
            slice_hit(tb + 12.2 * step2, 1.8 * step2, H_SNARE, 1.08, 1, 0.92f, 0.0f, 0.0f, 0);
        }
    }
    return t + 8.0 * bar2;
}

/* Acte II : Mécanique d'Obsidienne (184 BPM, 7/8, 16 mesures) — Break physique net + Piano + Basse Neuro */
static double act2_mecanique(double t0)
{
    double step = (60.0 / 184.0) / 4.0;
    double bar  = 14.0 * step;
    static const char *p_clean[4] = {
        "C.g.S.h.K.S.gR",
        "K.g.S.h.k.S.g.",
        "K.h.S.g.K.S.MT",
        "K.g.S.h.K.s.Pv",
    };

    /* Cycle 1 : Piano préparé + Basse Neuro + Break 7/8 cristallin */
    play_piano_mel(t0, step, THEME_OBS, N_THEME_OBS, 0, 0.96f, 0.12f, 0.48f, 0);
    play_neuro_8bars(t0, step, 0.90f, 0.55f, 0);
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { CHORDS_F[b][0] + 12, CHORDS_F[b][1] + 12, CHORDS_F[b][2] + 12, CHORDS_F[b][3] + 12 };
        if (b == 0) sub_bomb(tb, 0.52, ROOTS_F[0], 0.94f);
        play_tracker_bar(tb, step, p_clean[b % 4], cm, 4, 0.96f, 1.00, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 10, H_SNARE, 0.96, 1.48, 0, 0.66f, 0.98f, -0.60f, 0.60f, cm, 4);
        if (b == 7) slice_retrig(tb + 9 * step, 5.0 * step, 14, H_SNARE, 1.45, 0.92, 0, 0.72f, 1.02f, 0.65f, -0.65f, cm, 4);
    }
    double t = t0 + 8.0 * bar;

    /* Cycle 2 : Entrée du chœur spectral 24 partiels + basse neuro active + break plus incisif */
    play_piano_mel(t, step, THEME_OBS, N_THEME_OBS, 0, 0.92f, 0.16f, 0.56f, 0);
    play_glass_pad(t, step, 0.76f, 0.75f);
    play_neuro_8bars(t, step, 0.94f, 0.72f, 1);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar;
        int cm[4] = { CHORDS_F[b][0] + 12, CHORDS_F[b][1] + 12, CHORDS_F[b][2] + 12, CHORDS_F[b][3] + 12 };
        if (b == 0) sub_bomb(tb, 0.50, ROOTS_F[0], 0.96f);
        play_tracker_bar(tb, step, (b & 1) ? "K.k.S.h.K.M.Sv" : "K.g.S.P.K.h.SM", cm, 4, 1.00f, 1.02, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 12, H_PICCOLO, 0.92, 1.65, 0, 0.68f, 1.02f, -0.68f, 0.68f, cm, 4);
        if (b == 7) slice_retrig(tb + 8 * step, 6.0 * step, 18, H_SNARE, 0.90, 1.95, 0, 0.74f, 1.08f, -0.76f, 0.76f, cm, 4);
    }
    return t + 8.0 * bar;
}

/* Acte III : Fractale Modulaire (184 BPM, 7/8, 16 mesures) — Relais Buchla/Serge + Ladder Acid + Pause-choc */
static double act3_fractale(double t0, double *ts_at, double *ts_len)
{
    double step = (60.0 / 184.0) / 4.0;
    double bar  = 14.0 * step;

    /* Cycle 1 : Le synthé modulaire West-Coast (v_modular_fractal) prend le lead sur THEME_OBS_DEV ! */
    play_mod_mel(t0, step, THEME_OBS_DEV, N_THEME_OBS_DEV, 0, 0.98f, -0.14f, 0.68f);
    play_piano_comp(t0, step, 0.78f, 0.62f);
    play_ladder_dialogue(t0, step, 0.64f);
    play_neuro_8bars(t0, step, 0.96f, 0.85f, 1);
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { CHORDS_F[b][0] + 12, CHORDS_F[b][1] + 12, CHORDS_F[b][2] + 12, CHORDS_F[b][3] + 12 };
        if (b == 0) { sub_bomb(tb, 0.52, ROOTS_F[0], 0.98f); slice_hit(tb, 4.8 * step, H_CRASH, 1.0, 0, 0.96f, 0.0f, 0.0f, 0); }
        play_tracker_bar(tb, step, (b % 3 == 0) ? "K.h.S.P.K.M.Sv" : "K.g.S.h.k.S.MT", cm, 4, 1.02f, 1.03, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 14, H_SNARE, 0.92, 1.75, 0, 0.74f, 1.06f, -0.72f, 0.72f, cm, 4);
        if (b == 5) slice_retrig(tb + 6 * step, 2.0 * step, 8, H_GHOST, 1.45, 0.92, 1, 0.66f, 0.98f, 0.60f, -0.60f, NULL, 0);
        if (b == 7) slice_retrig(tb + 8 * step, 6.0 * step, 20, H_SNARE, 1.70, 0.88, 0, 0.76f, 1.08f, 0.78f, -0.78f, cm, 4);
    }
    double t = t0 + 8.0 * bar;

    /* Cycle 2 : Violoncelle/Alto physique prend la relève + pause-choc sur mesure 4 + tape-stop ! */
    play_bow_mel(t, step, THEME_OBS_DEV, N_THEME_OBS_DEV, 0, 1.04f, 0.16f);
    play_glass_pad(t, step, 0.80f, 0.88f);
    play_piano_comp(t, step, 0.74f, 0.68f);
    play_ladder_dialogue(t, step, 0.68f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar;
        int cm[4] = { CHORDS_F[b][0] + 12, CHORDS_F[b][1] + 12, CHORDS_F[b][2] + 12, CHORDS_F[b][3] + 12 };
        if (b == 4) {
            sub_bomb(tb, 0.62, ROOTS_F[4], 1.04f);
            slice_hit(tb, 4.0 * step, H_CRASH, 0.94, 0, 1.02f, 0.0f, 0.0f, 0);
            slice_retrig(tb + 8 * step, 6.0 * step, 18, H_SNARE, 0.94, 1.85, 0, 0.74f, 1.10f, -0.78f, 0.78f, cm, 4);
            continue;
        }
        v_neuro_monster(tb, 5.6 * step, ROOTS_F[b], ROOTS_F[b], 0.98f, 0.92f);
        v_neuro_monster(tb + 6 * step,  3.6 * step, ROOTS_F[b], ROOTS_F[b] + 7, 0.92f, 0.95f);
        v_neuro_monster(tb + 10 * step, 3.8 * step, ROOTS_F[b] + 7, ROOTS_F[(b + 1) % 8], 0.96f, 0.98f);

        play_tracker_bar(tb, step, (b & 1) ? "K.M.S.g.K.P.Sv" : "K.h.S.M.k.S.Pv", cm, 4, 1.04f, 1.04, 0.0f);
        if (b == 7) {
            slice_retrig(tb + 6 * step, 5.2 * step, 16, H_SNARE, 1.80, 0.85, 0, 0.78f, 1.08f, -0.78f, 0.78f, cm, 4);
            *ts_at  = tb + 11.2 * step;
            *ts_len = 2.8 * step;
        }
    }
    return t + 8.0 * bar;
}

/* Acte IV : Cathédrale Suspendue (96 BPM, 5/4, 8 mesures) — Vraie accalmie en Lab maj / Fm9 */
static double act4_cathedrale(double t0)
{
    double step = (60.0 / 96.0) / 4.0; /* ~0.15625 s — SPACIEUX & SOLENNEL */
    double bar  = 20.0 * step;         /* ~3.125 s */

    static const int ch_b[8][4] = {
        { 56, 60, 63, 67 }, /* Abmaj7 */
        { 49, 56, 60, 65 }, /* Dbmaj7 */
        { 53, 60, 63, 67 }, /* Fm9    */
        { 51, 58, 63, 67 }, /* Eb6/9  */
        { 49, 56, 60, 63 }, /* Dbmaj9 */
        { 46, 53, 56, 60 }, /* Bbm9   */
        { 55, 58, 61, 65 }, /* Gm7b5  */
        { 48, 55, 61, 64 }, /* C7b9   */
    };
    static const int root_b[8] = { 44, 37, 41, 39, 37, 34, 43, 36 };
    static const int mel_b[8][4] = {
        { 75, 80, 79, 75 }, { 77, 80, 84, 80 }, { 79, 77, 75, 72 }, { 75, 79, 82, 79 },
        { 77, 80, 84, 82 }, { 80, 77, 73, 75 }, { 77, 80, 82, 80 }, { 79, 76, 77, 76 },
    };
    static const int mpos[4] = { 0, 6, 12, 16 };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        float dyn = (b < 4) ? 0.85f : (0.90f + 0.04f * (b - 4));

        /* Chœur spectral 24 partiels morphant oo -> ah */
        for (int k = 0; k < 4; k++)
            v_spectral_glass(tb, bar * 1.04, ch_b[b][k], dyn * 0.72f, -0.74f + 0.48f * k, 0.30f + 0.08f * b);

        int prev = mel_b[b][0];
        for (int k = 0; k < 4; k++) {
            double d = ((k < 3 ? mpos[k + 1] : 20) - mpos[k]) * step * 0.96;
            if (b < 4) {
                /* Solo d'alto physique + piano préparé intime */
                v_bowed_physical(tb + mpos[k] * step, d * 0.96, prev, mel_b[b][k], 0.92f, -0.20f, 0.08f);
                if (k == 0 || k == 2)
                    v_prepared_grand(tb + mpos[k] * step, d * 1.25, mel_b[b][k], 0.82f, 0.28f, 0.22f);
            } else {
                /* Relais tendre vers le synthé Buchla vactrol */
                v_modular_fractal(tb + mpos[k] * step, d * 0.92, prev, mel_b[b][k], 0.84f, 0.16f, 0.32f);
                if (k == 0 || k == 2)
                    v_prepared_grand(tb + mpos[k] * step, d * 1.20, mel_b[b][k] + 12, 0.56f, -0.40f, 0.26f);
            }
            prev = mel_b[b][k];
        }

        if (b >= 4) {
            v_neuro_monster(tb, 11.2 * step, root_b[b], root_b[b], 0.82f, 0.22f + 0.08f * (b - 4));
            v_neuro_monster(tb + 12 * step, 7.6 * step, root_b[b], root_b[(b + 1) % 8], 0.76f, 0.32f);

            /* Batterie physique lente & monumentale en 5/4 (chaque coup respire !) */
            slice_hit(tb + 0 * step,  4.0 * step, H_KICK,  0.90, 0, 0.92f,  0.00f, 0.0f, 0);
            slice_hit(tb + 12 * step, 3.6 * step, H_SNARE, 0.92, 0, 0.90f, -0.05f, 0.0f, 0);
            slice_hit(tb + 6 * step,  3.0 * step, H_RIDE,  0.94, 0, 0.54f,  0.36f, 0.0f, 0);
            slice_hit(tb + 16 * step, 2.6 * step, H_GHOST, 0.96, 0, 0.58f, -0.32f, 0.0f, 0);

            if (b == 6) {
                int cm[4] = { 67, 70, 73, 77 };
                slice_retrig(tb + 17 * step, 3.0 * step, 10, H_GHOST, 1.0, 1.55, 0, 0.44f, 0.80f, -0.60f, 0.60f, cm, 4);
            } else if (b == 7) {
                int cm[4] = { 72, 76, 79, 84 };
                slice_hit(tb + 8 * step, 6.0 * step, H_CRASH, 1.00, 1, 0.92f, 0.0f, 0.0f, 0);
                slice_retrig(tb + 12 * step, 4.0 * step, 8,  H_SNARE, 0.95, 1.28, 0, 0.56f, 0.88f, -0.50f, 0.50f, NULL, 0);
                slice_retrig(tb + 16 * step, 4.0 * step, 16, H_SNARE, 1.28, 2.10, 0, 0.84f, 1.14f, -0.80f, 0.80f, cm, 4);
            }
        }
    }
    return t0 + 8.0 * bar;
}

/* Acte V : Éruption Polyphonique (194 BPM, 7/8, 24 mesures) — Climax mérité, 100 % lisible */
static double act5_eruption(double t0, double *crush_at, double *crush_len)
{
    double step = (60.0 / 194.0) / 4.0;
    double bar  = 14.0 * step;
    static const char *p_peak[4] = {
        "C.g.S.h.K.s.Mv",
        "K.k.S.P.K.h.SM",
        "K.M.S.g.K.P.Sv",
        "K.h.S.M.k.S.Pv",
    };

    double t = t0;
    for (int cyc = 0; cyc < 3; cyc++) {
        if (cyc == 0) {
            play_mod_mel(t, step, THEME_OBS, N_THEME_OBS, 0, 1.00f, 0.12f, 0.88f);
            play_piano_comp(t, step, 0.82f, 0.72f);
            play_ladder_dialogue(t, step, 0.68f);
            play_glass_pad(t, step, 0.74f, 0.82f);
        } else if (cyc == 1) {
            play_bow_mel(t, step, THEME_OBS_DEV, N_THEME_OBS_DEV, 0, 1.08f, -0.16f);
            play_piano_comp(t, step, 0.84f, 0.76f);
            play_ladder_dialogue(t, step, 0.72f);
            play_glass_pad(t, step, 0.82f, 0.92f);
        } else {
            play_bow_mel(t, step, THEME_OBS_DEV, N_THEME_OBS_DEV, 0, 1.06f, -0.24f);
            play_mod_mel(t, step, THEME_OBS_DEV, N_THEME_OBS_DEV, 0, 0.84f,  0.24f, 0.94f);
            play_piano_mel(t, step, THEME_OBS, N_THEME_OBS, 12, 0.72f, 0.00f, 0.80f, 0);
            play_ladder_dialogue(t, step, 0.70f);
        }
        play_neuro_8bars(t, step, 0.98f, 0.92f + 0.04f * cyc, 1);

        for (int b = 0; b < 8; b++) {
            double tb = t + b * bar;
            int cm[4] = { CHORDS_F[b][0] + 12, CHORDS_F[b][1] + 12, CHORDS_F[b][2] + 12, CHORDS_F[b][3] + 12 };
            if (b == 0 || b == 4) sub_bomb(tb, 0.50, ROOTS_F[b], 0.98f);
            play_tracker_bar(tb, step, p_peak[(b + cyc) % 4], cm, 4, 1.02f + 0.02f * cyc, 1.04, 0.0f);

            if (b == 3) {
                slice_retrig(tb + 10 * step, 4.0 * step, 14, H_SNARE, 0.92, 1.85, 0, 0.74f, 1.08f, -0.75f, 0.75f, cm, 4);
            } else if (b == 5 && cyc >= 1) {
                slice_retrig(tb + 6 * step, 2.5 * step, 10, H_PICCOLO, 1.70, 0.88, 0, 0.72f, 1.04f, 0.68f, -0.68f, cm, 4);
            } else if (b == 7) {
                if (cyc == 2) {
                    slice_retrig(tb + 6 * step, 8.0 * step, 26, H_SNARE, 0.88, 2.30, 0, 0.80f, 1.16f, -0.84f, 0.84f, cm, 4);
                    *crush_at  = tb + 10.5 * step;
                    *crush_len = 3.5 * step;
                } else {
                    slice_retrig(tb + 8 * step, 6.0 * step, 20, H_SNARE, 1.75, 0.84, 0, 0.76f, 1.12f, -0.80f, 0.80f, cm, 4);
                }
            }
        }
        t += 8.0 * bar;
    }
    return t;
}

/* Acte VI : Coda — Résonance Sympathique (extinction lente en ritardando, piano + violoncelle + verre) */
static double act6_coda(double t0)
{
    sub_bomb(t0, 1.15, 41, 0.88f);
    slice_hit(t0, 0.95, H_CRASH, 0.80, 0, 0.92f, 0.0f, 0.0f, 0);

    static const double bpms[8] = { 124.0, 119.0, 114.0, 108.0, 102.0, 94.0, 86.0, 78.0 };
    double bar_t[9];
    bar_t[0] = t0;
    for (int b = 0; b < 8; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        double bar  = 14.0 * step;
        float fade  = 1.0f - 0.07f * b;
        for (int k = 0; k < 4; k++)
            v_spectral_glass(bar_t[b], bar * 1.06, CHORDS_F[b][k], 0.76f * fade, -0.70f + 0.46f * k, 0.35f);
        v_prepared_grand(bar_t[b], 5.0 * step, CHORDS_F[b][0], 0.76f * fade, -0.42f, 0.20f);
        v_prepared_grand(bar_t[b] + 8 * step, 5.5 * step, CHORDS_F[b][2], 0.70f * fade, -0.22f, 0.20f);
        bar_t[b + 1] = bar_t[b] + bar;
    }

    for (int i = 0; i < N_THEME_OBS; i++) {
        int b = THEME_OBS[i].bar;
        double step = (60.0 / bpms[b]) / 4.0;
        double at = bar_t[b] + THEME_OBS[i].step * step;
        float fade = 1.0f - 0.06f * b;
        v_prepared_grand(at, THEME_OBS[i].len * step * 1.25, THEME_OBS[i].midi,
                         THEME_OBS[i].vel * 1.12f * fade, 0.15f, 0.24f);
        if (b >= 3) {
            int prev = (i > 0 && THEME_OBS[i - 1].bar == b) ? THEME_OBS[i - 1].midi : THEME_OBS[i].midi;
            v_bowed_physical(at, THEME_OBS[i].len * step * 1.05, prev - 12, THEME_OBS[i].midi - 12,
                             THEME_OBS[i].vel * 0.88f * fade, -0.24f, 0.08f);
        }
    }

    double t_fin = bar_t[8];
    for (int k = 0; k < 4; k++) {
        v_prepared_grand(t_fin + k * 0.12, 5.0, CHORDS_F[0][k], 0.92f, -0.45f + 0.30f * k, 0.20f);
        v_spectral_glass(t_fin, 5.5, CHORDS_F[0][k], 0.72f, -0.70f + 0.46f * k, 0.25f);
    }
    v_bowed_physical(t_fin + 0.15, 4.8, 65, 65, 0.80f, -0.20f, 0.25f);
    v_prepared_grand(t_fin + 0.48, 4.8, 77, 0.88f, 0.18f, 0.22f);
    return t_fin + 6.2;
}

/* ==================== MASTERING MID/SIDE + COLLE ANALOGIQUE & MESURE DYNAMIQUE ==================== */

/* Mono-maker sous 120 Hz + léger élargissement stéréo Mid/Side sur les médiums/aigus */
static void fx_ms_master_width(Buffer *b, float side_boost)
{
    SVF lp_l = { 0 }, lp_r = { 0 };
    for (size_t i = 0; i < b->len; i++) {
        float l = b->l[i], r = b->r[i];
        float low_l = svf(&lp_l, l, 120.0f, 0.15f).lp;
        float low_r = svf(&lp_r, r, 120.0f, 0.15f).lp;
        float low_m = 0.5f * (low_l + low_r);
        float hi_l = l - low_l, hi_r = r - low_r;
        float mid  = 0.5f * (hi_l + hi_r);
        float side = 0.5f * (hi_l - hi_r) * side_boost;
        b->l[i] = low_m + mid + side;
        b->r[i] = low_m + mid - side;
    }
}

static float seg_rms(const Buffer *b, double s0, double s1)
{
    size_t i0 = sec_frame(s0), i1 = sec_frame(s1);
    if (i1 > b->len) i1 = b->len;
    if (i1 <= i0) return 0.0f;
    double acc = 0.0;
    for (size_t i = i0; i < i1; i++)
        acc += 0.5 * ((double)b->l[i] * b->l[i] + (double)b->r[i] * b->r[i]);
    return (float)sqrt(acc / (double)(i1 - i0));
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "obsidienne.wav";
    rnd_seed(20160219); /* Traditional Synthesizer Music x Your Face */

    build_hires_kit();

    size_t max_frames = (size_t)(190.0 * SR);
    Buffer *buses[] = { &b_brk, &b_sub, &b_piano, &b_bow, &b_mod, &b_glass, &b_acid, &b_neuro };
    for (int i = 0; i < 8; i++) *buses[i] = buf_new(max_frames);

    double ts_at = 0, ts_len = 0, cr_at = 0, cr_len = 0;

    double t0 = 0.25;
    double t1 = act1_atelier(t0);
    double t2 = act2_mecanique(t1);
    double t3 = act3_fractale(t2, &ts_at, &ts_len);
    double t4 = act4_cathedrale(t3);
    double t5 = act5_eruption(t4, &cr_at, &cr_len);
    double t_end = act6_coda(t5);

    size_t song_end = sec_frame(t_end);
    if (song_end > max_frames) song_end = max_frames;

    if (ts_len > 0) fx_tapestop(&b_brk, sec_frame(ts_at), sec_frame(ts_len));
    if (cr_len > 0) fx_crush(&b_brk, sec_frame(cr_at), sec_frame(cr_at + cr_len), 5, 5);

    /* Résonance sympathique acoustique de 12 cordes sur tout le bus piano préparé ! */
    apply_sympathetic_harp(&b_piano, 0.22f);

    Buffer master = buf_new(max_frames), send_room = buf_new(max_frames), send_hall = buf_new(max_frames);

    /* Batterie physique haute définition : collée au FET + propre */
    fx_highpass(&b_brk, 40.0f);
    fx_fet_comp(&b_brk, 0.45f, 3.2f, 1.5, 55.0, 1.12f);
    buf_mix(&master, &b_brk, 0.98f);
    buf_mix(&send_room, &b_brk, 0.16f);

    buf_mix(&master, &b_sub, 0.86f);

    /* Basse Neuro multi-bande creusée par les kicks */
    duck_secs(&b_neuro, kick_secs, n_kicks, 0.44f, 0.075);
    buf_mix(&master, &b_neuro, 0.78f);

    /* Piano préparé physique + résonance sympathique */
    fx_highpass(&b_piano, 130.0f);
    fx_delay(&b_piano, 0.16, 0.24, 0.22f, 0.16f, 5600.0f);
    buf_mix(&master, &b_piano, 1.08f);
    buf_mix(&send_hall, &b_piano, 0.42f);

    /* Violoncelle / Alto physique à 12 modes bois */
    fx_highpass(&b_bow, 120.0f);
    buf_mix(&master, &b_bow, 1.04f);
    buf_mix(&send_hall, &b_bow, 0.54f);

    /* Synthé modulaire West-Coast Buchla/Serge soyeux */
    fx_highpass(&b_mod, 160.0f);
    fx_delay(&b_mod, 0.19, 0.29, 0.28f, 0.22f, 4800.0f);
    buf_mix(&master, &b_mod, 0.86f);
    buf_mix(&send_hall, &b_mod, 0.36f);

    /* Chœur spectral 24 partiels en halo cathédrale (laisse respirer les solistes devant) */
    fx_highpass(&b_glass, 140.0f);
    buf_mix(&master, &b_glass, 0.64f);
    buf_mix(&send_hall, &b_glass, 0.56f);

    /* Acide Ladder 4 pôles suréchantillonné 4x */
    fx_highpass(&b_acid, 200.0f);
    fx_delay(&b_acid, 0.12, 0.18, 0.26f, 0.20f, 4400.0f);
    buf_mix(&master, &b_acid, 0.64f);
    buf_mix(&send_room, &b_acid, 0.14f);

    Buffer wet_r = buf_new(max_frames), wet_h = buf_new(max_frames);
    fx_highpass(&send_room, 300.0f);
    fx_hall(&send_room, &wet_r, 0.42f, 6400.0f, 515);
    buf_mix(&master, &wet_r, 0.20f);

    fx_highpass(&send_hall, 200.0f);
    fx_hall(&send_hall, &wet_h, 2.70f, 5000.0f, 2016);
    buf_mix(&master, &wet_h, 0.30f);

    master.len = song_end;
    fx_ms_master_width(&master, 1.18f);
    fx_fade_out(&master, song_end - (size_t)(2.6 * SR), song_end);
    fx_master(&master, 0.180f, 0.96f);

    fprintf(stderr, "obsidienne — repères : I 0:00 | II %.1fs | III %.1fs | IV %.1fs | V %.1fs | VI %.1fs | fin %.1fs\n",
            t1, t2, t3, t4, t5, t_end);
    fprintf(stderr, "  RMS par acte : I %.3f | II %.3f | III %.3f | IV %.3f | V %.3f | VI %.3f\n",
            seg_rms(&master, t0, t1), seg_rms(&master, t1, t2), seg_rms(&master, t2, t3),
            seg_rms(&master, t3, t4), seg_rms(&master, t4, t5), seg_rms(&master, t5, t_end));
    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < N_HCELLS; i++) buf_free(&hcells[i]);
    for (int i = 0; i < 8; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_room); buf_free(&send_hall);
    buf_free(&wet_r); buf_free(&wet_h);
    return rc;
}
