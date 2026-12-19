/*
 * visage.c — « Visage », électronique modulaire / breakcore mélodique en fa# mineur, 7/8, 166 BPM.
 *
 * Inspiré par l'album « Your Face » (2015) et l'ère modulaire de Venetian Snares :
 *   - Une seule pulsation impaire obsédante du début à la fin : 7/8 (14 doubles-croches = 4+4+6),
 *     qui se maintient même dans les passages calmes sans batterie.
 *   - 100 % composé (aucun générateur aléatoire de rythmes ni de notes) :
 *       * Mélodie principale polyphonique en fa# mineur / dorien (F#m9–Dmaj7–Bm9–C#m7) et son
 *         développement thématique (THEME_A_DEV), avec passage de relais entre synthés (le 1er
 *         synthé s'efface en jeu épuré quand le nouveau prend le lead, comme dans « Misericordial »),
 *       * Micro-bruits mélodiques baladeurs en stéréo (bulles résonantes, ressorts accordés,
 *         clics de bois pitchés) formant une seconde mélodie toujours consonante autour du thème,
 *       * Contre-chant en hoquet (interlocking sur les temps creux 2, 6, 9, 12),
 *       * Déstructuration thématique (canon décalé en stéréo, renversement consonant sur la gamme),
 *       * Accalmie en La majeur (thème B sans batterie), puis crescendo de couches jusqu'à
 *         la synthèse polyphonique finale, avant une coda « version de verre ».
 *   - 20 timbres entièrement uniques synthétisés sur mesure pour ce morceau (aucun sample,
 *     aucun instrument générique réutilisé) :
 *       * Batterie & percussions sur mesure : kick boisé-caoutchouc, ghost tom, caisse claire
 *         céramique/ressort, balai filtré, fouet FM élastique, charleston en aiguilles de verre,
 *         cymbale-cloche modulée, micro-clic de bois, ressort résonant signature, grains pitchés,
 *         bulle résonante accordée (p_bubble) et rim de marimba-tube céramique (p_pipe_rim).
 *       * Synthés modulaires : touches de verre FM, nappe analogique respirante, pincé West-Coast
 *         (LPG Buchla), lead liquide sous-marin, basse modulaire chantante, micro-acide joueur,
 *         étincelles granulaires et cuivres analogiques désaccordés pour les sommets.
 *
 * 100 % C pur, zéro sample.
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BPM 166.0
#define STEP 0.25          /* 1 double-croche = 0.25 noire (~90.4 ms) */
#define BAR_STEPS 14       /* 7/8 = 14 doubles-croches (4 + 4 + 6) */
#define BAR_BEATS 3.5

/* Bus de mixage dédiés pour un équilibre chirurgical et dynamique */
static Buffer b_kick, b_snare, b_hats, b_perc;
static Buffer b_bass, b_glass, b_pluck, b_lead, b_acid, b_pad, b_brass, b_spark;

static double kick_beats[4096];
static int n_kicks;

static void put_pan(Buffer *b, size_t i, float v, float pan)
{
    buf_put(b, i, v * pan_l(pan), v * pan_r(pan));
}

/* ==================== 10 SONS DE BATTERIE & PERCUSSIONS UNIQUES ==================== */

/* 1. Kick modulaire boisé-caoutchouc (sec, précis, profond, zéro distorsion gabber) */
static void k_rubber(double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.24 * SR);
    double ph = 0.0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = 46.0 + 135.0 * exp(-t * 52.0) + 45.0 * exp(-t * 240.0);
        float body = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 14.5));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        float wood = svf(&bp, rnd(), 1450.0f, 0.55f).bp * expf((float)(-t * 210.0)) * 0.42f;
        float v = tanhf((body * 1.15f + wood) * 1.30f) * vel * 0.88f;
        if (t < 0.001) v *= (float)(t / 0.001);
        buf_put(&b_kick, s0 + i, v, v);
    }
    if (vel > 0.65f && n_kicks < 4096) kick_beats[n_kicks++] = beat;
}

/* 2. Ghost tom sourd / perc basse organique pour les syncopes du 7/8 */
static void k_ghost(double beat, float vel, float pitch_hz, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.14 * SR);
    double ph = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = pitch_hz * (1.0 + 0.55 * exp(-t * 70.0));
        float v = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 26.0)) * vel * 0.58f;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        put_pan(&b_kick, s0 + i, v, pan);
    }
}

/* 3. Caisse claire céramique/ressort : ultra-sèche, claquante, légère résonance métallique */
static void s_crack(double beat, float vel, float pitch_scale, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.19 * SR);
    double p1 = 0.0, p2 = 0.0, p3 = 0.0;
    SVF bp1 = { 0 }, bp2 = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f1 = 238.0 * pitch_scale * (1.0 + 0.48 * exp(-t * 110.0));
        float ceramic = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 34.0)) * 0.52f
                      + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 48.0)) * 0.28f
                      + sinf((float)(2.0 * PI * p3)) * expf((float)(-t * 22.0)) * 0.14f;
        p1 += f1 / SR;
        p2 += (f1 * 1.83) / SR;
        p3 += (f1 * 3.17) / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (p3 >= 1.0) p3 -= 1.0;
        float nz = rnd();
        float wire = svf(&bp1, nz, 2900.0f * pitch_scale, 0.48f).bp * expf((float)(-t * 21.0)) * 0.72f
                   + svf(&bp2, nz, 5600.0f, 0.35f).bp * expf((float)(-t * 32.0)) * 0.45f
                   + svf(&hp, nz, 8200.0f, 0.25f).hp * expf((float)(-t * 120.0)) * 0.38f;
        float v = tanhf((ceramic + wire) * 1.45f) * vel * 0.76f;
        put_pan(&b_snare, s0 + i, v, pan);
    }
}

/* 4. Balai filtré / souffle de caisse claire doux (section calme & éclosion) */
static void s_brush(double beat, float vel, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.13 * SR);
    SVF bp1 = { 0 }, bp2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = (1.0f - expf((float)(-t * 180.0))) * expf((float)(-t * 24.0));
        float nz = rnd();
        float v = (svf(&bp1, nz, 1850.0f, 0.42f).bp * 0.55f
                 + svf(&bp2, nz, 4300.0f, 0.35f).bp * 0.45f) * env * vel * 0.52f;
        put_pan(&b_snare, s0 + i, v, pan);
    }
}

/* 5. Fouet FM élastique (percussion modulaire Buchla/Eurorack signature « Your Face ») */
static void s_fm_whip(double beat, float vel, float f0, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.11 * SR);
    double pc = 0.0, pm = 0.0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f0 * (0.45 + 1.45 * exp(-t * 58.0));
        double idx = 5.2 * exp(-t * 42.0) + 0.4;
        float fm = (float)sin(2.0 * PI * pc + idx * sin(2.0 * PI * pm));
        pc += f / SR;
        pm += f * 2.38 / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float snap = svf(&bp, rnd(), 3400.0f, 0.55f).bp * expf((float)(-t * 95.0)) * 0.45f;
        float env = expf((float)(-t * 34.0));
        put_pan(&b_snare, s0 + i, tanhf((fm * 0.72f + snap) * 1.4f) * env * vel * 0.54f, pan);
    }
}

/* 6. Charleston en aiguilles de verre (6 partiels inharmoniques cristallins + air très fin) */
static void c_glass_hat(double beat, float vel, int open, float pan)
{
    static const double ratios[6] = { 1.00, 1.37, 1.79, 2.31, 2.94, 3.67 };
    size_t s0 = beat_frame(beat);
    double dec = open ? 0.28 : 0.055;
    size_t n = (size_t)(dec * SR);
    double ph[6] = { 0 };
    double base = 2480.0;
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float m = 0.0f;
        for (int k = 0; k < 6; k++) {
            m += sinf((float)(2.0 * PI * ph[k])) * (1.0f / (1.0f + 0.25f * k));
            ph[k] += (base * ratios[k]) / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float nz = rnd();
        float air = svf(&hp, nz, 8800.0f, 0.25f).hp * 0.35f;
        float glass = svf(&bp, m * 0.22f, 6400.0f, 0.40f).bp;
        float env = expf((float)(-t * (open ? 12.0 : 62.0)));
        if (t < 0.0008) env *= (float)(t / 0.0008);
        put_pan(&b_hats, s0 + i, (glass + air) * env * vel * 0.42f, pan);
    }
}

