/*
 * visage.c — « Visage », breakcore bizarre & hyper-technique en do mineur hongrois, 202 BPM.
 *
 * Inspiré par Venetian Snares (ère Detrimentalist / My So-Called Life / « Your Face ») :
 *   - Mesures impaires et changements métriques brusques : 7/4 (2+2+3 / 3+2+2), 11/8 (3+3+3+2),
 *     13/8 (3+3+3+4) et 5/4 (3+2), avec coupures sèches de silence.
 *   - 3 breaks vintage entièrement synthétisés en C pur (zéro sample) :
 *       * Break A (Amen crunch : grosse caisse sale, caisse claire résonante, ride brillante),
 *       * Break B (Think/piccolo : caisse claire aiguë 325 Hz, shaker 16e, rimshot sec),
 *       * Break C (Kit industriel/FM : clangs inharmoniques, fouets, impacts).
 *   - Découpe micro-chirurgicale façon tracker (Renoise) : glissandos de vitesse dans la tranche,
 *     roulements drill'n'bass exponentiels jusqu'au buzz audio (1/128), filtres acides résonants,
 *     ring-modulation, résonateur en peigne accordé (mélodies de caisses claires !), gel granulaire.
 *   - Synthés tordus : 303 acide avec glides/accents, basse neuro-FM à formants parlants
 *     (morphing de voyelles A/E/I/O/U), bloops/zaps modulaires inharmoniques, chœur de formants,
 *     cordes de chambre mélancoliques et célesta désaccordé en do mineur hongrois
 *     (C D Eb F# G Ab B).
 *
 * 100 % C pur, zéro sample.
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BPM 202.0

/* Gamme de Do mineur hongrois : C D Eb F# G Ab B */
static const int HUNG[7] = { 0, 2, 3, 6, 7, 8, 11 };

/* Accords de chambre (Cm, Fm/C, Abmaj7#11, G7b9, F#dim7, G7) */
static const int chords[6][4] = {
    { 48, 51, 55, 59 }, /* Cm(maj7) : C3 Eb3 G3 B3 */
    { 48, 53, 56, 60 }, /* Fm/C     : C3 F3 Ab3 C4 */
    { 44, 48, 51, 54 }, /* Ab7/F#°  : Ab2 C3 Eb3 F#3 */
    { 43, 47, 50, 56 }, /* G7b9     : G2 B2 D3 Ab3 */
    { 42, 48, 51, 57 }, /* F#dim7   : F#2 C3 Eb3 A3 */
    { 43, 47, 55, 59 }, /* G        : G2 B2 G3 B3 */
};
static const int roots[6] = { 36, 41, 32, 31, 30, 31 }; /* C2 F2 Ab1 G1 F#1 G1 */

/* Bus de mixage */
static Buffer brk_a, brk_b, brk_c;
static Buffer b_brk, b_brkhall, b_gab, b_bass, b_acid, b_zap, b_str, b_glass, b_choir, b_fx;

static double kicks[4096];
static int n_kicks;

static double rnd01(void) { return (rnd() + 1.0) * 0.5; }
static int pick(const int *a, int n) { return a[(int)(rnd01() * n) % n]; }
static float hum(void) { return 0.90f + 0.10f * rnd(); }

static void put_pan(Buffer *b, size_t i, float v, float pan)
{
    buf_put(b, i, v * pan_l(pan), v * pan_r(pan));
}

static void add_gabber(double beat, float vel)
{
    drum_gabber(&b_gab, beat, vel);
    if (n_kicks < 4096) kicks[n_kicks++] = beat;
}

/* ==================== SYNTHÈSE DES 3 BREAKS SOURCES (ZÉRO SAMPLE) ==================== */

/* Caisse claire funk/breakbeat à double mode de fût + timbre métallique + craquement */
static void hit_snare(Buffer *b, double beat, float vel, float f0, float wire_hz, float decay)
{
    size_t s0 = beat_frame(beat);
    size_t n = (size_t)(decay * SR);
    double p1 = 0.0, p2 = 0.0;
    SVF bp = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (1.0 + 0.65 * exp(-t * 95.0));
        float shell = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 24.0)) * 0.65f
                    + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 38.0)) * 0.35f;
        p1 += f / SR;
        p2 += (f * 1.68) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        float nz = rnd();
        float wires = svf(&bp, nz, wire_hz, 0.32f).bp * expf((float)(-t * 15.0)) * 0.95f
                    + svf(&hp, nz, 4200.0f, 0.25f).hp * expf((float)(-t * 22.0)) * 0.45f;
        float crack = nz * expf((float)(-t * 320.0)) * 0.85f;
        float v = tanhf((shell + wires + crack) * 1.55f) * vel * 0.85f;
        buf_put(b, s0 + i, v, v);
    }
}

/* Rimshot / clic boisé hyper-sec */
static void hit_rim(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.09 * SR);
    double p1 = 0.0, p2 = 0.0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float tone = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 58.0))
                   + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 95.0)) * 0.6f;
        p1 += 460.0 / SR;
        p2 += 1290.0 / SR;
        float snap = svf(&bp, rnd(), 2600.0f, 0.45f).bp * expf((float)(-t * 140.0));
        float v = tanhf((tone + snap) * 1.8f) * vel * 0.72f;
        buf_put(b, s0 + i, v, v);
    }
}

/* Shaker / tambourin funk serré */
static void hit_shaker(Buffer *b, double beat, float vel, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.08 * SR);
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = (1.0f - expf((float)(-t * 240.0))) * expf((float)(-t * 42.0));
        float nz = rnd();
        float v = (svf(&hp, nz, 6800.0f, 0.25f).hp * 0.6f + svf(&bp, nz, 9500.0f, 0.55f).bp * 0.5f)
                * env * vel * 0.32f;
        put_pan(b, s0 + i, v, pan);
    }
}

/* Clang métallique FM inharmonique (kit industriel) */
static void hit_clang(Buffer *b, double beat, float vel, float f0, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.32 * SR);
    double pc = 0.0, pm1 = 0.0, pm2 = 0.0;
    SVF hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double m = sin(2.0 * PI * pm1) * (4.5 * exp(-t * 14.0) + 0.6)
                 + sin(2.0 * PI * pm2) * (2.2 * exp(-t * 22.0));
        float c = (float)sin(2.0 * PI * pc + m);
        pc += f0 / SR;
        pm1 += f0 * 1.4142 / SR;
        pm2 += f0 * 2.7183 / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm1 >= 1.0) pm1 -= 1.0;
        if (pm2 >= 1.0) pm2 -= 1.0;
        float env = expf((float)(-t * 12.0));
        float v = tanhf(svf(&hp, c, 320.0f, 0.25f).hp * 1.8f) * env * vel * 0.60f;
        put_pan(b, s0 + i, v, pan);
    }
}

