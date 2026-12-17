/*
 * ferraille.c — "Ferraille", breakcore en fa mineur, 186 BPM.
 *
 * Il n'y a pas de sample : une batterie "acoustique" est synthétisée et jouée
 * en un break de 2 mesures, rendu dans un buffer. Ce break est ensuite découpé en
 * tranches de double-croche et réarrangé (bégaiements, roulements 1/32 → 1/64,
 * tranches inversées ou transposées), avec un degré de chaos qui augmente
 * au fil du morceau.
 *
 * Progression : Fm – Db – Bbm – C (i – VI – iv – V), une mesure par accord.
 *   intro     8 mesures   cordes, break étouffé, roulement de montée
 *   drop A   24 mesures   breaks hachés, kick gabber, basse reese, stabs hoover
 *   jungle   16 mesures   break qui roule, basse 808, skank dub
 *   7/4      12 mesures   mesures à 7 temps (2+2+3)
 *   break     8 mesures   cordes, break à demi-vitesse, roulement géant
 *   drop B   32 mesures   chaos maximal, puis kick gabber sur chaque temps
 *   fin       2 mesures   arrêt de bande, dernier impact
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>

#define BPM 186.0

static const int chords[4][3] = {
    { 53, 56, 60 }, /* Fm  : F3 Ab3 C4 */
    { 49, 53, 56 }, /* Db  : Db3 F3 Ab3 */
    { 53, 58, 61 }, /* Bbm : F3 Bb3 Db4 */
    { 52, 55, 60 }, /* C   : E3 G3 C4 */
};
static const int roots[4] = { 29, 37, 34, 36 }; /* F1 Db2 Bb1 C2 */

typedef struct { double beat, dur; int midi; } Note;

/* Mélodie de cordes, 4 mesures (16 temps). */
static const Note melody[] = {
    { 0, 2, 72 },    { 2, 1, 68 },     { 3, 1, 65 },
    { 4, 1.5, 68 },  { 5.5, 0.5, 70 }, { 6, 1, 72 },  { 7, 1, 73 },
    { 8, 2, 77 },    { 10, 1, 73 },    { 11, 1, 70 },
    { 12, 1.5, 76 }, { 13.5, 0.5, 73 }, { 14, 2, 72 },
};
#define N_MELODY (int)(sizeof melody / sizeof melody[0])

/* Le break : 2 mesures = 32 doubles-croches. K kick, S caisse claire, G note fantôme. */
typedef struct { int step; char type; float vel; } Hit;
static const Hit break_pattern[] = {
    { 0, 'K', 1.0f },  { 2, 'K', 0.8f },   { 4, 'S', 1.0f },  { 7, 'G', 0.35f },
    { 9, 'G', 0.3f },  { 10, 'K', 0.9f },  { 11, 'G', 0.25f }, { 12, 'S', 1.0f },
    { 15, 'G', 0.4f }, { 16, 'K', 1.0f },  { 19, 'K', 0.75f }, { 20, 'S', 1.0f },
    { 22, 'G', 0.3f }, { 25, 'K', 0.85f }, { 26, 'G', 0.3f },  { 28, 'S', 1.0f },
    { 30, 'G', 0.35f }, { 31, 'S', 0.7f },
};
static const int SNARES[] = { 4, 12, 20, 28 };
static const int KICKS[] = { 0, 2, 10, 16, 19, 25 };
static const int GHOSTS[] = { 7, 9, 15, 22, 26, 30 };

/* Bus de mixage */
static Buffer brk;                       /* le break source */
static Buffer b_brk, b_brklp, b_gabber, b_bass, b_stab, b_skank, b_str, b_fx;

static double kicks[4096];
static int n_kicks;

static double rnd01(void) { return (rnd() + 1.0) * 0.5; }
static int pick(const int *a, int n) { return a[(int)(rnd01() * n) % n]; }
static float hum(void) { return 0.9f + 0.1f * rnd(); }

static void gabber(double beat, float vel)
{
    drum_gabber(&b_gabber, beat, vel);
    kicks[n_kicks++] = beat;
}

/* ---------------- Le break et sa découpe ---------------- */

