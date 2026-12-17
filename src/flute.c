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
#define TONGUE_GAP 0.010   /* silence du coup de langue entre deux notes détachées (s) : court, car la
                            * note s'est déjà presque éteinte (REL_TAPER_*) */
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
            /* mesuré : le temps fort n'est pas plus fort (l'accent est dans la durée) ;
             * d'une note à l'autre le niveau varie de quelques dB */
            fn->dyn = st->dyn * dyn_scale * powf(10.0f, (rnd() + rnd() + rnd()) * 2.5f / 27.0f);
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
            double gap = fmin(TONGUE_GAP, 0.2 * a->dur); /* coup de langue doux, "du" plutôt que "tu" */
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
/* la vie d'une note tenue, mesurée (tools/fluct_analyze.py) : le souffle n'est jamais stable,
 * lentement (< 3 Hz) comme vite (3–40 Hz) ; le traverso de BWV 1013 bien plus que les flûtes
 * modernes (niveau de H1 : ±1.4 à 2 dB selon la vitesse, contre ±0.5 à 1.6) */
#ifndef PRESS_WAVE
#define PRESS_WAVE 0.05    /* ondulation du souffle (corrélée sur ~60 ms : 1–5 Hz) */
#endif
#ifndef PRESS_JITTER
#define PRESS_JITTER 0.06  /* fluctuation rapide du souffle (corrélée sur ~20 ms) */
#endif
#ifndef TRAV_PRESS_WAVE
#define TRAV_PRESS_WAVE 0.14
#endif
#ifndef TRAV_PRESS_JITTER
#define TRAV_PRESS_JITTER 0.30 /* mesuré dans la note (BWV 1013) : H1 bouge de ~1.5–2 dB, la hauteur de ~9 cents en rapide */
#endif
#ifndef PRESS_PITCH
#define PRESS_PITCH 0.25   /* souffler plus fort fait monter la note (demi-ton par +100 % de souffle) */
#endif
#ifndef MOD_PITCH_JITTER
#define MOD_PITCH_JITTER 0.04 /* instabilité rapide de hauteur, flûte moderne (demi-tons) */
#endif
#ifndef TRAV_FLUTTER
#define TRAV_FLUTTER 0.12  /* le timbre du traverso frémit aussi vite (3–40 Hz) : mesuré dans la note
                            * (BWV 1013), H2-H1 et H3-H1 bougent de ~2 dB ; le modèle, 3 fois moins
                            * (timbre figé = son de synthé) */
#endif
#ifndef FLUTTER_TAU
#define FLUTTER_TAU 0.012  /* (s) */
#endif
#ifndef TRAV_SHIMMER
#define TRAV_SHIMMER 0.20  /* le timbre du traverso bouge plus (H2-H1, H3-H1 : ±2 à 3 dB) */
#endif
/* chaque attaque est différente : mesuré, la bouffée d'air varie de 4 à 8 dB d'une note à
 * l'autre (écart interquartile) et le timbre des premières ms de 4 à 9 dB */
#ifndef BURST_VAR_DB
#define BURST_VAR_DB 4.0   /* écart-type de la force de la bouffée, note à note (dB) */
#endif
#ifndef ATK_VAR
#define ATK_VAR 0.35       /* écart-type du timbre d'attaque (ATK_TIMBRE), note à note */
#endif
#ifndef HB_VAR
#define HB_VAR 0.9         /* écart-type (log) de la montée des harmoniques, note à note */
#endif
#ifndef ATK_TILT_DB
#define ATK_TILT_DB 5.0    /* couleur des premières ms, note à note : écart-type de H2-H1 (dB) */
#endif
#ifndef TRAV_ATK
#define TRAV_ATK 0.65      /* le traverso parle plus vite : H1 en ~22 ms (BWV 1013) */
#endif
#ifndef NOISE_PITCHED
#define NOISE_PITCHED 0.15 /* turbulence autour des harmoniques */
#endif
#ifndef NOISE_BROAD
#define NOISE_BROAD 0.02   /* souffle large bande */
#endif
#ifndef NOISE_LP
#define NOISE_LP 4500.0f   /* coupure (24 dB/oct) du souffle large bande : souffle tenu calé sur 4 flûtistes
                            * jusqu'à 6 kHz, plus discret qu'eux au-delà (pas de "ts") */
#endif
/* traverso (enregistrement de BWV 1013) */
#ifndef PITCH_JITTER
#define PITCH_JITTER 0.16  /* instabilité rapide de hauteur (demi-tons) */
#endif
#ifndef NOTE_TUNE_SD
#define NOTE_TUNE_SD 0.05  /* justesse d'une note à l'autre, en plus de celle du doigté (demi-tons) */
#endif
#ifndef SLUR_XF
#define SLUR_XF 0.015      /* fondu entre deux notes liées (s) */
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
#define BURST 1.0          /* bouffée d'air de l'attaque, relative au souffle tenu. Discrète : le
                            * souffle s'entend surtout parce que la note d'avant s'est éteinte, pas
                            * parce qu'il y en a plus (sinon : un « tchk » à chaque note, un batteur) */