static void render_breaks(void)
{
    /* Break A : Amen-like crunch (2 mesures = 8 temps = 32 doubles-croches) */
    brk_a = buf_new(beat_frame(8.0) + SR);
    typedef struct { int step; char t; float v; } H;
    static const H pa[] = {
        { 0,'K',1.00f }, { 2,'K',0.85f }, { 4,'S',1.00f }, { 7,'G',0.42f },
        { 9,'G',0.35f }, {10,'K',0.92f }, {11,'K',0.75f }, {12,'S',1.00f },
        {15,'G',0.44f }, {16,'K',1.00f }, {18,'K',0.82f }, {20,'S',1.00f },
        {23,'G',0.40f }, {25,'G',0.32f }, {26,'K',0.90f }, {28,'S',1.00f },
        {30,'G',0.48f }, {31,'S',0.78f },
    };
    for (int i = 0; i < (int)(sizeof pa / sizeof pa[0]); i++) {
        double at = pa[i].step * 0.25;
        if (pa[i].t == 'K') drum_bkick(&brk_a, at, pa[i].v);
        else if (pa[i].t == 'S') hit_snare(&brk_a, at, pa[i].v, 206.0f, 2400.0f, 0.24f);
        else hit_snare(&brk_a, at, pa[i].v, 218.0f, 2900.0f, 0.13f);
    }
    for (int s = 0; s < 32; s++)
        drum_ride(&brk_a, s * 0.25, (s % 2 ? 0.34f : 0.58f) * hum(), (s % 4 == 0) ? -0.25f : 0.28f);
    {
        Buffer rm = buf_new(brk_a.len);
        fx_reverb(&brk_a, &rm, 0.28f, 0.55f, 0.65f);
        buf_mix(&brk_a, &rm, 0.20f);
        buf_free(&rm);
        fx_highpass(&brk_a, 38.0f);
        fx_drive(&brk_a, 2.7f, 0.78f);
    }

    /* Break B : Think / piccolo funk serré (2 mesures = 32 doubles-croches) */
    brk_b = buf_new(beat_frame(8.0) + SR);
    static const H pb[] = {
        { 0,'K',1.00f }, { 3,'R',0.65f }, { 4,'S',1.00f }, { 6,'G',0.38f },
        { 8,'K',0.85f }, { 9,'G',0.34f }, {10,'K',0.92f }, {12,'S',1.00f },
        {14,'R',0.72f }, {15,'G',0.42f }, {16,'K',1.00f }, {19,'K',0.78f },
        {20,'S',1.00f }, {22,'R',0.68f }, {24,'K',0.88f }, {26,'G',0.40f },
        {28,'S',1.00f }, {29,'G',0.45f }, {30,'R',0.75f }, {31,'S',0.82f },
    };
    for (int i = 0; i < (int)(sizeof pb / sizeof pb[0]); i++) {
        double at = pb[i].step * 0.25;
        if (pb[i].t == 'K') drum_bkick(&brk_b, at, pb[i].v * 0.92f);
        else if (pb[i].t == 'S') hit_snare(&brk_b, at, pb[i].v, 325.0f, 3400.0f, 0.17f);
        else if (pb[i].t == 'R') hit_rim(&brk_b, at, pb[i].v);
        else hit_snare(&brk_b, at, pb[i].v, 340.0f, 3900.0f, 0.10f);
    }
    for (int s = 0; s < 32; s++)
        hit_shaker(&brk_b, s * 0.25, (s % 2 ? 0.55f : 0.85f) * hum(), (s % 2) ? -0.35f : 0.35f);
    fx_highpass(&brk_b, 48.0f);
    fx_drive(&brk_b, 2.2f, 0.65f);

    /* Break C : Kit industriel & glitch FM (1 mesure = 16 doubles-croches) */
    brk_c = buf_new(beat_frame(4.0) + SR);
    for (int s = 0; s < 16; s++) {
        double at = s * 0.25;
        if (s == 0 || s == 6 || s == 11) drum_bkick(&brk_c, at, 1.0f);
        if (s == 4 || s == 12) hit_snare(&brk_c, at, 1.0f, 260.0f, 4500.0f, 0.15f);
        if (s == 2 || s == 7 || s == 10 || s == 14)
            hit_clang(&brk_c, at, 0.85f, 320.0f + 140.0f * (s % 5), (s % 2) ? -0.55f : 0.55f);
        if (s % 2 == 1) hit_rim(&brk_c, at, 0.65f);
    }
    fx_drive(&brk_c, 3.2f, 0.85f);
}

/* ==================== MICRO-SLICER TRACKER & EFFETS PAR TRANCHE ==================== */

/* fx_mode: 0=sec, 1=bandpass acide balayé, 2=ring-mod, 3=peigne accordé (midi), 4=bitcrush */
static void slice_fx(Buffer *dst, const Buffer *src, double at, double dur, int src_step,
                     double sp0, double sp1, int rev, float gain, float pan,
                     int fx_mode, double fx_param)
{
    size_t d0 = beat_frame(at);
    size_t d1 = beat_frame(at + dur);
    if (d1 <= d0) return;
    size_t n = d1 - d0;
    double s0 = beat_sec(src_step * 0.25) * SR;
    double avg_sp = 0.5 * (sp0 + sp1);
    double span = (double)n * avg_sp;
    float gl = pan_l(pan) * 1.41421356f * gain;
    float gr = pan_r(pan) * 1.41421356f * gain;
    const size_t fade = n > 140 ? 48 : n / 4;

    SVF fl = { 0 }, fr = { 0 };
    double rm_ph = 0.0;
    float cbuf_l[2048] = { 0 }, cbuf_r[2048] = { 0 };
    int cpos = 0;
    double cdelay = fx_mode == 3 ? SR / mtof(fx_param) : 100.0;
    if (cdelay < 4.0) cdelay = 4.0;
    if (cdelay > 2040.0) cdelay = 2040.0;
    int hold_n = fx_mode == 4 ? (int)fmax(fx_param, 2.0) : 1;
    float hl = 0.0f, hr = 0.0f;

    double pos = rev ? s0 + span : s0;
    for (size_t i = 0; i < n; i++) {
        double u = (double)i / (double)n;
        double sp = sp0 + (sp1 - sp0) * u;
        float l = 0.0f, r = 0.0f;
        if (pos >= 0.0 && pos < (double)(src->len - 1)) {
            size_t k = (size_t)pos;
            float f = (float)(pos - (double)k);
            l = src->l[k] + f * (src->l[k + 1] - src->l[k]);
            r = src->r[k] + f * (src->r[k + 1] - src->r[k]);
        }
        pos += rev ? -sp : sp;

        if (fx_mode == 1) {
            float cut = (float)(fx_param * pow(3.2, u));
            if (cut > 11000.0f) cut = 11000.0f;
            l = tanhf(svf(&fl, l, cut, 0.84f).bp * 2.4f);
            r = tanhf(svf(&fr, r, cut, 0.84f).bp * 2.4f);
        } else if (fx_mode == 2) {
            float m = (float)sin(2.0 * PI * rm_ph);
            rm_ph += fx_param / SR;
            if (rm_ph >= 1.0) rm_ph -= 1.0;
            l = l * (0.25f + 0.85f * m);
            r = r * (0.25f + 0.85f * m);
        } else if (fx_mode == 3) {
            double rp = cpos - cdelay;
            if (rp < 0.0) rp += 2048.0;
            int i0 = (int)rp, i1 = (i0 + 1) & 2047;
            float frac = (float)(rp - i0);
            float dl = cbuf_l[i0] + frac * (cbuf_l[i1] - cbuf_l[i0]);
            float dr = cbuf_r[i0] + frac * (cbuf_r[i1] - cbuf_r[i0]);
            l = l * 0.65f + dl * 0.86f;
            r = r * 0.65f + dr * 0.86f;
            cbuf_l[cpos] = tanhf(l);
            cbuf_r[cpos] = tanhf(r);
            cpos = (cpos + 1) & 2047;
        } else if (fx_mode == 4) {
            if ((int)(i % (size_t)hold_n) == 0) {
                hl = floorf(l * 12.0f + 0.5f) / 12.0f;
                hr = floorf(r * 12.0f + 0.5f) / 12.0f;
            }
            l = hl; r = hr;
        }

        size_t edge = i < n - 1 - i ? i : n - 1 - i;
        float g = (fade > 0 && edge < fade) ? (float)edge / (float)fade : 1.0f;
        buf_put(dst, d0 + i, l * g * gl, r * g * gr);
    }
}

