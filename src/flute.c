/*
 * flute.c — lecteur de partition texte et modèle de flûte traversière.
 *
 * Le modèle est "spectral" : on reconstruit ce qu'on mesure sur une vraie flûte.
 *  - Un son presque sinusoïdal, dont les harmoniques dépendent du registre
 *    (grave riche et voilé, aigu presque pur) et de la pression du souffle.
 *  - Chaque harmonique fluctue légèrement et indépendamment (rien n'est figé).
 *  - Du bruit de souffle : turbulence étroite autour des premiers harmoniques,
 *    plus un fond doux coupé dans l'aigu.
 *  - Deux timbres : flûte moderne (Iowa) ou traverso baroque (enregistrement de BWV 1013),
 *    avec la justesse propre à chaque doigté du traverso.
 *  - Le coup de langue : la pression baisse puis remonte, avec une petite bouffée d'air ;
 *    le timbre de la note est là dès les premières millisecondes.
 *  - En fin de phrase, le son s'éteint en ~100 ms et l'air un peu après lui.
 *  - Les liaisons : l'ancienne note s'efface pendant que la nouvelle s'installe (~30 ms),
 *    sans réattaque ni glissando.
 *  - Le rubato mesuré : on s'attarde sur le premier et le troisième temps, d'autant plus
 *    que la note suivante est loin (basse d'une polyphonie implicite).
 *  - Le vibrato (~5.5 Hz, hauteur et intensité déphasées) n'arrive que sur les notes longues,
 *    et rarement sur le traverso.
 *  - Les trilles commencent sur la note supérieure et accélèrent.
 *  - Les inspirations sont audibles dans les silences.
 */
