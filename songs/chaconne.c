/*
 * chaconne.c — « Chaconne en mi mineur » pour traverso seul.
 *
 * Composition originale dans le style baroque (Marais, Purcell, Bach, Telemann),
 * écrite et interprétée note par note en C pur (zéro sample).
 *
 * Basse obstinée (tétracorde de lamento descendant en 3/4, cycles de 8 mesures) :
 *   Em | Em/D | Cmaj7 (Am/C) | B7  ||  Em | Am7 | F#ø7 → B7 | Em
 *
 * Architecture (80 mesures, ~3:30) :
 *   Thème      (mes.  1– 8)  Lamento noble dans le grave chaleureux du buis (Em)
 *   Var. I     (mes.  9–16)  Cantabile orné à l'octave supérieure avec écho
 *   Var. II    (mes. 17–24)  Soupirs liés (Seufzer) et couleurs de doigtés fourchus
 *   Var. III   (mes. 25–32)  Vagues fluides en doubles-croches (inégalité Quantz)
 *   Var. IV    (mes. 33–40)  Bariolage : deux voix implicites sur une seule flûte
 *   Var. V     (mes. 41–48)  Orage : arpèges brisés sur deux octaves, napolitaine, cadence
 *   Var. VI    (mes. 49–56)  Maggiore : oasis lumineuse et apaisée en Mi majeur
 *   Var. VII   (mes. 57–64)  Maggiore : guirlandes légères, puis glissement chromatique vers Em
 *   Var. VIII  (mes. 65–72)  Retour tragique, pédale de Si, sommet Mi6 et lamento chromatique
 *   Coda       (mes. 73–80)  Retour transfiguré du Thème et extinction sur Mi4 boisé
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Hauteurs MIDI dans la tessiture authentique du traverso en ré (D4–E6) */
enum {
    D4 = 62, Ds4 = 63, E4 = 64, F4 = 65, Fs4 = 66, G4 = 67, Gs4 = 68, A4 = 69, As4 = 70, B4 = 71,
    C5 = 72, Cs5 = 73, D5 = 74, Ds5 = 75, E5 = 76, F5 = 77, Fs5 = 78, G5 = 79, Gs5 = 80, A5 = 81, As5 = 82, B5 = 83,
    C6 = 84, Cs6 = 85, D6 = 86, Ds6 = 87, E6 = 88
};

/* Durées en noires (mesure à 3/4 = 3.00 noires) */
#define Q32  0.125
#define Q16  0.25
#define Q16D 0.375
#define Q8   0.50
#define Q8D  0.75
#define Q4   1.00
#define Q4D  1.50
#define Q2   2.00
#define Q2D  3.00

/* Gestes baroques lisibles */
#define TU   0.65f   /* attaque nette sur appui / voix de basse */
#define DU   0.12f   /* attaque chantante */
#define RU  -0.58f   /* attaque liquide sur note faible / passage */

#define SIGH -0.62f  /* diminuendo en soupir */
#define BELL  0.00f  /* messa di voce */
#define PUSH  0.55f  /* élan vers la note suivante */

#define DARK  -0.46f /* embouchure rentrée, bois sombre et voilé */
#define WARM  -0.12f /* timbre chaleureux et intime */
#define OPEN   0.18f /* embouchure ouverte */
#define BRIGHT 0.45f /* clarté de sommet */

#define MAX_NOTES 2048

typedef struct {
    FluteNote notes[MAX_NOTES];
    int n;
    double sec;
    double bpm;
    float dyn_scale;
    float color_bias;
    float air_bias;
} Perf;

static double gauss_c(void) { return (rnd() + rnd() + rnd()) * 0.57735027; }

/* Pose une note unique avec son intention musicale + micro-variations organiques uniques */
static void N(Perf *p, int midi, double beats, double stretch,
              float dyn, float shape, float color, float air,
              float tongue, float cents, float vib, int slur, int trill)
{
    if (p->n >= MAX_NOTES) return;
    double dur = beats * (60.0 / p->bpm) * stretch * (1.0 + 0.014 * gauss_c());
    FluteNote *fn = &p->notes[p->n++];
    memset(fn, 0, sizeof *fn);
    fn->start = p->sec;
    fn->dur = dur;
    fn->midi = (double)midi;
    fn->dyn = dyn * p->dyn_scale * (float)(1.0 + 0.018 * gauss_c());
    fn->slur = slur;
    fn->trill = trill;
    fn->vib = vib > 0.0f ? vib * (float)(0.92 + 0.16 * fabs(gauss_c())) : 0.0f;
    fn->qdur = 0.0f;
    fn->bar_beats = 3.0f;
    fn->shape = (float)fmin(fmax(shape + 0.09 * gauss_c(), -0.95), 0.95);
    fn->color = (float)fmin(fmax(color + p->color_bias + 0.08 * gauss_c(), -0.90), 0.90);
    fn->air = (float)fmin(fmax(air + p->air_bias + 0.06 * gauss_c(), -0.35), 0.55);
    fn->tongue = slur ? 0.0f : (float)fmin(fmax(tongue + 0.10 * gauss_c(), -0.95), 0.95);
    fn->cents = (float)(cents + 1.5 * gauss_c());
    fn->vib_rate = (float)fmin(fmax(5.00 + (midi > 77 ? 0.24 : -0.10) + 0.28 * gauss_c(), 4.3), 5.8);
    fn->vib_delay = (float)fmin(fmax(0.14 + (dur > 1.0 ? 0.07 : 0.0) + 0.04 * fabs(gauss_c()), 0.08), 0.34);
    p->sec += dur;
}

/* Note rapide de trait ou de bariolage */
static void W(Perf *p, int midi, double beats, double stretch,
              float dyn, float color, float tongue, int slur)
{
    N(p, midi, beats, stretch, dyn, slur ? -0.22f : 0.05f, color,
      slur ? 0.08f : 0.02f, tongue, 0.0f, 0.0f, slur, 0);
}

/* Petite note d'agrément (appoggiature / coulé) */
static void grace(Perf *p, int midi, double beats, float dyn, float color, float cents)
{
    N(p, midi, beats, 0.95, dyn, -0.35f, color, 0.14f, RU, cents, 0.0f, 0, 0);
}

