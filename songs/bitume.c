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
#define SPB (60.0 / BPM)
#define START (1.0 + 4.0 * SPB) /* une mesure de batterie seule avant la flûte */
#define MAX_ACC 1024
#ifndef BASS_GAIN
#define BASS_GAIN 1.0f
#endif
#ifndef DRUMS_GAIN
#define DRUMS_GAIN 1.0f
#endif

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
    double acc[MAX_ACC]; /* temps des notes accentuées : la batterie peut les souligner */
    int nacc;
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
            fn->start = START + swung(b0) * spb + 0.006 * gauss3();
            double end = START + swung(b1) * spb;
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
            if (accent && jz->nacc < MAX_ACC) jz->acc[jz->nacc++] = b0;
        } else {
            jz->last_upbeat_eighth = 0;
            jz->last_end = -1.0;
        }
        jz->beat = b1;
    }
    free(copy);
    return n;
}

/* ------------------------------------------------------- section rythmique ---- */

enum { Q_M7, Q_M7B5, Q_7B9, Q_7, Q_7LYD, Q_7ALT };
typedef struct { int root, q; } Chord; /* root : classe de hauteur, do = 0 */

static const int TONES[6][4] = {
    { 0, 3, 7, 10 }, { 0, 3, 6, 10 }, { 0, 4, 7, 10 }, { 0, 4, 7, 10 }, { 0, 4, 7, 10 }, { 0, 4, 8, 10 },
};
static const int SCALE[6][7] = {
    { 0, 2, 3, 5, 7, 9, 10 }, /* dorien         */
    { 0, 1, 3, 5, 6, 8, 10 }, /* locrien        */
    { 0, 1, 4, 5, 7, 8, 10 }, /* mixo b9 b13    */
    { 0, 2, 4, 5, 7, 9, 10 }, /* mixolydien     */
    { 0, 2, 4, 6, 7, 9, 10 }, /* lydien b7      */
    { 0, 1, 3, 4, 6, 8, 10 }, /* altéré         */
};

/* la grille, par demi-mesure */
static const Chord GRID[12][2] = {
    { { 5, Q_M7 }, { 5, Q_M7 } },     { { 10, Q_M7 }, { 10, Q_M7 } }, { { 5, Q_M7 }, { 5, Q_M7 } },
    { { 0, Q_M7B5 }, { 5, Q_7B9 } },  { { 10, Q_M7 }, { 10, Q_M7 } }, { { 10, Q_M7 }, { 3, Q_7 } },
    { { 5, Q_M7 }, { 5, Q_M7 } },     { { 8, Q_M7 }, { 1, Q_7LYD } }, { { 1, Q_7LYD }, { 1, Q_7LYD } },
    { { 0, Q_7ALT }, { 0, Q_7ALT } }, { { 5, Q_M7 }, { 5, Q_M7 } },   { { 7, Q_M7B5 }, { 0, Q_7B9 } },
};

enum { S_INTRO, S_HEAD1, S_HEAD2, S_SOLO1, S_SOLO2, S_SOLO3, S_HEADOUT, S_CODA, S_END };
#define NBARS 84
static int form_g[NBARS], form_s[NBARS];

static void build_form(void)
{
    int b = 0;
    for (int k = 8; k < 12; k++) { form_g[b] = k; form_s[b++] = S_INTRO; }
    const int secs[5] = { S_HEAD1, S_HEAD2, S_SOLO1, S_SOLO2, S_SOLO3 };
    for (int c = 0; c < 5; c++)
        for (int k = 0; k < 12; k++) { form_g[b] = k; form_s[b++] = secs[c]; }
    for (int k = 0; k < 11; k++) { form_g[b] = k; form_s[b++] = S_HEADOUT; }
    const int coda[7] = { 11, 8, 9, 10, 11, 8, 9 };
    for (int k = 0; k < 7; k++) { form_g[b] = coda[k]; form_s[b++] = S_CODA; }
    form_g[b] = 0; form_s[b++] = S_END;
    form_g[b] = 0; form_s[b++] = S_END;
}

static Chord chord_at(int beat)
{
    int bar = beat / 4;
    if (bar < 0) bar = 0;
    if (bar >= NBARS) bar = NBARS - 1;
    return GRID[form_g[bar]][(beat % 4) / 2];
}