/* 7. Cymbale-cloche résonante (unique au morceau : brillance métallique modulée en stéréo) */
static void c_shimmer_ride(double beat, float vel, float pan)
{
    static const double freqs[5] = { 1480.0, 2290.0, 3410.0, 5120.0, 7430.0 };
    size_t s0 = beat_frame(beat), n = (size_t)(0.52 * SR);
    double ph[5] = { 0 };
    SVF hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float s = 0.0f;
        for (int k = 0; k < 5; k++) {
            double mod = 1.0 + 0.003 * sin(2.0 * PI * (6.0 + k * 1.9) * t);
            s += sinf((float)(2.0 * PI * ph[k])) * expf((float)(-t * (5.5 + 3.0 * k))) * 0.18f;
            ph[k] += freqs[k] * mod / SR;
            if (ph[k] >= 1.0) ph[k] -= 1.0;
        }
        float sizz = svf(&hp, rnd(), 7200.0f, 0.30f).hp * expf((float)(-t * 14.0)) * 0.18f;
        put_pan(&b_hats, s0 + i, (s + sizz) * vel * 0.48f, pan);
    }
}

/* 8. Micro-clic de bois / filtre ping (horloge chirurgicale du 7/8) */
static void p_wood_click(double beat, float vel, float hz, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.035 * SR);
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float imp = i < 4 ? 1.0f : rnd() * 0.04f;
        float v = svf(&bp, imp, hz, 0.91f).bp * expf((float)(-t * 95.0)) * vel * 0.55f;
        put_pan(&b_perc, s0 + i, v, pan);
    }
}

/* 9. Ressort résonant signature (petit motif métallique récurrent qui unifie le morceau) */
static void p_spring(double beat, float vel, int midi, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.26 * SR);
    double dlen = SR / mtof(midi);
    if (dlen < 12.0) dlen = 12.0;
    if (dlen > 1020.0) dlen = 1020.0;
    float cbuf[1024] = { 0 };
    int pos = 0;
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float exc = (i < 48) ? svf(&bp, rnd(), 2600.0f, 0.4f).bp * expf((float)(-t * 260.0)) : 0.0f;
        double rp = pos - dlen * (1.0 + 0.025 * sin(2.0 * PI * 19.0 * t));
        if (rp < 0.0) rp += 1024.0;
        int i0 = (int)rp, i1 = (i0 + 1) & 1023;
        float fr = (float)(rp - i0);
        float d = cbuf[i0] + fr * (cbuf[i1] - cbuf[i0]);
        float y = exc + d * 0.935f;
        cbuf[pos] = tanhf(y);
        pos = (pos + 1) & 1023;
        float env = expf((float)(-t * 10.5));
        put_pan(&b_perc, s0 + i, y * env * vel * 0.42f, pan);
    }
}

/* 10. Grain percussif accordé pour roulements composés (32e/64e musicaux, jamais aléatoires) */
static void p_glitch_roll(double beat, double dur, int count, float sp0, float sp1,
                          float vel0, float vel1, float pan0, float pan1)
{
    for (int k = 0; k < count; k++) {
        double x = (double)k / (double)(count > 1 ? count - 1 : 1);
        double at = beat + dur * x;
        float sp = sp0 + (sp1 - sp0) * (float)x;
        float v = vel0 + (vel1 - vel0) * (float)x;
        float p = pan0 + (pan1 - pan0) * (float)x;
        if (k % 3 == 0) s_crack(at, v * 0.85f, sp, p);
        else s_fm_whip(at, v * 0.78f, 340.0f * sp, p);
    }
}

/* 11. Bulle résonante accordée (filtre auto-oscillant liquide pour les "bruits" mélodiques baladeurs) */
static void p_bubble(double beat, float vel, int midi, float pan, float sweep)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.16 * SR);
    double ph = 0.0, ph2 = 0.0;
    double f_target = mtof(midi);
    SVF bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = f_target * (1.0 + sweep * exp(-t * 48.0));
        float sine = sinf((float)(2.0 * PI * ph)) * 0.78f
                   + sinf((float)(2.0 * PI * ph2)) * 0.22f;
        ph += f / SR;
        ph2 += f * 2.005 / SR;
        if (ph >= 1.0) ph -= 1.0;
        if (ph2 >= 1.0) ph2 -= 1.0;
        float ping = svf(&bp, i < 6 ? 0.75f : rnd() * 0.03f, (float)f, 0.94f).bp * 0.45f;
        float env = (1.0f - expf((float)(-t * 320.0))) * expf((float)(-t * 17.5));
        put_pan(&b_perc, s0 + i, (sine * 0.65f + ping) * env * vel * 0.46f, pan);
    }
}

/* 12. Rim de tube céramique / marimba creux accordé (variété percussive subtile dans le 7/8) */
static void p_pipe_rim(double beat, float vel, int midi, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.095 * SR);
    double f = mtof(midi);
    double p1 = 0.0, p2 = 0.0;
    SVF hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float body = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 42.0)) * 0.68f
                   + sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 78.0)) * 0.30f;
        p1 += f / SR;
        p2 += f * 2.756 / SR; /* mode 2 d'une barre/tube */
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        float click = svf(&hp, i < 8 ? rnd() : 0.0f, 2800.0f, 0.35f).hp * 0.50f;
        put_pan(&b_perc, s0 + i, (body + click) * vel * 0.46f, pan);
    }
}

/* ==================== 8 SYNTHÉS MODULAIRES SUR MESURE ==================== */

/* A. Touches de verre FM / Rhodes cristallin (porte le thème principal, esprit Glass Version) */
static void m_glass_keys(double beat, double dur, int midi, float vel, float pan, float bright)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.65;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi);
    double p1 = 0.0, p2 = 0.0, pm = 0.0;
    SVF lp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double wow = 1.0 + 0.0014 * sin(2.0 * PI * 3.8 * t + midi * 0.7);
        double idx = (0.9 + 1.4 * bright) * exp(-t * 9.5) + 0.14;
        float tine = (float)sin(2.0 * PI * p1 + idx * sin(2.0 * PI * pm));
        float warm = (float)sin(2.0 * PI * p2);
        p1 += f * wow / SR;
        p2 += f * 0.9992 * wow / SR;
        pm += f * 2.001 * wow / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float env = adsr(t, hold, 0.003, 0.35, 0.42, rel);
        float tone = svf(&lp, tine * 0.62f + warm * 0.38f, 3200.0f + 2800.0f * bright, 0.20f).lp;
        put_pan(&b_glass, s0 + i, tone * env * vel * 0.46f, pan);
    }
}

/* B. Nappe modulaire analogique respirante (doux wow de bande + filtre organique) */
static void m_warm_pad(double beat, double dur, int midi, float vel, float pan, float cut_hz)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 1.4;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi);
    double p1 = 0.11, p2 = 0.47, p3 = 0.83;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double drift = 1.0 + 0.0022 * sin(2.0 * PI * 0.35 * t + midi);
        float s = (osc_saw(&p1, f * 0.9955 * drift)
                 + osc_pulse(&p2, f * drift, 0.48 + 0.12 * sin(2.0 * PI * 0.28 * t))
                 + osc_tri(&p3, f * 1.0048 * drift)) * 0.33f;
        float env = adsr(t, hold, 0.55, 0.8, 0.78, rel);
        float cut = cut_hz * (0.75f + 0.40f * env + 0.15f * sinf((float)(2.0 * PI * 0.22 * t)));
        float lp = svf(&f2, svf(&f1, s, cut, 0.22f).lp, cut * 1.25f, 0.18f).lp;
        put_pan(&b_pad, s0 + i, lp * env * vel * 0.24f, pan);
    }
}

/* C. Pincé West-Coast / Buchla LPG (Low-Pass Gate boisé-résonant pour le contre-chant en hoquet) */
static void m_pluck_kalimba(double beat, double dur, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double sec = beat_sec(dur) + 0.28;
    size_t n = (size_t)(sec * SR);
    double f = mtof(midi);
    double pc = 0.0, pm = 0.0;
    SVF lpg = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        /* wavefolder doux + FM ratio 1.5 -> son boisé/organique de Buchla 259 + 292 LPG */
        double idx = 1.8 * exp(-t * 18.0) + 0.15;
        float raw = sinf((float)(2.0 * PI * pc + idx * sin(2.0 * PI * pm)));
        raw = sinf(raw * 1.95f); /* léger wavefolding */
        pc += f / SR;
        pm += f * 1.5 / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float env = (1.0f - expf((float)(-t * 600.0))) * expf((float)(-t * 9.2));
        float cut = 260.0f + 3600.0f * env * vel;
        float v = svf(&lpg, raw, cut, 0.42f).lp * env * vel * 0.44f;
        put_pan(&b_pluck, s0 + i, v, pan);
    }
}

