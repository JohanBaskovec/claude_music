/*
 * flute.c — lecteur de partition texte et modèle de flûte traversière.
 *
 * Le modèle est "spectral" : on reconstruit ce qu'on mesure sur une vraie flûte.
 *  - Un son presque sinusoïdal, dont les harmoniques dépendent du registre
 *    (grave riche et voilé, aigu presque pur) et de la pression du souffle.
 *  - Du bruit de souffle : turbulence filtrée autour de la note et de son octave,
 *    modulée par l'oscillation du jet, plus un souffle large et doux.
 *  - Le coup de langue : la pression tombe puis remonte, avec un petit "t" bruité.
 *  - Les liaisons : la hauteur glisse en quelques millisecondes, sans réattaque.
 *  - Le vibrato, surtout d'intensité, n'arrive que sur les notes longues.
 *  - Les trilles commencent sur la note supérieure et accélèrent.
 *  - Les inspirations sont audibles dans les silences.
 */
#include "synth.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================= Partition ================= */

void score_init(ScoreState *st, double bpm, double start_sec)
{
    memset(st, 0, sizeof *st);
    st->bpm = bpm;
    st->sec = start_sec;
    st->dur = 0.25;
    st->stretch = 1.0;
    st->dyn = 0.6f;
    st->bar = 1;
}

static int is_on(double pos, double grid)
{
    double r = fmod(pos, grid);
    return r < 1e-6 || grid - r < 1e-6;
}

int flute_parse(const char *score, ScoreState *st, float dyn_scale, FluteNote *out, int n, int max)
{
    static const int semis[7] = { 9, 11, 0, 2, 4, 5, 7 }; /* a b c d e f g */
    char *copy = strdup(score);
    for (char *tok = strtok(copy, " \t\n"); tok; tok = strtok(NULL, " \t\n")) {
        if (tok[0] == '@') { st->dyn = (float)atof(tok + 1); continue; }
        if (tok[0] == '*') { st->stretch = atof(tok + 1); continue; }
        if (tok[0] == '|') {
            if (!is_on(st->pos, 4.0))
                fprintf(stderr, "partition : mesure %d incomplète (position %.3f noires)\n", st->bar, st->pos);
            st->bar++;
            continue;
        }

        const char *c = tok;
        int slur_start = 0, breath = 0, slur_end = 0, trill = 0, fermata = 0;
        while (*c == '(' || *c == '!') {
            if (*c == '(') slur_start = 1;
            if (*c == '!') breath = 1;
            c++;
        }
        char letter = (char)tolower((unsigned char)*c++);
        int rest = letter == 'r';
        double midi = 0.0;
        if (!rest) {
            if (letter < 'a' || letter > 'g') {
                fprintf(stderr, "partition : jeton inconnu '%s'\n", tok);
                continue;
            }
            int acc = 0;
            if (*c == '#') { acc = 1; c++; }
            else if (*c == 'b' && isdigit((unsigned char)c[1])) { acc = -1; c++; }
            int octave = *c++ - '0';
            midi = 12 * (octave + 1) + semis[letter - 'a'] + acc;
        }
        if (*c == ':') {
            c++;
            long d = strtol(c, (char **)&c, 10);
            st->dur = 4.0 / (double)d;
            if (*c == '.') { st->dur *= 1.5; c++; }
        }
        for (; *c; c++) {
            if (*c == '~') trill = 2;
            else if (*c == '%') trill = 1;
            else if (*c == '^') fermata = 1;
            else if (*c == ')') slur_end = 1;
        }

        /* rubato : on appuie un peu les temps, beaucoup le premier de la mesure */
        int on_bar = is_on(st->pos, 4.0), on_beat = is_on(st->pos, 1.0);
        double agogic = on_bar ? 1.035 : on_beat ? 1.012 : 0.994;
        double nominal = st->dur * 60.0 / st->bpm * st->stretch * agogic;
        if (fermata) nominal *= 1.8;
        if (breath) st->sec += 0.24; /* le flûtiste "vole" du temps pour respirer */

        if (!rest && n < max) {
            FluteNote *fn = &out[n++];
            fn->start = st->sec + 0.003 * rnd();
            fn->dur = nominal;
            fn->midi = midi;
            fn->dyn = st->dyn * dyn_scale * (on_bar ? 1.06f : on_beat ? 1.03f : 1.0f);
            fn->slur = st->in_slur && !breath;
            fn->trill = trill;
            if (slur_start) st->in_slur = 1;
            if (slur_end) st->in_slur = 0;
        } else {
            st->in_slur = 0;
        }
        st->sec += nominal;
        st->pos += st->dur;
    }
    free(copy);
    return n;
}

/* Durées réellement jouées : legato dans les liaisons, petit silence de langue sinon. */
void flute_articulate(FluteNote *notes, int n)
{
    for (int i = 0; i < n; i++) {
        FluteNote *a = &notes[i];
        double nominal_end = a->start + a->dur;
        if (i + 1 < n && notes[i + 1].slur && notes[i + 1].start - nominal_end < 0.02) {
            a->dur = notes[i + 1].start - a->start;
        } else {
            double gap = fmin(0.032, 0.25 * a->dur);
            a->dur -= gap;
        }
    }
}

/* ================= Synthèse ================= */

#define MAX_H 18

static double one_pole(double tau) { return 1.0 - exp(-1.0 / (tau * SR)); }