static void render_break(void)
{
    brk = buf_new(beat_frame(8.0) + SR);
    int n = (int)(sizeof break_pattern / sizeof break_pattern[0]);
    for (int i = 0; i < n; i++) {
        const Hit *h = &break_pattern[i];
        double at = h->step * 0.25;
        if (h->type == 'K') drum_bkick(&brk, at, h->vel);
        else drum_bsnare(&brk, at, h->vel, 205.0f);
    }
    for (int s = 0; s < 32; s++)
        drum_ride(&brk, s * 0.25, (s % 2 ? 0.3f : 0.55f) * hum(), 0.3f);

    /* "pièce" courte + saturation : le son écrasé d'un vieux break */
    Buffer room = buf_new(brk.len);
    fx_reverb(&brk, &room, 0.3f, 0.6f, 0.6f);
    buf_mix(&brk, &room, 0.18f);
    buf_free(&room);
    fx_highpass(&brk, 35.0f);
    fx_drive(&brk, 2.2f, 0.7f);
}

static void slice(Buffer *d, double at, double dur, int step, double speed, int rev, float gain)
{
    sample_play(d, at, dur, &brk, step * 0.25, speed, rev, gain, 0.0f);
}

/* Roulement : la tranche de caisse claire retriggée de plus en plus vite et de plus en plus aigu.
 * div = nombre de coups par temps (4 = doubles, 8 = triples, 16 = quadruples-croches). */
static void roll(Buffer *d, double at, double dur, double div0, double div1, double sp0, double sp1,
                 float g0, float g1)
{
    double t = at, end = at + dur;
    while (t < end - 1e-9) {
        double x = (t - at) / dur;
        double len = 1.0 / (div0 + (div1 - div0) * x);
        if (t + len > end) len = end - t;
        slice(d, t, len, 4, sp0 + (sp1 - sp0) * x, 0, g0 + (g1 - g0) * (float)x);
        t += len;
    }
}

/* Une mesure de break haché. chaos ∈ [0,1] ; roll_end : finit par un roulement d'un temps. */
static void break_bar(Buffer *d, double t0, int beats, float chaos, int roll_end)
{
    int steps = beats * 4;
    int base = rnd01() < 0.5 ? 0 : 16;
    int s = 0;
    while (s < steps) {
        double t = t0 + s * 0.25;
        int src = (base + s) % 32;

        if (roll_end && s >= steps - 4) {
            roll(d, t, 1.0, 8.0, 16.0, 1.0, 1.7, 0.6f, 1.0f);
            break;
        }
        if (s == 0) { /* le premier temps reste un kick : l'ancrage du groove */
            slice(d, t, 0.25, base, 1.0, 0, 1.0f);
            s++;
            continue;
        }
        double r = rnd01();
        if (s % 4 == 0 && s + 4 <= steps && r < chaos * 0.3) {
            /* bégaiement : une tranche répétée sur tout un temps, en 1/32 ou 1/64 */
            int sl = rnd01() < 0.6 ? pick(SNARES, 4) : pick(KICKS, 6);
            int sub = rnd01() < 0.5 ? 2 : 4;
            int climb = rnd01() < 0.4;
            for (int k = 0; k < 4 * sub; k++)
                slice(d, t + k * 0.25 / sub, 0.25 / sub, sl, climb ? 1.0 + 0.05 * k : 1.0, 0, 0.95f);
            s += 4;
            continue;
        }
        r = rnd01();
        if (r < chaos * 0.35) { /* tranche prise ailleurs dans le break */
            int sl = rnd01() < 0.5 ? pick(SNARES, 4) : rnd01() < 0.5 ? pick(GHOSTS, 6) : pick(KICKS, 6);
            slice(d, t, 0.25, sl, 1.0, 0, 1.0f);
            s++;
        } else if (r < chaos * 0.45 && s + 2 <= steps) { /* deux tranches à l'envers */
            slice(d, t, 0.5, src, 1.0, 1, 0.9f);
            s += 2;
        } else if (r < chaos * 0.55) { /* transposée à l'octave */
            slice(d, t, 0.25, src, rnd01() < 0.5 ? 0.5 : 2.0, 0, 0.9f);
            s++;
        } else if (r < chaos * 0.65) { /* doublée en triple-croche */
            slice(d, t, 0.125, src, 1.0, 0, 1.0f);
            slice(d, t + 0.125, 0.125, src, 1.0, 0, 0.8f);
            s++;
        } else {
            slice(d, t, 0.25, src, 1.0, 0, 1.0f);
            s++;
        }
    }
}

