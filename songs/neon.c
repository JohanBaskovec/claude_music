/*
 * neon.c — "Néons", synthwave en la mineur, 100 BPM.
 *
 * Progression : Am – F – C – G (i – VI – III – VII), une mesure par accord.
 * Structure (en mesures de 4 temps) :
 *   0–7   intro     : nappe qui s'ouvre, arpège de cloches, riser
 *   8–23  partie A  : batterie, basse
 *   24–39 partie B  : + mélodie lead
 *   40–47 break     : nappe + mélodie en cordes pincées, roulement de caisse claire
 *   48–63 final     : tout, mélodie doublée à l'octave
 *   64–67 outro     : accords qui s'éteignent
 */
#include "synth.h"

#include <math.h>
#include <stdio.h>

#define BPM 100.0
enum { INTRO = 0, PART_A = 8, PART_B = 24, BREAK = 40, FINAL = 48, OUTRO = 64, END = 68 };

static const int chords[4][3] = {
    { 57, 60, 64 }, /* Am : A3 C4 E4 */
    { 53, 57, 60 }, /* F  : F3 A3 C4 */
    { 55, 60, 64 }, /* C  : G3 C4 E4 */
    { 55, 59, 62 }, /* G  : G3 B3 D4 */
};
static const int bass_root[4] = { 33, 29, 36, 31 }; /* A1 F1 C2 G1 */

typedef struct { double beat, dur; int midi; } Note;

/* Mélodie de 8 mesures (32 temps), rejouée sur deux cycles d'accords. */
static const Note melody[] = {
    { 0, 1.5, 76 },  { 1.5, 0.5, 74 }, { 2, 1, 72 },    { 3, 1, 69 },             /* Am */
    { 4, 1, 72 },    { 5, 0.5, 69 },   { 5.5, 0.5, 72 }, { 6, 1.5, 77 }, { 7.5, 0.5, 76 }, /* F */
    { 8, 2, 76 },    { 10, 1, 79 },    { 11, 1, 76 },                             /* C */
    { 12, 3, 74 },   { 15, 1, 71 },                                               /* G */
    { 16, 1, 81 },   { 17, 0.5, 79 },  { 17.5, 0.5, 76 }, { 18, 1, 74 }, { 19, 1, 76 }, /* Am */
    { 20, 1.5, 72 }, { 21.5, 0.5, 74 }, { 22, 1, 72 },   { 23, 1, 69 },           /* F */
    { 24, 1, 67 },   { 25, 1, 72 },    { 26, 1, 76 },    { 27, 1, 79 },           /* C */
    { 28, 1.5, 74 }, { 29.5, 0.5, 76 }, { 30, 1, 74 },   { 31, 1, 71 },           /* G */
};
#define N_MELODY (int)(sizeof melody / sizeof melody[0])

static double kicks[2048];
static int n_kicks;

static void kick(Buffer *b, double beat, float vel)
{
    drum_kick(b, beat, vel);
    kicks[n_kicks++] = beat;
}

/* petite variation humaine de vélocité */
static float hum(void) { return 0.9f + 0.1f * rnd(); }

static int has_drums(int bar) { return (bar >= PART_A && bar < BREAK) || (bar >= FINAL && bar < OUTRO); }

static void report(const char *name, const Buffer *b)
{
    fprintf(stderr, "  %-8s rms %.4f  peak %.3f\n", name, buf_rms(b), buf_peak(b));
}

/* ---------------- Pistes ---------------- */

