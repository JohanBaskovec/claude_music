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
#define TONGUE_GAP 0.026   /* séparation nette et perlée du coup de langue baroque */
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
            /* légère variation humaine (±0.7 dB) ; le vrai relief vient du phrasé musical */
            fn->dyn = st->dyn * dyn_scale * powf(10.0f, (rnd() + rnd() + rnd()) * 0.42f / 27.0f);
            fn->bpos = (float)fmod(st->pos, 4.0);
            fn->qdur = (float)st->dur;
            fn->slur = st->in_slur && !breath;
            fn->trill = trill;
            fn->vib = st->vib;
            fn->scoop = fn->fall = 0.0f;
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

/* Rubato baroque mesuré (BWV 1013) : léger étirement sur le 1er et 3e temps, surtout avant un saut. */
static const double rubato16[16] = {
    1.00, 1.05, 0.99, 1.01, 1.06, 0.94, 0.99, 1.06,
    1.00, 0.97, 0.93, 0.97, 1.08, 0.91, 0.99, 1.08,
};

static double gauss(void) { return (rnd() + rnd() + rnd()) * 0.57735027; } /* écart-type ~1 */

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
        if (idx == 0) f = 1.0 + 0.48 * (0.25 + 0.75 * far);
        else if (idx == 8) f = 1.0 + 0.28 * (0.55 + 0.45 * far);
        else f = rubato16[idx] * (leap >= 10.0 ? 1.06 : 1.0);
    } else {
        int on_bar = fabs(fmod(a->bpos, 4.0)) < 1e-3, on_beat = fabs(a->bpos - round(a->bpos)) < 1e-3;
        f = on_bar ? 1.07 : on_beat ? 1.02 : 1.0;
    }
    return f * (1.0 + 0.025 * gauss());
}

void flute_articulate(FluteNote *notes, int n)
{
    /* rubato + phrasé baroque expressif (seulement pour les partitions avec qdur > 0) */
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
        /* phrasé baroque vivant : relief métrique (notes bonnes / mauvaises), élan sur les
         * sauts montants, détente sur la 2e note liée, arc de phrase sur 2–4 mesures.
         * Borné dans [0.76, 1.24] pour qu'aucune note ne soit jamais étouffée. */
        if (a->qdur > 0.0f) {
            double shape = 1.0;
            int idx = ((int)lround(a->bpos * 4.0)) & 15;
            if (idx == 0) shape *= 1.10;
            else if (idx == 8) shape *= 1.07;
            else if ((idx & 3) == 0) shape *= 1.03;
            else if (idx & 1) shape *= 0.91;

            if (a->slur) shape *= 0.86;
            else if (i + 1 < n && notes[i + 1].slur) shape *= 1.07;

            /* contour mélodique : un sommet local ou saut montant chante davantage */
            if (i > 0) {
                double step = a->midi - notes[i - 1].midi;
                if (step >= 4.0) shape *= 1.07;
                else if (step <= -5.0 && a->midi < 72.0) shape *= 1.06; /* basse polyphonique claire */
            }
            if (i > 0 && i + 1 < n && a->midi > notes[i - 1].midi && a->midi > notes[i + 1].midi)
                shape *= 1.06;
            /* respiration de phrase lente (~2 mesures) */
            shape *= 0.98 + 0.08 * sin(2.0 * PI * (double)i / 28.0);
            shape = fmin(fmax(shape, 0.76), 1.24);
            a->dyn *= (float)shape;
        }
        double nominal_end = a->start + a->dur;
        if (i + 1 < n && notes[i + 1].slur && notes[i + 1].start - nominal_end < 0.02) {
            a->dur = notes[i + 1].start - a->start;
        } else {
            double gap = fmin(TONGUE_GAP, 0.17 * a->dur);
            a->dur -= gap;
        }
    }
}

/* ================= Synthèse ================= */

#define MAX_H 16

static int g_timbre = FLUTE_TRAVERSO;
void flute_set_timbre(int timbre) { g_timbre = timbre; }

