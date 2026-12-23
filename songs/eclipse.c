/*
 * eclipse.c — « Éclipse », breakcore néo-classique / modulaire rapide, cohérent et dynamique
 * en mi mineur (188 -> 196 BPM, 7/8 = 4+4+6 avec accalmie en 5/4, ~3:10).
 *
 * Conçu pour allier la vitesse et la technicité breakcore de Venetian Snares (« Rossz Csillag »,
 * « Your Face When I Finally », « Red Orange 2 ») à une cohérence musicale absolue :
 *   - UN SEUL THÈME MÉMORABLE ET CHANTANT du début à la fin (en mi mineur : Em9–Cmaj7–Am9–B7b9),
 *     exposé calmement, développé, transmis d'un instrument à l'autre, puis transfiguré au climax.
 *   - ZÉRO BAZAR, ZÉRO ALÉATOIRE, ORCHESTRATION RIGOUREUSE :
 *       * Jamais deux voix virtuoses qui se marchent dessus : un seul soliste au premier plan
 *         pendant que les autres tiennent l'harmonie ou répondent dans les silences.
 *       * Vrais hauts et vrais bas dynamiques mesurés section par section :
 *           I.   Prélude de chambre  (0:00–0:26, calme, piano préparé + cordes seules, sans batterie,
 *                                     puis approche filtrée du break)
 *           II.  Entrée du break     (0:26–0:54, 188 BPM 7/8, break acoustique net + piano + basse,
 *                                     puis entrée progressive des cordes)
 *           III. Montée & Contrepoint(0:54–1:24, 188 BPM 7/8, relais vers les cordes sur le thème
 *                                     développé, réponses piano/acide, silence-choc à 1:10)
 *           IV.  L'Œil du Cyclone    (1:24–1:56, accalmie radicale en Sol maj / Mi m9, 5/4 sans
 *                                     batterie puis demi-temps lourd et montée de caisse claire)
 *           V.   Apogée à 196 BPM    (1:56–2:44, 196 BPM 7/8, climax mérité : lead à grain, cordes
 *                                     à l'octave, breakcore virtuose 1/32–1/128, peignes mélodiques)
 *           VI.  Coda — Cendres      (2:44–3:08, extinction lente en ritardando, piano & cordes nus)
 *   - 100 % C pur, zéro sample externe : 8 cellules de break acoustique compressées synthétisées
 *     au démarrage + 5 instruments complexes à grain organique (piano préparé à 3 cordes, cordes
 *     frottées 4 formants, lead modulaire multi-formants à grain, acide modulaire, basse Reese).
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bus de mixage */
static Buffer b_brk, b_sub, b_piano, b_strings, b_lead, b_acid, b_reese;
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

static inline float asym_sat(float x, float bias)
{
    float y = x + bias;
    return (y / (1.0f + fabsf(y))) - (bias / (1.0f + fabsf(bias)));
}

static void duck_secs(Buffer *b, const double *k_sec, int n, float depth, double rel_sec)
{
    if (n <= 0) return;
    float *env = calloc(b->len, sizeof(float));
    if (!env) return;
    size_t rlen = (size_t)(rel_sec * SR);
    for (int k = 0; k < n; k++) {
        size_t s0 = sec_frame(k_sec[k]);
        for (size_t i = 0; i < rlen && s0 + i < b->len; i++) {
            float d = depth * expf(-4.8f * (float)i / (float)rlen);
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

/* ==================== 8 CELLULES DE BREAK ACOUSTIQUE SYNTHÉTISÉES EN C PUR ==================== */

enum {
    CEL_KICK = 0,
    CEL_SNARE = 1,
    CEL_GHOST = 2,
    CEL_SHUFFLE = 3,
    CEL_RIDE = 4,
    CEL_CRASH = 5,
    CEL_PICCOLO = 6,
    CEL_TOM = 7,
    N_CELLS = 8
};

static Buffer cells[N_CELLS];

static void bake_break_room(Buffer *c, float room_mix, float drive, uint32_t seed)
{
    Buffer wet = buf_new(c->len);
    fx_hall(c, &wet, 0.30f, 6600.0f, seed);
    buf_mix(c, &wet, room_mix);
    buf_free(&wet);
    for (size_t i = 0; i < c->len; i++) {
        c->l[i] = tanhf(c->l[i] * drive) * 0.92f;
        c->r[i] = tanhf(c->r[i] * drive) * 0.92f;
    }
    size_t tail = (size_t)(0.008 * SR);
    if (c->len > tail) {
        for (size_t i = c->len - tail; i < c->len; i++) {
            float g = (float)(c->len - i) / (float)tail;
            c->l[i] *= g;
            c->r[i] *= g;
        }
    }
}

static void add_cym_wash(Buffer *c, size_t s0, double dur, float vel, float pan, float base_hz)
{
    static const double r[7] = { 1.0, 1.33, 1.71, 2.13, 2.68, 3.31, 4.17 };
    size_t n = (size_t)(dur * SR);
    double ph[7] = { 0 };
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        float m = 0.0f, prev = 0.0f;
        for (int k = 0; k < 7; k++) {
            float s = sinf((float)(2.0 * PI * ph[k] + 0.52 * prev));
            prev = s;
            m += s * (1.0f / (1.0f + 0.16f * k));
            ph[k] += (base_hz * r[k]) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float nz = rnd();
        float out = (svf(&bp, m * 0.24f, 6900.0f, 0.32f).bp + svf(&hp, nz, 8400.0f, 0.25f).hp * 0.44f)
                  * expf((float)(-t * (4.4 / fmax(dur, 0.04)))) * vel;
        put_pan(c, s0 + i, out, pan);
    }
}

static void add_brk_kick(Buffer *c, size_t s0, float vel, float f0)
{
    size_t n = (size_t)(0.22 * SR);
    double ph = 0.0;
    SVF bp = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double f = f0 + 190.0 * exp(-t * 58.0) + 85.0 * exp(-t * 260.0);
        float body = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 15.0));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        float nz = rnd();
        float click = svf(&bp, nz, 2000.0f, 0.45f).bp * expf((float)(-t * 210.0)) * 0.52f
                    + svf(&hp, nz, 4800.0f, 0.25f).hp * expf((float)(-t * 380.0)) * 0.28f;
        float v = (body * 1.18f + click) * vel;
        buf_put(c, s0 + i, v, v);
    }
}

static void add_brk_snare(Buffer *c, size_t s0, float vel, float tune_hz, float wire_dec, float pan)
{
    size_t n = (size_t)(0.24 * SR);
    double p1 = 0.0, p2 = 0.0, p3 = 0.0;
    SVF bp1 = { 0 }, bp2 = { 0 }, hp = { 0 }, rim = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double f = tune_hz * (1.0 + 0.56 * exp(-t * 120.0));
        float shell = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 28.0)) * 0.66f
                    + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 44.0)) * 0.34f
                    + sinf((float)(2.0 * PI * p3)) * expf((float)(-t * 58.0)) * 0.16f;
        p1 += f / SR;
        p2 += f * 1.60 / SR;
        p3 += f * 2.45 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;

        float nz = rnd();
        float wire = svf(&bp1, nz, 2500.0f, 0.38f).bp * expf((float)(-t * wire_dec)) * 0.84f
                   + svf(&bp2, nz, 5300.0f, 0.34f).bp * expf((float)(-t * (wire_dec * 1.25f))) * 0.60f
                   + svf(&hp,  nz, 8600.0f, 0.24f).hp * expf((float)(-t * 62.0)) * 0.42f;
        float crack = svf(&rim, i < 16 ? (nz * 0.5f + 0.5f) : 0.0f, 3700.0f, 0.80f).bp
                    * expf((float)(-t * 155.0)) * 0.80f;
        put_pan(c, s0 + i, (shell + wire + crack) * vel, pan);
    }
}

