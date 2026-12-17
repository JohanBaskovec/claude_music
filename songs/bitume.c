/*
 * bitume.c — « Bitume », hard bop pour flûte seule.
 *
 * Composition originale : blues mineur de 12 mesures en fa mineur, tempo medium-up (168).
 * Une seule ligne fait entendre les accords (comme un soliste qui joue sans section rythmique).
 *
 *   Grille :  Fm7 | Bbm7 | Fm7 | Cm7b5 F7b9 |
 *             Bbm7 | Bbm7 Eb7 | Fm7 | Abm7 Db7 |
 *             Db7 | C7alt | Fm7 | Gm7b5 C7b9 |
 *
 *   Intro (le turnaround, mesures 9–12, en solo) · thème ×2 · trois chorus d'improvisation
 *   (bluesy et aéré, puis lignes bebop, puis sommet) · thème · coda sur le turnaround.
 *
 * Le jeu jazz (ce que flute_articulate ne fait pas, puisqu'il imite un flûtiste baroque) :
 *   - croches swing (la croche du temps dure ~1,5 fois celle du contretemps) ;
 *   - articulation bebop : on attaque les contretemps à la langue et on lie le contretemps à la
 *     croche suivante (« doo-dle-doo-dle »), d'où des contretemps un peu plus appuyés ;
 *   - accents, notes fantômes, attaques par en dessous, chutes, vibrato tardif sur les tenues.
 *
 * Notation (un jeton par espace ; durées en croches, 1 par défaut, non mémorisées) :
 *   f5 bb4 c#6       note       r        silence        :3  :0.5  :t (croche de triolet)
 *   >  accent    ,  note fantôme    .  piqué    _  liée à la précédente    '  détachée
 *   /  attaque par en dessous (// : plus bas)    \  chute (\\ : plus longue)    ~  vibrato
 *   @0.6  nuance (pression)    |  barre de mesure (vérifiée)
 */
#include "synth.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BPM 168.0
#define SWING 0.61  /* place du contretemps dans le temps : 0.5 droit, 0.667 ternaire strict */
#define MAX_NOTES 4096

/* ------------------------------------------------------------------ partition ---- */

/* intro : le turnaround (mesures 9–12), seul */
static const char *INTRO =
    "@0.62 >ab5:3 f5 eb5 db5 b4:2 |"                 /* Db7      */
    " r bb4 db5 e5 g5 bb5 >db6 _c6 |"                /* C7alt    */
    " bb5:t ab5:t g5:t f5 ab5 c6 eb6 >/f6:2 |"       /* Fm7      */
    " >e6:2 db6 bb5 g5 e5 .db5 r |";                 /* Gm7b5 C7b9 */

/* le thème : un riff de deux mesures, repris un ton plus haut sur Bbm7, puis la cadence */
static const char *HEAD_1_11 =
    "@0.64 c5 >f5 r ab5 g5 f5 >eb5:2 |"               /* 1  Fm7   */
    " r db5 f5 ab5 >~bb5:3 r |"                       /* 2  Bbm7  */
    " c5 >f5 r ab5 g5 f5 >c6:2 |"                     /* 3  Fm7   */
    " >bb5 gb5 eb5 c5 a5 gb5 eb5 c5 |"                /* 4  Cm7b5 F7b9 */
    " f5 >bb5 r db6 c6 bb5 >ab5:2 |"                  /* 5  Bbm7  */
    " r f5 ab5 bb5 >db6 c6 bb5 g5 |"                  /* 6  Bbm7 Eb7 */
    " >~ab5:3 g5 f5 eb5 .c5 r |"                      /* 7  Fm7   */
    " eb5 gb5 b5 >eb6 _db6 b5 ab5 f5 |"               /* 8  Abm7 Db7 */
    " >~eb6:3 db6 b5 ab5 f5 eb5 |"                    /* 9  Db7   */
    " e5 g5 bb5 db6 >eb6:2 db6 bb5 |"                 /* 10 C7alt */
    " >ab5:3 f5 eb5 c5 ab4 b4 |";                     /* 11 Fm7   */