/* D. Lead modulaire liquide / sous-marin (« Become Magic Dolphins » / « Misericordial ») */
static void m_squelch_lead(double beat, double dur, int midi_from, int midi_to,
                           float vel, float pan, float res)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.24;
    size_t n = (size_t)((hold + rel) * SR);
    double p1 = 0.0, p2 = 0.31;
    SVF f1 = { 0 }, f2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double gl = exp(-t * 28.0);
        double vib = (t > 0.12 ? fmin((t - 0.12) / 0.22, 1.0) : 0.0) * 0.16 * sin(2.0 * PI * 5.6 * t);
        double m = midi_to + (midi_from - midi_to) * gl + vib;
        double f = mtof(m);
        float osc = osc_saw(&p1, f) * 0.62f + osc_pulse(&p2, f * 1.002, 0.35 + 0.15 * sin(2.0 * PI * 3.1 * t)) * 0.38f;
        float env = adsr(t, hold, 0.012, 0.20, 0.72, rel);
        float cut = (float)(420.0 + 2900.0 * exp(-t * 7.5) + 1200.0 * env + 450.0 * sin(2.0 * PI * 4.4 * t));
        float lp = svf(&f1, osc, cut, res).lp;
        lp = svf(&f2, lp, cut * 1.1f, res * 0.45f).lp;
        put_pan(&b_lead, s0 + i, tanhf(lp * 1.35f) * env * vel * 0.44f, pan);
    }
}

/* E. Basse modulaire chantante & caoutchouteuse (mélodique, profonde, ronde, zéro bouillie) */
static void m_sub_rubber(double beat, double dur, int m_from, int m_to, float vel, float filter_amt)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.06;
    size_t n = (size_t)((hold + rel) * SR);
    double ps = 0.0, pa = 0.0;
    SVF lp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = mtof(m_to + (m_from - m_to) * exp(-t * 36.0));
        float sub = osc_sine(&ps, f) * 0.68f;
        float saw = osc_saw(&pa, f) * 0.55f;
        float cut = (float)(115.0 + (480.0 + 1300.0 * filter_amt) * exp(-t * 14.0));
        float f_saw = svf(&lp, saw, cut, 0.52f).lp;
        float env = adsr(t, hold, 0.004, 0.14, 0.78, rel);
        float v = tanhf((sub + f_saw) * 1.25f) * env * vel * 0.78f;
        buf_put(&b_bass, s0 + i, v, v);
    }
}

/* F. Micro-acide joueur (bulles modulaires sèches qui tricotent sous la mélodie) */
static void m_micro_acid(double beat, double dur, int midi, float accent, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double sec = beat_sec(dur) + 0.03;
    size_t n = (size_t)(sec * SR);
    double f = mtof(midi), ph = 0.0;
    SVF flt = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float osc = osc_saw(&ph, f) * 0.65f + (ph < 0.5 ? 0.35f : -0.35f);
        float env = expf((float)(-t * (22.0 - 8.0 * accent)));
        if (t < 0.002) env *= (float)(t / 0.002);
        float cut = (float)(280.0 + (1800.0 + 2800.0 * accent) * exp(-t * 28.0));
        float v = tanhf(svf(&flt, osc, cut, 0.80f).lp * 1.85f) * env * vel * 0.34f;
        put_pan(&b_acid, s0 + i, v, pan);
    }
}

/* G. Étincelles granulaires cristallines (halo stéréo d'harmoniques pendant l'accalmie & l'apogée) */
static void m_sparkle(double beat, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.38 * SR);
    double f = mtof(midi), p1 = 0.0, p2 = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = sinf((float)(PI * t / 0.38)) * expf((float)(-t * 4.5));
        float v = (sinf((float)(2.0 * PI * p1)) * 0.7f + sinf((float)(2.0 * PI * p2)) * 0.3f) * env * vel * 0.26f;
        p1 += f / SR;
        p2 += f * 2.003 / SR;
        if (p1 >= 1.0) p1 -= 1.0;
        if (p2 >= 1.0) p2 -= 1.0;
        put_pan(&b_spark, s0 + i, v, pan);
    }
}

/* H. Cuivres analogiques désaccordés mélancoliques (uniquement sur les grands sommets émotionnels) */
static void m_detuned_brass(double beat, double dur, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.45;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), p1 = 0.0, p2 = 0.27, p3 = 0.61;
    SVF lp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float s = (osc_saw(&p1, f * 0.993) + osc_saw(&p2, f) + osc_saw(&p3, f * 1.007)) * 0.33f;
        float env = adsr(t, hold, 0.09, 0.30, 0.72, rel);
        float cut = 480.0f + 2200.0f * env;
        float v = tanhf(svf(&lp, s, cut, 0.32f).lp * 1.25f) * env * vel * 0.30f;
        put_pan(&b_brass, s0 + i, v, pan);
    }
}

/* ==================== MATÉRIAU HARMONIQUE & MÉLODIQUE (100 % COMPOSÉ) ==================== */

/* Cycle harmonique de 8 mesures en Fa# mineur (F#m9, Dmaj7, Bm9, C#m7/7, F#m9, A/E, Dmaj7, G#ø->C#) */
static const int CHORDS_A[8][4] = {
    { 54, 57, 61, 64 }, /* 0: F#m7  (F#3 A3 C#4 E4) */
    { 50, 54, 57, 61 }, /* 1: Dmaj7 (D3 F#3 A3 C#4) */
    { 47, 54, 57, 62 }, /* 2: Bm7   (B2 F#3 A3 D4)  */
    { 49, 56, 59, 64 }, /* 3: C#m7  (C#3 G#3 B3 E4) */
    { 54, 57, 61, 68 }, /* 4: F#m9  (F#3 A3 C#4 G#4)*/
    { 52, 57, 61, 64 }, /* 5: A/E   (E3 A3 C#4 E4)  */
    { 50, 54, 61, 66 }, /* 6: Dmaj7 (D3 F#3 C#4 F#4)*/
    { 49, 56, 62, 65 }, /* 7: C#7b9 (C#3 G#3 D4 E#4)*/
};
static const int ROOTS_A[8] = { 42, 38, 35, 37, 42, 40, 38, 37 }; /* F#2 D2 B1 C#2 F#2 E2 D2 C#2 */

/* Harmonie calme de la section B (La majeur / Dmaj7 lumineux, 8 mesures) */
static const int CHORDS_B[8][4] = {
    { 57, 61, 64, 68 }, /* 0: Amaj7 */
    { 50, 57, 61, 66 }, /* 1: Dmaj7 */
    { 54, 57, 61, 64 }, /* 2: F#m7  */
    { 52, 56, 59, 64 }, /* 3: E     */
    { 50, 54, 57, 61 }, /* 4: Dmaj7 */
    { 49, 52, 56, 61 }, /* 5: C#m7  */
    { 47, 50, 54, 61 }, /* 6: Bm9   */
    { 49, 56, 59, 65 }, /* 7: C#7   */
};
static const int ROOTS_B[8] = { 45, 38, 42, 40, 38, 37, 35, 37 };

/* Note mélodique dans une mesure de 7/8 (step ∈ [0..13], len en doubles-croches) */
typedef struct { int bar, step, len, midi; float vel; } MNote;

/* THÈME PRINCIPAL A (8 mesures de 7/8 — mélodique, mélancolique, inoubliable) */
static const MNote THEME_A[] = {
    /* Bar 0: F#m9 */
    { 0,  0, 4, 73, 0.85f }, { 0,  4, 4, 80, 0.95f }, { 0,  8, 3, 78, 0.88f }, { 0, 11, 3, 76, 0.80f },
    /* Bar 1: Dmaj7 */
    { 1,  0, 4, 73, 0.85f }, { 1,  4, 4, 69, 0.80f }, { 1,  8, 2, 71, 0.78f }, { 1, 10, 4, 73, 0.86f },
    /* Bar 2: Bm7 */
    { 2,  0, 4, 74, 0.90f }, { 2,  4, 4, 78, 0.95f }, { 2,  8, 3, 76, 0.86f }, { 2, 11, 3, 73, 0.80f },
    /* Bar 3: C#m7 */
    { 3,  0, 4, 71, 0.85f }, { 3,  4, 4, 68, 0.80f }, { 3,  8, 2, 69, 0.78f }, { 3, 10, 4, 68, 0.76f },
    /* Bar 4: F#m9 (envolée) */
    { 4,  0, 3, 73, 0.88f }, { 4,  3, 1, 76, 0.76f }, { 4,  4, 4, 80, 0.98f }, { 4,  8, 3, 81, 1.00f }, { 4, 11, 3, 80, 0.88f },
    /* Bar 5: A/E */
    { 5,  0, 4, 78, 0.92f }, { 5,  4, 4, 76, 0.86f }, { 5,  8, 3, 73, 0.82f }, { 5, 11, 3, 71, 0.76f },
    /* Bar 6: Dmaj7 */
    { 6,  0, 3, 69, 0.84f }, { 6,  3, 1, 71, 0.78f }, { 6,  4, 4, 73, 0.90f }, { 6,  8, 3, 78, 0.95f }, { 6, 11, 3, 76, 0.86f },
    /* Bar 7: C#7b9 */
    { 7,  0, 4, 74, 0.88f }, { 7,  4, 4, 71, 0.82f }, { 7,  8, 3, 68, 0.80f }, { 7, 11, 3, 69, 0.84f },
};
#define N_THEME_A (int)(sizeof THEME_A / sizeof THEME_A[0])