/* ---------------- Motifs ---------------- */

static void strings_chord(double t, double dur, int c, float vel)
{
    for (int k = 0; k < 3; k++) syn_strings(&b_str, t, dur, chords[c][k], vel, -0.5f + 0.5f * k);
}

static void strings_melody(double t, int transpose, float vel, float pan)
{
    for (int i = 0; i < N_MELODY; i++)
        syn_strings(&b_str, t + melody[i].beat, melody[i].dur * 0.97, melody[i].midi + transpose,
                    vel * hum(), pan);
}

static void hoover_stabs(double t0, int c, float vel)
{
    static const double rhythm[] = { 0.0, 0.75, 1.5, 3.0 };
    for (int i = 0; i < 4; i++)
        for (int k = 0; k < 3; k++)
            syn_hoover(&b_stab, t0 + rhythm[i], 0.3, chords[c][k] + 12, vel * hum(), -0.4f + 0.4f * k);
}

static void crush_beats(Buffer *b, double from, double to, int bits, int hold)
{
    fx_crush(b, beat_frame(from), beat_frame(to), bits, hold);
}

/* ---------------- Sections (chacune renvoie sa longueur en temps) ---------------- */

static double intro(double t0)
{
    for (int bar = 0; bar < 8; bar++) {
        double t = t0 + bar * 4;
        strings_chord(t, 4.0, bar % 4, 0.6f);
        if (bar >= 4) break_bar(&b_brklp, t, 4, 0.05f, 0);
    }
    strings_melody(t0 + 16, 0, 0.75f, 0.2f);
    fx_riser(&b_fx, t0 + 20, 12.0, 0.8f);
    roll(&b_brk, t0 + 28, 4.0, 4.0, 16.0, 1.0, 2.0, 0.25f, 1.0f);
    return 32;
}

static double drop_a(double t0)
{
    fx_crash(&b_fx, t0, 0.9f);
    for (int bar = 0; bar < 24; bar++) {
        double t = t0 + bar * 4;
        int c = bar % 4;
        int phrase_end = bar % 4 == 3;
        break_bar(&b_brk, t, 4, 0.15f + 0.35f * bar / 23.0f, phrase_end);
        gabber(t, 1.0f);
        if (bar % 2) gabber(t + 2.5, 0.8f);
        syn_reese(&b_bass, t, phrase_end ? 2.9 : 3.9, roots[c], 0.9f, 300.0f + 40.0f * bar);
        if (phrase_end) syn_reese(&b_bass, t + 3, 0.9, roots[c] + 12, 0.8f, 1400.0f);
        if (bar >= 8) hoover_stabs(t, c, 0.6f);
    }
    strings_melody(t0 + 64, 0, 0.6f, 0.0f);
    strings_melody(t0 + 80, 0, 0.6f, 0.0f);
    crush_beats(&b_brk, t0 + 15 * 4 + 2, t0 + 16 * 4, 5, 8);
    return 96;
}

static double jungle(double t0)
{
    /* basse 808 "qui roule" : racine, rebond, quinte/tierce, octave */
    static const Note bass_line[] = {
        { 0.0, 1.25, 0 }, { 1.5, 0.5, 0 }, { 2.5, 0.75, 7 }, { 3.5, 0.5, 12 },
    };
    for (int bar = 0; bar < 16; bar++) {
        double t = t0 + bar * 4;
        int c = bar % 4;
        break_bar(&b_brk, t, 4, 0.08f, bar % 8 == 7);
        for (int i = 0; i < 4; i++)
            syn_808(&b_bass, t + bass_line[i].beat, bass_line[i].dur, roots[c] + bass_line[i].midi,
                    0.9f * hum(), 3.0f);
        for (int k = 0; k < 4; k++)
            for (int v = 0; v < 3; v++)
                syn_hoover(&b_skank, t + k + 0.5, 0.12, chords[c][v] + 12, 0.35f, 0.0f);
    }
    strings_melody(t0 + 32, 0, 0.55f, -0.2f);
    strings_melody(t0 + 48, 12, 0.4f, 0.3f);
    return 64;
}

