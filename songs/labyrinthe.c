/*
 * labyrinthe.c — « Labyrinthe », composition originale breakcore / IDM néo-classique & analogique
 * en si mineur (92 -> 168 -> 184 -> 86 -> 190 -> 72 BPM ; mesures impaires 7/8, 11/8, 5/4, ~3:30).
 *
 * Chaque timbre a été sculpté et audité en solo avant l'écriture du morceau (100 % C pur, zéro sample) :
 *   1. Batterie acoustique réaliste (zéro "boing", zéro jouet) : kick bois/feutre sec, caisse claire
 *      à peau vite amortie + timbre multi-bande qui s'assombrit naturellement, charleston/ride/crash
 *      en bronze B20 (16 partiels FM-brouillés haute fréquence + chatoiement cloche), toms boisés,
 *      16 premières réflexions stéréo de vraie pièce, compresseur bus à attaque 4 ms + cellules
 *      pré-rendues pour reverse-snares et retriggers breakcore 1/32–1/128.
 *   2. Piano de concert / feutré : synthèse inharmonique exacte f_n = n*f0*sqrt(1 + B*n^2) sur
 *      2 cordes d'unisson couplées (double décroissance prompt + aftersound), point de frappe 1/7.4,
 *      pente spectrale pilotée par la vélocité et bruit mécanique feutre/bois.
 *   3. Cordes de chambre (6 musiciens indépendants par note) : départs asynchrones, vibratos et
 *      micro-désaccordages propres, spectre Helmholtz adouci, colophane fine, EQ corps en bois doux.
 *   4. Poly-synthé analogique Prophet/Juno : dérive brownienne, 2 VCO + sub, filtre Ladder 4 pôles
 *      non-linéaire suréchantillonné 2x + chorus BBD stéréo analogique.
 *   5. Lead modulaire liquide à grain : cœur triangle/FM mesuré, micro-grain organique, filtre Ladder
 *      chantant, micro-nuage stéréo 3D (zéro stridence).
 *   6. Basse modulaire profonde (sub pur + Ladder 4x) & micro-percussions cristallines stéréo.
 *
 * Arc dramatique en 6 actes avec de vrais hauts, de vrais bas et un thème central unique (~2:38) :
 *   I.   Nocturne au Piano     (0:00–0:28,  92->168 BPM,  7/8 — piano feutré rubato, poly BBD, approche batterie)
 *   II.  L'Engrenage           (0:28–0:48, 168 BPM,       7/8 — break acoustique limpide, relais lead liquide)
 *   III. Dédale 11/8           (0:48–1:17, 184 BPM,      11/8 — cordes de chambre, breakcore virtuose, pause-choc)
 *   IV.  Clairière             (1:17–1:45,  86 BPM,       5/4 — accalmie Ré maj / Bm9 sans batterie puis demi-temps)
 *   V.   Labyrinthe — Synthèse (1:45–2:11, 190 BPM,       7/8 — climax orchestral & breakcore ciselé en 3 cycles)
 *   VI.  Sortie — Souffle      (2:11–2:38,  98->72 BPM,   7/8 — coda lente piano & cordes nus)
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bus de mixage */
static Buffer b_drums, b_sub, b_piano, b_strings, b_poly, b_lead, b_water, b_bass;
static double kick_secs[8192];
static int n_kicks;

static inline size_t sf(double s) { return s > 0.0 ? (size_t)(s * SR + 0.5) : 0; }
static inline void ppan(Buffer *b, size_t i, float v, float pan) { buf_put(b, i, v * pan_l(pan), v * pan_r(pan)); }

/* ==================== PRIMITIVES DSP HAUTE FIDÉLITÉ ==================== */

typedef struct { float b0, b1, b2, a1, a2, z1, z2; } BQ;

static void bq_peak(BQ *q, double f0, double Q, double db)
{
    double A = pow(10.0, db / 40.0);
    double w = 2.0 * PI * f0 / SR;
    double alpha = sin(w) / (2.0 * Q);
    double a0 = 1.0 + alpha / A;
    q->b0 = (float)((1.0 + alpha * A) / a0);
    q->b1 = (float)((-2.0 * cos(w)) / a0);
    q->b2 = (float)((1.0 - alpha * A) / a0);
    q->a1 = (float)((-2.0 * cos(w)) / a0);
    q->a2 = (float)((1.0 - alpha / A) / a0);
    q->z1 = q->z2 = 0.0f;
}

static void bq_shelf_hi(BQ *q, double f0, double db)
{
    double A = pow(10.0, db / 40.0);
    double w = 2.0 * PI * f0 / SR;
    double cw = cos(w), sw = sin(w);
    double sq = 2.0 * sqrt(A) * sw * 0.7071;
    double a0 = (A + 1.0) - (A - 1.0) * cw + sq;
    q->b0 = (float)(A * ((A + 1.0) + (A - 1.0) * cw + sq) / a0);
    q->b1 = (float)(-2.0 * A * ((A - 1.0) + (A + 1.0) * cw) / a0);
    q->b2 = (float)(A * ((A + 1.0) + (A - 1.0) * cw - sq) / a0);
    q->a1 = (float)(2.0 * ((A - 1.0) - (A + 1.0) * cw) / a0);
    q->a2 = (float)(((A + 1.0) - (A - 1.0) * cw - sq) / a0);
    q->z1 = q->z2 = 0.0f;
}

static inline float bq_tick(BQ *q, float x)
{
    float y = q->b0 * x + q->z1;
    q->z1 = q->b1 * x - q->a1 * y + q->z2;
    q->z2 = q->b2 * x - q->a2 * y;
    return y;
}

/* Filtre Ladder 4 pôles non-linéaire suréchantillonné 2x */
typedef struct { float s1, s2, s3, s4; } Ladder4;

static inline float ladder_tick(Ladder4 *f, float in, float cut_hz, float res)
{
    if (cut_hz < 40.0f) cut_hz = 40.0f;
    if (cut_hz > 14000.0f) cut_hz = 14000.0f;
    float g = tanf((float)(PI * cut_hz / (2.0 * SR)));
    float k = res * 3.65f;
    float out = 0.0f;
    for (int os = 0; os < 2; os++) {
        float u = tanhf(in - k * (f->s4 - 0.25f * in));
        f->s1 += g * (tanhf(u)     - tanhf(f->s1));
        f->s2 += g * (tanhf(f->s1) - tanhf(f->s2));
        f->s3 += g * (tanhf(f->s2) - tanhf(f->s3));
        f->s4 += g * (tanhf(f->s3) - tanhf(f->s4));
        out += f->s4 * 0.5f;
    }
    return out;
}

/* Chorus BBD stéréo analogique (Roland Juno-60) */
static void fx_bbd_chorus(Buffer *b, float depth_ms, float rate_hz, float mix)
{
    float dl[2048] = { 0 }, dr[2048] = { 0 };
    int pos = 0;
    for (size_t i = 0; i < b->len; i++) {
        double t = (double)i / SR;
        float xl = b->l[i], xr = b->r[i];
        dl[pos] = xl; dr[pos] = xr;
        double mod1 = (6.5 + depth_ms * sin(2.0 * PI * rate_hz * t)) * 0.001 * SR;
        double mod2 = (7.2 + depth_ms * cos(2.0 * PI * (rate_hz * 1.19) * t)) * 0.001 * SR;
        double r1 = pos - mod1; if (r1 < 0.0) r1 += 2048.0;
        int i0 = (int)r1, i1 = (i0 + 1) & 2047;
        float wl = dl[i0] + (float)(r1 - i0) * (dl[i1] - dl[i0]);
        double r2 = pos - mod2; if (r2 < 0.0) r2 += 2048.0;
        int j0 = (int)r2, j1 = (j0 + 1) & 2047;
        float wr = dr[j0] + (float)(r2 - j0) * (dr[j1] - dr[j0]);
        pos = (pos + 1) & 2047;
        b->l[i] = xl * (1.0f - mix * 0.45f) + wl * mix;
        b->r[i] = xr * (1.0f - mix * 0.45f) + wr * mix;
    }
}

/* Pièce acoustique réaliste par 16 premières réflexions stéréo */
static void add_early_room(Buffer *b, float mix)
{
    static const int d_l[8] = { 142, 238, 371, 523, 719, 941, 1217, 1583 };
    static const int d_r[8] = { 167, 277, 419, 587, 787, 1021, 1327, 1699 };
    static const float g[8] = { 0.34f, 0.28f, 0.23f, 0.19f, 0.15f, 0.12f, 0.09f, 0.06f };
    Buffer tmp = buf_new(b->len);
    SVF lp_l = { 0 }, lp_r = { 0 };
    for (size_t i = 0; i < b->len; i++) {
        float rl = 0.0f, rr = 0.0f;
        for (int k = 0; k < 8; k++) {
            float sign = (k & 1) ? -1.0f : 1.0f;
            if (i >= (size_t)d_l[k]) rl += sign * g[k] * (b->l[i - d_l[k]] * 0.7f + b->r[i - d_l[k]] * 0.3f);
            if (i >= (size_t)d_r[k]) rr += sign * g[k] * (b->r[i - d_r[k]] * 0.7f + b->l[i - d_r[k]] * 0.3f);
        }
        tmp.l[i] = svf(&lp_l, rl, 5800.0f, 0.15f).lp;
        tmp.r[i] = svf(&lp_r, rr, 5800.0f, 0.15f).lp;
    }
    buf_mix(b, &tmp, mix);
    buf_free(&tmp);
}

/* Compresseur bus batterie (attaque 4 ms pour laisser claquer le transitoire !) */
static void drum_bus_comp(Buffer *b, float thresh, float ratio, float makeup)
{
    float env = 0.0f;
    float ga = expf((float)(-1.0 / (0.004 * SR)));
    float gr = expf((float)(-1.0 / (0.055 * SR)));
    for (size_t i = 0; i < b->len; i++) {
        float x = fmaxf(fabsf(b->l[i]), fabsf(b->r[i]));
        env = (x > env) ? (ga * env + (1.0f - ga) * x) : (gr * env + (1.0f - gr) * x);
        float gain = 1.0f;
        if (env > thresh) gain = powf(env / thresh, 1.0f / ratio - 1.0f);
        b->l[i] = tanhf(b->l[i] * gain * makeup * 1.06f) * 0.94f;
        b->r[i] = tanhf(b->r[i] * gain * makeup * 1.06f) * 0.94f;
    }
}