static int same_chord(Chord a, Chord b) { return a.root == b.root && a.q == b.q; }

static double ur(void) { return 0.5 * (rnd() + 1.0); } /* uniforme [0, 1) */

#define BASS_LO 28 /* mi grave */
#define BASS_HI 50

/* note de classe pc la plus proche de ref, dans la tessiture */
static int near_pc(int pc, double ref)
{
    int best = -1;
    double bd = 1e9;
    for (int m = BASS_LO; m <= BASS_HI; m++)
        if (((m % 12) + 12) % 12 == ((pc % 12) + 12) % 12 && fabs(m - ref) < bd) { bd = fabs(m - ref); best = m; }
    return best;
}

static int in_set(int m, Chord c, const int *set, int n)
{
    int iv = (((m - c.root) % 12) + 12) % 12;
    for (int k = 0; k < n; k++) if (set[k] == iv) return 1;
    return 0;
}

static double tb(double beat) { return START + beat * SPB; } /* temps (s) d'une position en temps */

static void bass_note(Buffer *b, double beat, double beats, int m, float vel)
{
    double t = tb(beat) - 0.004 + 0.004 * gauss3(); /* la basse joue « sur le devant » du temps */
    jazz_bass(b, t, beats * SPB * 0.92, m, vel, -0.18f);
}

/* Contrebasse : en deux (blanches) pendant l'intro et le premier thème, puis « walking » (une
 * noire par temps) : fondamentale sur le temps fort de chaque accord, notes d'accord ou de gamme
 * qui marchent vers l'accord suivant, approche chromatique (ou par la quinte) juste avant lui. */
static void play_bass(Buffer *b)
{
    double prev = 41; /* fa */
    for (int beat = 0; beat < 82 * 4; beat++) {
        int bar = beat / 4, pos = beat % 4, sec = form_s[bar];
        Chord ch = chord_at(beat);
        int anchor = pos == 0 || !same_chord(ch, chord_at(beat - 1));
        if (sec == S_INTRO || sec == S_HEAD1) {
            if (pos != 0 && pos != 2) continue;
            int m;
            Chord nx = chord_at(beat + 2);
            if (anchor) m = near_pc(ch.root, prev);
            else if (ur() < 0.5) m = near_pc(ch.root + 7, prev);
            else { int T = near_pc(nx.root, prev); m = T + (prev <= T ? -1 : 1); }
            double len = 2.0;
            /* une croche « fantôme » de temps en temps, qui mène à l'accord suivant */
            if (pos == 2 && ur() < 0.35) {
                len = 1.5;
                int T = near_pc(nx.root, m);
                int g = T + (m <= T ? -1 : 1);
                jazz_bass(b, tb(beat + 1 + SWING) - 0.004, (1.0 - SWING) * SPB * 0.8, g, 0.42f, -0.18f);
            }
            bass_note(b, beat, len, m, 0.7f + 0.05f * (float)gauss3());
            prev = m;
            continue;
        }
        int m;
        if (anchor) {
            m = near_pc(ch.root, prev);
            /* même accord qu'à la mesure d'avant : parfois la tierce ou la quinte */
            if (pos == 0 && same_chord(ch, chord_at(beat - 4)) && ur() < 0.3)
                m = near_pc(ch.root + TONES[ch.q][ur() < 0.5 ? 1 : 2], prev);
        } else {
            int a = beat + 1;
            while ((a % 4) != 0 && same_chord(chord_at(a), ch)) a++;
            int k = a - beat;
            Chord nx = chord_at(a);
            int T = near_pc(nx.root, prev);
            if (k == 1) {
                double r = ur();
                if (r < 0.55) m = T + (prev < T ? -1 : (prev > T ? 1 : (ur() < 0.5 ? -1 : 1)));
                else if (r < 0.8) m = near_pc(nx.root + 7, prev);
                else m = T + (prev < T ? -2 : 2);
                if (m == (int)prev) m = T + (prev <= T ? -1 : 1);
            } else {
                double ideal = prev + (T - prev) / (double)k;
                double best = 1e9;
                m = (int)prev + 2;
                for (int c = (int)prev - 7; c <= (int)prev + 7; c++) {
                    if (c == (int)prev || c < BASS_LO || c > BASS_HI) continue;
                    int ct = in_set(c, ch, TONES[ch.q], 4), sc = in_set(c, ch, SCALE[ch.q], 7);
                    if (!ct && !sc) continue;
                    double score = fabs(c - ideal) + (ct ? 0.0 : 0.7) + 0.9 * ur();
                    if (score < best) { best = score; m = c; }
                }
            }
            if (m < BASS_LO) m += 12;
            if (m > BASS_HI) m -= 12;
        }
        float vel = 0.66f + (pos % 2 ? 0.05f : 0.0f) + 0.04f * (float)gauss3();
        bass_note(b, beat, 1.0, m, vel);
        prev = m;
    }
    /* accord final : fa grave qui sonne */
    jazz_bass(b, tb(82 * 4) - 0.004, 3.2, 29, 0.85f, -0.18f);
}