static double seven_four(double t0)
{
    double t = t0;
    for (int bar = 0; bar < 12; bar++) {
        int c = bar % 4;
        break_bar(&b_brk, t, 7, 0.5f, bar % 4 == 3);
        gabber(t, 1.0f);
        gabber(t + 2, 0.85f);
        gabber(t + 4, 0.9f);
        syn_reese(&b_bass, t, 3.9, roots[c], 0.9f, 900.0f);
        syn_reese(&b_bass, t + 4, 2.9, roots[c] + (bar % 2 ? 12 : 0), 0.9f, 1200.0f);
        for (int k = 0; k < 3; k++) {
            syn_hoover(&b_stab, t, 0.4, chords[c][k] + 12, 0.6f, -0.4f + 0.4f * k);
            syn_hoover(&b_stab, t + 4, 0.4, chords[c][k] + 12, 0.5f, -0.4f + 0.4f * k);
            if (bar >= 8) syn_hoover(&b_stab, t + 5.5, 0.25, chords[c][k] + 24, 0.4f, 0.4f - 0.4f * k);
        }
        if (bar == 9) crush_beats(&b_brk, t, t + 7, 4, 12);
        t += 7;
    }
    return t - t0;
}

static double breakdown(double t0)
{
    for (int bar = 0; bar < 8; bar++) {
        double t = t0 + bar * 4;
        int c = bar % 4;
        strings_chord(t, 4.0, c, 0.65f);
        if (bar < 7) syn_808(&b_bass, t, 3.8, roots[c], 0.6f, 1.5f);
        if (bar >= 4 && bar < 7) /* break à demi-vitesse : une octave plus bas, deux fois plus lent */
            slice(&b_brk, t, 4.0, (bar % 2) * 16, 0.5, 0, 0.8f);
    }
    strings_melody(t0, 0, 0.8f, 0.0f);
    strings_melody(t0 + 16, 0, 0.8f, 0.0f);
    strings_melody(t0 + 16, 12, 0.35f, 0.4f);
    roll(&b_brk, t0 + 28, 4.0, 2.0, 16.0, 0.8, 2.2, 0.3f, 1.1f);
    fx_riser(&b_fx, t0 + 16, 16.0, 0.9f);
    return 32;
}

static double drop_b(double t0)
{
    fx_crash(&b_fx, t0, 1.0f);
    for (int bar = 0; bar < 32; bar++) {
        double t = t0 + bar * 4;
        int c = bar % 4;
        int phrase_end = bar % 4 == 3;
        if (bar < 16) {
            break_bar(&b_brk, t, 4, 0.5f + 0.25f * bar / 15.0f, phrase_end);
            gabber(t, 1.0f);
            gabber(t + 2, 0.9f);
            if (bar % 2) gabber(t + 3.5, 0.7f);
            syn_reese(&b_bass, t, 3.9, roots[c], 0.95f, 700.0f + 60.0f * bar);
        } else {
            /* gabber sur chaque temps, breaks au maximum du chaos */
            break_bar(&b_brk, t, 4, 0.9f, phrase_end);
            for (int k = 0; k < 4; k++) gabber(t + k, 1.0f);
            if (bar % 2) gabber(t + 3.5, 0.6f);
        }
        hoover_stabs(t, c, 0.65f);
        if (bar == 15) fx_crash(&b_fx, t + 4, 0.8f);
    }
    for (int k = 0; k < 8; k++) {
        strings_melody(t0 + k * 16, 0, 0.75f, -0.15f);
        if (k >= 2) strings_melody(t0 + k * 16, 12, 0.45f, 0.35f);
    }
    crush_beats(&b_brk, t0 + 7 * 4, t0 + 8 * 4, 6, 6);
    crush_beats(&b_brk, t0 + 23 * 4, t0 + 24 * 4, 4, 10);
    crush_beats(&b_brk, t0 + 27 * 4 + 2, t0 + 28 * 4, 3, 16);
    return 128;
}

