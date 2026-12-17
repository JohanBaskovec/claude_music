/*
 * allemande.c — "Allemande en ré mineur" pour flûte seule, dans le style de Bach.
 *
 * Composition originale. Doubles-croches continues : une seule ligne qui fait entendre
 * plusieurs voix (polyphonie implicite) ; marches harmoniques par quintes descendantes ;
 * pédale de dominante en bariolage ; forme binaire avec reprises (la reprise de A en écho).
 *
 *   A : ré mineur → fa majeur (mesures 1–11)
 *   B : fa majeur → sol mineur → pédale de la → ré mineur (mesures 11–20)
 *
 * Harmonie, temps par temps, en commentaire au-dessus de chaque mesure.
 */
#include "synth.h"

#include <stdio.h>

#define BPM 66.0

/* ---- Partie A ---- */
static const char *A_body =
    /* 1  Dm | Dm | Gm→E° | A7 */
    "@0.6 ~v0.6 !d4:16 a4 d5 f5  (a5 f5) (d5 a4)  bb4 (g5 f5 e5)  c#5 e5 a5 g5 |"
    /* 2  Dm | Gm | C#°7 | Dm */
    " f5 d5 a4 f4  g4 bb4 d5 g5  (bb5 g5) (e5 c#5)  d5 a4 f4 a4 |"
    /* 3  marche : Dm7 | Gm7 | C7 | F */
    " @0.65 !d5 f5 a5 c6  (bb5 g5) (d5 f5)  (e5 c5) (g4 bb4)  a4 c5 f5 a5 |"
    /* 4  Bb | Eø7 | A7(b9) | Dm */
    " (bb5 f5) (d5 bb4)  e4 g4 bb4 d5  c#5 e5 g5 bb5  (a5 f5) (d5 a4) |"
    /* 5  vers fa majeur : Gm | Gm | C7 | C7 */
    " @0.6 !g4 bb4 d5 g5  (bb5 a5) (g5 f5)  (e5 c5) (g4 c5)  e5 g5 bb5 g5 |"
    /* 6  F | Bb | F/C | C7 (trille) */
    " (a5 f5) (c5 a4)  bb4 d5 f5 bb5  (a5 g5) (f5 e5)  g5:4~ |"
    /* 7  F | Gm | Am | Bb   (marche montante) */
    " f5:16 c5 a4 f4  !g4 bb4 d5 bb4  a4 c5 e5 c5  bb4 d5 f5 d5 |"
    /* 8  C | C7 | C7 | F */
    " @0.7 c5 e5 g5 c6  (bb5 a5) (g5 f5)  e5 g5 bb5 g5  (a5 f5) (c5 a4) |"
    /* 9  bariolage sur la pédale de do : C7 | F | C | F */
    " @0.6 !c5 bb5 c5 g5  c5 a5 c5 f5  c5 g5 c5 e5  c5 f5 a5 f5 |"
    /* 10 Bb | F/C | C7 | C7 */
    " @0.65 bb4 d5 f5 bb5  (a5 f5) (c5 f5)  e5 g5 c6 bb5  (a5 g5) (f5 e5) |"
    /* 11 F | F (cadence) ... */
    " f5 c5 a4 c5  f5:8 r:8";

/* 1re fois : A7 qui ramène en ré mineur ; 2e fois : D7 qui mène à sol mineur */
static const char *A_end1 = "@0.6 a4:16 c#5 e5 g5  (bb5 g5) (e5 c#5) |";
static const char *A_end2 = "@0.6 a4:16 c5 d5 f#5  (a5 f#5) (d5 c5) |";

