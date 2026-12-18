/*
 * flute.c — lecteur de partition texte et modèle de flûte traversière.
 *
 * Le modèle est "spectral" : on reconstruit ce qu'on mesure sur une vraie flûte.
 *  - Un son presque sinusoïdal, dont les harmoniques dépendent du registre
 *    (grave riche et voilé, aigu presque pur) et de la pression du souffle.
 *  - Chaque harmonique fluctue légèrement et indépendamment (rien n'est figé).
 *  - Du bruit de souffle : turbulence étroite autour des premiers harmoniques, plus un fond
 *    doux coupé dans l'aigu, filtré par le tube (il résonne près des harmoniques) et un peu
 *    pulsé à chaque période : c'est ce qui le fait fondre dans le son au lieu de s'entendre
 *    comme un chuintement à part.
 *  - Deux timbres : flûte moderne (Iowa) ou traverso baroque (enregistrement de BWV 1013),
 *    avec la justesse propre à chaque doigté du traverso.
 *  - Le coup de langue : la pression baisse puis remonte ; une petite bouffée d'air
 *    (surtout 1–4 kHz) précède le son de quelques dizaines de ms, puis les harmoniques
 *    s'installent, les aiguës un peu après les graves.
 *  - En fin de phrase, le son s'éteint en ~100 ms et l'air un peu après lui.
 *  - Les liaisons : l'ancienne note s'efface pendant que la nouvelle s'installe (~30 ms),
 *    sans réattaque ni glissando.
 *  - Le rubato mesuré : on s'attarde sur le premier et le troisième temps, d'autant plus
 *    que la note suivante est loin (basse d'une polyphonie implicite).
 *  - Le vibrato (~5.5 Hz, hauteur et intensité déphasées) n'arrive que sur les notes longues,
 *    et rarement sur le traverso.
 *  - Les trilles commencent sur la note supérieure et accélèrent.
 *  - Les inspirations sont audibles (sourdes) dans les silences.
 *  - Rien ne change d'un coup d'un échantillon à l'autre (gain des harmoniques, souffle) :
 *    un saut s'entend comme un petit "tic" aigu.
 *  - flute_room() : la salle commune à tous les rendus (réverbe à convolution).
 */
#include "synth.h"
#ifndef TONGUE_GAP
#define TONGUE_GAP 0.032   /* séparation perlée du coup de langue baroque */
#endif
#include "flute_table.h"
#include "traverso_table.h"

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
    st->bar_beats = 4.0;
    st->dyn = 0.6f;
    st->vib = 1.0f;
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
    if (st->bar_beats <= 0.0) st->bar_beats = 4.0;
    char *copy = strdup(score);
    for (char *tok = strtok(copy, " \t\n"); tok; tok = strtok(NULL, " \t\n")) {
        if (tok[0] == '@') { st->dyn = (float)atof(tok + 1); continue; }
        if (tok[0] == '*') { st->stretch = atof(tok + 1); continue; }
        if (tok[0] == '~' && tok[1] == 'v') { st->vib = (float)atof(tok + 2); continue; }
        if (tok[0] == '=') {
            int num = 4, den = 4;
            if (sscanf(tok + 1, "%d/%d", &num, &den) == 2 && num > 0 && den > 0)
                st->bar_beats = 4.0 * (double)num / (double)den;
            continue;
        }
        if (tok[0] == '|') {
            double bb = st->bar_beats;
            if (!is_on(st->pos, bb)) {
                if (st->bar == 1 && st->pos > 0.0 && st->pos < bb) {
                    /* anacrouse (mesure incomplète au départ) : on recale la grille sur la barre */
                    st->pos = bb;
                } else {
                    fprintf(stderr, "partition : mesure %d incomplète (position %.3f noires)\n", st->bar, st->pos);
                }
            }
            st->bar++;
            continue;
        }

        const char *c = tok;
        int slur_start = 0, breath = 0, slur_end = 0, trill = 0, fermata = 0, tie_next = 0;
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
            else if (*c == '+') tie_next = 1;
            else if (*c == ')') slur_end = 1;
        }

        double nominal = st->dur * 60.0 / st->bpm * st->stretch;
        if (fermata) nominal *= 1.8;
        if (breath) st->sec += 0.30;

        if (!rest && st->tied && n > 0 && fabs(out[n - 1].midi - midi) < 0.01 && !breath) {
            /* liaison de tenue (+) : prolonge la note précédente sans réattaque */
            out[n - 1].dur += nominal;
            out[n - 1].qdur += (float)st->dur;
            if (slur_start) st->in_slur = 1;
            if (slur_end) st->in_slur = 0;
            st->tied = tie_next;
        } else if (!rest && n < max) {
            FluteNote *fn = &out[n++];
            fn->start = st->sec;
            fn->dur = nominal;
            fn->midi = midi;
            fn->dyn = st->dyn * dyn_scale * powf(10.0f, (rnd() + rnd() + rnd()) * 0.45f / 27.0f);
            fn->bpos = (float)fmod(st->pos, st->bar_beats);
            fn->qdur = (float)st->dur;
            fn->bar_beats = (float)st->bar_beats;
            fn->slur = st->in_slur && !breath;
            fn->trill = trill;
            fn->vib = st->vib;
            fn->scoop = fn->fall = 0.0f;
            fn->shape = fn->color = fn->air = fn->tongue = 0.0f;
            fn->cents = fn->vib_rate = fn->vib_delay = 0.0f;
            if (slur_start) st->in_slur = 1;
            if (slur_end) st->in_slur = 0;
            st->tied = tie_next;
        } else {
            st->in_slur = 0;
            st->tied = 0;
        }
        st->sec += nominal;
        st->pos += st->dur;
    }
    free(copy);
    return n;
}

static const double rubato16[16] = {
    1.00, 1.05, 0.99, 1.01, 1.06, 0.94, 0.99, 1.07,
    1.00, 0.97, 0.93, 0.97, 1.09, 0.90, 0.99, 1.09,
};

static double gauss(void) { return (rnd() + rnd() + rnd()) * 0.57735027; }

static double rubato_factor(const FluteNote *a, const FluteNote *next)
{
    double bb = a->bar_beats > 0.0f ? (double)a->bar_beats : 4.0;
    double leap = next ? fabs(next->midi - a->midi) : 0.0;
    double far = fmin(fmax((leap - 2.0) / 6.0, 0.0), 1.0);
    double pos16 = a->bpos * 4.0;
    int idx = (int)lround(pos16);
    int on_grid = fabs(pos16 - idx) < 1e-3;
    int on_bar = fabs(fmod(a->bpos, bb)) < 1e-3;
    int on_beat = fabs(a->bpos - round(a->bpos)) < 1e-3;
    double f;
    if (fabs(bb - 4.0) < 0.1 && a->qdur <= 0.26f && on_grid) {
        idx &= 15;
        if (idx == 0) f = 1.0 + 0.52 * (0.25 + 0.75 * far);
        else if (idx == 8) f = 1.0 + 0.30 * (0.55 + 0.45 * far);
        else f = rubato16[idx] * (leap >= 10.0 ? 1.07 : 1.0);
    } else if (fabs(bb - 3.0) < 0.1) {
        /* 3/4 : Corrente (vif, appui léger sur le 1er temps) ou Sarabande (appui noble sur 1 et 2) */
        int beat2 = fabs(a->bpos - 1.0) < 1e-3;
        if (a->qdur <= 0.26f)
            f = on_bar ? 1.0 + 0.16 * (0.3 + 0.7 * far) : (on_beat ? 1.03 : 0.98);
        else
            f = on_bar ? 1.07 : (beat2 ? 1.09 : (on_beat ? 1.01 : 0.98));
    } else if (fabs(bb - 2.0) < 0.1) {
        /* 2/4 : Bourrée vive et dansante */
        f = on_bar ? 1.06 + 0.06 * far : (on_beat ? 1.03 : 0.98);
    } else {
        f = on_bar ? 1.08 : on_beat ? 1.03 : 1.0;
    }
    return f * (1.0 + 0.028 * gauss());
}