/* Niveaux harmoniques mesurés (Iowa ou traverso), interpolés en hauteur et en nuance.
 * x : 0 = pp, 1 = mf, 2 = ff. */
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
            db = out[FT_NH - 1] - 7.0 * (k - FT_NH + 1);
        }
        /* traverso : perce conique en bois — chaleureuse et riche dans le grave/médium,
         * douce, pure et veloutée dans l'aigu (jamais criarde ni nasale) */
        if (g_timbre == FLUTE_TRAVERSO && k >= 1 && k <= 5) {
            double low_warm = fmin(fmax((78.0 - m) / 14.0, 0.0), 1.0);
            double hi_tame = fmin(fmax((86.0 - m) / 12.0, 0.25), 1.0);
            double dyn_bloom = 0.72 + 0.36 * x;
            if (k == 1) db += (5.2 * low_warm + 3.2 * hi_tame) * dyn_bloom;
            else if (k == 2) db += (4.0 * low_warm + 2.4 * hi_tame) * dyn_bloom;
            else if (k == 3) db += (2.4 * low_warm + 1.5 * hi_tame) * dyn_bloom;
            else if (k == 4) db += (1.2 * low_warm + 0.8 * hi_tame) * dyn_bloom;
            else if (k == 5) db += 0.6 * hi_tame * dyn_bloom;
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

/* Réglages acoustiques — stabilité naturelle, couplage jet-tuyau, souffle boisé articulé */
#ifndef VIB_CENTS
#define VIB_CENTS 18.0
#endif
#ifndef VIB_PRESS
#define VIB_PRESS 0.28
#endif
#ifndef TRAV_VIB_CENTS
#define TRAV_VIB_CENTS 10.0
#endif
#ifndef TRAV_VIB_PRESS
#define TRAV_VIB_PRESS 0.24
#endif
#ifndef TRAV_VIB_RATE
#define TRAV_VIB_RATE 5.2
#endif
#ifndef VIB_RATE
#define VIB_RATE 5.5
#endif
#ifndef TRAV_VIB_MIN_DUR
#define TRAV_VIB_MIN_DUR 0.48
#endif

/* Micro-vie humaine : subtile et musicale (zéro chevrotement synthé) */
#ifndef PITCH_DRIFT
#define PITCH_DRIFT 0.015
#endif
#ifndef PITCH_JITTER
#define PITCH_JITTER 0.018
#endif
#ifndef MOD_PITCH_JITTER
#define MOD_PITCH_JITTER 0.013
#endif
#ifndef NOTE_TUNE_SD
#define NOTE_TUNE_SD 0.014
#endif
#ifndef PRESS_DRIFT
#define PRESS_DRIFT 0.028
#endif
#ifndef PRESS_WAVE
#define PRESS_WAVE 0.028
#endif
#ifndef PRESS_JITTER
#define PRESS_JITTER 0.022
#endif
#ifndef TRAV_PRESS_WAVE
#define TRAV_PRESS_WAVE 0.040
#endif
#ifndef TRAV_PRESS_JITTER
#define TRAV_PRESS_JITTER 0.028
#endif
#ifndef PRESS_PITCH
#define PRESS_PITCH 0.10
#endif
#ifndef SHIMMER
#define SHIMMER 0.032
#endif
#ifndef TRAV_SHIMMER
#define TRAV_SHIMMER 0.042
#endif
#ifndef TRAV_FLUTTER
#define TRAV_FLUTTER 0.022
#endif
#ifndef FLUTTER_TAU
#define FLUTTER_TAU 0.026
#endif

/* Articulation baroque perlée & attaque physique (chiff + accrochage du jet) */
#ifndef SLUR_XF
#define SLUR_XF 0.018
#endif
#ifndef TRAV_ATK
#define TRAV_ATK 0.62
#endif
#ifndef REL_TAPER_DB
#define REL_TAPER_DB 11.8   /* relâchement perlé avant le coup de langue suivant */
#endif
#ifndef REL_TAPER_T
#define REL_TAPER_T 0.105
#endif
#ifndef REL_TAPER_FRAC
#define REL_TAPER_FRAC 0.46
#endif
#ifndef REL_PHRASE
#define REL_PHRASE 0.095
#endif
#ifndef REL_AIR
#define REL_AIR 0.065
#endif
#ifndef HARM_BUILD
#define HARM_BUILD 0.30
#endif
#ifndef ATK_TIMBRE
#define ATK_TIMBRE 0.68
#endif
#ifndef ATK_VAR
#define ATK_VAR 0.16
#endif
#ifndef ATK_TILT_DB
#define ATK_TILT_DB 2.8
#endif

/* Souffle : boisé, résonant dans le tuyau, articulé avec chaque note (zéro bruit blanc constant) */
#ifndef NOISE_PITCHED
#define NOISE_PITCHED 0.15  /* air résonant dans le tuyau autour de H1/H2/H3 */
#endif
#ifndef NOISE_BROAD
#define NOISE_BROAD 0.0105  /* turbulence d'embouchure filtrée par le peigne du tube */
#endif
#ifndef NOISE_LP
#define NOISE_LP 3500.0f
#endif
#ifndef NOISE_LP_MOD
#define NOISE_LP_MOD 4600.0f
#endif
#ifndef COMB_G
#define COMB_G 0.80
#endif
#ifndef COMB_LP
#define COMB_LP 2100.0
#endif
#ifndef COMB_GAIN
#define COMB_GAIN 1.40
#endif
#ifndef GAP_AIR
#define GAP_AIR 0.00        /* la langue coupe net le souffle pendant la séparation */
#endif
#ifndef BURST
#define BURST 1.40          /* consonne boisée du coup de langue (950–2500 Hz, courte et douce) */
#endif
#ifndef BURST_LEAD
#define BURST_LEAD 0.015
#endif
#ifndef BURST_RISE
#define BURST_RISE 0.0025
#endif
#ifndef BURST_DECAY
#define BURST_DECAY 0.019
#endif
#ifndef BURST_VAR_DB
#define BURST_VAR_DB 2.4
#endif
#ifndef AIR_HF
#define AIR_HF 0.0018       /* halo d'air soyeux diffusé dans la salle, absent entre les notes */
#endif
#ifndef HF_CONS
#define HF_CONS 6.5         /* attaque douce "d/t" d'embouchure sur ~18 ms */
#endif
#ifndef NOISE_PULSE
#define NOISE_PULSE 0.16    /* couplage de l'air à la phase du jet */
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

    double ph = 0.0, m = notes[0].midi, P = 0.0, trill_ph = 0.0, tune = 0.0;
    double ph_o = 0.0, f_o = 0.0, xf = 0.0, lev_o[MAX_H] = { 0 };
    int H_o = 0;
    const int trav = g_timbre == FLUTE_TRAVERSO;
    const double vib_cents = trav ? TRAV_VIB_CENTS : VIB_CENTS;
    const double vib_press = trav ? TRAV_VIB_PRESS : VIB_PRESS;
    const double vib_rate = trav ? TRAV_VIB_RATE : VIB_RATE;
    double blip = 0.0, vib_ph = 0.0, tau_up = 0.015, burst_t = 1e9, Pa = 0.0;
    double chiff_t = 1e9, chiff_g = 1.0, onset_bend = 0.0, key_t = 1e9;
    int phrase_end = 0;
    double pnom = 0.5;
    SVF bu_bp = { 0 }, bb1 = { 0 }, bb1b = { 0 }, bb2 = { 0 };
    SVF ah1 = { 0 }, ah2 = { 0 }, chiff_f = { 0 }, key_f = { 0 };
    SVF body_warm = { 0 }, body_wood = { 0 }, body_pres = { 0 }, body_lp = { 0 };
    SVF nz1 = { 0 }, nz2 = { 0 }, nz3 = { 0 }, inh1 = { 0 }, inh2 = { 0 }, pu1 = { 0 };
    double cons_t = 1e9;
    unsigned int ah_seed = 0x9E3779B9u;
    int burst_for = -1;
    double burst_g = 1.0, atk_t = ATK_TIMBRE, hb = HARM_BUILD, atk_tilt = 0.0, tilt_t0 = -1.0;
    const double press_wave = trav ? TRAV_PRESS_WAVE : PRESS_WAVE;
    const double press_jit = trav ? TRAV_PRESS_JITTER : PRESS_JITTER;
    const double shimmer = trav ? TRAV_SHIMMER : SHIMMER;
    const double pitch_jit = trav ? PITCH_JITTER : MOD_PITCH_JITTER;
    const double flutter = trav ? TRAV_FLUTTER : 0.0;
    const float noise_lp = trav ? NOISE_LP : NOISE_LP_MOD;
    double lev[MAX_H] = { 0 }, lev_s[MAX_H] = { 0 }, amp_k[MAX_H] = { 0 }, blip_drive = 0.0;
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
    const double a_down = one_pole(0.0065), a_lev = one_pole(0.0022), a_reg = one_pole(0.008), a_hold = one_pole(0.010);
    const double a_slow = one_pole(0.45), a_harm = one_pole(0.18), a_flut = one_pole(FLUTTER_TAU);
    const double a_jit = one_pole(0.024), a_pjit = one_pole(0.028), a_pwave = one_pole(0.11);
    double nreg_s = 1.0, air_r_s = 0.5, pa_gap = 0.0, jet_dc = 0.0;
    const double a_dc = one_pole(0.015);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        /* pré-souffle très bref du coup de langue (juste avant l'attaque) */
        if (cur + 1 < n && burst_for != cur + 1 && !notes[cur + 1].slur) {
            double gap = cur >= 0 ? notes[cur + 1].start - (notes[cur].start + notes[cur].dur) : 1.0;
            double lead = fmin(BURST_LEAD, 0.65 * fmax(gap, 0.0));
            if (t >= notes[cur + 1].start - lead) {
                burst_for = cur + 1;
                burst_t = 0.0;
                burst_g = exp(BURST_VAR_DB / 8.6859 * fmin(fmax(gauss(), -1.4), 1.5));
            }
        }

        while (cur + 1 < n && t >= notes[cur + 1].start) {
            double prev_midi = cur >= 0 ? notes[cur].midi : notes[cur + 1].midi;
            cur++;
            trill_ph = 0.0;
            tune = note_tuning(notes[cur].midi) + NOTE_TUNE_SD * fmin(fmax(gauss(), -2.0), 2.0);
            key_t = 0.0;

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
                onset_bend = (jump > 4.0) ? -0.11 : (jump < -4.0 ? 0.07 : -0.06);
                if (P < 0.22) m = notes[cur].midi + tune + onset_bend;
                if (notes[cur].scoop > 0.0f) m = notes[cur].midi + tune - notes[cur].scoop;
                if (burst_for != cur) {
                    burst_for = cur;
                    burst_t = 0.0;
                    burst_g = exp(BURST_VAR_DB / 8.6859 * fmin(fmax(gauss(), -1.4), 1.5));
                }
                chiff_t = 0.0;
                chiff_g = 0.85 + 0.35 * fmin(fmax(gauss(), -1.2), 1.5);
                atk_t = fmin(fmax(ATK_TIMBRE + ATK_VAR * gauss(), 0.35), 0.95);
                hb = HARM_BUILD * fmin(fmax(1.0 + 0.25 * gauss(), 0.5), 1.6);
                atk_tilt = ATK_TILT_DB * fmin(fmax(gauss(), -1.8), 1.8);
                tilt_t0 = notes[cur].start;
                cons_t = 0.0;
            }
            {
                double regf = fmin(fmax(1.18 - (notes[cur].midi - 62.0) * 0.02, 0.82), 1.22);
                double longness = fmin(fmax((notes[cur].dur - 0.30) / 0.60, 0.0), 1.0);
                regf = 1.0 + (regf - 1.0) * longness;
                tau_up = fmin(fmax(0.075 * notes[cur].dur, 0.009), 0.020) * regf * (trav ? TRAV_ATK : 1.0);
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
                double delay = trav ? 0.14 : 0.09;
                double depth = fmin(fmax((tn - delay) / 0.26, 0.0), 1.0) * nt->vib;
                depth *= 0.88 + 0.14 * wander(&w_vdepth, a_slow);
                vib_ph += (vib_rate + 0.22 * wander(&w_vrate, a_slow)) / SR;
                vib = depth * sin(2.0 * PI * vib_ph);
                vib_a = depth * sin(2.0 * PI * vib_ph + 1.4);
            }
            double reg = reg_gain(nt->midi, trav);
            double unsteady = fmin(fmax(0.6 / fmax(nt->dyn, 0.25), 0.8), 1.3);
            double live = fmin(fmax((tn - 0.04) / 0.22, 0.0), 1.0);
            double pfl = unsteady * (PRESS_DRIFT * drift_p + live * (press_wave * wander(&w_pwave, a_pwave)
                                                                     + press_jit * wander(&w_pjit, a_pjit)));
            pfl = fmin(fmax(pfl, -0.18), 0.18);

            if (nt->dur > 0.35) {
                double u = fmin(tn / nt->dur, 1.0);
                bloom = 0.93 + 0.14 * sin(PI * pow(u, 0.78));
            } else {
                double u = fmin(tn / fmax(nt->dur, 0.05), 1.0);
                bloom = 1.0 + 0.06 * sin(PI * pow(u, 0.7));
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
        int held = sounding && t - nt->start > 3.2 * tau_up;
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
        double r_t = fmin(fmax(Pe / fmax(pnom, 0.05), 0.0), 1.2);
        const double rk = pow(fmin(r_t, 1.0), hb);

        const int H = MAX_H;
        if ((i & 15) == 0) {
            double reg = nt ? reg_gain(nt->midi, trav) : 1.0;
            double Pt = Pe;
            if (nt && sounding && nt->dyn * reg * taper > Pe)
                Pt = Pe + atk_t * (nt->dyn * reg * taper - Pe);
            harm_levels(m, (Pt / reg - 0.35) / 0.25, H, lev);
        }

        double tone = 0.0, build = 1.0;
        double tilt = (tilt_t0 >= 0.0 && t >= tilt_t0 && t - tilt_t0 < 0.25)
                    ? atk_tilt * exp(-(t - tilt_t0) / 0.025) : 0.0;
        double chiff_env = (chiff_t < 0.12)
                         ? (1.0 - exp(-chiff_t / 0.0025)) * exp(-chiff_t / 0.017) * chiff_g : 0.0;
        double w_src = rnd();

        for (int k = 0; k < H; k++) {
            double band = fmin(fmax((13500.0 - (k + 1) * f) / 3000.0, 0.0), 1.0) * build;
            if (tilt != 0.0 && k > 0) band *= pow(10.0, tilt * (k < 2 ? k : 2) / 20.0);
            if (chiff_env > 1e-5 && (k == 1 || k == 2)) {
                double c_add = (k == 1 ? 0.13 : 0.055) * chiff_env * fmin(Pe / 0.42, 1.3);
                band += c_add;
            }
            build *= rk;
            lev_s[k] += (band * lev[k] - lev_s[k]) * a_lev;
            double h_scale = 1.0 + 0.24 * (k < 6 ? k : 6);
            double mod = 1.0 + shimmer * h_scale * wander(&w_harm[k + 1], a_harm)
                             + (flutter > 0.0 ? flutter * h_scale * wander(&w_flut[k + 1], a_flut) : 0.0);
            if (mod < 0.65) mod = 0.65;
            if (mod > 1.35) mod = 1.35;
            double ak = lev_s[k] * mod;
            amp_k[k] = ak;
            if (lev_s[k] > 1e-9) tone += ak * sin(2.0 * PI * fmod((k + 1) * ph, 1.0));
        }

        /* couplage non-linéaire du jet : adouci dans l'aigu pour préserver la pureté veloutée */
        {
            double hi_soft = fmin(fmax((88.0 - m) / 14.0, 0.45), 1.0);
            double jet_turb = svf(&chiff_f, w_src, (float)fmin(f * 2.1, 2900.0), 0.72f).bp;
            double drive = (trav ? 0.68 * hi_soft : 0.85) * fmin(Pe / 0.58, 1.45);
            double u_jet = sin(2.0 * PI * ph) + 0.15 * sin(4.0 * PI * ph + 0.35)
                         + 0.08 * jet_turb * (0.45 + 2.2 * chiff_env);
            double asym = trav ? 0.18 * hi_soft : 0.12;
            double q_nl = tanh(drive * (u_jet + asym)) - tanh(drive * asym);
            jet_dc += (q_nl - jet_dc) * a_dc;
            q_nl -= jet_dc;
            tone = tone * 0.83 + (q_nl / fmax(drive, 0.15)) * 0.17;
        }

        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        if (xf > 0.0) {
            double g_new = 0.5 - 0.5 * cos(PI * (1.0 - xf)), g_old = 1.0 - g_new;
            double old = 0.0;
            for (int k = 0; k < H_o; k++)
                if (lev_o[k] != 0.0) old += lev_o[k] * sin(2.0 * PI * fmod((k + 1) * ph_o, 1.0));
            tone = tone * g_new + old * g_old;
            ph_o += f_o / SR;
            if (ph_o >= 1.0) ph_o -= 1.0;
            xf -= 1.0 / (SLUR_XF * SR);
        }

        /* souffle d'embouchure : chaud, filtré par le tube, coupé pendant les coups de langue */
        double pitched = svf(&nz1, w_src, (float)f, 0.972f).bp * 0.055
                       + svf(&nz2, w_src, (float)fmin(2.0 * f, 6000.0), 0.962f).bp * 0.036
                       + svf(&nz3, w_src, (float)fmin(3.0 * f, 7500.0), 0.950f).bp * 0.018;
        double broad_raw = svf(&bb1b, (float)svf(&bb1, w_src, noise_lp, 0.35f).lp, noise_lp, 0.35f).lp;
        double broad_low = svf(&bb2, w_src, 1450.0f, 0.29f).lp;
        nreg_s += (fmin(fmax(1.0 - (m - 66.0) * 0.028, 0.38), 1.0) - nreg_s) * a_reg;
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
        double air_p = pow(fmax(Pae, 0.0), trav ? 1.85 : 2.2) * air_k;
        air_r_s += ((trav ? 0.58 + 0.42 * fmin(fmax((m - 70.0) / 8.0, 0.0), 1.0) : 1.0) - air_r_s) * a_reg;
        air_p *= air_r_s;

        double air = (pitched * NOISE_PITCHED * nreg + broad_eff * NOISE_BROAD) * air_p * 1.80;

        /* air aigu soyeux : suit strictement le souffle + légère consonne d'attaque (zéro bruit continu) */
        {
            ah_seed ^= ah_seed << 13; ah_seed ^= ah_seed >> 17; ah_seed ^= ah_seed << 5;
            float w2 = (float)(ah_seed * (2.0 / 4294967296.0) - 1.0);
            double hf = svf(&ah2, (float)svf(&ah1, w2, 4200.0f, 0.29f).hp, 10500.0f, 0.29f).lp;
            double cons = cons_t < 0.14 ? (1.0 - exp(-cons_t / 0.0025)) * exp(-cons_t / 0.017) : 0.0;
            double hf_env = pow(fmax(Pae, 0.0), 1.85) * (1.0 + (trav ? HF_CONS : 4.0) * cons);
            air += hf * (1.0 + 0.14 * sin(2.0 * PI * ph)) * AIR_HF * hf_env;
        }

        /* bouffée boisée du coup de langue (950–2500 Hz, courte et douce) */
        if (burst_t < 0.09 && burst_for >= 0) {
            const FluteNote *bnt = &notes[burst_for];
            double e = (1.0 - exp(-burst_t / BURST_RISE)) * exp(-burst_t / BURST_DECAY);
            double Pn = bnt->dyn * reg_gain(bnt->midi, trav);
            double sus = pow(fmax(Pn, 0.0), 1.75) * air_k;
            double fc = fmin(fmax(f * 1.85, 950.0), 2500.0);
            double bn = svf(&bu_bp, w_src, (float)fc, 0.52f).bp;
            air += bn * NOISE_BROAD * 2.7 * sus * BURST * burst_g * e;
        }

        /* micro-transitoire tactile de trou bouché (corps en bois) */
        double key_thump = 0.0;
        if (key_t < 0.025 && cur > 0) {
            double ke = (1.0 - exp(-key_t / 0.0012)) * exp(-key_t / 0.0045);
            key_thump = svf(&key_f, w_src, 420.0f, 0.65f).bp * ke * 0.0026 * fmax(Pe, 0.25);
        }

        burst_t += 1.0 / SR;
        cons_t += 1.0 / SR;
        chiff_t += 1.0 / SR;
        key_t += 1.0 / SR;

        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            if (ge - gs > 0.18) {
                double w0 = fmax(gs + 0.12, ge - 0.38), w1 = ge - 0.03;
                if (w1 - w0 > 0.10 && t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = sin(PI * x) * (0.6 + 0.4 * x);
                    double lo = svf(&inh2, (float)svf(&inh1, w_src, 800.0f, 0.3f).lp, 800.0f, 0.3f).lp;
                    inhale = lo * e * 0.009;
                }
            }
        }

        /* formants acoustiques du corps en bois (chaleur + noyau boisé 1.25 kHz + douceur aiguë) */
        double sig = pow(Pe, 1.32) * tone * 0.45 + air + key_thump + inhale;
        if (trav) {
            double warm = svf(&body_warm, (float)sig, 460.0f, 0.35f).bp;
            double wood = svf(&body_wood, (float)sig, 1250.0f, 0.40f).bp;
            double pres = svf(&body_pres, (float)sig, 4000.0f, 0.42f).bp;
            sig = sig + 0.15 * warm + 0.13 * wood - 0.11 * pres;
            sig = svf(&body_lp, (float)sig, 10800.0f, 0.29f).lp;
        }
        buf_put(b, i, (float)sig, (float)sig);
    }
}