/* Roulement drill'n'bass exponentiel (jusqu'au buzz audio 1/96–1/128) avec pan stéréo */
static void drill_roll(Buffer *dst, const Buffer *src, double at, double dur, int step,
                       double div0, double div1, double sp0, double sp1,
                       float pan_spread, float g0, float g1, int fx_mode, double fx_param)
{
    double t = at, end = at + dur;
    int idx = 0;
    while (t < end - 1e-6) {
        double x = (t - at) / fmax(dur, 1e-6);
        double div = div0 * pow(div1 / fmax(div0, 0.5), x);
        double len = 1.0 / div;
        if (t + len > end) len = end - t;
        double sp = sp0 * pow(sp1 / fmax(sp0, 0.1), x);
        float pan = (idx & 1 ? 1.0f : -1.0f) * pan_spread * (float)(0.4 + 0.6 * x);
        float g = g0 + (g1 - g0) * (float)x;
        slice_fx(dst, src, t, len, step, sp, sp, 0, g, pan, fx_mode, fx_param);
        t += len;
        idx++;
    }
}

/* Mélodie de caisses claires au résonateur en peigne (signature tracker Venetian Snares) */
static void comb_snare_run(Buffer *dst, double at, double step_dur, const int *midis, int count, float gain)
{
    for (int i = 0; i < count; i++) {
        const Buffer *src = (i % 3 == 0) ? &brk_b : &brk_a;
        int sl = (i % 2 == 0) ? 4 : 12;
        float pan = -0.65f + 1.30f * (float)i / (float)(count > 1 ? count - 1 : 1);
        slice_fx(dst, src, at + i * step_dur, step_dur, sl, 1.15, 1.35, 0, gain, pan, 3, (double)midis[i]);
    }
}

/* Gel granulaire d'une micro-tranche (ride/snare) en rafale */
static void grain_freeze(Buffer *dst, const Buffer *src, double at, double dur, int step,
                         double grain_beats, double sp0, double sp1, float gain)
{
    double t = at, end = at + dur;
    int k = 0;
    while (t < end - 1e-6) {
        double x = (t - at) / fmax(dur, 1e-6);
        double len = fmin(grain_beats, end - t);
        double sp = sp0 + (sp1 - sp0) * x;
        float pan = (float)sin(k * 1.35) * 0.75f;
        slice_fx(dst, src, t, len, step, sp, sp, (k % 5 == 0), gain * (0.75f + 0.25f * (float)x), pan, 0, 0.0);
        t += len;
        k++;
    }
}

/* ==================== SYNTHÉS BIZARRES & TECHNIQUES ==================== */

/* 1. 303 Acide avec portamento (slide), accents résonants et distorsion asymétrique */
typedef struct { double beat, dur; int midi; int slide; float accent; } AcidNote;

static void syn_acid_line(Buffer *b, double t0, const AcidNote *notes, int count,
                          float base_cut, float res, float drive, float vel, float pan)
{
    if (count <= 0) return;
    double end_b = 0.0;
    for (int i = 0; i < count; i++)
        if (notes[i].beat + notes[i].dur > end_b) end_b = notes[i].beat + notes[i].dur;
    size_t s0 = beat_frame(t0);
    size_t total = beat_frame(end_b + 0.4);
    double ph = 0.0, cur_m = notes[0].midi;
    SVF f1 = { 0 }, f2 = { 0 };
    int cur = -1;
    double env_a = 0.0, env_f = 0.0;
    const double a_slide = 1.0 - exp(-1.0 / (0.032 * SR));
    const double a_atk = 1.0 - exp(-1.0 / (0.002 * SR));
    const double a_rel = 1.0 - exp(-1.0 / (0.024 * SR));

    for (size_t i = 0; i < total; i++) {
        double bt = (double)i / (beat_sec(1.0) * SR);
        while (cur + 1 < count && bt >= notes[cur + 1].beat) {
            cur++;
            if (!notes[cur].slide) {
                cur_m = notes[cur].midi;
                env_f = 0.65 + 0.60 * notes[cur].accent;
            } else {
                env_f = fmax(env_f, 0.55 + 0.45 * notes[cur].accent);
            }
        }
        int on = cur >= 0 && bt < notes[cur].beat + notes[cur].dur;
        double target_m = cur >= 0 ? notes[cur].midi : cur_m;
        cur_m += (target_m - cur_m) * a_slide;
        double tgt_a = on ? (0.72 + 0.38 * notes[cur].accent) : 0.0;
        env_a += (tgt_a - env_a) * (tgt_a > env_a ? a_atk : a_rel);
        env_f *= exp(-1.0 / ((0.065 + 0.075 * (cur >= 0 ? notes[cur].accent : 0.0)) * SR));
        if (env_a < 1e-5) continue;

        double f = mtof(cur_m);
        float osc = osc_saw(&ph, f) * 0.72f + (ph < 0.5 ? 0.28f : -0.28f);
        float cut = (float)(base_cut + (3400.0 + 2600.0 * (cur >= 0 ? notes[cur].accent : 0.0)) * env_f);
        if (cut > 11000.0f) cut = 11000.0f;
        float lp = svf(&f1, osc, cut, res).lp;
        lp = svf(&f2, lp, cut * 1.15f, res * 0.55f).lp;
        float dist = tanhf(lp * drive + 0.22f) - tanhf(0.22f);
        put_pan(b, s0 + i, dist * (float)env_a * vel * 0.46f, pan);
    }
}

/* 2. Basse neuro-FM à formants parlants (morphing de voyelles A/E/I/O/U + sub propre) */
static const float VOWEL_F1[5] = { 730.0f, 520.0f, 290.0f, 540.0f, 340.0f };
static const float VOWEL_F2[5] = { 1120.0f, 1880.0f, 2320.0f, 880.0f, 920.0f };

static void syn_vowel_bass(Buffer *b, double beat, double dur, double m0, double m1,
                           int v0, int v1, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.05;
    size_t n = (size_t)((hold + rel) * SR);
    double p_sub = 0.0, p_c = 0.0, p_m1 = 0.0, p_m2 = 0.0;
    SVF f1 = { 0 }, f2 = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double u = fmin(t / fmax(hold, 0.02), 1.0);
        double f = mtof(m0 + (m1 - m0) * (u * u));
        float env = adsr(t, hold, 0.004, 0.08, 0.85, rel);
        double fm_idx = 2.6 + 2.8 * sin(PI * u);
        float growl = (float)sin(2.0 * PI * p_c + fm_idx * sin(2.0 * PI * p_m1)
                               + 1.4 * sin(2.0 * PI * p_m2));
        growl = tanhf(growl * 2.4f);
        float c1 = VOWEL_F1[v0 % 5] + (VOWEL_F1[v1 % 5] - VOWEL_F1[v0 % 5]) * (float)u;
        float c2 = VOWEL_F2[v0 % 5] + (VOWEL_F2[v1 % 5] - VOWEL_F2[v0 % 5]) * (float)u;
        float talk = svf(&f1, growl, c1, 0.78f).bp * 1.15f
                   + svf(&f2, growl, c2, 0.82f).bp * 0.95f;
        talk = tanhf(svf(&hp, talk, 140.0f, 0.25f).hp * 1.8f);
        float sub = osc_sine(&p_sub, f) * 0.72f;
        p_c += f / SR;
        p_m1 += f * 2.0 / SR;
        p_m2 += f * 3.01 / SR;
        if (p_c >= 1.0) p_c -= 1.0;
        if (p_m1 >= 1.0) p_m1 -= 1.0;
        if (p_m2 >= 1.0) p_m2 -= 1.0;
        float l = (sub * 0.707f + talk * pan_l(pan) * 0.65f) * env * vel * 0.85f;
        float r = (sub * 0.707f + talk * pan_r(pan) * 0.65f) * env * vel * 0.85f;
        buf_put(b, s0 + i, l, r);
    }
}