/* Respiration explicite du soliste aux césures musicales */
static void breath(Perf *p, double sec)
{
    if (p->n > 0) {
        p->notes[p->n - 1].shape = fminf(p->notes[p->n - 1].shape, -0.55f);
        p->notes[p->n - 1].air += 0.08f;
    }
    p->sec += sec * (1.0 + 0.05 * gauss_c());
}

/* Séparations de coup de langue baroques inégales */
static void finish_articulation(Perf *p)
{
    for (int i = 0; i < p->n; i++) {
        FluteNote *a = &p->notes[i];
        double end = a->start + a->dur;
        if (i + 1 < p->n && p->notes[i + 1].slur && p->notes[i + 1].start - end < 0.02) {
            a->dur = p->notes[i + 1].start - a->start;
        } else if (i + 1 < p->n && p->notes[i + 1].start - end < 0.08) {
            double tg = (double)p->notes[i + 1].tongue;
            double gap = fmin(0.029 * fmin(fmax(1.0 + 0.38 * tg, 0.50), 1.40), 0.22 * a->dur);
            a->dur -= gap;
        }
    }
}

/* ==================== THÈME (mesures 1–8) — Lamento en Mi mineur ==================== */
static void theme(Perf *p, int coda)
{
    p->bpm = coda ? 52.0 : 58.0;
    p->dyn_scale = coda ? 0.90f : 1.00f;
    p->color_bias = coda ? -0.20f : 0.00f;
    p->air_bias = coda ? 0.16f : 0.00f;

    /* 1: Em — entrée grave et boisée, appui de chaconne sur le 2e temps */
    N(p, E4, Q4,  1.10, 0.57f, PUSH, DARK, 0.22f, DU,  0.0f, 0.0f,  0, 0);
    if (!coda) {
        N(p, G4, Q4D, 1.12, 0.64f, BELL, WARM, 0.12f, DU,  0.0f, 0.72f, 0, 0);
    } else {
        grace(p, A4, Q16, 0.62f, WARM, -2.0f);
        N(p, G4, Q4D - Q16, 1.16, 0.60f, SIGH, DARK, 0.18f, RU, 0.0f, 0.80f, 1, 0);
    }
    N(p, B4, Q8,  1.06, 0.62f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f,  0, 0);

    /* 2: Em/D — soupir noble depuis Ré5 */
    N(p, D5, Q4,  1.12, 0.68f, SIGH, OPEN, 0.04f, TU,  0.0f, 0.65f, 0, 0);
    N(p, B4, Q4D, 1.10, 0.63f, BELL, WARM, 0.08f, DU,  0.0f, 0.60f, 0, 0);
    N(p, G4, Q8,  1.06, 0.56f, SIGH, WARM, 0.14f, RU,  0.0f, 0.0f,  0, 0);

    /* 3: Am/C — Do5 voilé (doigté fourchu) vers La4 */
    N(p, C5, Q4,  1.14, 0.66f, SIGH, DARK, 0.14f, TU, -3.0f, 0.75f, 0, 0);
    N(p, A4, Q4D, 1.10, 0.60f, SIGH, WARM, 0.12f, DU,  0.0f, 0.55f, 0, 0);
    N(p, G4, Q8,  1.06, 0.55f, SIGH, WARM, 0.14f, RU,  0.0f, 0.0f,  1, 0);

    /* 4: B7 — demi-cadence douloureuse sur Fa#4 trillé → Ré#4 */
    N(p, Fs4,Q4D, 1.16, 0.61f, BELL, WARM, 0.10f, DU, +3.5f, 0.0f,  0, 1); /* trille Sol4-Fa#4 */
    N(p, E4, Q8,  1.10, 0.54f, SIGH, DARK, 0.18f, RU,  0.0f, 0.0f,  1, 0);
    N(p, Ds4,Q4,  1.22, 0.52f, SIGH, DARK, 0.24f, DU, +4.0f, 0.45f, 0, 0);
    breath(p, coda ? 0.44 : 0.36);

    /* 5: Em — élan vers l'aigu (Mi5) */
    N(p, E4, Q8,  1.08, 0.56f, PUSH, DARK, 0.20f, TU,  0.0f, 0.0f,  0, 0);
    N(p, G4, Q8,  1.02, 0.60f, PUSH, WARM, 0.12f, RU,  0.0f, 0.0f,  0, 0);
    N(p, B4, Q4D, 1.12, 0.66f, PUSH, OPEN, 0.04f, TU,  0.0f, 0.65f, 0, 0);
    N(p, E5, Q8,  1.10, 0.72f, BELL, BRIGHT,0.00f, DU, 0.0f, 0.0f,  0, 0);

    /* 6: Am7 — chute plaintive Do5 → La4 → Fa#4 */
    N(p, C5, Q4,  1.14, 0.69f, SIGH, DARK, 0.10f, TU, -3.0f, 0.80f, 0, 0);
    N(p, A4, Q4D, 1.12, 0.62f, SIGH, WARM, 0.10f, DU,  0.0f, 0.60f, 0, 0);
    N(p, Fs4,Q8,  1.08, 0.57f, PUSH, WARM, 0.12f, RU, +3.5f, 0.0f,  0, 0);

    /* 7: Em/B → B7 — cadence noble (grand ritardando si coda) */
    {
        double r = coda ? 1.18 : 1.00;
        N(p, G4, Q8,  1.08 * r, 0.60f, PUSH, WARM, 0.10f, TU,  0.0f, 0.0f, 0, 0);
        N(p, E4, Q8,  1.06 * r, 0.55f, SIGH, DARK, 0.18f, RU,  0.0f, 0.0f, 0, 0);
        N(p, Fs4,Q4,  1.18 * r, 0.61f, BELL, WARM, 0.12f, DU,  0.0f, 0.0f, 0, 1); /* trille Sol4-Fa#4 */
        N(p, Ds4,Q4,  1.28 * r, 0.53f, SIGH, DARK, 0.24f, DU, +4.5f, 0.0f, 0, 0);
    }

    /* 8: Em — repos sur Mi4 boisé et profond */
    N(p, E4, Q2D, coda ? 1.24 : 1.04, coda ? 0.56f : 0.59f,
      SIGH, DARK, coda ? 0.28f : 0.22f, DU, 0.0f, coda ? 0.78f : 0.65f, 0, 0);
    if (!coda) breath(p, 0.40);
}