#endif
#ifndef BURST_LEAD
#define BURST_LEAD 0.030   /* le souffle de l'attaque précède le son de 10 à 40 ms (mesuré) */
#endif
#ifndef GAP_AIR
#define GAP_AIR 0.9        /* pendant le coup de langue, le souffle continue presque entier */
#endif
#ifndef BURST_INTO
#define BURST_INTO 0.25    /* la bouffée peut commencer pendant la fin (éteinte) de la note d'avant */
#endif
#ifndef BURST_RISE
#define BURST_RISE 0.004   /* montée du souffle (pas de clic) */
#endif
#ifndef BURST_DECAY
#define BURST_DECAY 0.030  /* il retombe au niveau tenu en ~40 ms */
#endif
#ifndef REL_TAPER_DB
#define REL_TAPER_DB 11.0  /* une note détachée s'éteint avant le coup de langue suivant (mesuré sur
                            * cinq flûtistes : -7 à -20 dB sur ses ~100 dernières ms) ; le souffle,
                            * lui, ne faiblit pas */
#endif
#ifndef REL_TAPER_T
#define REL_TAPER_T 0.13   /* durée de cette extinction (s)… */
#endif
#ifndef REL_TAPER_FRAC
#define REL_TAPER_FRAC 0.55 /* …au plus cette fraction de la note */
#endif
#ifndef HARM_BUILD
#define HARM_BUILD 0.35    /* harmonique k ~ (pression / pression tenue)^(HARM_BUILD * (k-1)) :
                            * à l'attaque l'aigu arrive après le grave, il repart avant lui
                            * (calé sur H2-H1 au tout début de la note, 4 flûtistes) */
#endif
#ifndef ATK_TIMBRE
#define ATK_TIMBRE 0.7     /* 0 : le timbre suit la pression (attaque terne) ; 1 : timbre tenu d'emblée */
#endif
#ifndef REL_PHRASE
#define REL_PHRASE 0.085   /* fin de phrase : le son s'éteint en ~85 ms (constante de temps)... */
#endif
#ifndef REL_AIR
#define REL_AIR 0.15       /* ...et l'air un peu après lui */
#endif
/* le souffle tenu, mesuré sur cinq flûtistes une fois le son retiré (tools/noise_texture.py) :
 * il est filtré par le tube (plus fort près des harmoniques : +9 à +15 dB vers 1–3 kHz, de moins
 * en moins vers l'aigu) et, au-dessus de ~3 kHz, légèrement pulsé au rythme de la note */
#ifndef COMB_G
#define COMB_G 0.75        /* résonance du tube sur le souffle (gain de boucle du peigne) */
#endif
#ifndef COMB_LP
#define COMB_LP 2000.0     /* pertes du tube : la résonance s'efface vers l'aigu */
#endif
#ifndef COMB_GAIN
#define COMB_GAIN 1.5      /* le peigne range le souffle près des harmoniques : on rend ~3.5 dB
                            * (souffle entre les harmoniques calé sur les cinq flûtistes) */
#endif
#ifndef TRAV_PRES_CUT
#define TRAV_PRES_CUT 7.0  /* dB : un peu sous le vrai flûtiste plutôt qu'au-dessus */
#endif
#ifndef PRES_HZ
#define PRES_HZ 3600.0f
#endif
#ifndef AIR_HF
#define AIR_HF 0.0065      /* niveau de l'air aigu : bandes 6–13 kHz à ~-50 dB sous la note (médiane de
                            * quatre flûtistes : -45 à -56) */
#endif
#ifndef AIR_HF_HP
#define AIR_HF_HP 5000.0f  /* il prend le relais du souffle large bande (coupé vers 4.5 kHz)… */
#endif
#ifndef AIR_HF_LP
#define AIR_HF_LP 6000.0   /* …et décroît doucement au-dessus (6 dB/oct) */
#endif
#ifndef AIR_HF_TOP
#define AIR_HF_TOP 13000.0f
#endif
#ifndef AIR_HF_EXP
#define AIR_HF_EXP 0.75    /* ~ pression^0.75 : la note, elle, suit pression^1.35 */
#endif
#ifndef AIR_HF_SMOOTH
#define AIR_HF_SMOOTH 0.01 /* (s) */
#endif
#ifndef HF_FOLLOW
#define HF_FOLLOW 1.35     /* l'air aigu s'éteint avec la note détachée, dB pour dB (mesuré sur le vrai
                            * traverso, bande 5–10 kHz : -8 à -10 dB sur la fin de note, comme elle) */