/* 3. Zaps / bloops modulaires bizarres (FM inharmonique + pitch drop rapide) */
static void syn_zap(Buffer *b, double beat, double dur, double f0, double f1,
                    double fm_ratio, double fm_idx, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double sec = beat_sec(dur);
    size_t n = (size_t)(sec * SR);
    double pc = 0.0, pm = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double u = t / fmax(sec, 0.005);
        double f = f0 * pow(f1 / fmax(f0, 20.0), pow(u, 0.55));
        double idx = fm_idx * exp(-u * 3.5);
        float v = (float)sin(2.0 * PI * pc + idx * sin(2.0 * PI * pm));
        pc += f / SR;
        pm += f * fm_ratio / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float env = (1.0f - expf((float)(-t * 900.0))) * expf((float)(-u * 4.5));
        put_pan(b, s0 + i, tanhf(v * 1.4f) * env * vel * 0.45f, pan);
    }
}

/* 4. Célesta / boîte à musique hantée, légèrement désaccordée */
static void syn_glass(Buffer *b, double beat, double dur, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double sec = beat_sec(dur) + 0.65;
    size_t n = (size_t)(sec * SR);
    double f = mtof(midi) * pow(2.0, (0.04 * rnd()) / 12.0); /* micro-désaccord inquiétant */
    double p1 = 0.0, p2 = 0.0, pm = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double idx = 1.6 * exp(-t * 14.0) + 0.12;
        float c1 = (float)sin(2.0 * PI * p1 + idx * sin(2.0 * PI * pm));
        float c2 = (float)sin(2.0 * PI * p2);
        p1 += f / SR;
        p2 += f * 1.0032 / SR;
        pm += f * 3.005 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float env = (1.0f - expf((float)(-t * 450.0))) * expf((float)(-t * 2.8));
        if (i > n - 800) env *= (float)(n - i) / 800.0f;
        put_pan(b, s0 + i, (c1 * 0.72f + c2 * 0.28f) * env * vel * 0.34f, pan);
    }
}

/* 5. Chœur synthétique de formants (surréaliste & planant) */
static void syn_formant_choir(Buffer *b, double beat, double dur, int midi, int vowel, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.9;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), p1 = rnd01(), p2 = rnd01(), p3 = rnd01();
    SVF s1 = { 0 }, s2 = { 0 }, s3 = { 0 };
    float c1 = VOWEL_F1[vowel % 5], c2 = VOWEL_F2[vowel % 5], c3 = 2750.0f;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double vib = 1.0 + 0.004 * sin(2.0 * PI * 5.2 * t);
        float src = (osc_saw(&p1, f * 0.996 * vib) + osc_saw(&p2, f * vib)
                   + osc_saw(&p3, f * 1.0045 * vib)) * 0.33f;
        float out = svf(&s1, src, c1, 0.80f).bp * 1.1f
                  + svf(&s2, src, c2, 0.84f).bp * 0.85f
                  + svf(&s3, src, c3, 0.78f).bp * 0.35f;
        float env = adsr(t, hold, 0.22, 0.4, 0.78, rel);
        put_pan(b, s0 + i, out * env * vel * 0.38f, pan);
    }
}

/* ==================== GÉNÉRATEUR DE BREAKS HYPER-TECHNIQUES ==================== */

static const int A_SN[] = { 4, 12, 20, 28, 31 };
static const int A_KK[] = { 0, 2, 10, 11, 16, 18, 26 };
static const int A_GH[] = { 7, 9, 15, 23, 25, 30 };

/* Découpe ultra-technique d'une mesure de longueur quelconque (beats = 7, 5.5, 6.5, 5...)
 * en entrelacant Break A, Break B et Break C avec micro-effets par tranche. */
static void snares_bar(Buffer *dst, double t0, double beats, float chaos, int use_metal, int end_style)
{
    int steps = (int)llround(beats * 4.0);
    int base = rnd01() < 0.5 ? 0 : 16;
    int s = 0;
    while (s < steps) {
        double t = t0 + s * 0.25;
        int rem = steps - s;

        /* Fills techniques de fin de mesure */
        if (end_style > 0 && rem <= 4) {
            if (end_style == 1) {
                /* Drill'n'bass exponentiel montant en stéréo */
                drill_roll(dst, rnd01() < 0.5 ? &brk_a : &brk_b, t, rem * 0.25,
                           pick(A_SN, 5), 6.0, 44.0, 1.0, 2.35, 0.85f, 0.65f, 1.05f, 0, 0.0);
            } else if (end_style == 2) {
                /* Mélodie de caisse claire au résonateur en peigne (do mineur hongrois !) */
                int cnt = rem * 2;
                int seq[12];
                for (int k = 0; k < cnt; k++)
                    seq[k] = 60 + HUNG[(k * 2 + (int)(t0)) % 7] + (k >= cnt / 2 ? 12 : 0);
                comb_snare_run(dst, t, 0.125, seq, cnt, 0.92f);
            } else if (end_style == 3) {
                /* Gel granulaire pitch-dive */
                grain_freeze(dst, &brk_a, t, rem * 0.25, 4, 0.0625, 1.8, 0.55, 0.95f);
            } else {
                /* Coupure sèche d'un demi-temps puis double fouet aigu ! */
                if (rem >= 3)
                    drill_roll(dst, &brk_b, t + 0.5, (rem - 2) * 0.25, 4, 12.0, 52.0, 1.4, 2.8, 0.9f, 0.8f, 1.1f, 1, 900.0);
            }
            break;
        }

        /* Coupure guillotine surprise au milieu d'une mesure (0.25 ou 0.5 beat de vide!) */
        if (s > 4 && rem > 6 && rnd01() < chaos * 0.045) {
            s += (rnd01() < 0.6) ? 1 : 2;
            continue;
        }

        const Buffer *src = &brk_a;
        int src_step = (base + s) % 32;
        if (use_metal && rnd01() < 0.18 + 0.16 * chaos) {
            src = &brk_c;
            src_step = s % 16;
        } else if (rnd01() < 0.36) {
            src = &brk_b;
        }

        if (s == 0) {
            slice_fx(dst, &brk_a, t, 0.25, base, 1.0, 1.0, 0, 1.05f, 0.0f, 0, 0.0);
            s++;
            continue;
        }

        double r = rnd01();
        if (rem >= 4 && r < chaos * 0.16) {
            /* Micro-drill d'un temps (accélération 32e -> 64e/96e avec glissando ou filtre) */
            int fxm = rnd01() < 0.35 ? 1 : (rnd01() < 0.4 ? 2 : 0);
            double fxp = fxm == 1 ? 650.0 + 700.0 * rnd01() : 320.0 + 900.0 * rnd01();
            double sp1 = rnd01() < 0.55 ? (1.45 + 1.1 * rnd01()) : (0.55 + 0.3 * rnd01());
            drill_roll(dst, src, t, 1.0, pick(A_SN, 5), 8.0, 28.0 + 36.0 * chaos, 1.0, sp1,
                       0.80f, 0.72f, 1.02f, fxm, fxp);
            s += 4;
        } else if (rem >= 2 && r < chaos * 0.28) {
            /* Deux doubles-croches en sens inverse avec glide ou ring-mod */
            int fxm = rnd01() < 0.35 ? 2 : 0;
            slice_fx(dst, src, t, 0.5, src_step, 1.0, rnd01() < 0.5 ? 1.35 : 0.72, 1,
                     0.92f, (float)(rnd() * 0.55), fxm, 440.0 + 600.0 * rnd01());
            s += 2;
        } else if (r < chaos * 0.44) {
            /* Sub-division 1/32 (ou triolet 1/48) paniquée en stéréo */
            int sub = rnd01() < 0.45 ? 3 : 2;
            int sl = rnd01() < 0.55 ? pick(A_SN, 5) : pick(A_KK, 7);
            double sp = rnd01() < 0.4 ? 1.5 : (rnd01() < 0.3 ? 0.75 : 1.0);
            for (int k = 0; k < sub; k++)
                slice_fx(dst, src, t + k * (0.25 / sub), 0.25 / sub, sl, sp, sp * 1.08, 0,
                         0.95f - 0.1f * k, (k & 1 ? 0.55f : -0.55f), 0, 0.0);
            s++;
        } else if (r < chaos * 0.58) {
            /* Tranche filtrée acide ou peigne métallique ou bitcrushée */
            int fxm = rnd01() < 0.40 ? 1 : (rnd01() < 0.55 ? 3 : 4);
            double fxp = fxm == 1 ? (500.0 + 1200.0 * rnd01())
                       : (fxm == 3 ? (double)(60 + HUNG[(int)(rnd01() * 7) % 7] + 12) : 6.0 + 8.0 * rnd01());
            int sl = rnd01() < 0.6 ? pick(A_SN, 5) : pick(A_GH, 6);
            slice_fx(dst, src, t, 0.25, sl, 1.0, 1.0, 0, 0.95f, (float)(rnd() * 0.65), fxm, fxp);
            s++;
        } else if (r < chaos * 0.74) {
            /* Tranche réarrangée depuis un autre point du break, parfois pitch-shiftée */
            int sl = rnd01() < 0.45 ? pick(A_SN, 5) : (rnd01() < 0.5 ? pick(A_GH, 6) : pick(A_KK, 7));
            double sp = rnd01() < 0.22 ? 2.0 : (rnd01() < 0.18 ? 0.5 : 1.0);
            slice_fx(dst, src, t, 0.25, sl, sp, sp, 0, 0.96f, (float)(rnd() * 0.35), 0, 0.0);
            s++;
        } else {
            slice_fx(dst, src, t, 0.25, src_step, 1.0, 1.0, 0, 0.98f, (float)(rnd() * 0.18), 0, 0.0);
            s++;
        }
    }
}