/* ---- Partie B ---- */
static const char *B_body =
    /* 12 Gm | Gm | Cm | D7 */
    "@0.65 !bb4:16 d5 g5 d5  (bb5 a5) (g5 f#5)  g5 eb5 c5 eb5  d5 f#5 a5 c6 |"
    /* 13 Gm | Eb | Cm6 | D7 (trille) */
    " (bb5 g5) (d5 bb4)  g4 bb4 eb5 bb4  a4 c5 eb5 g5  a5:4% |"
    /* 14 Gm | marche : Gm7 | C7 | F */
    " g5:16 d5 bb4 g4  !a4 bb4 d5 f5  e5 g5 c6 bb5  (a5 f5) (c5 a4) |"
    /* 15 Bb | Eø7 | A7(b9) | Dm */
    " bb4 d5 f5 a5  (g5 e5) (bb4 d5)  c#5 e5 g5 bb5  (a5 f5) (d5 a4) |"
    /* 16 pédale de la (bariolage) : Dm/A | A7 | Dm/A | A7(b9) */
    " @0.6 !a4 d5 a4 f5  a4 e5 a4 g5  a4 f5 a4 a5  a4 g5 a4 bb5 |"
    /* 17 pédale de la à l'aigu : Dm | A7 | Dm | A7 */
    " @0.7 d5 a5 f5 a5  e5 a5 g5 a5  f5 a5 d6 a5  e5 a5 c#6 a5 |"
    /* 18 sommet : Dm | Gm | C#°7 | A7 */
    " @0.75 d6 c6 bb5 a5  (g5 f5) (e5 d5)  c#5 e5 g5 bb5  (a5 g5) (f5 e5) |"
    /* 19 Dm | Bb | Dm/A | A7 (trille, retenu) */
    " @0.65 f5 d5 a4 d5  !bb4 d5 f5 bb5  *1.08 a5 f5 d5 f5  *1.25 e5:4% |";

/* 1re fois : ré, puis arpège de D7 qui relance la reprise ; 2e fois : point d'orgue */
static const char *B_end1 = "*1.0 d5:8 r:8  d4:16 f#4 a4 c5  d5 f#5 a5 f#5  d5 c5 a4 c5 |";
static const char *B_end2 = "*1.45 d5:2^";

#define MAX_NOTES 2048

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "allemande.wav";
    rnd_seed(1722);

    static FluteNote notes[MAX_NOTES];
    int n = 0;
    ScoreState st;
    score_init(&st, BPM, 0.7);

    n = flute_parse(A_body, &st, 1.0f, notes, n, MAX_NOTES);
    n = flute_parse(A_end1, &st, 1.0f, notes, n, MAX_NOTES);
    n = flute_parse(A_body, &st, 0.8f, notes, n, MAX_NOTES); /* reprise en écho */
    n = flute_parse(A_end2, &st, 0.8f, notes, n, MAX_NOTES);
    n = flute_parse(B_body, &st, 1.0f, notes, n, MAX_NOTES);
    n = flute_parse(B_end1, &st, 1.0f, notes, n, MAX_NOTES);
    n = flute_parse(B_body, &st, 1.08f, notes, n, MAX_NOTES);
    n = flute_parse(B_end2, &st, 1.08f, notes, n, MAX_NOTES);
    flute_articulate(notes, n);

    double lo = 200, hi = 0;
    for (int i = 0; i < n; i++) {
        if (notes[i].midi < lo) lo = notes[i].midi;
        if (notes[i].midi > hi) hi = notes[i].midi;
    }
    fprintf(stderr, "%d notes, %d mesures, tessiture MIDI %.0f–%.0f\n", n, st.bar - 1, lo, hi);

    size_t frames = (size_t)((st.sec + 6.0) * SR);
    Buffer dry = buf_new(frames);
    flute_render(&dry, notes, n);
    fx_highpass(&dry, 110.0f);

    /* église : pré-délai de 28 ms puis grande réverbe sombre */
    Buffer send = buf_new(frames), wet = buf_new(frames);
    size_t pre = (size_t)(0.028 * SR);
    for (size_t i = pre; i < frames; i++) {
        send.l[i] = dry.l[i - pre];
        send.r[i] = dry.r[i - pre];
    }
    fx_highpass(&send, 200.0f);
    fx_reverb(&send, &wet, 0.93f, 0.5f, 1.0f);
    fx_lowpass(&wet, 7000.0f);
    fprintf(stderr, "  sec rms %.4f   réverbe rms %.4f\n", buf_rms(&dry), buf_rms(&wet));

    Buffer master = buf_new(frames);
    buf_mix(&master, &dry, 0.8f);
    buf_mix(&master, &wet, 0.07f);
    fx_fade_out(&master, frames - (size_t)(1.5 * SR), frames);
    fx_normalize(&master, 0.89f);

    if (wav_write(out, &master)) return 1;
    fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)frames / SR);
    return 0;
}