void flute_articulate(FluteNote *notes, int n)
{
    /* rubato + phrasé baroque expressif + micro-respirations naturelles (qdur > 0 uniquement) */
    if (n > 1) {
        double *f = malloc(sizeof(double) * (size_t)n), mean = 0.0;
        int cnt = 0;
        for (int i = 0; i < n; i++) {
            f[i] = notes[i].qdur > 0.0f ? rubato_factor(&notes[i], i + 1 < n ? &notes[i + 1] : NULL) : 1.0;
            if (notes[i].qdur > 0.0f) { mean += f[i]; cnt++; }
        }
        mean = cnt ? mean / cnt : 1.0;
        double shift = 0.0, last_breath = notes[0].start;
        double next_breath_int = 3.6 + 0.55 * fmin(fmax(gauss(), -1.2), 1.4);
        for (int i = 0; i < n; i++) {
            double bb = notes[i].bar_beats > 0.0f ? (double)notes[i].bar_beats : 4.0;
            double fi = notes[i].qdur > 0.0f ? f[i] / mean : 1.0;
            double gap = i + 1 < n ? notes[i + 1].start - notes[i].start : notes[i].dur;
            if (i > 0 && (notes[i].start + shift) - (notes[i - 1].start + notes[i - 1].dur) > 0.14)
                last_breath = notes[i].start + shift;
            /* respiration humaine naturelle en fin de phrase (~3.4–4.6 s selon le débit) */
            if (notes[i].qdur > 0.0f && i > 4 && i + 4 < n && !notes[i].slur) {
                int on_bar = fabs(fmod(notes[i].bpos, bb)) < 1e-3;
                int half_bar = (fabs(bb - 4.0) < 0.1 && fabs(notes[i].bpos - 2.0) < 1e-3)
                            || (fabs(bb - 2.0) < 0.1 && fabs(notes[i].bpos - 1.0) < 1e-3);
                int after_long = notes[i - 1].dur >= 0.34;
                int big_leap = fabs(notes[i].midi - notes[i - 1].midi) >= 5.0;
                double since = (notes[i].start + shift) - last_breath;
                int good_spot = on_bar || (after_long && since > 3.1)
                             || ((half_bar || big_leap) && since > next_breath_int + 0.45);
                if (since > next_breath_int && (good_spot || since > 5.0)) {
                    /* souffle rapide ("catch breath") en traits rapides, ample en mouvement lent */
                    int slow_phrase = notes[i - 1].dur >= 0.30 || notes[i].dur >= 0.34;
                    double bdur = (slow_phrase ? 0.31 : 0.24)
                                + 0.035 * fmin(fmax(gauss(), -1.0), 1.2);
                    /* petite retenue sur la note qui précède la respiration */
                    notes[i - 1].dyn *= 0.89f;
                    notes[i].dyn *= 1.05f;
                    shift += bdur;
                    last_breath = notes[i].start + shift;
                    next_breath_int = (slow_phrase ? 3.8 : 3.5)
                                    + 0.65 * fmin(fmax(gauss(), -1.2), 1.4);
                }
            }
            notes[i].start += shift;
            notes[i].dur *= fi;
            shift += gap * (fi - 1.0);
        }
        free(f);
    }

    /* détection d'échos baroques (motif répété à l'identique sur la mesure suivante) */
    double *echo_g = malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
    for (int i = 0; i < n; i++) echo_g[i] = 1.0;
    for (int i = 16; i + 8 <= n; i++) {
        if (notes[i].qdur <= 0.0f) continue;
        int match = 0;
        for (int k = 0; k < 8; k++)
            if (fabs(notes[i + k].midi - notes[i - 16 + k].midi) < 0.5) match++;
        if (match >= 7) {
            for (int k = 0; k < 8; k++) echo_g[i + k] = 0.78;
            i += 7;
        }
    }

    for (int i = 0; i < n; i++) {
        FluteNote *a = &notes[i];
        /* phrasé baroque cantabile adapté au chiffrage (4/4, 3/4, 2/4) */
        if (a->qdur > 0.0f) {
            double bb = a->bar_beats > 0.0f ? (double)a->bar_beats : 4.0;
            double shape = echo_g[i];
            int idx = (int)lround(a->bpos * 4.0);
            int on_bar = fabs(fmod(a->bpos, bb)) < 1e-3;
            if (fabs(bb - 4.0) < 0.1) {
                idx &= 15;
                if (idx == 0) shape *= 1.15;
                else if (idx == 8) shape *= 1.10;
                else if ((idx & 3) == 0) shape *= 1.04;
                else if (idx & 1) shape *= 0.85;
                else shape *= 0.94;
            } else if (fabs(bb - 3.0) < 0.1) {
                int beat2 = fabs(a->bpos - 1.0) < 1e-3;
                int beat3 = fabs(a->bpos - 2.0) < 1e-3;
                if (on_bar) shape *= 1.14;
                else if (beat2) shape *= (a->qdur >= 0.49f ? 1.12 : 1.02); /* appui de Sarabande sur le 2e temps */
                else if (beat3) shape *= 0.97;
                else if (idx & 1) shape *= 0.87;
                else shape *= 0.94;
            } else {
                int beat2 = fabs(a->bpos - 1.0) < 1e-3;
                if (on_bar) shape *= 1.15;
                else if (beat2) shape *= 1.06;
                else if (idx & 1) shape *= 0.86;
                else shape *= 0.94;
            }

            if (a->slur) shape *= 0.80;
            else if (i + 1 < n && notes[i + 1].slur) shape *= 1.10;

            /* élan mélodique et polyphonie implicite */
            if (i > 0) {
                double step = a->midi - notes[i - 1].midi;
                if (step >= 5.0) shape *= 1.11;
                else if (step >= 3.0) shape *= 1.05;
                else if (step <= -5.0 && a->midi < 72.0) shape *= 1.10;
            }
            if (i > 0 && i + 1 < n && a->midi > notes[i - 1].midi && a->midi > notes[i + 1].midi)
                shape *= 1.08;
            if (i == 0 && !on_bar) shape *= 0.82;
            double arch = 0.94 + 0.18 * sin(2.0 * PI * (double)i / 52.0)
                               + 0.09 * sin(2.0 * PI * (double)i / 23.0 + 0.8);
            shape *= arch;
            shape = fmin(fmax(shape, 0.54), 1.38);
            a->dyn *= (float)shape;

            /* ---- Identité physique & expressive propre à chaque note ---- */
            int is_peak = (i > 0 && i + 1 < n && a->midi > notes[i - 1].midi && a->midi > notes[i + 1].midi);
            int is_echo = (echo_g[i] < 0.90) || (a->dyn < 0.50f);
            int after_breath = (i == 0) || (a->start - (notes[i - 1].start + notes[i - 1].dur) > 0.12);
            int before_breath = (i + 1 >= n) || (notes[i + 1].start - (a->start + a->dur) > 0.12);
            double step_prev = i > 0 ? a->midi - notes[i - 1].midi : 0.0;
            double step_next = i + 1 < n ? notes[i + 1].midi - a->midi : 0.0;
            int on_beat = fabs(a->bpos - round(a->bpos)) < 1e-3;

            /* 1. Coup de langue baroque inégal (Quantz : « tu » net sur appuis, « ru » fluide sur faibles) */
            if (a->tongue == 0.0f && !a->slur) {
                double tg = 0.0;
                if (on_bar || after_breath) tg += 0.48;
                else if (on_beat) tg += 0.18;
                else if (idx & 1) tg -= 0.45;
                else tg -= 0.16;
                if (fabs(step_prev) >= 5.0) tg += 0.22;
                if (is_echo) tg -= 0.22;
                tg += 0.14 * gauss();
                a->tongue = (float)fmin(fmax(tg, -0.95), 0.95);
            }

            /* 2. Profil d'enveloppe individuel (-1 soupir/diminuendo, 0 cloche, +1 élan/crescendo) */
            if (a->shape == 0.0f) {
                double sh = 0.0;
                if (before_breath || a->slur) sh -= 0.42;
                else if (step_next == 1.0 || (step_next >= 2.0 && step_next <= 5.0 && !on_bar)) sh += 0.36;
                else if (step_prev < 0.0 && step_prev >= -2.0 && !on_beat) sh -= 0.28;
                if (a->dur > 0.55 && !before_breath) sh *= 0.55; /* note longue : messa di voce */
                sh += 0.15 * gauss();
                a->shape = (float)fmin(fmax(sh, -0.95), 0.95);
            }

            /* 3. Angle d'embouchure (couleur sombre/claire) et halo de souffle propres à chaque note */
            if (a->color == 0.0f) {
                double col = 0.0;
                if (on_bar || is_peak) col += 0.18;
                if (is_echo) col -= 0.28;
                if (a->slur || before_breath) col -= 0.14;
                if (a->midi >= 79.0) col += 0.10;
                col += 0.13 * gauss();
                a->color = (float)fmin(fmax(col, -0.85), 0.85);
            }
            if (a->air == 0.0f) {
                double ar = is_echo ? 0.18 : 0.0;
                if (before_breath || a->slur) ar += 0.08;
                if (is_peak && !is_echo) ar -= 0.08;
                ar += 0.09 * gauss();
                a->air = (float)fmin(fmax(ar, -0.35), 0.45);
            }

            /* 4. Justesse expressive (sensible tirée vers le haut, soupir descendant attendri) */
            if (a->cents == 0.0f) {
                double ct = 0.0;
                if (step_next == 1.0 && !a->trill) ct += 4.2;       /* sensible ascendante */
                else if (step_next == -1.0 && !a->trill) ct -= 3.0; /* appoggiature descendante */
                ct += 1.8 * gauss();
                a->cents = (float)fmin(fmax(ct, -10.0), 10.0);
            }

            /* 5. Vibrato/flattement individuel (vitesse & délai propres, discret sur les repos) */
            if (a->vib_rate == 0.0f) {
                double vr = 5.05 + (a->midi > 76.0 ? 0.22 : -0.10) + 0.32 * gauss();
                a->vib_rate = (float)fmin(fmax(vr, 4.3), 6.0);
            }
            if (a->vib_delay == 0.0f) {
                double vd = 0.13 + (is_echo ? 0.06 : 0.0) + 0.055 * fabs(gauss());
                a->vib_delay = (float)fmin(fmax(vd, 0.08), 0.34);
            }
            if (is_echo && a->vib > 0.0f) a->vib *= 0.82f;
        }
        double nominal_end = a->start + a->dur;
        if (i + 1 < n && notes[i + 1].slur && notes[i + 1].start - nominal_end < 0.02) {
            a->dur = notes[i + 1].start - a->start;
        } else {
            double tg_next = (i + 1 < n) ? (double)notes[i + 1].tongue : 0.0;
            double gap_scale = fmin(fmax(1.0 + 0.34 * tg_next, 0.55), 1.38);
            double gap = fmin(TONGUE_GAP * gap_scale, 0.24 * a->dur);
            a->dur -= gap;
        }
    }
    free(echo_g);
}

