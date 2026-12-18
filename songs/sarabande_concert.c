/*
 * sarabande_concert.c — Interprétation de concert sculptée note par note en C
 * de la Sarabande de la Partita en la mineur BWV 1013 de J.-S. Bach.
 *
 * Contrairement au lecteur de partition générique (bin/play_score), chaque note
 * est posée individuellement en C avec ses propres choix de soliste :
 *   - rubato expressif mesure par mesure (appui de Sarabande, retenues cadentielles),
 *   - coups de langue baroques inégaux (Quantz : « tu / du / ru ») et liaisons,
 *   - angle d'embouchure (sombre/rentré vs clair/ouvert) et souffle intime,
 *   - profil d'enveloppe par note (messa di voce, soupir/diminuendo, élan),
 *   - justesse expressive (sensibles tirées, appoggiatures attendries),
 *   - vibrato/flattement choisi uniquement sur les sommets chantants,
 *   - respirations placées exactement aux césures harmoniques (sans coupure mécanique),
 *   - reprise A' véritablement réinterprétée avec agréments baroques (appoggiatures,
 *     coulés, trilles, inégalité), et micro-variations physiques uniques sur chaque note.
 *
 * 100 % C pur, zéro sample.
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Hauteurs MIDI (diapason moderne La = 440 Hz ; la justesse baroque par doigté est dans flute.c) */
enum {
    D4 = 62, Ds4 = 63, E4 = 64, F4 = 65, Fs4 = 66, G4 = 67, Gs4 = 68, A4 = 69, Bb4 = 70, B4 = 71,
    C5 = 72, Cs5 = 73, D5 = 74, Ds5 = 75, E5 = 76, F5 = 77, Fs5 = 78, G5 = 79, Gs5 = 80, A5 = 81, Bb5 = 82, B5 = 83,
    C6 = 84, Cs6 = 85, D6 = 86
};

/* Durées écrites (en noires) */
#define Q32 0.125
#define Q16 0.25
#define Q16D 0.375
#define Q8  0.50
#define Q8D 0.75
#define Q4  1.00
#define Q4D 1.50
#define Q2  2.00
#define Q2D 3.00

/* Gestes d'interprétation (lisibles dans le code) */
#define TU   0.65f   /* attaque baroque nette (temps fort / départ de phrase) */
#define DU   0.10f   /* attaque douce et chantante */
#define RU  -0.55f   /* attaque liquide et légère (note faible / passage) */

#define SIGH  -0.62f /* diminuendo en soupir */
#define BELL   0.00f /* messa di voce / cloche */
#define PUSH   0.55f /* élan vers la note suivante */

#define DARK  -0.45f /* embouchure rentrée, bois sombre et voilé */
#define WARM  -0.12f /* timbre chaleureux, intime */
#define OPEN   0.18f /* embouchure ouverte, timbre plein */
#define BRIGHT 0.45f /* projection claire de sommet */

#define MAX_NOTES 1024

typedef struct {
    FluteNote notes[MAX_NOTES];
    int n;
    double sec;
    double bpm;
    float dyn_scale;
    float color_bias;
    float air_bias;
} Perf;

static double gauss_s(void) { return (rnd() + rnd() + rnd()) * 0.57735027; }

/* Pose une note unique : combine le geste explicite du soliste et d'infimes
 * micro-variations physiques (aucune note n'est jamais mathématiquement identique). */
static void N(Perf *p, int midi, double beats, double stretch,
              float dyn, float shape, float color, float air,
              float tongue, float cents, float vib, int slur, int trill)
{
    if (p->n >= MAX_NOTES) return;
    double dur = beats * (60.0 / p->bpm) * stretch * (1.0 + 0.014 * gauss_s());
    FluteNote *fn = &p->notes[p->n++];
    memset(fn, 0, sizeof *fn);
    fn->start = p->sec;
    fn->dur = dur;
    fn->midi = (double)midi;
    fn->dyn = dyn * p->dyn_scale * (float)(1.0 + 0.018 * gauss_s());
    fn->slur = slur;
    fn->trill = trill;
    fn->vib = vib > 0.0f ? vib * (float)(0.92 + 0.16 * fabs(gauss_s())) : 0.0f;
    fn->qdur = 0.0f; /* posée à la main : pas de rubato ni respiration automatique */
    fn->bar_beats = 3.0f;
    fn->shape = (float)fmin(fmax(shape + 0.09 * gauss_s(), -0.95), 0.95);
    fn->color = (float)fmin(fmax(color + p->color_bias + 0.08 * gauss_s(), -0.90), 0.90);
    fn->air = (float)fmin(fmax(air + p->air_bias + 0.06 * gauss_s(), -0.35), 0.55);
    fn->tongue = slur ? 0.0f : (float)fmin(fmax(tongue + 0.10 * gauss_s(), -0.95), 0.95);
    fn->cents = (float)(cents + 1.5 * gauss_s());
    fn->vib_rate = (float)fmin(fmax(4.95 + (midi > 77 ? 0.25 : -0.10) + 0.28 * gauss_s(), 4.3), 5.8);
    fn->vib_delay = (float)fmin(fmax(0.14 + (dur > 1.2 ? 0.08 : 0.0) + 0.04 * fabs(gauss_s()), 0.08), 0.34);
    p->sec += dur;
}

