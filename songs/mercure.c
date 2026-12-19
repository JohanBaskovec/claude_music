/*
 * mercure.c — « Mercure », breakcore néo-classique / modulaire ultra-rapide et hyper-technique
 * en do# mineur (194 -> 208 -> 126 -> 198 -> 214 -> 98 BPM, mesures impaires 7/8, 11/8, 5/4, 13/8).
 *
 * Inspiré par les morceaux rapides et hyper-denses de Venetian Snares (« Red Orange 2 »,
 * « Stockpiles of Sentiment », « Your Face When I Finally », « Detrimentalist ») :
 *   - 100 % C pur, ZÉRO sample externe, 100 % composé (zéro aléatoire) :
 *       * Moteur de breakcore "tracker" : 8 cellules acoustiques compressées synthétisées au
 *         démarrage (kick de break + salle, caisse claire claquante, ghost-snare + ride,
 *         shuffle de break, ride brillante, crash compressée, piccolo rim, tom résonant), puis
 *         découpées, retriggées (1/32, 1/64, 1/128), renversées, pitch-shiftées, filtrées et
 *         passées dans un résonateur en peigne accordé (mélodies de caisses claires !) à la
 *         double-croche près, avec de vrais silences coupés au scalpel.
 *       * Polyphonie virtuose à 5 voix complexes et vivantes :
 *           1. k_prep_piano  : piano préparé / clavecin métallique (3 cordes Karplus-Strong
 *                              désaccordées + marteau boisé + dispersion inharmonique), en traits
 *                              virtuoses de doubles-croches baroques/romantiques !
 *           2. s_chamber_bow : cordes de chambre frottées (archet avec bruit de colophane,
 *                              4 formants de caisse en bois, portamento & vibrato expressif).
 *           3. s_acid_viper  : acide modulaire à formants mouvants + FM d'enveloppe + slides.
 *           4. s_swarm_fm    : essaim FM 3 opérateurs à rétroaction + micro-grains stéréo.
 *           5. s_reese_morph : basse Reese / neuro à peigne mouvant + sub massif.
 *   - Structure continue en 6 mouvements sans répétition mécanique (~2:50) :
 *       I.   Éclair de Mercure     (194 BPM,  7/8, Do# mineur — piano virtuose + break chirurgical)
 *       II.  Tempête & Syncopes    (208 BPM, 11/8, modulation Fa#m -> Nap. Ré -> Sol#7 — pauses sèches)
 *       III. Chambre Brisée        (126 BPM,  5/4, Mi maj / Do#m9 — cordes lyriques + rafales 1/64)
 *       IV.  Labyrinthe 13/8       (198 BPM, 13/8, Do# mineur hongrois — contrepoint acide/piano + drill)
 *       V.   Fusion à 214 BPM      (214 BPM,  7/8 & 5/8 — paroxysme polyphonique & breakcore total)
 *       VI.  Coda — Verre Brûlé    ( 98 -> 72 BPM, 7/8 — extinction lente de piano & cordes)
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bus de mixage */
static Buffer b_brk, b_sub, b_piano, b_strings, b_acid, b_swarm, b_reese;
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

/* ==================== SYNTHÈSE DES 8 CELLULES DE BREAK ACOUSTIQUE (ZÉRO SAMPLE !) ==================== */

enum {
    CEL_KICK = 0,     /* Kick acoustique punchy + air de salle + charleston */
    CEL_SNARE = 1,    /* Caisse claire de break qui claque + timbre vibrant + salle */
    CEL_GHOST = 2,    /* Ghost-snare serrée + ride (le liant du vrai breakcore !) */
    CEL_SHUFFLE = 3,  /* Double coup ghost-hat/snare façon Amen/Think */
    CEL_RIDE = 4,     /* Cymbale ride bronze vibrante + micro-attaque */
    CEL_CRASH = 5,    /* Crash compressée + impact kick */
    CEL_PICCOLO = 6,  /* Caisse claire piccolo très haute et tranchante */
    CEL_TOM = 7,      /* Tom acoustique boisé + salle */
    N_CELLS = 8
};

static Buffer cells[N_CELLS];

/* Petite pièce acoustique nerveuse + compression bande appliquée à chaque cellule de break */
static void bake_break_room(Buffer *c, float room_mix, float drive, uint32_t seed)
{
    Buffer wet = buf_new(c->len);
    fx_hall(c, &wet, 0.34f, 6800.0f, seed);
    buf_mix(c, &wet, room_mix);
    buf_free(&wet);
    /* Compression + saturation de bande analogique -> grain de break vinyle 100 % synthétique ! */
    for (size_t i = 0; i < c->len; i++) {
        c->l[i] = tanhf(c->l[i] * drive) * 0.92f;
        c->r[i] = tanhf(c->r[i] * drive) * 0.92f;
    }
    /* Léger fondu en tout bout de cellule pour éviter tout clic */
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
            float s = sinf((float)(2.0 * PI * ph[k] + 0.55 * prev));
            prev = s;
            m += s * (1.0f / (1.0f + 0.16f * k));
            ph[k] += (base_hz * r[k]) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float nz = rnd();
        float out = (svf(&bp, m * 0.24f, 6800.0f, 0.32f).bp + svf(&hp, nz, 8200.0f, 0.25f).hp * 0.45f)
                  * expf((float)(-t * (4.2 / fmax(dur, 0.04)))) * vel;
        put_pan(c, s0 + i, out, pan);
    }
}

static void add_brk_kick(Buffer *c, size_t s0, float vel, float f0)
{
    size_t n = (size_t)(0.24 * SR);
    double ph = 0.0;
    SVF bp = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double f = f0 + 195.0 * exp(-t * 54.0) + 90.0 * exp(-t * 250.0);
        float body = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 14.0));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        float nz = rnd();
        float click = svf(&bp, nz, 2100.0f, 0.45f).bp * expf((float)(-t * 200.0)) * 0.55f
                    + svf(&hp, nz, 4800.0f, 0.25f).hp * expf((float)(-t * 360.0)) * 0.30f;
        float v = (body * 1.15f + click) * vel;
        buf_put(c, s0 + i, v, v);
    }
}

static void add_brk_snare(Buffer *c, size_t s0, float vel, float tune_hz, float wire_dec, float pan)
{
    size_t n = (size_t)(0.26 * SR);
    double p1 = 0.0, p2 = 0.0, p3 = 0.0;
    SVF bp1 = { 0 }, bp2 = { 0 }, hp = { 0 }, rim = { 0 };
    for (size_t i = 0; i < n && s0 + i < c->len; i++) {
        double t = (double)i / SR;
        double f = tune_hz * (1.0 + 0.58 * exp(-t * 115.0));
        float shell = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 26.0)) * 0.65f
                    + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 42.0)) * 0.34f
                    + sinf((float)(2.0 * PI * p3)) * expf((float)(-t * 55.0)) * 0.18f;
        p1 += f / SR;
        p2 += f * 1.61 / SR;
        p3 += f * 2.47 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;
        float nz = rnd();
        float wire = svf(&bp1, nz, 2400.0f, 0.38f).bp * expf((float)(-t * wire_dec)) * 0.85f
                   + svf(&bp2, nz, 5200.0f, 0.34f).bp * expf((float)(-t * (wire_dec * 1.25f))) * 0.62f
                   + svf(&hp,  nz, 8500.0f, 0.24f).hp * expf((float)(-t * 58.0)) * 0.44f;
        float crack = svf(&rim, i < 18 ? (nz * 0.5f + 0.5f) : 0.0f, 3800.0f, 0.78f).bp
                    * expf((float)(-t * 150.0)) * 0.78f;
        put_pan(c, s0 + i, (shell + wire + crack) * vel, pan);
    }
}