/* ================= Synthèse ================= */

#define MAX_H 16

static int g_timbre = FLUTE_TRAVERSO;
void flute_set_timbre(int timbre) { g_timbre = timbre; }

/* Doigtés fourchus du traverso en ré (1 clé) : C, F, G#, Bb, Eb sont voilés et boisés,
 * D, E, F#, G, A, B sonnent ouverts et clairs. */
static double traverso_veil(double midi)
{
    static const double pc_veil[12] = {
        /* C     C#    D     Eb    E     F     F#    G     G#    A     Bb    B  */
        0.58, 0.45, 0.00, 0.50, 0.06, 0.85, 0.05, 0.04, 0.72, 0.00, 0.78, 0.12
    };
    int pc = ((int)lround(midi) % 12 + 12) % 12;
    return pc_veil[pc];
}

/* Niveaux harmoniques mesurés (Iowa ou traverso), interpolés en hauteur, nuance et embouchure.
 * x : 0 = pp, 1 = mf, 2 = ff. color : -1 = embouchure rentrée/sombre, +1 = ouverte/claire. */
static void harm_levels(double m, double x, double color, int H, double *out)
{
    const float (*tab)[FT_MIDI_HI - FT_MIDI_LO + 1][FT_NH] =
        g_timbre == FLUTE_TRAVERSO ? traverso_harm_db : flute_harm_db;
    double fm = m - FT_MIDI_LO;
    if (fm < 0) fm = 0;
    if (fm > FT_MIDI_HI - FT_MIDI_LO) fm = FT_MIDI_HI - FT_MIDI_LO;
    int i0 = (int)fm;
    if (i0 >= FT_MIDI_HI - FT_MIDI_LO) i0 = FT_MIDI_HI - FT_MIDI_LO - 1;
    double fi = fm - i0;
    if (x < 0) x = 0;
    if (x > 2) x = 2;
    int d0 = x >= 1.0 ? 1 : 0;
    double fx = x - d0;
    double norm = 0.0;
    double veil = g_timbre == FLUTE_TRAVERSO ? traverso_veil(m) : 0.0;
    for (int k = 0; k < H; k++) {
        double db;
        if (k < FT_NH) {
            double a = tab[d0][i0][k] * (1 - fi) + tab[d0][i0 + 1][k] * fi;
            double b = tab[d0 + 1][i0][k] * (1 - fi) + tab[d0 + 1][i0 + 1][k] * fi;
            db = a * (1 - fx) + b * fx;
        } else {
            db = out[FT_NH - 1] - 7.0 * (k - FT_NH + 1);
        }
        /* traverso : vrai timbre creux en buis (H3 légèrement ≥ H2 dans le médium-aigu,
         * 1er octave chaleureux et boisé, doigtés fourchus voilés, fleurissement selon x) */
        if (g_timbre == FLUTE_TRAVERSO && k >= 1 && k <= 5) {
            double low_warm = fmin(fmax((74.0 - m) / 12.0, 0.0), 1.0);
            double dyn_bloom = 0.55 + 0.55 * x;
            if (k == 1) db += (3.6 * low_warm + 0.6) * dyn_bloom - 2.6 * veil;
            else if (k == 2) db += (3.2 * low_warm + 3.4) * dyn_bloom - 0.8 * veil;
            else if (k == 3) db += (2.0 * low_warm + 1.8) * dyn_bloom - 3.0 * veil;
            else if (k == 4) db += (1.2 * low_warm + 1.2) * dyn_bloom - 2.2 * veil;
            else if (k == 5) db += 0.8 * dyn_bloom - 2.5 * veil;
        }
        /* angle d'embouchure individuel de la note (rotation rentrée = sombre, ouverte = claire) */
        if (color != 0.0 && k >= 1) {
            double k_w = k < 4 ? (double)k : 4.0;
            db += (1.3 + 0.55 * k_w) * color;
        }
        out[k] = db;
    }
    for (int k = 0; k < H; k++) {
        out[k] = pow(10.0, out[k] / 20.0);
        norm += out[k] * out[k];
    }
    norm = 1.0 / sqrt(norm);
    for (int k = 0; k < H; k++) out[k] *= norm;
}

/* Réglages acoustiques — timbre traverso creux & velouté, grain de bois, souffle & respirations */
#ifndef VIB_CENTS
#define VIB_CENTS 18.0
#endif
#ifndef VIB_PRESS
#define VIB_PRESS 0.28
#endif
#ifndef TRAV_VIB_CENTS
#define TRAV_VIB_CENTS 9.5
#endif
#ifndef TRAV_VIB_PRESS
#define TRAV_VIB_PRESS 0.24
#endif
#ifndef TRAV_VIB_RATE
#define TRAV_VIB_RATE 5.1
#endif
#ifndef VIB_RATE
#define VIB_RATE 5.5
#endif
#ifndef TRAV_VIB_MIN_DUR
#define TRAV_VIB_MIN_DUR 0.45
#endif