#endif
#ifndef ART_ALL
#define ART_ALL 0.0        /* le reste du souffle (sous 5 kHz), lui, ne suit pas la fin de note : mesuré
                            * sur le vrai traverso, 3–5 kHz ne baisse que de ~2 dB avant le coup de
                            * langue (le suivre faisait -7 dB) */
#endif
#ifndef SCOOP_T
#define SCOOP_T 0.09       /* (s) durée du glissé d'une attaque par en dessous */
#endif
#ifndef FALL_T
#define FALL_T 0.22        /* (s) durée d'une chute */
#endif
#ifndef HF_CONS
#define HF_CONS 11.0       /* le « t » du coup de langue dans l'aigu (traverso) : excès d'énergie au
                            * départ de la note. Mesuré : +8 dB au moment où la note monte, +5.6 dB
                            * 20 ms plus tard, +3.6 à 40 ms, ~0 après 80 ms (rapporté à la note) */
#endif
#ifndef HF_CONS_RISE
#define HF_CONS_RISE 0.004
#endif
#ifndef HF_CONS_DECAY
#define HF_CONS_DECAY 0.025 /* (s, en énergie) */
#endif
#ifndef NOISE_PULSE
#define NOISE_PULSE 0.08   /* modulation du souffle aigu à chaque période (mesuré : ±4 à 16 %
                            * d'énergie, salle comprise) */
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
    double pnom = 0.5;
    SVF bu2 = { 0 }, bb1b = { 0 }, ah1 = { 0 }, ah2 = { 0 }, ah3 = { 0 }, pres = { 0 };
    const double pres_g = (g_timbre == FLUTE_TRAVERSO ? pow(10.0, -TRAV_PRES_CUT / 20.0) : 1.0) - 1.0;
    double pa_hf = 0.0, ah_lp = 0.0, hf_art = 1.0, taper_hold = 1.0, cons_t = 1e9;
    const double a_hfart = one_pole(0.005), hf_cons = trav ? HF_CONS : 0.0;
    unsigned int ah_seed = 0x9E3779B9u; /* bruit propre à l'air aigu (indépendant du reste du souffle :
                                         * partager la même source creusait un trou vers 5–6 kHz,
                                         * là où les deux se recouvrent avec des phases différentes) */
    const double a_pahf = one_pole(AIR_HF_SMOOTH), a_ahlp = 1.0 - exp(-2.0 * PI * AIR_HF_LP / SR);
    double bu_lp = 0.0, bu_lp2 = 0.0;
    int burst_for = -1;
    double burst_g = 1.0, atk_t = ATK_TIMBRE, hb = HARM_BUILD, atk_tilt = 0.0, tilt_t0 = -1.0;
    const double press_wave = g_timbre == FLUTE_TRAVERSO ? TRAV_PRESS_WAVE : PRESS_WAVE;
    const double press_jit = g_timbre == FLUTE_TRAVERSO ? TRAV_PRESS_JITTER : PRESS_JITTER;
    const double shimmer = g_timbre == FLUTE_TRAVERSO ? TRAV_SHIMMER : SHIMMER;
    const double pitch_jit = g_timbre == FLUTE_TRAVERSO ? PITCH_JITTER : MOD_PITCH_JITTER;
    double lev[MAX_H] = { 0 }, lev_s[MAX_H] = { 0 }, amp_k[MAX_H] = { 0 }, blip_drive = 0.0;
    Wander w_pitch = { 0 }, w_press = { 0 }, w_vrate = { 0 }, w_vdepth = { 0 }, w_jit = { 0 }, w_pjit = { 0 }, w_pwave = { 0 }, w_harm[MAX_H + 1], w_flut[MAX_H + 1];
    memset(w_harm, 0, sizeof w_harm);
    memset(w_flut, 0, sizeof w_flut);
    const double flutter = g_timbre == FLUTE_TRAVERSO ? TRAV_FLUTTER : 0.0, a_flut = one_pole(FLUTTER_TAU);
    SVF nz1 = { 0 }, nz2 = { 0 }, nz3 = { 0 }, bb1 = { 0 }, bb2 = { 0 }, inh1 = { 0 }, inh2 = { 0 }, pu1 = { 0 };
    enum { CB = 2048 };
    double cbuf[CB] = { 0 }, comb_lp = 0.0;
    int cpos = 0;
    /* énergie d'un bruit blanc dans un peigne à rétroaction g : 1 / (1 - g^2) (borne haute) */
    const double comb_norm = sqrt(1.0 - COMB_G * COMB_G);
    const double a_cl = 1.0 - exp(-2.0 * PI * COMB_LP / SR);
    const double cl_delay = (1.0 - a_cl) / a_cl; /* retard de groupe du passe-bas, en échantillons */
    int cur = -1;
    const double a_down = one_pole(0.013), a_lev = one_pole(0.002), a_reg = one_pole(0.008), a_hold = one_pole(0.008);
    double nreg_s = 1.0, air_r_s = 0.5, pa_gap = 0.0;
    const double a_slow = one_pole(0.35), a_harm = one_pole(0.12), a_jit = one_pole(0.015), a_pjit = one_pole(0.02), a_pwave = one_pole(0.06);

    for (size_t i = 0; i < len; i++) {
        double t = (double)i / SR;

        /* mesuré sur cinq flûtistes : le souffle du coup de langue précède le son de 10 à
         * 40 ms (un "h" soufflé, puis la note parle) ; on le lance donc un peu en avance,
         * dans le silence qui précède et la fin déjà éteinte de la note d'avant */
        if (cur + 1 < n && burst_for != cur + 1 && !notes[cur + 1].slur) {
            double gap = cur >= 0 ? notes[cur + 1].start - (notes[cur].start + notes[cur].dur) : 1.0;
            double lead = fmin(BURST_LEAD, 0.6 * fmax(gap, 0.0) + (cur >= 0 ? BURST_INTO * notes[cur].dur : 0.0));
            if (t >= notes[cur + 1].start - lead) {
                burst_for = cur + 1;
                burst_t = 0.0;
                burst_g = exp(BURST_VAR_DB / 8.6859 * gauss());
            }
        }

        while (cur + 1 < n && t >= notes[cur + 1].start) {
            cur++;
            trill_ph = 0.0;
            tune = note_tuning(notes[cur].midi) + NOTE_TUNE_SD * gauss();
            if (notes[cur].slur) {
                /* petit creux de souffle au changement de doigté : il se creuse en quelques ms
                 * (un creux instantané faisait un clic) */
                blip_drive = 1.0;
                /* liaison : l'ancienne note continue de sonner et s'efface pendant le fondu */
                /* (une liaison qui arrive pendant le fondu de la précédente — note liée très
                 * brève — ne relance pas de fondu : l'ancienne voix aurait disparu d'un coup ;
                 * la hauteur glisse alors en quelques ms, sans rupture de phase) */
                if (P > 0.02 && !notes[cur].trill && xf <= 0.0) {
                    ph_o = ph;
                    f_o = 440.0 * pow(2.0, (m - 69.0) / 12.0);
                    H_o = MAX_H;
                    /* l'ancienne note garde exactement ses amplitudes du moment (pas de saut) */
                    memcpy(lev_o, amp_k, sizeof lev_o);
                    xf = 1.0;
                    m = notes[cur].midi + tune - notes[cur].scoop;
                    /* la nouvelle note part en phase avec l'ancienne (ph inchangé) : deux sons
                     * voisins en opposition de phase s'annulaient un instant (creux de 8–11 dB
                     * sur un quart des liaisons, contre ~3 dB chez le vrai flûtiste) */
                }
            } else {
                if (P < 0.2) m = notes[cur].midi + tune - 0.12; /* attaque à peine par en dessous */
                if (notes[cur].scoop > 0.0f) m = notes[cur].midi + tune - notes[cur].scoop;
                if (burst_for != cur) { /* coup de langue : bouffée d'air (consonne "t"/"d") */
                    burst_for = cur;
                    burst_t = 0.0;
                    burst_g = exp(BURST_VAR_DB / 8.6859 * gauss());
                }
                atk_t = fmin(fmax(ATK_TIMBRE + ATK_VAR * gauss(), 0.2), 1.0);
                hb = HARM_BUILD * exp(HB_VAR * gauss() - 0.5 * HB_VAR * HB_VAR);
                atk_tilt = ATK_TILT_DB * gauss();
                tilt_t0 = notes[cur].start;
                cons_t = 0.0;
            }
            /* attaque mesurée en concert : H1 monte de -20 à -3 dB en 22–45 ms ;
             * un peu plus lente dans le grave et sur les notes longues */
            {
                double regf = fmin(fmax(1.5 - (notes[cur].midi - 60.0) * 0.04, 0.7), 1.5);
                double longness = fmin(fmax((notes[cur].dur - 0.3) / 0.7, 0.0), 1.0);
                regf = 1.0 + (regf - 1.0) * longness;
                tau_up = fmin(fmax(0.1 * notes[cur].dur, 0.011), 0.025) * regf * (trav ? TRAV_ATK : 1.0);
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
        double target_p = 0.0, taper = 1.0;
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
            /* les ondulations s'installent au fil de la note : une note courte reste tenue
             * (sinon un creux d'ondulation au mauvais moment s'entendait comme une articulation) */
            double live = fmin(fmax((tn - 0.06) / 0.3, 0.0), 1.0);
            double pfl = unsteady * (PRESS_DRIFT * drift_p + live * (press_wave * wander(&w_pwave, a_pwave)
                                                                     + press_jit * wander(&w_pjit, a_pjit)));
            target_p = nt->dyn * reg * (1.0 + VIB_PRESS * vib_a + pfl);
            /* jazz : attaque par en dessous (la note glisse jusqu'à sa hauteur) et chute en fin de
             * note (la hauteur tombe pendant que le son s'éteint) */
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
            /* note détachée suivie d'un coup de langue : elle s'éteint sur ses dernières ~130 ms
             * (mesuré sur cinq flûtistes). Sans cela, la note restait pleine puis se coupait net
             * en 20 ms, et le souffle se découvrait d'un coup dans ce trou : un petit « tchk »
             * à chaque note, comme un balai sur une caisse claire */
            if (cur + 1 < n && !notes[cur + 1].slur && !phrase_end) {
                double T = fmin(REL_TAPER_T, REL_TAPER_FRAC * nt->dur);
                double x = (tn - (nt->dur - T)) / T;
                if (x > 0.0) taper = pow(10.0, -REL_TAPER_DB / 27.0 * (0.5 - 0.5 * cos(PI * fmin(x, 1.0))));
            }
            target_m += PRESS_PITCH * pfl;
            target_m += vib_cents / 100.0 * vib + PITCH_DRIFT * drift_f;
            target_m += pitch_jit * wander(&w_jit, a_jit);
        }

        m += (target_m - m) * one_pole(nt && nt->trill ? 0.0025 : 0.006);
        /* pendant la note tenue (attaque passée), le souffle suit ses fluctuations dans les deux
         * sens à la même vitesse ; l'extinction lente de fin de phrase ne vaut qu'après la note
         * (sinon elle gommait les creux du souffle et les notes longues devenaient trop stables) */
        int held = sounding && t - nt->start > 4.0 * tau_up;
        double a_rel = held ? a_hold : (phrase_end ? one_pole(REL_PHRASE) : a_down);
        double target_pa = target_p;
        /* coup de langue entre deux notes détachées : le son s'arrête, pas le souffle (mesuré :
         * le bruit ne faiblit pas pendant le silence ; il y culmine juste avant la note suivante) */
        if (nt && sounding) pa_gap = target_pa;
        else if (nt && !phrase_end && cur + 1 < n) target_pa = pa_gap * GAP_AIR;
        target_p *= taper;
        /* l'air aigu suit la note : il s'éteint avec elle en fin de note détachée et reste bas
         * pendant le coup de langue (mesuré sur le vrai traverso, bande 5–10 kHz, où il n'y a
         * presque que du souffle). Immobile, il formait un sifflement de fond à part de la musique :
         * un « bruit blanc ». L'ancienne mesure (souffle qui continue pendant le silence) lisait en
         * fait la réverbération de la note entre ses harmoniques. */
        {
            double hf_t = 1.0;
            if (nt && sounding) hf_t = pow(taper_hold = taper, HF_FOLLOW);
            else if (nt && !phrase_end && cur + 1 < n) hf_t = pow(taper_hold, HF_FOLLOW);
            hf_art += (hf_t - hf_art) * a_hfart;
        }
        P += (target_p - P) * (target_p > P ? (held ? a_hold : one_pole(tau_up)) : a_rel);
        /* l'air : il s'installe avant le son (mesuré : le souffle ne faiblit pas pendant
         * l'attaque) et, en fin de phrase, il continue un peu après lui */
        Pa += (target_pa - Pa) * (target_pa > Pa ? (held ? a_hold : one_pole(0.5 * tau_up))
                                               : (held ? a_hold : (phrase_end ? one_pole(REL_AIR) : a_down)));
        blip += (blip_drive - blip) * one_pole(0.004);
        blip_drive *= 1.0 - one_pole(0.012);
        double Pe = P * (1.0 - 0.12 * blip);
        if (Pe < 0.0) Pe = 0.0;

        double f = 440.0 * pow(2.0, (m - 69.0) / 12.0);
        /* pression rapportée à celle de la note tenue : < 1 pendant l'attaque et l'extinction */
        if (nt && sounding) pnom = nt->dyn * (0.82 + 0.3 * (nt->midi - 62.0) / 24.0);
        double r_t = fmin(fmax(Pe / pnom, 0.0), 1.0);
        const double rk = pow(r_t, hb);

        /* spectre mesuré : position en nuance déduite du souffle (une attaque commence "pp") */
        /* toutes les harmoniques sont toujours calculées ; celles qui approchent de l'aigu
         * extrême s'effacent progressivement (11–14 kHz) : un changement de note ne fait
         * jamais apparaître ou disparaître une harmonique d'un coup (clic) */
        const int H = MAX_H;
        if ((i & 15) == 0) {
            double reg = nt ? 0.82 + 0.3 * (nt->midi - 62.0) / 24.0 : 1.0;
            /* mesuré : dès les 25 premières ms, le timbre est presque celui de la note tenue */
            double Pt = Pe;
            if (nt && sounding && nt->dyn * reg * taper > Pe) Pt = Pe + atk_t * (nt->dyn * reg * taper - Pe);
            harm_levels(m, (Pt / reg - 0.35) / 0.25, H, lev);
        }
        double tone = 0.0, build = 1.0;
        /* couleur propre à chaque attaque (plus claire ou plus ronde), qui s'estompe en ~30 ms */
        /* (comptée depuis le coup de langue, pas depuis la note en cours : elle revenait à pleine
         * force à chaque note liée, un éclair d'aigus de 30 ms sur une liaison sur deux) */
        double tilt = (tilt_t0 >= 0.0 && t >= tilt_t0 && t - tilt_t0 < 0.3) ? atk_tilt * exp(-(t - tilt_t0) / 0.03) : 0.0;
        for (int k = 0; k < H; k++) {
            double band = fmin(fmax((14000.0 - (k + 1) * f) / 3000.0, 0.0), 1.0) * build;
            if (tilt != 0.0 && k > 0) band *= pow(10.0, tilt * (k < 2 ? k : 2) / 20.0);
            build *= rk;
            /* lissage du gain complet : au changement de note, la hauteur (coupure 11–14 kHz)
             * et la nuance visée (montée des harmoniques) changent d'un coup ; un saut
             * d'amplitude d'une harmonique aiguë s'entendrait comme un petit "tic" */
            lev_s[k] += (band * lev[k] - lev_s[k]) * a_lev;
            double ak = lev_s[k] * (1.0 + shimmer * sqrt(k + 1.0) * wander(&w_harm[k + 1], a_harm)
                                    + (flutter > 0.0 ? flutter * sqrt(k + 1.0) * wander(&w_flut[k + 1], a_flut) : 0.0));
            amp_k[k] = ak;
            if (lev_s[k] > 1e-9) tone += ak * sin(2.0 * PI * fmod((k + 1) * ph, 1.0));
        }
        ph += f / SR;
        if (ph >= 1.0) ph -= 1.0;

        /* fondu de liaison */
        if (xf > 0.0) {
            /* fondu d'amplitude (les deux voix sont en phase au départ) */
            double g_new = 0.5 - 0.5 * cos(PI * (1.0 - xf)), g_old = 1.0 - g_new;
            double old = 0.0;
            for (int k = 0; k < H_o; k++)
                if (lev_o[k] != 0.0) old += lev_o[k] * sin(2.0 * PI * fmod((k + 1) * ph_o, 1.0));
            tone = tone * g_new + old * g_old;
            ph_o += f_o / SR;
            if (ph_o >= 1.0) ph_o -= 1.0;
            xf -= 1.0 / (SLUR_XF * SR);
        }

        /* souffle : surtout une turbulence étroite autour des premiers harmoniques,
         * plus un fond doux coupé au-dessus de ~4.5 kHz (pas de "cymbale") */
        float w = rnd();
        double pitched = svf(&nz1, w, (float)f, 0.975f).bp * 0.05
                       + svf(&nz2, w, (float)(2.0 * f), 0.97f).bp * 0.035
                       + svf(&nz3, w, (float)(3.0 * f), 0.96f).bp * 0.02;
        /* deux passe-bas en cascade : le souffle s'éteint vite au-dessus de ~6 kHz (pas de "ts") */
        double broad_raw = svf(&bb1b, (float)svf(&bb1, w, NOISE_LP, 0.4f).lp, NOISE_LP, 0.4f).lp;
        double broad_low = svf(&bb2, w, 1500.0f, 0.29f).lp;
        /* mesuré : le souffle relatif augmente avec la nuance (~+9 dB de pp à ff)
         * et diminue dans l'aigu */
        /* (lissés : la hauteur saute au début d'une note détachée, le souffle ne doit pas sauter) */
        nreg_s += (fmin(fmax(1.0 - (m - 66.0) * 0.03, 0.3), 1.0) - nreg_s) * a_reg;
        const double nreg = nreg_s;
        /* dans l'aigu, on garde la partie grave du souffle et on atténue le reste */
        double broad_eff = (broad_raw * nreg + broad_low * (1.0 - nreg) * 1.6) * 1.15;
        /* le tube : peigne accordé sur la période, avec des pertes vers l'aigu dans la boucle */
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
            /* au-dessus de ~3 kHz, le souffle pulse un peu avec la note */
            double hi = broad_eff - svf(&pu1, (float)broad_eff, 3000.0f, 0.29f).lp;
            broad_eff += hi * NOISE_PULSE * sin(2.0 * PI * ph);
        }
        /* flûte moderne (Iowa) : le souffle relatif augmente avec la nuance ; traverso (BWV 1013) :
         * mesuré à peu près constant, donc il suit le son */
        double Pae = fmax(Pa, Pe);
        double air_k = trav ? pow(0.6, 2.5 - NOISE_EXP_TRAV) : NOISE_MODERN_HALL;
        double air_p = trav ? pow(Pae, NOISE_EXP_TRAV) * air_k : pow(Pae, 2.5) * air_k;
        /* traverso : mesuré ~6 dB moins soufflé que la flûte moderne dans le grave et le médium */
        air_r_s += ((trav ? 0.5 + 0.5 * fmin(fmax((m - 72.0) / 6.0, 0.0), 1.0) : 1.0) - air_r_s) * a_reg;
        const double air_r = air_r_s;
        air_p *= air_r;
        /* traverso : la zone de présence (2.5–4.5 kHz, là où l'oreille est la plus sensible) avait
         * 2 à 5 dB de souffle de trop face au vrai flûtiste (BWV 1013) ; creux en cloche, Q ~1 */
        if (pres_g != 0.0) broad_eff += pres_g * svf(&pres, (float)broad_eff, PRES_HZ, 0.5f).bp;
        double air = (pitched * NOISE_PITCHED * nreg + broad_eff * NOISE_BROAD) * air_p * 2.15 * pow(hf_art, ART_ALL);
        /* l'air aigu : au-dessus de ~5 kHz, le souffle d'une vraie flûte est un fond régulier
         * jusqu'à 13 kHz (mesuré sur cinq flûtistes, 15 à 25 dB de plus que ce qu'avait le
         * modèle). Sans lui, il ne restait que des harmoniques sur un fond vide : le son d'un MP3
         * trop compressé. Il suit le souffle lentement (aucun coup à l'attaque, il continue
         * pendant le coup de langue), moins vite que la note (mesuré : ~0.5 dB par dB de note),
         * et pulse un peu avec elle pour s'y fondre */
        {
            pa_hf += (Pa - pa_hf) * a_pahf;
            ah_seed ^= ah_seed << 13; ah_seed ^= ah_seed >> 17; ah_seed ^= ah_seed << 5;
            float w2 = (float)(ah_seed * (2.0 / 4294967296.0) - 1.0);
            double hf = svf(&ah1, w2, AIR_HF_HP, 0.29f).hp;
            ah_lp += (hf - ah_lp) * a_ahlp;
            /* au-delà de ~12 kHz, il retombe vite (mesuré : -15 dB vers 15 kHz, -25 à -35 dB vers
             * 17–19 kHz) : un fond plat jusqu'à 20 kHz s'entendrait comme un sifflement */
            double ah = svf(&ah3, (float)svf(&ah2, (float)ah_lp, AIR_HF_TOP, 0.29f).lp, AIR_HF_TOP, 0.29f).lp;
            /* le « t » : un souffle aigu qui part avec la note et retombe en ~60 ms */
            double cons = cons_t < 0.3 ? (1.0 - exp(-cons_t / HF_CONS_RISE)) * exp(-cons_t / HF_CONS_DECAY) : 0.0;
            double art = hf_art * sqrt(1.0 + hf_cons * cons);
            air += ah * (1.0 + 0.6 * NOISE_PULSE * sin(2.0 * PI * ph)) * AIR_HF * pow(fmax(pa_hf, 0.0), AIR_HF_EXP) * art;
        }
        /* bouffée d'air du coup de langue (consonne "t"/"d") : elle commence avant le son,
         * monte en 4 ms (pas de clic) et retombe en ~40 ms ; bruit doux sans résonance */
        if (burst_t < 0.15 && burst_for >= 0) {
            const FluteNote *bnt = &notes[burst_for];
            double e = (1.0 - exp(-burst_t / BURST_RISE)) * exp(-burst_t / BURST_DECAY);
            double reg = 0.82 + 0.3 * (bnt->midi - 62.0) / 24.0, Pn = bnt->dyn * reg;
            /* niveau fixé par la note annoncée (elle commence avant que la hauteur ne change) */
            double air_rb = trav ? 0.5 + 0.5 * fmin(fmax((bnt->midi - 72.0) / 6.0, 0.0), 1.0) : 1.0;
            double sus = (trav ? pow(Pn, NOISE_EXP_TRAV) : pow(Pn, 2.5)) * air_k * air_rb;
            /* spectre mesuré sur cinq flûtistes : celui du souffle tenu, +7 à +10 dB vers
             * 1–2 kHz, un peu moins vers l'aigu (~-1.5 dB par bande) : c'est le même bruit,
             * plus fort, légèrement assombri ; jamais plus aigu que le souffle tenu */
            double bn = svf(&bu2, (float)broad_raw, 500.0f, 0.29f).hp;
            const double a_bu = 1.0 - exp(-2.0 * PI * 2500.0 / SR);
            bu_lp += (bn - bu_lp) * a_bu;
            bu_lp2 += (bu_lp - bu_lp2) * a_bu;
            air += bu_lp2 * NOISE_BROAD * 2.15 * sus * BURST * burst_g * e * 2.0;
        }
        burst_t += 1.0 / SR;
        cons_t += 1.0 / SR;

        double inhale = 0.0;
        if (cur + 1 < n && !sounding) {
            double gs = nt ? nt->start + nt->dur : 0.0;
            double ge = notes[cur + 1].start;
            if (ge - gs > 0.15) {
                double w0 = fmax(gs + 0.12, ge - 0.42), w1 = ge - 0.03;
                if (w1 - w0 > 0.1 && t > w0 && t < w1) {
                    double x = (t - w0) / (w1 - w0);
                    double e = sin(PI * x) * (0.6 + 0.4 * x);
                    /* inspiration : un souffle sourd et discret (aucun aigu : pas de "chhh") */
                    double lo = svf(&inh2, (float)svf(&inh1, w, 900.0f, 0.3f).lp, 900.0f, 0.3f).lp;
                    inhale = lo * e * 0.012;
                }
            }
        }

        double out = pow(Pe, 1.35) * tone * 0.42 + air + inhale;
        buf_put(b, i, (float)out, (float)out);
    }
}