static void build_break_cells(void)
{
    /* 0: CEL_KICK */
    cells[CEL_KICK] = buf_new((size_t)(0.36 * SR));
    add_brk_kick(&cells[CEL_KICK], 0, 1.00f, 52.0f);
    add_cym_wash(&cells[CEL_KICK], 0, 0.08, 0.24f, 0.22f, 2100.0f);
    bake_break_room(&cells[CEL_KICK], 0.28f, 1.55f, 11);

    /* 1: CEL_SNARE */
    cells[CEL_SNARE] = buf_new((size_t)(0.36 * SR));
    add_brk_snare(&cells[CEL_SNARE], 0, 0.95f, 215.0f, 14.5f, -0.05f);
    add_cym_wash(&cells[CEL_SNARE], 0, 0.14, 0.26f, 0.28f, 1950.0f);
    bake_break_room(&cells[CEL_SNARE], 0.36f, 1.72f, 22);

    /* 2: CEL_GHOST */
    cells[CEL_GHOST] = buf_new((size_t)(0.26 * SR));
    add_brk_snare(&cells[CEL_GHOST], 0, 0.58f, 245.0f, 24.0f, 0.14f);
    add_cym_wash(&cells[CEL_GHOST], 0, 0.12, 0.34f, -0.25f, 2280.0f);
    bake_break_room(&cells[CEL_GHOST], 0.30f, 1.65f, 33);

    /* 3: CEL_SHUFFLE (deux micro-ghosts rapprochés de 48 ms = l'âme du jungle/breakcore !) */
    cells[CEL_SHUFFLE] = buf_new((size_t)(0.28 * SR));
    add_brk_snare(&cells[CEL_SHUFFLE], 0, 0.52f, 260.0f, 28.0f, -0.18f);
    add_cym_wash(&cells[CEL_SHUFFLE], 0, 0.07, 0.38f, 0.32f, 2400.0f);
    add_brk_snare(&cells[CEL_SHUFFLE], (size_t)(0.048 * SR), 0.70f, 232.0f, 20.0f, 0.18f);
    add_cym_wash(&cells[CEL_SHUFFLE], (size_t)(0.048 * SR), 0.10, 0.32f, -0.28f, 2150.0f);
    bake_break_room(&cells[CEL_SHUFFLE], 0.32f, 1.75f, 44);

    /* 4: CEL_RIDE */
    cells[CEL_RIDE] = buf_new((size_t)(0.34 * SR));
    add_cym_wash(&cells[CEL_RIDE], 0, 0.28, 0.58f, 0.30f, 1720.0f);
    bake_break_room(&cells[CEL_RIDE], 0.24f, 1.40f, 55);

    /* 5: CEL_CRASH */
    cells[CEL_CRASH] = buf_new((size_t)(0.68 * SR));
    add_brk_kick(&cells[CEL_CRASH], 0, 0.92f, 48.0f);
    add_cym_wash(&cells[CEL_CRASH], 0, 0.58, 0.72f, -0.15f, 1340.0f);
    bake_break_room(&cells[CEL_CRASH], 0.40f, 1.60f, 66);

    /* 6: CEL_PICCOLO */
    cells[CEL_PICCOLO] = buf_new((size_t)(0.24 * SR));
    add_brk_snare(&cells[CEL_PICCOLO], 0, 0.92f, 345.0f, 22.0f, 0.08f);
    bake_break_room(&cells[CEL_PICCOLO], 0.30f, 1.85f, 77);

    /* 7: CEL_TOM */
    cells[CEL_TOM] = buf_new((size_t)(0.30 * SR));
    {
        size_t n = (size_t)(0.24 * SR);
        double ph = 0.0, ph2 = 0.0;
        for (size_t i = 0; i < n; i++) {
            double t = (double)i / SR;
            double f = 128.0 * (1.0 + 0.45 * exp(-t * 36.0));
            float v = (sinf((float)(2.0 * PI * ph)) * 0.78f
                     + sinf((float)(2.0 * PI * ph2)) * expf((float)(-t * 28.0)) * 0.32f)
                    * expf((float)(-t * 15.0));
            ph += f / SR;
            ph2 += f * 1.59 / SR;
            if (ph >= 1.0) ph -= 1.0;
            if (ph2 >= 1.0) ph2 -= 1.0;
            buf_put(&cells[CEL_TOM], i, v, v);
        }
    }
    bake_break_room(&cells[CEL_TOM], 0.32f, 1.55f, 88);
}

/* ==================== LECTEUR TRACKER DE TRANCHES (PITCH, REVERSE, FILTRE, COMB MÉLODIQUE) ==================== */

/* Joue une tranche de cellule synthétisée avec vitesse, sens, filtre et résonateur en peigne accordé optionnel */
static void slice_hit(double t_sec, double dur_sec, int cell_id, double speed, int reverse,
                      float vel, float pan, float bp_hz, int comb_midi)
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

    /* Enregistrement kick pour le sidechain */
    if ((cell_id == CEL_KICK || cell_id == CEL_CRASH) && !reverse && vel > 0.65f && n_kicks < 8192)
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
        if (bp_hz > 0.0f) {
            mono = svf(&flt, mono, bp_hz, 0.62f).bp * 1.45f;
            sl = sr = mono;
        }
        if (comb_midi > 0) {
            double rp = cpos - clen;
            if (rp < 0.0) rp += 2048.0;
            int j0 = (int)rp, j1 = (j0 + 1) & 2047;
            float fr = (float)(rp - j0);
            float d = cbuf[j0] + fr * (cbuf[j1] - cbuf[j0]);
            clp = clp * 0.16f + d * 0.84f;
            float y = mono * 0.72f + clp * 0.88f;
            cbuf[cpos] = tanhf(y * 1.15f);
            cpos = (cpos + 1) & 2047;
            sl = sr = tanhf((mono * 0.35f + y * 0.75f) * 1.25f);
        }

        /* Micro-enveloppe anti-clic + choke net en fin de tranche */
        float env = 1.0f;
        if (i < 32) env = (float)i / 32.0f;
        if (i > n - 120 && n > 120) env *= (float)(n - i) / 120.0f;

        float l_out = (sl * pan_l(pan) + sr * 0.15f * pan_l(pan)) * env * vel;
        float r_out = (sr * pan_r(pan) + sl * 0.15f * pan_r(pan)) * env * vel;
        buf_put(&b_brk, s0 + i, l_out, r_out);
    }
}

/* Retrigger tracker (1/32, 1/64, 1/128) : accélère, pitch-shifte, ou chante une mélodie au peigne ! */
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
        slice_hit(at, fmax(slice_d * 1.18, 0.025), cell_id, sp, reverse, v, p, 0.0f, cm);
    }
}

/* Sub-bomb breakcore (chute sub-grave sur les impacts clés) */
static void sub_bomb(double t_sec, double dur_sec, int midi, float vel)
{
    size_t s0 = sec_frame(t_sec), n = (size_t)(dur_sec * SR);
    double ph = 0.0, f0 = mtof(midi);
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 1.1 * exp(-t * 28.0));
        float env = (1.0f - expf((float)(-t * 600.0))) * expf((float)(-t * (2.6 / fmax(dur_sec, 0.1))));
        float v = tanhf(sinf((float)(2.0 * PI * ph)) * 1.35f) * env * vel * 0.72f;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        buf_put(&b_sub, s0 + i, v, v);
    }
}

/* ==================== 5 VOIX SYNTHÉTIQUES COMPLEXES & VIRTUOSES ==================== */

/* 1. Piano préparé / clavecin métallique (3 cordes Karplus-Strong désaccordées + marteau boisé + allpass) */
static void k_prep_piano(double t_sec, double dur_sec, int midi, float vel, float pan, float metal)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.55) * SR);
    double f0 = mtof(midi);
    double dlen[3];
    static const double det[3] = { 0.9986, 1.0000, 1.0017 };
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
            float nz = svf(&ex, rnd(), 2200.0f + 5200.0f * vel, 0.25f).lp;
            float metallic = sinf((float)(2.0 * PI * pfm)) * (0.28f + 0.42f * metal);
            pfm += (f0 * (2.73 + 0.11 * s)) / SR;
            dl[s][k] = (nz * 0.75f + metallic) * (0.85f + 0.15f * vel);
        }
    }

    float damp = 0.12f + 0.16f * (1.0f - vel);
    float decay = 0.9925f + 0.0045f * fminf(1.0f, (float)dur_sec);
    float ap_c = 0.20f + 0.18f * metal;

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
        /* Marteau boisé sur les 6 premières ms */
        float hammer = (t < 0.008) ? svf(&body, rnd(), 1450.0f, 0.55f).bp * expf((float)(-t * 380.0)) * 0.45f : 0.0f;
        float gate = t < dur_sec ? 1.0f : expf((float)(-(t - dur_sec) * 11.0));
        float out = asym_sat((sum + hammer) * 1.45f, 0.07f) * gate * vel * 0.48f;
        put_pan(&b_piano, s0 + i, out, pan);
    }
}