/* Raccourci pour une note rapide dans une vague liée ou légère (16e/8e) */
static void W(Perf *p, int midi, double beats, double stretch,
              float dyn, float color, float tongue, int slur)
{
    N(p, midi, beats, stretch, dyn, slur ? -0.25f : 0.05f, color,
      slur ? 0.08f : 0.02f, tongue, 0.0f, 0.0f, slur, 0);
}

/* Respiration explicite du soliste (durée en secondes) : déclenche l'inspiration buccale */
static void breath(Perf *p, double sec)
{
    /* légère détente sur la note qui précède la respiration */
    if (p->n > 0) {
        p->notes[p->n - 1].shape = fminf(p->notes[p->n - 1].shape, -0.55f);
        p->notes[p->n - 1].air += 0.08f;
    }
    p->sec += sec * (1.0 + 0.05 * gauss_s());
}

/* Agrément baroque (appoggiature / coulé) fondu dans la note suivante */
static void grace(Perf *p, int midi, double beats, float dyn, float color, float cents, int slur_in)
{
    N(p, midi, beats, 0.95, dyn, -0.35f, color, 0.14f, RU, cents, 0.0f, slur_in, 0);
}

/* Finalise les séparations de coup de langue inégales (« tu » plus détaché, « ru » fluide) */
static void finish_articulation(Perf *p)
{
    for (int i = 0; i < p->n; i++) {
        FluteNote *a = &p->notes[i];
        double end = a->start + a->dur;
        if (i + 1 < p->n && p->notes[i + 1].slur && p->notes[i + 1].start - end < 0.02) {
            a->dur = p->notes[i + 1].start - a->start;
        } else if (i + 1 < p->n && p->notes[i + 1].start - end < 0.08) {
            double tg = (double)p->notes[i + 1].tongue;
            double gap = fmin(0.030 * fmin(fmax(1.0 + 0.38 * tg, 0.50), 1.40), 0.22 * a->dur);
            a->dur -= gap;
        }
    }
}