static void duck_secs(Buffer *b, const double *k_sec, int n, float depth, double rel_sec)
{
    if (n <= 0) return;
    float *env = calloc(b->len, sizeof(float));
    if (!env) return;
    size_t rlen = (size_t)(rel_sec * SR);
    for (int k = 0; k < n; k++) {
        size_t s0 = sf(k_sec[k]);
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

/* ==================== 1. BATTERIE ACOUSTIQUE / BREAKCORE (AUDITÉE EN LABO) ==================== */

static void kit_kick(Buffer *b, double t_sec, float vel, float f_end, float hp_hz)
{
    size_t s0 = sf(t_sec), n = (size_t)(0.26 * SR);
    double ph = 0.0, ph2 = 0.0;
    SVF f_click = { 0 }, f_wood = { 0 }, f_sub_lp = { 0 }, f_hp = { 0 };
    BQ eq_box, eq_punch;
    bq_peak(&eq_box,   280.0, 1.8, -5.5);
    bq_peak(&eq_punch,  66.0, 1.4, +3.5);

    if (hp_hz <= 0.0f && vel > 0.65f && n_kicks < 8192) kick_secs[n_kicks++] = t_sec;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f_end + 150.0 * exp(-t * 68.0) + 110.0 * exp(-t * 320.0);
        float sub = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 14.0));
        float o2  = sinf((float)(2.0 * PI * ph2)) * expf((float)(-t * 42.0)) * 0.22f;
        ph += f / SR;
        ph2 += (f * 1.98) / SR;
        if (ph >= 1.0) ph -= 1.0;
        if (ph2 >= 1.0) ph2 -= 1.0;

        float nz = rnd();
        float beater = (t < 0.015) ? (svf(&f_click, nz, 3400.0f, 0.35f).bp * expf((float)(-t * 480.0)) * 0.72f
                                    + svf(&f_wood,  nz, 920.0f,  0.40f).bp * expf((float)(-t * 220.0)) * 0.45f) : 0.0f;
        float raw = svf(&f_sub_lp, sub + o2, 320.0f, 0.15f).lp * 1.15f + beater;
        float eq = bq_tick(&eq_punch, bq_tick(&eq_box, raw));
        if (hp_hz > 0.0f) eq = svf(&f_hp, eq, hp_hz, 0.25f).hp;
        float v = tanhf(eq * 1.30f) * vel * 0.92f;
        if (t < 0.0005) v *= (float)(t / 0.0005);
        buf_put(b, s0 + i, v, v);
    }
}

static void kit_snare(Buffer *b, double t_sec, float vel, float tune_hz, float tight, float pan, float hp_hz)
{
    size_t s0 = sf(t_sec);
    double dur = 0.22 - 0.08 * tight;
    size_t n = (size_t)(dur * SR);
    double p1 = 0.0, p2 = 0.0;
    SVF f_crack = { 0 }, f_body = { 0 }, f_w1 = { 0 }, f_w2 = { 0 }, f_air = { 0 }, f_hp = { 0 };
    BQ eq_snap, eq_mid;
    bq_peak(&eq_snap, 2600.0, 1.3, +4.0);
    bq_peak(&eq_mid,   620.0, 1.5, -3.5);

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = tune_hz * (1.0 + 0.42 * exp(-t * 150.0));
        float head = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * (48.0 + 22.0 * tight))) * 0.56f
                   + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 85.0)) * 0.18f;
        p1 += f / SR;
        p2 += (f * 1.59) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;

        float nz = rnd(), nz2 = rnd();
        float stick = (t < 0.008) ? svf(&f_crack, nz, 3200.0f, 0.45f).bp * expf((float)(-t * 620.0)) * 1.35f : 0.0f;
        float slap  = svf(&f_body, nz, 780.0f, 0.30f).bp * expf((float)(-t * 72.0)) * 0.52f;
        float w_dec = 16.0f + 18.0f * tight;
        float w_cut = 3200.0f + 7800.0f * expf((float)(-t * 28.0));
        float rattle = 1.0f + 0.25f * sinf((float)(2.0 * PI * 190.0 * t + 3.0f * head));
        float wire_l = svf(&f_air, svf(&f_w1, nz, w_cut, 0.20f).lp, 1150.0f, 0.15f).hp * expf((float)(-t * w_dec)) * rattle * 0.92f;
        float wire_r = svf(&f_w2, nz2, w_cut * 0.96f, 0.22f).bp * expf((float)(-t * (w_dec * 1.1f))) * 0.48f;

        float sig_l = bq_tick(&eq_snap, bq_tick(&eq_mid, head + stick + slap + wire_l));
        float sig_r = head + stick + slap + wire_l * 0.72f + wire_r * 0.55f;
        if (hp_hz > 0.0f) {
            sig_l = svf(&f_hp, 0.5f * (sig_l + sig_r), hp_hz, 0.25f).hp;
            sig_r = sig_l;
        }
        float env_end = (i > n - 200 && n > 200) ? (float)(n - i) / 200.0f : 1.0f;
        buf_put(b, s0 + i,
                tanhf(sig_l * 1.38f) * env_end * vel * 0.84f * pan_l(pan),
                tanhf(sig_r * 1.38f) * env_end * vel * 0.84f * pan_r(pan));
    }
}

/* Cymbale bronze B20 (avec subtile résonance de cloche sur ride & crash pour zéro côté bruit blanc !) */
static void kit_cymbal(Buffer *b, double t_sec, float vel, double dur_sec, int kind, float pan)
{
    size_t s0 = sf(t_sec);
    size_t n = (size_t)(dur_sec * SR);
    static const double base_ratios[16] = {
        1.000, 1.073, 1.159, 1.241, 1.337, 1.448, 1.562, 1.693,
        1.821, 1.974, 2.138, 2.317, 2.519, 2.742, 2.981, 3.247
    };
    double f_base = (kind == 0) ? 4650.0 : (kind == 1 ? 4150.0 : (kind == 2 ? 3200.0 : 2550.0));
    double ph[16] = { 0 }, pb1 = 0.0, pb2 = 0.0, pb3 = 0.0;
    SVF hp_m = { 0 }, hp_a = { 0 }, bp_stick = { 0 }, lp_tail = { 0 };
    BQ sheen;
    bq_shelf_hi(&sheen, 8500.0, (kind == 0) ? +3.0 : +1.5);
    float prev_m = 0.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float m = 0.0f;
        for (int k = 0; k < 16; k++) {
            float s = sinf((float)(2.0 * PI * ph[k] + 1.15 * prev_m));
            prev_m = s;
            m += s * (1.0f / (1.0f + 0.08f * k));
            ph[k] += (f_base * base_ratios[k]) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        /* Subtil chatoiement de cloche bronze B20 sur ride & crash */
        float bell = 0.0f;
        if (kind >= 2) {
            bell = (sinf((float)(2.0 * PI * pb1)) * 0.09f
                  + sinf((float)(2.0 * PI * pb2)) * 0.07f
                  + sinf((float)(2.0 * PI * pb3)) * 0.05f) * expf((float)(-t * (kind == 2 ? 4.5 : 2.6)));
            pb1 += (kind == 2 ? 2980.0 : 2140.0) / SR;
            pb2 += (kind == 2 ? 4370.0 : 3490.0) / SR;
            pb3 += (kind == 2 ? 6190.0 : 5180.0) / SR;
            if (pb1 >= 1.0) pb1 -= 1.0;
            if (pb2 >= 1.0) pb2 -= 1.0;
            if (pb3 >= 1.0) pb3 -= 1.0;
        }

        float nz = rnd();
        float metal = svf(&hp_m, m * 0.14f, (kind >= 2) ? 3600.0f : 5600.0f, 0.18f).hp;
        float air   = svf(&hp_a, nz,        (kind >= 2) ? 4800.0f : 7200.0f, 0.15f).hp * 0.54f;
        float stick = (t < 0.010) ? svf(&bp_stick, nz, (kind == 2) ? 4400.0f : 6200.0f, 0.65f).bp
                                    * expf((float)(-t * 420.0)) * (kind == 2 ? 0.95f : 0.45f) : 0.0f;

        float decay = (float)((kind == 0 ? 6.5 : 4.0) / fmax(dur_sec, 0.03));
        float env = expf((float)(-t * decay));
        if (t < 0.0010) env *= (float)(t / 0.0010);
        if (i > n - 180 && n > 180) env *= (float)(n - i) / 180.0f;

        float cut = (kind == 3) ? (6200.0f + 8500.0f * expf((float)(-t * 3.5))) : 15500.0f;
        float sig = bq_tick(&sheen, svf(&lp_tail, metal + air + stick + bell, cut, 0.15f).lp);
        ppan(b, s0 + i, tanhf(sig * 1.25f) * env * vel * (kind == 3 ? 0.50f : 0.44f), pan);
    }
}

static void kit_tom(Buffer *b, double t_sec, float vel, float f_end, float pan)
{
    size_t s0 = sf(t_sec), n = (size_t)(0.26 * SR);
    double p1 = 0.0, p2 = 0.0;
    SVF f_stk = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f_end * (1.0 + 0.38 * exp(-t * 42.0));
        float body = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 14.0)) * 0.82f
                   + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 36.0)) * 0.24f;
        p1 += f / SR;
        p2 += f * 1.59 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        float stick = (t < 0.008) ? svf(&f_stk, rnd(), 2200.0f, 0.45f).bp * expf((float)(-t * 450.0)) * 0.55f : 0.0f;
        ppan(b, s0 + i, tanhf((body + stick) * 1.3f) * vel * 0.80f, pan);
    }
}

/* Caisse claire renversée (pour les appels breakcore) : synthétise une snare puis l'injecte à l'envers ! */
static void kit_rev_snare(Buffer *b, double t_sec, double dur_sec, float vel, float pan)
{
    size_t n = (size_t)(dur_sec * SR);
    Buffer tmp = buf_new(n + 64);
    kit_snare(&tmp, 0.0, vel, 198.0f, 0.05f, 0.0f, 0.0f);
    size_t s0 = sf(t_sec);
    for (size_t i = 0; i < n; i++) {
        size_t ri = n - 1 - i;
        float v = 0.5f * (tmp.l[ri] + tmp.r[ri]);
        float env = (i > n - 80 && n > 80) ? (float)(n - i) / 80.0f : 1.0f;
        ppan(b, s0 + i, v * env, pan);
    }
    buf_free(&tmp);
}

/* Roulement breakcore acoustique composé (1/32, 1/64, 1/128) + option subtile résonateur accordé sur climax */
static void kit_roll(Buffer *b, double t_sec, double dur_sec, int count,
                     float f0, float f1, float v0, float v1, float p0, float p1, float tight)
{
    for (int k = 0; k < count; k++) {
        double x = (double)k / (double)(count > 1 ? count - 1 : 1);
        double at = t_sec + dur_sec * x;
        float f = f0 + (f1 - f0) * (float)x;
        float v = v0 + (v1 - v0) * (float)x;
        float p = p0 + (p1 - p0) * (float)x;
        kit_snare(b, at, v, f, tight, p, 0.0f);
    }
}

static void sub_bomb(double t_sec, double dur_sec, int midi, float vel)
{
    size_t s0 = sf(t_sec), n = (size_t)(dur_sec * SR);
    double ph = 0.0, f0 = mtof(midi);
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 0.95 * exp(-t * 28.0));
        float env = (1.0f - expf((float)(-t * 600.0))) * expf((float)(-t * (2.6 / fmax(dur_sec, 0.1))));
        float v = tanhf(sinf((float)(2.0 * PI * ph)) * 1.25f) * env * vel * 0.70f;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        buf_put(&b_sub, s0 + i, v, v);
    }
}

/* ==================== 2..6. LES 5 INSTRUMENTS MÉLODIQUES AUDITÉS EN LABO ==================== */