/* CONTRE-CHANT EN HOQUET (s'intercale sur les temps creux 2, 6, 9, 12, 13 !) */
static const MNote COUNTER_A[] = {
    { 0, 2, 2, 69, 0.72f }, { 0, 6, 2, 73, 0.78f }, { 0, 9, 2, 71, 0.70f }, { 0, 12, 2, 73, 0.75f },
    { 1, 2, 2, 66, 0.70f }, { 1, 6, 2, 73, 0.76f }, { 1, 9, 2, 76, 0.74f }, { 1, 12, 2, 78, 0.78f },
    { 2, 2, 2, 71, 0.74f }, { 2, 6, 2, 74, 0.78f }, { 2, 9, 2, 73, 0.72f }, { 2, 12, 2, 71, 0.70f },
    { 3, 2, 2, 68, 0.72f }, { 3, 6, 2, 71, 0.76f }, { 3, 9, 2, 73, 0.74f }, { 3, 12, 2, 76, 0.80f },
    { 4, 2, 2, 69, 0.74f }, { 4, 6, 2, 76, 0.82f }, { 4, 9, 2, 78, 0.80f }, { 4, 12, 2, 76, 0.76f },
    { 5, 2, 2, 73, 0.76f }, { 5, 6, 2, 71, 0.74f }, { 5, 9, 2, 69, 0.72f }, { 5, 12, 2, 68, 0.70f },
    { 6, 2, 2, 66, 0.72f }, { 6, 6, 2, 69, 0.78f }, { 6, 9, 2, 73, 0.80f }, { 6, 12, 2, 74, 0.78f },
    { 7, 2, 2, 71, 0.76f }, { 7, 6, 2, 68, 0.74f }, { 7, 9, 2, 65, 0.72f }, { 7, 12, 2, 68, 0.78f },
};
#define N_COUNTER_A (int)(sizeof COUNTER_A / sizeof COUNTER_A[0])

/* THÈME B — Section calme en La majeur (lumineux, tendre, flottant) */
static const MNote THEME_B[] = {
    { 0, 0, 4, 69, 0.80f }, { 0, 4, 4, 73, 0.86f }, { 0, 8, 6, 76, 0.90f },
    { 1, 0, 4, 80, 0.92f }, { 1, 4, 4, 78, 0.86f }, { 1, 8, 3, 76, 0.82f }, { 1, 11, 3, 73, 0.78f },
    { 2, 0, 4, 74, 0.85f }, { 2, 4, 4, 73, 0.82f }, { 2, 8, 6, 69, 0.84f },
    { 3, 0, 4, 71, 0.82f }, { 3, 4, 4, 76, 0.88f }, { 3, 8, 6, 75, 0.82f },
    { 4, 0, 4, 78, 0.90f }, { 4, 4, 4, 81, 0.96f }, { 4, 8, 3, 80, 0.88f }, { 4, 11, 3, 78, 0.84f },
    { 5, 0, 4, 76, 0.88f }, { 5, 4, 4, 73, 0.84f }, { 5, 8, 6, 71, 0.80f },
    { 6, 0, 4, 73, 0.86f }, { 6, 4, 4, 74, 0.88f }, { 6, 8, 3, 76, 0.84f }, { 6, 11, 3, 73, 0.80f },
    { 7, 0, 4, 71, 0.84f }, { 7, 4, 4, 68, 0.80f }, { 7, 8, 6, 65, 0.78f }, /* E#4 ramène en F#m ! */
};
#define N_THEME_B (int)(sizeof THEME_B / sizeof THEME_B[0])

/* DÉVELOPPEMENT DU THÈME A (THEME_A_DEV) — même ossature, élans lyriques jusqu'au C#6 et syncopes en 4+4+6 */
static const MNote THEME_A_DEV[] = {
    /* Bar 0: F#m9 (appel plus incisif avec broderie) */
    { 0,  0, 3, 73, 0.86f }, { 0,  3, 1, 76, 0.78f }, { 0,  4, 3, 80, 0.96f }, { 0,  7, 1, 81, 0.84f },
    { 0,  8, 3, 78, 0.90f }, { 0, 11, 3, 76, 0.82f },
    /* Bar 1: Dmaj7 (saut vers A5 puis redescente tendre) */
    { 1,  0, 4, 73, 0.86f }, { 1,  4, 2, 78, 0.88f }, { 1,  6, 2, 81, 0.94f }, { 1,  8, 3, 80, 0.88f },
    { 1, 11, 3, 76, 0.82f },
    /* Bar 2: Bm7 (syncope sur step 6) */
    { 2,  0, 3, 74, 0.90f }, { 2,  3, 1, 76, 0.80f }, { 2,  4, 2, 78, 0.94f }, { 2,  6, 2, 81, 0.96f },
    { 2,  8, 3, 78, 0.88f }, { 2, 11, 3, 74, 0.82f },
    /* Bar 3: C#m7 (respiration suspendue) */
    { 3,  0, 4, 76, 0.88f }, { 3,  4, 4, 71, 0.82f }, { 3,  8, 2, 73, 0.80f }, { 3, 10, 4, 71, 0.78f },
    /* Bar 4: F#m9 (grande envolée jusqu'au C#6 = 85 !) */
    { 4,  0, 3, 73, 0.90f }, { 4,  3, 1, 78, 0.84f }, { 4,  4, 4, 83, 0.98f }, { 4,  8, 3, 85, 1.00f },
    { 4, 11, 3, 83, 0.92f },
    /* Bar 5: A/E (cascade mélodique fluide) */
    { 5,  0, 3, 81, 0.94f }, { 5,  3, 1, 80, 0.86f }, { 5,  4, 4, 78, 0.90f }, { 5,  8, 3, 76, 0.84f },
    { 5, 11, 3, 73, 0.80f },
    /* Bar 6: Dmaj7 (rebond lumineux) */
    { 6,  0, 2, 74, 0.86f }, { 6,  2, 2, 76, 0.84f }, { 6,  4, 4, 78, 0.92f }, { 6,  8, 3, 81, 0.96f },
    { 6, 11, 3, 78, 0.88f },
    /* Bar 7: C#7b9 (résolution expressive) */
    { 7,  0, 3, 76, 0.88f }, { 7,  3, 1, 74, 0.82f }, { 7,  4, 4, 71, 0.84f }, { 7,  8, 3, 68, 0.80f },
    { 7, 11, 3, 71, 0.84f },
};
#define N_THEME_A_DEV (int)(sizeof THEME_A_DEV / sizeof THEME_A_DEV[0])

/* MICRO-BRUITS MÉLODIQUES BALADEURS (esprit « Misericordial » : sons bizarres en stéréo
 * qui forment une seconde mélodie autonome toujours consonante avec l'harmonie CHORDS_A) */
typedef struct { int bar, step, midi, kind; float pan, vel; } WanderNote;
static const WanderNote WANDER_A[] = {
    /* kind: 0 = p_bubble (montant), 1 = p_spring, 2 = p_pipe_rim, 3 = p_bubble (descendant) */
    { 0,  2, 78, 0, -0.72f, 0.72f }, { 0,  6, 81, 2,  0.65f, 0.65f }, { 0, 12, 85, 3, -0.48f, 0.68f },
    { 1,  3, 81, 1,  0.70f, 0.62f }, { 1,  7, 78, 0, -0.60f, 0.70f }, { 1, 13, 76, 2,  0.52f, 0.64f },
    { 2,  2, 74, 3, -0.68f, 0.72f }, { 2,  6, 78, 0,  0.75f, 0.68f }, { 2, 12, 83, 1, -0.55f, 0.66f },
    { 3,  3, 80, 2,  0.62f, 0.64f }, { 3,  7, 76, 0, -0.74f, 0.70f }, { 3, 12, 73, 3,  0.58f, 0.66f },
    { 4,  2, 85, 0, -0.66f, 0.74f }, { 4,  6, 83, 2,  0.72f, 0.68f }, { 4, 12, 80, 1, -0.50f, 0.66f },
    { 5,  3, 76, 3,  0.68f, 0.70f }, { 5,  7, 81, 0, -0.62f, 0.72f }, { 5, 13, 78, 2,  0.55f, 0.64f },
    { 6,  2, 78, 1, -0.70f, 0.68f }, { 6,  6, 81, 0,  0.64f, 0.72f }, { 6, 12, 85, 3, -0.58f, 0.70f },
    { 7,  3, 80, 2,  0.74f, 0.66f }, { 7,  7, 74, 0, -0.64f, 0.72f }, { 7, 13, 73, 1,  0.48f, 0.68f },
};
#define N_WANDER_A (int)(sizeof WANDER_A / sizeof WANDER_A[0])