#include "synth.h"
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
    char *copy = strdup(score);
    for (char *tok = strtok(copy, " \t\n"); tok; tok = strtok(NULL, " \t\n")) {
        if (tok[0] == '@') { st->dyn = (float)atof(tok + 1); continue; }
        if (tok[0] == '*') { st->stretch = atof(tok + 1); continue; }
        if (tok[0] == '~' && tok[1] == 'v') { st->vib = (float)atof(tok + 2); continue; }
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

        /* le rubato est appliqué plus tard (flute_articulate), quand on connaît la note suivante */
        double nominal = st->dur * 60.0 / st->bpm * st->stretch;
        if (fermata) nominal *= 1.8;
        if (breath) st->sec += 0.24; /* le flûtiste "vole" du temps pour respirer */

        if (!rest && n < max) {
            FluteNote *fn = &out[n++];
            fn->start = st->sec;
            fn->dur = nominal;
            fn->midi = midi;
            /* mesuré : le temps fort n'est pas plus fort (l'accent est dans la durée) ;
             * d'une note à l'autre le niveau varie de quelques dB */
            fn->dyn = st->dyn * dyn_scale * powf(10.0f, (rnd() + rnd() + rnd()) * 2.5f / 27.0f);
            fn->bpos = (float)fmod(st->pos, 4.0);
            fn->qdur = (float)st->dur;
            fn->slur = st->in_slur && !breath;
            fn->trill = trill;
            fn->vib = st->vib;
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
/* Rubato mesuré sur l'enregistrement de BWV 1013 (tools/perf_analyze.py) : durée d'une
 * double croche selon sa place dans la mesure, rapportée au tempo local. Les positions 0 et 8
 * (1er et 3e temps) dépendent du saut vers la note suivante, voir rubato_factor. */
static const double rubato16[16] = {
    1.00, 1.06, 0.99, 1.02, 1.07, 0.92, 0.98, 1.09,
    1.00, 0.96, 0.91, 0.95, 1.12, 0.86, 0.98, 1.12,
};

static double gauss(void) { return rnd() + rnd() + rnd(); } /* écart-type ~1 */

static double rubato_factor(const FluteNote *a, const FluteNote *next)
{
    double leap = next ? fabs(next->midi - a->midi) : 0.0;
    double far = fmin(fmax((leap - 2.0) / 6.0, 0.0), 1.0);
    double pos16 = a->bpos * 4.0;
    int idx = (int)lround(pos16);
    int on_grid = fabs(pos16 - idx) < 1e-3;
    idx &= 15;
    double f;
    if (a->qdur <= 0.26f && on_grid) {
        if (idx == 0) f = 1.0 + 0.80 * (0.2 + 0.8 * far);       /* 1.16 conjoint, 1.80 saut */
        else if (idx == 8) f = 1.0 + 0.42 * (0.55 + 0.45 * far); /* 1.23 conjoint, 1.42 saut */
        else f = rubato16[idx] * (leap >= 10.0 ? 1.08 : 1.0);
    } else {
        int on_bar = fabs(fmod(a->bpos, 4.0)) < 1e-3, on_beat = fabs(a->bpos - round(a->bpos)) < 1e-3;
        f = on_bar ? 1.08 : on_beat ? 1.03 : 1.0;
    }
    return f * (1.0 + 0.05 * gauss());
}

void flute_articulate(FluteNote *notes, int n)
{
    /* rubato : chaque intervalle entre deux attaques est étiré ou resserré, puis le tout est
     * remis au tempo demandé (le facteur moyen vaut 1) */
    if (n > 1) {
        double *f = malloc(sizeof(double) * (size_t)n), mean = 0.0;
        int cnt = 0;
        for (int i = 0; i < n; i++) {
            f[i] = notes[i].qdur > 0.0f ? rubato_factor(&notes[i], i + 1 < n ? &notes[i + 1] : NULL) : 1.0;
            if (notes[i].qdur > 0.0f) { mean += f[i]; cnt++; }
        }
        mean = cnt ? mean / cnt : 1.0;
        double shift = 0.0;
        for (int i = 0; i < n; i++) {
            double fi = notes[i].qdur > 0.0f ? f[i] / mean : 1.0;
            double gap = i + 1 < n ? notes[i + 1].start - notes[i].start : notes[i].dur;
            notes[i].start += shift;
            notes[i].dur *= fi;
            shift += gap * (fi - 1.0);
        }
        free(f);
    }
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

static int g_timbre = FLUTE_TRAVERSO;
void flute_set_timbre(int timbre) { g_timbre = timbre; }

/* Niveaux harmoniques mesurés (Iowa ou traverso), interpolés en hauteur et en nuance.
 * x : 0 = pp, 1 = mf, 2 = ff. Les harmoniques au-delà de la table décroissent de 6 dB. */
static void harm_levels(double m, double x, int H, double *out)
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
    for (int k = 0; k < H; k++) {
        double db;
        if (k < FT_NH) {
            double a = tab[d0][i0][k] * (1 - fi) + tab[d0][i0 + 1][k] * fi;
            double b = tab[d0 + 1][i0][k] * (1 - fi) + tab[d0 + 1][i0 + 1][k] * fi;
            db = a * (1 - fx) + b * fx;
        } else {
            db = out[FT_NH - 1] - 6.0 * (k - FT_NH + 1);
        }
        out[k] = db;
    }
    for (int k = 0; k < H; k++) {
        out[k] = pow(10.0, out[k] / 20.0);
        norm += out[k] * out[k];
    }
    norm = 1.0 / sqrt(norm); /* énergie totale constante : le volume dépend du souffle, pas du timbre */
    for (int k = 0; k < H; k++) out[k] *= norm;
}

/* Réglages calibrés sur les enregistrements (tools/flute_compare.sh) */
#ifndef VIB_CENTS
#define VIB_CENTS 26.0     /* ampleur du vibrato en hauteur (cents, crête, pour vib = 1) */
#endif
#ifndef VIB_PRESS
#define VIB_PRESS 0.54     /* ampleur du vibrato en souffle */
#endif
#ifndef PITCH_DRIFT
#define PITCH_DRIFT 0.03   /* dérive lente de justesse (demi-tons) */
#endif
#ifndef PRESS_DRIFT
#define PRESS_DRIFT 0.04   /* dérive lente du souffle */
#endif
#ifndef SHIMMER
#define SHIMMER 0.09       /* fluctuation propre de chaque harmonique */
#endif
#ifndef NOISE_PITCHED
#define NOISE_PITCHED 0.15 /* turbulence autour des harmoniques */
#endif
#ifndef NOISE_BROAD
#define NOISE_BROAD 0.02   /* souffle large bande */
#endif
#ifndef NOISE_LP
#define NOISE_LP 5000.0f   /* coupure du souffle large bande */
#endif
/* traverso (enregistrement de BWV 1013) */
#ifndef PITCH_JITTER
#define PITCH_JITTER 0.11  /* instabilité rapide de hauteur (demi-tons) */
#endif
#ifndef NOTE_TUNE_SD
#define NOTE_TUNE_SD 0.05  /* justesse d'une note à l'autre, en plus de celle du doigté (demi-tons) */
#endif
#ifndef SLUR_XF
#define SLUR_XF 0.030      /* fondu entre deux notes liées (s) */
#endif
#ifndef TRAV_VIB_CENTS
#define TRAV_VIB_CENTS 8.0 /* le vibrato du traverso est surtout d'intensité */
#endif
#ifndef NOISE_EXP_TRAV
#define NOISE_EXP_TRAV 1.4 /* souffle ~ pression^1.4 (le son suit pression^1.35) */
#endif
#ifndef TRAV_VIB_RATE
#define TRAV_VIB_RATE 5.4
#endif
/* mesuré sur cinq flûtistes en concert (BWV 1013, Syrinx, Stamitz, Karg-Elert) */
#ifndef VIB_RATE
#define VIB_RATE 5.5       /* vibrato de la flûte moderne (Hz) */
#endif
#ifndef TRAV_VIB_MIN_DUR
#define TRAV_VIB_MIN_DUR 0.75 /* le traverso ne vibre que sur les notes vraiment longues */
#endif
#ifndef BURST
#define BURST 1.6          /* bouffée d'air de l'attaque, relative au souffle tenu */
#endif
#ifndef ATK_TIMBRE
#define ATK_TIMBRE 0.7     /* 0 : le timbre suit la pression (attaque terne) ; 1 : timbre tenu d'emblée */
#endif
#ifndef REL_PHRASE
#define REL_PHRASE 0.06    /* fin de phrase : le son s'éteint en ~60 ms (constante de temps)... */
#endif
#ifndef REL_AIR
#define REL_AIR 0.12       /* ...et l'air un peu après lui */
#endif
#ifndef NOISE_MODERN_HALL
#define NOISE_MODERN_HALL 0.5 /* en salle, la flûte moderne souffle ~6 dB de moins que de près (Iowa) */
#endif

static double note_tuning(double midi)
{
    if (g_timbre != FLUTE_TRAVERSO) return 0.0;
    int i = (int)lround(midi) - FT_MIDI_LO;
    if (i < 0) i = 0;
    if (i > FT_MIDI_HI - FT_MIDI_LO) i = FT_MIDI_HI - FT_MIDI_LO;
    return traverso_cents[i] / 100.0;
}

static double one_pole(double tau) { return 1.0 - exp(-1.0 / (tau * SR)); }

/* Bruit "lent" : bruit blanc passé dans deux filtres passe-bas, puis remis à un
 * écart-type de 1. Pour deux pôles identiques de coefficient a (petit), la variance
 * de sortie vaut ~a/4 fois celle de l'entrée (rnd : écart-type 1/sqrt(3)). */
typedef struct { double s1, s2; } Wander;
static double wander(Wander *w, double a)
{
    w->s1 += a * (rnd() - w->s1);
    w->s2 += a * (w->s1 - w->s2);
    return w->s2 * sqrt(3.0) / sqrt(a / 4.0);
}

void flute_render(Buffer *b, const FluteNote *notes, int n)
{
    if (n == 0) return;
    size_t len = (size_t)((notes[n - 1].start + notes[n - 1].dur + 1.0) * SR);
    if (len > b->len) len = b->len;

    double ph = 0.0, m = notes[0].midi, P = 0.0, trill_ph = 0.0, tune = 0.0;
    double ph_o = 0.0, f_o = 0.0, xf = 0.0, lev_o[MAX_H] = { 0 };
    int H_o = 0;
    const int trav = g_timbre == FLUTE_TRAVERSO;
    const double vib_cents = trav ? TRAV_VIB_CENTS : VIB_CENTS, vib_rate = trav ? TRAV_VIB_RATE : VIB_RATE;
    double blip = 0.0, vib_ph = 0.0, tau_up = 0.03, burst_t = 1e9, Pa = 0.0;
    int phrase_end = 0;
    SVF bu1 = { 0 };
    double lev[MAX_H] = { 0 }, lev_s[MAX_H] = { 0 };
    Wander w_pitch = { 0 }, w_press = { 0 }, w_vrate = { 0 }, w_vdepth = { 0 }, w_jit = { 0 }, w_harm[MAX_H + 1];
    memset(w_harm, 0, sizeof w_harm);
    SVF nz1 = { 0 }, nz2 = { 0 }, nz3 = { 0 }, bb1 = { 0 }, bb2 = { 0 }, inh1 = { 0 }, inh2 = { 0 };
    int cur = -1;
    const double a_down = one_pole(0.013), a_lev = one_pole(0.002);
    const double a_slow = one_pole(0.35), a_harm = one_pole(0.12), a_jit = one_pole(0.015);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        while (cur + 1 < n && t >= notes[cur + 1].start) {
            cur++;
            trill_ph = 0.0;
            tune = note_tuning(notes[cur].midi) + NOTE_TUNE_SD * gauss();
            if (notes[cur].slur) {
                blip = 1.0;
                /* liaison : l'ancienne note continue de sonner et s'efface pendant le fondu */
                if (P > 0.02 && !notes[cur].trill) {
                    ph_o = ph;
                    f_o = 440.0 * pow(2.0, (m - 69.0) / 12.0);
                    H_o = MAX_H;
                    memcpy(lev_o, lev_s, sizeof lev_o);
                    xf = 1.0;
                    m = notes[cur].midi + tune;
                    ph = rnd() * 0.5 + 0.5;
                }
            } else {
                if (P < 0.2) m = notes[cur].midi + tune - 0.12; /* attaque à peine par en dessous */
                burst_t = 0.0; /* coup de langue : bouffée d'air (consonne "t"/"d") */
            }
            /* attaque mesurée en concert : H1 monte de -20 à -3 dB en 22–45 ms ;
             * un peu plus lente dans le grave et sur les notes longues */
            {
                double regf = fmin(fmax(1.5 - (notes[cur].midi - 60.0) * 0.04, 0.7), 1.5);
                double longness = fmin(fmax((notes[cur].dur - 0.3) / 0.7, 0.0), 1.0);
                regf = 1.0 + (regf - 1.0) * longness;
                tau_up = fmin(fmax(0.1 * notes[cur].dur, 0.011), 0.025) * regf;
            }
            /* la note est-elle suivie d'un silence ? alors elle s'éteint doucement (fin de phrase) */
            {
                double end = notes[cur].start + notes[cur].dur;
                phrase_end = cur + 1 >= n || notes[cur + 1].start - end > 0.1;
            }
        }

        const FluteNote *nt = cur >= 0 ? &notes[cur] : NULL;
        int sounding = nt && t < nt->start + nt->dur;

        double drift_f = wander(&w_pitch, a_slow);
        double drift_p = wander(&w_press, a_slow);

        double target_m = nt ? nt->midi + tune : m;
        double target_p = 0.0;
        if (nt && sounding) {
            double tn = t - nt->start;
            double vib = 0.0, vib_a = 0.0;
            if (nt->trill) {
                double x = tn / nt->dur;
                if (x < 0.78) {
                    trill_ph += (7.5 + 6.0 * x / 0.78) / SR;
                    if (((int)trill_ph) % 2 == 0) target_m = nt->midi + nt->trill;
                }
            } else if (nt->dur > (trav ? TRAV_VIB_MIN_DUR : 0.42) && nt->vib > 0.0f) {
                /* vibrato mesuré en concert : ~5.5 Hz, ±12 cents, ±2.5 dB, installé en ~0.3 s ;
                 * vitesse et ampleur qui flottent */
                double depth = fmin(fmax((tn - 0.08) / 0.3, 0.0), 1.0) * nt->vib;
                depth *= 0.85 + 0.2 * wander(&w_vdepth, a_slow);
                vib_ph += (vib_rate + 0.3 * wander(&w_vrate, a_slow)) / SR;
                vib = depth * sin(2.0 * PI * vib_ph);
                /* mesuré : intensité et hauteur ne varient pas en phase (corrélation ~0.3) */
                vib_a = depth * sin(2.0 * PI * vib_ph + 1.6);
            }
            double reg = 0.82 + 0.3 * (nt->midi - 62.0) / 24.0;
            /* plus on joue doucement, moins le souffle est stable */
            double unsteady = fmin(pow(0.6 / fmax(nt->dyn, 0.2), 2.0), 3.0);
            target_p = nt->dyn * reg * (1.0 + VIB_PRESS * vib_a + PRESS_DRIFT * unsteady * drift_p);
            target_m += vib_cents / 100.0 * vib + PITCH_DRIFT * drift_f;
            if (trav) target_m += PITCH_JITTER * wander(&w_jit, a_jit);
        }

        m += (target_m - m) * one_pole(nt && nt->trill ? 0.0025 : 0.006);
        double a_rel = phrase_end ? one_pole(REL_PHRASE) : a_down;
        P += (target_p - P) * (target_p > P ? one_pole(tau_up) : a_rel);
        /* l'air : même attaque, mais en fin de phrase il continue un peu après le son */
        Pa += (target_p - Pa) * (target_p > Pa ? one_pole(tau_up) : (phrase_end ? one_pole(REL_AIR) : a_down));
        blip *= 1.0 - one_pole(0.015);
        double Pe = P * (1.0 - 0.08 * blip);
        if (Pe < 0.0) Pe = 0.0;

        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);

        /* spectre mesuré : position en nuance déduite du souffle (une attaque commence "pp") */
        /* toutes les harmoniques sont toujours calculées ; celles qui approchent de l'aigu
         * extrême s'effacent progressivement (11–14 kHz) : un changement de note ne fait
         * jamais apparaître ou disparaître une harmonique d'un coup (clic) */
        const int H = MAX_H;
        if ((i & 15) == 0) {
            double reg = nt ? 0.82 + 0.3 * (nt->midi - 62.0) / 24.0 : 1.0;
            /* mesuré : dès les 25 premières ms, le timbre est presque celui de la note tenue */
            double Pt = Pe;
            if (nt && sounding && nt->dyn * reg > Pe) Pt = Pe + ATK_TIMBRE * (nt->dyn * reg - Pe);
            harm_levels(m, (Pt / reg - 0.35) / 0.25, H, lev);
        }
        double tone = 0.0;
        for (int k = 0; k < H; k++) {
            lev_s[k] += (lev[k] - lev_s[k]) * a_lev; /* lissage : pas de crépitement */
            double band = fmin(fmax((14000.0 - (k + 1) * f) / 3000.0, 0.0), 1.0);
            double ak = band * lev_s[k] * (1.0 + SHIMMER * sqrt(k + 1.0) * wander(&w_harm[k + 1], a_harm));
            if (band > 0.0) tone += ak * sin(2.0 * PI * fmod((k + 1) * ph, 1.0));
        }
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        /* fondu de liaison : cos / sin, puissance constante */
        if (xf > 0.0) {
            double g_new = sin(0.5 * PI * (1.0 - xf)), g_old = cos(0.5 * PI * (1.0 - xf));
            double old = 0.0;
            for (int k = 0; k < H_o; k++) {
                double band = fmin(fmax((14000.0 - (k + 1) * f_o) / 3000.0, 0.0), 1.0);
                if (band > 0.0) old += band * lev_o[k] * sin(2.0 * PI * fmod((k + 1) * ph_o, 1.0));
            }
            tone = tone * g_new + old * g_old;
            ph_o += f_o / SR;
            if (ph_o >= 1.0) ph_o -= 1.0;
            xf -= 1.0 / (SLUR_XF * SR);
        }

        /* souffle : surtout une turbulence étroite autour des premiers harmoniques,
         * plus un fond doux coupé au-dessus de ~3.5 kHz (plus de "cymbale") */
        float w = rnd();
        double pitched = svf(&nz1, w, (float)f, 0.975f).bp * 0.05
                       + svf(&nz2, w, (float)(2.0 * f), 0.97f).bp * 0.035
                       + svf(&nz3, w, (float)(3.0 * f), 0.96f).bp * 0.02;
        double broad = svf(&bb1, w, NOISE_LP, 0.29f).lp;
        double broad_low = svf(&bb2, w, 1500.0f, 0.29f).lp;
        /* mesuré : le souffle relatif augmente avec la nuance (~+9 dB de pp à ff)
         * et diminue dans l'aigu */
        double nreg = fmin(fmax(1.0 - (m - 66.0) * 0.03, 0.3), 1.0);
        /* dans l'aigu, on garde la partie grave du souffle et on atténue le reste */
        double broad_eff = broad * nreg + broad_low * (1.0 - nreg) * 1.6;
        /* flûte moderne (Iowa) : le souffle relatif augmente avec la nuance ; traverso (BWV 1013) :
         * mesuré à peu près constant, donc il suit le son */
        double Pae = fmax(Pa, Pe);
        double air_k = trav ? pow(0.6, 2.5 - NOISE_EXP_TRAV) : NOISE_MODERN_HALL;
        double air_p = trav ? pow(Pae, NOISE_EXP_TRAV) * air_k : pow(Pae, 2.5) * air_k;
        /* traverso : mesuré ~6 dB moins soufflé que la flûte moderne dans le grave et le médium */
        double air_r = trav ? 0.5 + 0.5 * fmin(fmax((m - 72.0) / 6.0, 0.0), 1.0) : 1.0;
        air_p *= air_r;
        double air = (pitched * NOISE_PITCHED * nreg + broad_eff * NOISE_BROAD) * air_p * 2.15;
        /* bouffée d'air du coup de langue : mesurée +3 à +5 dB au-dessus du souffle tenu,
         * pendant ~20 ms ; montée de 3 ms (pas de clic), bruit doux sans résonance */
        if (burst_t < 0.08 && nt) {
            double e = (1.0 - exp(-burst_t / 0.003)) * exp(-burst_t / 0.018);
            double reg = 0.82 + 0.3 * (nt->midi - 62.0) / 24.0, Pn = nt->dyn * reg;
            double sus = (trav ? pow(Pn, NOISE_EXP_TRAV) : pow(Pn, 2.5)) * air_k * air_r;
            double bn = svf(&bu1, w, 3500.0f, 0.2f).lp;
            air += (broad_eff * 0.6 + bn * 0.4) * NOISE_BROAD * 2.15 * sus * BURST * e * 2.0;
        }
        burst_t += 1.0 / SR;

        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            if (ge - gs > 0.15) {
                double w0 = fmax(gs + 0.12, ge - 0.42), w1 = ge - 0.03;
                if (w1 - w0 > 0.1 && t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = sin(PI * x) * (0.6 + 0.4 * x);
                    inhale = (svf(&inh1, w, 1100.0f, 0.25f).bp * 0.8 + svf(&inh2, w, 2500.0f, 0.1f).lp * 0.15) * e * 0.035;
                }
            }
        }

        double out = pow(Pe, 1.35) * tone * 0.42 + air + inhale;
        buf_put(b, i, (float)out, (float)out);
    }
}