/* 2. PIANO DE CONCERT / FEUTRÉ (inharmonicité exacte, double décroissance, feutre/bois) */
static void inst_piano(double t_sec, double dur_sec, int midi, float vel, float pan, float felt)
{
    size_t s0 = sf(t_sec);
    double f0 = mtof(midi);
    double nat_rel = 1.1 + 2.8 * exp(-(double)(midi - 36) / 28.0);
    double total = dur_sec + fmin(nat_rel, 2.2);
    size_t n = (size_t)(total * SR);

    double B = 0.000045 * pow(2.0, (midi - 48) / 14.0);
    if (B > 0.004) B = 0.004;

    double cr1[18], ci1[18], dr1[18], di1[18];
    double cr2[18], ci2[18], dr2[18], di2[18];
    float amp[18], d_fast[18], d_slow[18];
    int n_part = 0;

    double strike_pos = 1.0 / 7.4;
    double bright_slope = 0.85 + 1.45 * (1.0 - vel) + 1.15 * felt;

    for (int h = 1; h <= 18; h++) {
        double fn = f0 * h * sqrt(1.0 + B * h * h);
        if (fn > 13500.0) break;
        double w1 = 2.0 * PI * fn / SR;
        double det = 1.0 + (0.00055 + 0.00018 * (midi % 5)) * ((h & 1) ? 1.0 : -0.8);
        double w2 = 2.0 * PI * (fn * det) / SR;
        dr1[n_part] = cos(w1); di1[n_part] = sin(w1);
        dr2[n_part] = cos(w2); di2[n_part] = sin(w2);
        double p0 = h * 0.61 + midi * 0.37;
        cr1[n_part] = cos(p0); ci1[n_part] = sin(p0);
        cr2[n_part] = cos(p0 + 0.18); ci2[n_part] = sin(p0 + 0.18);

        double comb = 0.25 + 0.75 * fabs(sin(PI * h * strike_pos));
        double spec = comb / pow((double)h, bright_slope);
        if (h == 1 && midi < 48) spec *= 0.72;
        if (h == 2 && midi < 54) spec *= 1.25;
        amp[n_part] = (float)spec;

        double reg_speed = pow(2.0, (midi - 52) / 26.0);
        d_fast[n_part] = (float)((2.6 + 0.52 * h * h * 0.12) * reg_speed);
        d_slow[n_part] = (float)((0.55 + 0.22 * h) * reg_speed);
        n_part++;
    }

    SVF f_ham = { 0 }, f_knock = { 0 };
    BQ eq_warm, eq_box;
    bq_peak(&eq_warm, 210.0, 0.9, +2.5);
    bq_peak(&eq_box,  680.0, 1.4, -2.0);

    float norm = 0.0f;
    for (int k = 0; k < n_part; k++) norm += amp[k];
    float inv_norm = norm > 0.01f ? (1.15f / sqrtf(norm)) : 1.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float sum = 0.0f;
        for (int k = 0; k < n_part; k++) {
            double r1 = cr1[k] * dr1[k] - ci1[k] * di1[k];
            double i1 = cr1[k] * di1[k] + ci1[k] * dr1[k];
            cr1[k] = r1; ci1[k] = i1;
            double r2 = cr2[k] * dr2[k] - ci2[k] * di2[k];
            double i2 = cr2[k] * di2[k] + ci2[k] * dr2[k];
            cr2[k] = r2; ci2[k] = i2;

            float ef = expf((float)(-t * d_fast[k]));
            float es = expf((float)(-t * d_slow[k]));
            float s = (float)(i1 * (0.58f * ef + 0.42f * es) + i2 * (0.42f * ef + 0.58f * es)) * 0.5f;
            sum += s * amp[k];
        }
        sum *= inv_norm;

        double atk_t = 0.0022 + 0.0045 * (1.0 - vel) + 0.003 * felt;
        float atk = (t < atk_t) ? (float)(t / atk_t) : 1.0f;
        float nz = rnd();
        float felt_thump = (t < 0.022) ? (svf(&f_ham, nz, 1200.0f + 2200.0f * vel, 0.25f).lp * expf((float)(-t * 210.0)) * 0.16f
                                        + svf(&f_knock, nz, 280.0f, 0.45f).bp * expf((float)(-t * 140.0)) * 0.22f) * (0.4f + 0.6f * vel) : 0.0f;
        float damper = (t < dur_sec) ? 1.0f : expf((float)(-(t - dur_sec) * 5.2));
        float shaped = bq_tick(&eq_box, bq_tick(&eq_warm, sum * atk + felt_thump));
        ppan(&b_piano, s0 + i, tanhf(shaped * 1.15f) * damper * vel * 0.58f, pan);
    }
}

/* 3. CORDES DE CHAMBRE SOYEUSES (6 archets indépendants, EQ stéréo, registre aigu soyeux) */
static void inst_strings(double t_sec, double dur_sec, int m_from, int m_to,
                         float vel, float pan, float atk_sec)
{
    static const double det_cents[6] = { -7.2, -3.8, -1.1, +1.4, +4.2, +7.6 };
    static const double vib_rates[6] = { 4.85, 5.18, 5.42, 5.65, 5.02, 5.88 };
    static const double onset_ms[6]  = { 0.0,  8.5, 16.0, 22.0,  5.0, 29.0 };
    static const float  pan_off[6]   = { -0.32f, -0.18f, -0.05f, +0.06f, +0.19f, +0.34f };

    size_t s0 = sf(t_sec);
    double rel = 0.72;
    size_t n = (size_t)((dur_sec + rel + 0.04) * SR);
    double ph[6] = { 0.07, 0.24, 0.41, 0.58, 0.73, 0.91 };
    SVF lp_str[6] = { {0} }, lp_str2[6] = { {0} }, ros = { 0 };
    BQ eq_low_l, eq_nasal_l, eq_sheen_l;
    BQ eq_low_r, eq_nasal_r, eq_sheen_r;
    bq_peak(&eq_low_l,    220.0, 0.9, +2.6);
    bq_peak(&eq_nasal_l,  820.0, 1.2, -3.6);
    bq_peak(&eq_sheen_l, 2400.0, 1.4, +0.7);
    eq_low_r = eq_low_l;
    eq_nasal_r = eq_nasal_l;
    eq_sheen_r = eq_sheen_l;

    /* Portamento naturel : jamais de glissando sirène sur les grands sauts rapides */
    double dm = (double)(m_from - m_to);
    if (fabs(dm) > 5.0) dm = 0.0;
    else if (dm > 2.5) dm = 2.5;
    else if (dm < -2.5) dm = -2.5;
    double gl_rate = (dur_sec < 0.45) ? 42.0 : 20.0;

    /* Douceur naturelle dans le suraigu (> D5 = 74) pour éviter toute stridence */
    float hi_excess = (m_to > 74) ? (float)(m_to - 74) : 0.0f;
    float hi_tame   = 1.0f / (1.0f + 0.045f * hi_excess);
    float cut_ceil  = 5400.0f - 180.0f * hi_excess;
    if (cut_ceil < 3400.0f) cut_ceil = 3400.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * gl_rate);
        double base_m = m_to + dm * gl;
        float sl = 0.0f, sr = 0.0f;
        for (int p = 0; p < 6; p++) {
            double tp = t - onset_ms[p] * 0.001;
            if (tp < 0.0) continue;
            float env = adsr(tp, dur_sec, atk_sec + 0.022 * p, 0.28, 0.84, rel);
            if (env < 1e-5f) continue;
            double vib_depth = (tp > 0.16 ? fmin((tp - 0.16) / 0.34, 1.0) : 0.0) * 0.14;
            double m = base_m + det_cents[p] * 0.01 + vib_depth * sin(2.0 * PI * vib_rates[p] * tp + p * 1.4);
            double f = mtof(m);
            float saw = osc_saw(&ph[p], f);
            float cut = (float)(f * (2.0 + 2.2 * env * vel) + 480.0);
            if (cut > cut_ceil) cut = cut_ceil;
            float warm = svf(&lp_str2[p], svf(&lp_str[p], saw, cut, 0.12f).lp, cut * 1.32f, 0.10f).lp;
            float az = pan + pan_off[p];
            if (az < -1.0f) az = -1.0f;
            if (az >  1.0f) az =  1.0f;
            float v = warm * env * 0.24f;
            sl += v * pan_l(az);
            sr += v * pan_r(az);
        }
        float env_g = adsr(t, dur_sec, atk_sec, 0.25, 0.80, rel);
        float air = svf(&ros, rnd(), 2400.0f, 0.32f).bp * 0.018f * env_g;
        float gain = vel * 0.80f * hi_tame;
        float ml = bq_tick(&eq_sheen_l, bq_tick(&eq_nasal_l, bq_tick(&eq_low_l, sl + air))) * gain;
        float mr = bq_tick(&eq_sheen_r, bq_tick(&eq_nasal_r, bq_tick(&eq_low_r, sr + air))) * gain;
        buf_put(&b_strings, s0 + i, ml * 0.90f + mr * 0.10f, mr * 0.90f + ml * 0.10f);
    }
}

/* 4. POLY-SYNTHÉ ANALOGIQUE PROPHET / JUNO */
static void inst_analog_poly(double t_sec, double dur_sec, int midi,
                             float vel, float pan, float cut_base, float env_amt)
{
    size_t s0 = sf(t_sec);
    double rel = 0.82;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.07, p2 = 0.43, psub = 0.19;
    Ladder4 flt = { 0 };
    float drift = 0.0f;
    double f0 = mtof(midi);

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        drift = drift * 0.9994f + rnd() * 0.00055f;
        double f = f0 * (1.0 + drift * 0.18);
        double pw = 0.42 + 0.16 * sin(2.0 * PI * 0.65 * t + midi * 0.7);
        float vco = osc_saw(&p1, f * 0.9972) * 0.46f
                  + osc_pulse(&p2, f * 1.0029, pw) * 0.42f
                  + osc_tri(&psub, f * 0.5) * 0.24f;
        float env_a = adsr(t, dur_sec, 0.022, 0.35, 0.72, rel);
        float env_f = adsr(t, dur_sec, 0.028, 0.48, 0.36, rel * 0.8);
        float cut = cut_base + env_amt * env_f;
        ppan(&b_poly, s0 + i, ladder_tick(&flt, vco * 0.85f, cut, 0.32f) * env_a * vel * 0.46f, pan);
    }
}