static void play_wandering_noises(double t0, float gain)
{
    for (int i = 0; i < N_WANDER_A; i++) {
        double at = t0 + WANDER_A[i].bar * BAR_BEATS + WANDER_A[i].step * STEP;
        int m = WANDER_A[i].midi;
        float v = WANDER_A[i].vel * gain;
        float p = WANDER_A[i].pan;
        if (WANDER_A[i].kind == 0)      p_bubble(at, v, m, p, -0.22f);
        else if (WANDER_A[i].kind == 1) p_spring(at, v * 0.82f, m - 12, p);
        else if (WANDER_A[i].kind == 2) p_pipe_rim(at, v * 0.90f, m, p);
        else                            p_bubble(at, v, m, p,  0.28f);
    }
}

/* Ramène une note MIDI sur la gamme exacte de Fa# mineur naturel (zéro fausse note en inversion) */
static int snap_fsharp_minor(int midi)
{
    static const int allowed[7] = { 1, 2, 4, 6, 8, 9, 11 }; /* C# D E F# G# A B */
    int pc = ((midi % 12) + 12) % 12;
    int best = 0, best_d = 99;
    for (int k = 0; k < 7; k++) {
        int d = abs(allowed[k] - pc);
        if (d < best_d) { best_d = d; best = allowed[k] - pc; }
    }
    return midi + best;
}

/* Ligne de basse mélodique composée par mesure de 7/8 (s'adapte à la racine + tierce/quinte/septième) */
static void play_bass_bar(double t0, int root, int next_root, float vel, float filter_amt, int active)
{
    m_sub_rubber(t0 + 0 * STEP, 3.6 * STEP, root, root, vel, filter_amt);
    if (!active) {
        m_sub_rubber(t0 + 8 * STEP, 5.5 * STEP, root, root + 7, vel * 0.86f, filter_amt * 0.7f);
    } else {
        m_sub_rubber(t0 + 4 * STEP, 2.5 * STEP, root, root + 7, vel * 0.82f, filter_amt * 0.9f);
        m_sub_rubber(t0 + 7 * STEP, 1.0 * STEP, root + 7, root + 12, vel * 0.76f, filter_amt);
        m_sub_rubber(t0 + 8 * STEP, 3.6 * STEP, root + 12, root + 10, vel * 0.88f, filter_amt);
        m_sub_rubber(t0 + 12 * STEP, 1.8 * STEP, root + 10, next_root, vel * 0.84f, filter_amt * 1.1f);
    }
}

/* Micro-acide joueur composé en 7/8 (tricote sur la gamme de Fa# mineur sans écraser le thème) */
static void play_acid_bar(double t0, int bar, float vel)
{
    static const int scale[7] = { 54, 56, 57, 59, 61, 62, 64 };
    static const int steps[6] = { 1, 3, 5, 7, 10, 13 };
    for (int i = 0; i < 6; i++) {
        int note = scale[(bar * 2 + i * 2) % 7] + (i == 4 ? 12 : 0);
        float acc = (i == 1 || i == 4) ? 0.95f : 0.35f;
        float pan = (i & 1) ? -0.45f : 0.45f;
        m_micro_acid(t0 + steps[i] * STEP, 0.9 * STEP, note, acc, vel, pan);
    }
}

/* ==================== MOTIFS DE BATTERIE 100 % COMPOSÉS EN 7/8 ==================== */
/*
 * Chaque mesure de 7/8 fait 14 doubles-croches : [0 1 2 3 | 4 5 6 7 | 8 9 10 11 12 13]
 * Aucune décision aléatoire : chaque motif est écrit comme un vrai batteur/programmateur,
 * avec des variations structurelles sur les mesures 4, 7 et 8 de chaque cycle.
 */

/* Niveau 0 : Horloge minimaliste (juste la pulsation chirurgicale en 7/8) */
static void drum_whisper(double t0, int bar, float gain)
{
    static const float click_v[14] = { 0.85f,0,0.35f,0, 0.65f,0,0.30f,0, 0.80f,0,0.40f,0,0.55f,0 };
    for (int s = 0; s < 14; s++) {
        double t = t0 + s * STEP;
        if (click_v[s] > 0.0f)
            p_wood_click(t, click_v[s] * gain, s == 0 ? 1120.0f : (s == 8 ? 1480.0f : 1850.0f),
                         (s % 4 == 0) ? -0.25f : 0.30f);
        if (s == 0 || s == 4 || s == 8 || s == 10 || s == 12)
            c_glass_hat(t, (s == 0 || s == 8 ? 0.62f : 0.36f) * gain, (s == 12 && bar % 2 == 1), 0.28f);
    }
    if (bar % 4 == 3) p_spring(t0 + 12 * STEP, 0.55f * gain, 61, -0.55f);
}

/* Niveau 1 : Groove posé & profond (éclosion — varié sur chaque mesure du cycle de 4) */
static void drum_groove_a(double t0, int bar, float gain)
{
    int m4 = bar % 4;
    k_rubber(t0 + 0 * STEP, 0.92f * gain);
    if (m4 == 2) k_rubber(t0 + 5 * STEP, 0.66f * gain);
    else         k_rubber(t0 + 6 * STEP, 0.70f * gain);
    k_rubber(t0 + 8 * STEP, 0.84f * gain);
    if (m4 == 1 || m4 == 3) k_ghost(t0 + 11 * STEP, 0.62f * gain, m4 == 1 ? 98.0f : 114.0f, -0.22f);

    s_brush(t0 + 4 * STEP, 0.82f * gain, 0.08f);
    s_crack(t0 + 10 * STEP, 0.78f * gain, m4 == 2 ? 1.08f : 1.00f, -0.06f);
    if (m4 == 3) {
        s_brush(t0 + 12 * STEP, 0.68f * gain, -0.25f);
        s_fm_whip(t0 + 13 * STEP, 0.68f * gain, 360.0f, 0.35f);
    }

    for (int s = 0; s < 14; s++) {
        double t = t0 + s * STEP;
        if (s % 2 == 0 || s == 3 || s == 11)
            c_glass_hat(t, (s % 4 == 0 ? 0.64f : 0.38f) * gain, s == 12, (s & 1) ? -0.35f : 0.35f);
        if (s == 2 || s == 7 || s == 13)
            p_wood_click(t, 0.44f * gain, 1650.0f, -0.45f);
    }
    /* Touches percussives accordées en dialogue (marimba-tube + ressort) */
    if (m4 == 0) p_pipe_rim(t0 + 12 * STEP, 0.56f * gain, 73, 0.48f);
    if (m4 == 1) p_spring(t0 + 13 * STEP, 0.50f * gain, 66, 0.50f);
    if (m4 == 2) p_pipe_rim(t0 + 9 * STEP, 0.52f * gain, 78, -0.45f);
}

/* Niveau 2 : Groove technique & articulé (crescendo — 4 motifs composés sur 4 mesures + fills) */
static void drum_intricate(double t0, int bar, float gain, int peak)
{
    int m4 = bar % 4;
    /* Kicks syncopés qui respirent différemment sur chaque mesure du cycle 4+4+6 */
    k_rubber(t0 + 0 * STEP, 1.00f * gain);
    if (m4 == 0)      k_rubber(t0 + 3 * STEP, 0.68f * gain);
    else if (m4 == 1) k_ghost(t0 + 6 * STEP, 0.78f * gain, 112.0f, -0.28f);
    else if (m4 == 2) k_rubber(t0 + 2 * STEP, 0.66f * gain);
    else              k_rubber(t0 + 5 * STEP, 0.70f * gain);
    k_rubber(t0 + 8 * STEP, 0.92f * gain);
    if (m4 == 0 || m4 == 2) k_rubber(t0 + 13 * STEP, 0.74f * gain);
    else                    k_ghost(t0 + 11 * STEP, 0.72f * gain, 92.0f, 0.28f);
    if (peak && m4 == 2)    k_ghost(t0 + 11 * STEP, 0.68f * gain, 84.0f, 0.25f);

    /* Caisses claires, fouets FM & rims céramiques en dialogue stéréo */
    s_crack(t0 + 4 * STEP, 0.94f * gain, m4 == 2 ? 1.06f : 1.00f, -0.05f);
    s_brush(t0 + (m4 == 1 ? 6 : 7) * STEP, 0.58f * gain, 0.34f);
    s_crack(t0 + 10 * STEP, 0.92f * gain, m4 == 3 ? 1.12f : 1.04f, 0.08f);
    s_fm_whip(t0 + 12 * STEP, 0.74f * gain, (bar & 1) ? 420.0f : 310.0f, -0.38f);
    p_pipe_rim(t0 + (m4 & 1 ? 9 : 3) * STEP, 0.56f * gain, (m4 & 1) ? 78 : 73, (m4 & 1) ? 0.55f : -0.52f);

    /* Charleston de verre + cymbale-cloche résonante sur les appuis */
    for (int s = 0; s < 14; s++) {
        double t = t0 + s * STEP;
        float hv = (s == 0 || s == 4 || s == 8 || s == 10) ? 0.74f : ((s % 2 == 0) ? 0.46f : 0.30f);
        c_glass_hat(t, hv * gain, (s == 12 && bar % 2 == 0), (s & 1) ? -0.42f : 0.42f);
        if (s == 2 || s == 5 || s == 9)
            p_wood_click(t, 0.48f * gain, 1300.0f + 220.0f * (s % 3), (s == 5) ? 0.50f : -0.45f);
    }
    if (peak || bar % 2 == 0) c_shimmer_ride(t0 + 0 * STEP, 0.62f * gain, 0.30f);
    if (peak) c_shimmer_ride(t0 + 8 * STEP, 0.54f * gain, -0.30f);

    /* Signature ressort résonant + bulle accordée sur les mesures paires */
    if (m4 == 2) p_spring(t0 + 6 * STEP, 0.60f * gain, 73, 0.55f);
    if (m4 == 1) p_bubble(t0 + 13 * STEP, 0.55f * gain, 80, -0.50f, -0.25f);

    /* Fills techniques composés (jamais aléatoires !) en fin de cycles de 4 et 8 mesures */
    int cyc = bar % 8;
    if (cyc == 3) {
        /* Roulement précis de 6 coups montants en 32e sur les 2 derniers temps (steps 11..14) */
        p_glitch_roll(t0 + 11 * STEP, 3.0 * STEP, 6, 0.92f, 1.48f, 0.62f * gain, 0.98f * gain, -0.60f, 0.60f);
    } else if (cyc == 7) {
        /* Grand fill chirurgical en 64e descendant puis remontant + cloche finale ! */
        p_glitch_roll(t0 + 9 * STEP, 2.5 * STEP, 8, 1.55f, 0.85f, 0.70f * gain, 0.92f * gain, 0.65f, -0.65f);
        p_glitch_roll(t0 + 11.5 * STEP, 2.5 * STEP, 10, 0.95f, 1.85f, 0.68f * gain, 1.05f * gain, -0.75f, 0.75f);
        p_spring(t0 + 13.5 * STEP, 0.72f * gain, 78, 0.0f);
    } else if (peak && cyc == 5) {
        /* Petit fouet rapide en 32e au milieu du 7/8 */
        p_glitch_roll(t0 + 6 * STEP, 2.0 * STEP, 5, 1.10f, 1.55f, 0.55f * gain, 0.85f * gain, -0.50f, 0.50f);
    }
}