/* ==================== VAR. I (mesures 9–16) — Cantabile orné à l'octave ==================== */
static void var1_cantabile(Perf *p)
{
    p->bpm = 61.0;
    p->dyn_scale = 1.00f;
    p->color_bias = 0.05f;
    p->air_bias = 0.00f;

    /* 9: Em — même thème transporté dans la voix chantante (E5–B5) */
    N(p, E5, Q8,  1.08, 0.62f, PUSH, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Fs5,Q8,  1.02, 0.65f, PUSH, OPEN, 0.04f, RU, +3.0f, 0.0f,  1, 0);
    N(p, G5, Q4,  1.14, 0.71f, BELL, OPEN, 0.00f, TU,  0.0f, 0.78f, 0, 0);
    N(p, A5, Q8,  1.04, 0.68f, PUSH, BRIGHT,0.00f,DU,  0.0f, 0.0f,  0, 0);
    N(p, B5, Q8,  1.06, 0.73f, PUSH, BRIGHT,-0.04f,RU, 0.0f, 0.0f,  1, 0);

    /* 10: Em/D — descente gracieuse avec appoggiature */
    grace(p, E6, Q32, 0.70f, BRIGHT, 0.0f);
    N(p, D6, Q4 - Q32, 1.14, 0.75f, SIGH, BRIGHT,-0.04f, TU, 0.0f, 0.75f, 1, 0);
    N(p, B5, Q8,  1.04, 0.68f, SIGH, OPEN, 0.02f, DU,  0.0f, 0.0f,  0, 0);
    N(p, A5, Q8,  1.00, 0.65f, SIGH, OPEN, 0.04f, RU,  0.0f, 0.0f,  1, 0);
    N(p, G5, Q4,  1.08, 0.63f, SIGH, WARM, 0.08f, DU,  0.0f, 0.50f, 0, 0);

    /* 11: Am/C — Do6 voilé qui retombe en cascade douce */
    N(p, C6, Q4,  1.14, 0.74f, SIGH, OPEN, 0.04f, TU, -3.5f, 0.80f, 0, 0);
    W(p, B5, Q16, 1.00, 0.67f, OPEN, DU, 0);
    W(p, A5, Q16, 0.98, 0.64f, WARM, RU, 1);
    W(p, G5, Q16, 0.99, 0.62f, WARM, RU, 1);
    W(p, Fs5,Q16, 1.00, 0.61f, WARM, RU, 1);
    N(p, A5, Q8,  1.06, 0.66f, SIGH, OPEN, 0.02f, DU,  0.0f, 0.0f,  0, 0);
    N(p, G5, Q8,  1.06, 0.61f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f,  1, 0);

    /* 12: B7 — trille cristallin sur Fa#5 → Ré#5 + respiration */
    N(p, Fs5,Q4D, 1.14, 0.66f, BELL, OPEN, 0.04f, TU,  0.0f, 0.0f,  0, 1);
    N(p, E5, Q8,  1.06, 0.59f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f,  1, 0);
    N(p, Ds5,Q4,  1.16, 0.57f, SIGH, DARK, 0.16f, DU, +4.5f, 0.55f, 0, 0);
    breath(p, 0.34);

    /* 13–16: réponse en écho plus intime (embouchure rentrée) */
    p->dyn_scale = 0.86f;
    p->color_bias = -0.22f;
    p->air_bias = 0.15f;

    /* 13: Em */
    N(p, E5, Q8,  1.08, 0.58f, PUSH, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, G5, Q8,  1.02, 0.62f, PUSH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);
    N(p, B5, Q4,  1.12, 0.67f, BELL, OPEN, 0.04f, TU,  0.0f, 0.70f,0, 0);
    N(p, A5, Q8,  1.04, 0.63f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f, 0, 0);
    N(p, G5, Q8,  1.02, 0.60f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f, 1, 0);

    /* 14: Am7 */
    N(p, A5, Q4,  1.12, 0.68f, SIGH, OPEN, 0.04f, TU,  0.0f, 0.72f,0, 0);
    N(p, G5, Q8,  1.02, 0.62f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Fs5,Q8,  1.00, 0.60f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);
    N(p, E5, Q8,  1.04, 0.59f, SIGH, DARK, 0.12f, DU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8,  1.06, 0.57f, SIGH, DARK, 0.16f, RU, -2.5f, 0.0f, 0, 0);

    /* 15: F#ø7 → B7 */
    N(p, A4, Q8,  1.06, 0.57f, PUSH, DARK, 0.16f, TU,  0.0f, 0.0f, 0, 0);
    N(p, C5, Q8,  1.02, 0.60f, PUSH, DARK, 0.14f, RU,  0.0f, 0.0f, 1, 0);
    N(p, B4, Q8,  1.06, 0.61f, PUSH, WARM, 0.10f, DU,  0.0f, 0.0f, 0, 0);
    N(p, A4, Q8,  1.02, 0.58f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f, 1, 0);
    N(p, Fs5,Q8,  1.10, 0.64f, BELL, WARM, 0.08f, DU,  0.0f, 0.0f, 0, 1);
    N(p, Ds5,Q8,  1.14, 0.59f, PUSH, DARK, 0.14f, RU, +4.5f, 0.0f, 0, 0);

    /* 16: Em */
    N(p, E5, Q2,  1.08, 0.62f, SIGH, WARM, 0.14f, DU,  0.0f, 0.72f, 0, 0);
    N(p, B4, Q4,  1.10, 0.55f, SIGH, DARK, 0.20f, RU,  0.0f, 0.0f,  0, 0);
    breath(p, 0.34);
}