static const char *HEAD_12 = " f5 db5 bb4 g4 c5 e5 >db5:2 |";   /* 12 Gm7b5 C7b9 */

/* chorus 1 : bluesy, de l'espace, des notes bleues */
static const char *SOLO_1 =
    "@0.6 r:2 >/ab5:2 f5 ab5 >b5 _c6 |"               /* Fm7   */
    " >bb5:3 ab5 f5 .db5 r:2 |"                       /* Bbm7  */
    " r c5 eb5 f5 ab5 >b5 c6 eb6 |"                   /* Fm7   */
    " >~f6:3 eb6 c6 a5 gb5 eb5 |"                     /* Cm7b5 F7b9 */
    " db5:2 r bb4 db5 f5 ab5 >c6 |"                   /* Bbm7  */
    " bb5:2 ab5 f5 g5 bb5 db6 >eb6 |"                 /* Bbm7 Eb7 */
    " >/c6:3 ab5 \\\\~f5:4 |"                          /* Fm7 (chute) */
    " r:2 eb5 gb5 b5 eb6 >db6 b5 |"                   /* Abm7 Db7 */
    " ab5 f5 eb5 db5 c5 db5 f5 ab5 |"                 /* Db7   */
    " >db6:2 bb5 ab5 gb5 e5 eb5 db5 |"                /* C7alt */
    " c5:2 r f5 ab5 c6 eb6 e6 |"                      /* Fm7   */
    " >f6:2 db6 bb5 g5 e5 .db5 r |";                  /* Gm7b5 C7b9 */

/* chorus 2 : lignes bebop en croches, approches chromatiques, enveloppements */
static const char *SOLO_2 =
    "@0.63 ab4 c5 eb5 g5 >f5 e5 eb5 c5 |"             /* Fm7   */
    " db5 f5 ab5 c6 >bb5 a5 ab5 f5 |"                 /* Bbm7  */
    " g5 ab5 c6 eb6 >d6 db6 c6 ab5 |"                 /* Fm7   */
    " gb5 bb5 eb6 c6 >a5 gb5 eb5 c5 |"                /* Cm7b5 F7b9 */
    " db5 c5 bb4 db5 f5 ab5 >c6 bb5 |"                /* Bbm7  */
    " ab5 f5 db5 bb4 g4 bb4 db5 >f5 |"                /* Bbm7 Eb7 */
    " >~eb5:2 c5 ab4 b4 c5 eb5 g5 |"                  /* Fm7   */
    " gb5 eb5 b4 eb5 f5 ab5 b5 >db6 |"                /* Abm7 Db7 */
    " >eb6 db6 c6 b5 ab5 f5 eb5 db5 |"                /* Db7   */
    " e5 g5 bb5 db6 >eb6 db6 bb5 gb5 |"               /* C7alt */
    " f5:t g5:t f5:t e5 f5 ab5 c6 eb6 >e6 |"          /* Fm7   */
    " >f6 db6 bb5 g5 e5 g5 bb5 >db6 |";               /* Gm7b5 C7b9 */

/* chorus 3 : le sommet — riff répété dans l'aigu, triolets, cri bluesy, puis on redescend */
static const char *SOLO_3 =
    "@0.68 >/f6:2 eb6 c6 ab5 b5 c6 eb6 |"             /* Fm7   */
    " >f6:2 db6 bb5 f5 ab5 bb5 db6 |"                 /* Bbm7  */
    " >~f6:3 eb6 c6 ab5 f5 eb5 |"                     /* Fm7   */
    " c5:t eb5:t gb5:t a5:t c6:t eb6:t >gb6:2 eb6 c6 |" /* Cm7b5 F7b9 */
    " >~db6:3 bb5 ab5 f5 db5 f5 |"                    /* Bbm7  */
    " ab5 bb5 db6 f6 >eb6 db6 bb5 g5 |"               /* Bbm7 Eb7 */
    " >/ab5:2 >/ab5:2 >/ab5 f5 ab5 b5 |"              /* Fm7 (cri) */
    " >c6:2 b5 ab5 eb5 f5 ab5 b5 |"                   /* Abm7 Db7 */
    " >eb6:2 \\db6:2 r b5 ab5 f5 |"                   /* Db7   */
    " >e6:2 db6 bb5 g5 e5 db5 bb4 |"                  /* C7alt */
    " ~ab4:2 r:2 c5 eb5 f5 ab5 |"                     /* Fm7   */
    " bb5 ab5 g5 f5 e5 g5 >db5:2 |";                  /* Gm7b5 C7b9 */