static void build_break_cells(void)
{
    cells[CEL_KICK] = buf_new((size_t)(0.32 * SR));
    add_brk_kick(&cells[CEL_KICK], 0, 1.00f, 50.0f);
    add_cym_wash(&cells[CEL_KICK], 0, 0.07, 0.20f, 0.20f, 2150.0f);
    bake_break_room(&cells[CEL_KICK], 0.24f, 1.52f, 101);

    cells[CEL_SNARE] = buf_new((size_t)(0.34 * SR));
    add_brk_snare(&cells[CEL_SNARE], 0, 0.96f, 212.0f, 15.5f, -0.04f);
    add_cym_wash(&cells[CEL_SNARE], 0, 0.12, 0.22f, 0.25f, 1980.0f);
    bake_break_room(&cells[CEL_SNARE], 0.32f, 1.68f, 202);

    cells[CEL_GHOST] = buf_new((size_t)(0.24 * SR));
    add_brk_snare(&cells[CEL_GHOST], 0, 0.56f, 248.0f, 26.0f, 0.14f);
    add_cym_wash(&cells[CEL_GHOST], 0, 0.10, 0.30f, -0.24f, 2320.0f);
    bake_break_room(&cells[CEL_GHOST], 0.26f, 1.60f, 303);

    cells[CEL_SHUFFLE] = buf_new((size_t)(0.26 * SR));
    add_brk_snare(&cells[CEL_SHUFFLE], 0, 0.48f, 264.0f, 30.0f, -0.18f);
    add_cym_wash(&cells[CEL_SHUFFLE], 0, 0.065, 0.34f, 0.30f, 2440.0f);
    add_brk_snare(&cells[CEL_SHUFFLE], (size_t)(0.046 * SR), 0.66f, 235.0f, 22.0f, 0.18f);
    add_cym_wash(&cells[CEL_SHUFFLE], (size_t)(0.046 * SR), 0.09, 0.28f, -0.26f, 2180.0f);
    bake_break_room(&cells[CEL_SHUFFLE], 0.28f, 1.70f, 404);

    cells[CEL_RIDE] = buf_new((size_t)(0.32 * SR));
    add_cym_wash(&cells[CEL_RIDE], 0, 0.26, 0.54f, 0.28f, 1760.0f);
    bake_break_room(&cells[CEL_RIDE], 0.22f, 1.38f, 505);

    cells[CEL_CRASH] = buf_new((size_t)(0.66 * SR));
    add_brk_kick(&cells[CEL_CRASH], 0, 0.90f, 46.0f);
    add_cym_wash(&cells[CEL_CRASH], 0, 0.56, 0.68f, -0.14f, 1380.0f);
    bake_break_room(&cells[CEL_CRASH], 0.36f, 1.56f, 606);

    cells[CEL_PICCOLO] = buf_new((size_t)(0.22 * SR));
    add_brk_snare(&cells[CEL_PICCOLO], 0, 0.92f, 348.0f, 24.0f, 0.08f);
    bake_break_room(&cells[CEL_PICCOLO], 0.26f, 1.80f, 707);

    cells[CEL_TOM] = buf_new((size_t)(0.28 * SR));
    {
        size_t n = (size_t)(0.22 * SR);
        double ph = 0.0, ph2 = 0.0;
        for (size_t i = 0; i < n; i++) {
            double t = (double)i / SR;
            double f = 132.0 * (1.0 + 0.44 * exp(-t * 36.0));
            float v = (sinf((float)(2.0 * PI * ph)) * 0.78f
                     + sinf((float)(2.0 * PI * ph2)) * expf((float)(-t * 28.0)) * 0.32f)
                    * expf((float)(-t * 16.0));
            ph += f / SR;
            ph2 += f * 1.59 / SR;
            if (ph >= 1.0) ph -= 1.0;
            if (ph2 >= 1.0) ph2 -= 1.0;
            buf_put(&cells[CEL_TOM], i, v, v);
        }
    }
    bake_break_room(&cells[CEL_TOM], 0.28f, 1.52f, 808);
}

/* Lecteur tracker chirurgical : vitesse, reverse, passe-haut optionnel (approche lointaine), peigne accordé */
static void slice_hit(double t_sec, double dur_sec, int cell_id, double speed, int reverse,
                      float vel, float pan, float hp_hz, int comb_midi)
{
    const Buffer *src = &cells[cell_id];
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

    if ((cell_id == CEL_KICK || cell_id == CEL_CRASH) && !reverse && hp_hz <= 0.0f && vel > 0.60f && n_kicks < 8192)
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
            mono = svf(&flt, mono, hp_hz, 0.35f).hp;
            sl = sr = mono;
        }
        if (comb_midi > 0) {
            double rp = cpos - clen;
            if (rp < 0.0) rp += 2048.0;
            int j0 = (int)rp, j1 = (j0 + 1) & 2047;
            float fr = (float)(rp - j0);
            float d = cbuf[j0] + fr * (cbuf[j1] - cbuf[j0]);
            clp = clp * 0.18f + d * 0.82f;
            float y = mono * 0.70f + clp * 0.86f;
            cbuf[cpos] = tanhf(y * 1.12f);
            cpos = (cpos + 1) & 2047;
            sl = sr = tanhf((mono * 0.38f + y * 0.72f) * 1.22f);
        }

        float env = 1.0f;
        if (i < 28) env = (float)i / 28.0f;
        if (i > n - 110 && n > 110) env *= (float)(n - i) / 110.0f;

        float l_out = (sl * pan_l(pan) + sr * 0.14f * pan_l(pan)) * env * vel;
        float r_out = (sr * pan_r(pan) + sl * 0.14f * pan_r(pan)) * env * vel;
        buf_put(&b_brk, s0 + i, l_out, r_out);
    }
}

static void slice_retrig(double t_sec, double dur_sec, int count, int cell_id,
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
        slice_hit(at, fmax(slice_d * 1.12, 0.024), cell_id, sp, reverse, v, p, 0.0f, cm);
    }
}

static void sub_bomb(double t_sec, double dur_sec, int midi, float vel)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(dur_sec * SR);
    double ph = 0.0, f0 = mtof(midi);
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 1.05 * exp(-t * 28.0));
        float env = (1.0f - expf((float)(-t * 600.0))) * expf((float)(-t * (2.6 / fmax(dur_sec, 0.1))));
        float v = tanhf(sinf((float)(2.0 * PI * ph)) * 1.32f) * env * vel * 0.72f;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        buf_put(&b_sub, s0 + i, v, v);
    }
}

static void play_tracker_bar(double t0, double step, const char *pat,
                             const int *comb_notes, int n_comb, float gain, double pitch_mul, float hp_hz)
{
    int len = (int)strlen(pat);
    for (int s = 0; s < len; s++) {
        char c = pat[s];
        if (c == '.') continue;
        double at = t0 + s * step;
        int cm = (comb_notes && n_comb > 0) ? comb_notes[s % n_comb] : 64;
        switch (c) {
        case 'K': slice_hit(at, step * 1.9, CEL_KICK,    1.00 * pitch_mul, 0, 1.00f * gain,  0.00f, hp_hz, 0); break;
        case 'k': slice_hit(at, step * 1.3, CEL_KICK,    1.12 * pitch_mul, 0, 0.74f * gain, -0.08f, hp_hz, 0); break;
        case 'S': slice_hit(at, step * 2.0, CEL_SNARE,   1.00 * pitch_mul, 0, 0.98f * gain, -0.04f, hp_hz, 0); break;
        case 's': slice_hit(at, step * 1.4, CEL_SNARE,   1.20 * pitch_mul, 0, 0.80f * gain,  0.14f, hp_hz, 0); break;
        case 'g': slice_hit(at, step * 1.2, CEL_GHOST,   1.04 * pitch_mul, 0, 0.70f * gain, -0.22f, hp_hz, 0); break;
        case 'h': slice_hit(at, step * 1.6, CEL_SHUFFLE, 1.06 * pitch_mul, 0, 0.76f * gain,  0.22f, hp_hz, 0); break;
        case 'R': slice_hit(at, step * 1.5, CEL_RIDE,    1.04 * pitch_mul, 0, 0.62f * gain,  0.32f, hp_hz, 0); break;
        case 'C': slice_hit(at, step * 4.5, CEL_CRASH,   1.00 * pitch_mul, 0, 0.96f * gain,  0.00f, hp_hz, 0); break;
        case 'P': slice_hit(at, step * 1.3, CEL_PICCOLO, 1.06 * pitch_mul, 0, 0.84f * gain, -0.28f, hp_hz, 0); break;
        case 'T': slice_hit(at, step * 1.7, CEL_TOM,     1.00 * pitch_mul, 0, 0.82f * gain,  0.34f, hp_hz, 0); break;
        case 'v': slice_hit(at, step * 1.8, CEL_SNARE,   1.10 * pitch_mul, 1, 0.84f * gain,  0.35f, hp_hz, 0); break;
        case 'M': slice_hit(at, step * 1.8, CEL_SNARE,   1.04 * pitch_mul, 0, 0.88f * gain, (s & 1) ? -0.44f : 0.44f, hp_hz, cm); break;
        default: break;
        }
    }
}