/* 5. LEAD MODULAIRE LIQUIDE & VELOUTÉ À GRAIN (présence médium veloutée, zéro stridence) */
static void inst_liquid_lead(double t_sec, double dur_sec, int m_from, int m_to,
                             float vel, float pan, float warmth)
{
    size_t s0 = sf(t_sec);
    double rel = 0.52;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.33, pm = 0.0;
    Ladder4 flt = { 0 };
    SVF f_air = { 0 };
    float gbuf[2048] = { 0 };
    int gpos = 0;
    float drift = 0.0f;

    /* Portamento expressif borné pour un phrasé musical net à haut tempo */
    double dm = (double)(m_from - m_to);
    if (dm > 3.0) dm = 3.0;
    else if (dm < -3.0) dm = -3.0;
    double gl_rate = (dur_sec < 0.40) ? 44.0 : 26.0;
    float hi_tame = (m_to > 76) ? (1.0f / (1.0f + 0.04f * (float)(m_to - 76))) : 1.0f;

    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * gl_rate);
        double vib = (t > 0.14 ? fmin((t - 0.14) / 0.26, 1.0) : 0.0) * 0.13 * sin(2.0 * PI * 5.2 * t);
        drift = drift * 0.9992f + rnd() * 0.00065f;
        double f = mtof(m_to + dm * gl + vib + drift * 0.30);

        double fm_idx = (0.42 + 0.48 * warmth) * exp(-t * 15.0) + 0.07;
        float fm_voice = sinf((float)(2.0 * PI * p1 + fm_idx * sin(2.0 * PI * pm)));
        float body = osc_tri(&p2, f * 0.9990) * 0.48f + osc_saw(&p1, f * 1.0012) * 0.26f + fm_voice * 0.50f;
        pm += (f * 2.001) / SR;
        if (pm >= 1.0) pm -= 1.0;

        float env = adsr(t, dur_sec, 0.011, 0.28, 0.72, rel);
        float grain = svf(&f_air, rnd(), (float)(f * 2.2 + 760.0), 0.42f).bp * (0.040f + 0.12f * expf((float)(-t * 42.0)));
        float cut = 520.0f + (1750.0f + 1150.0f * warmth) * (0.30f + 0.70f * expf((float)(-t * 5.5))) * env;
        if (cut > 3900.0f) cut = 3900.0f;
        float filtered = ladder_tick(&flt, (body + grain) * 0.92f, cut, 0.36f);

        gbuf[gpos] = filtered;
        int d1 = (int)(485.0 + 42.0 * sin(2.0 * PI * 1.7 * t));
        int d2 = (int)(840.0 + 55.0 * cos(2.0 * PI * 1.3 * t));
        float sh_l = gbuf[(gpos - d1) & 2047] * 0.24f;
        float sh_r = gbuf[(gpos - d2) & 2047] * 0.24f;
        gpos = (gpos + 1) & 2047;

        float v = filtered * env * vel * 0.78f * hi_tame;
        buf_put(&b_lead, s0 + i, v * pan_l(pan) + sh_l * env * vel * 0.48f * hi_tame,
                                 v * pan_r(pan) + sh_r * env * vel * 0.48f * hi_tame);
    }
}

/* 6. BASSE MODULAIRE PROFONDE & MICRO-PERCS CRISTALLINES */
static void inst_deep_bass(double t_sec, double dur_sec, int m_from, int m_to, float vel, float bite)
{
    size_t s0 = sf(t_sec);
    double rel = 0.09;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double ps = 0.0, p1 = 0.0, p2 = 0.37;
    Ladder4 flt = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 34.0));
        float sub = sinf((float)(2.0 * PI * ps)) * 0.74f;
        ps += f / SR;
        if (ps >= 1.0) ps -= 1.0;
        float osc = osc_saw(&p1, f * 0.997) * 0.55f + osc_pulse(&p2, f * 1.003, 0.34) * 0.45f;
        float env = adsr(t, dur_sec, 0.005, 0.16, 0.78, rel);
        float cut = 140.0f + (420.0f + 1350.0f * bite) * expf((float)(-t * 11.0));
        float mid = ladder_tick(&flt, osc * 1.15f, cut, 0.44f);
        float out = tanhf((sub + mid * (0.60f + 0.40f * bite)) * 1.18f) * env * vel * 0.78f;
        buf_put(&b_bass, s0 + i, out, out);
    }
}

static void inst_water_glass(double t_sec, int midi, float vel, float pan, float sweep)
{
    size_t s0 = sf(t_sec), n = (size_t)(0.26 * SR);
    double f0 = mtof(midi), p1 = 0.0, p2 = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + sweep * exp(-t * 52.0));
        float s = sinf((float)(2.0 * PI * p1)) * 0.78f
                + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 28.0)) * 0.24f;
        p1 += f / SR;
        p2 += (f * 2.756) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        float env = (1.0f - expf((float)(-t * 480.0))) * expf((float)(-t * 13.5));
        ppan(&b_water, s0 + i, s * env * vel * 0.46f, pan);
    }
}

/* ==================== MATÉRIAU THÉMATIQUE ORIGINAL EN SI MINEUR (100 % NEUF) ==================== */

/* Harmonie riche et cinématographique sur 8 mesures : Bm9 -> Gmaj7#11 -> Em9 -> F#7alt -> Bm11 -> Dmaj9/A -> C#m7b5 -> F#7b9 */
static const int CHORDS_BM[8][4] = {
    { 47, 54, 57, 61 }, /* 0: Bm9      (B2 F#3 A3 C#4) */
    { 43, 50, 54, 61 }, /* 1: Gmaj7#11 (G2 D3 F#3 C#4) */
    { 40, 47, 50, 54 }, /* 2: Em9      (E2 B2 D3 F#3)  */
    { 42, 49, 52, 58 }, /* 3: F#7      (F#2 C#3 E3 A#3)*/
    { 47, 54, 57, 64 }, /* 4: Bm11     (B2 F#3 A3 E4)  */
    { 45, 50, 54, 61 }, /* 5: Dmaj9/A  (A2 D3 F#3 C#4) */
    { 49, 55, 59, 64 }, /* 6: C#m7b5   (C#3 G3 B3 E4)  */
    { 42, 49, 55, 58 }, /* 7: F#7b9    (F#2 C#3 G3 A#3)*/
};
static const int ROOTS_BM[8] = { 35, 31, 40, 42, 35, 33, 37, 42 }; /* B1 G1 E2 F#2 B1 A1 C#2 F#2 */

typedef struct { int bar; double step, len; int midi; float vel; } LNote;

/* THÈME PRINCIPAL (asymétrique, chantant, avec soupirs, syncopes et grands élans — jamais mécanique !) */
static const LNote MOTIF_LAB[] = {
    /* Bar 0 (Bm9) : élan F#4 -> D5 tenu -> C#5 -> B4 */
    { 0, 0.0, 1.5, 66, 0.72f }, { 0, 1.5, 5.5, 74, 0.94f }, { 0, 7.0, 3.0, 73, 0.84f }, { 0, 10.0, 3.5, 71, 0.80f },
    /* Bar 1 (Gmaj7#11) : saut lumineux vers F#5 -> E5 -> D5 */
    { 1, 0.0, 3.0, 69, 0.82f }, { 1, 3.0, 5.0, 78, 0.98f }, { 1, 8.0, 3.0, 76, 0.88f }, { 1, 11.0, 3.0, 74, 0.82f },
    /* Bar 2 (Em9) : respiration sur 0, entrée syncopée B4 -> G5 -> F#5 -> D5 */
    { 2, 1.5, 2.5, 71, 0.82f }, { 2, 4.0, 4.5, 79, 0.96f }, { 2, 8.5, 2.5, 78, 0.86f }, { 2, 11.0, 3.0, 74, 0.80f },
    /* Bar 3 (F#7) : C#5 long -> A#4 tendu -> B4 -> C#5 */
    { 3, 0.0, 5.0, 73, 0.88f }, { 3, 5.0, 4.0, 70, 0.86f }, { 3, 9.0, 2.5, 71, 0.80f }, { 3, 11.5, 2.5, 73, 0.84f },
    /* Bar 4 (Bm11) : envolée D5 -> A5 ! -> G5 -> F#5 -> E5 */
    { 4, 0.0, 2.5, 74, 0.88f }, { 4, 2.5, 4.5, 81, 1.00f }, { 4, 7.0, 2.5, 79, 0.92f }, { 4, 9.5, 2.0, 78, 0.88f }, { 4, 11.5, 2.5, 76, 0.84f },
    /* Bar 5 (Dmaj9/A) : redescente tendre F#5 -> E5 -> D5 -> B4 */
    { 5, 0.0, 4.5, 78, 0.94f }, { 5, 4.5, 3.5, 76, 0.86f }, { 5, 8.0, 3.5, 74, 0.84f }, { 5, 11.5, 2.5, 71, 0.78f },
    /* Bar 6 (C#m7b5) : tension dramatique G5 -> E5 -> B4 -> C#5 */
    { 6, 0.0, 4.0, 79, 0.94f }, { 6, 4.0, 4.0, 76, 0.88f }, { 6, 8.0, 3.0, 71, 0.82f }, { 6, 11.0, 3.0, 73, 0.86f },
    /* Bar 7 (F#7b9) : D5 -> C#5 -> A#4 suspendu */
    { 7, 0.0, 4.0, 74, 0.88f }, { 7, 4.0, 4.0, 73, 0.86f }, { 7, 8.0, 5.5, 70, 0.88f },
};
#define N_MOTIF_LAB (int)(sizeof MOTIF_LAB / sizeof MOTIF_LAB[0])

/* DÉVELOPPEMENT ORNÉ DU THÈME (sauts vers Si5 = 83, appoggiatures, contre-rythmes) */
static const LNote MOTIF_LAB_DEV[] = {
    { 0, 0.0, 2.0, 71, 0.86f }, { 0, 2.0, 4.0, 78, 0.96f }, { 0, 6.0, 2.0, 76, 0.84f }, { 0, 8.0, 3.0, 74, 0.88f }, { 0, 11.0, 3.0, 73, 0.84f },
    { 1, 0.0, 3.0, 74, 0.88f }, { 1, 3.0, 5.0, 81, 0.98f }, { 1, 8.0, 3.0, 78, 0.90f }, { 1, 11.0, 3.0, 76, 0.86f },
    { 2, 0.0, 2.0, 74, 0.84f }, { 2, 2.0, 5.0, 79, 0.96f }, { 2, 7.0, 3.0, 83, 1.00f }, { 2, 10.0, 4.0, 79, 0.90f },
    { 3, 0.0, 4.0, 78, 0.92f }, { 3, 4.0, 4.0, 76, 0.88f }, { 3, 8.0, 3.0, 73, 0.84f }, { 3, 11.0, 3.0, 70, 0.86f },
    { 4, 0.0, 2.0, 74, 0.90f }, { 4, 2.0, 2.0, 78, 0.88f }, { 4, 4.0, 4.0, 83, 1.00f }, { 4, 8.0, 3.0, 81, 0.94f }, { 4, 11.0, 3.0, 78, 0.88f },
    { 5, 0.0, 4.0, 81, 0.96f }, { 5, 4.0, 4.0, 78, 0.90f }, { 5, 8.0, 3.0, 76, 0.86f }, { 5, 11.0, 3.0, 74, 0.82f },
    { 6, 0.0, 3.5, 79, 0.94f }, { 6, 3.5, 4.5, 83, 0.98f }, { 6, 8.0, 3.0, 79, 0.90f }, { 6, 11.0, 3.0, 76, 0.86f },
    { 7, 0.0, 4.0, 78, 0.92f }, { 7, 4.0, 4.0, 76, 0.88f }, { 7, 8.0, 3.0, 73, 0.86f }, { 7, 11.0, 3.0, 70, 0.90f },
};
#define N_MOTIF_LAB_DEV (int)(sizeof MOTIF_LAB_DEV / sizeof MOTIF_LAB_DEV[0])