/* Micro-vie humaine + turbulence de vortex et grain fibreux du buis (18–240 Hz autour de H1/H2/H3) */
#ifndef PITCH_DRIFT
#define PITCH_DRIFT 0.016
#endif
#ifndef PITCH_JITTER
#define PITCH_JITTER 0.022
#endif
#ifndef MOD_PITCH_JITTER
#define MOD_PITCH_JITTER 0.014
#endif
#ifndef NOTE_TUNE_SD
#define NOTE_TUNE_SD 0.016
#endif
#ifndef PRESS_DRIFT
#define PRESS_DRIFT 0.032
#endif
#ifndef PRESS_WAVE
#define PRESS_WAVE 0.032
#endif
#ifndef PRESS_JITTER
#define PRESS_JITTER 0.026
#endif
#ifndef TRAV_PRESS_WAVE
#define TRAV_PRESS_WAVE 0.055
#endif
#ifndef TRAV_PRESS_JITTER
#define TRAV_PRESS_JITTER 0.038
#endif
#ifndef PRESS_PITCH
#define PRESS_PITCH 0.11
#endif
#ifndef SHIMMER
#define SHIMMER 0.036
#endif
#ifndef TRAV_SHIMMER
#define TRAV_SHIMMER 0.058
#endif
#ifndef TRAV_FLUTTER
#define TRAV_FLUTTER 0.036
#endif
#ifndef FLUTTER_TAU
#define FLUTTER_TAU 0.020
#endif
#ifndef VORTEX_AM
#define VORTEX_AM 0.068     /* velouté lent de tourbillon sur le biseau (18–65 Hz) */
#endif
#ifndef VORTEX_FM
#define VORTEX_FM 0.0082    /* micro-dispersion de phase du jet */
#endif
#ifndef WOOD_GRAIN_AM
#define WOOD_GRAIN_AM 0.038 /* grain fibreux du bois & halo ±75–240 Hz autour des partiels */
#endif
#ifndef WOOD_GRAIN_FM
#define WOOD_GRAIN_FM 0.0046
#endif

/* Articulation baroque perlée & attaque physique (mode 2 inharmonique + chiff) */
#ifndef SLUR_XF
#define SLUR_XF 0.018
#endif
#ifndef TRAV_ATK
#define TRAV_ATK 0.56
#endif
#ifndef REL_TAPER_DB
#define REL_TAPER_DB 15.8   /* enveloppe baroque en goutte d'eau : chaque note respire et se détache */
#endif
#ifndef REL_TAPER_T
#define REL_TAPER_T 0.120
#endif
#ifndef REL_TAPER_FRAC
#define REL_TAPER_FRAC 0.52
#endif
#ifndef REL_PHRASE
#define REL_PHRASE 0.105
#endif
#ifndef REL_AIR
#define REL_AIR 0.085       /* l'air s'éteint une fraction de seconde après le son en fin de phrase */
#endif
#ifndef HARM_BUILD
#define HARM_BUILD 0.34
#endif
#ifndef ATK_TIMBRE
#define ATK_TIMBRE 0.62
#endif
#ifndef ATK_VAR
#define ATK_VAR 0.18
#endif
#ifndef ATK_TILT_DB
#define ATK_TILT_DB 3.2
#endif

/* Souffle : boisé, résonant dans le tuyau, articulé avec chaque note (zéro bruit blanc constant) */
#ifndef NOISE_PITCHED
#define NOISE_PITCHED 0.23  /* halo d'air résonant dans le tube autour de H1/H2/H3 */
#endif
#ifndef NOISE_BROAD
#define NOISE_BROAD 0.0094  /* souffle d'embouchure filtré par le peigne du tube en bois */
#endif
#ifndef NOISE_LP
#define NOISE_LP 3900.0f
#endif
#ifndef NOISE_LP_MOD
#define NOISE_LP_MOD 4700.0f
#endif
#ifndef COMB_G
#define COMB_G 0.80
#endif
#ifndef COMB_LP
#define COMB_LP 2100.0
#endif
#ifndef COMB_GAIN
#define COMB_GAIN 1.44
#endif
#ifndef GAP_AIR
#define GAP_AIR 0.00        /* la langue coupe le jet d'air pendant la séparation */
#endif
#ifndef BURST
#define BURST 2.00          /* consonne boisée intime du coup de langue (850–2500 Hz) */
#endif
#ifndef BURST_LEAD
#define BURST_LEAD 0.017
#endif
#ifndef BURST_RISE
#define BURST_RISE 0.0025
#endif
#ifndef BURST_DECAY
#define BURST_DECAY 0.021
#endif
#ifndef BURST_VAR_DB
#define BURST_VAR_DB 2.8
#endif
#ifndef AIR_HF
#define AIR_HF 0.0033       /* souffle d'embouchure doux (3.4–8.6 kHz) strictement lié à la pression */
#endif
#ifndef HF_CONS
#define HF_CONS 6.5
#endif
#ifndef NOISE_PULSE
#define NOISE_PULSE 0.20
#endif
#ifndef NOISE_MODERN_HALL
#define NOISE_MODERN_HALL 0.85
#endif
#ifndef SCOOP_T
#define SCOOP_T 0.09
#endif
#ifndef FALL_T
#define FALL_T 0.22
#endif

static double note_tuning(double midi)
{
    if (g_timbre != FLUTE_TRAVERSO) return 0.0;
    int i = (int)lround(midi) - FT_MIDI_LO;
    if (i < 0) i = 0;
    if (i > FT_MIDI_HI - FT_MIDI_LO) i = FT_MIDI_HI - FT_MIDI_LO;
    return (traverso_cents[i] * 0.35) / 100.0;
}

static double one_pole(double tau) { return 1.0 - exp(-1.0 / (tau * SR)); }

typedef struct { double s1, s2; } Wander;
static double wander(Wander *w, double a)
{
    w->s1 += a * (rnd() - w->s1);
    w->s2 += a * (w->s1 - w->s2);
    return w->s2 * sqrt(3.0) / sqrt(a / 4.0);
}

static double reg_gain(double midi, int trav)
{
    if (trav) return 0.96 + 0.08 * fmin(fmax((midi - 62.0) / 24.0, 0.0), 1.0);
    return 0.90 + 0.18 * fmin(fmax((midi - 62.0) / 24.0, 0.0), 1.0);
}