/* ==================== 5 INSTRUMENTS COMPLEXES À GRAIN ORGANIQUE ==================== */

/* 1. Piano préparé à 3 cordes désaccordées + marteau boisé + dispersion allpass */
static void k_prep_piano(double t_sec, double dur_sec, int midi, float vel, float pan, float metal)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.65) * SR);
    double f0 = mtof(midi);
    double dlen[3];
    static const double det[3] = { 0.9987, 1.0000, 1.0015 };
    float dl[3][2048];
    memset(dl, 0, sizeof(dl));
    int pos[3] = { 0, 0, 0 };
    float lp[3] = { 0 }, ap_z[3] = { 0 };
    SVF ex = { 0 }, body = { 0 };

    for (int s = 0; s < 3; s++) {
        dlen[s] = SR / (f0 * det[s]);
        if (dlen[s] < 14.0) dlen[s] = 14.0;
        if (dlen[s] > 2040.0) dlen[s] = 2040.0;
        int ex_n = (int)dlen[s];
        double pfm = 0.0;
        for (int k = 0; k < ex_n && k < 2048; k++) {
            float nz = svf(&ex, rnd(), 2000.0f + 4600.0f * vel, 0.24f).lp;
            float metallic = sinf((float)(2.0 * PI * pfm)) * (0.20f + 0.42f * metal);
            pfm += (f0 * (2.72 + 0.10 * s)) / SR;
            dl[s][k] = (nz * 0.78f + metallic) * (0.85f + 0.15f * vel);
        }
    }

    float damp = 0.13f + 0.16f * (1.0f - vel);
    float decay = 0.9935f + 0.0040f * fminf(1.0f, (float)dur_sec);
    float ap_c = 0.16f + 0.18f * metal;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float sum = 0.0f;
        for (int s = 0; s < 3; s++) {
            double rp = pos[s] - dlen[s];
            if (rp < 0.0) rp += 2048.0;
            int i0 = (int)rp, i1 = (i0 + 1) & 2047;
            float fr = (float)(rp - i0);
            float v = dl[s][i0] + fr * (dl[s][i1] - dl[s][i0]);
            lp[s] = lp[s] * damp + v * (1.0f - damp);
            float ap = -ap_c * lp[s] + ap_z[s];
            ap_z[s] = lp[s] + ap_c * ap;
            dl[s][pos[s]] = tanhf(ap * decay);
            pos[s] = (pos[s] + 1) & 2047;
            sum += ap * 0.35f;
        }
        float hammer = (t < 0.008) ? svf(&body, rnd(), 1400.0f, 0.55f).bp * expf((float)(-t * 380.0)) * 0.42f : 0.0f;
        float gate = t < dur_sec ? 1.0f : expf((float)(-(t - dur_sec) * 9.5));
        float out = asym_sat((sum + hammer) * 1.42f, 0.06f) * gate * vel * 0.50f;
        put_pan(&b_piano, s0 + i, out, pan);
    }
}

/* 2. Cordes de chambre frottées (archet + colophane + 4 formants bois + vibrato/portamento) */
static void s_chamber_bow(double t_sec, double dur_sec, int m_from, int m_to, float vel, float pan, float atk)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.58;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.37, p3 = 0.73;
    SVF b1 = { 0 }, b2 = { 0 }, b3 = { 0 }, b4 = { 0 }, ros = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 22.0);
        double vib = (t > 0.12 ? fmin((t - 0.12) / 0.24, 1.0) : 0.0) * 0.20 * sin(2.0 * PI * 5.5 * t);
        double f = mtof(m_to + (m_from - m_to) * gl + vib);

        float saw = (osc_saw(&p1, f * 0.9968) + osc_saw(&p2, f) + osc_saw(&p3, f * 1.0038)) * 0.34f;
        float rosin = svf(&ros, rnd(), (float)(f * 3.2 + 1350.0), 0.52f).bp
                    * (0.12f + 0.28f * expf((float)(-t * 24.0)));
        float env = adsr(t, dur_sec, atk, 0.24, 0.78, rel);
        float src = saw + rosin;

        float v = svf(&b1, src, 280.0f,  0.56f).bp * 0.50f
                + svf(&b2, src, 660.0f,  0.50f).bp * 0.56f
                + svf(&b3, src, 2200.0f, 0.60f).bp * 0.42f
                + svf(&b4, src, 3950.0f, 0.46f).bp * 0.24f;
        float out = asym_sat(v * 1.50f, 0.08f) * env * vel * 0.44f;
        put_pan(&b_strings, s0 + i, out, pan);
    }
}

/* 3. Voix modulaire à grain organique (4 osc + wavefolder + 3 formants + peigne interne + oxyde) */
static void s_grain_lead(double t_sec, double dur_sec, int m_from, int m_to,
                         float vel, float pan, float grit)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.36;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.29, p3 = 0.63, p4 = 0.14;
    SVF f1 = { 0 }, f2 = { 0 }, f3 = { 0 }, f_bow = { 0 }, f_lp = { 0 };
    float cbuf[256] = { 0 };
    int cpos = 0, cdel = 68 + ((m_to * 17) & 95);
    double drift_ph = m_to * 1.13;
    float sh_val = 0.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 30.0);
        double vib = (t > 0.14 ? fmin((t - 0.14) / 0.22, 1.0) : 0.0) * 0.15 * sin(2.0 * PI * 5.4 * t);
        double flutter = 0.038 * sin(2.0 * PI * 11.3 * t + drift_ph);
        double f = mtof(m_to + (m_from - m_to) * gl + vib + flutter);
        if ((i % 22) == 0) sh_val = rnd();

        float o1 = osc_saw(&p1, f * 0.9978);
        float o2 = osc_pulse(&p2, f * 1.0025, 0.36 + 0.16 * sin(2.0 * PI * 2.4 * t + drift_ph));
        float o3 = osc_tri(&p3, f * 0.5) * 0.30f;
        float o4 = sinf((float)(2.0 * PI * p4)) * 0.20f;
        p4 += (f * 1.501) / SR;
        if (p4 >= 1.0) p4 -= 1.0;

        float raw = o1 * 0.48f + o2 * 0.36f + o3 + o4;
        float env = adsr(t, dur_sec, 0.012, 0.22, 0.68, rel);
        float folded = sinf(raw * (1.25f + (0.85f + 0.70f * grit) * env)) * 0.72f + raw * 0.28f;
        float bow = svf(&f_bow, rnd(), (float)(f * 3.0 + 950.0), 0.70f).bp
                  * (expf((float)(-t * 36.0)) * 0.38f + 0.045f * env);
        float src = folded + bow + sh_val * 0.028f * grit * env;

        float mix = svf(&f_lp, src, 1500.0f + 2200.0f * env + 800.0f * grit, 0.30f).lp * 0.58f
                  + svf(&f1, src, 540.0f + 160.0f * env, 0.54f).bp * 0.52f
                  + svf(&f2, src, 1380.0f + 400.0f * grit, 0.58f).bp * 0.44f
                  + svf(&f3, src, 2900.0f + 800.0f * env, 0.50f).bp * 0.30f;

        float del = cbuf[(cpos - cdel) & 255];
        cbuf[cpos] = mix;
        cpos = (cpos + 1) & 255;
        float out = asym_sat((mix * 0.82f + del * 0.22f) * (1.35f + 0.25f * grit), 0.09f);
        put_pan(&b_lead, s0 + i, out * env * vel * 0.44f, pan);
    }
}