/* 2. Cordes de chambre frottées (archet + colophane + 4 formants bois + vibrato/portamento expressif) */
static void s_chamber_bow(double t_sec, double dur_sec, int m_from, int m_to, float vel, float pan)
{
    size_t s0 = sec_frame(t_sec);
    double rel = 0.48;
    size_t n = (size_t)((dur_sec + rel) * SR);
    double p1 = 0.0, p2 = 0.37, p3 = 0.73;
    SVF b1 = { 0 }, b2 = { 0 }, b3 = { 0 }, b4 = { 0 }, ros = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 24.0);
        double vib = (t > 0.10 ? fmin((t - 0.10) / 0.22, 1.0) : 0.0) * 0.22 * sin(2.0 * PI * 5.8 * t);
        double f = mtof(m_to + (m_from - m_to) * gl + vib);

        /* 3 violons/violoncelles légèrement désaccordés + légère pression d'archet */
        float saw = (osc_saw(&p1, f * 0.9965) + osc_saw(&p2, f) + osc_saw(&p3, f * 1.0042)) * 0.34f;
        float rosin = svf(&ros, rnd(), (float)(f * 3.5 + 1400.0), 0.55f).bp
                    * (0.14f + 0.32f * expf((float)(-t * 26.0)));
        float env = adsr(t, dur_sec, 0.045, 0.22, 0.76, rel);
        float src = saw + rosin;

        /* 4 résonances physiques de caisse d'instrument à cordes (A0, B1, pont 2.5k, brillance 4.2k) */
        float v = svf(&b1, src, 290.0f,  0.58f).bp * 0.48f
                + svf(&b2, src, 680.0f,  0.52f).bp * 0.54f
                + svf(&b3, src, 2250.0f, 0.62f).bp * 0.44f
                + svf(&b4, src, 4100.0f, 0.48f).bp * 0.26f;
        float out = asym_sat(v * 1.55f, 0.09f) * env * vel * 0.44f;
        put_pan(&b_strings, s0 + i, out, pan);
    }
}

/* 3. Acide modulaire vipère (303 + FM d'enveloppe + double formant résonant + slides vifs) */
static void s_acid_viper(double t_sec, double dur_sec, int m_from, int m_to,
                         float accent, float vel, float pan)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.06) * SR);
    double pc = 0.0, pm = 0.0;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 44.0));
        double idx = (0.4 + 2.2 * accent) * exp(-t * 28.0);
        float saw = osc_saw(&pc, f);
        float fm  = sinf((float)(2.0 * PI * pc + idx * sin(2.0 * PI * pm)));
        pm += (f * 2.0) / SR;
        if (pm >= 1.0) pm -= 1.0;

        float raw = saw * 0.65f + fm * 0.35f;
        float env = (1.0f - expf((float)(-t * 950.0))) * expf((float)(-t * (16.0 - 7.0 * accent)));
        float cut = 260.0f + (1600.0f + 3600.0f * accent) * expf((float)(-t * 20.0));
        float lp = svf(&f1, raw, cut, 0.82f).lp;
        float bp = svf(&f2, lp, cut * 1.45f, 0.60f).bp * 0.45f;
        float v = tanhf((lp + bp) * (1.75f + 0.8f * accent)) * env * vel * 0.38f;
        put_pan(&b_acid, s0 + i, v, pan);
    }
}

/* 4. Essaim FM 3 opérateurs à rétroaction + micro-grains stéréo (timbre bizarre & cristallin) */
static void s_swarm_fm(double t_sec, double dur_sec, int midi, float vel, float pan, float weird)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.24) * SR);
    double f = mtof(midi);
    double p1 = 0.0, p2 = 0.17, p3 = 0.53;
    float fb = 0.0f;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double env_i = exp(-t * 14.0);
        float m3 = sinf((float)(2.0 * PI * p3 + (0.6 + 1.2 * weird) * fb));
        fb = m3;
        float m2 = sinf((float)(2.0 * PI * p2 + (1.8 + 2.4 * weird) * env_i * m3));
        float c  = sinf((float)(2.0 * PI * p1 + (1.2 + 1.8 * env_i) * m2));
        p1 += f / SR;
        p2 += (f * 2.003) / SR;
        p3 += (f * 3.495) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;

        float env = adsr(t, dur_sec, 0.003, 0.16, 0.45, 0.22);
        float tone = c * 0.68f + svf(&bp, c, (float)(f * 2.5 + 800.0), 0.55f).bp * 0.42f;
        put_pan(&b_swarm, s0 + i, asym_sat(tone * 1.4f, 0.08f) * env * vel * 0.36f, pan);
    }
}

/* 5. Basse Reese / Neuro à peigne mouvant + sub massif */
static void s_reese_morph(double t_sec, double dur_sec, int m_from, int m_to, float vel, float morph)
{
    size_t s0 = sec_frame(t_sec);
    size_t n = (size_t)((dur_sec + 0.09) * SR);
    double ps = 0.0, p1 = 0.0, p2 = 0.41, p3 = 0.77;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 36.0));
        float sub = osc_sine(&ps, f) * 0.72f;
        float r = (osc_saw(&p1, f * 0.992) + osc_saw(&p2, f * 1.000) + osc_saw(&p3, f * 1.0085)) * 0.36f;
        float env = adsr(t, dur_sec, 0.005, 0.14, 0.80, 0.08);
        float c1 = 240.0f + (750.0f + 1200.0f * morph) * (0.35f + 0.65f * expf((float)(-t * 10.0)));
        float c2 = 620.0f + 980.0f * morph * (0.5f + 0.5f * sinf((float)(2.0 * PI * 5.2 * t)));
        float body = svf(&f1, r, c1, 0.58f).lp * 0.75f + svf(&f2, r, c2, 0.66f).bp * 0.48f;
        float v = tanhf((sub + body * (0.65f + 0.45f * morph)) * 1.38f) * env * vel * 0.74f;
        buf_put(&b_reese, s0 + i, v, v);
    }
}

/* ==================== MOTIFS DE BREAKCORE TRACKER (100 % COMPOSÉS, ZÉRO ALÉATOIRE !) ==================== */
/*
 * Chaque caractère d'une grille tracker = 1 double-croche :
 *   'K' kick   | 'k' ghost kick | 'S' snare crack | 's' snare haute | 'g' ghost snare
 *   'h' shuffle| 'R' ride       | 'C' crash+kick  | 'P' piccolo     | 'T' tom
 *   'v' reverse snare pickup    | 'M' comb-snare mélodique | '.' silence coupé au scalpel !
 */