void flute_render(Buffer *b, const FluteNote *notes, int n)
{
    if (n == 0) return;
    size_t len = (size_t)((notes[n - 1].start + notes[n - 1].dur + 1.0) * SR);
    if (len > b->len) len = b->len;

    double ph = 0.0, ph_ch = 0.0, m = notes[0].midi, P = 0.0, trill_ph = 0.0, tune = 0.0;
    double ph_o = 0.0, f_o = 0.0, xf = 0.0, lev_o[MAX_H] = { 0 };
    int H_o = 0;
    const int trav = g_timbre == FLUTE_TRAVERSO;
    const double vib_cents = trav ? TRAV_VIB_CENTS : VIB_CENTS;
    const double vib_press = trav ? TRAV_VIB_PRESS : VIB_PRESS;
    const double vib_rate = trav ? TRAV_VIB_RATE : VIB_RATE;
    double blip = 0.0, vib_ph = 0.0, tau_up = 0.015, burst_t = 1e9, Pa = 0.0;
    double chiff_t = 1e9, chiff_g = 1.0, onset_bend = 0.0, key_t = 1e9, key_jump = 0.0, chiff_detune = 2.022;
    int phrase_end = 0;
    double pnom = 0.5;
    SVF bu_bp = { 0 }, bb1 = { 0 }, bb1b = { 0 }, bb2 = { 0 };
    SVF ah1 = { 0 }, ah2 = { 0 }, chiff_f = { 0 }, key_f = { 0 };
    SVF body_warm = { 0 }, body_wood = { 0 }, body_grain = { 0 }, body_pres = { 0 }, body_lp = { 0 };
    SVF nz1 = { 0 }, nz2 = { 0 }, nz3 = { 0 }, pu1 = { 0 };
    SVF inh_f1 = { 0 }, inh_f2 = { 0 }, inh_f3 = { 0 }, inh_sh = { 0 };
    SVF vort_bp = { 0 }, vort_lp = { 0 }, grain_bp = { 0 }, grain_lp = { 0 };
    double cons_t = 1e9;
    unsigned int ah_seed = 0x9E3779B9u;
    int burst_for = -1, inh_for = -2;
    double burst_g = 1.0, inh_g = 1.0, inh_pitch = 1.0;
    double atk_t = ATK_TIMBRE, hb = HARM_BUILD, atk_tilt = 0.0, tilt_t0 = -1.0;
    const double press_wave = trav ? TRAV_PRESS_WAVE : PRESS_WAVE;
    const double press_jit = trav ? TRAV_PRESS_JITTER : PRESS_JITTER;
    const double shimmer = trav ? TRAV_SHIMMER : SHIMMER;
    const double pitch_jit = trav ? PITCH_JITTER : MOD_PITCH_JITTER;
    const double flutter = trav ? TRAV_FLUTTER : 0.0;
    const float noise_lp = trav ? NOISE_LP : NOISE_LP_MOD;
    double lev[MAX_H] = { 0 }, lev_s[MAX_H] = { 0 }, amp_k[MAX_H] = { 0 }, blip_drive = 0.0;
    /* dispersion de phase douce du tuyau conique (alignée avec le couplage non-linéaire en H3) */
    static const double bore_phase[MAX_H] = {
        0.00, 0.35, 0.12, 0.95, -0.75, 0.55, -1.35, 1.80,
        -0.85, 1.48, -2.05, 0.92, -1.30, 1.80, -0.65, 1.15
    };
    Wander w_pitch = { 0 }, w_press = { 0 }, w_vrate = { 0 }, w_vdepth = { 0 };
    Wander w_jit = { 0 }, w_pjit = { 0 }, w_pwave = { 0 };
    Wander w_harm[MAX_H + 1], w_flut[MAX_H + 1];
    memset(w_harm, 0, sizeof w_harm);
    memset(w_flut, 0, sizeof w_flut);

    enum { CB = 2048 };
    double cbuf[CB] = { 0 }, comb_lp = 0.0;
    int cpos = 0;
    const double comb_norm = sqrt(1.0 - COMB_G * COMB_G);
    const double a_cl = 1.0 - exp(-2.0 * PI * COMB_LP / SR);
    const double cl_delay = (1.0 - a_cl) / a_cl;

    int cur = -1;
    const double a_down = one_pole(0.0055), a_lev = one_pole(0.0022), a_reg = one_pole(0.008), a_hold = one_pole(0.010);
    const double a_slow = one_pole(0.45), a_harm = one_pole(0.16), a_flut = one_pole(FLUTTER_TAU);
    const double a_jit = one_pole(0.022), a_pjit = one_pole(0.026), a_pwave = one_pole(0.10);
    double nreg_s = 1.0, air_r_s = 1.0, veil_s = 0.0, color_s = 0.0, note_air_s = 0.0, pa_gap = 0.0, jet_dc = 0.0;
    double cur_tongue = 0.0;
    const double a_dc = one_pole(0.015);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        /* pré-souffle très bref du coup de langue */
        if (cur + 1 < n && burst_for != cur + 1 && !notes[cur + 1].slur) {
            double gap = cur >= 0 ? notes[cur + 1].start - (notes[cur].start + notes[cur].dur) : 1.0;
            double lead = fmin(BURST_LEAD, 0.65 * fmax(gap, 0.0));
            if (t >= notes[cur + 1].start - lead) {
                burst_for = cur + 1;
                burst_t = 0.0;
                double tg = fmin(fmax((double)notes[cur + 1].tongue, -1.0), 1.0);
                burst_g = exp(BURST_VAR_DB / 8.6859 * fmin(fmax(gauss(), -1.4), 1.5))
                        * fmin(fmax(1.0 + 0.48 * tg, 0.45), 1.55);
            }
        }

        while (cur + 1 < n && t >= notes[cur + 1].start) {
            double prev_midi = cur >= 0 ? notes[cur].midi : notes[cur + 1].midi;
            double gap_prev = cur >= 0 ? notes[cur + 1].start - (notes[cur].start + notes[cur].dur) : 1.0;
            cur++;
            trill_ph = 0.0;
            cur_tongue = fmin(fmax((double)notes[cur].tongue, -1.0), 1.0);
            tune = note_tuning(notes[cur].midi) + notes[cur].cents / 100.0
                 + NOTE_TUNE_SD * fmin(fmax(gauss(), -2.0), 2.0);
            key_t = 0.0;
            key_jump = fabs(notes[cur].midi - prev_midi);

            if (notes[cur].slur) {
                blip_drive = 1.0;
                onset_bend = 0.0;
                if (P > 0.02 && !notes[cur].trill && xf <= 0.0) {
                    ph_o = ph;
                    f_o = 440.0 * pow(2.0, (m - 69.0) / 12.0);
                    H_o = MAX_H;
                    memcpy(lev_o, amp_k, sizeof lev_o);
                    xf = 1.0;
                    m = notes[cur].midi + tune - notes[cur].scoop;
                }
            } else {
                double jump = notes[cur].midi - prev_midi;
                onset_bend = (jump > 4.0) ? -0.13 : (jump < -4.0 ? 0.08 : -0.07);
                if (P < 0.25) m = notes[cur].midi + tune + onset_bend;
                if (notes[cur].scoop > 0.0f) m = notes[cur].midi + tune - notes[cur].scoop;
                if (burst_for != cur) {
                    burst_for = cur;
                    burst_t = 0.0;
                    burst_g = exp(BURST_VAR_DB / 8.6859 * fmin(fmax(gauss(), -1.4), 1.5))
                            * fmin(fmax(1.0 + 0.48 * cur_tongue, 0.45), 1.55);
                }
                chiff_t = 0.0;
                ph_ch = ph * 2.0;
                chiff_detune = 2.018 + 0.014 * fmin(fmax(gauss(), -1.0), 1.0);
                chiff_g = (0.85 + 0.38 * fmin(fmax(gauss(), -1.2), 1.6))
                        * fmin(fmax(1.0 + 0.35 * cur_tongue, 0.55), 1.45);
                atk_t = fmin(fmax(ATK_TIMBRE + ATK_VAR * gauss(), 0.30), 0.95);
                hb = HARM_BUILD * fmin(fmax(1.0 + 0.28 * gauss(), 0.5), 1.6);
                atk_tilt = ATK_TILT_DB * fmin(fmax(gauss(), -1.8), 1.8);
                tilt_t0 = notes[cur].start;
                cons_t = 0.0;
            }
            {
                double regf = fmin(fmax(1.18 - (notes[cur].midi - 62.0) * 0.02, 0.80), 1.22);
                double longness = fmin(fmax((notes[cur].dur - 0.30) / 0.60, 0.0), 1.0);
                regf = 1.0 + (regf - 1.0) * longness;
                double phrase_open = gap_prev > 0.12 ? 1.28 : 1.0;
                double veil_atk = trav ? (1.0 + 0.16 * traverso_veil(notes[cur].midi)) : 1.0;
                double tg_atk = fmin(fmax(1.0 - 0.24 * cur_tongue, 0.68), 1.35);
                tau_up = fmin(fmax(0.072 * notes[cur].dur, 0.0085), 0.019) * regf * phrase_open * veil_atk * tg_atk * (trav ? TRAV_ATK : 1.0);
            }
            {
                double end = notes[cur].start + notes[cur].dur;
                phrase_end = cur + 1 >= n || notes[cur + 1].start - end > 0.10;
            }
        }

        const FluteNote *nt = cur >= 0 ? &notes[cur] : NULL;
        int sounding = nt && t < nt->start + nt->dur;

        double drift_f = wander(&w_pitch, a_slow);
        double drift_p = wander(&w_press, a_slow);

        double target_m = nt ? nt->midi + tune : m;
        double target_p = 0.0, taper = 1.0, bloom = 1.0;
        if (nt && sounding) {
            double tn = t - nt->start;
            double vib = 0.0, vib_a = 0.0;
            if (nt->trill) {
                double x = tn / nt->dur;
                if (x < 0.80) {
                    trill_ph += (7.5 + 5.5 * x / 0.80) / SR;
                    if (((int)trill_ph) % 2 == 0) target_m = nt->midi + nt->trill + tune;
                }
            } else if (nt->dur > (trav ? TRAV_VIB_MIN_DUR : 0.38) && nt->vib > 0.0f) {
                double delay = nt->vib_delay > 0.0f ? (double)nt->vib_delay : (trav ? 0.13 : 0.09);
                double vr = nt->vib_rate > 0.0f ? (double)nt->vib_rate : vib_rate;
                double depth = fmin(fmax((tn - delay) / 0.25, 0.0), 1.0) * nt->vib;
                depth *= 0.86 + 0.16 * wander(&w_vdepth, a_slow);
                vib_ph += (vr + 0.24 * wander(&w_vrate, a_slow)) / SR;
                vib = depth * sin(2.0 * PI * vib_ph);
                vib_a = depth * sin(2.0 * PI * vib_ph + 1.4);
            }
            double reg = reg_gain(nt->midi, trav);
            double unsteady = fmin(fmax(0.6 / fmax(nt->dyn, 0.25), 0.8), 1.3);
            double live = fmin(fmax((tn - 0.03) / 0.20, 0.0), 1.0);
            double pfl = unsteady * (PRESS_DRIFT * drift_p + live * (press_wave * wander(&w_pwave, a_pwave)
                                                                     + press_jit * wander(&w_pjit, a_pjit)));
            pfl = fmin(fmax(pfl, -0.20), 0.20);

            {
                double u = fmin(tn / fmax(nt->dur, 0.05), 1.0);
                double base_b = nt->dur > 0.35
                              ? (0.90 + 0.18 * sin(PI * pow(u, 0.75)))
                              : (1.02 + 0.07 * sin(PI * pow(u, 0.60)));
                double sh = fmin(fmax((double)nt->shape, -1.0), 1.0);
                if (sh < 0.0) {
                    double sigh = 1.11 - 0.34 * pow(u, 0.85);
                    bloom = base_b * (1.0 + sh) + sigh * (-sh);
                } else if (sh > 0.0) {
                    double push = 0.85 + 0.32 * pow(u, 1.10);
                    bloom = base_b * (1.0 - sh) + push * sh;
                } else {
                    bloom = base_b;
                }
            }
            target_p = nt->dyn * reg * bloom * (1.0 + vib_press * vib_a + pfl);

            if (!nt->slur && tn < 0.08 && nt->scoop <= 0.0f) {
                target_m += onset_bend * exp(-tn / 0.015);
            }
            if (nt->scoop > 0.0f) {
                double x = fmax(1.0 - tn / SCOOP_T, 0.0);
                target_m -= nt->scoop * x * x;
            }
            if (nt->fall > 0.0f) {
                double T = fmin(FALL_T, 0.6 * nt->dur), x = (tn - (nt->dur - T)) / T;
                if (x > 0.0) {
                    target_m -= nt->fall * x * x;
                    target_p *= 1.0 - 0.5 * x;
                }
            }
            if (cur + 1 < n && !notes[cur + 1].slur && !phrase_end) {
                double T = fmin(REL_TAPER_T, REL_TAPER_FRAC * nt->dur);
                double x = (tn - (nt->dur - T)) / T;
                if (x > 0.0) taper = pow(10.0, -REL_TAPER_DB / 27.0 * (0.5 - 0.5 * cos(PI * fmin(x, 1.0))));
            }
            target_m += PRESS_PITCH * pfl;
            target_m += vib_cents / 100.0 * vib + PITCH_DRIFT * drift_f;
            target_m += pitch_jit * wander(&w_jit, a_jit);
        }

        m += (target_m - m) * one_pole(nt && nt->trill ? 0.0025 : 0.0045);
        int held = sounding && t - nt->start > 3.0 * tau_up;
        double a_rel = held ? a_hold : (phrase_end ? one_pole(REL_PHRASE) : a_down);
        double target_pa = target_p * taper;
        if (nt && sounding) pa_gap = target_pa;
        else if (nt && !phrase_end && cur + 1 < n) target_pa = pa_gap * GAP_AIR;
        target_p *= taper;

        P += (target_p - P) * (target_p > P ? (held ? a_hold : one_pole(tau_up)) : a_rel);
        Pa += (target_pa - Pa) * (target_pa > Pa ? (held ? a_hold : one_pole(0.6 * tau_up))
                                                 : (held ? a_hold : (phrase_end ? one_pole(REL_AIR) : a_down)));
        blip += (blip_drive - blip) * one_pole(0.004);
        blip_drive *= 1.0 - one_pole(0.012);
        double Pe = P * (1.0 - 0.07 * blip);
        if (Pe < 0.0) Pe = 0.0;

        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);
        if (nt && sounding) pnom = nt->dyn * reg_gain(nt->midi, trav);
        double r_t = fmin(fmax(Pe / fmax(pnom, 0.05), 0.0), 1.25);
        const double rk = pow(fmin(r_t, 1.0), hb);

        color_s += ((nt ? fmin(fmax((double)nt->color, -1.0), 1.0) : 0.0) - color_s) * a_reg;
        note_air_s += ((nt ? fmin(fmax((double)nt->air, -0.5), 0.8) : 0.0) - note_air_s) * a_reg;

        const int H = MAX_H;
        if ((i & 15) == 0) {
            double reg = nt ? reg_gain(nt->midi, trav) : 1.0;
            double Pt = Pe;
            if (nt && sounding && nt->dyn * reg * taper > Pe)
                Pt = Pe + atk_t * (nt->dyn * reg * taper - Pe);
            harm_levels(m, (Pt / reg - 0.35) / 0.25, color_s, H, lev);
        }

        double w_src = rnd();
        veil_s += ((trav ? traverso_veil(m) : 0.0) - veil_s) * a_reg;
        double low_wood = fmin(fmax((74.0 - m) / 14.0, 0.0), 1.0);

        /* turbulence de vortex calibrée (18–65 Hz) + grain fibreux du bois (75–240 Hz) :
         * recrée la jupe spectrale naturelle ±22–260 Hz autour de H1/H2/H3 du traverso en buis */
        double vort = svf(&vort_lp, svf(&vort_bp, w_src, 34.0f, 0.25f).bp, 65.0f, 0.29f).lp * 28.0;
        if (vort > 2.2) vort = 2.2;
        if (vort < -2.2) vort = -2.2;
        double grain = svf(&grain_lp, svf(&grain_bp, w_src, 135.0f, 0.25f).bp, 250.0f, 0.29f).lp * 16.0;
        if (grain > 2.0) grain = 2.0;
        if (grain < -2.0) grain = -2.0;

        double tone_lo = 0.0, tone_hi = 0.0, build = 1.0;
        double tilt = (tilt_t0 >= 0.0 && t >= tilt_t0 && t - tilt_t0 < 0.25)
                    ? atk_tilt * exp(-(t - tilt_t0) / 0.025) : 0.0;
        double chiff_env = (chiff_t < 0.10)
                         ? (1.0 - exp(-chiff_t / 0.0022)) * exp(-chiff_t / 0.015) * chiff_g : 0.0;
        double grain_w = (trav ? 1.0 : 0.35) * (0.76 + 0.42 * low_wood + 0.26 * veil_s + 1.00 * chiff_env)
                       * fmin(fmax(1.0 + 0.30 * note_air_s - 0.16 * color_s, 0.55), 1.45);
        double ph_v = ph + (trav ? VORTEX_FM : VORTEX_FM * 0.55) * vort * (0.75 + 1.4 * chiff_env)
                         + WOOD_GRAIN_FM * grain * grain_w;

        for (int k = 0; k < H; k++) {
            double band = fmin(fmax((13500.0 - (k + 1) * f) / 3000.0, 0.0), 1.0) * build;
            if (tilt != 0.0 && k > 0) band *= pow(10.0, tilt * (k < 2 ? k : 2) / 20.0);
            build *= rk;
            lev_s[k] += (band * lev[k] - lev_s[k]) * a_lev;
            double h_scale = 1.0 + 0.24 * (k < 6 ? k : 6);
            double mod = 1.0 + shimmer * h_scale * wander(&w_harm[k + 1], a_harm)
                             + (flutter > 0.0 ? flutter * h_scale * wander(&w_flut[k + 1], a_flut) : 0.0);
            if (mod < 0.65) mod = 0.65;
            if (mod > 1.35) mod = 1.35;
            double ak = lev_s[k] * mod;
            amp_k[k] = ak;
            if (lev_s[k] > 1e-9) {
                double p_k = 2.0 * PI * fmod((k + 1) * ph_v, 1.0) + (trav ? bore_phase[k] : 0.0);
                double s_k = ak * sin(p_k);
                if ((k + 1) * f < 1400.0) tone_lo += s_k;
                else tone_hi += s_k;
            }
        }

        /* précurseur modal d'attaque (2e mode ~2.02*f0 qui s'éteint au verrouillage du jet) */
        double chiff_modal = 0.0;
        if (chiff_env > 1e-5) {
            double c_amp = (trav ? 0.075 : 0.052) * chiff_env * fmin(Pe / 0.40, 1.3);
            chiff_modal = c_amp * sin(2.0 * PI * ph_ch + 0.4);
            ph_ch += (f * chiff_detune) / SR;
            if (ph_ch >= 1.0) ph_ch -= 1.0;
        }

        /* couplage non-linéaire symétrique du jet sur le biseau de bois (H3/H5 boisés en phase) */
        {
            double hi_soft = fmin(fmax((86.0 - m) / 14.0, 0.48), 1.0);
            double jet_turb = svf(&chiff_f, w_src, (float)fmin(f * 2.05, 2800.0), 0.70f).bp;
            double drive = (trav ? 0.84 * hi_soft : 0.80) * fmin(Pe / 0.54, 1.45);
            double u_jet = sin(2.0 * PI * ph_v) + 0.11 * jet_turb * (0.50 + 2.5 * chiff_env);
            double asym = trav ? 0.050 * hi_soft : 0.11;
            double q_nl = tanh(drive * (u_jet + asym)) - tanh(drive * asym);
            jet_dc += (q_nl - jet_dc) * a_dc;
            q_nl -= jet_dc;
            double nl_part = (q_nl / fmax(drive, 0.15));
            tone_lo = tone_lo * 0.82 + nl_part * 0.13;
            tone_hi = tone_hi * 0.84 + nl_part * 0.06 + chiff_modal;
        }

        double v_gain = 1.0 + (trav ? VORTEX_AM : VORTEX_AM * 0.55) * vort * (0.80 + 1.0 * chiff_env)
                            + WOOD_GRAIN_AM * grain * grain_w;
        tone_lo *= v_gain;
        tone_hi *= v_gain;

        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        if (xf > 0.0) {
            double g_new = 0.5 - 0.5 * cos(PI * (1.0 - xf)), g_old = 1.0 - g_new;
            double old = 0.0;
            for (int k = 0; k < H_o; k++)
                if (lev_o[k] != 0.0)
                    old += lev_o[k] * sin(2.0 * PI * fmod((k + 1) * ph_o, 1.0) + (trav ? bore_phase[k] : 0.0));
            tone_lo = tone_lo * g_new + old * g_old;
            tone_hi *= g_new;
            ph_o += f_o / SR;
            if (ph_o >= 1.0) ph_o -= 1.0;
            xf -= 1.0 / (SLUR_XF * SR);
        }

        /* souffle d'embouchure : chaud, filtré par le tube en bois, voilé sur les doigtés fourchus */
        double pitched = svf(&nz1, w_src, (float)f, 0.962f).bp * 0.070
                       + svf(&nz2, w_src, (float)fmin(2.0 * f, 6000.0), 0.950f).bp * 0.040
                       + svf(&nz3, w_src, (float)fmin(3.0 * f, 7500.0), 0.938f).bp * 0.025;
        double broad_raw = svf(&bb1b, (float)svf(&bb1, w_src, noise_lp, 0.35f).lp, noise_lp, 0.35f).lp;
        double broad_low = svf(&bb2, w_src, 1550.0f, 0.29f).lp;
        nreg_s += (fmin(fmax(1.0 - (m - 66.0) * 0.024, 0.42), 1.0) - nreg_s) * a_reg;
        const double nreg = nreg_s;
        double broad_eff = (broad_raw * nreg + broad_low * (1.0 - nreg) * 1.45);
        {
            double T = (double)SR / f - cl_delay;
            if (T < 2.0) T = 2.0;
            if (T > CB - 2) T = CB - 2;
            double rp = cpos - T;
            if (rp < 0.0) rp += CB;
            int i0 = (int)rp, i1 = (i0 + 1) % CB;
            double fr = rp - i0, d = cbuf[i0] + (cbuf[i1] - cbuf[i0]) * fr;
            comb_lp += (d - comb_lp) * a_cl;
            double y = broad_eff + COMB_G * comb_lp;
            cbuf[cpos] = y;
            cpos = (cpos + 1) % CB;
            broad_eff = y * comb_norm * COMB_GAIN;
            double hi = broad_eff - svf(&pu1, (float)broad_eff, 1800.0f, 0.29f).lp;
            broad_eff += hi * NOISE_PULSE * sin(2.0 * PI * ph);
        }

        double Pae = fmax(Pa, Pe * 0.85);
        double air_k = trav ? 0.72 : NOISE_MODERN_HALL;
        /* traverso : grave (D4–A4) et doigtés fourchus plus soufflés et veloutés ; piano intime */
        double air_p = pow(fmax(Pae, 0.0), trav ? 1.35 : 2.15) * air_k;
        double low_air = 1.18 - 0.24 * fmin(fmax((m - 62.0) / 12.0, 0.0), 1.0)
                              + 0.12 * fmin(fmax((m - 79.0) / 10.0, 0.0), 1.0);
        double target_air_r = trav ? low_air * (1.0 + 0.24 * veil_s) : 1.0;
        air_r_s += (target_air_r - air_r_s) * a_reg;
        air_p *= air_r_s * fmin(fmax(1.0 + note_air_s, 0.45), 1.65);

        double air = (pitched * NOISE_PITCHED * (0.75 + 0.35 * nreg) + broad_eff * NOISE_BROAD) * air_p * 1.65;

        /* souffle d'embouchure soyeux (3.4–8.6 kHz) strictement asservi à la pression + consonne d'attaque */
        {
            ah_seed ^= ah_seed << 13; ah_seed ^= ah_seed >> 17; ah_seed ^= ah_seed << 5;
            float w2 = (float)(ah_seed * (2.0 / 4294967296.0) - 1.0);
            double hf = svf(&ah2, (float)svf(&ah1, w2, 3400.0f, 0.29f).hp, 8600.0f, 0.29f).lp;
            double cons = cons_t < 0.14 ? (1.0 - exp(-cons_t / 0.0025)) * exp(-cons_t / 0.018) : 0.0;
            double tg_cons = fmin(fmax(1.0 + 0.42 * cur_tongue, 0.45), 1.50);
            double hf_env = pow(fmax(Pae, 0.0), 1.60) * (0.88 + 0.20 * veil_s)
                          * fmin(fmax(1.0 + 0.75 * note_air_s, 0.50), 1.55)
                          * (1.0 + (trav ? HF_CONS : 4.0) * tg_cons * cons);
            air += hf * (1.0 + 0.22 * sin(2.0 * PI * ph)) * AIR_HF * hf_env;
        }

        /* bouffée boisée du coup de langue (850–2500 Hz, courte et organique) */
        if (burst_t < 0.09 && burst_for >= 0) {
            const FluteNote *bnt = &notes[burst_for];
            double e = (1.0 - exp(-burst_t / BURST_RISE)) * exp(-burst_t / BURST_DECAY);
            double Pn = bnt->dyn * reg_gain(bnt->midi, trav);
            double sus = pow(fmax(Pn, 0.0), 1.48) * air_k;
            double fc = fmin(fmax(f * 1.80, 850.0), 2500.0);
            double bn = svf(&bu_bp, w_src, (float)fc, 0.50f).bp;
            air += bn * NOISE_BROAD * 2.8 * sus * BURST * burst_g * e;
        }

        /* micro-transitoire tactile de doigt sur le bois (résonance du tuyau au changement de doigté) */
        double key_thump = 0.0;
        if (trav && key_t < 0.022 && cur > 0 && key_jump > 0.5) {
            double ke = (1.0 - exp(-key_t / 0.0010)) * exp(-key_t / 0.0040);
            float kf = (float)fmin(fmax(f * 0.82, 320.0), 860.0);
            double jw = 0.45 + 0.55 * fmin(key_jump / 7.0, 1.0);
            key_thump = svf(&key_f, w_src, kf, 0.76f).bp * ke * 0.0105 * jw * fmax(Pe, 0.28);
        }

        burst_t += 1.0 / SR;
        cons_t += 1.0 / SR;
        chiff_t += 1.0 / SR;
        key_t += 1.0 / SR;

        /* respiration humaine audible (3 formants buccaux : gorge, cavité orale, lèvres) */
        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            double gap_b = ge - gs;
            if ((nt && gap_b > 0.14) || (!nt && ge >= 0.35)) {
                if (inh_for != cur + 1) {
                    inh_for = cur + 1;
                    inh_g = (nt ? 1.0 : 0.65) * (0.78 + 0.34 * fmin(fmax(gauss(), -1.0), 1.4));
                    inh_pitch = 0.92 + 0.16 * fmin(fmax(gauss(), -1.0), 1.0);
                }
                double w0 = nt ? fmax(gs + 0.025, ge - 0.36) : ge - 0.30;
                double w1 = ge - 0.032;
                if (w1 - w0 > 0.08 && t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = pow(sin(PI * x), 0.75) * (0.55 + 0.60 * (1.0 - x));
                    double f1 = svf(&inh_f1, w_src, (float)(470.0 * inh_pitch), 0.45f).bp;
                    double f2 = svf(&inh_f2, w_src, (float)(1320.0 * inh_pitch), 0.55f).bp;
                    double f3 = svf(&inh_f3, w_src, (float)(2650.0 * inh_pitch), 0.48f).bp;
                    double sh = svf(&inh_sh, w_src, 4400.0f, 0.35f).bp;
                    double vocal = 0.42 * f1 + 0.54 * f2 + 0.20 * f3 + 0.04 * sh;
                    inhale = vocal * e * 0.044 * inh_g * (0.88 + 0.12 * vort);
                }
            }
        }

        /* rayonnement acoustique stéréo sans peigne destructif : trous légèrement à droite,
         * embouchure (air/chiff/aigus/respiration) légèrement à gauche */
        double p_pow = pow(Pe, 1.34) * 0.46;
        double body_sig = p_pow * tone_lo + key_thump;
        double emb_sig = p_pow * tone_hi + air + inhale;
        if (trav) {
            double full = body_sig + emb_sig;
            double warm = svf(&body_warm, (float)full, 420.0f, 0.36f).bp;
            double wood = svf(&body_wood, (float)full, 1120.0f, 0.40f).bp;
            double wgrn = svf(&body_grain, (float)full, 2150.0f, 0.42f).bp;
            double pres = svf(&body_pres, (float)full, 3600.0f, 0.42f).bp;
            body_sig += 0.20 * warm + 0.22 * wood + 0.09 * wgrn;
            emb_sig -= 0.16 * pres;
            emb_sig = svf(&body_lp, (float)emb_sig, 8600.0f, 0.29f).lp;
        }
        double out_l = body_sig * 0.94 + emb_sig * 1.12;
        double out_r = body_sig * 1.06 + emb_sig * 0.88;
        buf_put(b, i, (float)out_l, (float)out_r);
    }
}

