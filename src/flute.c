/*
 * flute.c — lecteur de partition texte et modèle de flûte traversière.
 *
 * Le modèle est "spectral" : on reconstruit ce qu'on mesure sur une vraie flûte.
 *  - Un son presque sinusoïdal, dont les harmoniques dépendent du registre
 *    (grave riche et voilé, aigu presque pur) et de la pression du souffle.
 *  - Chaque harmonique fluctue légèrement et indépendamment (rien n'est figé).
 *  - Du bruit de souffle : turbulence étroite autour des premiers harmoniques,
 *    plus un fond doux coupé dans l'aigu.
 *  - Le coup de langue : la pression baisse puis remonte, avec une bouffée d'air sourde.
 *  - Les liaisons : la hauteur glisse en quelques millisecondes, sans réattaque.
 *  - Le vibrato, surtout d'intensité et irrégulier, n'arrive que sur les notes longues.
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
            double gap = fmin(0.022, 0.2 * a->dur); /* coup de langue doux, "du" plutôt que "tu" */
            a->dur -= gap;
        }
    }
}

/* ================= Synthèse ================= */

#define MAX_H 18

static double one_pole(double tau) { return 1.0 - exp(-1.0 / (tau * SR)); }

/* Bruit "lent" : marche aléatoire lissée, centrée sur 0, amplitude ~±1. */
typedef struct { double s1, s2; } Wander;
static double wander(Wander *w, double a)
{
    w->s1 += a * (rnd() * 3.0 - w->s1);
    w->s2 += a * (w->s1 - w->s2);
    return w->s2;
}

void flute_render(Buffer *b, const FluteNote *notes, int n)
{
    if (n == 0) return;
    size_t len = (size_t)((notes[n - 1].start + notes[n - 1].dur + 1.0) * SR);
    if (len > b->len) len = b->len;

    double ph = 0.0, m = notes[0].midi, P = 0.0, trill_ph = 0.0;
    double puff = 0.0, puff_in = 0.0, blip = 0.0, vib_ph = 0.0;
    Wander w_pitch = { 0 }, w_press = { 0 }, w_vrate = { 0 }, w_vdepth = { 0 }, w_harm[MAX_H + 1];
    memset(w_harm, 0, sizeof w_harm);
    SVF nz1 = { 0 }, nz2 = { 0 }, nz3 = { 0 }, bb1 = { 0 }, bb2 = { 0 }, pf = { 0 }, inh1 = { 0 }, inh2 = { 0 };
    int cur = -1;
    const double a_up = one_pole(0.022), a_down = one_pole(0.013);
    const double a_slow = one_pole(0.35), a_harm = one_pole(0.12);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        while (cur + 1 < n && t >= notes[cur + 1].start) {
            cur++;
            trill_ph = 0.0;
            if (notes[cur].slur) {
                blip = 1.0;
            } else {
                puff = 1.0;
                puff_in = 0.0;
                if (P < 0.2) m = notes[cur].midi - 0.12; /* attaque à peine par en dessous */
            }
        }

        const FluteNote *nt = cur >= 0 ? &notes[cur] : NULL;
        int sounding = nt && t < nt->start + nt->dur;

        double drift_f = wander(&w_pitch, a_slow);
        double drift_p = wander(&w_press, a_slow);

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
                /* vibrato irrégulier, comme celui d'un humain : vitesse et ampleur qui flottent */
                double depth = fmin(fmax((tn - 0.25) / 0.6, 0.0), 1.0);
                depth *= 0.8 + 0.25 * wander(&w_vdepth, a_slow);
                vib_ph += (5.0 + 0.4 * wander(&w_vrate, a_slow)) / SR;
                vib = depth * sin(2.0 * PI * vib_ph);
            }
            double reg = 0.82 + 0.3 * (nt->midi - 62.0) / 24.0;
            target_p = nt->dyn * reg * (1.0 + 0.06 * vib + 0.025 * drift_p);
            target_m += 0.035 * vib + 0.03 * drift_f;
        }

        m += (target_m - m) * one_pole(nt && nt->trill ? 0.0025 : 0.006);
        P += (target_p - P) * (target_p > P ? a_up : a_down);
        blip *= 1.0 - one_pole(0.015);
        puff *= 1.0 - one_pole(0.03);
        puff_in += (1.0 - puff_in) * one_pole(0.004);
        double Pe = P * (1.0 - 0.08 * blip);
        if (Pe < 0.0) Pe = 0.0;

        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);

        /* spectre recalculé à chaque échantillon (pas de paliers -> pas de crépitement) ;
         * chaque harmonique "respire" un peu indépendamment des autres */
        double slope = 0.62 + (m - 62.0) * 0.048 - 0.9 * (Pe - 0.55);
        if (slope < 0.3) slope = 0.3;
        if (slope > 2.6) slope = 2.6;
        double r = exp(-slope);
        int H = (int)(12000.0 / f);
        if (H > MAX_H) H = MAX_H;
        if (H < 1) H = 1;
        double h2_boost = 1.0 + 0.6 * fmax(0.0, (70.0 - m) / 8.0);
        double tone = 0.0, a = 1.0;
        for (int k = 1; k <= H; k++) {
            double ak = a * (k == 2 ? h2_boost : 1.0);
            ak *= 1.0 + 0.12 * wander(&w_harm[k], a_harm) * (k > 1);
            tone += ak * sin(2.0 * PI * fmod(k * ph, 1.0));
            a *= r;
        }
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        /* souffle : surtout une turbulence étroite autour des premiers harmoniques,
         * plus un fond doux coupé au-dessus de ~3.5 kHz (plus de "cymbale") */
        float w = rnd();
        double pitched = svf(&nz1, w, (float)f, 0.975f).bp * 0.05
                       + svf(&nz2, w, (float)(2.0 * f), 0.97f).bp * 0.035
                       + svf(&nz3, w, (float)(3.0 * f), 0.96f).bp * 0.02;
        double broad = svf(&bb2, svf(&bb1, w, 3500.0f, 0.29f).lp, 3500.0f, 0.29f).lp;
        double air = (pitched * 0.5 + broad * 0.012) * Pe;

        /* coup de langue : petite bouffée d'air sourde, qui s'installe en 4 ms (pas de clic) */
        double tongue = svf(&pf, w, 1600.0f, 0.2f).lp * puff * puff_in * 0.035 * (nt ? nt->dyn : 0.5);

        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            if (ge - gs > 0.15) {
                double w0 = fmax(gs + 0.015, ge - 0.42), w1 = ge - 0.03;
                if (t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = sin(PI * x) * (0.6 + 0.4 * x);
                    inhale = (svf(&inh1, w, 1100.0f, 0.25f).bp * 0.8 + svf(&inh2, w, 2500.0f, 0.1f).lp * 0.15) * e * 0.035;
                }
            }
        }

        double out = pow(Pe, 1.35) * tone * 0.42 + air + tongue + inhale;
        buf_put(b, i, (float)out, (float)out);
    }
}
