/* instruments.c — batterie et synthés, tous synthétisés à partir de zéro. */
#include "synth.h"

#include <math.h>
#include <stdlib.h>

static void put_mono(Buffer *b, size_t i, float v, float pan)
{
    buf_put(b, i, v * pan_l(pan), v * pan_r(pan));
}

/* ================= Batterie ================= */

/* Kick : sinus dont la hauteur chute très vite + petit "clic" de bruit. */
void drum_kick(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.6 * SR);
    double ph = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = 46.0 + 150.0 * exp(-t * 32.0);
        float amp = (float)exp(-t * 5.5);
        if (t < 0.0015) amp *= (float)(t / 0.0015);
        float v = sinf((float)(2.0 * PI * ph)) * amp;
        v += rnd() * 0.2f * expf((float)(-t * 350.0));
        v = tanhf(v * 1.7f) * vel;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        put_mono(b, s0 + i, v, 0.0f);
    }
}

/* Snare : corps sinusoïdal + bruit filtré passe-haut. */
void drum_snare(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.45 * SR);
    SVF hp = { 0 };
    double ph = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float tone = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 22.0)) * 0.55f;
        ph += (175.0 + 70.0 * exp(-t * 45.0)) / SR;
        float nz = svf(&hp, rnd(), 1600.0f, 0.2f).hp * expf((float)(-t * 13.0)) * 0.85f;
        float v = tanhf((tone + nz) * 1.3f) * vel;
        if (t < 0.001) v *= (float)(t / 0.001);
        put_mono(b, s0 + i, v, 0.0f);
    }
}

/* Clap : trois micro-impulsions de bruit puis une queue, en bande-passante. */
void drum_clap(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.35 * SR);
    SVF fl = { 0 }, fr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double env = 0.0;
        for (int k = 0; k < 3; k++) {
            double tk = t - k * 0.011;
            if (tk >= 0.0) env += exp(-tk * 180.0);
        }
        if (t > 0.022) env += 0.6 * exp(-(t - 0.022) * 16.0);
        float l = svf(&fl, rnd(), 1300.0f, 0.45f).bp;
        float r = svf(&fr, rnd(), 1300.0f, 0.45f).bp;
        buf_put(b, s0 + i, l * (float)env * vel * 1.4f, r * (float)env * vel * 1.4f);
    }
}

/* Charleston : bruit filtré très aigu, court (fermée) ou long (ouverte). */
void drum_hat(Buffer *b, double beat, float vel, int open, float pan)
{
    size_t s0 = beat_frame(beat);
    double dur = open ? 0.55 : 0.09, dec = open ? 8.0 : 55.0;
    size_t n = (size_t)(dur * SR);
    SVF s1 = { 0 }, s2 = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float x = rnd();
        float hp = svf(&s1, x, 7000.0f, 0.3f).hp;
        float bp = svf(&s2, hp, 10500.0f, 0.5f).bp;
        float env = expf((float)(-t * dec));
        if (open && t > dur - 0.05) env *= (float)((dur - t) / 0.05);
        put_mono(b, s0 + i, (hp * 0.45f + bp) * env * vel * 0.5f, pan);
    }
}

/* Crash : longue nappe de bruit aigu, décorrélée gauche/droite. */
void fx_crash(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(3.5 * SR);
    SVF fl = { 0 }, fr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = expf((float)(-t * 1.4));
        if (t < 0.002) env *= (float)(t / 0.002);
        float l = svf(&fl, rnd(), 4500.0f, 0.2f).hp;
        float r = svf(&fr, rnd(), 4500.0f, 0.2f).hp;
        buf_put(b, s0 + i, l * env * vel * 0.5f, r * env * vel * 0.5f);
    }
}

/* Riser : bruit en bande-passante dont la fréquence et le volume montent. */
void fx_riser(Buffer *b, double beat, double dur, float vel)
{
    size_t s0 = beat_frame(beat);
    double T = beat_sec(dur);
    size_t n = (size_t)(T * SR);
    SVF fl = { 0 }, fr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double x = (double)i / (double)n;
        float cut = (float)(250.0 * pow(9000.0 / 250.0, x));
        float amp = (float)(x * x) * vel;
        float l = svf(&fl, rnd(), cut, 0.6f).bp;
        float r = svf(&fr, rnd(), cut * 1.07f, 0.6f).bp;
        buf_put(b, s0 + i, l * amp, r * amp);
    }
}

/* ================= Synthés ================= */