/* 4. Acide modulaire ponctuel (réponses courtes et précises dans les creux, jamais brouillon) */
static void s_acid_stab(double t_sec, double dur_sec, int m_from, int m_to, float accent, float vel, float pan)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.05) * SR);
    double pc = 0.0, pm = 0.0;
    SVF f1 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 42.0));
        double idx = (0.35 + 1.8 * accent) * exp(-t * 28.0);
        float saw = osc_saw(&pc, f);
        float fm  = sinf((float)(2.0 * PI * pc + idx * sin(2.0 * PI * pm)));
        pm += (f * 2.0) / SR;
        if (pm >= 1.0) pm -= 1.0;

        float env = (1.0f - expf((float)(-t * 900.0))) * expf((float)(-t * (17.0 - 7.0 * accent)));
        float cut = 260.0f + (1500.0f + 3200.0f * accent) * expf((float)(-t * 22.0));
        float lp = svf(&f1, saw * 0.68f + fm * 0.32f, cut, 0.80f).lp;
        put_pan(&b_acid, s0 + i, tanhf(lp * (1.70f + 0.6f * accent)) * env * vel * 0.36f, pan);
    }
}

/* 5. Basse Reese / Sub propre et massive (ancre l'harmonie sans jamais baver dans les médiums) */
static void s_reese_bass(double t_sec, double dur_sec, int m_from, int m_to, float vel, float morph)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.09) * SR);
    double ps = 0.0, p1 = 0.0, p2 = 0.41, p3 = 0.77;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 34.0));
        float sub = osc_sine(&ps, f) * 0.76f;
        float r = (osc_saw(&p1, f * 0.993) + osc_saw(&p2, f) + osc_saw(&p3, f * 1.0075)) * 0.35f;
        float env = adsr(t, dur_sec, 0.005, 0.14, 0.80, 0.08);
        float c1 = 210.0f + (580.0f + 980.0f * morph) * (0.35f + 0.65f * expf((float)(-t * 10.0)));
        float c2 = 520.0f + 780.0f * morph * (0.5f + 0.5f * sinf((float)(2.0 * PI * 4.2 * t)));
        float body = svf(&f1, r, c1, 0.54f).lp * 0.78f + svf(&f2, r, c2, 0.60f).bp * 0.36f;
        float v = tanhf((sub + body * (0.55f + 0.45f * morph)) * 1.32f) * env * vel * 0.76f;
        buf_put(&b_reese, s0 + i, v, v);
    }
}

/* ==================== UN SEUL THÈME INOUBLIABLE EN MI MINEUR (7/8 = 4+4+6) ==================== */

/* Harmonie centrale sur 8 mesures : Em9 | Cmaj7 | Am9 | B7b9 | Em9 | G/D | Cmaj7 | F#m7b5->B7 */
static const int CHORDS_E[8][4] = {
    { 52, 59, 62, 66 }, /* 0: Em9    (E3 B3 D4 F#4) */
    { 48, 55, 59, 64 }, /* 1: Cmaj7  (C3 G3 B3 E4)  */
    { 45, 52, 55, 59 }, /* 2: Am9    (A2 E3 G3 B3)  */
    { 47, 54, 57, 63 }, /* 3: B7     (B2 F#3 A3 D#4)*/
    { 52, 59, 64, 67 }, /* 4: Em     (E3 B3 E4 G4)  */
    { 50, 55, 59, 66 }, /* 5: Gmaj7/D(D3 G3 B3 F#4) */
    { 48, 55, 62, 64 }, /* 6: Cadd9  (C3 G3 D4 E4)  */
    { 47, 54, 60, 63 }, /* 7: B7b9   (B2 F#3 C4 D#4)*/
};
static const int ROOTS_E[8] = { 40, 36, 33, 35, 40, 38, 36, 35 }; /* E2 C2 A1 B1 E2 D2 C2 B1 */

typedef struct { int bar, step, len, midi; float vel; } TNote;

/* THÈME PRINCIPAL (8 mesures en 7/8 — clair, poignant, chantant, reconnaissable entre mille !) */
static const TNote THEME_MAIN[] = {
    /* Bar 0: Em9  (B4 -> G5 -> F#5 -> E5) */
    { 0, 0, 4, 71, 0.86f }, { 0, 4, 4, 79, 0.96f }, { 0, 8, 3, 78, 0.88f }, { 0, 11, 3, 76, 0.82f },
    /* Bar 1: Cmaj7 (D5 -> B4 -> E5) */
    { 1, 0, 4, 74, 0.88f }, { 1, 4, 4, 71, 0.82f }, { 1, 8, 6, 76, 0.90f },
    /* Bar 2: Am9  (C5 -> E5 -> G5 -> F#5) */
    { 2, 0, 4, 72, 0.88f }, { 2, 4, 4, 76, 0.94f }, { 2, 8, 3, 79, 0.96f }, { 2, 11, 3, 78, 0.84f },
    /* Bar 3: B7   (F#5 -> D#5 -> B4) */
    { 3, 0, 4, 78, 0.90f }, { 3, 4, 4, 75, 0.86f }, { 3, 8, 6, 71, 0.82f },
    /* Bar 4: Em   (B4 -> G5 -> A5 -> B5 ! grand élan) */
    { 4, 0, 3, 71, 0.88f }, { 4, 3, 1, 76, 0.78f }, { 4, 4, 4, 79, 0.96f }, { 4, 8, 3, 81, 1.00f }, { 4, 11, 3, 83, 0.98f },
    /* Bar 5: G/D  (A5 -> G5 -> F#5 -> D5) */
    { 5, 0, 4, 81, 0.94f }, { 5, 4, 4, 79, 0.90f }, { 5, 8, 3, 78, 0.86f }, { 5, 11, 3, 74, 0.82f },
    /* Bar 6: Cadd9 (E5 -> G5 -> F#5 -> E5) */
    { 6, 0, 4, 76, 0.88f }, { 6, 4, 4, 79, 0.94f }, { 6, 8, 3, 78, 0.88f }, { 6, 11, 3, 76, 0.84f },
    /* Bar 7: B7b9 (F#5 -> D#5 -> E5 -> D#5 — tension suspendue vers Em) */
    { 7, 0, 4, 78, 0.90f }, { 7, 4, 4, 75, 0.86f }, { 7, 8, 3, 76, 0.82f }, { 7, 11, 3, 75, 0.88f },
};
#define N_THEME_MAIN (int)(sizeof THEME_MAIN / sizeof THEME_MAIN[0])

/* DÉVELOPPEMENT DU THÈME (même ossature, envolées jusqu'au Do6/Ré6, utilisé au relais cordes & apogée) */
static const TNote THEME_DEV[] = {
    { 0, 0, 3, 71, 0.88f }, { 0, 3, 1, 74, 0.80f }, { 0, 4, 4, 79, 0.96f }, { 0, 8, 3, 83, 0.98f }, { 0, 11, 3, 79, 0.86f },
    { 1, 0, 4, 78, 0.90f }, { 1, 4, 4, 76, 0.86f }, { 1, 8, 6, 79, 0.92f },
    { 2, 0, 3, 76, 0.90f }, { 2, 3, 1, 79, 0.84f }, { 2, 4, 4, 84, 0.98f }, { 2, 8, 3, 83, 0.94f }, { 2, 11, 3, 79, 0.88f },
    { 3, 0, 4, 78, 0.92f }, { 3, 4, 4, 81, 0.94f }, { 3, 8, 6, 75, 0.88f },
    { 4, 0, 3, 76, 0.92f }, { 4, 3, 1, 79, 0.86f }, { 4, 4, 4, 83, 0.98f }, { 4, 8, 3, 86, 1.00f }, { 4, 11, 3, 84, 0.94f },
    { 5, 0, 4, 83, 0.96f }, { 5, 4, 4, 81, 0.92f }, { 5, 8, 3, 79, 0.88f }, { 5, 11, 3, 78, 0.84f },
    { 6, 0, 4, 79, 0.92f }, { 6, 4, 4, 83, 0.96f }, { 6, 8, 3, 81, 0.90f }, { 6, 11, 3, 79, 0.86f },
    { 7, 0, 4, 78, 0.92f }, { 7, 4, 4, 81, 0.94f }, { 7, 8, 3, 79, 0.88f }, { 7, 11, 3, 75, 0.90f },
};
#define N_THEME_DEV (int)(sizeof THEME_DEV / sizeof THEME_DEV[0])