/* ==================== VAR. II (mesures 17–24) — Soupirs liés (Seufzer) ==================== */
static void var2_soupirs(Perf *p)
{
    p->bpm = 63.0;
    p->dyn_scale = 0.98f;
    p->color_bias = -0.06f;
    p->air_bias = 0.06f;

    /* 17: Em — paires liées descendantes en soupirs */
    N(p, G5, Q8, 1.08, 0.67f, SIGH, OPEN, 0.04f, TU, -2.5f, 0.0f, 0, 0);
    N(p, Fs5,Q8, 0.98, 0.57f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f, 1, 0);
    N(p, E5, Q8, 1.08, 0.65f, SIGH, OPEN, 0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 0.99, 0.56f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f, 1, 0);
    N(p, G4, Q8, 1.06, 0.59f, SIGH, DARK, 0.16f, DU,  0.0f, 0.0f, 0, 0);
    N(p, E4, Q8, 1.04, 0.53f, SIGH, DARK, 0.22f, RU,  0.0f, 0.0f, 1, 0);

    /* 18: Em/D */
    N(p, D4, Q8, 1.12, 0.58f, PUSH, DARK, 0.24f, TU,  0.0f, 0.0f, 0, 0);
    N(p, G4, Q8, 1.00, 0.61f, PUSH, WARM, 0.14f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.06, 0.65f, PUSH, OPEN, 0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 1.02, 0.69f, PUSH, OPEN, 0.02f, RU,  0.0f, 0.0f, 1, 0);
    N(p, G5, Q8, 1.10, 0.72f, SIGH, BRIGHT,0.00f,TU,  0.0f, 0.0f, 0, 0);
    N(p, Fs5,Q8, 1.02, 0.63f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);

    /* 19: Cmaj7 — soupirs expressifs sur Do5 / Mi5 / Sol5 */
    N(p, E5, Q8, 1.08, 0.68f, SIGH, OPEN, 0.04f, TU,  0.0f, 0.0f, 0, 0);
    N(p, D5, Q8, 0.99, 0.60f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);
    N(p, C5, Q8, 1.10, 0.66f, SIGH, DARK, 0.14f, TU, -3.5f, 0.0f, 0, 0);
    N(p, B4, Q8, 0.99, 0.57f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f, 1, 0);
    N(p, A4, Q8, 1.06, 0.61f, SIGH, WARM, 0.12f, DU,  0.0f, 0.0f, 0, 0);
    N(p, G4, Q8, 1.04, 0.55f, SIGH, DARK, 0.16f, RU,  0.0f, 0.0f, 1, 0);

    /* 20: B7 — montée brûlante vers Ré#5 */
    N(p, Fs4,Q8, 1.08, 0.60f, PUSH, WARM, 0.12f, TU, +3.5f, 0.0f, 0, 0);
    N(p, A4, Q8, 1.01, 0.63f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.06, 0.66f, PUSH, OPEN, 0.04f, DU,  0.0f, 0.0f, 0, 0);
    N(p, Ds5,Q8, 1.12, 0.70f, PUSH, DARK, 0.12f, TU, +5.0f, 0.0f, 0, 0);
    N(p, Fs5,Q4, 1.12, 0.66f, SIGH, OPEN, 0.06f, DU,  0.0f, 0.65f,0, 0);
    breath(p, 0.30);

    /* 21: Em — élargissement lyrique */
    N(p, G5, Q8, 1.08, 0.71f, SIGH, BRIGHT,0.00f,TU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.00, 0.64f, SIGH, OPEN, 0.04f, RU,  0.0f, 0.0f, 1, 0);
    N(p, B5, Q8, 1.10, 0.75f, SIGH, BRIGHT,-0.04f,TU, 0.0f, 0.0f, 0, 0);
    N(p, G5, Q8, 1.00, 0.66f, SIGH, OPEN, 0.02f, RU,  0.0f, 0.0f, 1, 0);
    N(p, E5, Q8, 1.06, 0.64f, SIGH, WARM, 0.06f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.02, 0.58f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f, 1, 0);

    /* 22: Am7 */
    N(p, C5, Q8, 1.10, 0.66f, PUSH, DARK, 0.12f, TU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.00, 0.69f, PUSH, OPEN, 0.04f, RU,  0.0f, 0.0f, 0, 0);
    N(p, A5, Q8, 1.10, 0.74f, SIGH, BRIGHT,-0.02f,TU, 0.0f, 0.0f, 0, 0);
    N(p, G5, Q8, 1.00, 0.67f, SIGH, OPEN, 0.04f, RU,  0.0f, 0.0f, 1, 0);
    N(p, Fs5,Q8, 1.06, 0.66f, SIGH, OPEN, 0.04f, DU,  0.0f, 0.0f, 0, 0);
    N(p, E5, Q8, 1.02, 0.61f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);

    /* 23: Nap. (F5!) → B7 — éclair napolitain tragique ! */
    N(p, F5, Q8, 1.16, 0.76f, SIGH, DARK, 0.14f, TU, -4.5f, 0.0f, 0, 0); /* Fa bécarre déchirant ! */
    N(p, E5, Q8, 1.02, 0.65f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f, 1, 0);
    N(p, Ds5,Q4, 1.14, 0.67f, BELL, DARK, 0.12f, TU, +5.0f, 0.0f, 0, 1); /* trille Mi5-Ré#5 */
    N(p, Fs5,Q8, 1.04, 0.66f, PUSH, OPEN, 0.04f, DU,  0.0f, 0.0f, 0, 0);
    N(p, B4, Q8, 1.08, 0.59f, PUSH, WARM, 0.10f, RU,  0.0f, 0.0f, 0, 0);

    /* 24: Em — résolution nette qui lance l'élan des doubles-croches */
    N(p, E5, Q4, 1.06, 0.67f, BELL, OPEN, 0.04f, TU,  0.0f, 0.60f, 0, 0);
    N(p, B4, Q8, 1.02, 0.60f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 0);
    N(p, G4, Q8, 1.02, 0.57f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f,  0, 0);
    N(p, E4, Q4, 1.06, 0.58f, SIGH, DARK, 0.18f, DU,  0.0f, 0.0f,  0, 0);
    breath(p, 0.28);
}