/* ==================== MOTIFS MÉLODIQUES (DO MINEUR HONGROIS) ==================== */

/* Thème hanté de 4 mesures en 7/4 (28 temps) — cordes & célesta */
typedef struct { double beat, dur; int midi; } MNote;
static const MNote theme_74[] = {
    /* Bar 0 (0..7): Cm */
    {  0.0, 2.0, 72 }, {  2.0, 1.5, 75 }, {  3.5, 0.5, 78 }, {  4.0, 2.0, 79 }, {  6.0, 1.0, 78 },
    /* Bar 1 (7..14): Fm/C */
    {  7.0, 2.0, 80 }, {  9.0, 1.5, 79 }, { 10.5, 0.5, 78 }, { 11.0, 2.0, 75 }, { 13.0, 1.0, 74 },
    /* Bar 2 (14..21): Ab7 / F#° */
    { 14.0, 2.0, 75 }, { 16.0, 1.5, 78 }, { 17.5, 0.5, 79 }, { 18.0, 1.5, 83 }, { 19.5, 1.5, 80 },
    /* Bar 3 (21..28): G7b9 -> tension */
    { 21.0, 2.0, 79 }, { 23.0, 1.5, 78 }, { 24.5, 0.5, 75 }, { 25.0, 1.5, 74 }, { 26.5, 1.5, 71 },
};
#define N_THEME74 (int)(sizeof theme_74 / sizeof theme_74[0])

static void play_chamber_74(double t0, int transpose, float str_vel, float glass_vel)
{
    static const int prog[4] = { 0, 1, 2, 3 };
    for (int bar = 0; bar < 4; bar++) {
        double t = t0 + bar * 7.0;
        if (str_vel > 0.0f) {
            for (int k = 0; k < 4; k++)
                syn_strings(&b_str, t, 6.8, chords[prog[bar]][k] + transpose, str_vel * 0.48f, -0.65f + 0.43f * k);
        }
    }
    for (int i = 0; i < N_THEME74; i++) {
        if (str_vel > 0.0f)
            syn_strings(&b_str, t0 + theme_74[i].beat, theme_74[i].dur * 0.96,
                        theme_74[i].midi + transpose, str_vel * 0.72f * hum(), -0.15f);
        if (glass_vel > 0.0f) {
            syn_glass(&b_glass, t0 + theme_74[i].beat, theme_74[i].dur,
                      theme_74[i].midi + 12, glass_vel * hum(), (i & 1) ? -0.35f : 0.35f);
        }
    }
}

/* Riff acide 303 anguleux en 7/4 (1 mesure = 7 temps) */
static void acid_74(double t0, int root_off, float cut, float vel, int dense)
{
    static const AcidNote r1[] = {
        { 0.00, 0.35, 36, 0, 1.0f }, { 0.50, 0.25, 48, 1, 0.4f }, { 1.00, 0.40, 39, 0, 0.8f },
        { 1.75, 0.30, 42, 1, 0.9f }, { 2.00, 0.45, 43, 0, 1.0f }, { 2.75, 0.25, 51, 0, 0.5f },
        { 3.50, 0.35, 44, 0, 0.9f }, { 4.00, 0.45, 47, 1, 1.0f }, { 4.75, 0.30, 48, 1, 0.6f },
        { 5.25, 0.25, 42, 0, 0.8f }, { 5.75, 0.35, 39, 0, 0.5f }, { 6.25, 0.55, 35, 1, 1.0f },
    };
    AcidNote buf[16];
    int n = (int)(sizeof r1 / sizeof r1[0]);
    for (int i = 0; i < n; i++) {
        buf[i] = r1[i];
        buf[i].midi += root_off;
        if (dense && (i % 3 == 1)) buf[i].midi += 12;
    }
    syn_acid_line(&b_acid, t0, buf, n, cut, 0.86f, 2.6f, vel, (root_off & 1) ? -0.25f : 0.25f);
}

/* Zaps modulaires bizarres dispersés dans les interstices */
static void sprinkle_zaps(double t0, double beats, int count, float vel)
{
    static const double ratios[4] = { 1.4142, 2.7183, 3.631, 0.7071 };
    for (int i = 0; i < count; i++) {
        double at = t0 + floor(rnd01() * beats * 4.0) * 0.25;
        double f0 = 320.0 + 3400.0 * rnd01();
        double f1 = rnd01() < 0.55 ? f0 * (0.14 + 0.25 * rnd01()) : f0 * (1.8 + 1.6 * rnd01());
        syn_zap(&b_zap, at, 0.14 + 0.32 * rnd01(), f0, f1,
                ratios[(int)(rnd01() * 4) % 4], 3.0 + 7.0 * rnd01(), vel * hum(), (float)(rnd() * 0.85));
    }
}

/* ==================== SECTIONS DU MORCEAU ==================== */

/* 1. Intro : Boîte à musique détraquée en 7/4 (4 mesures = 28 temps) */
static double sec_intro(double t0)
{
    play_chamber_74(t0, 0, 0.65f, 0.72f);
    /* micro-chuchotements de break inversé/filtré & zaps modulaires discrets */
    for (int bar = 0; bar < 3; bar++) {
        double t = t0 + bar * 7.0;
        slice_fx(&b_brkhall, &brk_a, t + 4.5, 1.5, 12, 0.65, 0.45, 1, 0.42f, -0.45f, 1, 500.0);
        sprinkle_zaps(t, 7.0, 3, 0.35f);
    }
    /* Mesure 4 : montée drill'n'bass vertigineuse + coupure guillotine d'un demi-temps ! */
    double t3 = t0 + 21.0;
    fx_riser(&b_fx, t3, 6.5, 0.78f);
    drill_roll(&b_brk, &brk_a, t3 + 2.5, 4.0, 4, 4.0, 72.0, 0.85, 2.9, 0.90f, 0.30f, 1.12f, 1, 450.0);
    /* 0.5 temps de silence absolu (27.5..28.0) avant le drop ! */
    return 28.0;
}