static void play_tracker_bar(double t0, double step, const char *pat,
                             const int *comb_notes, int n_comb, float gain, double pitch_mul)
{
    int len = (int)strlen(pat);
    for (int s = 0; s < len; s++) {
        char c = pat[s];
        if (c == '.') continue;
        double at = t0 + s * step;
        int cm = (comb_notes && n_comb > 0) ? comb_notes[s % n_comb] : 61;
        switch (c) {
        case 'K': slice_hit(at, step * 2.2, CEL_KICK,    1.00 * pitch_mul, 0, 1.00f * gain,  0.00f, 0.0f, 0); break;
        case 'k': slice_hit(at, step * 1.4, CEL_KICK,    1.14 * pitch_mul, 0, 0.76f * gain, -0.10f, 0.0f, 0); break;
        case 'S': slice_hit(at, step * 2.2, CEL_SNARE,   1.00 * pitch_mul, 0, 0.98f * gain, -0.04f, 0.0f, 0); break;
        case 's': slice_hit(at, step * 1.5, CEL_SNARE,   1.22 * pitch_mul, 0, 0.84f * gain,  0.16f, 0.0f, 0); break;
        case 'g': slice_hit(at, step * 1.3, CEL_GHOST,   1.04 * pitch_mul, 0, 0.74f * gain, -0.22f, 0.0f, 0); break;
        case 'h': slice_hit(at, step * 1.8, CEL_SHUFFLE, 1.08 * pitch_mul, 0, 0.80f * gain,  0.24f, 0.0f, 0); break;
        case 'R': slice_hit(at, step * 1.6, CEL_RIDE,    1.05 * pitch_mul, 0, 0.66f * gain,  0.34f, 0.0f, 0); break;
        case 'C': slice_hit(at, step * 4.5, CEL_CRASH,   1.00 * pitch_mul, 0, 0.98f * gain,  0.00f, 0.0f, 0); break;
        case 'P': slice_hit(at, step * 1.4, CEL_PICCOLO, 1.08 * pitch_mul, 0, 0.88f * gain, -0.30f, 0.0f, 0); break;
        case 'T': slice_hit(at, step * 1.8, CEL_TOM,     1.00 * pitch_mul, 0, 0.86f * gain,  0.36f, 0.0f, 0); break;
        case 'v': slice_hit(at, step * 1.9, CEL_SNARE,   1.12 * pitch_mul, 1, 0.86f * gain,  0.38f, 0.0f, 0); break;
        case 'M': slice_hit(at, step * 1.9, CEL_SNARE,   1.05 * pitch_mul, 0, 0.90f * gain, (s & 1) ? -0.45f : 0.45f, 0.0f, cm); break;
        default: break;
        }
    }
}

/* Trait virtuose de piano préparé en doubles-croches sur une mesure entière (jamais simpliste !) */
static void piano_virtuoso_bar(double t0, double step, int nsteps, const int arp[4],
                               int top_accent, int dir, float vel, float metal)
{
    /* Dessine une ligne néo-classique / baroque brisée en doubles-croches avec appuis expressifs */
    static const int fig_up[16]   = { 0, 2, 1, 3, 2, 3, 1, 2, 3, 2, 1, 3, 2, 0, 1, 3 };
    static const int fig_dn[16]   = { 3, 2, 3, 1, 2, 0, 1, 3, 2, 1, 0, 2, 3, 1, 2, 0 };
    static const int fig_leap[16] = { 0, 3, 1, 2, 3, 0, 2, 3, 1, 3, 2, 0, 3, 2, 1, 2 };
    const int *fig = (dir == 0) ? fig_up : ((dir == 1) ? fig_dn : fig_leap);

    for (int s = 0; s < nsteps; s++) {
        /* Quelques micro-respirations rythmiques pour sculpter la phrase */
        if (nsteps >= 14 && s == 7 && dir == 2) continue;
        int idx = fig[s & 15];
        int midi = arp[idx] + ((s == 0 || s == 4 || s == 8 || s == 12) ? 0 : 12);
        if (s == 4 || s == 10) midi = top_accent;
        float accent = (s == 0 || s == 4 || s == 8 || s == 12) ? 1.00f : 0.74f;
        float pan = -0.46f + 0.92f * ((float)(s % 7) / 6.0f);
        k_prep_piano(t0 + s * step, step * (accent > 0.9f ? 1.85 : 1.05),
                     midi, vel * accent, pan, metal);
    }
}

/* Trait d'acide vipère véloce en doubles-croches avec slides et accents */
static void acid_run_bar(double t0, double step, int nsteps, const int sc[7], int phase, float vel)
{
    int prev = sc[phase % 7];
    for (int s = 0; s < nsteps; s++) {
        if (s % 4 == 2 && (phase & 1)) continue; /* syncopes nerveuses */
        int m = sc[(phase + s * 2) % 7] + ((s == 3 || s == 9 || s == 15) ? 12 : 0);
        float acc = (s == 0 || s == 3 || s == 8 || s == 11) ? 0.95f : 0.28f;
        s_acid_viper(t0 + s * step, step * 0.92, prev, m, acc, vel, (s & 1) ? 0.44f : -0.44f);
        prev = m;
    }
}

/* ==================== LES 6 MOUVEMENTS RAPIDES & HYPER-COMPLEXES (~2:45) ==================== */

/* Mvt I : Éclair de Mercure — 194 BPM, 7/8 (14 steps = 1.082 s/bar), Do# mineur, 20 mesures (0:00–0:22) */
static double mvt1_eclair(double t0)
{
    const double step = (60.0 / 194.0) / 4.0; /* ~0.0773 s — ULTRA-NERVEUX ! */
    const double bar  = 14.0 * step;          /* ~1.082 s */

    /* Progression dramatique non-répétitive sur 20 mesures (emprunt napolitain Ré, diminués, Do#m -> Fa#m -> Sol#7) */
    static const int ch[20][4] = {
        { 61, 64, 68, 71 }, { 57, 61, 64, 68 }, { 54, 57, 61, 64 }, { 56, 60, 63, 68 },
        { 61, 64, 68, 75 }, { 59, 63, 66, 71 }, { 57, 61, 64, 71 }, { 56, 60, 62, 68 },
        { 61, 64, 68, 71 }, { 62, 65, 69, 73 }, /* Dmaj/min napolitain dramatique ! */
        { 56, 60, 63, 69 }, { 61, 64, 68, 73 },
        { 54, 57, 61, 68 }, { 57, 60, 63, 69 }, /* A°7 tendu */
        { 56, 60, 63, 68 }, { 61, 64, 68, 71 },
        { 59, 64, 68, 73 }, { 57, 61, 64, 72 }, /* Amaj7#9 */
        { 54, 57, 61, 66 }, { 56, 60, 62, 68 },
    };
    static const int root[20] = { 37,33,42,44, 37,35,33,44, 37,38,44,37, 42,39,44,37, 35,33,42,44 };
    static const int top[20]  = { 80,81,78,80, 83,81,80,78, 80,81,84,85, 83,81,80,83, 85,84,81,80 };
    static const int sc_cs[7] = { 49, 51, 52, 54, 56, 57, 60 }; /* Do# mineur harmonique ! */

    /* Grilles tracker 7/8 (14 doubles-croches) — 8 motifs distincts ultra-denses ! */
    static const char *pats[8] = {
        "K.g.S.h.K.S.gM",
        "K.k.S.g.K.h.Sv",
        "K.h.S.P.k.S.MT",
        "C.g.S.h.K.s.Pv",
        "K.M.S.g.K.h.S.",
        "k.K.S.h.g.S.Mv",
        "K.g.S.T.K.h.SM",
        "C.h.S.P.K.M.Sv",
    };

    for (int b = 0; b < 20; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        /* Piano préparé virtuose en traits rapides dès la seconde 0 ! */
        piano_virtuoso_bar(tb, step, 14, ch[b], top[b], b % 3, 0.86f, 0.45f + 0.02f * b);

        /* Cordes de chambre expressives à partir de la mesure 4 */
        if (b >= 4) {
            int p_str = top[(b > 4) ? b - 1 : b];
            s_chamber_bow(tb, 8.0 * step, p_str, top[b], 0.80f, -0.34f);
            s_chamber_bow(tb + 8 * step, 6.0 * step, top[b], ch[b][2] + 12, 0.72f, 0.34f);
        }
        /* Essaim FM bizarre en hoquet sur les mesures 8..19 */
        if (b >= 8) {
            s_swarm_fm(tb + 2 * step, 2.2 * step, ch[b][3] + 12, 0.64f, -0.64f, 0.55f);
            s_swarm_fm(tb + 9 * step, 2.4 * step, top[b],        0.68f,  0.64f, 0.72f);
        }
        /* Basse Reese mouvante + acide vipère dès la mesure 4 */
        if (b >= 2) {
            s_reese_morph(tb, 5.6 * step, root[b], root[b], 0.90f, 0.50f + 0.02f * b);
            s_reese_morph(tb + 6 * step, 3.6 * step, root[b], root[b] + 7, 0.82f, 0.65f);
            s_reese_morph(tb + 10 * step, 3.8 * step, root[b] + 7, root[(b + 1) % 20], 0.86f, 0.78f);
        }
        if (b >= 12) acid_run_bar(tb, step, 14, sc_cs, b * 3, 0.62f);

        /* ---- BREAKCORE TRACKER À 194 BPM ! ---- */
        if (b == 0) {
            /* Mesure 0 : piano seul + amorce reverse-snare sur les 3 derniers steps ! */
            slice_hit(tb + 11 * step, 3.0 * step, CEL_SNARE, 1.05, 1, 0.92f, 0.0f, 0.0f, 0);
        } else if (b == 1) {
            /* Mesure 1 : explosion crash + sub-bomb + premier break ! */
            sub_bomb(tb, 0.55, root[b], 0.90f);
            play_tracker_bar(tb, step, "C.g.S.h.K.S.Mv", cm, 4, 0.94f, 1.00);
        } else {
            play_tracker_bar(tb, step, pats[b % 8], cm, 4, 0.96f, (b >= 12) ? 1.04 : 1.00);
            if (b % 4 == 0) sub_bomb(tb, 0.48, root[b], 0.88f);
        }

        /* Retriggers chirurgicaux 1/32, 1/64 & 1/128 sur presque chaque phrase ! */
        if (b == 3) {
            slice_retrig(tb + 10 * step, 4.0 * step, 12, CEL_SNARE, 0.92, 1.65, 0, 0.72f, 1.05f, -0.70f, 0.70f, cm, 4);
        } else if (b == 5) {
            slice_retrig(tb + 6 * step, 2.0 * step, 8, CEL_PICCOLO, 1.35, 0.85, 0, 0.68f, 0.98f, 0.60f, -0.60f, NULL, 0);
        } else if (b == 7) {
            /* Buzz 1/128 ultra-rapide qui monte en flèche ! */
            slice_retrig(tb + 9 * step, 5.0 * step, 20, CEL_SNARE, 0.85, 2.15, 0, 0.70f, 1.08f, -0.80f, 0.80f, cm, 4);
        } else if (b == 11) {
            slice_retrig(tb + 8 * step, 3.0 * step, 10, CEL_GHOST, 1.50, 0.90, 1, 0.74f, 1.02f, 0.65f, -0.65f, cm, 4);
        } else if (b == 15) {
            slice_retrig(tb + 10 * step, 4.0 * step, 16, CEL_PICCOLO, 0.95, 1.95, 0, 0.75f, 1.08f, -0.75f, 0.75f, cm, 4);
        } else if (b == 19) {
            /* Cascade finale en 1/64 + silence coupé avant l'accélération à 208 BPM ! */
            slice_retrig(tb + 6 * step, 5.5 * step, 18, CEL_SNARE, 1.70, 0.82, 0, 0.78f, 1.08f, -0.80f, 0.80f, cm, 4);
            slice_hit(tb + 12.2 * step, 1.8 * step, CEL_CRASH, 1.15, 1, 0.95f, 0.0f, 0.0f, 0);
        }
    }
    return t0 + 20.0 * bar;
}