static void render_drums(Buffer *b)
{
    for (int bar = 0; bar < END; bar++) {
        double t0 = bar * 4.0;
        int busy = bar >= PART_B;
        int fill = bar % 8 == 7;

        if (has_drums(bar)) {
            kick(b, t0, 1.0f);
            kick(b, t0 + 2, 0.95f);
            if (busy && !fill) kick(b, t0 + 3.5, 0.6f);

            drum_snare(b, t0 + 1, 0.85f * hum());
            drum_clap(b, t0 + 1, 0.4f);
            if (!fill) {
                drum_snare(b, t0 + 3, 0.85f * hum());
                drum_clap(b, t0 + 3, 0.4f);
            } else {
                for (int k = 0; k < 4; k++) drum_snare(b, t0 + 3 + k * 0.25, 0.4f + 0.15f * k);
            }

            double step = busy ? 0.25 : 0.5;
            for (double s = 0; s < 4.0; s += step) {
                if (fill && s >= 3.0) break;
                int on_beat = fmod(s, 1.0) == 0.0;
                int offbeat8 = fmod(s, 1.0) == 0.5;
                if (s == 3.5) {
                    drum_hat(b, t0 + s, 0.6f, 1, 0.25f);
                    continue;
                }
                float v = on_beat ? 0.75f : offbeat8 ? 0.6f : 0.38f;
                drum_hat(b, t0 + s, v * hum(), 0, 0.25f);
            }
        }

        /* intro : charleston discret à partir de la mesure 4 */
        if (bar >= 4 && bar < PART_A)
            for (int s = 0; s < 8; s++) drum_hat(b, t0 + s * 0.5 + 0.5 * (s % 2 == 0), 0.25f * hum(), 0, 0.25f);

        /* break : charleston puis roulement de caisse claire */
        if (bar >= 44 && bar < 46)
            for (int s = 0; s < 8; s++) drum_hat(b, t0 + s * 0.5, (s % 2 ? 0.45f : 0.3f) * hum(), 0, 0.25f);
        if (bar == 46)
            for (int s = 0; s < 16; s++) drum_snare(b, t0 + s * 0.25, 0.15f + 0.02f * s);
        if (bar == 47)
            for (int s = 0; s < 32; s++) drum_snare(b, t0 + s * 0.125, 0.3f + 0.02f * s);
    }
}

static void render_bass(Buffer *b)
{
    static const int pattern[8] = { 0, 0, 12, 0, 0, 0, 12, 7 };
    for (int bar = 0; bar < END; bar++) {
        if (!has_drums(bar)) continue;
        int c = bar % 4;
        for (int s = 0; s < 8; s++) {
            float vel = (s % 2 == 0 ? 1.0f : 0.75f) * hum();
            syn_bass(b, bar * 4.0 + s * 0.5, 0.4, bass_root[c] + pattern[s], vel);
        }
    }
    /* note finale tenue de l'outro */
    syn_bass(b, OUTRO * 4.0, 18.0, bass_root[0], 0.55f); /* s'éteint avec le fondu */
}

static float pad_brightness(int bar)
{
    if (bar < PART_A) return 450.0f + (2200.0f - 450.0f) * (float)bar / (PART_A - 1);
    if (bar < PART_B) return 2200.0f;
    if (bar < BREAK) return 2700.0f;
    if (bar < FINAL) return 1100.0f + 150.0f * (bar - BREAK);
    if (bar < OUTRO) return 3000.0f;
    return 1600.0f;
}

static void render_pad(Buffer *b)
{
    for (int bar = 0; bar < END; bar++) {
        int c = bar % 4;
        double dur = 4.05;
        if (bar == OUTRO + 2) { c = 0; dur = 8.0; } /* accord final de la mineur, tenu */
        if (bar == OUTRO + 3) continue;
        float br = pad_brightness(bar);
        for (int k = 0; k < 3; k++) syn_pad(b, bar * 4.0, dur, chords[c][k], 0.8f, br);
        /* fondamentale grave seulement quand la basse ne joue pas */
        if (!has_drums(bar)) syn_pad(b, bar * 4.0, dur, bass_root[c] + 12, 0.5f, br * 0.6f);
    }
}

static void render_arp(Buffer *b)
{
    static const int order[8] = { 0, 1, 2, 3, 4, 5, 4, 2 };
    for (int bar = 2; bar < OUTRO + 2; bar++) {
        if (bar >= BREAK && bar < FINAL) continue;
        int c = bar % 4;
        int tones[6];
        for (int k = 0; k < 3; k++) {
            tones[k] = chords[c][k] + 12;
            tones[k + 3] = chords[c][k] + 24;
        }
        float lvl = bar < PART_A ? 0.35f + 0.05f * (bar - 2) : 0.55f;
        if (bar >= OUTRO) lvl = 0.35f;
        for (int s = 0; s < 16; s++) {
            float accent = s % 4 == 0 ? 1.0f : 0.7f;
            syn_bell(b, bar * 4.0 + s * 0.25, tones[order[s % 8]], lvl * accent * hum(),
                     s % 2 ? 0.4f : -0.4f);
        }
    }
}

static void play_melody(Buffer *b, double start, int transpose, float vel, float pan)
{
    for (int i = 0; i < N_MELODY; i++) {
        const Note *n = &melody[i];
        float accent = fmod(n->beat, 1.0) == 0.0 ? 1.0f : 0.85f;
        syn_lead(b, start + n->beat, n->dur * 0.95, n->midi + transpose, vel * accent * hum(), pan);
    }
}