/* Basse : dent de scie filtrée (enveloppe de filtre) + sinus pour le bas. */
void syn_bass(Buffer *b, double beat, double dur, int midi, float vel)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.06;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), p1 = 0.0, p2 = 0.0;
    SVF s = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = adsr(t, hold, 0.004, 0.15, 0.75, rel);
        float saw = osc_saw(&p1, f);
        float sub = osc_sine(&p2, f);
        float cut = (float)(140.0 + 2000.0 * vel * exp(-t * 11.0));
        float lp = svf(&s, saw, cut, 0.35f).lp;
        float v = tanhf((lp * 0.75f + sub * 0.65f) * 1.4f) * env * vel * 0.8f;
        put_mono(b, s0 + i, v, 0.0f);
    }
}

/* Nappe : 5 dents de scie désaccordées étalées en stéréo, filtrées, attaque lente. */
void syn_pad(Buffer *b, double beat, double dur, int midi, float vel, float bright)
{
    enum { V = 5 };
    static const double det[V] = { -0.12, -0.05, 0.0, 0.05, 0.12 }; /* demi-tons */
    static const float pn[V] = { -0.9f, -0.45f, 0.0f, 0.45f, 0.9f };
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 1.8;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), fr[V], ph[V];
    for (int k = 0; k < V; k++) {
        fr[k] = f * pow(2.0, det[k] / 12.0);
        ph[k] = (rnd() + 1.0) * 0.5;
    }
    SVF fl = { 0 }, frr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = adsr(t, hold, 0.9, 1.2, 0.75, rel);
        float L = 0.0f, R = 0.0f;
        for (int k = 0; k < V; k++) {
            float s = osc_saw(&ph[k], fr[k]);
            L += s * pan_l(pn[k]);
            R += s * pan_r(pn[k]);
        }
        float lfo = sinf((float)(2.0 * PI * 0.13 * t + midi));
        float cut = bright * (1.0f + 0.25f * lfo) + bright * 0.4f * env;
        float g = env * vel * 0.11f;
        buf_put(b, s0 + i, svf(&fl, L, cut, 0.15f).lp * g, svf(&frr, R, cut, 0.15f).lp * g);
    }
}

/* Cloche FM : porteuse sinus modulée par un sinus à 2x, indice décroissant. */
void syn_bell(Buffer *b, double beat, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(1.6 * SR);
    double f = mtof(midi), pc = 0.0, pm = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double idx = 2.2 * exp(-t * 7.0) + 0.25;
        double m = sin(2.0 * PI * pm) * idx;
        float c = (float)sin(2.0 * PI * pc + m);
        pc += f / SR;
        pm += f * 2.0 / SR;
        if (pc >= 1.0) pc -= 1.0;
        if (pm >= 1.0) pm -= 1.0;
        float amp = expf((float)(-t * 3.5));
        if (t < 0.003) amp *= (float)(t / 0.003);
        if (t > 1.5) amp *= (float)((1.6 - t) / 0.1);
        put_mono(b, s0 + i, c * amp * vel * 0.45f, pan);
    }
}

/* Lead : scie + carré à largeur modulée, vibrato différé, filtre enveloppé. */
void syn_lead(Buffer *b, double beat, double dur, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.3;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), p1 = 0.0, p2 = 0.37;
    SVF s = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double vd = t > 0.18 ? fmin((t - 0.18) / 0.3, 1.0) : 0.0;
        double vib = vd * 0.2 * sin(2.0 * PI * 5.5 * t);
        double ff = f * pow(2.0, vib / 12.0);
        float a = osc_saw(&p1, ff * 1.003);
        float p = osc_pulse(&p2, ff * 0.997, 0.5 + 0.15 * sin(2.0 * PI * 0.7 * t));
        float env = adsr(t, hold, 0.012, 0.3, 0.7, rel);
        float cut = (float)(900.0 + 2800.0 * exp(-t * 4.0) + 1200.0 * env);
        float v = svf(&s, (a + p) * 0.5f, cut, 0.25f).lp * env * vel * 0.5f;
        put_mono(b, s0 + i, v, pan);
    }
}

/* Pluck : synthèse Karplus-Strong (corde pincée), accord fin par passe-tout. */
void syn_pluck(Buffer *b, double beat, int midi, float vel, float pan)
{
    size_t s0 = beat_frame(beat), n = (size_t)(2.5 * SR);
    double period = SR / mtof(midi);
    int N = (int)floor(period - 0.5);
    if (N < 2) N = 2;
    double d = period - 0.5 - N;
    float C = (float)((1.0 - d) / (1.0 + d));
    float *line = malloc(sizeof(float) * (size_t)N);
    float lp = 0.0f;
    for (int k = 0; k < N; k++) {
        lp += 0.5f * (rnd() - lp);
        line[k] = lp * vel;
    }
    int idx = 0;
    float ax = 0.0f, ay = 0.0f;
    for (size_t i = 0; i < n; i++) {
        float x = line[idx];
        float avg = 0.5f * (x + line[(idx + 1) % N]) * 0.997f;
        float y = C * avg + ax - C * ay;
        ax = avg;
        ay = y;
        line[idx] = y;
        if (++idx >= N) idx = 0;
        float fade = i > n - 2205 ? (float)(n - i) / 2205.0f : 1.0f;
        put_mono(b, s0 + i, x * fade * 1.4f, pan);
    }
    free(line);
}