/* Mvt II : Tempête & Syncopes — 208 BPM, 11/8 (22 steps = 1.587 s/bar), pauses sèches Stockpiles, 14 mesures (0:22–0:44) */
static double mvt2_tempete(double t0, double *crush_at, double *crush_len)
{
    const double step = (60.0 / 208.0) / 4.0; /* ~0.0721 s — FURIEUX ! */
    const double bar  = 22.0 * step;          /* ~1.587 s */

    static const int ch[14][4] = {
        { 54, 57, 61, 64 }, { 50, 54, 57, 61 }, { 56, 60, 63, 68 }, { 61, 64, 68, 71 },
        { 52, 56, 59, 64 }, { 57, 61, 64, 68 }, { 54, 58, 61, 66 }, { 59, 62, 66, 69 },
        { 56, 60, 62, 68 }, { 61, 64, 68, 75 }, { 57, 60, 64, 69 }, { 54, 57, 61, 68 },
        { 56, 59, 63, 68 }, { 56, 60, 62, 68 },
    };
    static const int root[14] = { 42,38,44,37, 40,33,42,35, 44,37,33,42, 44,44 };
    static const int sc_fs[7] = { 54, 56, 57, 59, 61, 62, 65 }; /* Fa# mineur harmonique */

    /* Grilles 11/8 (22 steps) avec silences secs ('.') et dialogues de caisse claire/ghosts */
    static const char *pats[6] = {
        "C.g.S.h.K.s.M.K.h.S.Pv",
        "K.h.S.g.k.M.S...K.S.Mv",
        "K.k.S.P.K.h.S.g.M.T.Sv",
        "K.g.S...K.h.S.M.k.P.Sv",
        "C.h.S.M.K.g.S.h.K.s.Pv",
        "K.M.S.g.K.P.S.h...K.Sv",
    };

    for (int b = 0; b < 14; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        /* Mesure 6 : STOP BRUTAL façon « Stockpiles of Sentiment » (silence + basse qui explose + solo comb-snare !) */
        if (b == 6) {
            sub_bomb(tb, 0.65, root[b], 1.05f);
            s_reese_morph(tb, 5.0 * step, root[b], root[b] - 12, 1.02f, 1.00f);
            slice_hit(tb, 4.0 * step, CEL_CRASH, 0.92, 0, 1.00f, 0.0f, 0.0f, 0);
            /* Pause de 6 steps (430 ms de vide électrique !) puis rafale mélodique en 1/64 ! */
            int solo[8] = { 66, 70, 73, 78, 76, 73, 70, 66 };
            slice_retrig(tb + 11 * step, 11.0 * step, 24, CEL_SNARE, 0.95, 1.75, 0, 0.72f, 1.10f, -0.80f, 0.80f, solo, 8);
            s_swarm_fm(tb + 11 * step, 6.0 * step, 78, 0.85f, -0.5f, 0.95f);
            s_swarm_fm(tb + 17 * step, 5.0 * step, 85, 0.88f,  0.5f, 0.95f);
            continue;
        }

        /* Acide vipère + piano en dialogue ultra-serré à 208 BPM */
        acid_run_bar(tb, step, 22, sc_fs, b * 5, 0.76f);
        piano_virtuoso_bar(tb, step, 22, ch[b], ch[b][3] + 12, (b + 1) % 3, 0.76f, 0.68f);

        /* Cordes qui planent au-dessus du chaos */
        s_chamber_bow(tb, 12.0 * step, ch[b][2] + 12, ch[b][3] + 12, 0.78f, (b & 1) ? -0.40f : 0.40f);
        s_chamber_bow(tb + 12 * step, 10.0 * step, ch[b][3] + 12, ch[b][1] + 12, 0.70f, (b & 1) ? 0.40f : -0.40f);

        /* Essaim FM bizarre sur les appuis 6, 12, 18 */
        s_swarm_fm(tb + 6 * step,  2.5 * step, ch[b][3] + 12, 0.66f, -0.66f, 0.80f);
        s_swarm_fm(tb + 16 * step, 2.5 * step, ch[b][2] + 24, 0.62f,  0.66f, 0.85f);

        /* Basse neuro/Reese agressive en 11/8 (6+6+6+4) */
        s_reese_morph(tb + 0 * step,  5.5 * step, root[b], root[b], 0.96f, 0.85f);
        s_reese_morph(tb + 6 * step,  5.5 * step, root[b], root[b] + 7, 0.88f, 0.92f);
        s_reese_morph(tb + 12 * step, 5.5 * step, root[b] + 7, root[b] + 10, 0.92f, 0.96f);
        s_reese_morph(tb + 18 * step, 3.8 * step, root[b] + 10, root[(b + 1) % 14], 0.94f, 1.00f);

        play_tracker_bar(tb, step, pats[b % 6], cm, 4, 1.00f, 1.06);
        if (b == 0 || b == 7) sub_bomb(tb, 0.55, root[b], 0.95f);

        /* Fills 1/64 & 1/128 hyper-techniques */
        if (b == 2 || b == 9) {
            slice_retrig(tb + 16 * step, 6.0 * step, 18, CEL_SNARE, 0.90, 1.95, 0, 0.72f, 1.08f, -0.78f, 0.78f, cm, 4);
        } else if (b == 4 || b == 11) {
            slice_retrig(tb + 10 * step, 4.0 * step, 14, CEL_PICCOLO, 1.65, 0.88, 0, 0.74f, 1.04f, 0.70f, -0.70f, NULL, 0);
        } else if (b == 13) {
            /* Avant la chute vers « Chambre Brisée » (126 BPM) : barrage + flash bitcrush ! */
            slice_retrig(tb + 12 * step, 10.0 * step, 28, CEL_SNARE, 1.85, 0.70, 0, 0.76f, 1.12f, -0.82f, 0.82f, cm, 4);
            *crush_at  = tb + 17.0 * step;
            *crush_len = 5.0 * step;
        }
    }
    return t0 + 14.0 * bar;
}