/* ==================== HELPERS D'ORCHESTRATION & GROOVES ACOUSTIQUES ==================== */

static void play_piano_7_8(double t0, double step, const LNote *mel, int n, int trans,
                           float vel, float pan, float felt, int with_lh)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        inst_piano(at, mel[i].len * step * 1.15, mel[i].midi + trans, mel[i].vel * vel, pan, felt);
    }
    if (with_lh) {
        for (int b = 0; b < 8; b++) {
            double tb = t0 + b * bar;
            inst_piano(tb + 0.0 * step, 4.5 * step, CHORDS_BM[b][0], 0.56f * vel, -0.44f, felt + 0.10f);
            inst_piano(tb + 4.0 * step, 4.5 * step, CHORDS_BM[b][1], 0.50f * vel, -0.28f, felt + 0.10f);
            inst_piano(tb + 8.0 * step, 5.8 * step, CHORDS_BM[b][2], 0.52f * vel, -0.16f, felt + 0.10f);
            inst_piano(tb + 11.0 * step, 3.0 * step, CHORDS_BM[b][3], 0.44f * vel, -0.06f, felt + 0.12f);
        }
    }
}

static void play_poly_7_8(double t0, double step, float vel, float cut_base, float env_amt)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        for (int k = 0; k < 4; k++)
            inst_analog_poly(tb, bar * 0.96, CHORDS_BM[b][k], vel, -0.58f + 0.38f * k, cut_base, env_amt);
    }
}

static void play_strings_chords_7_8(double t0, double step, float vel)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        for (int k = 0; k < 4; k++)
            inst_strings(tb, bar * 0.98, CHORDS_BM[b][k], CHORDS_BM[b][k], vel * 0.72f, -0.56f + 0.37f * k, 0.22f);
    }
}

static void play_strings_mel_7_8(double t0, double step, const LNote *mel, int n, int trans, float vel, float pan)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        inst_strings(at, mel[i].len * step * 0.96, prev + trans, mel[i].midi + trans,
                     mel[i].vel * vel, pan, 0.08f);
    }
}

static void play_lead_7_8(double t0, double step, const LNote *mel, int n, int trans, float vel, float pan, float warmth)
{
    double bar = 14.0 * step;
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * bar + mel[i].step * step;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        inst_liquid_lead(at, mel[i].len * step * 0.94, prev + trans, mel[i].midi + trans,
                         mel[i].vel * vel, pan, warmth);
    }
}

static void play_bass_7_8(double t0, double step, float vel, float bite, int active)
{
    double bar = 14.0 * step;
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int r = ROOTS_BM[b], nr = ROOTS_BM[(b + 1) % 8];
        inst_deep_bass(tb, 5.6 * step, r, r, vel, bite);
        if (!active) {
            inst_deep_bass(tb + 8 * step, 5.6 * step, r, r + 7, vel * 0.86f, bite * 0.8f);
        } else {
            inst_deep_bass(tb + 6 * step,  2.0 * step, r, r + 7, vel * 0.84f, bite);
            inst_deep_bass(tb + 8 * step,  3.6 * step, r + 7, r + 12, vel * 0.90f, bite);
            inst_deep_bass(tb + 12 * step, 1.8 * step, r + 12, nr, vel * 0.88f, bite * 1.1f);
        }
    }
}

/* Groove acoustique 7/8 (100 % naturel, ghosts vivants, zéro boing, variations sur chaque mesure !) */
static void play_acoustic_7_8(double tb, double step, int bar_i, float gain, float hp_hz, int intense)
{
    int m4 = bar_i % 4;
    if (bar_i == 0 && hp_hz <= 0.0f) kit_cymbal(&b_drums, tb, 0.92f * gain, 1.25, 3, -0.14f);

    /* Kicks syncopés en 4+4+6 */
    kit_kick(&b_drums, tb + 0 * step, 1.00f * gain, 49.0f, hp_hz);
    if (m4 == 0)      kit_kick(&b_drums, tb + 6 * step, 0.78f * gain, 52.0f, hp_hz);
    else if (m4 == 1) kit_kick(&b_drums, tb + 3 * step, 0.76f * gain, 53.0f, hp_hz);
    else if (m4 == 2) kit_kick(&b_drums, tb + 5 * step, 0.74f * gain, 52.0f, hp_hz);
    else              kit_kick(&b_drums, tb + 6 * step, 0.80f * gain, 51.0f, hp_hz);
    kit_kick(&b_drums, tb + 8 * step, 0.94f * gain, 49.0f, hp_hz);
    if (intense && (m4 == 1 || m4 == 3))
        kit_kick(&b_drums, tb + 13 * step, 0.78f * gain, 53.0f, hp_hz);

    /* Caisses claires claquantes + ghost-notes organiques */
    kit_snare(&b_drums, tb + 4 * step,  0.98f * gain, 194.0f, 0.14f, -0.04f, hp_hz);
    kit_snare(&b_drums, tb + 10 * step, 1.00f * gain, (m4 == 2) ? 204.0f : 198.0f, 0.20f, 0.05f, hp_hz);

    kit_snare(&b_drums, tb + 2 * step, 0.34f * gain, 224.0f, 0.75f,  0.18f, hp_hz);
    kit_snare(&b_drums, tb + 7 * step, 0.44f * gain, 216.0f, 0.65f, -0.16f, hp_hz);
    kit_snare(&b_drums, tb + 9 * step, 0.30f * gain, 228.0f, 0.80f,  0.20f, hp_hz);
    if (intense) {
        kit_snare(&b_drums, tb + 12 * step, 0.42f * gain, 220.0f, 0.68f, -0.22f, hp_hz);
        if (m4 == 2) kit_tom(&b_drums, tb + 11.5 * step, 0.84f * gain, 134.0f, 0.34f);
    }

    /* Charleston / Ride bronze B20 */
    for (int s = 0; s < 14; s++) {
        if (s % 2 == 0 || s == 7 || s == 11 || (intense && s == 3)) {
            int op = (s == 12 && (bar_i & 1));
            int kind = op ? 1 : ((intense && s % 4 == 0) ? 2 : 0);
            double dur = op ? 0.22 : (kind == 2 ? 0.36 : 0.052);
            kit_cymbal(&b_drums, tb + s * step,
                       ((s == 0 || s == 4 || s == 8) ? 0.78f : 0.46f) * gain,
                       dur, kind, (s & 1) ? 0.28f : 0.22f);
        }
    }
}

/* ==================== LES 6 ACTES DE « LABYRINTHE » ==================== */

/* Acte I : Nocturne au Piano (0:00–0:32, 92 BPM rubato, 7/8 — INTIME, PUR, ZÉRO BATTERIE puis approche) */
static double act1_nocturne(double t0)
{
    /* Cycle 1 (8 mesures à 94 BPM avec léger rubato organique = ~18.5 s) : Piano feutré + Analog Poly + Water Glass */
    static const double bpms[8] = { 92.0, 94.0, 95.0, 91.0, 95.0, 96.0, 93.0, 89.0 };
    double bt[9];
    bt[0] = t0;
    for (int b = 0; b < 8; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        double bar  = 14.0 * step;
        /* Main gauche piano feutré */
        inst_piano(bt[b] + 0.0 * step, 4.8 * step, CHORDS_BM[b][0], 0.56f, -0.44f, 0.30f);
        inst_piano(bt[b] + 4.0 * step, 4.8 * step, CHORDS_BM[b][1], 0.50f, -0.28f, 0.30f);
        inst_piano(bt[b] + 8.0 * step, 6.0 * step, CHORDS_BM[b][2], 0.52f, -0.16f, 0.30f);
        /* Analog poly chaud dès la mesure 4 */
        if (b >= 4) {
            for (int k = 0; k < 4; k++)
                inst_analog_poly(bt[b], bar * 1.00, CHORDS_BM[b][k], 0.58f, -0.58f + 0.38f * k, 360.0f, 950.0f);
        }
        /* Micro-gouttes cristallines stéréo qui répondent en contrepoint consonant */
        inst_water_glass(bt[b] + 6.0 * step,  CHORDS_BM[b][3] + 12, 0.52f, -0.66f, -0.16f);
        inst_water_glass(bt[b] + 12.0 * step, CHORDS_BM[b][2] + 24, 0.46f,  0.66f,  0.20f);
        if (b == 7) {
            /* Souffle de caisse claire renversée qui prépare le passage fluide vers 168 BPM */
            kit_rev_snare(&b_drums, bt[b] + 11.2 * step, 2.8 * step, 0.54f, 0.0f);
        }
        bt[b + 1] = bt[b] + bar;
    }
    for (int i = 0; i < N_MOTIF_LAB; i++) {
        int b = MOTIF_LAB[i].bar;
        double step = (60.0 / bpms[b]) / 4.0;
        inst_piano(bt[b] + MOTIF_LAB[i].step * step, MOTIF_LAB[i].len * step * 1.25,
                   MOTIF_LAB[i].midi, MOTIF_LAB[i].vel * 0.92f, 0.16f, 0.18f);
    }

    /* Cycle 2 (8 mesures à 168 BPM, 7/8 = ~10.0 s) : le tempo s'anime, le break acoustique filtré s'ouvre dès la mesure 0 ! */
    double t = bt[8];
    double step2 = (60.0 / 168.0) / 4.0;
    double bar2  = 14.0 * step2;
    play_piano_7_8(t, step2, MOTIF_LAB, N_MOTIF_LAB, 0, 0.90f, 0.16f, 0.14f, 1);
    play_poly_7_8(t, step2, 0.60f, 440.0f, 1250.0f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar2;
        float prog = (float)b / 7.0f;
        play_acoustic_7_8(tb, step2, b, 0.24f + 0.58f * prog, 2800.0f - 2450.0f * prog, 0);
        if (b == 7) {
            kit_roll(&b_drums, tb + 8.5 * step2, 3.5 * step2, 10, 195.0f, 235.0f, 0.48f, 0.92f, -0.55f, 0.55f, 0.55f);
            kit_rev_snare(&b_drums, tb + 12.2 * step2, 1.8 * step2, 0.92f, 0.0f);
        }
    }
    return t + 8.0 * bar2;
}