static double inten(int sec)
{
    switch (sec) {
    case S_INTRO: return 0.45;
    case S_HEAD1: return 0.5;
    case S_HEAD2: return 0.6;
    case S_SOLO1: return 0.55;
    case S_SOLO2: return 0.7;
    case S_SOLO3: return 0.9;
    case S_HEADOUT: return 0.65;
    default: return 0.7;
    }
}

#define RIDE_SW 0.66 /* le batteur swingue plus « en triolet » que le soliste */

static void fill(Buffer *d, int bar, double I)
{
    /* relance en triolets sur les temps 3 et 4, de plus en plus fort */
    for (int k = 0; k < 6; k++) {
        double p = bar * 4 + 2.0 + k / 3.0;
        float v = (float)((0.28 + 0.07 * k) * (0.8 + 0.4 * I));
        if (k == 3 && ur() < 0.5) continue;
        jazz_snare(d, tb(p) + 0.004 * gauss3(), v);
    }
    jazz_kick(d, tb(bar * 4 + 3.0 + 2.0 / 3.0), 0.45f);
}

/* Batterie : la ride fait le swing (noire, noire-croche de triolet sur 2 et 4), la charleston
 * au pied ferme 2 et 4, la grosse caisse « plume » chaque temps (à peine audible), la caisse
 * claire commente (contretemps, notes fantômes), souligne les accents du thème et relance à
 * la fin de chaque grille ; crash au début des chorus. */