/* Mvt III : Chambre Brisée — 126 BPM, 5/4 (20 steps = 2.381 s/bar), cordes poignantes + micro-glitches 1/64, 8 mesures (0:44–1:03) */
static double mvt3_chambre(double t0)
{
    const double step = (60.0 / 126.0) / 4.0; /* ~0.1190 s */
    const double bar  = 20.0 * step;          /* ~2.381 s */

    static const int ch[8][4] = {
        { 52, 56, 59, 63 }, /* Emaj7  */
        { 49, 56, 59, 64 }, /* C#m9   */
        { 57, 61, 64, 68 }, /* Amaj7  */
        { 54, 57, 61, 68 }, /* F#m9   */
        { 59, 63, 66, 71 }, /* Bmaj7  */
        { 56, 60, 63, 68 }, /* G#7    */
        { 57, 61, 64, 71 }, /* Amaj9  */
        { 56, 60, 62, 68 }, /* G#7b9  */
    };
    static const int root[8] = { 40, 37, 33, 42, 35, 44, 33, 44 };
    static const int melody[8][4] = {
        { 76, 80, 78, 75 }, { 73, 76, 80, 78 }, { 81, 80, 76, 73 }, { 75, 76, 80, 78 },
        { 78, 83, 81, 78 }, { 80, 78, 75, 72 }, { 76, 80, 83, 81 }, { 80, 78, 75, 76 },
    };

    for (int b = 0; b < 8; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        /* Double chant de cordes de chambre en tierces/sixtes contrapuntiques ! */
        int p1 = melody[b][0];
        static const int mpos[4] = { 0, 6, 12, 16 };
        for (int k = 0; k < 4; k++) {
            double d = ((k < 3 ? mpos[k + 1] : 20) - mpos[k]) * step * 0.96;
            s_chamber_bow(tb + mpos[k] * step, d, p1, melody[b][k], 0.92f, -0.26f);
            s_chamber_bow(tb + mpos[k] * step, d, ch[b][k] + 12, ch[b][(k + 1) % 4] + 12, 0.72f, 0.34f);
            p1 = melody[b][k];
        }

        /* Arpèges cristallins mais rapides du piano préparé en filigrane */
        piano_virtuoso_bar(tb, step, 20, ch[b], melody[b][1], b % 3, 0.70f, 0.32f);

        /* Essaim FM cristallin qui répond dans les hauteurs */
        s_swarm_fm(tb + 4 * step,  3.5 * step, melody[b][0] + 12, 0.56f, -0.68f, 0.45f);
        s_swarm_fm(tb + 14 * step, 3.5 * step, melody[b][2] + 12, 0.58f,  0.68f, 0.55f);

        s_reese_morph(tb, 11.4 * step, root[b], root[b], 0.86f, 0.38f + 0.05f * b);
        s_reese_morph(tb + 12 * step, 7.6 * step, root[b], root[(b + 1) % 8], 0.82f, 0.52f);

        /* Batterie 5/4 lente & lourde qui éclate en micro-rafales 1/64 inattendues ! */
        if (b == 0) {
            slice_hit(tb, 5.0 * step, CEL_CRASH, 0.88, 0, 0.90f, 0.0f, 0.0f, 0);
            slice_hit(tb + 12 * step, 2.5 * step, CEL_SNARE, 0.92, 0, 0.88f, 0.0f, 0.0f, 0);
            slice_retrig(tb + 17 * step, 3.0 * step, 10, CEL_GHOST, 1.0, 1.6, 0, 0.50f, 0.88f, -0.60f, 0.60f, cm, 4);
        } else {
            play_tracker_bar(tb, step, (b & 1) ? "K..g..S.h...K..gS.Mv" : "K.h...S..gK...h.S.Pv",
                             cm, 4, 0.94f, 0.92);
            if (b == 2 || b == 5)
                slice_retrig(tb + 8 * step, 3.0 * step, 12, CEL_SNARE, 1.05, 1.85, 0, 0.64f, 0.98f, -0.72f, 0.72f, cm, 4);
            if (b == 3 || b == 6)
                slice_retrig(tb + 17 * step, 3.0 * step, 14, CEL_PICCOLO, 1.65, 0.90, 1, 0.68f, 1.02f, 0.75f, -0.75f, cm, 4);
            if (b == 7) {
                /* Accélération brutale en 1/64 vers le Labyrinthe 13/8 à 198 BPM ! */
                slice_hit(tb + 10 * step, 4.0 * step, CEL_CRASH, 1.05, 1, 0.95f, 0.0f, 0.0f, 0);
                slice_retrig(tb + 14 * step, 6.0 * step, 22, CEL_SNARE, 0.88, 2.05, 0, 0.74f, 1.12f, -0.82f, 0.82f, cm, 4);
            }
        }
    }
    return t0 + 8.0 * bar;
}

/* Mvt IV : Labyrinthe 13/8 — 198 BPM, 13/8 (26 steps = 1.970 s/bar), Do# mineur hongrois, 12 mesures (1:03–1:27) */
static double mvt4_labyrinthe(double t0, double *ts_at, double *ts_len)
{
    const double step = (60.0 / 198.0) / 4.0; /* ~0.0758 s */
    const double bar  = 26.0 * step;          /* ~1.970 s */

    /* Gamme hongroise en Do# mineur (C# D# E F## G# A B#) -> couleur Venetian Snares incomparable ! */
    static const int sc_hung[7] = { 49, 51, 52, 55, 56, 57, 60 };
    static const int ch[12][4] = {
        { 61, 64, 68, 72 }, /* C#m(maj7) */
        { 57, 61, 64, 67 }, /* A7        */
        { 55, 58, 61, 64 }, /* G°7 (F##°7)*/
        { 56, 60, 63, 68 }, /* G#7       */
        { 61, 64, 68, 75 }, /* C#m9      */
        { 62, 65, 69, 73 }, /* Dm(maj7)  */
        { 56, 60, 62, 68 }, /* G#7b9     */
        { 61, 64, 67, 72 }, /* C#m(#11)  */
        { 57, 60, 64, 68 }, /* Am(maj7)  */
        { 54, 57, 61, 67 }, /* F#m7b9    */
        { 56, 60, 63, 69 }, /* G#7b9     */
        { 61, 64, 68, 72 }, /* C#m(maj7) */
    };
    static const int root[12] = { 37,33,43,44, 37,38,44,37, 33,42,44,37 };

    /* Grilles 13/8 (26 steps = 6+6+6+8) hyper-techniques ! */
    static const char *pats[4] = {
        "C.g.S.h.K.M.S.g.K.h.S.P.Mv",
        "K.k.S.P.K.h.S...K.M.S.g.Sv",
        "K.M.S.g.k.S.h.K.P.S.M.T.Sv",
        "K.h.S.M.K.s.P.g.K.h.S.M.Pv",
    };

    for (int b = 0; b < 12; b++) {
        double tb = t0 + b * bar;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        /* Duel virtuose Piano préparé hongrois + Acide vipère + Essaim FM + Cordes ! */
        piano_virtuoso_bar(tb, step, 26, ch[b], ch[b][3] + 12, b % 3, 0.84f, 0.72f);
        acid_run_bar(tb, step, 26, sc_hung, b * 4 + 1, 0.78f);

        s_chamber_bow(tb, 12.0 * step, ch[b][2] + 12, ch[b][3] + 12, 0.76f, -0.38f);
        s_chamber_bow(tb + 12 * step, 14.0 * step, ch[b][3] + 12, ch[b][0] + 24, 0.80f, 0.38f);

        for (int k = 0; k < 4; k++)
            s_swarm_fm(tb + (3 + k * 6) * step, 2.4 * step, sc_hung[(b + k * 2) % 7] + 24,
                       0.64f, (k & 1) ? -0.68f : 0.68f, 0.88f);

        s_reese_morph(tb + 0 * step,  5.5 * step, root[b], root[b], 0.96f, 0.90f);
        s_reese_morph(tb + 6 * step,  5.5 * step, root[b], root[b] + 7, 0.90f, 0.95f);
        s_reese_morph(tb + 12 * step, 5.5 * step, root[b] + 7, root[b] + 6, 0.94f, 0.98f); /* triton hongrois ! */
        s_reese_morph(tb + 18 * step, 7.5 * step, root[b] + 6, root[(b + 1) % 12], 0.96f, 1.00f);

        play_tracker_bar(tb, step, pats[b % 4], cm, 4, 1.02f, 1.04);
        if (b % 3 == 0) sub_bomb(tb, 0.50, root[b], 0.94f);

        /* Cascades breakcore mélodiques en 13/8 */
        if (b == 1 || b == 5 || b == 9) {
            slice_retrig(tb + 20 * step, 6.0 * step, 18, CEL_SNARE, 0.92, 1.90, 0, 0.74f, 1.08f, -0.76f, 0.76f, cm, 4);
        } else if (b == 3 || b == 7) {
            slice_retrig(tb + 12 * step, 4.0 * step, 14, CEL_PICCOLO, 1.75, 0.85, 0, 0.72f, 1.05f, 0.72f, -0.72f, cm, 4);
            slice_retrig(tb + 21 * step, 5.0 * step, 16, CEL_GHOST,   0.85, 1.70, 1, 0.70f, 1.04f, -0.70f, 0.70f, cm, 4);
        } else if (b == 11) {
            /* Avant l'explosion à 214 BPM : rafale 1/128 + arrêt de bande éclair de 220 ms ! */
            slice_retrig(tb + 16 * step, 7.0 * step, 24, CEL_SNARE, 0.90, 2.25, 0, 0.80f, 1.12f, -0.82f, 0.82f, cm, 4);
            *ts_at  = tb + 23.0 * step;
            *ts_len = 3.0 * step;
        }
    }
    return t0 + 12.0 * bar;
}