/* ==================== VAR. III (mesures 25–32) — Vagues en doubles-croches ==================== */
static void var3_vagues(Perf *p)
{
    p->bpm = 67.0;
    p->dyn_scale = 1.02f;
    p->color_bias = 0.06f;
    p->air_bias = 0.00f;

    /* 25: Em — vague ascendante depuis Mi4 jusqu'à Si5 */
    static const int b25[12] = { E4, Fs4, G4, A4, B4, E5, G5, Fs5, E5, B5, A5, G5 };
    /* 26: Em/D */
    static const int b26[12] = { D5, E5, Fs5, G5, A5, B5, D6, B5, A5, G5, Fs5, G5 };
    /* 27: Am/C */
    static const int b27[12] = { C5, D5, E5, G5, A5, C6, B5, A5, G5, Fs5, E5, G5 };
    /* 28: B7 */
    static const int b28[12] = { B4, Ds5, Fs5, A5, B5, A5, G5, Fs5, E5, Ds5, Fs5, B4 };
    /* 29: Em */
    static const int b29[12] = { E4, G4, B4, E5, G5, B5, E6, B5, G5, E5, G5, B5 };
    /* 30: Am7 */
    static const int b30[12] = { A4, C5, E5, A5, C6, B5, A5, G5, Fs5, E5, D5, C5 };
    /* 31: F#ø7 → B7 */
    static const int b31[12] = { Fs4, A4, C5, E5, Ds5, Fs5, A5, C6, B5, A5, G5, Fs5 };

    const int *bars[7] = { b25, b26, b27, b28, b29, b30, b31 };
    for (int b = 0; b < 7; b++) {
        if (b == 4) breath(p, 0.24); /* catch-breath vif à mi-parcours */
        for (int k = 0; k < 12; k++) {
            int m = bars[b][k];
            int beat_start = (k % 4 == 0);
            int downbeat = (k == 0);
            /* liaison élégante sur les 2e–3e doubles de chaque temps, attaque perlée sur les appuis */
            int slur = (k % 4 == 2);
            double st = downbeat ? 1.12 : (beat_start ? 1.04 : ((k & 1) ? 0.96 : 1.00));
            float dyn = (downbeat ? 0.72f : (beat_start ? 0.67f : ((k & 1) ? 0.59f : 0.63f)))
                      + (m >= A5 ? 0.06f : 0.0f);
            float col = m >= A5 ? BRIGHT : (m >= C5 ? OPEN : WARM);
            float tg = downbeat ? TU : (beat_start ? DU : RU);
            float ct = (m == Ds5 || m == Fs5) && k + 1 < 12 && bars[b][k + 1] == m + 1 ? 4.5f : 0.0f;
            N(p, m, Q16, st, dyn, slur ? -0.25f : 0.12f, col, slur ? 0.07f : 0.00f, tg, ct, 0.0f, slur, 0);
        }
    }
    /* 32: Em — arrivée ferme sur Mi5 puis descente qui prépare le bariolage */
    N(p, E5, Q4,  1.08, 0.72f, BELL, BRIGHT,-0.04f, TU, 0.0f, 0.55f, 0, 0);
    W(p, G5, Q16, 1.00, 0.68f, OPEN, DU, 0);
    W(p, Fs5,Q16, 0.97, 0.63f, OPEN, RU, 1);
    W(p, E5, Q16, 0.98, 0.62f, WARM, RU, 1);
    W(p, D5, Q16, 0.98, 0.60f, WARM, RU, 1);
    W(p, C5, Q16, 1.00, 0.60f, DARK, DU, 0);
    W(p, B4, Q16, 0.98, 0.58f, WARM, RU, 1);
    W(p, A4, Q16, 0.99, 0.57f, WARM, RU, 1);
    W(p, G4, Q16, 1.04, 0.56f, DARK, RU, 1);
    breath(p, 0.25);
}

/* ==================== VAR. IV (mesures 33–40) — Bariolage (2 voix sur 1 flûte) ==================== */
static void var4_bariolage(Perf *p)
{
    p->bpm = 69.0;
    p->dyn_scale = 1.04f;
    p->color_bias = 0.08f;
    p->air_bias = -0.02f;

    /* Polyphonie implicite : voix grave (temps 1/2/3 = basse de chaconne) vs voix aiguë aérienne */
    static const int bass[8][3] = {
        { E4, E4, G4 },  /* 33 Em */
        { D4, D4, Fs4 }, /* 34 Em/D */
        { C5, A4, G4 },  /* 35 Am/C */
        { B4, Fs4,Ds4 }, /* 36 B7 */
        { E4, G4, B4 },  /* 37 Em */
        { A4, C5, A4 },  /* 38 Am7 */
        { Fs4,A4, B4 },  /* 39 F#ø7 → B7 */
        { E4, G4, E4 }   /* 40 Em */
    };
    static const int top[8][9] = {
        { B5, G5, B5,   A5, G5, B5,   B5, A5, G5 }, /* 33 */
        { B5, G5, B5,   A5, Fs5,A5,   A5, G5, Fs5 },/* 34 */
        { G5, E5, G5,   A5, E5, A5,   G5, E5, G5 }, /* 35 */
        { Fs5,Ds5,Fs5,  A5, Fs5,A5,   B5, A5, Fs5 },/* 36 */
        { B5, G5, E5,   B5, G5, E5,   E6, B5, G5 }, /* 37 */
        { C6, A5, E5,   C6, A5, E5,   B5, A5, G5 }, /* 38 */
        { A5, E5, C5,   C6, A5, Fs5,  Ds6,B5, A5 }, /* 39 */
        { G5, E5, B4,   B5, G5, E5,   E5, G5, B5 }  /* 40 */
    };

    for (int b = 0; b < 8; b++) {
        if (b == 4) breath(p, 0.23);
        for (int beat = 0; beat < 3; beat++) {
            /* Voix de basse : "tu" ferme, bois profond, légère tenue agogique */
            int lo = bass[b][beat];
            double st_lo = (beat == 0) ? 1.18 : 1.08;
            N(p, lo, Q16, st_lo, 0.72f, PUSH, WARM, 0.10f, TU, 0.0f, 0.0f, 0, 0);
            /* Voix supérieure : 3 doubles-croches aériennes et légères ("du-ru-ru") */
            for (int j = 0; j < 3; j++) {
                int hi = top[b][beat * 3 + j];
                float dyn = (j == 0 ? 0.68f : 0.60f) + (hi >= C6 ? 0.06f : 0.0f);
                float col = hi >= B5 ? BRIGHT : OPEN;
                int slur = (j == 2);
                W(p, hi, Q16, j == 0 ? 1.00 : 0.95, dyn, col, j == 0 ? DU : RU, slur);
            }
        }
    }
    breath(p, 0.26);
}