static double ending(double t0)
{
    gabber(t0, 1.0f);
    fx_crash(&b_fx, t0, 1.0f);
    strings_chord(t0, 6.0, 0, 0.8f);
    syn_808(&b_bass, t0, 6.0, roots[0], 1.0f, 4.0f);
    slice(&b_brk, t0, 0.25, 4, 1.0, 0, 1.0f);
    return 8;
}

/* ---------------- Mixage ---------------- */

static void report(const char *name, const Buffer *b)
{
    fprintf(stderr, "  %-8s rms %.4f  peak %.3f\n", name, buf_rms(b), buf_peak(b));
}

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "ferraille.wav";
    set_bpm(BPM);
    rnd_seed(666);

    render_break();

    double total = 32 + 96 + 64 + 84 + 32 + 128 + 8;
    size_t song_end = beat_frame(total) + (size_t)(3.0 * SR);
    size_t frames = song_end + SR;
    Buffer *buses[] = { &b_brk, &b_brklp, &b_gabber, &b_bass, &b_stab, &b_skank, &b_str, &b_fx };
    for (int i = 0; i < 8; i++) *buses[i] = buf_new(frames);

    double t = 0;
    t += intro(t);
    t += drop_a(t);
    t += jungle(t);
    t += seven_four(t);
    t += breakdown(t);
    double drop_b_start = t;
    t += drop_b(t);
    double end_start = t;
    t += ending(t);

    Buffer master = buf_new(frames), send = buf_new(frames);
    fprintf(stderr, "rendu des pistes :\n");

    fx_highpass(&b_brk, 90.0f); /* le grave appartient au gabber et à la basse */
    report("breaks", &b_brk);
    buf_mix(&master, &b_brk, 0.85f);
    buf_mix(&send, &b_brk, 0.06f);

    fx_lowpass(&b_brklp, 650.0f);
    report("brk-lp", &b_brklp);
    buf_mix(&master, &b_brklp, 0.8f);

    report("gabber", &b_gabber);
    buf_mix(&master, &b_gabber, 0.55f);

    fx_duck(&b_bass, kicks, n_kicks, 0.55f, 0.1);
    report("bass", &b_bass);
    buf_mix(&master, &b_bass, 0.42f);

    fx_delay(&b_stab, beat_sec(0.75), beat_sec(0.5), 0.3f, 0.25f, 3000.0f);
    fx_highpass(&b_stab, 150.0f);
    report("hoover", &b_stab);
    buf_mix(&master, &b_stab, 0.6f);
    buf_mix(&send, &b_stab, 0.2f);

    fx_delay(&b_skank, beat_sec(0.75), beat_sec(1.5), 0.55f, 0.6f, 1800.0f);
    fx_highpass(&b_skank, 300.0f);
    report("skank", &b_skank);
    buf_mix(&master, &b_skank, 0.6f);
    buf_mix(&send, &b_skank, 0.4f);

    report("strings", &b_str);
    buf_mix(&master, &b_str, 1.5f);
    buf_mix(&send, &b_str, 0.8f);

    report("fx", &b_fx);
    buf_mix(&master, &b_fx, 0.3f);
    buf_mix(&send, &b_fx, 0.3f);

    fx_highpass(&send, 300.0f);
    Buffer wet = buf_new(frames);
    fx_reverb(&send, &wet, 0.85f, 0.4f, 1.0f);
    report("reverb", &wet);
    buf_mix(&master, &wet, 0.35f);

    /* arrêts de bande : au milieu du drop B et juste avant l'impact final */
    fx_tapestop(&master, beat_frame(drop_b_start + 15 * 4 + 2), beat_frame(2.0));
    fx_tapestop(&master, beat_frame(end_start - 4), beat_frame(4.0));

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(2.0 * SR), song_end);
    fx_master(&master, 0.2f, 0.97f);
    report("master", &master);

    if (wav_write(out, &master)) return 1;
    fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)song_end / SR);
    return 0;
}