/* Niveau 3 : Percussions chirurgicales de déstructuration (espaces vides + micro-roulements) */
static void drum_deconstruct(double t0, int bar, float gain)
{
    /* Le temps 0 disparaît parfois pour laisser flotter la mélodie, mais 4 & 8 gardent le cap ! */
    if (bar % 3 != 1) k_rubber(t0 + 0 * STEP, 0.82f * gain);
    k_ghost(t0 + 8 * STEP, 0.75f * gain, 105.0f, -0.25f);

    if (bar % 2 == 0) {
        s_fm_whip(t0 + 4 * STEP, 0.84f * gain, 460.0f, -0.45f);
        p_spring(t0 + 9 * STEP, 0.68f * gain, snap_fsharp_minor(66 + (bar % 4) * 3), 0.55f);
        p_glitch_roll(t0 + 12 * STEP, 2.0 * STEP, 6, 1.35f, 0.82f, 0.55f * gain, 0.85f * gain, 0.55f, -0.55f);
    } else {
        s_crack(t0 + 5 * STEP, 0.78f * gain, 1.18f, 0.35f);
        p_pipe_rim(t0 + 2 * STEP, 0.66f * gain, 78, -0.55f);
        p_wood_click(t0 + 7 * STEP, 0.70f * gain, 1450.0f, 0.55f);
        p_glitch_roll(t0 + 10 * STEP, 1.5 * STEP, 5, 0.90f, 1.65f, 0.50f * gain, 0.82f * gain, -0.65f, 0.65f);
    }
    for (int s = 0; s < 14; s += 2)
        if ((s + bar) % 4 != 2)
            c_glass_hat(t0 + s * STEP, 0.42f * gain, s == 12, (s % 4 == 0) ? -0.35f : 0.35f);
}

/* ==================== HELPERS DE PHRASES MÉLODIQUES ==================== */

static void play_pads_8bars(double t0, const int chords[8][4], float vel, float cut_hz)
{
    for (int b = 0; b < 8; b++) {
        double t = t0 + b * BAR_BEATS;
        for (int k = 0; k < 4; k++)
            m_warm_pad(t, BAR_BEATS * 0.96, chords[b][k], vel, -0.68f + 0.45f * k, cut_hz);
    }
}

/* sparse = 1 : jeu épuré (ne garde que les appuis structurels 0 & 8) pour laisser la place
 * au nouveau synthé qui prend le relais du thème — exactement comme dans « Misericordial » ! */
static void play_theme_glass(double t0, const MNote *mel, int n, int trans,
                             float vel, float pan, float bright, int shift_steps, int sparse)
{
    for (int i = 0; i < n; i++) {
        if (sparse && mel[i].step != 0 && mel[i].step != 8) continue;
        double at = t0 + mel[i].bar * BAR_BEATS + (mel[i].step + shift_steps) * STEP;
        double dur = mel[i].len * STEP * (sparse ? 1.35 : 0.94);
        m_glass_keys(at, dur, mel[i].midi + trans, mel[i].vel * vel, pan, bright);
    }
}

static void play_counter_pluck(double t0, const MNote *mel, int n, int trans, float vel, float pan_base)
{
    for (int i = 0; i < n; i++) {
        double at = t0 + mel[i].bar * BAR_BEATS + mel[i].step * STEP;
        float pan = (i & 1) ? -pan_base : pan_base;
        m_pluck_kalimba(at, mel[i].len * STEP, mel[i].midi + trans, mel[i].vel * vel, pan);
    }
}

static void play_lead_theme_range(double t0, const MNote *mel, int n, int bar_min, int bar_max,
                                  int trans, float vel, float pan, float res)
{
    for (int i = 0; i < n; i++) {
        if (mel[i].bar < bar_min || mel[i].bar > bar_max) continue;
        double at = t0 + mel[i].bar * BAR_BEATS + mel[i].step * STEP;
        int prev = (i > 0 && mel[i].bar == mel[i - 1].bar) ? mel[i - 1].midi : mel[i].midi;
        m_squelch_lead(at, mel[i].len * STEP * 0.92, prev + trans, mel[i].midi + trans,
                       mel[i].vel * vel, pan, res);
    }
}

static void play_lead_theme(double t0, const MNote *mel, int n, int trans, float vel, float pan, float res)
{
    play_lead_theme_range(t0, mel, n, 0, 7, trans, vel, pan, res);
}