/* 2. Drop I : 7/4 « Your Face » Madness (16 mesures = 112 temps) */
static double sec_drop1_74(double t0)
{
    static const int prog[4] = { 0, 1, 2, 3 };
    fx_crash(&b_fx, t0, 0.95f);
    for (int bar = 0; bar < 16; bar++) {
        double t = t0 + bar * 7.0;
        int c = prog[bar % 4];
        int end_st = (bar % 4 == 3) ? (1 + (bar / 4) % 3) : (bar % 2 == 1 ? 4 : 0);
        float chaos = 0.42f + 0.36f * (float)bar / 15.0f;

        snares_bar(&b_brk, t, 7.0, chaos, bar >= 4, end_st);

        /* Accents de 7/4 mouvants : 2+2+3 (mesures paires) vs 3+2+2 (mesures impaires) */
        if (bar % 2 == 0) {
            add_gabber(t, 0.95f);
            add_gabber(t + 2.0, 0.80f);
            add_gabber(t + 4.0, 0.88f);
            syn_vowel_bass(&b_bass, t, 1.85, roots[c], roots[c], 0, 2, 0.92f, -0.25f);
            syn_vowel_bass(&b_bass, t + 2.0, 1.85, roots[c] + 3, roots[c], 3, 1, 0.88f, 0.25f);
            syn_vowel_bass(&b_bass, t + 4.0, 2.75, roots[c] + 6, roots[c] + 12, 1, 4, 0.95f, 0.0f);
        } else {
            add_gabber(t, 0.95f);
            add_gabber(t + 3.0, 0.84f);
            add_gabber(t + 5.0, 0.86f);
            syn_vowel_bass(&b_bass, t, 2.80, roots[c], roots[c] - 1, 2, 0, 0.92f, 0.25f);
            syn_vowel_bass(&b_bass, t + 3.0, 1.80, roots[c] + 7, roots[c] + 6, 4, 2, 0.88f, -0.25f);
            syn_vowel_bass(&b_bass, t + 5.0, 1.75, roots[c] + 11, roots[c] + 12, 0, 1, 0.90f, 0.0f);
        }

        if (bar >= 4) acid_74(t, (c == 1 ? 5 : (c == 3 ? -5 : 0)), 220.0f + 25.0f * bar, 0.72f, bar >= 12);
        sprinkle_zaps(t, 7.0, 4 + (bar % 3), 0.52f);
    }
    /* Cordes hantées par-dessus le carnage sur la seconde moitié ! */
    play_chamber_74(t0 + 56.0, 0, 0.74f, 0.45f);
    play_chamber_74(t0 + 84.0, 12, 0.58f, 0.55f);
    /* Micro-bitcrush violent sur 2 temps */
    fx_crush(&b_brk, beat_frame(t0 + 52.0), beat_frame(t0 + 54.0), 4, 10);
    return 112.0;
}

/* 3. 11/8 Acid Glitch Jungle (5.5 temps × 16 mesures = 88 temps) */
static double sec_eleven_eight(double t0)
{
    double t = t0;
    for (int bar = 0; bar < 16; bar++) {
        int c = bar % 4;
        int end_st = (bar % 4 == 3) ? (2 - (bar / 4) % 2) : 0;
        snares_bar(&b_brk, t, 5.5, 0.52f + 0.28f * (float)bar / 15.0f, bar >= 8, end_st);

        /* 11/8 = 3+3+3+2 croches -> 0.0, 1.5, 3.0, 4.5 */
        syn_808(&b_bass, t + 0.0, 1.35, roots[c], 0.95f, 3.5f);
        syn_808(&b_bass, t + 1.5, 1.35, roots[c] + 6, 0.85f, 3.0f);
        syn_vowel_bass(&b_bass, t + 3.0, 1.35, roots[c] + 7, roots[c] + 12, bar % 5, (bar + 2) % 5, 0.86f, (bar & 1) ? 0.35f : -0.35f);
        syn_808(&b_bass, t + 4.5, 0.90, roots[c] + 11, 0.90f, 4.0f);
        if (bar % 2 == 0) add_gabber(t, 0.82f);

        /* Riff 303 tordu en 11/8 */
        AcidNote a11[8] = {
            { 0.00, 0.35, 36 + HUNG[bar % 7], 0, 1.0f },
            { 0.75, 0.25, 48 + HUNG[(bar + 2) % 7], 1, 0.6f },
            { 1.50, 0.40, 36 + HUNG[(bar + 3) % 7], 0, 1.0f },
            { 2.25, 0.30, 48 + HUNG[(bar + 5) % 7], 1, 0.7f },
            { 3.00, 0.40, 36 + HUNG[(bar + 4) % 7], 0, 0.9f },
            { 3.75, 0.25, 60 + HUNG[(bar + 6) % 7], 0, 0.8f },
            { 4.50, 0.35, 48 + HUNG[(bar + 1) % 7], 1, 1.0f },
            { 5.00, 0.35, 36 + HUNG[(bar + 6) % 7], 1, 0.9f },
        };
        syn_acid_line(&b_acid, t, a11, 8, 280.0f + 35.0f * bar, 0.88f, 2.8f, 0.76f, (bar & 1) ? -0.35f : 0.35f);

        /* Stabs de chœur de formants sur les appuis 3+3+3+2 */
        if (bar >= 8) {
            for (int k = 0; k < 3; k++)
                syn_formant_choir(&b_choir, t + 3.0, 0.6, chords[c][k] + 12, bar % 5, 0.62f, -0.5f + 0.5f * k);
        }
        sprinkle_zaps(t, 5.5, 5, 0.56f);
        t += 5.5;
    }
    return t - t0;
}

/* 4. Hallucination : Breakdown mi-temps en 7/4 (8 mesures = 56 temps) */
static double sec_breakdown(double t0)
{
    play_chamber_74(t0, 0, 0.85f, 0.75f);
    play_chamber_74(t0 + 28.0, 0, 0.90f, 0.80f);
    play_chamber_74(t0 + 28.0, 12, 0.45f, 0.0f);

    static const int prog[4] = { 0, 1, 2, 3 };
    for (int bar = 0; bar < 8; bar++) {
        double t = t0 + bar * 7.0;
        int c = prog[bar % 4];
        /* Chœur de formants fantomatique */
        for (int k = 0; k < 4; k++)
            syn_formant_choir(&b_choir, t, 6.2, chords[c][k] + 12, (bar + k) % 5, 0.58f, -0.7f + 0.46f * k);
        /* Break ralenti à demi-vitesse (0.5x = une octave plus bas) dans la grande salle ! */
        if (bar < 7) {
            slice_fx(&b_brkhall, &brk_a, t, 4.0, (bar % 2) * 16, 0.5, 0.5, 0, 0.78f, 0.0f, 0, 0.0);
            slice_fx(&b_brkhall, &brk_b, t + 4.0, 3.0, 4, 0.5, 0.42, bar % 2, 0.68f, (bar & 1) ? -0.35f : 0.35f, 0, 0.0);
            syn_808(&b_bass, t, 6.4, roots[c], 0.65f, 1.6f);
        }
        if (bar >= 4 && bar < 7) {
            /* Givre granulaire de cymbale + clics modulaires qui annoncent la tempête */
            grain_freeze(&b_brk, &brk_b, t + 5.5, 1.5, 14, 0.0625, 0.9, 2.2, 0.42f);
            sprinkle_zaps(t, 7.0, 4, 0.45f);
        }
    }
    /* Mesure 8 (t0 + 49..56) : escalade polyrythmique folle + peigne + riser */
    double tb = t0 + 49.0;
    fx_riser(&b_fx, t0 + 38.0, 17.5, 0.92f);
    {
        int seq[16];
        for (int k = 0; k < 16; k++) seq[k] = 55 + HUNG[k % 7] + (k / 7) * 12;
        comb_snare_run(&b_brk, tb + 1.0, 0.1875, seq, 16, 0.90f);
    }
    drill_roll(&b_brk, &brk_a, tb + 4.0, 2.75, 4, 6.0, 96.0, 1.0, 3.1, 0.95f, 0.45f, 1.15f, 0, 0.0);
    return 56.0;
}