/* ================= Kit "breakbeat" et sons durs ================= */

/* Kick de batterie acoustique : court, rond, avec le clic de la batte. */
void drum_bkick(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.35 * SR);
    double ph = 0.0;
    SVF hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = 58.0 + 110.0 * exp(-t * 45.0);
        float body = sinf((float)(2.0 * PI * ph)) * expf((float)(-t * 13.0));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        float click = svf(&hp, rnd(), 3000.0f, 0.2f).hp * expf((float)(-t * 220.0)) * 0.5f;
        float v = tanhf((body + click) * 1.5f) * vel;
        if (t < 0.0008) v *= (float)(t / 0.0008);
        put_mono(b, s0 + i, v, 0.0f);
    }
}

/* Caisse claire de batterie : deux modes de fût accordés + timbre en bruit. */
void drum_bsnare(Buffer *b, double beat, float vel, float tune)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.5 * SR);
    double p1 = 0.0, p2 = 0.0;
    SVF hp = { 0 }, bp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float m1 = sinf((float)(2.0 * PI * p1)) * expf((float)(-t * 18.0));
        float m2 = sinf((float)(2.0 * PI * p2)) * expf((float)(-t * 30.0)) * 0.45f;
        p1 += tune * (1.0 + 0.3 * exp(-t * 60.0)) / SR;
        p2 += tune * 1.71 / SR;
        float x = rnd();
        float wires = svf(&hp, x, 2200.0f, 0.15f).hp;
        float crack = svf(&bp, x, 5200.0f, 0.4f).bp;
        float nz = (wires * expf((float)(-t * 15.0)) + crack * expf((float)(-t * 40.0))) * 0.9f;
        float v = tanhf((m1 * 0.7f + m2 + nz) * 1.6f) * vel;
        if (t < 0.0005) v *= (float)(t / 0.0005);
        put_mono(b, s0 + i, v, 0.0f);
    }
}

/* Ride : 6 oscillateurs carrés inharmoniques (méthode des boîtes à rythmes). */
void drum_ride(Buffer *b, double beat, float vel, float pan)
{
    static const double fr[6] = { 348.0, 517.0, 628.0, 888.0, 918.0, 1360.0 };
    size_t s0 = beat_frame(beat), n = (size_t)(1.2 * SR);
    double ph[6] = { 0 };
    SVF bp = { 0 }, hp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float x = 0.0f;
        for (int k = 0; k < 6; k++) x += osc_pulse(&ph[k], fr[k], 0.5);
        float y = svf(&bp, x, 8500.0f, 0.3f).bp;
        y = svf(&hp, y, 5500.0f, 0.2f).hp;
        float env = expf((float)(-t * 4.0)) * 0.8f + expf((float)(-t * 60.0)) * 0.6f;
        if (t > 1.1) env *= (float)((1.2 - t) / 0.1);
        put_mono(b, s0 + i, y * env * vel * 0.18f, pan);
    }
}

/* Kick gabber : sinus à forte chute de hauteur, écrasé dans une tanh très dure. */
void drum_gabber(Buffer *b, double beat, float vel)
{
    size_t s0 = beat_frame(beat), n = (size_t)(0.5 * SR);
    double ph = 0.0;
    SVF lp = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double f = 55.0 + 300.0 * exp(-t * 26.0);
        float amp = t < 0.28 ? 1.0f : expf((float)(-(t - 0.28) * 18.0));
        float v = sinf((float)(2.0 * PI * ph)) * amp;
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;
        v = tanhf(v * 9.0f);
        v = svf(&lp, v, 3500.0f, 0.1f).lp;
        v += rnd() * expf((float)(-t * 300.0)) * 0.6f;
        if (t < 0.0005) v *= (float)(t / 0.0005);
        put_mono(b, s0 + i, v * vel * 0.8f, 0.0f);
    }
}

/* Reese : deux scies désaccordées qui "battent" + sous-basse, filtrées et saturées. */
void syn_reese(Buffer *b, double beat, double dur, int midi, float vel, float cutoff)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.08;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), pa = 0.0, pb = 0.5, ps = 0.0;
    double fa = f * pow(2.0, 0.14 / 12.0), fb = f * pow(2.0, -0.14 / 12.0);
    SVF fl = { 0 }, frr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = adsr(t, hold, 0.008, 0.1, 0.9, rel);
        float a = osc_saw(&pa, fa), c = osc_saw(&pb, fb);
        float sub = osc_sine(&ps, f);
        float cut = cutoff * (1.0f + 0.45f * sinf((float)(2.0 * PI * 0.7 * t)));
        float L = svf(&fl, a * 0.75f + c * 0.25f, cut, 0.35f).lp;
        float R = svf(&frr, a * 0.25f + c * 0.75f, cut, 0.35f).lp;
        L = tanhf((L * 1.2f + sub * 0.8f) * 2.5f);
        R = tanhf((R * 1.2f + sub * 0.8f) * 2.5f);
        float g = env * vel * 0.55f;
        buf_put(b, s0 + i, L * g, R * g);
    }
}