/* Acte II : L'Engrenage (0:28–0:48, 168 BPM, 7/8, 16 mesures = ~20 s) — Groove acoustique + relais lead */
static double act2_engrenage(double t0)
{
    double step = (60.0 / 168.0) / 4.0;
    double bar  = 14.0 * step;

    /* Cycle 1 (8 mesures) : JUSTE Piano de concert + Basse analogique + Batterie acoustique 7/8 (limpide !) */
    play_piano_7_8(t0, step, MOTIF_LAB, N_MOTIF_LAB, 0, 0.96f, 0.14f, 0.08f, 0);
    play_bass_7_8(t0, step, 0.92f, 0.52f, 0);
    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        if (b == 0) sub_bomb(tb, 0.52, ROOTS_BM[0], 0.90f);
        play_acoustic_7_8(tb, step, b, 0.96f, 0.0f, 0);
        if (b == 3) kit_roll(&b_drums, tb + 10.5 * step, 3.5 * step, 8, 196.0f, 228.0f, 0.58f, 0.98f, -0.45f, 0.45f, 0.52f);
        if (b == 7) {
            kit_tom(&b_drums, tb + 8.5 * step, 0.88f, 152.0f, -0.35f);
            kit_tom(&b_drums, tb + 10.0 * step, 0.88f, 118.0f,  0.35f);
            kit_roll(&b_drums, tb + 11.0 * step, 3.0 * step, 10, 200.0f, 242.0f, 0.62f, 1.02f, -0.55f, 0.55f, 0.62f);
        }
    }
    double t = t0 + 8.0 * bar;

    /* Cycle 2 (8 mesures) : PASSAGE DE RELAIS — Lead modulaire liquide sur MOTIF_LAB_DEV + Poly BBD + Piano épuré ! */
    play_lead_7_8(t, step, MOTIF_LAB_DEV, N_MOTIF_LAB_DEV, 0, 0.98f, -0.08f, 0.68f);
    play_poly_7_8(t, step, 0.60f, 480.0f, 1450.0f);
    play_bass_7_8(t, step, 0.92f, 0.72f, 1);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * bar;
        /* Piano en réponses discrètes sur les temps creux 2 */
        for (int k = 1; k < 4; k++)
            inst_piano(tb + 2.0 * step, 2.2 * step, CHORDS_BM[b][k] + 12, 0.54f, 0.35f - 0.12f * k, 0.12f);
        inst_water_glass(tb + 12.0 * step, CHORDS_BM[b][3] + 12, 0.56f, (b & 1) ? -0.62f : 0.62f, -0.18f);

        play_acoustic_7_8(tb, step, b, 1.00f, 0.0f, 1);
        if (b == 3) kit_roll(&b_drums, tb + 10.0 * step, 4.0 * step, 12, 192.0f, 238.0f, 0.62f, 1.04f, -0.60f, 0.60f, 0.65f);
        if (b == 5) kit_rev_snare(&b_drums, tb + 12.0 * step, 2.0 * step, 0.92f, 0.35f);
        if (b == 7) {
            /* Grande accélération de caisse claire vers le Dédale 11/8 à 184 BPM ! */
            kit_roll(&b_drums, tb + 8.0 * step, 6.0 * step, 18, 188.0f, 255.0f, 0.65f, 1.08f, -0.70f, 0.70f, 0.68f);
        }
    }
    return t + 8.0 * bar;
}

/* Acte III : Dédale 11/8 (0:48–1:17, 184 BPM, 11/8 = 22 doubles-croches = 6+6+6+4, 16 mesures = ~28.7 s) */
static double act3_dedale(double t0, double *ts_at, double *ts_len)
{
    double step = (60.0 / 184.0) / 4.0; /* ~0.0815 s */
    double bar  = 22.0 * step;          /* ~1.793 s */

    /* Progression modulante sur 8 mesures (x2 cycles avec orchestration évolutive !) */
    static const int ch11[8][4] = {
        { 47, 54, 57, 61 }, /* Bm9   */
        { 43, 50, 54, 61 }, /* Gmaj7 */
        { 40, 47, 50, 54 }, /* Em9   */
        { 42, 49, 52, 58 }, /* F#7   */
        { 45, 50, 54, 61 }, /* D/A   */
        { 49, 55, 59, 64 }, /* C#m7b5*/
        { 43, 50, 53, 59 }, /* G7    */
        { 42, 49, 55, 58 }, /* F#7b9 */
    };
    static const int r11[8] = { 35, 31, 40, 42, 33, 37, 31, 42 };
    /* Chant des cordes de chambre en 11/8 (ample, lyrique, 3 à 4 notes expressives par mesure) */
    static const int str11[8][4] = {
        { 71, 78, 76, 74 }, { 73, 78, 81, 78 }, { 76, 79, 78, 74 }, { 73, 76, 73, 70 },
        { 74, 81, 79, 78 }, { 76, 79, 83, 79 }, { 77, 79, 74, 71 }, { 73, 76, 73, 70 },
    };
    static const int spos[4] = { 0, 6, 12, 18 };

    double t = t0;
    for (int cyc = 0; cyc < 2; cyc++) {
        for (int b = 0; b < 8; b++) {
            double tb = t + b * bar;

            /* PAUSE-CHOC Stockpiles sur cycle 1 mesure 4 : 1 impact + vide + solo breakcore 1/64 ! */
            if (cyc == 1 && b == 4) {
                sub_bomb(tb, 0.70, r11[b], 1.02f);
                kit_kick(&b_drums, tb, 1.05f, 46.0f, 0.0f);
                kit_cymbal(&b_drums, tb, 0.96f, 1.40, 3, 0.0f);
                /* 8 steps de vide électrique (~650 ms), puis cascade breakcore 1/64 ! */
                kit_tom(&b_drums, tb + 9.0 * step, 0.90f, 160.0f, -0.45f);
                kit_tom(&b_drums, tb + 11.0 * step, 0.90f, 126.0f,  0.45f);
                kit_roll(&b_drums, tb + 13.0 * step, 9.0 * step, 24, 190.0f, 260.0f, 0.55f, 1.12f, -0.75f, 0.75f, 0.72f);
                /* Réponse cristalline du piano sur le vide */
                inst_piano(tb + 4.0 * step, 4.0 * step, 81, 0.86f, 0.20f, 0.14f);
                inst_piano(tb + 8.0 * step, 4.0 * step, 78, 0.80f, -0.20f, 0.14f);
                continue;
            }

            if (b == 0) {
                sub_bomb(tb, 0.55, r11[0], 0.96f);
                kit_cymbal(&b_drums, tb, 0.95f, 1.35, 3, -0.15f);
            }

            /* Poly analogique + Cordes de chambre (Cycle 0 : cordes solistes ; Cycle 1 : contre-chant baryton du lead !) */
            for (int k = 0; k < 4; k++)
                inst_analog_poly(tb, bar * 0.96, ch11[b][k], 0.58f, -0.60f + 0.40f * k, 460.0f, 1300.0f);

            int p_s = str11[b][0];
            for (int k = 0; k < 4; k++) {
                double d = ((k < 3 ? spos[k + 1] : 22) - spos[k]) * step * 0.96;
                inst_strings(tb + spos[k] * step, d, p_s, str11[b][k], 0.90f + 0.04f * cyc, -0.20f, 0.08f);
                if (cyc == 1 && (k == 1 || k == 3)) {
                    /* Contre-chant chaud à l'octave inférieure (ténor/baryton) : zéro collision dans l'aigu ! */
                    inst_liquid_lead(tb + (spos[k] + 2) * step, 3.2 * step,
                                     str11[b][k] - 12, str11[b][k] - 12, 0.72f, 0.26f, 0.62f);
                }
                p_s = str11[b][k];
            }
            /* Piano en ponctuations sèches sur les steps 3 et 15 */
            for (int k = 1; k < 4; k++) {
                inst_piano(tb + 3 * step,  2.2 * step, ch11[b][k] + 12, 0.62f, 0.40f - 0.14f * k, 0.10f);
                inst_piano(tb + 15 * step, 2.2 * step, ch11[b][k] + 12, 0.58f, -0.40f + 0.14f * k, 0.10f);
            }

            /* Basse profonde en 11/8 (6+6+6+4) */
            inst_deep_bass(tb + 0 * step,  5.5 * step, r11[b], r11[b], 0.94f, 0.78f);
            inst_deep_bass(tb + 6 * step,  5.5 * step, r11[b], r11[b] + 7, 0.88f, 0.82f);
            inst_deep_bass(tb + 12 * step, 5.5 * step, r11[b] + 7, r11[b] + 10, 0.90f, 0.86f);
            inst_deep_bass(tb + 18 * step, 3.8 * step, r11[b] + 10, r11[(b + 1) % 8], 0.92f, 0.90f);

            /* ---- BATTERIE ACOUSTIQUE BREAKCORE 11/8 (6+6+6+4) ---- */
            kit_kick(&b_drums, tb + 0 * step, 1.02f, 48.0f, 0.0f);
            kit_kick(&b_drums, tb + ((b & 1) ? 5 : 6) * step, 0.82f, 52.0f, 0.0f);
            kit_kick(&b_drums, tb + 12 * step, 0.96f, 48.0f, 0.0f);
            kit_kick(&b_drums, tb + 17 * step, 0.80f, 53.0f, 0.0f);

            kit_snare(&b_drums, tb + 3 * step,  0.96f, 196.0f, 0.16f, -0.08f, 0.0f);
            kit_snare(&b_drums, tb + 9 * step,  1.02f, 192.0f, 0.14f,  0.08f, 0.0f);
            kit_snare(&b_drums, tb + 15 * step, 0.98f, 204.0f, 0.22f, -0.05f, 0.0f);

            /* Ghosts serrés & shuffles jungle */
            kit_snare(&b_drums, tb + 2 * step,  0.34f, 224.0f, 0.75f,  0.20f, 0.0f);
            kit_snare(&b_drums, tb + 7 * step,  0.42f, 218.0f, 0.68f, -0.18f, 0.0f);
            kit_snare(&b_drums, tb + 11 * step, 0.36f, 228.0f, 0.78f,  0.22f, 0.0f);
            kit_snare(&b_drums, tb + 19 * step, 0.48f, 214.0f, 0.60f, -0.22f, 0.0f);
            kit_tom(&b_drums,   tb + 20.5 * step, 0.82f, 128.0f + 16.0f * (b % 3), 0.32f);

            for (int s = 0; s < 22; s++) {
                if (s % 2 == 0 || s == 7 || s == 11 || s == 19)
                    kit_cymbal(&b_drums, tb + s * step, (s % 6 == 0) ? 0.82f : 0.48f,
                               (s == 18) ? 0.20 : 0.048, (s == 18) ? 1 : ((s % 6 == 0) ? 2 : 0), 0.26f);
            }

            /* Fills & micro-chops breakcore composés en 1/32 & 1/64 */
            if (b == 2) {
                /* Micro-stutter double-kick + trio de ghosts en fin de mesure 2 */
                kit_kick(&b_drums, tb + 18.5 * step, 0.84f, 54.0f, 0.0f);
                kit_roll(&b_drums, tb + 19.5 * step, 2.5 * step, 6, 210.0f, 244.0f, 0.52f, 0.94f, -0.42f, 0.42f, 0.70f);
            } else if (b == 3) {
                kit_roll(&b_drums, tb + 16.0 * step, 6.0 * step, 14, 194.0f, 245.0f, 0.58f, 1.06f, -0.65f, 0.65f, 0.62f);
            } else if (b == 6 && cyc == 0) {
                kit_rev_snare(&b_drums, tb + 18.0 * step, 3.0 * step, 0.94f, -0.35f);
            } else if (b == 7) {
                if (cyc == 0) {
                    kit_roll(&b_drums, tb + 14.0 * step, 8.0 * step, 20, 242.0f, 188.0f, 0.66f, 1.08f, 0.70f, -0.70f, 0.66f);
                } else {
                    /* Avant la Clairière calme : rafale + arrêt de bande éclair de 320 ms ! */
                    kit_roll(&b_drums, tb + 12.0 * step, 6.2 * step, 16, 192.0f, 250.0f, 0.68f, 1.06f, -0.72f, 0.72f, 0.65f);
                    *ts_at  = tb + 18.2 * step;
                    *ts_len = 3.8 * step;
                }
            }
        }
        t += 8.0 * bar;
    }
    return t;
}