/* Mvt V : Fusion à 214 BPM — 7/8 (14 steps) avec coups de fouet 5/8 (10 steps) toutes les 4 mesures, 24 mesures (1:27–1:50) */
static double mvt5_fusion(double t0, double *crush_at, double *crush_len)
{
    const double step = (60.0 / 214.0) / 4.0; /* ~0.0701 s — VITESSE SUPERSONIQUE ! */

    static const int ch[24][4] = {
        { 61, 64, 68, 71 }, { 57, 61, 64, 68 }, { 54, 57, 61, 64 }, { 56, 60, 62, 68 },
        { 61, 64, 68, 75 }, { 62, 65, 69, 73 }, { 56, 60, 63, 69 }, { 61, 64, 68, 73 },
        { 59, 63, 66, 71 }, { 57, 61, 64, 71 }, { 54, 57, 61, 68 }, { 56, 60, 62, 68 },
        { 61, 64, 68, 72 }, { 55, 58, 61, 64 }, { 56, 60, 63, 68 }, { 61, 64, 68, 71 },
        { 57, 61, 64, 72 }, { 59, 64, 68, 73 }, { 54, 57, 61, 66 }, { 56, 60, 62, 68 },
        { 61, 64, 68, 75 }, { 57, 60, 64, 69 }, { 56, 60, 63, 69 }, { 56, 60, 62, 68 },
    };
    static const int root[24] = {
        37,33,42,44, 37,38,44,37, 35,33,42,44,
        37,43,44,37, 33,35,42,44, 37,33,44,44
    };
    static const int sc_cs[7] = { 49, 51, 52, 55, 56, 57, 60 };

    static const char *p14[4] = {
        "C.g.S.h.K.s.Mv",
        "K.k.S.P.K.h.SM",
        "K.M.S.g.K.P.Sv",
        "K.h.S.M.k.S.Pv",
    };
    static const char *p10[2] = {
        "K.g.S.P.Mv",
        "C.h.S.M.Sv",
    };

    double t = t0;
    for (int b = 0; b < 24; b++) {
        int nsteps = (b % 4 == 3) ? 10 : 14; /* 7/8, 7/8, 7/8, 5/8 = coup de fouet perpétuel ! */
        double bar = nsteps * step;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        /* Pause-choc brutale sur les 4 premiers steps de la mesure 12 (mi-parcours !) */
        if (b == 12) {
            sub_bomb(t, 0.55, root[b], 1.08f);
            slice_hit(t, 3.5 * step, CEL_CRASH, 0.90, 0, 1.05f, 0.0f, 0.0f, 0);
            slice_retrig(t + 6 * step, 8.0 * step, 24, CEL_SNARE, 0.90, 2.15, 0, 0.78f, 1.15f, -0.82f, 0.82f, cm, 4);
            piano_virtuoso_bar(t + 6 * step, step, 8, ch[b], ch[b][3] + 12, 2, 0.92f, 0.85f);
            t += bar;
            continue;
        }

        /* Toutes les 5 voix complexes lancées à 214 BPM dans une polyphonie haletante ! */
        piano_virtuoso_bar(t, step, nsteps, ch[b], ch[b][3] + 12, b % 3, 0.88f, 0.78f);
        acid_run_bar(t, step, nsteps, sc_cs, b * 3, 0.78f);
        s_chamber_bow(t, bar * 0.96, ch[b][2] + 12, ch[b][3] + 12, 0.86f, (b & 1) ? -0.35f : 0.35f);
        s_swarm_fm(t + 2 * step, 2.5 * step, ch[b][3] + 12, 0.70f, -0.68f, 0.90f);
        if (nsteps == 14) s_swarm_fm(t + 9 * step, 2.5 * step, ch[b][1] + 24, 0.72f, 0.68f, 0.92f);

        s_reese_morph(t, 3.6 * step, root[b], root[b], 0.98f, 0.95f);
        s_reese_morph(t + 4 * step, 3.6 * step, root[b], root[b] + 7, 0.92f, 0.98f);
        if (nsteps == 14) {
            s_reese_morph(t + 8 * step, 5.6 * step, root[b] + 7, root[(b + 1) % 24], 0.96f, 1.00f);
        } else {
            s_reese_morph(t + 8 * step, 1.8 * step, root[b] + 7, root[(b + 1) % 24], 0.98f, 1.00f);
        }

        play_tracker_bar(t, step, nsteps == 10 ? p10[b & 1] : p14[b & 3], cm, 4, 1.04f, 1.08);
        if (b % 4 == 0) sub_bomb(t, 0.48, root[b], 0.98f);

        /* Fills breakcore fulgurants sur toutes les mesures 5/8 (3, 7, 11, 15, 19, 23) ! */
        if (nsteps == 10) {
            if (b == 23) {
                /* Paroxysme ultime + bitcrush chirurgical avant la coda brisée ! */
                slice_retrig(t + 2 * step, 8.0 * step, 28, CEL_SNARE, 0.85, 2.40, 0, 0.82f, 1.18f, -0.85f, 0.85f, cm, 4);
                *crush_at  = t + 6.0 * step;
                *crush_len = 4.0 * step;
            } else {
                slice_retrig(t + 4 * step, 6.0 * step, 16 + (b % 3) * 4,
                             (b & 4) ? CEL_PICCOLO : CEL_SNARE,
                             (b & 4) ? 1.85 : 0.90, (b & 4) ? 0.82 : 2.05,
                             (b == 15), 0.76f, 1.12f, -0.80f, 0.80f, cm, 4);
            }
        } else if (b % 4 == 1) {
            slice_retrig(t + 10 * step, 4.0 * step, 12, CEL_GHOST, 1.15, 1.75, 0, 0.68f, 1.00f, 0.65f, -0.65f, cm, 4);
        }
        t += bar;
    }
    return t;
}