/* Helpers d'orchestration propres (chaque instrument a un rôle clair) */
static void play_piano_theme(double t0, double step, const TNote *mel, int n, int trans,
                             float vel, float pan, float metal, int add_arpeggio_left)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        k_prep_piano(at, mel[i].len * step * 1.10, mel[i].midi + trans, mel[i].vel * vel, pan, metal);
    }
    if (add_arpeggio_left) {
        /* Main gauche douce et lisible (3 notes d'accord par mesure sur les temps 0, 4, 8) */
        for (int b = 0; b < 8; b++) {
            double tb = t0 + b * bar;
            k_prep_piano(tb + 0 * step, 4.2 * step, CHORDS_E[b][0], 0.56f * vel, -0.42f, metal * 0.6f);
            k_prep_piano(tb + 4 * step, 4.2 * step, CHORDS_E[b][1], 0.50f * vel, -0.28f, metal * 0.6f);
            k_prep_piano(tb + 8 * step, 5.5 * step, CHORDS_E[b][2], 0.54f * vel, -0.18f, metal * 0.6f);
        }
    }
}

/* Piano en accords rythmiques brefs & réponses dans les creux (quand un autre instrument a le lead !) */
static void play_piano_comp(double t0, double step, float vel, float metal)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        /* Accords brefs sur step 2 et step 10 (dans les creux du thème !) */
        for (int k = 1; k < 4; k++) {
            k_prep_piano(tb + 2 * step, 1.8 * step, CHORDS_E[b][k] + 12, vel * 0.62f, -0.45f + 0.30f * k, metal);
            k_prep_piano(tb + 10 * step, 1.8 * step, CHORDS_E[b][k] + 12, vel * 0.58f, 0.45f - 0.30f * k, metal);
        }
        /* Petite cascade brillante de 3 notes seulement en fin de phrase (mesures 3 et 7) */
        if (b == 3 || b == 7) {
            k_prep_piano(tb + 11 * step, 1.2 * step, CHORDS_E[b][1] + 24, vel * 0.72f, -0.35f, metal);
            k_prep_piano(tb + 12 * step, 1.2 * step, CHORDS_E[b][2] + 24, vel * 0.76f,  0.00f, metal);
            k_prep_piano(tb + 13 * step, 1.4 * step, CHORDS_E[b][3] + 24, vel * 0.82f,  0.35f, metal);
        }
    }
}

static void play_strings_pad(double t0, double step, float vel)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        for (int k = 0; k < 4; k++)
            s_chamber_bow(tb, bar * 0.98, CHORDS_E[b][k], CHORDS_E[b][k], vel * 0.55f, -0.68f + 0.45f * k, 0.22f);
    }
}

static void play_strings_theme(double t0, double step, const TNote *mel, int n, int trans, float vel, float pan)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        s_chamber_bow(at, mel[i].len * step * 0.96, prev + trans, mel[i].midi + trans,
                      mel[i].vel * vel, pan, 0.045f);
    }
}

static void play_lead_theme(double t0, double step, const TNote *mel, int n, int trans, float vel, float pan, float grit)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        s_grain_lead(at, mel[i].len * step * 0.94, prev + trans, mel[i].midi + trans,
                     mel[i].vel * vel, pan, grit);
    }
}

static void play_bass_8bars(double t0, double step, float vel, float morph, int active)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int r = ROOTS_E[b], nr = ROOTS_E[(b + 1) % 8];
        s_reese_bass(tb, 5.6 * step, r, r, vel, morph);
        if (!active) {
            s_reese_bass(tb + 8 * step, 5.6 * step, r, r + 7, vel * 0.85f, morph * 0.8f);
        } else {
            s_reese_bass(tb + 6 * step, 2.0 * step, r, r + 7, vel * 0.84f, morph);
            s_reese_bass(tb + 8 * step, 3.6 * step, r + 7, r + 12, vel * 0.90f, morph);
            s_reese_bass(tb + 12 * step, 1.8 * step, r + 12, nr, vel * 0.88f, morph * 1.1f);
        }
    }
}

/* Réponses acides courtes et lisibles (seulement 4 notes par mesure sur les contretemps !) */
static void play_acid_dialogue(double t0, double step, float vel)
{
    double bar = 14.0 * step;
    static const int steps[4] = { 3, 6, 10, 13 };
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int prev = CHORDS_E[b][0];
        for (int k = 0; k < 4; k++) {
            int m = CHORDS_E[b][k] + ((k == 2) ? 12 : 0);
            s_acid_stab(tb + steps[k] * step, 1.1 * step, prev, m, (k == 1 || k == 3) ? 0.90f : 0.30f,
                        vel, (k & 1) ? 0.48f : -0.48f);
            prev = m;
        }
    }
}

/* ==================== LES 6 ACTES (HAUTS, BAS, COHÉRENCE & VITESSE) ==================== */

/* Acte I : Prélude de Chambre (0:00–0:21, 140 BPM -> accélération vers 188 BPM, CALME & INTIME) */
static double act1_prelude(double t0)
{
    /* Cycle 1 (8 mesures à 140 BPM, 7/8 = 1.50 s/bar -> 12.0 s) : piano préparé + cordes seules, ZÉRO batterie ! */
    double step1 = (60.0 / 140.0) / 4.0;
    play_piano_theme(t0, step1, THEME_MAIN, N_THEME_MAIN, 0, 1.18f, 0.14f, 0.30f, 1);
    play_strings_pad(t0, step1, 1.15f);
    double t = t0 + 8.0 * 14.0 * step1;

    /* Cycle 2 (8 mesures à 188 BPM, 7/8 = 1.117 s/bar -> 8.9 s) : le tempo accélère, un break filtré approche de loin ! */
    double step2 = (60.0 / 188.0) / 4.0;
    double bar2  = 14.0 * step2;
    play_piano_theme(t, step2, THEME_MAIN, N_THEME_MAIN, 0, 1.18f, 0.12f, 0.40f, 1);
    play_strings_pad(t, step2, 1.12f);
    for (int b = 2; b < 8; b++) {
        double tb = t + b * bar2;
        float prog = (float)(b - 2) / 5.0f;
        /* Filtre passe-haut qui s'ouvre progressivement de 2400 Hz -> 450 Hz : l'orage arrive ! */
        float hp = 2400.0f - 1950.0f * prog;
        play_tracker_bar(tb, step2, (b & 1) ? "K.g.S.h.K.g.S." : "K.h.S.g.K.h.s.",
                         CHORDS_E[b], 4, 0.34f + 0.42f * prog, 1.00, hp);
        if (b == 7) {
            /* Reverse snare + roulement qui ouvre l'Acte II */
            int cm[4] = { 71, 75, 78, 83 };
            slice_retrig(tb + 9 * step2, 3.2 * step2, 10, CEL_SNARE, 0.95, 1.55, 0, 0.45f, 0.88f, -0.60f, 0.60f, cm, 4);
            slice_hit(tb + 12.2 * step2, 1.8 * step2, CEL_SNARE, 1.10, 1, 0.90f, 0.0f, 0.0f, 0);
        }
    }
    return t + 8.0 * bar2;
}