/* 5. Drop II : 13/8 (×8) → 5/4 (×12) Hyper-Technical Drill'n'Bass (112 temps) */
static double sec_drop2_odd(double t0)
{
    double t = t0;
    fx_crash(&b_fx, t0, 1.0f);

    /* Partie A : 13/8 (6.5 temps = 3+3+3+4 croches) × 8 mesures = 52 temps */
    for (int bar = 0; bar < 8; bar++) {
        int c = bar % 6;
        snares_bar(&b_brk, t, 6.5, 0.72f + 0.18f * (float)bar / 7.0f, 1, (bar % 2 == 1) ? (1 + bar % 3) : 0);
        add_gabber(t, 1.0f);
        add_gabber(t + 1.5, 0.82f);
        add_gabber(t + 3.0, 0.88f);
        add_gabber(t + 4.5, 0.92f);
        syn_vowel_bass(&b_bass, t, 1.4, roots[c], roots[c] + 3, 0, 2, 0.95f, -0.3f);
        syn_vowel_bass(&b_bass, t + 1.5, 1.4, roots[c] + 6, roots[c], 2, 4, 0.92f, 0.3f);
        syn_vowel_bass(&b_bass, t + 3.0, 1.4, roots[c] + 7, roots[c] + 12, 1, 0, 0.95f, 0.0f);
        syn_vowel_bass(&b_bass, t + 4.5, 1.8, roots[c] + 11, roots[c] + 6, 4, 2, 0.96f, 0.0f);

        AcidNote a13[9] = {
            { 0.00, 0.30, 48 + HUNG[(bar * 2) % 7], 0, 1.0f },
            { 0.50, 0.25, 60 + HUNG[(bar * 2 + 1) % 7], 1, 0.7f },
            { 1.50, 0.35, 48 + HUNG[(bar * 2 + 3) % 7], 0, 1.0f },
            { 2.25, 0.25, 55 + HUNG[(bar + 4) % 7], 1, 0.8f },
            { 3.00, 0.35, 48 + HUNG[(bar + 5) % 7], 0, 1.0f },
            { 3.75, 0.25, 60 + HUNG[(bar + 6) % 7], 1, 0.9f },
            { 4.50, 0.35, 48 + HUNG[(bar + 2) % 7], 0, 1.0f },
            { 5.25, 0.25, 60 + HUNG[(bar + 3) % 7], 1, 0.8f },
            { 5.75, 0.50, 47 + HUNG[bar % 7], 1, 1.0f },
        };
        syn_acid_line(&b_acid, t, a13, 9, 420.0f + 45.0f * bar, 0.89f, 3.0f, 0.82f, (bar & 1) ? 0.3f : -0.3f);
        sprinkle_zaps(t, 6.5, 6, 0.62f);
        if (bar == 5) fx_crush(&b_brk, beat_frame(t + 3.0), beat_frame(t + 6.5), 3, 12);
        t += 6.5;
    }

    /* Partie B : 5/4 (5 temps = 3+2) × 12 mesures = 60 temps — funk tordu & solo acide */
    for (int bar = 0; bar < 12; bar++) {
        int c = bar % 6;
        int end_st = (bar % 3 == 2) ? (1 + bar % 3) : 0;
        snares_bar(&b_brk, t, 5.0, 0.76f + 0.16f * (float)bar / 11.0f, 1, end_st);
        add_gabber(t, 1.0f);
        add_gabber(t + 3.0, 0.92f);
        if (bar >= 6) add_gabber(t + 1.5, 0.78f);

        syn_vowel_bass(&b_bass, t, 2.8, roots[c], roots[c] + 6, bar % 5, (bar + 3) % 5, 0.96f, -0.2f);
        syn_vowel_bass(&b_bass, t + 3.0, 1.85, roots[c] + 12, roots[c] + 7, 2, 0, 0.94f, 0.25f);

        AcidNote a5[8] = {
            { 0.00, 0.30, 48 + HUNG[bar % 7], 0, 1.0f },
            { 0.50, 0.25, 60 + HUNG[(bar + 3) % 7], 1, 0.8f },
            { 1.25, 0.25, 60 + HUNG[(bar + 4) % 7], 1, 0.9f },
            { 1.75, 0.35, 48 + HUNG[(bar + 6) % 7], 0, 1.0f },
            { 2.50, 0.25, 72 + HUNG[(bar + 1) % 7], 1, 0.7f },
            { 3.00, 0.40, 48 + HUNG[(bar + 2) % 7], 0, 1.0f },
            { 3.75, 0.25, 60 + HUNG[(bar + 5) % 7], 1, 0.9f },
            { 4.25, 0.55, 48 + HUNG[(bar + 6) % 7], 1, 1.0f },
        };
        syn_acid_line(&b_acid, t, a5, 8, 520.0f + 40.0f * bar, 0.90f, 3.1f, 0.84f, (bar & 1) ? -0.35f : 0.35f);
        if (bar % 4 == 3) {
            int seq[8] = { 72, 75, 78, 79, 80, 83, 84, 79 };
            comb_snare_run(&b_brk, t + 3.0, 0.25, seq, 8, 0.95f);
        }
        sprinkle_zaps(t, 5.0, 5, 0.60f);
        t += 5.0;
    }
    return t - t0;
}

/* 6. Climax 7/4 : Catharsis totale (24 mesures = 168 temps) */
static double sec_climax_74(double t0)
{
    static const int prog[4] = { 0, 1, 2, 3 };
    fx_crash(&b_fx, t0, 1.0f);

    for (int bar = 0; bar < 24; bar++) {
        double t = t0 + bar * 7.0;
        int c = prog[bar % 4];

        /* Faux-arrêt brutal d'1.5 temps à la fin de la mesure 15 avant les 8 mesures finales ! */
        if (bar == 15) {
            snares_bar(&b_brk, t, 5.5, 0.90f, 1, 1);
            add_gabber(t, 1.0f);
            add_gabber(t + 2.0, 0.9f);
            add_gabber(t + 4.0, 0.95f);
            syn_vowel_bass(&b_bass, t, 5.2, roots[c] + 12, roots[c], 2, 0, 0.98f, 0.0f);
            /* 1.5 temps de silence net + 1 petit zap absurde avant l'apocalypse ! */
            syn_zap(&b_zap, t + 6.0, 0.25, 2200.0, 260.0, 2.718, 8.0, 0.85f, 0.0f);
            continue;
        }
        if (bar == 16) fx_crash(&b_fx, t, 1.0f);

        int end_st = (bar % 2 == 1) ? (1 + (bar / 2) % 3) : 0;
        float chaos = bar >= 16 ? 0.94f : (0.78f + 0.14f * (float)bar / 15.0f);
        snares_bar(&b_brk, t, 7.0, chaos, 1, end_st);

        /* Gabber impitoyable sur les temps forts du 7/4 (et sur chaque temps dans les 8 dernières !) */
        if (bar >= 16) {
            for (int k = 0; k < 7; k++) add_gabber(t + k, k == 0 ? 1.0f : 0.88f);
        } else {
            add_gabber(t, 1.0f);
            add_gabber(t + 2.0, 0.90f);
            add_gabber(t + 4.0, 0.94f);
            if (bar % 2 == 1) add_gabber(t + 5.5, 0.80f);
        }

        syn_vowel_bass(&b_bass, t, 3.6, roots[c], roots[c] + 3, bar % 5, (bar + 2) % 5, 0.98f, -0.2f);
        syn_vowel_bass(&b_bass, t + 4.0, 2.8, roots[c] + 6, roots[c] + 12, 1, 4, 0.98f, 0.2f);
        acid_74(t, (c == 1 ? 5 : (c == 3 ? -5 : 0)), 480.0f + 22.0f * bar, 0.82f, 1);
        sprinkle_zaps(t, 7.0, 6, 0.58f);
    }

    /* Cordes grandioses + célesta + chœur par-dessus tout le climax ! */
    for (int k = 0; k < 6; k++) {
        if (k == 3) continue; /* laisse respirer le faux-arrêt */
        play_chamber_74(t0 + k * 28.0, 0, 0.88f, 0.52f);
        play_chamber_74(t0 + k * 28.0, 12, 0.62f, 0.0f);
    }
    fx_crush(&b_brk, beat_frame(t0 + 11 * 7.0 + 3.0), beat_frame(t0 + 12 * 7.0), 3, 14);
    fx_crush(&b_brk, beat_frame(t0 + 21 * 7.0 + 4.0), beat_frame(t0 + 22 * 7.0), 4, 10);
    return 168.0;
}