/* coda : le turnaround deux fois, puis la note finale */
static const char *CODA =
    "@0.66 f5 db5 bb4 g4 c5 e5 >db5:2 |"              /* 12 (fin du thème) */
    " >ab5:3 f5 eb5 db5 b4:2 |"                       /* Db7   */
    " r bb4 db5 e5 g5 bb5 >db6 _c6 |"                 /* C7alt */
    " bb5:t ab5:t g5:t f5 ab5 c6 eb6 >/f6:2 |"        /* Fm7   */
    " >e6:2 db6 bb5 g5 e5 .db5 r |"                   /* Gm7b5 C7b9 */
    " @0.7 >~eb6:3 db6 b5 ab5 f5 eb5 |"               /* Db7   */
    " e5 g5 bb5 db6 >eb6:2 db6 bb5 |"                 /* C7alt */
    " >/c6:3 ab5 >~\\\\f6:12 |";                     /* Fm : tenue, vibrato, chute finale */

/* ------------------------------------------------------------- jeu jazz ---- */

typedef struct {
    double beat;      /* position (temps) depuis le début */
    float dyn;
    int bar;
    double last_end;  /* fin (temps) de la dernière note posée, pour les liaisons */
    int last_upbeat_eighth;
} Jazz;

static double gauss3(void) { return (rnd() + rnd() + rnd()); } /* écart-type ~1 */

/* swing : dans chaque temps, le contretemps (0.5) est déplacé à SWING ; triolets et doubles
 * croches gardent leur place */
static double swung(double b)
{
    double k = floor(b + 1e-9), f = b - k;
    if (fabs(f - 0.5) < 1e-6) f = SWING;
    return k + f;
}