/* Acte IV : Clairière (1:17–1:45, 86 BPM, 5/4 = 20 steps = 3.488 s/bar, 8 mesures = ~28 s)
 * Vraie accalmie lumineuse et feutrée en Ré majeur / Si mineur 9, puis montée en demi-temps lourd ! */
static double act4_clairiere(double t0)
{
    double step = (60.0 / 86.0) / 4.0; /* ~0.1744 s — LENT, PROFOND, CINÉMATOGRAPHIQUE */
    double bar  = 20.0 * step;         /* ~3.488 s */

    static const int ch_d[8][4] = {
        { 50, 57, 61, 66 }, /* Dmaj9  */
        { 47, 54, 57, 61 }, /* Bm9    */
        { 43, 50, 54, 61 }, /* Gmaj7# */
        { 45, 52, 57, 61 }, /* A6/9   */
        { 40, 47, 50, 54 }, /* Em9    */
        { 42, 49, 52, 57 }, /* F#m7   */
        { 43, 50, 54, 59 }, /* Gmaj7  */
        { 42, 49, 55, 58 }, /* F#7b9  */
    };
    static const int root_d[8] = { 38, 35, 31, 33, 40, 42, 31, 42 };
    /* Thème calme MOTIF_CLAIR en Ré majeur */
    static const int mel_d[8][4] = {
        { 73, 78, 76, 74 }, { 73, 74, 78, 76 }, { 74, 78, 81, 78 }, { 76, 74, 73, 69 },
        { 71, 74, 78, 76 }, { 73, 76, 74, 73 }, { 71, 74, 79, 78 }, { 76, 73, 74, 70 },
    };
    static const int mpos[4] = { 0, 6, 12, 16 };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;

        /* Quatuor à cordes soyeux : très intime sur b=0..3 pour un vrai creux dynamique, puis ample sur b=4..7 */
        float str_v = (b < 4) ? (0.48f + 0.04f * b) : (0.68f + 0.04f * (b - 4));
        for (int k = 0; k < 4; k++)
            inst_strings(tb, bar * 1.02, ch_d[b][k], ch_d[b][k], str_v, -0.58f + 0.38f * k, 0.32f);

        /* Mesures 0..3 : Piano feutré + cordes + micro-gouttes sans batterie ! */
        /* Mesures 4..7 : Relais au lead liquide + basse profonde + batterie lente demi-temps 5/4 ! */
        int prev = mel_d[b][0];
        for (int k = 0; k < 4; k++) {
            double d = ((k < 3 ? mpos[k + 1] : 20) - mpos[k]) * step * 0.96;
            if (b < 4) {
                inst_piano(tb + mpos[k] * step, d * 1.25, mel_d[b][k], 0.74f, 0.16f, 0.30f);
                if (k == 0 || k == 2)
                    inst_piano(tb + mpos[k] * step + 0.04, d * 1.2, ch_d[b][k], 0.44f, -0.35f, 0.34f);
            } else {
                inst_liquid_lead(tb + mpos[k] * step, d * 0.94, prev, mel_d[b][k], 0.84f, -0.10f, 0.45f);
                if (k == 0 || k == 2)
                    inst_piano(tb + mpos[k] * step, d * 1.20, mel_d[b][k] + 12, 0.50f, 0.36f, 0.20f);
            }
            prev = mel_d[b][k];
        }
        inst_water_glass(tb + 4.0 * step,  ch_d[b][3] + 12, (b < 4) ? 0.44f : 0.52f, -0.68f, -0.15f);
        inst_water_glass(tb + 14.0 * step, ch_d[b][2] + 24, (b < 4) ? 0.40f : 0.48f,  0.68f,  0.18f);

        if (b >= 4) {
            inst_deep_bass(tb, 11.2 * step, root_d[b], root_d[b], 0.84f, 0.28f + 0.08f * (b - 4));
            inst_deep_bass(tb + 12 * step, 7.6 * step, root_d[b], root_d[(b + 1) % 8], 0.78f, 0.36f);

            /* Batterie lente, immense et organique en 5/4 (chaque coup claque dans l'espace !) */
            kit_kick(&b_drums,   tb + 0 * step,  0.96f, 46.0f, 0.0f);
            kit_kick(&b_drums,   tb + 9 * step,  0.74f, 50.0f, 0.0f);
            kit_snare(&b_drums,  tb + 6 * step,  0.96f, 188.0f, 0.05f, -0.04f, 0.0f);
            kit_snare(&b_drums,  tb + 16 * step, 0.94f, 194.0f, 0.10f,  0.04f, 0.0f);
            kit_snare(&b_drums,  tb + 14 * step, 0.36f, 218.0f, 0.72f, -0.22f, 0.0f);
            kit_cymbal(&b_drums, tb + 0 * step,  0.70f, 0.55, 2, 0.30f);
            kit_cymbal(&b_drums, tb + 6 * step,  0.62f, 0.48, 2, 0.30f);
            kit_cymbal(&b_drums, tb + 12 * step, 0.66f, 0.52, 2, 0.30f);

            if (b == 6) {
                /* Micro-rafale 1/64 de ghosts dans le tempo lent -> frisson garanti ! */
                kit_roll(&b_drums, tb + 17.5 * step, 2.5 * step, 10, 200.0f, 238.0f, 0.40f, 0.86f, -0.55f, 0.55f, 0.72f);
            } else if (b == 7) {
                /* Grande montée de caisse claire live vers l'apogée à 190 BPM ! */
                kit_rev_snare(&b_drums, tb + 10.0 * step, 3.0 * step, 0.86f, 0.0f);
                kit_roll(&b_drums, tb + 13.0 * step, 3.5 * step, 8,  188.0f, 212.0f, 0.55f, 0.88f, -0.45f, 0.45f, 0.48f);
                kit_roll(&b_drums, tb + 16.5 * step, 3.5 * step, 16, 212.0f, 265.0f, 0.86f, 1.14f, -0.78f, 0.78f, 0.68f);
            }
        }
    }
    return t0 + 8.0 * bar;
}

/* Acte V : Labyrinthe — Synthèse (1:45–2:11, 190 BPM, 7/8, 24 mesures = ~26.5 s)
 * Climax orchestral et breakcore ciselé : registres clairement étagés + micro-coupures virtuoses ! */
static double act5_synthese(double t0, double *crush_at, double *crush_len)
{
    double step = (60.0 / 190.0) / 4.0; /* ~0.0789 s — RAPIDE, EXALTANT & LISIBLE */
    double bar  = 14.0 * step;          /* ~1.105 s */

    double t = t0;
    for (int cyc = 0; cyc < 3; cyc++) {
        if (cyc == 0) {
            /* Cycle 1 : Lead liquide sur MOTIF_LAB + Piano rythmique + Poly BBD + Break 190 BPM */
            play_lead_7_8(t, step, MOTIF_LAB, N_MOTIF_LAB, 0, 0.94f, 0.08f, 0.70f);
            play_poly_7_8(t, step, 0.60f, 500.0f, 1500.0f);
            for (int b = 0; b < 8; b++) {
                double tb = t + b * bar;
                for (int k = 1; k < 4; k++) {
                    inst_piano(tb + 2.0 * step,  1.8 * step, CHORDS_BM[b][k] + 12, 0.66f, -0.42f + 0.28f * k, 0.08f);
                    inst_piano(tb + 10.0 * step, 1.8 * step, CHORDS_BM[b][k] + 12, 0.62f,  0.42f - 0.28f * k, 0.08f);
                }
            }
        } else if (cyc == 1) {
            /* Cycle 2 : Cordes de chambre lyriques sur MOTIF_LAB (registre médium-aigu soyeux) + micro-gouttes */
            play_strings_mel_7_8(t, step, MOTIF_LAB, N_MOTIF_LAB, 0, 0.90f, -0.14f);
            play_strings_chords_7_8(t, step, 0.56f);
            play_poly_7_8(t, step, 0.46f, 520.0f, 1450.0f);
            for (int b = 0; b < 8; b++) {
                double tb = t + b * bar;
                inst_water_glass(tb + 6.0 * step,  CHORDS_BM[b][3] + 12, 0.58f, -0.68f, -0.20f);
                inst_water_glass(tb + 12.0 * step, CHORDS_BM[b][2] + 24, 0.54f,  0.68f,  0.22f);
            }
        } else {
            /* Cycle 3 : Convergence polyphonique ÉTAGÉE —
             *   - Cordes graves/altos (MOTIF_LAB_DEV -12) : assise symphonique chaleureuse, zéro stridence !
             *   - Piano de concert brillant (MOTIF_LAB_DEV 0) : sommet cristallin qui traverse le break !
             *   - Lead liquide velouté (MOTIF_LAB 0) : contre-chant sur le thème initial ! */
            play_strings_mel_7_8(t, step, MOTIF_LAB_DEV, N_MOTIF_LAB_DEV, -12, 0.96f, -0.22f);
            play_piano_7_8(t, step, MOTIF_LAB_DEV, N_MOTIF_LAB_DEV, 0, 0.96f, 0.16f, 0.05f, 0);
            play_lead_7_8(t, step, MOTIF_LAB, N_MOTIF_LAB, 0, 0.72f, -0.06f, 0.56f);
            play_poly_7_8(t, step, 0.50f, 540.0f, 1500.0f);
        }

        /* Basse avec micro-coupure respirante sur mesure 4 du cycle 1 (flash breakcore) */
        for (int b = 0; b < 8; b++) {
            double tb = t + b * bar;
            if (cyc == 1 && b == 4) continue; /* laisse claquer le solo batterie/piano de la mesure 4 ! */
            int r = ROOTS_BM[b], nr = ROOTS_BM[(b + 1) % 8];
            float bite = 0.86f + 0.05f * cyc;
            inst_deep_bass(tb, 5.6 * step, r, r, 0.96f, bite);
            inst_deep_bass(tb + 6 * step,  2.0 * step, r, r + 7, 0.84f, bite);
            inst_deep_bass(tb + 8 * step,  3.6 * step, r + 7, r + 12, 0.90f, bite);
            inst_deep_bass(tb + 12 * step, 1.8 * step, r + 12, nr, 0.88f, bite * 1.08f);
        }

        for (int b = 0; b < 8; b++) {
            double tb = t + b * bar;

            /* Flash breakcore chirurgical sur cycle 1 mesure 4 : 1 accord piano sec + cascade toms/snare 1/32 ! */
            if (cyc == 1 && b == 4) {
                sub_bomb(tb, 0.42, ROOTS_BM[4], 1.00f);
                kit_kick(&b_drums, tb, 1.04f, 47.0f, 0.0f);
                kit_cymbal(&b_drums, tb, 0.92f, 1.15, 3, 0.0f);
                for (int k = 0; k < 4; k++)
                    inst_piano(tb + 0.0, 2.2 * step, CHORDS_BM[4][k] + 12, 0.78f, -0.36f + 0.24f * k, 0.06f);
                kit_tom(&b_drums, tb + 4.0 * step, 0.90f, 165.0f, -0.45f);
                kit_tom(&b_drums, tb + 5.5 * step, 0.88f, 134.0f,  0.00f);
                kit_tom(&b_drums, tb + 7.0 * step, 0.92f, 108.0f,  0.45f);
                kit_roll(&b_drums, tb + 8.5 * step, 5.5 * step, 16, 194.0f, 252.0f, 0.58f, 1.10f, -0.68f, 0.68f, 0.68f);
                continue;
            }

            if (b == 0 || b == 4) sub_bomb(tb, 0.50, ROOTS_BM[b], 0.98f);
            play_acoustic_7_8(tb, step, b + cyc * 2, 1.02f + 0.02f * cyc, 0.0f, 1);

            if (b == 3) {
                kit_roll(&b_drums, tb + 10.0 * step, 4.0 * step, 14, 192.0f, 248.0f, 0.66f, 1.08f, -0.68f, 0.68f, 0.65f);
            } else if (b == 4 && cyc == 2) {
                /* Micro-coup de fouet reverse-snare + double-kick au cœur du dernier cycle */
                kit_rev_snare(&b_drums, tb + 10.0 * step, 2.0 * step, 0.94f, -0.30f);
                kit_kick(&b_drums, tb + 12.2 * step, 0.90f, 52.0f, 0.0f);
                kit_kick(&b_drums, tb + 13.1 * step, 0.94f, 50.0f, 0.0f);
            } else if (b == 5 && cyc >= 1) {
                kit_rev_snare(&b_drums, tb + 6.0 * step, 2.0 * step, 0.96f, -0.35f);
                kit_tom(&b_drums, tb + 11.0 * step, 0.90f, 145.0f, 0.35f);
            } else if (b == 7) {
                if (cyc == 2) {
                    /* Paroxysme ultime 1/128 + flash bitcrush chirurgical de 160 ms avant la coda ! */
                    kit_roll(&b_drums, tb + 6.0 * step, 8.0 * step, 28, 190.0f, 275.0f, 0.72f, 1.16f, -0.80f, 0.80f, 0.72f);
                    *crush_at  = tb + 11.5 * step;
                    *crush_len = 2.5 * step;
                } else {
                    kit_roll(&b_drums, tb + 8.0 * step, 6.0 * step, 20, 248.0f, 188.0f, 0.70f, 1.12f, 0.74f, -0.74f, 0.68f);
                }
            }
        }
        t += 8.0 * bar;
    }
    return t;
}