/* ==================== CONSTRUCTION DES 8 SECTIONS (160 MESURES DE 7/8 ≈ 3:25) ==================== */

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "visage.wav";
    set_bpm(BPM);
    rnd_seed(2015); /* année de « Your Face » ! */

    const int TOTAL_BARS = 160;
    double total_beats = TOTAL_BARS * BAR_BEATS; /* 560 temps ≈ 202.4 s */
    size_t song_end = beat_frame(total_beats) + (size_t)(3.8 * SR);
    size_t frames = song_end + SR;

    Buffer *buses[] = {
        &b_kick, &b_snare, &b_hats, &b_perc,
        &b_bass, &b_glass, &b_pluck, &b_lead, &b_acid, &b_pad, &b_brass, &b_spark
    };
    for (int i = 0; i < 12; i++) *buses[i] = buf_new(frames);

    double t = 0.0;

    /* ---- I. EXPOSITION (mesures 0..15, 0:00–0:20) : synthé de verre + micro-bruits mélodiques baladeurs ---- */
    play_pads_8bars(t, CHORDS_A, 0.52f, 920.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.84f, -0.14f, 0.36f, 0, 0);
    play_wandering_noises(t, 0.72f); /* bruits bizarres stéréo formant leur propre mélodie consonante ! */
    for (int b = 4; b < 8; b++) drum_whisper(t + b * BAR_BEATS, b, 0.42f + 0.10f * (b - 4));
    t += 8 * BAR_BEATS;

    play_pads_8bars(t, CHORDS_A, 0.62f, 1200.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.86f, -0.16f, 0.48f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.56f, 0.48f);
    play_wandering_noises(t, 0.58f);
    for (int b = 0; b < 8; b++) drum_whisper(t + b * BAR_BEATS, b, 0.74f);
    t += 8 * BAR_BEATS;

    /* ---- II. ÉCLOSION & RELAIS 1 (mesures 16..31, 0:20–0:40) : groove 7/8 puis passage de relais à ~0:30 ---- */
    /* Cycle 1 (0:20–0:30) : arrivée de la basse mélodique & du 1er groove 7/8 */
    play_pads_8bars(t, CHORDS_A, 0.68f, 1450.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.88f, -0.18f, 0.54f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.72f, 0.52f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.82f, 0.52f, 0);
        drum_groove_a(tb, b, 0.78f);
    }
    t += 8 * BAR_BEATS;

    /* Cycle 2 (0:30–0:40) — RELAIS « MISERICORDIAL » : le lead liquide prend le thème développé,
     * pendant que les touches de verre s'effacent en jeu épuré (sparse=1) pour lui laisser la place ! */
    play_pads_8bars(t, CHORDS_A, 0.72f, 1750.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.52f, -0.35f, 0.42f, 0, 1); /* s'efface en appuis doux ! */
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.66f, 0.56f);
    play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.84f, 0.14f, 0.60f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.86f, 0.75f, 1);
        drum_groove_a(tb, b, 0.86f);
        play_acid_bar(tb, b, 0.36f);
    }
    t += 8 * BAR_BEATS;

    /* ---- III. DÉVELOPPEMENT & CRESCENDO (mesures 32..55, 0:40–1:11) : dialogues d'instruments + batterie technique ---- */
    /* Cycle 1 : lead liquide développe THEME_A_DEV, touches de verre en halo sparse, batterie intricate */
    play_pads_8bars(t, CHORDS_A, 0.76f, 1950.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.48f, -0.40f, 0.55f, 0, 1);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.76f, 0.58f);
    play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.88f, 0.18f, 0.66f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.90f, 0.85f, 1);
        play_acid_bar(tb, b, 0.48f);
        drum_intricate(tb, b, 0.84f, 0);
    }
    t += 8 * BAR_BEATS;

    /* Cycle 2 : RELAIS 2 — le pincé Buchla LPG passe devant sur THEME_A_DEV (le lead lui laisse 4 mesures puis répond) */
    play_pads_8bars(t, CHORDS_A, 0.80f, 2200.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.50f, -0.42f, 0.62f, 0, 1);
    play_counter_pluck(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.96f, 0.28f); /* Buchla LPG en soliste ! */
    play_lead_theme_range(t, THEME_A_DEV, N_THEME_A_DEV, 4, 7, 0, 0.84f, 0.25f, 0.70f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.92f, 0.92f, 1);
        play_acid_bar(tb, b + 2, 0.56f);
        drum_intricate(tb, b, 0.90f, 0);
    }
    t += 8 * BAR_BEATS;

    /* Cycle 3 : 1er sommet crescendo — touches de verre à l'octave haute + lead + cuivres analogiques */
    play_pads_8bars(t, CHORDS_A, 0.84f, 2500.0f);
    play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 12, 0.64f, -0.34f, 0.82f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.82f, 0.62f);
    play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.90f, 0.22f, 0.72f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.94f, 1.00f, 1);
        play_acid_bar(tb, b + 4, 0.60f);
        drum_intricate(tb, b, 0.96f, 1);
        for (int k = 0; k < 2; k++)
            m_detuned_brass(tb, BAR_BEATS * 0.90, CHORDS_A[b][k] + 12, 0.54f, k ? 0.50f : -0.50f);
    }
    t += 8 * BAR_BEATS;

    /* ---- IV. DÉSTRUCTURATION (mesures 56..79, 1:11–1:41) : canon décalé, bruits mélodiques, inversion consonante ---- */
    /* Cycle 1 : le thème A entre en canon décalé de 3 doubles-croches à droite + bruits baladeurs ! */
    play_pads_8bars(t, CHORDS_A, 0.58f, 1250.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.82f, -0.55f, 0.62f, 0, 0);
    play_theme_glass(t, THEME_A, N_THEME_A, 12, 0.54f, 0.58f, 0.82f, 3, 0); /* canon décalé en 7/8 ! */
    play_wandering_noises(t, 0.68f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        drum_deconstruct(tb, b, 0.84f);
        if (b % 2 == 0) play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.74f, 0.48f, 0);
    }
    t += 8 * BAR_BEATS;

    /* Cycle 2 : fragmentation & inversion mélodique STRICTEMENT CONSONANTE (snap_fsharp_minor) */
    for (int i = 0; i < N_THEME_A; i++) {
        int inv = snap_fsharp_minor(73 + (73 - THEME_A[i].midi));
        double at = t + THEME_A[i].bar * BAR_BEATS + THEME_A[i].step * STEP;
        if (i % 2 == 0)
            m_pluck_kalimba(at, THEME_A[i].len * STEP * 0.65, inv, 0.86f, -0.45f);
        else
            m_glass_keys(at + STEP, THEME_A[i].len * STEP * 0.55, THEME_A[i].midi, 0.78f, 0.45f, 0.75f);
        m_sparkle(at + 2 * STEP, THEME_A[i].midi + 12, 0.52f, (i & 1) ? -0.65f : 0.65f);
    }
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        drum_deconstruct(tb, b + 1, 0.80f);
        play_acid_bar(tb, b + 5, 0.54f);
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.80f, 0.66f, 1);
    }
    t += 8 * BAR_BEATS;

    /* Cycle 3 : décantation progressive — les instruments s'effacent vers l'océan calme */
    play_pads_8bars(t, CHORDS_A, 0.66f, 1100.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.72f, 0.0f, 0.32f, 0, 0);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        float fade = 1.0f - (float)b / 8.0f;
        if (b < 6) drum_whisper(tb, b, 0.68f * fade);
        if (b < 4) play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.68f * fade, 0.32f, 0);
        m_sparkle(tb + 4 * STEP, CHORDS_A[b][3] + 12, 0.60f, (b & 1) ? -0.5f : 0.5f);
    }
    t += 8 * BAR_BEATS;

    /* ---- V. ACCALMIE — OCÉAN DE VERRE (mesures 80..95, 1:41–2:02) : sans batterie, La majeur ! ---- */
    for (int rep = 0; rep < 2; rep++) {
        play_pads_8bars(t, CHORDS_B, 0.80f, 1300.0f + 260.0f * rep);
        /* Sur rep=1, le lead liquide prend délicatement THEME_B et le verre s'efface en sparse ! */
        play_theme_glass(t, THEME_B, N_THEME_B, 0, rep == 0 ? 0.84f : 0.56f, -0.18f, 0.42f + 0.10f * rep, 0, rep);
        if (rep == 1) {
            play_lead_theme(t, THEME_B, N_THEME_B, 0, 0.68f, 0.22f, 0.46f);
            play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.44f, 0.55f);
        }
        for (int b = 0; b < 8; b++) {
            double tb = t + b * BAR_BEATS;
            if (rep == 1) /* pédale de basse profonde et soyeuse sur ROOTS_B avant la remontée */
                m_sub_rubber(tb, BAR_BEATS * 0.94, ROOTS_B[b], ROOTS_B[b], 0.44f, 0.14f);
            m_sparkle(tb + 0 * STEP, CHORDS_B[b][2] + 12, 0.62f, -0.60f);
            m_sparkle(tb + 8 * STEP, CHORDS_B[b][3] + 12, 0.68f,  0.60f);
            if (rep == 1) m_sparkle(tb + 11 * STEP, CHORDS_B[b][1] + 24, 0.45f, 0.0f);
        }
        t += 8 * BAR_BEATS;
    }

    /* ---- VI. DÉVELOPPEMENT & MONTÉE (mesures 96..119, 2:02–2:32) : empilement crescendo ---- */
    /* 1er cycle : retour du 7/8 en douceur + micro-bruits baladeurs + basse + contre-chant */
    play_pads_8bars(t, CHORDS_A, 0.70f, 1420.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.84f, -0.22f, 0.50f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.72f, 0.52f);
    play_wandering_noises(t, 0.54f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        drum_whisper(tb, b, 0.82f);
        if (b >= 4) drum_groove_a(tb, b, 0.60f + 0.08f * (b - 4));
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.76f + 0.02f * b, 0.52f, b >= 4);
    }
    t += 8 * BAR_BEATS;

    /* 2e cycle : Thème B au lead sur l'harmonie A, tandis que le verre joue sparse sur Thème A ! */
    play_pads_8bars(t, CHORDS_A, 0.78f, 1950.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.56f, -0.34f, 0.62f, 0, 1);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.82f, 0.58f);
    play_lead_theme(t, THEME_B, N_THEME_B, 0, 0.84f, 0.22f, 0.64f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.90f, 0.82f, 1);
        play_acid_bar(tb, b + 3, 0.54f);
        drum_intricate(tb, b, 0.88f, 0);
    }
    t += 8 * BAR_BEATS;

    /* 3e cycle : montée vers l'apogée — THEME_A_DEV + cuivres analogiques + batterie qui s'emballe */
    play_pads_8bars(t, CHORDS_A, 0.84f, 2400.0f);
    play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.62f, -0.36f, 0.76f, 0, 1);
    play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 12, 0.56f, 0.42f, 0.86f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.86f, 0.62f);
    play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.88f, 0.16f, 0.72f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.95f, 0.95f, 1);
        play_acid_bar(tb, b + 6, 0.62f);
        drum_intricate(tb, b, 0.96f, 1);
        for (int k = 0; k < 3; k++)
            m_detuned_brass(tb, BAR_BEATS * 0.92, CHORDS_A[b][k] + 12, 0.45f + 0.04f * b, -0.55f + 0.55f * k);
    }
    t += 8 * BAR_BEATS;

    /* ---- VII. APOGÉE — SYNTHÈSE POLYPHONIQUE (mesures 120..143, 2:32–3:03) ---- */
    for (int rep = 0; rep < 3; rep++) {
        play_pads_8bars(t, CHORDS_A, 0.90f, 2750.0f);
        if (rep == 0) {
            /* Sommet 1 : lead sur THEME_A_DEV + verre sparse & octave + Buchla contre-chant */
            play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.58f, -0.36f, 0.82f, 0, 1);
            play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 12, 0.64f, 0.38f, 0.90f, 0, 0);
            play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.92f, 0.14f, 0.74f);
        } else if (rep == 1) {
            /* Sommet 2 : synthèse des 2 thèmes — THEME_A au verre + THEME_B qui plane au lead ! */
            play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.88f, -0.34f, 0.85f, 0, 0);
            play_lead_theme(t, THEME_B, N_THEME_B, 0, 0.90f, 0.24f, 0.72f);
        } else {
            /* Sommet 3 : envolée finale à l'octave haute sur THEME_A_DEV */
            play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 0, 0.68f, -0.36f, 0.88f, 0, 1);
            play_theme_glass(t, THEME_A_DEV, N_THEME_A_DEV, 12, 0.68f, 0.38f, 0.94f, 0, 0);
            play_lead_theme(t, THEME_A_DEV, N_THEME_A_DEV, 12, 0.84f, 0.10f, 0.78f);
        }
        play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.88f, 0.65f);
        for (int b = 0; b < 8; b++) {
            double tb = t + b * BAR_BEATS;
            play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 1.00f, 1.00f, 1);
            play_acid_bar(tb, b + rep * 3, 0.66f);
            drum_intricate(tb, b, 1.02f, 1);
            for (int k = 0; k < 3; k++)
                m_detuned_brass(tb, BAR_BEATS * 0.94, CHORDS_A[b][k] + 12, 0.72f, -0.60f + 0.60f * k);
            m_sparkle(tb + 4 * STEP, CHORDS_A[b][3] + 24, 0.58f, (b & 1) ? -0.70f : 0.70f);
        }
        t += 8 * BAR_BEATS;
    }

    /* ---- VIII. ÉPILOGUE — VERSION DE VERRE (mesures 144..159, 3:03–3:25) ---- */
    /* Les percussions s'effacent couche par couche, laissant la mélodie pure dans la lumière */
    play_pads_8bars(t, CHORDS_A, 0.74f, 1400.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.86f, -0.15f, 0.50f, 0, 0);
    play_counter_pluck(t, COUNTER_A, N_COUNTER_A, 0, 0.56f, 0.45f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        if (b < 4) drum_groove_a(tb, b, 0.62f * (1.0f - 0.18f * b));
        else drum_whisper(tb, b, 0.52f * (1.0f - 0.18f * (b - 4)));
        if (b < 6) play_bass_bar(tb, ROOTS_A[b], ROOTS_A[(b + 1) % 8], 0.72f * (1.0f - 0.12f * b), 0.32f, 0);
        m_sparkle(tb + 8 * STEP, CHORDS_A[b][3] + 12, 0.55f, (b & 1) ? -0.5f : 0.5f);
    }
    t += 8 * BAR_BEATS;

    /* 8 dernières mesures : Glass Version pure sans batterie + derniers bruits baladeurs doux */
    play_pads_8bars(t, CHORDS_A, 0.66f, 1020.0f);
    play_theme_glass(t, THEME_A, N_THEME_A, 0, 0.78f, 0.0f, 0.32f, 0, 0);
    play_wandering_noises(t, 0.42f);
    for (int b = 0; b < 8; b++) {
        double tb = t + b * BAR_BEATS;
        m_sparkle(tb + 4 * STEP, CHORDS_A[b][2] + 12, 0.50f * (1.0f - 0.08f * b), -0.45f);
        m_sparkle(tb + 11 * STEP, CHORDS_A[b][3] + 12, 0.45f * (1.0f - 0.08f * b), 0.45f);
    }
    /* Accord final suspendu F#m9 + un dernier ressort cristallin & une bulle lointaine */
    t += 8 * BAR_BEATS;
    m_glass_keys(t, 6.0, 73, 0.75f, -0.25f, 0.25f);
    m_glass_keys(t, 6.0, 78, 0.70f,  0.25f, 0.25f);
    m_glass_keys(t, 6.0, 80, 0.60f,  0.00f, 0.30f);
    for (int k = 0; k < 4; k++)
        m_warm_pad(t, 5.5, CHORDS_A[0][k], 0.60f, -0.6f + 0.4f * k, 900.0f);
    p_spring(t + 1.4, 0.36f, 73, -0.25f);
    p_bubble(t + 2.2, 0.34f, 80,  0.30f, -0.20f);

    /* ==================== MIXAGE FIN & DYNAMIQUE CONCERT ==================== */
    Buffer master = buf_new(frames), send_short = buf_new(frames), send_hall = buf_new(frames);
    fprintf(stderr, "visage (7/8, 166 BPM, %d mesures) — pistes :\n", TOTAL_BARS);

    buf_mix(&master, &b_kick, 0.84f);

    fx_highpass(&b_snare, 130.0f);
    buf_mix(&master, &b_snare, 0.85f);
    buf_mix(&send_short, &b_snare, 0.22f);

    fx_highpass(&b_hats, 1800.0f);
    buf_mix(&master, &b_hats, 0.62f);
    buf_mix(&send_short, &b_hats, 0.16f);

    fx_delay(&b_perc, beat_sec(0.75), beat_sec(1.0), 0.30f, 0.24f, 4400.0f);
    buf_mix(&master, &b_perc, 0.84f);
    buf_mix(&send_short, &b_perc, 0.32f);

    fx_duck(&b_bass, kick_beats, n_kicks, 0.35f, 0.075);
    buf_mix(&master, &b_bass, 0.68f);

    fx_delay(&b_glass, beat_sec(0.75), beat_sec(1.25), 0.34f, 0.26f, 4800.0f);
    buf_mix(&master, &b_glass, 0.94f);
    buf_mix(&send_hall, &b_glass, 0.48f);

    fx_delay(&b_pluck, beat_sec(0.5), beat_sec(0.75), 0.30f, 0.24f, 3800.0f);
    buf_mix(&master, &b_pluck, 0.86f);
    buf_mix(&send_short, &b_pluck, 0.28f);

    fx_delay(&b_lead, beat_sec(0.75), beat_sec(1.0), 0.36f, 0.30f, 3600.0f);
    buf_mix(&master, &b_lead, 0.84f);
    buf_mix(&send_hall, &b_lead, 0.40f);

    fx_highpass(&b_acid, 220.0f);
    fx_delay(&b_acid, beat_sec(0.5), beat_sec(0.75), 0.28f, 0.22f, 4000.0f);
    buf_mix(&master, &b_acid, 0.52f);
    buf_mix(&send_short, &b_acid, 0.14f);

    fx_highpass(&b_pad, 130.0f);
    buf_mix(&master, &b_pad, 0.82f);
    buf_mix(&send_hall, &b_pad, 0.65f);

    fx_highpass(&b_brass, 160.0f);
    buf_mix(&master, &b_brass, 0.72f);
    buf_mix(&send_hall, &b_brass, 0.48f);

    fx_delay(&b_spark, beat_sec(1.0), beat_sec(1.5), 0.46f, 0.42f, 6500.0f);
    buf_mix(&master, &b_spark, 0.86f);
    buf_mix(&send_hall, &b_spark, 0.70f);

    /* Deux espaces complémentaires : pièce serrée pour les drums/percs, grand hall soyeux pour les synthés */
    Buffer wet_s = buf_new(frames), wet_h = buf_new(frames);
    fx_highpass(&send_short, 280.0f);
    fx_hall(&send_short, &wet_s, 0.75f, 5800.0f, 101);
    buf_mix(&master, &wet_s, 0.26f);

    fx_highpass(&send_hall, 220.0f);
    fx_hall(&send_hall, &wet_h, 2.85f, 4800.0f, 2015);
    buf_mix(&master, &wet_h, 0.34f);

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(2.4 * SR), song_end);
    /* Mastering respectueux de la dynamique (laisse respirer les moments calmes et claquer les sommets) */
    fx_master(&master, 0.16f, 0.95f);

    fprintf(stderr, "  master    rms %.4f  peak %.3f  durée %.1f s\n",
            buf_rms(&master), buf_peak(&master), (double)song_end / SR);

    int rc = wav_write(out, &master);
    for (int i = 0; i < 12; i++) buf_free(buses[i]);
    buf_free(&master); buf_free(&send_short); buf_free(&send_hall);
    buf_free(&wet_s); buf_free(&wet_h);
    return rc;
}