/* ==================== VAR. V (mesures 41–48) — Orage & Arpèges brisés ==================== */
static void var5_orage(Perf *p)
{
    p->bpm = 72.0;
    p->dyn_scale = 1.08f;
    p->color_bias = 0.16f;
    p->air_bias = -0.05f;

    /* 41: Em — grand arpège fulgurant de Mi4 à Mi6 */
    static const int a41[12] = { E4, G4, B4, E5, G5, B5, E6, D6, C6, B5, A5, G5 };
    /* 42: Em/D */
    static const int a42[12] = { D4, Fs4, A4, D5, Fs5, A5, D6, C6, B5, A5, G5, Fs5 };
    /* 43: Cmaj7 — éclat dramatique sur Do6 */
    static const int a43[12] = { C5, E5, G5, B5, C6, E6, D6, C6, B5, A5, G5, E5 };
    /* 44: B7 — flamme de dominante (Ré#6!) */
    static const int a44[12] = { Ds5, Fs5, A5, B5, Ds6, B5, A5, G5, Fs5, E5, Ds5, Fs5 };
    /* 45: Em */
    static const int a45[12] = { E5, G5, B5, E6, B5, G5, E5, B4, G4, B4, E5, G5 };
    /* 46: F (napolitaine tragique en furie !) → Am */
    static const int a46[12] = { F5, A5, C6, F5, D5, A4, C5, E5, A5, C6, B5, A5 };

    const int *arp[6] = { a41, a42, a43, a44, a45, a46 };
    for (int b = 0; b < 6; b++) {
        if (b == 4) breath(p, 0.22);
        for (int k = 0; k < 12; k++) {
            int m = arp[b][k];
            int beat_start = (k % 4 == 0);
            int downbeat = (k == 0);
            double st = downbeat ? 1.14 : (beat_start ? 1.03 : 0.96);
            float dyn = (downbeat ? 0.78f : (beat_start ? 0.72f : 0.65f))
                      + (m >= C6 ? 0.06f : 0.0f);
            float col = m >= B5 ? BRIGHT : (m >= E5 ? OPEN : WARM);
            int slur = (k % 4 == 3 && abs(m - arp[b][k - 1]) <= 3);
            N(p, m, Q16, st, dyn, downbeat ? PUSH : 0.0f, col, 0.0f,
              downbeat ? TU : (beat_start ? DU : RU),
              (m == Ds6 || m == Ds5) ? 5.0f : 0.0f, 0.0f, slur, 0);
        }
    }

    /* 47: F#ø7 → B7 — freinage dramatique et grand trille cadentiel */
    W(p, G5, Q16, 1.06, 0.74f, BRIGHT, TU, 0);
    W(p, Fs5,Q16, 1.04, 0.70f, OPEN,   RU, 1);
    W(p, E5, Q16, 1.06, 0.68f, OPEN,   RU, 1);
    W(p, Ds5,Q16, 1.10, 0.70f, OPEN,   DU, 0);
    N(p, E5, Q8,  1.12, 0.73f, PUSH, BRIGHT, 0.00f, TU,  0.0f, 0.0f, 0, 0);
    N(p, Fs5,Q8,  1.16, 0.76f, PUSH, BRIGHT,-0.04f, TU, +3.0f, 0.0f, 0, 0);
    N(p, Ds5,Q4,  1.26, 0.72f, BELL, OPEN,   0.04f, TU, +5.0f, 0.0f, 0, 1); /* trille Mi5-Ré#5 */

    /* 48: Em — arrivée victorieuse qui s'apaise d'un coup avant la lumière de Mi majeur */
    N(p, E5, Q2D, 1.16, 0.72f, SIGH, WARM, 0.14f, TU, 0.0f, 0.80f, 0, 0);
    breath(p, 0.64); /* long silence suspendu : les nuages s'ouvrent sur Mi majeur */
}