/* ---------- Salle acoustique (réflexions précoces stéréo + champ diffus) ---------- */

#define ROOM_RT60 2.05f   /* salle baroque chaleureuse et lisible */
#define ROOM_HF 4400.0f   /* absorption naturelle de l'air et des parois */
#ifndef ROOM_WET
#define ROOM_WET 0.34f    /* équilibre concert : enveloppant et cristallin */
#endif

void flute_room(Buffer *dry, Buffer *mix)
{
    flute_room_ex(dry, mix, ROOM_RT60, ROOM_HF, ROOM_WET, 0.020);
}

void flute_room_ex(Buffer *dry, Buffer *mix, float rt60, float hf, float wet_level, double predelay)
{
    size_t frames = dry->len;
    fx_highpass(dry, 120.0f);

    /* Réflexions précoces stéréo large bande (14 trajets asymétriques) :
     * ancrent la flûte stéréo (embouchure + trous) dans un vrai lieu acoustique. */
    static const double er_ms[14] = {
        4.6, 7.3, 10.4, 13.9, 17.1, 20.6, 24.2,
        27.9, 31.6, 35.4, 39.3, 43.2, 47.7, 52.6
    };
    static const float er_pan[14] = {
        -0.80f, 0.76f, 0.52f, -0.62f, 0.88f, -0.85f, 0.36f,
        -0.48f, 0.72f, -0.75f, 0.56f, -0.40f, 0.82f, -0.68f
    };
    static const float er_sgn[14] = {
        1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
        1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f
    };
    double scale = fmin(fmax(predelay / 0.020, 0.35), 1.5);
    Buffer er = buf_new(frames);
    for (int k = 0; k < 14; k++) {
        size_t dl = (size_t)(er_ms[k] * scale * 0.001 * SR);
        size_t itd = (size_t)((0.00040 + 0.00022 * fabs((double)er_pan[k])) * SR);
        size_t d_l = er_pan[k] > 0.0f ? dl + itd : dl;
        size_t d_r = er_pan[k] < 0.0f ? dl + itd : dl;
        float g = (float)(0.29 / pow(1.0 + k * 0.23, 0.84)) * er_sgn[k];
        float gl = g * pan_l(er_pan[k]);
        float gr = g * pan_r(er_pan[k]);
        for (size_t i = (d_l > d_r ? d_l : d_r); i < frames; i++) {
            er.l[i] += dry->l[i - d_l] * gl;
            er.r[i] += dry->r[i - d_r] * gr;
        }
    }
    fx_lowpass(&er, fminf(hf * 2.2f, 10500.0f));
    fx_highpass(&er, 150.0f);

    /* Champ diffus (convolution stéréo) prenant le relais des réflexions précoces */
    Buffer send = buf_new(frames), wet = buf_new(frames);
    size_t pre = (size_t)(predelay * 0.72 * SR);
    for (size_t i = pre; i < frames; i++) {
        send.l[i] = dry->l[i - pre] + 0.40f * er.l[i - pre];
        send.r[i] = dry->r[i - pre] + 0.40f * er.r[i - pre];
    }
    fx_highpass(&send, 175.0f);
    fx_hall(&send, &wet, rt60, hf, 1013);
    fx_lowpass(&wet, fminf(hf * 1.9f, 9000.0f));

    /* Équilibre direct / réflexions précoces / salle */
    float er_level = fminf(wet_level * 1.15f, 0.41f);
    float dry_level = wet_level > 0.25f ? 0.58f : 0.80f;
    buf_mix(mix, dry, dry_level);
    buf_mix(mix, &er, er_level);
    buf_mix(mix, &wet, wet_level);

    buf_free(&er);
    buf_free(&send);
    buf_free(&wet);
}