static void play_drums(Buffer *d, const Jazz *jz)
{
    for (int bar = -1; bar < 82; bar++) {
        int sec = bar < 0 ? S_INTRO : form_s[bar];
        double I = inten(sec);
        int last_of_chorus = bar == -1 || bar == 3 || (bar >= 4 && bar < 64 && (bar - 4) % 12 == 11) || bar == 79;
        for (int k = 0; k < 4; k++) {
            double p = bar * 4 + k;
            float rv = (float)((k % 2 ? 0.62 : 0.5) * (0.85 + 0.3 * I) + 0.04 * gauss3());
            jazz_ride(d, tb(p) + 0.003 * gauss3(), rv);
            int skip = (k % 2 == 1) ? ur() > 0.05 : ur() < 0.12 * I;
            if (last_of_chorus && k >= 2) skip = 0;
            if (skip) jazz_ride(d, tb(p + RIDE_SW) + 0.003 * gauss3(), (float)(0.38 * (0.85 + 0.3 * I) + 0.03 * gauss3()));
            if (k % 2 == 1) jazz_hat_foot(d, tb(p) + 0.002 * gauss3(), 0.5f + 0.05f * (float)gauss3());
            if (bar >= 0) jazz_kick(d, tb(p) + 0.003 * gauss3(), 0.07f + 0.02f * (float)I);
            /* comping de caisse claire */
            if (bar >= 0 && sec != S_INTRO && sec != S_HEAD1 && !(last_of_chorus && k >= 2)) {
                if (ur() < 0.06 + 0.16 * I) {
                    float v = (float)(0.18 + 0.28 * I * ur());
                    jazz_snare(d, tb(p + RIDE_SW) + 0.004 * gauss3(), v);
                    if (ur() < 0.25 * I) jazz_kick(d, tb(p + RIDE_SW), 0.35f + 0.2f * (float)I);
                }
                if (ur() < 0.05 * I) jazz_snare(d, tb(p + 1.0 / 3.0), 0.12f);
                if (ur() < 0.03 + 0.05 * I) jazz_snare(d, tb(p), 0.1f + 0.08f * (float)ur());
            }
        }
        if (last_of_chorus) fill(d, bar, I);
        if (bar == -1 || (bar >= 3 && bar < 64 && (bar - 3) % 12 == 0)) {
            /* début de chorus (ou de l'intro) : crash et grosse caisse */
            jazz_crash(d, tb((bar + 1) * 4) + 0.002, 0.55f + 0.2f * (float)I);
            jazz_kick(d, tb((bar + 1) * 4), 0.5f);
        }
    }
    /* les accents du thème, soulignés par la caisse claire et la grosse caisse */
    for (int i = 0; i < jz->nacc; i++) {
        double p = jz->acc[i];
        int bar = (int)floor(p / 4.0);
        if (bar < 0 || bar >= 82) continue;
        int sec = form_s[bar];
        if (sec != S_HEAD1 && sec != S_HEAD2 && sec != S_HEADOUT && sec != S_INTRO) continue;
        double frac = p - floor(p);
        double t = tb(floor(p) + (fabs(frac - 0.5) < 1e-6 ? SWING : frac));
        if (fabs(frac - 0.5) < 1e-6 && ur() < 0.55) {
            jazz_snare(d, t, 0.38f + 0.1f * (float)ur());
            jazz_kick(d, t, 0.3f);
        } else if (frac < 1e-6 && ur() < 0.2) jazz_kick(d, t, 0.35f);
    }
    /* fin : tout le monde ensemble sur le dernier accord */
    double tf = tb(82 * 4);
    jazz_crash(d, tf, 0.9f);
    jazz_ride(d, tf, 0.7f);
    jazz_kick(d, tf, 0.85f);
    jazz_snare(d, tf, 0.6f);
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "bitume.wav";
    rnd_seed(1958);
    flute_set_timbre(FLUTE_MODERN);

    static FluteNote notes[MAX_NOTES];
    int n = 0;
    static Jazz jz = { .beat = 0.0, .dyn = 0.62f, .bar = 1, .last_end = -1.0 };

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

    size_t frames = (size_t)((end + 4.0) * SR);
    Buffer dry = buf_new(frames);
    flute_render(&dry, notes, n);
    /* un club : salle courte et mate, la flûte de près */
    Buffer fl = buf_new(frames);
    flute_room_ex(&dry, &fl, 1.1f, 4500.0f, 0.17f, 0.012);

    /* section rythmique */
    build_form();
    jazz_seed(0xB0B1u);
    jazz_drums_init();
    Buffer bass = buf_new(frames), drums = buf_new(frames);
    play_bass(&bass);
    play_drums(&drums, &jz);
    fx_highpass(&bass, 32.0f);
    fx_highpass(&drums, 38.0f);
    /* même club pour la section rythmique */
    Buffer send = buf_new(frames), wet = buf_new(frames);
    buf_mix(&send, &drums, 1.0f);
    buf_mix(&send, &bass, 0.35f);
    fx_highpass(&send, 160.0f);
    fx_hall(&send, &wet, 1.1f, 4500.0f, 1959);

    if (argc > 2) { /* pistes séparées, pour régler l'équilibre */
        char pth[512];
        snprintf(pth, sizeof pth, "%s/flute.wav", argv[2]); wav_write(pth, &fl);
        snprintf(pth, sizeof pth, "%s/bass.wav", argv[2]); wav_write(pth, &bass);
        snprintf(pth, sizeof pth, "%s/drums.wav", argv[2]); wav_write(pth, &drums);
    }
    Buffer master = buf_new(frames);
    buf_mix(&master, &fl, 1.0f);
    buf_mix(&master, &bass, BASS_GAIN);
    buf_mix(&master, &drums, DRUMS_GAIN);
    buf_mix(&master, &wet, DRUMS_GAIN * 0.16f);
    fx_fade_out(&master, frames - (size_t)(1.5 * SR), frames);
    fx_normalize(&master, 0.89f);

    if (wav_write(out, &master)) return 1;
    fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)frames / SR);
    return 0;
}