/* ---------- Salle acoustique (réflexions précoces stéréo + champ diffus) ---------- */

#define ROOM_RT60 1.95f   /* salle baroque chaleureuse et lisible */
#define ROOM_HF 4500.0f   /* absorption naturelle de l'air et des parois */
#ifndef ROOM_WET
#define ROOM_WET 0.31f    /* équilibre concert : enveloppant sans noyer les doubles-croches */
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
     * elles diffusent naturellement aussi l'air d'embouchure (plus de souffle sec mono). */
    static const double er_ms[14] = {
        4.9, 7.6, 10.7, 14.1, 17.3, 20.8, 24.4,
        28.1, 31.8, 35.6, 39.5, 43.4, 47.9, 52.8
    };
    static const float er_pan[14] = {
        -0.78f, 0.74f, 0.50f, -0.60f, 0.86f, -0.84f, 0.34f,
        -0.46f, 0.70f, -0.73f, 0.54f, -0.38f, 0.80f, -0.66f
    };
    static const float er_sgn[14] = {
        1.0f, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f,
        1.0f, -1.0f, -1.0f, 1.0f, -1.0f, 1.0f, -1.0f
    };
    double scale = fmin(fmax(predelay / 0.020, 0.35), 1.5);
    Buffer er = buf_new(frames);
    for (int k = 0; k < 14; k++) {
        size_t dl = (size_t)(er_ms[k] * scale * 0.001 * SR);
        size_t itd = (size_t)((0.00038 + 0.00020 * fabs((double)er_pan[k])) * SR);
        size_t d_l = er_pan[k] > 0.0f ? dl + itd : dl;
        size_t d_r = er_pan[k] < 0.0f ? dl + itd : dl;
        float g = (float)(0.27 / pow(1.0 + k * 0.24, 0.84)) * er_sgn[k];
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
        send.l[i] = dry->l[i - pre] + 0.36f * er.l[i - pre];
        send.r[i] = dry->r[i - pre] + 0.36f * er.r[i - pre];
    }
    fx_highpass(&send, 175.0f);
    fx_hall(&send, &wet, rt60, hf, 1013);
    fx_lowpass(&wet, fminf(hf * 1.9f, 9000.0f));

    /* Équilibre direct / réflexions précoces / salle */
    float er_level = fminf(wet_level * 1.05f, 0.36f);
    float dry_level = wet_level > 0.25f ? 0.66f : 0.80f;
    buf_mix(mix, dry, dry_level);
    buf_mix(mix, &er, er_level);
    buf_mix(mix, &wet, wet_level);

    buf_free(&er);
    buf_free(&send);
    buf_free(&wet);
}