/* Acte II : Entrée du Break (188 BPM, 7/8, 16 mesures = ~18 s) — PROPRE, LISIBLE, PERCUTANT */
static double act2_entree(double t0)
{
    double step = (60.0 / 188.0) / 4.0;
    double bar  = 14.0 * step;

    static const char *p_clean[4] = {
        "C.g.S.h.K.S.gR",
        "K.g.S.h.k.S.g.",
        "K.h.S.g.K.S.MT",
        "K.g.S.h.K.s.Pv",
    };

    /* Cycle 1 (8 mesures) : JUSTE Piano (Thème) + Basse propre + Break 7/8 chirurgical (zéro surcharge !) */
    play_piano_theme(t0, step, THEME_MAIN, N_THEME_MAIN, 0, 0.92f, 0.10f, 0.48f, 0);
    play_bass_8bars(t0, step, 0.88f, 0.50f, 0);
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { CHORDS_E[b][0] + 12, CHORDS_E[b][1] + 12, CHORDS_E[b][2] + 12, CHORDS_E[b][3] + 12 };
        if (b == 0) sub_bomb(tb, 0.52, ROOTS_E[0], 0.92f);
        play_tracker_bar(tb, step, p_clean[b % 4], cm, 4, 0.94f, 1.00, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 10, CEL_SNARE, 0.96, 1.48, 0, 0.65f, 0.96f, -0.60f, 0.60f, cm, 4);
        if (b == 7) slice_retrig(tb + 9 * step, 5.0 * step, 14, CEL_SNARE, 1.45, 0.92, 0, 0.70f, 1.00f, 0.65f, -0.65f, cm, 4);
    }
    double t = t0 + 8.0 * bar;

    /* Cycle 2 (8 mesures) : Les cordes entrent en nappe chaude + le break monte d'un cran en technicité */
    play_piano_theme(t, step, THEME_MAIN, N_THEME_MAIN, 0, 0.90f, 0.16f, 0.55f, 0);
    play_strings_pad(t, step, 0.72f);
    play_bass_8bars(t, step, 0.92f, 0.68f, 1);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar;
        int cm[4] = { CHORDS_E[b][0] + 12, CHORDS_E[b][1] + 12, CHORDS_E[b][2] + 12, CHORDS_E[b][3] + 12 };
        if (b == 0) sub_bomb(tb, 0.50, ROOTS_E[0], 0.94f);
        play_tracker_bar(tb, step, (b & 1) ? "K.k.S.h.K.M.Sv" : "K.g.S.P.K.h.SM", cm, 4, 0.98f, 1.02, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 12, CEL_PICCOLO, 0.92, 1.65, 0, 0.68f, 1.02f, -0.68f, 0.68f, cm, 4);
        if (b == 7) {
            slice_retrig(tb + 8 * step, 6.0 * step, 18, CEL_SNARE, 0.90, 1.95, 0, 0.72f, 1.06f, -0.75f, 0.75f, cm, 4);
        }
    }
    return t + 8.0 * bar;
}

/* Acte III : Montée & Contrepoint (188 BPM, 7/8, 24 mesures = ~27 s) — RELAIS VERS LES CORDES + PAUSE-CHOC */
static double act3_montee(double t0, double *ts_at, double *ts_len)
{
    double step = (60.0 / 188.0) / 4.0;
    double bar  = 14.0 * step;

    /* Cycle 1 (8 mesures) : PASSAGE DE RELAIS ! Les cordes chantent THEME_DEV, le piano s'efface en comping ! */
    play_strings_theme(t0, step, THEME_DEV, N_THEME_DEV, 0, 0.96f, -0.18f);
    play_piano_comp(t0, step, 0.80f, 0.58f);
    play_acid_dialogue(t0, step, 0.58f);
    play_bass_8bars(t0, step, 0.94f, 0.82f, 1);
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { CHORDS_E[b][0] + 12, CHORDS_E[b][1] + 12, CHORDS_E[b][2] + 12, CHORDS_E[b][3] + 12 };
        if (b == 0) { sub_bomb(tb, 0.52, ROOTS_E[0], 0.96f); slice_hit(tb, 4.5 * step, CEL_CRASH, 1.0, 0, 0.96f, 0.0f, 0.0f, 0); }
        play_tracker_bar(tb, step, (b % 3 == 0) ? "K.h.S.P.K.M.Sv" : "K.g.S.h.k.S.MT", cm, 4, 1.00f, 1.03, 0.0f);
        if (b == 3) slice_retrig(tb + 10 * step, 4.0 * step, 14, CEL_SNARE, 0.92, 1.75, 0, 0.72f, 1.04f, -0.72f, 0.72f, cm, 4);
        if (b == 5) slice_retrig(tb + 6 * step, 2.0 * step, 8, CEL_GHOST, 1.45, 0.92, 1, 0.65f, 0.96f, 0.60f, -0.60f, NULL, 0);
        if (b == 7) slice_retrig(tb + 8 * step, 6.0 * step, 20, CEL_SNARE, 1.70, 0.88, 0, 0.74f, 1.08f, 0.78f, -0.78f, cm, 4);
    }
    double t = t0 + 8.0 * bar;

    /* Cycle 2 (8 mesures) : Relais vers le LEAD À GRAIN (s_grain_lead) + pause-choc Stockpiles sur mesure 4 ! */
    play_lead_theme(t, step, THEME_DEV, N_THEME_DEV, 0, 0.94f, 0.16f, 0.78f);
    play_strings_pad(t, step, 0.78f);
    play_piano_comp(t, step, 0.74f, 0.65f);
    play_acid_dialogue(t, step, 0.64f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar;
        int cm[4] = { CHORDS_E[b][0] + 12, CHORDS_E[b][1] + 12, CHORDS_E[b][2] + 12, CHORDS_E[b][3] + 12 };
        if (b == 4) {
            /* PAUSE-CHOC ultra-nette : 1 impact crash + sub, 4 steps de vide pur, puis solo comb-snare ! */
            sub_bomb(tb, 0.60, ROOTS_E[4], 1.02f);
            slice_hit(tb, 3.5 * step, CEL_CRASH, 0.94, 0, 1.00f, 0.0f, 0.0f, 0);
            slice_retrig(tb + 8 * step, 6.0 * step, 18, CEL_SNARE, 0.94, 1.85, 0, 0.72f, 1.08f, -0.78f, 0.78f, cm, 4);
            continue;
        }
        s_reese_bass(tb, 5.6 * step, ROOTS_E[b], ROOTS_E[b], 0.96f, 0.90f);
        s_reese_bass(tb + 6 * step, 3.6 * step, ROOTS_E[b], ROOTS_E[b] + 7, 0.90f, 0.92f);
        s_reese_bass(tb + 10 * step, 3.8 * step, ROOTS_E[b] + 7, ROOTS_E[(b + 1) % 8], 0.94f, 0.96f);

        play_tracker_bar(tb, step, (b & 1) ? "K.M.S.g.K.P.Sv" : "K.h.S.M.k.S.Pv", cm, 4, 1.02f, 1.04, 0.0f);
        if (b == 7) {
            /* Fin du 1er grand sommet : rafale descendante + arrêt de bande éclair vers le calme absolu ! */
            slice_retrig(tb + 6 * step, 5.2 * step, 16, CEL_SNARE, 1.80, 0.85, 0, 0.76f, 1.06f, -0.78f, 0.78f, cm, 4);
            *ts_at  = tb + 11.2 * step;
            *ts_len = 2.8 * step;
        }
    }
    return t + 8.0 * bar;
}