/* ---------- Salle ---------- */

#define ROOM_RT60 2.6f   /* s aux médiums : fins de pièces des enregistrements, 2,5–3 s */
#define ROOM_HF 6000.0f  /* la queue s'éteint vite au-dessus */
#ifndef ROOM_WET
#define ROOM_WET 0.24f   /* calé sur les creux entre notes détachées de BWV 1013 (médiane -10.2 dB) */
#endif

#ifndef ROOM_RUMBLE
#define ROOM_RUMBLE 0.95f
#endif
#ifndef ROOM_RUMBLE_TAU
#define ROOM_RUMBLE_TAU 1.5 /* (s) il suit le jeu, pas les notes */
#endif

void flute_room(Buffer *dry, Buffer *mix)
{
    flute_room_ex(dry, mix, ROOM_RT60, ROOM_HF, ROOM_WET, 0.028);
}

void flute_room_ex(Buffer *dry, Buffer *mix, float rt60, float hf, float wet_level, double predelay)
{
    size_t frames = dry->len;
    fx_highpass(dry, 110.0f);
    Buffer send = buf_new(frames), wet = buf_new(frames);
    size_t pre = (size_t)(predelay * SR);
    for (size_t i = pre; i < frames; i++) {
        send.l[i] = dry->l[i - pre];
        send.r[i] = dry->r[i - pre];
    }
    fx_highpass(&send, 200.0f);
    fx_hall(&send, &wet, rt60, hf, 1013);
    fx_lowpass(&wet, 7000.0f);
    buf_mix(mix, dry, 0.8f);
    buf_mix(mix, &wet, wet_level);
    /* le grave de la prise : un grondement sourd (20–150 Hz) tant que le flûtiste joue — l'air de
     * la salle, le souffle qui atteint le micro. Mesuré sur le vrai traverso : -29 dB sous la note
     * (bande 300–2500 Hz), régulier, sans lien avec chaque note ; il s'efface dans les silences.
     * Sans lui, rien sous la note la plus grave : un son « hors sol », sans poids */
    if (ROOM_RUMBLE > 0.0f) {
        SVF hp = { 0 }, lp = { 0 };
        double pw = 0.0;
        const double a_pw = 1.0 - exp(-1.0 / (ROOM_RUMBLE_TAU * SR));
        unsigned int sd = 0x2545F491u;
        for (size_t i = 0; i < frames; i++) {
            double d = 0.5 * (dry->l[i] + dry->r[i]);
            pw += (d * d - pw) * a_pw;
            sd ^= sd << 13; sd ^= sd >> 17; sd ^= sd << 5;
            float w = (float)(sd * (2.0 / 4294967296.0) - 1.0);
            float r = svf(&lp, svf(&hp, w, 20.0f, 0.29f).hp, 110.0f, 0.29f).lp;
            float v = (float)(r * sqrt(pw) * ROOM_RUMBLE);
            mix->l[i] += v;
            mix->r[i] += v;
        }
    }
    buf_free(&send);
    buf_free(&wet);
}