/* Acte VI : Sortie — Souffle Final (extinction lente en ritardando 98 -> 72 BPM, piano & cordes nus) */
static double act6_sortie(double t0)
{
    sub_bomb(t0, 1.25, 35, 0.88f);
    kit_cymbal(&b_drums, t0, 0.96f, 1.85, 3, 0.0f);

    static const double bpms[8] = { 98.0, 95.0, 92.0, 88.0, 84.0, 80.0, 76.0, 72.0 };
    double bt[9];
    bt[0] = t0;
    for (int b = 0; b < 8; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        double bar  = 14.0 * step;
        float fade  = 1.0f - 0.08f * b;
        for (int k = 0; k < 4; k++)
            inst_strings(bt[b], bar * 1.04, CHORDS_BM[b][k], CHORDS_BM[b][k], 0.66f * fade, -0.58f + 0.38f * k, 0.28f);
        inst_piano(bt[b], 5.0 * step, CHORDS_BM[b][0], 0.56f * fade, -0.44f, 0.28f);
        inst_piano(bt[b] + 8 * step, 5.8 * step, CHORDS_BM[b][2], 0.50f * fade, -0.20f, 0.28f);
        inst_water_glass(bt[b] + 11 * step, CHORDS_BM[b][3] + 12, 0.44f * fade, (b & 1) ? -0.55f : 0.55f, -0.15f);
        bt[b + 1] = bt[b] + bar;
    }

    for (int i = 0; i < N_MOTIF_LAB; i++) {
        int b = MOTIF_LAB[i].bar;
        double step = (60.0 / bpms[b]) / 4.0;
        double at = bt[b] + MOTIF_LAB[i].step * step;
        float fade = 1.0f - 0.07f * b;
        inst_piano(at, MOTIF_LAB[i].len * step * 1.30, MOTIF_LAB[i].midi,
                   MOTIF_LAB[i].vel * 0.90f * fade, 0.14f, 0.24f);
        if (b >= 4) {
            int prev = (i > 0 && MOTIF_LAB[i - 1].bar == b) ? MOTIF_LAB[i - 1].midi : MOTIF_LAB[i].midi;
            inst_strings(at, MOTIF_LAB[i].len * step * 1.05, prev, MOTIF_LAB[i].midi,
                         MOTIF_LAB[i].vel * 0.62f * fade, -0.20f, 0.12f);
        }
    }

    double t_fin = bt[8];
    for (int k = 0; k < 4; k++) {
        inst_piano(t_fin + k * 0.12, 5.2, CHORDS_BM[0][k], 0.72f, -0.42f + 0.28f * k, 0.26f);
        inst_strings(t_fin, 5.6, CHORDS_BM[0][k], CHORDS_BM[0][k], 0.62f, -0.58f + 0.38f * k, 0.34f);
    }
    inst_piano(t_fin + 0.48, 5.0, 74, 0.74f, 0.16f, 0.22f); /* D5 */
    inst_water_glass(t_fin + 1.40, 78, 0.40f, 0.0f, -0.14f);
    return t_fin + 6.4;
}

/* ==================== MASTERING STUDIO MID/SIDE & MESURE DYNAMIQUE ==================== */

static void fx_ms_width(Buffer *b, float side_boost)
{
    SVF lp_l = { 0 }, lp_r = { 0 };
    for (size_t i = 0; i < b->len; i++) {
        float l = b->l[i], r = b->r[i];
        float low_l = svf(&lp_l, l, 115.0f, 0.15f).lp;
        float low_r = svf(&lp_r, r, 115.0f, 0.15f).lp;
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
    size_t i0 = sf(s0), i1 = sf(s1);
    if (i1 > b->len) i1 = b->len;
    if (i1 <= i0) return 0.0f;
    double acc = 0.0;
    for (size_t i = i0; i < i1; i++)
        acc += 0.5 * ((double)b->l[i] * b->l[i] + (double)b->r[i] * b->r[i]);
    return (float)sqrt(acc / (double)(i1 - i0));
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "labyrinthe.wav";
    rnd_seed(20261223);

    size_t max_frames = (size_t)(210.0 * SR);
    Buffer *buses[] = { &b_drums, &b_sub, &b_piano, &b_strings, &b_poly, &b_lead, &b_water, &b_bass };
    for (int i = 0; i < 8; i++) *buses[i] = buf_new(max_frames);

    double ts_at = 0, ts_len = 0, cr_at = 0, cr_len = 0;

    double t0 = 0.25;
    double t1 = act1_nocturne(t0);
    double t2 = act2_engrenage(t1);
    double t3 = act3_dedale(t2, &ts_at, &ts_len);
    double t4 = act4_clairiere(t3);
    double t5 = act5_synthese(t4, &cr_at, &cr_len);
    double t_end = act6_sortie(t5);

    size_t song_end = sf(t_end);
    if (song_end > max_frames) song_end = max_frames;

    if (ts_len > 0) fx_tapestop(&b_drums, sf(ts_at), sf(ts_len));
    if (cr_len > 0) fx_crush(&b_drums, sf(cr_at), sf(cr_at + cr_len), 5, 4);

    /* Traitement studio du bus batterie : 16 premières réflexions + petite pièce + compression bus 4 ms */
    add_early_room(&b_drums, 0.30f);
    Buffer dr_hall = buf_new(max_frames);
    fx_highpass(&b_drums, 36.0f);
    fx_hall(&b_drums, &dr_hall, 0.48f, 5800.0f, 42);
    buf_mix(&b_drums, &dr_hall, 0.16f);
    buf_free(&dr_hall);
    drum_bus_comp(&b_drums, 0.36f, 4.2f, 1.24f);

    /* Chorus BBD Juno-60 sur le poly-synthé analogique */
    fx_bbd_chorus(&b_poly, 2.4f, 0.42f, 0.50f);

    Buffer master = buf_new(max_frames), send_hall = buf_new(max_frames);

    buf_mix(&master, &b_drums, 1.00f);
    buf_mix(&master, &b_sub,   0.86f);

    duck_secs(&b_bass, kick_secs, n_kicks, 0.44f, 0.075);
    buf_mix(&master, &b_bass, 0.80f);

    fx_highpass(&b_piano, 95.0f);
    buf_mix(&master, &b_piano, 0.96f);
    buf_mix(&send_hall, &b_piano, 0.38f);

    fx_highpass(&b_strings, 100.0f);
    buf_mix(&master, &b_strings, 0.94f);
    buf_mix(&send_hall, &b_strings, 0.54f);

    fx_highpass(&b_poly, 120.0f);
    buf_mix(&master, &b_poly, 0.82f);
    buf_mix(&send_hall, &b_poly, 0.42f);

    fx_highpass(&b_lead, 160.0f);
    fx_delay(&b_lead, 0.22, 0.33, 0.30f, 0.24f, 4400.0f);
    buf_mix(&master, &b_lead, 0.92f);
    buf_mix(&send_hall, &b_lead, 0.36f);

    fx_delay(&b_water, 0.26, 0.39, 0.40f, 0.34f, 5800.0f);
    buf_mix(&master, &b_water, 0.86f);
    buf_mix(&send_hall, &b_water, 0.58f);

    Buffer wet_h = buf_new(max_frames);
    fx_highpass(&send_hall, 180.0f);
    fx_hall(&send_hall, &wet_h, 2.55f, 5000.0f, 2026);
    buf_mix(&master, &wet_h, 0.30f);

    master.len = song_end;
    fx_ms_width(&master, 1.15f);
    fx_fade_out(&master, song_end - (size_t)(2.8 * SR), song_end);
    fx_master(&master, 0.175f, 0.96f);

    fprintf(stderr, "labyrinthe — repères : I 0:00 | II %.1fs | III %.1fs | IV %.1fs | V %.1fs | VI %.1fs | fin %.1fs\n",
            t1, t2, t3, t4, t5, t_end);
    fprintf(stderr, "  RMS par acte : I %.3f | II %.3f | III %.3f | IV %.3f | V %.3f | VI %.3f\n",
            seg_rms(&master, t0, t1), seg_rms(&master, t1, t2), seg_rms(&master, t2, t3),
            seg_rms(&master, t3, t4), seg_rms(&master, t4, t5), seg_rms(&master, t5, t_end));
    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < 8; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_hall); buf_free(&wet_h);
    return rc;
}