/* Mvt VI : Coda — Verre Brûlé (98 -> 72 BPM ritardando, 7/8, 6 mesures + accord final suspendu, ~22 s) */
static double mvt6_coda(double t0)
{
    static const double bpms[6] = { 98.0, 94.0, 88.0, 82.0, 76.0, 72.0 };
    static const int ch[6][4] = {
        { 61, 64, 68, 71 }, /* C#m9   */
        { 57, 61, 64, 68 }, /* Amaj7  */
        { 54, 57, 61, 68 }, /* F#m9   */
        { 56, 60, 62, 68 }, /* G#7b9  */
        { 57, 61, 64, 71 }, /* Amaj9  */
        { 61, 64, 68, 75 }, /* C#m9   */
    };

    double t = t0;
    for (int b = 0; b < 6; b++) {
        double step = (60.0 / bpms[b]) / 4.0;
        double bar  = 14.0 * step;
        float fade  = 1.0f - 0.12f * b;
        int cm[4] = { ch[b][0] + 12, ch[b][1] + 12, ch[b][2] + 12, ch[b][3] + 12 };

        if (b == 0) {
            sub_bomb(t, 0.90, 37, 0.92f);
            slice_hit(t, 6.0 * step, CEL_CRASH, 0.82, 0, 0.95f, 0.0f, 0.0f, 0);
        }

        /* Piano préparé ralenti + cordes déchirantes + ultimes éclats de batterie */
        piano_virtuoso_bar(t, step, 14, ch[b], ch[b][3] + 12, b % 3, 0.76f * fade, 0.35f);
        s_chamber_bow(t, bar * 1.04, ch[b][2] + 12, ch[b][3] + 12, 0.84f * fade, -0.24f);
        s_chamber_bow(t, bar * 1.04, ch[b][1] + 12, ch[b][2] + 12, 0.68f * fade,  0.28f);
        if (b < 4) s_reese_morph(t, bar * 0.85, ch[b][0] - 24, ch[b][0] - 24, 0.72f * fade, 0.25f);

        if (b < 3) {
            play_tracker_bar(t, step, "K..gS...K.g.Mv", cm, 4, 0.82f * fade, 0.86);
            if (b == 1) slice_retrig(t + 10 * step, 4.0 * step, 12, CEL_GHOST, 1.4, 0.8, 0, 0.45f, 0.76f, -0.65f, 0.65f, cm, 4);
        } else if (b == 3) {
            slice_hit(t, 2.5 * step, CEL_KICK, 0.84, 0, 0.70f, 0.0f, 0.0f, 0);
            slice_retrig(t + 8 * step, 4.5 * step, 10, CEL_SNARE, 1.15, 0.75, 0, 0.48f, 0.28f, 0.55f, -0.55f, cm, 4);
        }
        t += bar;
    }

    /* Accord final suspendu Do#m9 (piano préparé + cordes + dernier grain FM) */
    for (int k = 0; k < 4; k++) {
        k_prep_piano(t + k * 0.09, 4.2, ch[5][k], 0.68f, -0.45f + 0.30f * k, 0.25f);
        s_chamber_bow(t, 4.5, ch[5][k], ch[5][k], 0.56f, -0.60f + 0.40f * k);
    }
    s_swarm_fm(t + 0.9, 2.8, 85, 0.42f, 0.0f, 0.40f);
    return t + 5.2;
}

/* ==================== ASSEMBLAGE & MIXAGE BREAKCORE SUPERSONIQUE ==================== */

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "mercure.wav";
    rnd_seed(20082015); /* Detrimentalist x Your Face */

    build_break_cells();

    size_t max_frames = (size_t)(165.0 * SR);
    Buffer *buses[] = { &b_brk, &b_sub, &b_piano, &b_strings, &b_acid, &b_swarm, &b_reese };
    for (int i = 0; i < 7; i++) *buses[i] = buf_new(max_frames);

    double cr1_at = 0, cr1_len = 0, ts_at = 0, ts_len = 0, cr2_at = 0, cr2_len = 0;

    double t = 0.20;
    double t1 = mvt1_eclair(t);
    double t2 = mvt2_tempete(t1, &cr1_at, &cr1_len);
    double t3 = mvt3_chambre(t2);
    double t4 = mvt4_labyrinthe(t3, &ts_at, &ts_len);
    double t5 = mvt5_fusion(t4, &cr2_at, &cr2_len);
    double t_end = mvt6_coda(t5);

    fprintf(stderr, "mercure — repères : I 0:00 | II %.1fs | III %.1fs | IV %.1fs | V %.1fs | VI %.1fs | fin %.1fs\n",
            t1, t2, t3, t4, t5, t_end);

    size_t song_end = sec_frame(t_end);
    if (song_end > max_frames) song_end = max_frames;

    /* Effets chirurgicaux breakcore sur le bus batterie (bitcrush & tape-stop ponctuels) */
    if (cr1_len > 0) fx_crush(&b_brk, sec_frame(cr1_at), sec_frame(cr1_at + cr1_len), 6, 4);
    if (ts_len  > 0) fx_tapestop(&b_brk, sec_frame(ts_at), sec_frame(ts_len));
    if (cr2_len > 0) fx_crush(&b_brk, sec_frame(cr2_at), sec_frame(cr2_at + cr2_len), 5, 5);

    Buffer master = buf_new(max_frames), send_room = buf_new(max_frames), send_hall = buf_new(max_frames);

    /* Batterie breakcore hyper-présente, sèche, nerveuse et tranchante ! */
    fx_highpass(&b_brk, 42.0f);
    fx_drive(&b_brk, 1.32f, 0.42f);
    buf_mix(&master, &b_brk, 1.06f);
    buf_mix(&send_room, &b_brk, 0.16f);

    buf_mix(&master, &b_sub, 0.88f);

    /* Basse Reese creusée par les kicks de break */
    duck_secs(&b_reese, kick_secs, n_kicks, 0.45f, 0.072);
    buf_mix(&master, &b_reese, 0.74f);

    /* Piano préparé virtuose : cristallin et mordant */
    fx_highpass(&b_piano, 180.0f);
    fx_delay(&b_piano, 0.155, 0.232, 0.24f, 0.18f, 5600.0f);
    buf_mix(&master, &b_piano, 0.86f);
    buf_mix(&send_hall, &b_piano, 0.34f);

    /* Cordes de chambre expressives dans leur hall de concert */
    fx_highpass(&b_strings, 170.0f);
    buf_mix(&master, &b_strings, 0.84f);
    buf_mix(&send_hall, &b_strings, 0.56f);

    /* Acide vipère & essaim FM : chirurgicaux en stéréo */
    fx_highpass(&b_acid, 210.0f);
    fx_delay(&b_acid, 0.115, 0.172, 0.28f, 0.22f, 4400.0f);
    buf_mix(&master, &b_acid, 0.68f);
    buf_mix(&send_room, &b_acid, 0.14f);

    fx_highpass(&b_swarm, 320.0f);
    fx_delay(&b_swarm, 0.19, 0.28, 0.36f, 0.30f, 5800.0f);
    buf_mix(&master, &b_swarm, 0.76f);
    buf_mix(&send_hall, &b_swarm, 0.42f);

    Buffer wet_r = buf_new(max_frames), wet_h = buf_new(max_frames);
    fx_highpass(&send_room, 320.0f);
    fx_hall(&send_room, &wet_r, 0.42f, 6200.0f, 909);
    buf_mix(&master, &wet_r, 0.20f);

    fx_highpass(&send_hall, 240.0f);
    fx_hall(&send_hall, &wet_h, 2.25f, 4800.0f, 1337);
    buf_mix(&master, &wet_h, 0.28f);

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(2.2 * SR), song_end);
    fx_master(&master, 0.20f, 0.97f);

    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < N_CELLS; i++) buf_free(&cells[i]);
    for (int i = 0; i < 7; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_room); buf_free(&send_hall);
    buf_free(&wet_r); buf_free(&wet_h);
    return rc;
}