static void render_lead(Buffer *b)
{
    play_melody(b, PART_B * 4.0, 0, 0.8f, 0.0f);
    play_melody(b, (PART_B + 8) * 4.0, 0, 0.8f, 0.0f);
    play_melody(b, FINAL * 4.0, 0, 0.85f, 0.0f);
    play_melody(b, (FINAL + 8) * 4.0, 0, 0.85f, -0.15f);
    play_melody(b, (FINAL + 8) * 4.0, 12, 0.35f, 0.3f); /* doublure à l'octave */
}

static void render_pluck(Buffer *b)
{
    double start = BREAK * 4.0;
    for (int i = 0; i < N_MELODY; i++)
        syn_pluck(b, start + melody[i].beat, melody[i].midi, 0.7f * hum(), 0.15f);
    /* accords égrenés sur les temps forts */
    for (int bar = BREAK; bar < FINAL; bar++) {
        int c = bar % 4;
        for (int k = 0; k < 3; k++)
            syn_pluck(b, bar * 4.0 + k * 0.08, chords[c][k], 0.45f, -0.5f + 0.5f * k);
    }
}

static void render_fx(Buffer *b)
{
    fx_riser(b, (PART_A - 2) * 4.0, 8.0, 0.6f);
    fx_riser(b, (PART_B - 2) * 4.0, 8.0, 0.5f);
    fx_riser(b, (FINAL - 2) * 4.0, 8.0, 0.7f);
    fx_crash(b, PART_A * 4.0, 0.8f);
    fx_crash(b, PART_B * 4.0, 0.8f);
    fx_crash(b, FINAL * 4.0, 0.9f);
    fx_crash(b, OUTRO * 4.0, 0.6f);
}

/* ---------------- Mixage ---------------- */

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "neon.wav";
    set_bpm(BPM);
    rnd_seed(2026);

    size_t song_end = beat_frame(END * 4.0) + (size_t)(3.5 * SR);
    size_t frames = song_end + 2 * SR;
    Buffer master = buf_new(frames), send = buf_new(frames);
    Buffer bus;

    fprintf(stderr, "rendu des pistes :\n");

    bus = buf_new(frames);
    render_drums(&bus);
    report("drums", &bus);
    buf_mix(&master, &bus, 0.9f);
    buf_mix(&send, &bus, 0.05f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_bass(&bus);
    fx_duck(&bus, kicks, n_kicks, 0.6f, 0.13);
    report("bass", &bus);
    buf_mix(&master, &bus, 0.75f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_pad(&bus);
    fx_highpass(&bus, 110.0f); /* laisse le grave à la basse */
    fx_duck(&bus, kicks, n_kicks, 0.4f, 0.18);
    report("pad", &bus);
    buf_mix(&master, &bus, 0.55f);
    buf_mix(&send, &bus, 0.35f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_arp(&bus);
    fx_delay(&bus, beat_sec(0.75), beat_sec(0.5), 0.35f, 0.3f, 3500.0f);
    fx_duck(&bus, kicks, n_kicks, 0.3f, 0.15);
    report("arp", &bus);
    buf_mix(&master, &bus, 0.3f);
    buf_mix(&send, &bus, 0.3f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_lead(&bus);
    fx_delay(&bus, beat_sec(0.75), beat_sec(0.75), 0.3f, 0.25f, 3000.0f);
    report("lead", &bus);
    buf_mix(&master, &bus, 0.5f);
    buf_mix(&send, &bus, 0.3f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_pluck(&bus);
    fx_delay(&bus, beat_sec(0.75), beat_sec(0.5), 0.45f, 0.35f, 2500.0f);
    report("pluck", &bus);
    buf_mix(&master, &bus, 0.55f);
    buf_mix(&send, &bus, 0.45f);
    buf_free(&bus);

    bus = buf_new(frames);
    render_fx(&bus);
    report("fx", &bus);
    buf_mix(&master, &bus, 0.35f);
    buf_mix(&send, &bus, 0.25f);
    buf_free(&bus);

    /* réverbe commune sur le bus d'envoi */
    fx_highpass(&send, 250.0f);
    bus = buf_new(frames);
    fx_reverb(&send, &bus, 0.88f, 0.35f, 1.0f);
    report("reverb", &bus);
    buf_mix(&master, &bus, 0.4f);
    buf_free(&bus);
    buf_free(&send);

    master.len = song_end;
    fx_fade_out(&master, song_end - (size_t)(3.0 * SR), song_end);
    fx_master(&master, 0.12f, 0.97f);
    report("master", &master);

    if (wav_write(out, &master)) return 1;
    fprintf(stderr, "écrit : %s (%.1f s)\n", out, (double)song_end / SR);
    master.len = frames;
    buf_free(&master);
    return 0;
}