/* ==================== VAR. VI (mesures 49–56) — Maggiore : Lumière en Mi Majeur ==================== */
static void var6_maggiore(Perf *p)
{
    p->bpm = 53.0;
    p->dyn_scale = 0.92f;
    p->color_bias = -0.10f;
    p->air_bias = 0.14f;

    /* 49: E — rayon de soleil sur Sol#5 doux et chantant */
    N(p, E5, Q4,  1.14, 0.56f, PUSH, WARM, 0.14f, DU,  0.0f, 0.0f,  0, 0);
    grace(p, A5, Q32, 0.60f, WARM, 0.0f);
    N(p, Gs5,Q4D - Q32, 1.16, 0.63f, BELL, OPEN, 0.08f, RU, 0.0f, 0.85f, 1, 0);
    N(p, B5, Q8,  1.08, 0.64f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f,  0, 0);

    /* 50: B/D# → C#m — soupir tendre en Mi majeur */
    N(p, Ds5,Q4,  1.12, 0.60f, PUSH, WARM, 0.10f, DU, +3.5f, 0.60f, 0, 0);
    N(p, Fs5,Q4D, 1.12, 0.64f, BELL, OPEN, 0.06f, DU,  0.0f, 0.75f, 0, 0);
    N(p, E5, Q8,  1.06, 0.58f, SIGH, WARM, 0.10f, RU,  0.0f, 0.0f,  1, 0);

    /* 51: C#m7 — tendresse pastorale */
    N(p, Cs5,Q4,  1.14, 0.61f, BELL, DARK, 0.16f, DU,  0.0f, 0.72f, 0, 0);
    N(p, E5, Q8,  1.04, 0.63f, PUSH, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Gs5,Q8,  1.06, 0.66f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f,  1, 0);
    N(p, Fs5,Q8,  1.08, 0.63f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 0);
    N(p, E5, Q8,  1.06, 0.58f, SIGH, WARM, 0.12f, RU,  0.0f, 0.0f,  1, 0);

    /* 52: B7 — demi-cadence lumineuse */
    N(p, Ds5,Q4D, 1.16, 0.62f, BELL, WARM, 0.10f, DU, +3.5f, 0.0f,  0, 1); /* trille Mi5-Ré#5 */
    N(p, Cs5,Q8,  1.10, 0.56f, SIGH, DARK, 0.16f, RU,  0.0f, 0.0f,  1, 0);
    N(p, B4, Q4,  1.18, 0.55f, SIGH, WARM, 0.16f, DU,  0.0f, 0.55f, 0, 0);
    breath(p, 0.38);

    /* 53: E → A — envolée heureuse vers Do#6 */
    N(p, B4, Q8,  1.08, 0.57f, PUSH, WARM, 0.10f, DU,  0.0f, 0.0f,  0, 0);
    N(p, E5, Q8,  1.02, 0.62f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f,  0, 0);
    N(p, Gs5,Q4,  1.12, 0.68f, PUSH, OPEN, 0.04f, TU,  0.0f, 0.70f, 0, 0);
    N(p, B5, Q8,  1.04, 0.71f, PUSH, BRIGHT,0.00f,DU,  0.0f, 0.0f,  0, 0);
    N(p, Cs6,Q8,  1.10, 0.74f, BELL, BRIGHT,0.00f,RU,  0.0f, 0.0f,  1, 0);

    /* 54: A → F#m */
    N(p, A5, Q4,  1.14, 0.70f, SIGH, OPEN, 0.04f, TU,  0.0f, 0.80f, 0, 0);
    N(p, Gs5,Q8,  1.04, 0.65f, SIGH, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Fs5,Q8,  1.02, 0.62f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f,  1, 0);
    N(p, E5, Q8,  1.06, 0.61f, SIGH, WARM, 0.10f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Cs5,Q8,  1.08, 0.57f, SIGH, DARK, 0.16f, RU,  0.0f, 0.0f,  0, 0);

    /* 55: B7 */
    N(p, Ds5,Q8,  1.08, 0.59f, PUSH, WARM, 0.10f, DU, +3.5f, 0.0f,  0, 0);
    N(p, Fs5,Q8,  1.04, 0.63f, PUSH, OPEN, 0.06f, RU,  0.0f, 0.0f,  1, 0);
    N(p, A5, Q8,  1.08, 0.66f, SIGH, OPEN, 0.04f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Gs5,Q8,  1.04, 0.62f, SIGH, WARM, 0.08f, RU,  0.0f, 0.0f,  1, 0);
    N(p, Fs5,Q4,  1.18, 0.62f, BELL, WARM, 0.08f, DU,  0.0f, 0.0f,  0, 2); /* trille Sol#5-Fa#5 */

    /* 56: E — sérénité suspendue */
    N(p, E5, Q2D, 1.08, 0.60f, SIGH, WARM, 0.14f, DU,  0.0f, 0.78f, 0, 0);
    breath(p, 0.34);
}

/* ==================== VAR. VII (mesures 57–64) — Guirlandes en Mi majeur → crépuscule ==================== */
static void var7_guirlandes(Perf *p)
{
    p->bpm = 59.0;
    p->dyn_scale = 0.90f;
    p->color_bias = -0.05f;
    p->air_bias = 0.08f;

    /* 57–60: guirlandes scintillantes et légères en Mi majeur */
    static const int g57[12] = { E5, Gs5, B5, Gs5, A5, Fs5, Gs5, E5, Fs5, Ds5, E5, B4 };
    static const int g58[12] = { Ds5, Fs5, B5, A5, Gs5, Fs5, Gs5, E5, Fs5, Ds5, Fs5, B4 };
    static const int g59[12] = { Cs5, E5, Gs5, Cs6, B5, A5, Gs5, Fs5, E5, Ds5, Cs5, E5 };
    static const int g60[12] = { Ds5, Fs5, A5, B5, A5, Gs5, Fs5, E5, Ds5, Cs5, B4, Ds5 };

    const int *gl[4] = { g57, g58, g59, g60 };
    for (int b = 0; b < 4; b++) {
        for (int k = 0; k < 12; k++) {
            int m = gl[b][k];
            int beat_start = (k % 4 == 0);
            int slur = (k % 4 == 1 || k % 4 == 3);
            double st = (k == 0) ? 1.08 : (beat_start ? 1.02 : 0.98);
            float dyn = beat_start ? 0.64f : 0.57f;
            W(p, m, Q16, st, dyn, m >= Gs5 ? OPEN : WARM, beat_start ? DU : RU, slur);
        }
    }
    breath(p, 0.28);

    /* 61–64: l'ombre revient (Sol# → Sol bécarre, Do# → Do bécarre !) */
    p->color_bias = -0.24f;
    p->air_bias = 0.18f;

    /* 61: E → Em (le Sol# cède au Sol bécarre !) */
    N(p, E5, Q4,  1.10, 0.62f, BELL, WARM, 0.10f, DU,  0.0f, 0.65f, 0, 0);
    N(p, Gs5,Q4,  1.14, 0.64f, SIGH, OPEN, 0.08f, DU,  0.0f, 0.70f, 0, 0);
    N(p, G5, Q4,  1.20, 0.59f, SIGH, DARK, 0.16f, RU, -3.5f, 0.60f, 1, 0); /* bascule mineure ! */

    /* 62: Em/D → Am/C */
    N(p, Fs5,Q4,  1.12, 0.60f, SIGH, WARM, 0.12f, DU,  0.0f, 0.55f, 0, 0);
    N(p, E5, Q4,  1.12, 0.58f, SIGH, DARK, 0.14f, DU,  0.0f, 0.50f, 0, 0);
    N(p, C5, Q4,  1.16, 0.57f, SIGH, DARK, 0.18f, RU, -3.0f, 0.55f, 0, 0);

    /* 63: F#ø7 → B7 (ralentissement lourd) */
    N(p, A4, Q8,  1.12, 0.56f, PUSH, DARK, 0.18f, DU,  0.0f, 0.0f,  0, 0);
    N(p, C5, Q8,  1.08, 0.59f, PUSH, DARK, 0.16f, RU,  0.0f, 0.0f,  1, 0);
    N(p, B4, Q4,  1.16, 0.60f, SIGH, WARM, 0.14f, DU,  0.0f, 0.60f, 0, 0);
    N(p, A4, Q4,  1.20, 0.57f, SIGH, DARK, 0.18f, RU,  0.0f, 0.0f,  1, 0);

    /* 64: B7 suspendu — grande inspiration avant le retour tragique */
    N(p, Fs4,Q4,  1.22, 0.56f, SIGH, DARK, 0.20f, DU,  0.0f, 0.0f,  0, 0);
    N(p, Ds4,Q2,  1.28, 0.53f, SIGH, DARK, 0.26f, DU, +4.0f, 0.55f, 0, 0);
    breath(p, 0.48);
}