static int parse_jazz(const char *score, Jazz *jz, FluteNote *out, int n, int max)
{
    static const int semis[7] = { 9, 11, 0, 2, 4, 5, 7 };
    char *copy = strdup(score);
    for (char *tok = strtok(copy, " \t\n"); tok; tok = strtok(NULL, " \t\n")) {
        if (tok[0] == '@') { jz->dyn = (float)atof(tok + 1); continue; }
        if (tok[0] == '|') {
            double inbar = jz->beat - 4.0 * floor(jz->beat / 4.0 + 1e-6);
            if (inbar > 1e-4 && inbar < 4.0 - 1e-4)
                fprintf(stderr, "bitume : mesure %d incomplète (%.3f temps)\n", jz->bar, inbar);
            jz->bar++;
            continue;
        }
        const char *c = tok;
        int accent = 0, ghost = 0, stacc = 0, slur = 0, tongue = 0, vib = 0;
        float scoop = 0.0f, fall = 0.0f;
        for (;; c++) {
            if (*c == '>') accent = 1;
            else if (*c == ',') ghost = 1;
            else if (*c == '.') stacc = 1;
            else if (*c == '_') slur = 1;
            else if (*c == '\'') tongue = 1;
            else if (*c == '~') vib = 1;
            else if (*c == '/') scoop += scoop > 0.0f ? 1.0f : 1.0f;
            else if (*c == '\\') fall += fall > 0.0f ? 3.0f : 2.0f;
            else break;
        }
        char letter = (char)tolower((unsigned char)*c++);
        int rest = letter == 'r';
        double midi = 0.0;
        if (!rest) {
            if (letter < 'a' || letter > 'g') { fprintf(stderr, "bitume : jeton '%s'\n", tok); continue; }
            int acc = 0;
            if (*c == '#') { acc = 1; c++; }
            else if (*c == 'b' && isdigit((unsigned char)c[1])) { acc = -1; c++; }
            midi = 12 * (*c++ - '0' + 1) + semis[letter - 'a'] + acc;
        }
        double d8 = 1.0; /* durée en croches */
        if (*c == ':') {
            c++;
            if (*c == 't') d8 = 2.0 / 3.0;
            else d8 = atof(c);
        }
        double d = d8 * 0.5; /* en temps */
        double b0 = jz->beat, b1 = b0 + d;
        if (!rest && n < max) {
            double frac = b0 - floor(b0 + 1e-9);
            int eighth = fabs(d8 - 1.0) < 1e-6;
            int upbeat = fabs(frac - 0.5) < 1e-6, downbeat = frac < 1e-6;
            /* articulation bebop : la croche du temps est liée au contretemps qui la précède */
            int contiguous = fabs(jz->last_end - b0) < 1e-6;
            int auto_slur = eighth && downbeat && contiguous && jz->last_upbeat_eighth;
            FluteNote *fn = &out[n++];
            memset(fn, 0, sizeof *fn);
            double spb = 60.0 / BPM;
            /* un peu de jeu dans la mise en place : ±6 ms */
            fn->start = 1.0 + swung(b0) * spb + 0.006 * gauss3();
            double end = 1.0 + swung(b1) * spb;
            fn->dur = end - fn->start;
            if (stacc) fn->dur *= 0.45;
            fn->midi = midi;
            float dy = jz->dyn;
            if (eighth && upbeat) dy *= 1.07f;    /* contretemps attaqués, un peu appuyés */
            if (eighth && downbeat) dy *= 0.94f;
            if (accent) dy *= 1.22f;
            if (ghost) dy *= 0.62f;
            fn->dyn = dy * powf(10.0f, (float)gauss3() * 1.5f / 27.0f);
            fn->slur = !tongue && contiguous && (slur || auto_slur);
            fn->vib = vib ? 0.75f : (d >= 2.0 ? 0.3f : 0.0f);
            fn->scoop = scoop;
            fn->fall = fall;
            fn->bpos = (float)fmod(b0, 4.0);
            fn->qdur = 0.0f; /* pas de rubato baroque */
            jz->last_end = b1;
            jz->last_upbeat_eighth = eighth && upbeat;
        } else {
            jz->last_upbeat_eighth = 0;
            jz->last_end = -1.0;
        }
        jz->beat = b1;
    }
    free(copy);
    return n;
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "bitume.wav";
    rnd_seed(1958);
    flute_set_timbre(FLUTE_MODERN);

    static FluteNote notes[MAX_NOTES];
    int n = 0;
    Jazz jz = { 0.0, 0.62f, 1, -1.0, 0 };

    n = parse_jazz(INTRO, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(HEAD_1_11, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(HEAD_12, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(HEAD_1_11, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(HEAD_12, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(SOLO_1, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(SOLO_2, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(SOLO_3, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(HEAD_1_11, &jz, notes, n, MAX_NOTES);
    n = parse_jazz(CODA, &jz, notes, n, MAX_NOTES);
    flute_articulate(notes, n); /* qdur = 0 : seulement les durées jouées (langue / liaisons) */

    double lo = 200, hi = 0;
    for (int i = 0; i < n; i++) {
        if (notes[i].midi < lo) lo = notes[i].midi;
        if (notes[i].midi > hi) hi = notes[i].midi;
    }
    double end = notes[n - 1].start + notes[n - 1].dur;
    fprintf(stderr, "%d notes, %d mesures, tessiture MIDI %.0f–%.0f, %.1f s\n", n, jz.bar - 1, lo, hi, end);

    size_t frames = (size_t)((end + 3.0) * SR);
    Buffer dry = buf_new(frames);
    flute_render(&dry, notes, n);
    /* un club : salle courte et mate, la flûte de près */
    Buffer master = buf_new(frames);
    flute_room_ex(&dry, &master, 1.1f, 4500.0f, 0.17f, 0.012);
    fx_fade_out(&master, frames - (size_t)(1.0 * SR), frames);
    fx_normalize(&master, 0.89f);

    if (wav_write(out, &master)) return 1;
    fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)frames / SR);
    return 0;
}