/* Acte IV : L'Œil du Cyclone (1:24–1:56, 5/4 à 108 BPM — VRAI MOMENT CALME, SOL MAJ / MI M9) */
static double act4_cyclone(double t0)
{
    double step = (60.0 / 108.0) / 4.0; /* ~0.1389 s */
    double bar  = 20.0 * step;          /* ~2.778 s par mesure 5/4 */

    static const int ch_b[8][4] = {
        { 55, 59, 62, 66 }, /* Gmaj7  */
        { 48, 55, 59, 64 }, /* Cmaj7  */
        { 52, 59, 62, 66 }, /* Em9    */
        { 50, 57, 62, 66 }, /* D6/9   */
        { 48, 55, 59, 62 }, /* Cmaj9  */
        { 45, 52, 55, 59 }, /* Am9    */
        { 54, 57, 60, 64 }, /* F#m7b5 */
        { 47, 54, 60, 63 }, /* B7b9   */
    };
    static const int root_b[8] = { 43, 36, 40, 38, 36, 33, 42, 35 };

    /* Thème B lumineux & tendre (écho direct du motif principal en majeur !) */
    static const int mel_b[8][4] = {
        { 74, 79, 78, 74 }, { 76, 79, 83, 79 }, { 78, 76, 74, 71 }, { 74, 78, 81, 78 },
        { 76, 79, 83, 81 }, { 79, 76, 72, 74 }, { 76, 79, 81, 79 }, { 78, 75, 76, 75 },
    };
    static const int mpos[4] = { 0, 6, 12, 16 };

    /* 4 premières mesures : SANS BATTERIE — quatuor à cordes + piano préparé intime ! */
    /* 4 suivantes : batterie demi-temps très lente et profonde, puis montée de tension vers l'apogée ! */
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        float dyn = (b < 4) ? 0.64f : (0.72f + 0.06f * (b - 4));

        /* Quatuor de cordes soyeux */
        for (int k = 0; k < 4; k++)
            s_chamber_bow(tb, bar * 1.02, ch_b[b][k], ch_b[b][k], dyn * 0.68f, -0.70f + 0.46f * k, 0.28f);

        /* Piano préparé (mesures 0..3) puis relais tendre vers le lead à grain (mesures 4..7) */
        int prev = mel_b[b][0];
        for (int k = 0; k < 4; k++) {
            double d = ((k < 3 ? mpos[k + 1] : 20) - mpos[k]) * step * 0.96;
            if (b < 4) {
                k_prep_piano(tb + mpos[k] * step, d * 1.15, mel_b[b][k], 0.74f, 0.16f, 0.22f);
            } else {
                s_grain_lead(tb + mpos[k] * step, d * 0.94, prev, mel_b[b][k], 0.76f, -0.14f, 0.35f);
                if (k == 0 || k == 2) /* piano en écho sparse ! */
                    k_prep_piano(tb + mpos[k] * step, d * 1.25, mel_b[b][k] + 12, 0.44f, 0.42f, 0.25f);
            }
            prev = mel_b[b][k];
        }

        if (b >= 4) {
            /* Basse profonde et ronde + batterie lente demi-temps en 5/4 (très aérée !) */
            s_reese_bass(tb, 11.2 * step, root_b[b], root_b[b], 0.78f, 0.22f + 0.08f * (b - 4));
            s_reese_bass(tb + 12 * step, 7.6 * step, root_b[b], root_b[(b + 1) % 8], 0.72f, 0.30f);

            slice_hit(tb + 0 * step,  3.5 * step, CEL_KICK,  0.90, 0, 0.88f,  0.00f, 0.0f, 0);
            slice_hit(tb + 12 * step, 3.0 * step, CEL_SNARE, 0.92, 0, 0.86f, -0.05f, 0.0f, 0);
            slice_hit(tb + 6 * step,  2.4 * step, CEL_RIDE,  0.94, 0, 0.48f,  0.35f, 0.0f, 0);
            slice_hit(tb + 16 * step, 2.4 * step, CEL_GHOST, 0.96, 0, 0.56f, -0.30f, 0.0f, 0);

            if (b == 6) {
                /* Micro-frisson 1/64 qui annonce le retour de la tempête */
                int cm[4] = { 66, 69, 72, 76 };
                slice_retrig(tb + 17 * step, 3.0 * step, 10, CEL_GHOST, 1.0, 1.55, 0, 0.42f, 0.78f, -0.60f, 0.60f, cm, 4);
            } else if (b == 7) {
                /* Grande montée de caisse claire accélérée vers l'apogée à 196 BPM ! */
                int cm[4] = { 71, 75, 78, 83 };
                slice_hit(tb + 8 * step, 6.0 * step, CEL_CRASH, 1.00, 1, 0.90f, 0.0f, 0.0f, 0);
                slice_retrig(tb + 12 * step, 4.0 * step, 8,  CEL_SNARE, 0.95, 1.25, 0, 0.55f, 0.85f, -0.50f, 0.50f, NULL, 0);
                slice_retrig(tb + 16 * step, 4.0 * step, 16, CEL_SNARE, 1.25, 2.05, 0, 0.82f, 1.12f, -0.80f, 0.80f, cm, 4);
            }
        }
    }
    return t0 + 8.0 * bar;
}

/* Acte V : Apogée à 196 BPM (1:56–2:44, 7/8, 3 cycles de 8 mesures = 24 mesures, PUISSANT & LISIBLE !) */
static double act5_apogee(double t0, double *crush_at, double *crush_len)
{
    double step = (60.0 / 196.0) / 4.0; /* ~0.0765 s — VIF & EXALTANT */
    double bar  = 14.0 * step;          /* ~1.071 s */

    static const char *p_peak[4] = {
        "C.g.S.h.K.s.Mv",
        "K.k.S.P.K.h.SM",
        "K.M.S.g.K.P.Sv",
        "K.h.S.M.k.S.Pv",
    };

    double t = t0;
    for (int cyc = 0; cyc < 3; cyc++) {
        /* Orchestration progressive sur les 3 cycles — jamais confuse, toujours un soliste clair ! */
        if (cyc == 0) {
            /* Cycle 1 : Lead à grain en soliste sur THEME_MAIN + comping piano + acide + breakcore massif */
            play_lead_theme(t, step, THEME_MAIN, N_THEME_MAIN, 0, 0.98f, 0.12f, 0.86f);
            play_piano_comp(t, step, 0.82f, 0.70f);
            play_acid_dialogue(t, step, 0.66f);
            play_strings_pad(t, step, 0.72f);
        } else if (cyc == 1) {
            /* Cycle 2 : Les CORDES prennent THEME_DEV à pleine puissance + piano en réponses + lead en écho */
            play_strings_theme(t, step, THEME_DEV, N_THEME_DEV, 0, 1.02f, -0.16f);
            play_piano_comp(t, step, 0.86f, 0.74f);
            play_acid_dialogue(t, step, 0.70f);
            play_strings_pad(t, step, 0.78f);
        } else {
            /* Cycle 3 : Paroxysme — THEME_MAIN au piano à l'octave + THEME_DEV aux cordes + lead à l'unisson ! */
            play_strings_theme(t, step, THEME_DEV, N_THEME_DEV, 0, 1.04f, -0.24f);
            play_lead_theme(t, step, THEME_DEV, N_THEME_DEV, 0, 0.82f, 0.24f, 0.92f);
            play_piano_theme(t, step, THEME_MAIN, N_THEME_MAIN, 12, 0.70f, 0.00f, 0.78f, 0);
            play_acid_dialogue(t, step, 0.68f);
        }
        play_bass_8bars(t, step, 0.98f, 0.92f + 0.04f * cyc, 1);

        for (int b = 0; b < 8; b++) {
            double tb = t + b * bar;
            int cm[4] = { CHORDS_E[b][0] + 12, CHORDS_E[b][1] + 12, CHORDS_E[b][2] + 12, CHORDS_E[b][3] + 12 };
            if (b == 0 || b == 4) sub_bomb(tb, 0.50, ROOTS_E[b], 0.98f);
            play_tracker_bar(tb, step, p_peak[(b + cyc) % 4], cm, 4, 1.02f + 0.02f * cyc, 1.04, 0.0f);

            /* Fills breakcore virtuoses placés aux vraies fins de phrases (b = 3, 5, 7) -> zéro chaos ! */
            if (b == 3) {
                slice_retrig(tb + 10 * step, 4.0 * step, 14, CEL_SNARE, 0.92, 1.85, 0, 0.74f, 1.08f, -0.75f, 0.75f, cm, 4);
            } else if (b == 5 && cyc >= 1) {
                slice_retrig(tb + 6 * step, 2.5 * step, 10, CEL_PICCOLO, 1.70, 0.88, 0, 0.72f, 1.04f, 0.68f, -0.68f, cm, 4);
            } else if (b == 7) {
                if (cyc == 2) {
                    /* Ultime cascade 1/128 + flash bitcrush chirurgical avant la coda ! */
                    slice_retrig(tb + 6 * step, 8.0 * step, 26, CEL_SNARE, 0.88, 2.30, 0, 0.80f, 1.16f, -0.84f, 0.84f, cm, 4);
                    *crush_at  = tb + 10.5 * step;
                    *crush_len = 3.5 * step;
                } else {
                    slice_retrig(tb + 8 * step, 6.0 * step, 20, CEL_SNARE, 1.75, 0.84, 0, 0.76f, 1.12f, -0.80f, 0.80f, cm, 4);
                }
            }
        }
        t += 8.0 * bar;
    }
    return t;
}