/* ==================== VAR. VIII (mesures 65–72) — Retour tragique & Lamento chromatique ==================== */
static void var8_retour_tragique(Perf *p)
{
    p->bpm = 68.0;
    p->dyn_scale = 1.08f;
    p->color_bias = 0.14f;
    p->air_bias = -0.04f;

    /* 65–68: pédale obsédante de dominante Si4/Si5 montant au sommet Mi6 ! */
    static const int p65[12] = { B4, E5, B4, G5, B4, A5, B4, B5, B4, G5, B4, E5 };
    static const int p66[12] = { B4, Fs5,B4, A5, B4, B5, B4, D6, B4, B5, B4, A5 };
    static const int p67[12] = { C5, G5, C5, A5, C5, C6, C5, E6, C5, C6, C5, A5 };
    static const int p68[12] = { B4, Fs5,B4, A5, B4, Ds6,B4, E6, Ds6,C6, B5, A5 };

    const int *ped[4] = { p65, p66, p67, p68 };
    for (int b = 0; b < 4; b++) {
        for (int k = 0; k < 12; k++) {
            int m = ped[b][k];
            int on_ped = (k % 2 == 0) && !(b == 3 && k >= 8);
            double st = (k == 0) ? 1.14 : ((k % 4 == 0) ? 1.04 : 0.96);
            if (b == 3 && k >= 7) st *= 1.08; /* sommet Mi6 tenu */
            float dyn = on_ped ? 0.66f : (0.74f + (m >= C6 ? 0.08f : 0.0f));
            float col = on_ped ? WARM : (m >= B5 ? BRIGHT : OPEN);
            float tg = (k % 4 == 0) ? TU : (on_ped ? DU : RU);
            N(p, m, Q16, st, dyn, (b == 3 && k == 7) ? BELL : 0.0f, col, 0.0f, tg,
              (m == Ds6) ? 5.5f : 0.0f, 0.0f, 0, 0);
        }
    }
    breath(p, 0.28);

    /* 69–72: descente chromatique tragique (Mi5 → Ré#5 → Ré5 → Do#5 → Do5 → Si4) qui s'effondre */
    p->bpm = 58.0;
    p->dyn_scale = 0.98f;
    p->color_bias = -0.08f;
    p->air_bias = 0.08f;

    /* 69: G5 → F#5 → E5 → D#5 */
    N(p, G5, Q4,  1.12, 0.74f, SIGH, BRIGHT, 0.00f, TU,  0.0f, 0.75f, 0, 0);
    N(p, Fs5,Q8,  1.06, 0.68f, SIGH, OPEN,   0.04f, DU,  0.0f, 0.0f,  0, 0);
    N(p, E5, Q8,  1.04, 0.65f, SIGH, OPEN,   0.06f, RU,  0.0f, 0.0f,  1, 0);
    N(p, Ds5,Q4,  1.16, 0.66f, SIGH, DARK,   0.12f, DU, +3.5f, 0.65f, 0, 0);

    /* 70: D5 → C#5 → C5 (chromatique poignant) */
    N(p, D5, Q4,  1.16, 0.63f, SIGH, WARM,   0.10f, DU, -2.0f, 0.60f, 0, 0);
    N(p, Cs5,Q4,  1.18, 0.60f, SIGH, DARK,   0.14f, DU, -2.5f, 0.55f, 1, 0);
    N(p, C5, Q4,  1.22, 0.58f, SIGH, DARK,   0.18f, DU, -3.5f, 0.65f, 1, 0);

    /* 71–72: soupir ultime sur Si4 suspendu avant le retour du Thème */
    N(p, B4, Q4D, 1.24, 0.58f, SIGH, WARM,   0.16f, DU,  0.0f, 0.70f, 0, 0);
    N(p, A4, Q8,  1.20, 0.53f, SIGH, DARK,   0.20f, RU,  0.0f, 0.0f,  1, 0);
    N(p, G4, Q4,  1.26, 0.52f, SIGH, DARK,   0.22f, DU,  0.0f, 0.0f,  0, 0);

    N(p, Fs4,Q4,  1.30, 0.54f, BELL, DARK,   0.20f, DU,  0.0f, 0.0f,  0, 1);
    N(p, B4, Q2,  1.26, 0.52f, SIGH, DARK,   0.26f, DU,  0.0f, 0.50f, 0, 0);
    breath(p, 0.58); /* grand silence recueilli avant le dernier retour du Thème */
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "chaconne.wav";
    rnd_seed(1731);

    static Perf perf;
    memset(&perf, 0, sizeof perf);
    perf.sec = 0.65;

    theme(&perf, 0);
    var1_cantabile(&perf);
    var2_soupirs(&perf);
    var3_vagues(&perf);
    var4_bariolage(&perf);
    var5_orage(&perf);
    var6_maggiore(&perf);
    var7_guirlandes(&perf);
    var8_retour_tragique(&perf);
    theme(&perf, 1); /* retour transfiguré & coda */
    finish_articulation(&perf);

    fprintf(stderr, "chaconne : %d notes sculptées, %.1f s\n", perf.n, perf.sec);

    size_t frames = (size_t)((perf.sec + 4.8) * SR);
    Buffer dry = buf_new(frames);
    flute_set_timbre(FLUTE_TRAVERSO);
    flute_render(&dry, perf.notes, perf.n);

    Buffer master = buf_new(frames);
    flute_room_ex(&dry, &master, 2.30f, 4500.0f, 0.36f, 0.022);
    fx_fade_out(&master, frames - (size_t)(1.8 * SR), frames);
    fx_normalize(&master, 0.89f);

    int rc = wav_write(out, &master);
    buf_free(&dry);
    buf_free(&master);
    return rc;
}