/* ==================== SECTION A (mesures 1–16) ==================== */
static void play_section_A(Perf *p, int repeat)
{
    if (!repeat) {
        p->dyn_scale = 1.00f;
        p->color_bias = 0.00f;
        p->air_bias = 0.00f;
    } else {
        /* Reprise A' : intimité en écho, embouchure légèrement rentrée, plus de souffle et agréments */
        p->dyn_scale = 0.87f;
        p->color_bias = -0.22f;
        p->air_bias = 0.16f;
    }

    /* Mesure 1 : entrée noble en la mineur — à la reprise, appoggiature tendre d5->c5 */
    N(p, A4, Q8, 1.12, 0.56f, PUSH, WARM, 0.12f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.02, 0.59f, PUSH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    if (!repeat) {
        N(p, C5, Q8, 1.14, 0.65f, BELL, OPEN, 0.04f, TU,  0.0f, 0.0f, 0, 0);
    } else {
        grace(p, D5, Q16, 0.62f, WARM, -2.5f, 0);
        N(p, C5, Q16, 1.18, 0.58f, SIGH, DARK, 0.14f, RU, 0.0f, 0.0f, 1, 0);
    }
    N(p, E5, Q8, 1.08, 0.68f, SIGH, OPEN, 0.00f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Gs4,Q8, 1.06, 0.55f, PUSH, DARK, 0.16f, DU, +4.5f, 0.0f, 0, 0); /* sensible tirée */
    N(p, A4, Q8, 1.04, 0.58f, BELL, WARM, 0.10f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesure 2 : le célèbre soupir sur Fa grave (blanche) — à la reprise, coulé e4->f4 */
    if (!repeat) {
        N(p, F4, Q2, 1.12, 0.62f, BELL, DARK, 0.24f, DU, -2.5f, 0.72f, 0, 0);
    } else {
        grace(p, E4, Q32, 0.52f, DARK, 0.0f, 0);
        N(p, F4, Q2 - Q32, 1.16, 0.60f, SIGH, DARK, 0.30f, RU, -3.0f, 0.85f, 1, 0);
    }
    N(p, E4, Q8, 1.06, 0.52f, PUSH, DARK, 0.20f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Fs4,Q8, 1.05, 0.55f, PUSH, WARM, 0.10f, RU, +3.5f, 0.0f, 0, 0);

    /* Mesure 3 : montée expressive vers le soupir Fa5-Mi5 */
    N(p, Gs4,Q8, 1.08, 0.59f, PUSH, DARK, 0.12f, TU, +4.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.00, 0.61f, PUSH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.08, 0.64f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.04, 0.68f, PUSH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, F5, Q8, 1.14, 0.72f, SIGH, WARM, 0.08f, TU, -3.5f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.04, 0.62f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f, 1, 0);

    /* Mesure 4 : demi-cadence sur Si4 (trille discret à la reprise) + respiration */
    N(p, D5, Q8, 1.06, 0.61f, SIGH, WARM, 0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.00, 0.56f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.08, 0.60f, SIGH, DARK, 0.12f, DU, -2.5f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.06, 0.55f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f, 0, 0);
    if (!repeat) {
        N(p, B4, Q4, 1.18, 0.58f, SIGH, WARM, 0.14f, DU,  0.0f, 0.60f, 0, 0);
    } else {
        N(p, B4, Q4, 1.24, 0.56f, SIGH, DARK, 0.16f, DU,  0.0f, 0.0f, 0, 1); /* pincé/trille demi-ton */
    }
    breath(p, repeat ? 0.38 : 0.34);

    /* Mesure 5 : reprise plus affirmée qui prépare le grand élan vers Fa5 */
    N(p, A4, Q8, 1.08, 0.60f, PUSH, WARM, 0.08f, TU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.00, 0.63f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.10, 0.67f, PUSH, OPEN, 0.02f, TU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.06, 0.71f, PUSH, BRIGHT,-0.04f,DU, 0.0f, 0.0f, 0, 0);
    N(p, Gs4,Q8, 1.04, 0.58f, PUSH, DARK, 0.12f, DU, +4.5f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.06, 0.62f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesure 6 : plainte Fa5 -> Mi5% -> Ré5 (longue appoggiature Sol5->Fa5 à la reprise !) */
    if (!repeat) {
        N(p, F5, Q4, 1.16, 0.74f, SIGH, OPEN, 0.04f, TU, -3.5f, 0.85f, 0, 0);
    } else {
        grace(p, G5, Q8, 0.70f, OPEN, 0.0f, 0);
        N(p, F5, Q8, 1.20, 0.64f, SIGH, DARK, 0.14f, RU, -3.0f, 0.65f, 1, 0);
    }
    N(p, E5, Q4, 1.14, 0.66f, BELL, WARM, 0.06f, DU,  0.0f, 0.0f, 0, 1); /* trille Fa5-Mi5 */
    N(p, D5, Q4, 1.12, 0.57f, SIGH, WARM, 0.14f, RU,  0.0f, 0.45f, 0, 0);
    breath(p, 0.27);

    /* Mesure 7 : éclaircie vers do majeur */
    N(p, G4, Q8, 1.08, 0.58f, PUSH, WARM, 0.10f, TU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.00, 0.61f, PUSH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.08, 0.64f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.04, 0.68f, PUSH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Fs4,Q8, 1.05, 0.56f, PUSH, WARM, 0.10f, DU, +4.0f, 0.0f, 0, 0);
    N(p, G4, Q8, 1.04, 0.60f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesure 8 : Mi5 -> Ré5~ -> Do5 (appoggiature Fa5->Mi5 à la reprise) */
    if (!repeat) {
        N(p, E5, Q4, 1.14, 0.72f, BELL, BRIGHT,-0.04f, TU, 0.0f, 0.78f, 0, 0);
    } else {
        grace(p, F5, Q16, 0.68f, OPEN, -2.5f, 0);
        N(p, E5, Q8D, 1.16, 0.65f, SIGH, WARM, 0.08f, RU, 0.0f, 0.70f, 1, 0);
    }
    N(p, D5, Q4, 1.12, 0.64f, BELL, WARM, 0.04f, DU,  0.0f, 0.0f, 0, 2); /* trille Mi5-Ré5 */
    N(p, C5, Q8, 1.06, 0.60f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.02, 0.65f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);

    /* Mesure 9 : élan lumineux en do majeur */
    N(p, G5, Q8, 1.10, 0.74f, BELL, BRIGHT,-0.06f, TU, 0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 0.99, 0.67f, SIGH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.05, 0.64f, SIGH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 0.99, 0.60f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.04, 0.58f, PUSH, WARM, 0.08f, DU, +4.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.06, 0.62f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    breath(p, 0.25);

    /* Mesure 10–11 : première vague en doubles-croches (légère inégalité à la reprise) */
    {
        double ineq_a = repeat ? 1.06 : 1.00, ineq_b = repeat ? 0.94 : 1.00;
        N(p, G4, Q4 + Q16, 1.06, 0.60f, PUSH, WARM, 0.14f, TU, 0.0f, 0.55f, 0, 0);
        W(p, A4, Q16, 0.98 * ineq_a, 0.58f, WARM, DU, 0);
        W(p, B4, Q16, 0.97 * ineq_b, 0.60f, WARM, RU, 1);
        W(p, C5, Q16, 0.98 * ineq_a, 0.63f, OPEN, RU, 1);
        W(p, D5, Q16, 0.97 * ineq_b, 0.65f, OPEN, RU, 1);
        W(p, E5, Q16, 1.00,          0.68f, OPEN, DU, 0);
        N(p, F5, Q8,  1.06, 0.72f, PUSH, BRIGHT, 0.00f, TU, 0.0f, 0.0f, 0, 0);

        /* Mesure 11 */
        W(p, G5, Q16, 1.04 * ineq_a, 0.73f, BRIGHT, TU, 0);
        W(p, F5, Q16, 0.96 * ineq_b, 0.67f, OPEN,   RU, 1);
        W(p, E5, Q16, 0.99 * ineq_a, 0.65f, OPEN,   RU, 1);
        W(p, G5, Q16, 0.98 * ineq_b, 0.69f, BRIGHT, RU, 1);
        W(p, F5, Q16, 1.03 * ineq_a, 0.70f, OPEN,   DU, 0);
        W(p, E5, Q16, 0.96 * ineq_b, 0.64f, WARM,   RU, 1);
        W(p, D5, Q16, 0.99 * ineq_a, 0.62f, WARM,   RU, 1);
        W(p, F5, Q16, 0.98 * ineq_b, 0.66f, OPEN,   RU, 1);
        W(p, E5, Q16, 1.03 * ineq_a, 0.66f, OPEN,   DU, 0);
        W(p, D5, Q16, 0.97 * ineq_b, 0.61f, WARM,   RU, 1);
        W(p, C5, Q16, 1.00 * ineq_a, 0.58f, WARM,   RU, 1);
        W(p, E5, Q16, 1.02 * ineq_b, 0.61f, WARM,   DU, 0);
    }
    breath(p, 0.24);

    /* Mesure 12–13 : deuxième vague, plus haute et plus brûlante */
    {
        double ineq_a = repeat ? 1.06 : 1.00, ineq_b = repeat ? 0.94 : 1.00;
        N(p, A4, Q4D, 1.08, 0.64f, PUSH, WARM, 0.12f, TU, 0.0f, 0.65f, 0, 0);
        W(p, B4, Q16, 0.97 * ineq_a, 0.62f, WARM, DU, 0);
        W(p, C5, Q16, 0.96 * ineq_b, 0.65f, OPEN, RU, 1);
        W(p, D5, Q16, 0.97 * ineq_a, 0.68f, OPEN, RU, 1);
        W(p, E5, Q16, 0.96 * ineq_b, 0.71f, OPEN, RU, 1);
        W(p, F5, Q16, 1.00 * ineq_a, 0.74f, BRIGHT, DU, 0);
        W(p, G5, Q16, 1.02 * ineq_b, 0.76f, BRIGHT, RU, 1);

        /* Mesure 13 */
        W(p, A5, Q16, 1.06,          0.79f, BRIGHT, TU, 0);
        W(p, G5, Q16, 0.96,          0.72f, OPEN,   RU, 1);
        W(p, F5, Q16, 0.98,          0.69f, OPEN,   RU, 1);
        W(p, A5, Q16, 1.02,          0.76f, BRIGHT, DU, 0);
        W(p, G5, Q16, 0.96,          0.71f, OPEN,   RU, 1);
        W(p, F5, Q16, 0.98,          0.68f, OPEN,   RU, 1);
        W(p, E5, Q16, 0.98,          0.66f, WARM,   RU, 1);
        W(p, G5, Q16, 1.02,          0.72f, OPEN,   DU, 0);
        W(p, F5, Q16, 0.96,          0.68f, WARM,   RU, 1);
        W(p, E5, Q16, 0.98,          0.65f, WARM,   RU, 1);
        W(p, D5, Q16, 0.98,          0.63f, WARM,   RU, 1);
        W(p, F5, Q16, 1.02,          0.68f, OPEN,   DU, 0);
    }

    /* Mesure 14 : sommet rayonnant Do6-Ré6 puis descente vers la cadence */
    N(p, B5, Q8,  1.08, 0.76f, PUSH, BRIGHT,-0.06f, TU, +4.0f, 0.0f, 0, 0);
    W(p, C6, Q16, 1.02, 0.80f, BRIGHT, DU, 0);
    W(p, D6, Q16, 1.05, 0.82f, BRIGHT, RU, 1);
    W(p, C6, Q16, 0.98, 0.76f, BRIGHT, RU, 1);
    W(p, B5, Q16, 0.97, 0.72f, OPEN,   RU, 1);
    W(p, A5, Q16, 1.00, 0.71f, OPEN,   DU, 0);
    W(p, G5, Q16, 0.97, 0.67f, OPEN,   RU, 1);
    W(p, F5, Q16, 0.98, 0.65f, WARM,   RU, 1);
    W(p, E5, Q16, 0.99, 0.63f, WARM,   RU, 1);
    W(p, F5, Q16, 1.02, 0.65f, WARM,   DU, 0);
    W(p, D5, Q16, 1.06, 0.61f, WARM,   RU, 1);

    /* Mesure 15–16 : cadence éloquente en do majeur avec retenue naturelle */
    N(p, E5, Q8,  1.08, 0.66f, SIGH, OPEN,  0.02f, TU, 0.0f, 0.0f, 0, 0);
    W(p, D5, Q16, 1.02, 0.60f, WARM, DU, 0);
    W(p, C5, Q16, 1.04, 0.58f, WARM, RU, 1);
    N(p, G5, Q8,  1.10, 0.69f, BELL, OPEN,  0.00f, TU, 0.0f, 0.0f, 0, 0);
    N(p, A5, Q8,  1.08, 0.68f, SIGH, OPEN,  0.02f, DU, 0.0f, 0.0f, 0, 0);
    N(p, E5, Q8,  1.16, 0.62f, SIGH, WARM,  0.08f, DU, 0.0f, 0.0f, 0, 0);
    if (!repeat) {
        W(p, D5, Q16, 1.20, 0.58f, WARM, DU, 0);
        W(p, C5, Q16, 1.26, 0.54f, DARK, RU, 1);
    } else {
        /* agrément cadentiel à la reprise : petit trille doux sur Ré5 */
        N(p, D5, Q8,  1.28, 0.57f, SIGH, DARK,  0.14f, DU, 0.0f, 0.0f, 0, 2);
    }
    N(p, C5, Q2D, repeat ? 1.06 : 1.02, repeat ? 0.55f : 0.60f,
      SIGH, repeat ? DARK : WARM, repeat ? 0.22f : 0.14f, DU, 0.0f, 0.72f, 0, 0);
}

/* ==================== SECTION B (mesures 17–46) ==================== */
static void play_section_B(Perf *p)
{
    p->dyn_scale = 1.00f;
    p->color_bias = 0.00f;
    p->air_bias = 0.00f;

    /* Mesure 17–18 : entrée mystérieuse et retenue de la seconde partie */
    N(p, E5, Q8, 1.12, 0.60f, BELL, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.04, 0.57f, SIGH, DARK, 0.14f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.08, 0.56f, PUSH, WARM, 0.10f, DU, +3.5f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.04, 0.60f, PUSH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.14, 0.72f, SIGH, OPEN, 0.00f, TU,  0.0f, 0.0f, 0, 0);
    N(p, G5, Q8, 1.06, 0.65f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);

    N(p, E5, Q2, 1.14, 0.64f, BELL, WARM, 0.12f, DU,  0.0f, 0.80f, 0, 0);
    N(p, D5, Q8, 1.06, 0.57f, PUSH, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.04, 0.61f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesure 19–20 : grands sauts expressifs puis résolution tendre en la mineur */
    N(p, F5, Q8, 1.10, 0.69f, SIGH, OPEN, 0.04f, TU, -3.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.02, 0.62f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Gs4,Q8, 1.12, 0.57f, PUSH, DARK, 0.18f, TU, +4.5f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.04, 0.66f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B5, Q8, 1.14, 0.75f, SIGH, BRIGHT,-0.04f, TU, 0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.06, 0.61f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f, 0, 0);

    N(p, C5, Q4, 1.12, 0.64f, SIGH, WARM, 0.08f, DU,  0.0f, 0.65f, 0, 0);
    N(p, B4, Q8, 1.06, 0.58f, PUSH, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.06, 0.60f, SIGH, DARK, 0.12f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q4, 1.16, 0.56f, SIGH, DARK, 0.16f, DU,  0.0f, 0.50f, 0, 0);
    breath(p, 0.36);

    /* Mesure 21–22 : cœur tragique en ré mineur (si bémol voilé et déchirant) */
    N(p, A5, Q8,  1.10, 0.72f, SIGH, OPEN,  0.00f, TU,  0.0f, 0.0f, 0, 0);
    W(p, G5, Q16, 1.00, 0.65f, WARM, DU, 0);
    W(p, F5, Q16, 1.02, 0.62f, WARM, RU, 1);
    N(p, E5, Q8,  1.06, 0.63f, SIGH, WARM,  0.04f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8,  1.02, 0.59f, SIGH, WARM,  0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Cs5,Q8,  1.08, 0.62f, PUSH, DARK,  0.10f, DU, +5.0f, 0.0f, 0, 0);
    N(p, D5, Q8,  1.06, 0.65f, PUSH, OPEN,  0.02f, RU,  0.0f, 0.0f, 0, 0);

    N(p, Bb5,Q8,  1.16, 0.77f, SIGH, WARM,  0.08f, TU, -4.0f, 0.0f, 0, 0); /* Bb5 déchirant */
    W(p, A5, Q16, 1.02, 0.70f, OPEN, DU, 0);
    W(p, G5, Q16, 1.00, 0.66f, WARM, RU, 1);
    N(p, F5, Q8,  1.08, 0.67f, SIGH, WARM,  0.06f, DU, -2.5f, 0.0f, 0, 0);
    N(p, E5, Q8,  1.04, 0.63f, SIGH, WARM,  0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8,  1.06, 0.70f, SIGH, OPEN,  0.00f, TU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q8,  1.08, 0.58f, SIGH, DARK,  0.16f, DU,  0.0f, 0.0f, 0, 0);
    breath(p, 0.24);

    /* Mesure 23–25 : tension extrême vers le sommet Ré6 (Do#6 sensible brûlante !) */
    W(p, F4, Q16, 1.12, 0.62f, DARK, TU, 0);
    W(p, A5, Q16, 1.02, 0.74f, OPEN, DU, 1);
    W(p, G5, Q16, 0.99, 0.69f, OPEN, RU, 1);
    W(p, F5, Q16, 1.00, 0.66f, WARM, RU, 1);
    N(p, E5, Q8,  1.06, 0.66f, SIGH, OPEN,  0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8,  1.02, 0.62f, SIGH, WARM,  0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Cs5,Q8,  1.06, 0.64f, PUSH, DARK,  0.08f, DU, +5.0f, 0.0f, 0, 0);
    N(p, D5, Q8,  1.04, 0.67f, PUSH, OPEN,  0.02f, RU,  0.0f, 0.0f, 0, 0);

    N(p, G4, Q8,  1.10, 0.65f, PUSH, WARM,  0.10f, TU,  0.0f, 0.0f, 0, 0);
    W(p, Bb5,Q16, 1.04, 0.78f, OPEN, TU, 0);
    W(p, A5, Q16, 0.99, 0.72f, OPEN, RU, 1);
    N(p, G5, Q8,  1.06, 0.72f, PUSH, OPEN,  0.00f, DU,  0.0f, 0.0f, 0, 0);
    W(p, F5, Q16, 1.00, 0.69f, OPEN, DU, 0);
    W(p, E5, Q16, 0.99, 0.67f, OPEN, RU, 1);
    N(p, Cs6,Q8,  1.12, 0.80f, PUSH, BRIGHT,-0.08f, TU, +6.0f, 0.0f, 0, 0); /* sensible brûlante */
    W(p, B5, Q16, 1.02, 0.76f, BRIGHT, DU, 0);
    W(p, Cs6,Q16, 1.06, 0.81f, BRIGHT, RU, 1);

    /* Mesure 25–26 : apogée Ré6 puis plongée apaisée dans le grave de ré mineur */
    N(p, D6, Q8,  1.16, 0.84f, SIGH, BRIGHT,-0.08f, TU, 0.0f, 0.0f, 0, 0);
    W(p, D5, Q16, 1.02, 0.64f, WARM, DU, 0);
    W(p, E5, Q16, 0.99, 0.66f, OPEN, RU, 1);
    N(p, F5, Q8,  1.06, 0.70f, PUSH, OPEN,  0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8,  1.08, 0.74f, SIGH, BRIGHT,-0.02f, TU, 0.0f, 0.0f, 0, 0);
    W(p, G5, Q16, 1.00, 0.68f, OPEN, DU, 0);
    W(p, F5, Q16, 0.98, 0.64f, WARM, RU, 1);
    W(p, E5, Q16, 0.99, 0.62f, WARM, RU, 1);
    W(p, F5, Q16, 1.02, 0.64f, WARM, RU, 1);

    N(p, D5, Q8, 1.08, 0.65f, SIGH, WARM, 0.08f, TU, 0.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.03, 0.60f, SIGH, WARM, 0.12f, RU, 0.0f, 0.0f, 0, 0);
    N(p, F4, Q8, 1.08, 0.57f, SIGH, DARK, 0.22f, DU, 0.0f, 0.0f, 0, 0);
    N(p, D4, Q8, 1.14, 0.56f, BELL, DARK, 0.28f, DU, 0.0f, 0.0f, 0, 0); /* ré grave boisé ! */
    N(p, F4, Q8, 1.04, 0.58f, PUSH, DARK, 0.20f, RU, 0.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.06, 0.61f, PUSH, WARM, 0.12f, RU, 0.0f, 0.0f, 0, 0);
    breath(p, 0.30);

    /* Mesures 27–30 : grande marche harmonique montante vers la dominante */
    N(p, B4, Q8, 1.06, 0.62f, PUSH, WARM, 0.08f, TU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 0.99, 0.64f, PUSH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.05, 0.67f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, F5, Q8, 1.02, 0.71f, PUSH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.10, 0.75f, SIGH, BRIGHT,-0.04f, TU, 0.0f, 0.0f, 0, 0);
    N(p, G5, Q8, 1.02, 0.69f, SIGH, OPEN, 0.02f, RU,  0.0f, 0.0f, 0, 0);

    N(p, F5, Q8, 1.06, 0.67f, SIGH, OPEN, 0.04f, TU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 0.99, 0.63f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.04, 0.61f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.00, 0.59f, SIGH, DARK, 0.12f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Gs5,Q8, 1.10, 0.72f, PUSH, OPEN, 0.02f, TU, +5.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.06, 0.74f, SIGH, BRIGHT,-0.02f, RU, 0.0f, 0.0f, 0, 0);

    N(p, Gs4,Q8, 1.10, 0.59f, PUSH, DARK, 0.14f, TU, +4.5f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.00, 0.62f, PUSH, WARM, 0.08f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.06, 0.65f, PUSH, OPEN, 0.04f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.03, 0.69f, PUSH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, F5, Q8, 1.10, 0.74f, SIGH, OPEN, 0.02f, TU, -3.5f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.02, 0.66f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);

    N(p, D5, Q8, 1.06, 0.64f, SIGH, WARM, 0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.00, 0.61f, SIGH, DARK, 0.10f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.04, 0.59f, SIGH, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.02, 0.58f, PUSH, WARM, 0.10f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.08, 0.74f, PUSH, BRIGHT,-0.04f, TU, 0.0f, 0.0f, 0, 0);
    N(p, C6, Q8, 1.08, 0.78f, PUSH, BRIGHT,-0.06f, DU, 0.0f, 0.0f, 0, 0);
    breath(p, 0.24);

    /* Mesures 31–32 : double cri sur Ré6 — 1re fois intense, 2e fois en écho bouleversant ! */
    N(p, D5, Q8, 1.08, 0.66f, PUSH, OPEN,   0.02f, TU,  0.0f, 0.0f, 0, 0);
    N(p, C6, Q8, 1.05, 0.79f, PUSH, BRIGHT,-0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B5, Q8, 1.04, 0.77f, PUSH, BRIGHT,-0.04f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D6, Q8, 1.14, 0.83f, SIGH, BRIGHT,-0.06f, TU,  0.0f, 0.0f, 0, 0);
    N(p, Gs5,Q8, 1.06, 0.72f, PUSH, OPEN,   0.02f, DU, +5.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.08, 0.73f, SIGH, OPEN,   0.02f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesure 32 : même motif en écho rentré (rhétorique baroque) */
    N(p, C5, Q8, 1.10, 0.56f, PUSH, DARK,   0.18f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C6, Q8, 1.06, 0.66f, PUSH, WARM,   0.12f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B5, Q8, 1.04, 0.64f, PUSH, WARM,   0.12f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D6, Q8, 1.16, 0.69f, SIGH, WARM,   0.14f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Gs5,Q8, 1.08, 0.61f, PUSH, DARK,   0.16f, DU, +4.5f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.08, 0.62f, SIGH, DARK,   0.16f, RU,  0.0f, 0.0f, 0, 0);

    /* Mesures 33–34 : chute vers la grande demi-cadence suspendue sur Mi4 */
    N(p, B4, Q8,  1.08, 0.60f, PUSH, WARM,  0.10f, TU,  0.0f, 0.0f, 0, 0);
    W(p, F5, Q16, 1.04, 0.67f, OPEN, DU, 0);
    W(p, E5, Q16, 1.02, 0.62f, WARM, RU, 1);
    N(p, D5, Q8,  1.08, 0.62f, SIGH, WARM,  0.08f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8,  1.06, 0.58f, SIGH, DARK,  0.12f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8,  1.10, 0.57f, SIGH, WARM,  0.12f, DU,  0.0f, 0.0f, 0, 0);
    W(p, C5, Q16, 1.08, 0.56f, DARK, DU, 0);
    W(p, D5, Q16, 1.12, 0.58f, WARM, RU, 1);

    N(p, Gs4,Q4D, 1.18, 0.60f, SIGH, DARK,  0.22f, DU, +3.5f, 0.75f, 0, 0);
    N(p, Fs4,Q8,  1.22, 0.53f, SIGH, DARK,  0.22f, RU,  0.0f, 0.0f,  0, 0);
    N(p, E4, Q4,  1.30, 0.50f, SIGH, DARK,  0.30f, DU,  0.0f, 0.45f, 0, 0);
    breath(p, 0.50); /* grand silence dramatique avant le retour du thème */

    /* Mesures 35–39 : retour ému du thème principal */
    N(p, A4, Q8, 1.14, 0.55f, PUSH, DARK, 0.16f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.04, 0.58f, PUSH, WARM, 0.10f, RU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.10, 0.63f, PUSH, WARM, 0.08f, TU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.06, 0.68f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Gs4,Q8, 1.06, 0.57f, PUSH, DARK, 0.14f, DU, +4.5f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.06, 0.61f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f, 0, 0);

    N(p, F5, Q4, 1.16, 0.74f, SIGH, OPEN, 0.04f, TU, -3.5f, 0.85f, 0, 0);
    N(p, E5, Q4, 1.14, 0.66f, BELL, WARM, 0.06f, DU,  0.0f, 0.0f,  0, 1); /* trille Fa5-Mi5 */
    N(p, D5, Q4, 1.12, 0.58f, SIGH, WARM, 0.12f, RU,  0.0f, 0.45f, 0, 0);
    breath(p, 0.28);

    N(p, B4, Q8, 1.08, 0.60f, PUSH, WARM, 0.08f, TU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.00, 0.63f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.06, 0.66f, PUSH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, F5, Q8, 1.04, 0.71f, PUSH, OPEN, 0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.08, 0.68f, SIGH, OPEN, 0.02f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.04, 0.63f, SIGH, WARM, 0.06f, RU,  0.0f, 0.0f, 0, 0);

    N(p, B5, Q8, 1.12, 0.77f, SIGH, BRIGHT,-0.04f, TU, 0.0f, 0.0f, 0, 0);
    N(p, Gs5,Q8, 1.04, 0.70f, PUSH, OPEN,  0.02f, DU, +4.5f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.06, 0.72f, BELL, OPEN,  0.00f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Fs5,Q8, 1.04, 0.66f, PUSH, OPEN,  0.02f, DU, +4.0f, 0.0f, 0, 0);
    N(p, Gs5,Q8, 1.06, 0.70f, PUSH, OPEN,  0.02f, DU, +4.5f, 0.0f, 0, 0);
    N(p, B5, Q8, 1.08, 0.75f, PUSH, BRIGHT,-0.04f, TU, 0.0f, 0.0f, 0, 0);

    N(p, E5, Q8, 1.08, 0.69f, SIGH, OPEN,  0.02f, TU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8, 1.02, 0.62f, SIGH, WARM,  0.08f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.06, 0.59f, SIGH, WARM,  0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.02, 0.56f, SIGH, WARM,  0.12f, RU,  0.0f, 0.0f, 0, 0);
    N(p, Gs4,Q8, 1.06, 0.55f, PUSH, DARK,  0.16f, DU, +4.0f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.08, 0.58f, SIGH, WARM,  0.12f, RU,  0.0f, 0.0f, 0, 0);
    breath(p, 0.34);

    /* Mesures 40–41 : dernière grande arche depuis le grave chaleureux (Mi4) */
    N(p, E4, Q4D, 1.08, 0.58f, PUSH, DARK, 0.22f, TU, 0.0f, 0.60f, 0, 0);
    W(p, Fs4,Q16, 0.99, 0.58f, WARM, DU, 0);
    W(p, Gs4,Q16, 0.98, 0.61f, WARM, RU, 1);
    W(p, A4, Q16, 0.98, 0.64f, WARM, RU, 1);
    W(p, B4, Q16, 0.98, 0.66f, OPEN, RU, 1);
    W(p, C5, Q16, 1.00, 0.68f, OPEN, DU, 0);
    W(p, D5, Q16, 1.02, 0.70f, OPEN, RU, 1);

    W(p, E5, Q16, 1.04, 0.72f, OPEN, TU, 0);
    W(p, D5, Q16, 0.97, 0.66f, WARM, RU, 1);
    W(p, C5, Q16, 0.98, 0.64f, WARM, RU, 1);
    W(p, E5, Q16, 1.02, 0.70f, OPEN, DU, 0);
    W(p, D5, Q16, 0.97, 0.65f, WARM, RU, 1);
    W(p, C5, Q16, 0.98, 0.62f, WARM, RU, 1);
    W(p, B4, Q16, 0.98, 0.60f, WARM, RU, 1);
    W(p, D5, Q16, 1.02, 0.65f, OPEN, DU, 0);
    W(p, C5, Q16, 0.97, 0.61f, WARM, RU, 1);
    W(p, B4, Q16, 0.98, 0.59f, WARM, RU, 1);
    W(p, A4, Q16, 0.98, 0.57f, WARM, RU, 1);
    W(p, C5, Q16, 1.03, 0.61f, WARM, DU, 0);
    breath(p, 0.26);

    /* Mesures 42–43 : montée sur Fa#4 vers l'ultime sommet */
    N(p, Fs4,Q4D, 1.08, 0.62f, PUSH, WARM, 0.14f, TU, +3.0f, 0.65f, 0, 0);
    W(p, Gs4,Q16, 0.98, 0.62f, WARM, DU, 0);
    W(p, A4, Q16, 0.97, 0.65f, OPEN, RU, 1);
    W(p, B4, Q16, 0.97, 0.68f, OPEN, RU, 1);
    W(p, C5, Q16, 0.97, 0.71f, OPEN, RU, 1);
    W(p, D5, Q16, 1.00, 0.73f, OPEN, DU, 0);
    W(p, E5, Q16, 1.02, 0.75f, BRIGHT, RU, 1);

    W(p, F5, Q16, 1.04, 0.76f, BRIGHT, TU, 0);
    W(p, E5, Q16, 0.97, 0.70f, OPEN,   RU, 1);
    W(p, D5, Q16, 0.98, 0.67f, WARM,   RU, 1);
    W(p, F5, Q16, 1.00, 0.72f, OPEN,   RU, 1);
    W(p, E5, Q16, 1.03, 0.72f, OPEN,   DU, 0);
    W(p, D5, Q16, 0.97, 0.66f, WARM,   RU, 1);
    W(p, C5, Q16, 0.98, 0.64f, WARM,   RU, 1);
    W(p, E5, Q16, 1.02, 0.69f, OPEN,   DU, 0);
    W(p, D5, Q16, 0.97, 0.65f, WARM,   RU, 1);
    W(p, C5, Q16, 0.98, 0.63f, WARM,   RU, 1);
    W(p, B4, Q16, 0.99, 0.61f, WARM,   RU, 1);
    W(p, D5, Q16, 1.03, 0.66f, OPEN,   DU, 0);

    /* Mesures 44–46 : ultime éclat sur Ré6 puis grand ritardando apaisé sur La4 */
    N(p, Gs5,Q8,  1.08, 0.75f, PUSH, BRIGHT,-0.04f, TU, +5.0f, 0.0f, 0, 0);
    W(p, A5, Q16, 1.00, 0.77f, BRIGHT, DU, 0);
    W(p, B5, Q16, 0.99, 0.79f, BRIGHT, RU, 1);
    W(p, A5, Q16, 0.98, 0.75f, OPEN,   RU, 1);
    W(p, Gs5,Q16, 0.98, 0.72f, OPEN,   RU, 1);
    W(p, Fs5,Q16, 1.00, 0.71f, OPEN,   DU, 0);
    W(p, E5, Q16, 1.00, 0.69f, OPEN,   RU, 1);
    W(p, D6, Q16, 1.08, 0.81f, BRIGHT, TU, 0);
    W(p, C6, Q16, 1.02, 0.76f, OPEN,   RU, 1);
    W(p, D6, Q16, 1.04, 0.78f, BRIGHT, RU, 1);
    W(p, B5, Q16, 1.04, 0.73f, OPEN,   RU, 1);

    /* Mesure 45 : ritardando magistral vers le repos final */
    W(p, C6, Q16, 1.06, 0.74f, OPEN,   TU, 0);
    W(p, B5, Q16, 1.04, 0.69f, WARM,   RU, 1);
    W(p, A5, Q16, 1.06, 0.67f, WARM,   RU, 1);
    W(p, Gs5,Q16, 1.08, 0.65f, WARM,   RU, 1);
    N(p, A5, Q8,  1.16, 0.68f, SIGH,   WARM,  0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8,  1.22, 0.62f, SIGH,   WARM,  0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8,  1.28, 0.58f, SIGH,   DARK,  0.16f, DU,  0.0f, 0.0f, 0, 0);
    W(p, B4, Q16, 1.36, 0.56f, DARK,   DU, 0);
    W(p, A4, Q16, 1.44, 0.53f, DARK,   RU, 1);

    /* Mesure 46 : dernier La4 chaleureux qui respire et s'efface dans la pierre */
    N(p, A4, Q2D, 1.18, 0.58f, SIGH, WARM, 0.20f, DU, 0.0f, 0.75f, 0, 0);
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "sarabande_concert.wav";
    rnd_seed(1723);

    static Perf perf;
    memset(&perf, 0, sizeof perf);
    perf.bpm = 53.0;
    perf.sec = 0.65;

    play_section_A(&perf, 0);
    breath(&perf, 0.56);
    play_section_A(&perf, 1); /* reprise A' ornementée */
    breath(&perf, 0.52);
    play_section_B(&perf);
    finish_articulation(&perf);

    fprintf(stderr, "sarabande_concert : %d notes sculptées, %.1f s\n", perf.n, perf.sec);

    size_t frames = (size_t)((perf.sec + 4.5) * SR);
    Buffer dry = buf_new(frames);
    flute_set_timbre(FLUTE_TRAVERSO);
    flute_render(&dry, perf.notes, perf.n);

    Buffer master = buf_new(frames);
    flute_room_ex(&dry, &master, 2.25f, 4500.0f, 0.36f, 0.022);
    fx_fade_out(&master, frames - (size_t)(1.6 * SR), frames);
    fx_normalize(&master, 0.89f);

    int rc = wav_write(out, &master);
    buf_free(&dry);
    buf_free(&master);
    return rc;
}