/* Acte VI : Coda — Cendres (2:44–3:08, retour nu & ralenti du Thème Principal en Mi mineur) */
static double act6_coda(double t0)
{
    /* Impact de crash résonant qui s'éteint, puis silence de batterie absolu -> émotion pure */
    sub_bomb(t0, 1.10, 40, 0.86f);
    slice_hit(t0, 0.90, CEL_CRASH, 0.80, 0, 0.90f, 0.0f, 0.0f, 0);

    static const double bpms[8] = { 128.0, 124.0, 118.0, 112.0, 106.0, 98.0, 90.0, 82.0 };
    double bar_t[9];
    bar_t[0] = t0;
    for (int b = 0; b < 8; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        double bar  = 14.0 * step;
        float fade  = 1.0f - 0.08f * b;
        for (int k = 0; k < 4; k++)
            s_chamber_bow(bar_t[b], bar * 1.04, CHORDS_E[b][k], CHORDS_E[b][k], 0.92f * fade, -0.65f + 0.44f * k, 0.25f);
        k_prep_piano(bar_t[b], 5.0 * step, CHORDS_E[b][0], 0.78f * fade, -0.40f, 0.22f);
        k_prep_piano(bar_t[b] + 8 * step, 5.5 * step, CHORDS_E[b][2], 0.72f * fade, -0.20f, 0.22f);
        bar_t[b + 1] = bar_t[b] + bar;
    }
    /* Thème Principal joué au piano préparé + cordes douces avec le ritardando progressif */
    for (int i = 0; i < N_THEME_MAIN; i++) {
        int b = THEME_MAIN[i].bar;
        double step = (60.0 / bpms[b]) / 4.0;
        double at = bar_t[b] + THEME_MAIN[i].step * step;
        float fade = 1.0f - 0.07f * b;
        k_prep_piano(at, THEME_MAIN[i].len * step * 1.25, THEME_MAIN[i].midi,
                     THEME_MAIN[i].vel * 1.15f * fade, 0.14f, 0.26f);
        if (b >= 4) {
            int prev = (i > 0 && THEME_MAIN[i - 1].bar == b) ? THEME_MAIN[i - 1].midi : THEME_MAIN[i].midi;
            s_chamber_bow(at, THEME_MAIN[i].len * step * 1.05, prev, THEME_MAIN[i].midi,
                          THEME_MAIN[i].vel * 0.86f * fade, -0.20f, 0.08f);
        }
    }

    double t_fin = bar_t[8];
    /* Accord final suspendu Em9 lumineux */
    for (int k = 0; k < 4; k++) {
        k_prep_piano(t_fin + k * 0.11, 4.8, CHORDS_E[0][k], 0.94f, -0.45f + 0.30f * k, 0.22f);
        s_chamber_bow(t_fin, 5.2, CHORDS_E[0][k], CHORDS_E[0][k], 0.86f, -0.65f + 0.42f * k, 0.30f);
    }
    k_prep_piano(t_fin + 0.44, 4.6, 76, 0.90f, 0.18f, 0.24f); /* E5 */
    return t_fin + 5.8;
}

/* ==================== ASSEMBLAGE, MESURE DYNAMIQUE & MIXAGE ==================== */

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
    const char *out = argc > 1 ? argv[1] : "eclipse.wav";
    rnd_seed(20052015);

    build_break_cells();

    size_t max_frames = (size_t)(210.0 * SR);
    Buffer *buses[] = { &b_brk, &b_sub, &b_piano, &b_strings, &b_lead, &b_acid, &b_reese };
    for (int i = 0; i < 7; i++) *buses[i] = buf_new(max_frames);

    double ts_at = 0, ts_len = 0, cr_at = 0, cr_len = 0;

    double t0 = 0.25;
    double t1 = act1_prelude(t0);
    double t2 = act2_entree(t1);
    double t3 = act3_montee(t2, &ts_at, &ts_len);
    double t4 = act4_cyclone(t3);
    double t5 = act5_apogee(t4, &cr_at, &cr_len);
    double t_end = act6_coda(t5);

    size_t song_end = sec_frame(t_end);
    if (song_end > max_frames) song_end = max_frames;

    if (ts_len > 0) fx_tapestop(&b_brk, sec_frame(ts_at), sec_frame(ts_len));
    if (cr_len > 0) fx_crush(&b_brk, sec_frame(cr_at), sec_frame(cr_at + cr_len), 5, 5);

    Buffer master = buf_new(max_frames), send_room = buf_new(max_frames), send_hall = buf_new(max_frames);

    /* Batterie breakcore sèche, articulée et percutante */
    fx_highpass(&b_brk, 42.0f);
    fx_drive(&b_brk, 1.24f, 0.36f);
    buf_mix(&master, &b_brk, 1.00f);
    buf_mix(&send_room, &b_brk, 0.16f);

    buf_mix(&master, &b_sub, 0.86f);

    /* Basse Reese propre, creusée par les kicks */
    duck_secs(&b_reese, kick_secs, n_kicks, 0.44f, 0.075);
    buf_mix(&master, &b_reese, 0.74f);

    /* Piano préparé clair & expressif */
    fx_highpass(&b_piano, 150.0f);
    fx_delay(&b_piano, 0.16, 0.24, 0.24f, 0.18f, 5400.0f);
    buf_mix(&master, &b_piano, 0.90f);
    buf_mix(&send_hall, &b_piano, 0.38f);

    /* Cordes de chambre dans un beau hall */
    fx_highpass(&b_strings, 150.0f);
    buf_mix(&master, &b_strings, 0.88f);
    buf_mix(&send_hall, &b_strings, 0.56f);

    /* Lead à grain organique */
    fx_highpass(&b_lead, 180.0f);
    fx_delay(&b_lead, 0.19, 0.29, 0.28f, 0.22f, 4400.0f);
    buf_mix(&master, &b_lead, 0.88f);
    buf_mix(&send_hall, &b_lead, 0.36f);

    /* Acide ponctuel en dialogue */
    fx_highpass(&b_acid, 220.0f);
    fx_delay(&b_acid, 0.12, 0.18, 0.26f, 0.20f, 4200.0f);
    buf_mix(&master, &b_acid, 0.62f);
    buf_mix(&send_room, &b_acid, 0.14f);

    Buffer wet_r = buf_new(max_frames), wet_h = buf_new(max_frames);
    fx_highpass(&send_room, 300.0f);
    fx_hall(&send_room, &wet_r, 0.44f, 6200.0f, 515);
    buf_mix(&master, &wet_r, 0.20f);

    fx_highpass(&send_hall, 220.0f);
    fx_hall(&send_hall, &wet_h, 2.55f, 4800.0f, 1984);
    buf_mix(&master, &wet_h, 0.30f);

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(2.4 * SR), song_end);
    /* Mastering respectueux des vrais hauts et des vrais bas dynamiques */
    fx_master(&master, 0.175f, 0.96f);

    fprintf(stderr, "eclipse — repères : I 0:00 | II %.1fs | III %.1fs | IV %.1fs | V %.1fs | VI %.1fs | fin %.1fs\n",
            t1, t2, t3, t4, t5, t_end);
    fprintf(stderr, "  RMS par acte : I %.3f | II %.3f | III %.3f | IV %.3f | V %.3f | VI %.3f\n",
            seg_rms(&master, t0, t1), seg_rms(&master, t1, t2), seg_rms(&master, t2, t3),
            seg_rms(&master, t3, t4), seg_rms(&master, t4, t5), seg_rms(&master, t5, t_end));
    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < N_CELLS; i++) buf_free(&cells[i]);
    for (int i = 0; i < 7; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_room); buf_free(&send_hall);
    buf_free(&wet_r); buf_free(&wet_h);
    return rc;
}