/* 7. Désintégration / Coda (4 mesures de 7/4 = 28 temps) */
static double sec_coda(double t0)
{
    add_gabber(t0, 1.0f);
    fx_crash(&b_fx, t0, 1.0f);
    syn_808(&b_bass, t0, 8.0, roots[0], 0.95f, 3.8f);
    for (int k = 0; k < 4; k++) {
        syn_strings(&b_str, t0, 14.0, chords[0][k], 0.55f, -0.6f + 0.4f * k);
        syn_formant_choir(&b_choir, t0 + 1.0, 11.0, chords[0][k] + 12, 3, 0.45f, -0.5f + 0.33f * k);
    }
    /* Notes fragiles et isolées de célesta désaccordé */
    syn_glass(&b_glass, t0 + 7.0,  3.5, 84, 0.65f, -0.35f);
    syn_glass(&b_glass, t0 + 10.5, 3.5, 87, 0.58f,  0.35f);
    syn_glass(&b_glass, t0 + 14.0, 5.0, 90, 0.52f,  0.00f); /* F#6 suspendu ! */
    syn_glass(&b_glass, t0 + 18.0, 6.0, 84, 0.48f, -0.15f);
    /* Dernier spasme sec, minuscule et absurde dans le silence final */
    drill_roll(&b_brk, &brk_b, t0 + 24.5, 0.45, 4, 24.0, 84.0, 1.5, 3.2, 0.95f, 0.7f, 0.9f, 2, 780.0);
    syn_zap(&b_zap, t0 + 25.0, 0.16, 1800.0, 140.0, 1.414, 7.0, 0.65f, 0.2f);
    return 28.0;
}

/* ==================== MIXAGE & MASTERING ==================== */

static void report(const char *name, const Buffer *b)
{
    fprintf(stderr, "  %-9s rms %.4f  peak %.3f\n", name, buf_rms(b), buf_peak(b));
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "visage.wav";
    set_bpm(BPM);
    rnd_seed(2008); /* année de Detrimentalist ! */

    render_breaks();

    double total = 28.0 + 112.0 + 88.0 + 56.0 + 112.0 + 168.0 + 28.0; /* 592 temps ≈ 176 s */
    size_t song_end = beat_frame(total) + (size_t)(2.6 * SR);
    size_t frames = song_end + SR;

    Buffer *buses[] = { &b_brk, &b_brkhall, &b_gab, &b_bass, &b_acid, &b_zap, &b_str, &b_glass, &b_choir, &b_fx };
    for (int i = 0; i < 10; i++) *buses[i] = buf_new(frames);

    double t = 0.0;
    t += sec_intro(t);
    t += sec_drop1_74(t);
    t += sec_eleven_eight(t);
    double brk_start = t;
    t += sec_breakdown(t);
    t += sec_drop2_odd(t);
    double climax_start = t;
    t += sec_climax_74(t);
    double coda_start = t;
    t += sec_coda(t);

    Buffer master = buf_new(frames), send = buf_new(frames);
    fprintf(stderr, "visage (202 BPM, %.0f temps) — pistes :\n", t);

    fx_highpass(&b_brk, 105.0f);
    report("breaks", &b_brk);
    buf_mix(&master, &b_brk, 0.94f);
    buf_mix(&send, &b_brk, 0.05f);

    fx_highpass(&b_brkhall, 95.0f);
    report("brk-hall", &b_brkhall);
    buf_mix(&master, &b_brkhall, 0.75f);
    buf_mix(&send, &b_brkhall, 0.65f);

    report("gabber", &b_gab);
    buf_mix(&master, &b_gab, 0.50f);

    fx_duck(&b_bass, kicks, n_kicks, 0.52f, 0.085);
    report("bass", &b_bass);
    buf_mix(&master, &b_bass, 0.50f);

    fx_delay(&b_acid, beat_sec(0.375), beat_sec(0.75), 0.34f, 0.24f, 3600.0f);
    fx_highpass(&b_acid, 145.0f);
    report("acid303", &b_acid);
    buf_mix(&master, &b_acid, 0.72f);
    buf_mix(&send, &b_acid, 0.14f);

    fx_delay(&b_zap, beat_sec(0.25), beat_sec(0.5), 0.42f, 0.40f, 4800.0f);
    report("zaps", &b_zap);
    buf_mix(&master, &b_zap, 0.95f);
    buf_mix(&send, &b_zap, 0.24f);

    report("strings", &b_str);
    buf_mix(&master, &b_str, 1.35f);
    buf_mix(&send, &b_str, 0.75f);

    fx_delay(&b_glass, beat_sec(0.75), beat_sec(1.0), 0.40f, 0.35f, 5200.0f);
    report("glass", &b_glass);
    buf_mix(&master, &b_glass, 0.95f);
    buf_mix(&send, &b_glass, 0.55f);

    fx_highpass(&b_choir, 180.0f);
    report("choir", &b_choir);
    buf_mix(&master, &b_choir, 0.92f);
    buf_mix(&send, &b_choir, 0.70f);

    report("fx", &b_fx);
    buf_mix(&master, &b_fx, 0.34f);
    buf_mix(&send, &b_fx, 0.28f);

    fx_highpass(&send, 260.0f);
    Buffer wet = buf_new(frames);
    fx_hall(&send, &wet, 2.2f, 5500.0f, 2008);
    report("hall", &wet);
    buf_mix(&master, &wet, 0.34f);

    /* Arrêts de bande chirurgicaux : fin du breakdown, milieu du climax, entrée de la coda */
    fx_tapestop(&master, beat_frame(brk_start + 54.75), beat_frame(1.25));
    fx_tapestop(&master, beat_frame(climax_start + 7 * 7.0 + 5.5), beat_frame(1.5));
    fx_tapestop(&master, beat_frame(coda_start - 3.5), beat_frame(3.5));

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(1.6 * SR), song_end);
    fx_master(&master, 0.21f, 0.97f);
    report("master", &master);

    int rc = wav_write(out, &master);
    for (int i = 0; i < 10; i++) buf_free(buses[i]);
    buf_free(&brk_a); buf_free(&brk_b); buf_free(&brk_c);
    buf_free(&master); buf_free(&send); buf_free(&wet);
    if (!rc) fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)song_end / SR);
    return rc;
}