void flute_render(Buffer *b, const FluteNote *notes, int n)
{
    if (n == 0) return;
    size_t len = (size_t)((notes[n - 1].start + notes[n - 1].dur + 1.0) * SR);
    if (len > b->len) len = b->len;

    double ph = 0.0, m = notes[0].midi, P = 0.0, trill_ph = 0.0;
    double chiff = 0.0, blip = 0.0;
    double drift_f = 0.0, drift_p = 0.0, df_state = 0.0, dp_state = 0.0;
    double amp[MAX_H + 1] = { 0 };
    int H = 1;
    SVF nz1 = { 0 }, nz2 = { 0 }, hs1 = { 0 }, hs2 = { 0 }, ch = { 0 }, inh1 = { 0 }, inh2 = { 0 };
    int cur = -1;
    const double a_up = one_pole(0.016), a_down = one_pole(0.009);
    const double a_drift = one_pole(0.6);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        /* nouvelle note ? */
        while (cur + 1 < n && t >= notes[cur + 1].start) {
            cur++;
            trill_ph = 0.0;
            if (notes[cur].slur) {
                blip = 1.0;
            } else {
                chiff = 1.0;
                if (P < 0.15) m = notes[cur].midi - 0.15; /* attaque légèrement par en dessous */
            }
        }

        const FluteNote *nt = cur >= 0 ? &notes[cur] : NULL;
        int sounding = nt && t < nt->start + nt->dur;

        /* dérives lentes : aucune vraie note n'est parfaitement stable */
        df_state += a_drift * (rnd() - df_state);
        dp_state += a_drift * (rnd() - dp_state);
        drift_f = df_state * 0.9;
        drift_p = dp_state * 0.9;

        double target_m = nt ? nt->midi : m;
        double target_p = 0.0;
        if (nt && sounding) {
            double tn = t - nt->start;
            double vib = 0.0;
            if (nt->trill) {
                double x = tn / nt->dur;
                if (x < 0.78) {
                    trill_ph += (7.5 + 6.0 * x / 0.78) / SR;
                    if (((int)trill_ph) % 2 == 0) target_m = nt->midi + nt->trill;
                }
            } else if (nt->dur > 0.42) {
                double depth = fmin(fmax((tn - 0.22) / 0.5, 0.0), 1.0);
                vib = depth * sin(2.0 * PI * 5.0 * t);
            }
            /* registre : une flûte sonne naturellement plus fort dans l'aigu */
            double reg = 0.82 + 0.3 * (nt->midi - 62.0) / 24.0;
            target_p = nt->dyn * reg * (1.0 + 0.065 * vib + 0.03 * drift_p);
            target_m += 0.04 * vib + 0.04 * drift_f;
        }

        /* hauteur : glissé de doigté rapide ; pression : langue/souffle */
        m += (target_m - m) * one_pole(nt && nt->trill ? 0.0025 : 0.006);
        P += (target_p - P) * (target_p > P ? a_up : a_down);
        blip *= 1.0 - one_pole(0.012);
        chiff *= 1.0 - one_pole(0.011);
        double Pe = P * (1.0 - 0.12 * blip);
        if (Pe < 0.0) Pe = 0.0;

        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);

        /* spectre : recalculé tous les 32 échantillons */
        if ((i & 31) == 0) {
            double slope = 0.62 + (m - 62.0) * 0.048 - 0.9 * (Pe - 0.55);
            if (slope < 0.3) slope = 0.3;
            if (slope > 2.6) slope = 2.6;
            H = (int)(14000.0 / f);
            if (H > MAX_H) H = MAX_H;
            if (H < 1) H = 1;
            for (int k = 1; k <= H; k++) amp[k] = exp(-(k - 1) * slope);
            /* le grave de la flûte a une octave (H2) très présente */
            if (H >= 2) amp[2] *= 1.0 + 0.6 * fmax(0.0, (70.0 - m) / 8.0);
        }

        double tone = 0.0;
        for (int k = 1; k <= H; k++) tone += amp[k] * sin(2.0 * PI * fmod(k * ph, 1.0));
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        /* souffle */
        float w = rnd();
        double jet = 0.65 + 0.35 * sin(2.0 * PI * ph);
        double pn = svf(&nz1, w, (float)f, 0.93f).bp * 0.14 + svf(&nz2, w, (float)(2.0 * f), 0.9f).bp * 0.12;
        double hiss = svf(&hs2, svf(&hs1, w, 2500.0f, 0.1f).hp, 9000.0f, 0.1f).lp;
        double air = (pn * 0.55 + hiss * 0.035) * jet * Pe;
        double t_cons = svf(&ch, w, 2800.0f, 0.35f).bp * chiff * 0.22 * (nt ? nt->dyn : 0.5);
        double slur_noise = hiss * blip * 0.02;

        /* inspiration dans les silences assez longs */
        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            if (ge - gs > 0.15) {
                double w0 = fmax(gs + 0.015, ge - 0.42), w1 = ge - 0.03;
                if (t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = sin(PI * x) * (0.6 + 0.4 * x);
                    inhale = (svf(&inh1, w, 1300.0f, 0.25f).bp * 0.8 + svf(&inh2, w, 4500.0f, 0.1f).hp * 0.3) * e * 0.05;
                }
            }
        }

        double out = pow(Pe, 1.35) * tone * 0.42 + air + t_cons + slur_noise + inhale;
        buf_put(b, i, (float)out, (float)out);
    }
}