/* 808 : sinus avec chute de hauteur à l'attaque, longue tenue, saturation réglable. */
void syn_808(Buffer *b, double beat, double dur, int midi, float vel, float drive)
{
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.07;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), ph = 0.0;
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double ff = f * pow(2.0, 9.0 * exp(-t * 40.0) / 12.0);
        float env = adsr(t, hold, 0.002, 0.0, 1.0, rel) * expf((float)(-t * 0.7));
        float v = tanhf(osc_sine(&ph, ff) * drive) / tanhf(drive);
        put_mono(b, s0 + i, v * env * vel * 0.7f, 0.0f);
    }
}

/* Cordes : ensemble de 6 scies avec vibratos indépendants, attaque d'archet. */
void syn_strings(Buffer *b, double beat, double dur, int midi, float vel, float pan)
{
    enum { V = 6 };
    static const double det[V] = { -0.09, -0.05, -0.015, 0.015, 0.05, 0.09 };
    static const double vr[V] = { 4.7, 5.3, 5.9, 5.0, 5.6, 4.4 };
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.7;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), ph[V];
    float pl[V], pr[V];
    for (int k = 0; k < V; k++) {
        ph[k] = (rnd() + 1.0) * 0.5;
        float p = pan + 0.6f * (float)(k - 2.5) / 2.5f;
        if (p > 1.0f) p = 1.0f;
        if (p < -1.0f) p = -1.0f;
        pl[k] = pan_l(p);
        pr[k] = pan_r(p);
    }
    SVF fl = { 0 }, frr = { 0 }, hl = { 0 }, hr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        float env = adsr(t, hold, 0.22, 0.3, 0.85, rel);
        float L = 0.0f, R = 0.0f;
        for (int k = 0; k < V; k++) {
            double vib = 0.1 * sin(2.0 * PI * vr[k] * t + k);
            float s = osc_saw(&ph[k], f * pow(2.0, (det[k] + vib) / 12.0));
            L += s * pl[k];
            R += s * pr[k];
        }
        float cut = 1800.0f + 1600.0f * env;
        L = svf(&hl, svf(&fl, L, cut, 0.2f).lp, 250.0f, 0.1f).hp;
        R = svf(&hr, svf(&frr, R, cut, 0.2f).lp, 250.0f, 0.1f).hp;
        float g = env * vel * 0.14f;
        buf_put(b, s0 + i, L * g, R * g);
    }
}

/* Hoover : 7 impulsions à largeur modulée, très désaccordées, qui glissent vers la note. */
void syn_hoover(Buffer *b, double beat, double dur, int midi, float vel, float pan)
{
    enum { V = 7 };
    static const double det[V] = { -0.35, -0.22, -0.1, 0.0, 0.1, 0.22, 0.35 };
    size_t s0 = beat_frame(beat);
    double hold = beat_sec(dur), rel = 0.12;
    size_t n = (size_t)((hold + rel) * SR);
    double f = mtof(midi), ph[V], po = 0.0;
    for (int k = 0; k < V; k++) ph[k] = (rnd() + 1.0) * 0.5;
    SVF fl = { 0 }, frr = { 0 };
    for (size_t i = 0; i < n; i++) {
        double t = (double)i / SR;
        double bend = -2.5 * exp(-t * 14.0);
        float env = adsr(t, hold, 0.004, 0.25, 0.75, rel);
        double pw = 0.5 + 0.35 * sin(2.0 * PI * 3.0 * t);
        float L = 0.0f, R = 0.0f;
        for (int k = 0; k < V; k++) {
            float s = osc_pulse(&ph[k], f * pow(2.0, (det[k] + bend) / 12.0), pw);
            float p = (float)(k - 3) / 3.0f;
            L += s * pan_l(p);
            R += s * pan_r(p);
        }
        float sub = osc_saw(&po, f * 0.5 * pow(2.0, bend / 12.0)) * 0.8f;
        float cut = 1500.0f + 4500.0f * env;
        L = tanhf(svf(&fl, L + sub, cut, 0.3f).lp * 0.6f);
        R = tanhf(svf(&frr, R + sub, cut, 0.3f).lp * 0.6f);
        float g = env * vel * 0.45f;
        buf_put(b, s0 + i, L * g * pan_l(pan) * 1.414f, R * g * pan_r(pan) * 1.414f);
    }
}
