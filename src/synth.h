/*
 * synth.h — mini moteur de synthèse audio en C pur.
 *
 * Tout est calculé "offline" dans des buffers stéréo float 44.1 kHz,
 * puis écrit en WAV 16 bits. L'encodage MP3 est délégué à ffmpeg (Makefile).
 */
#ifndef SYNTH_H
#define SYNTH_H

#include <stddef.h>
#include <stdint.h>

#define SR 44100
#define PI 3.14159265358979323846

/* ---------- Buffers ---------- */

typedef struct {
    float *l, *r;
    size_t len; /* en frames */
} Buffer;

Buffer buf_new(size_t frames);
void   buf_free(Buffer *b);
void   buf_mix(Buffer *dst, const Buffer *src, float gain);
float  buf_peak(const Buffer *b);
float  buf_rms(const Buffer *b);
int    wav_write(const char *path, const Buffer *b);

/* Panoramique à puissance constante, pan dans [-1, 1]. */
float pan_l(float pan);
float pan_r(float pan);

static inline void buf_put(Buffer *b, size_t i, float l, float r)
{
    if (i < b->len) {
        b->l[i] += l;
        b->r[i] += r;
    }
}

/* ---------- Temps / tempo ---------- */

void   set_bpm(double bpm);
double beat_sec(double beats);    /* beats -> secondes */
size_t beat_frame(double beats);  /* beats -> index d'échantillon */

/* ---------- Utilitaires ---------- */

void   rnd_seed(uint32_t seed);
float  rnd(void);                  /* bruit blanc uniforme dans [-1, 1) */
double mtof(double midi);          /* note MIDI -> Hz */

/* ---------- Oscillateurs (phase dans [0,1)) ---------- */

float osc_sine(double *phase, double freq);
float osc_saw(double *phase, double freq);              /* anti-aliasé (polyBLEP) */
float osc_pulse(double *phase, double freq, double pw); /* anti-aliasé (polyBLEP) */
float osc_tri(double *phase, double freq);

/* ---------- Filtre à variables d'état (topologie Cytomic/Simper) ---------- */

typedef struct { float ic1, ic2; } SVF;
typedef struct { float lp, bp, hp; } SVFOut;

/* res dans [0, 1) : 0 = très doux, ~0.95 = très résonant */
SVFOut svf(SVF *s, float x, float cutoff_hz, float res);

/* ---------- Enveloppe ---------- */

/* t = temps depuis le note-on, hold = durée tenue (note-off), en secondes. */
float adsr(double t, double hold, double a, double d, double s, double r);

/* ---------- Effets (fx.c) ---------- */

void fx_lowpass(Buffer *b, float hz);
void fx_highpass(Buffer *b, float hz);
/* Delay ping-pong avec filtre passe-bas dans la boucle de réinjection. */
void fx_delay(Buffer *b, double sec_l, double sec_r, float feedback, float mix, float damp_hz);
/* Réverbe type Freeverb : lit `in`, AJOUTE le signal mouillé dans `out`. */
void fx_reverb(const Buffer *in, Buffer *out, float room, float damp, float width);
/* Sidechain : baisse le volume à chaque kick (beats triés ou non). */
void fx_duck(Buffer *b, const double *kick_beats, int n, float depth, double release_sec);
/* Fondu de sortie entre deux frames ; tout est mis à zéro après `end`. */
void fx_fade_out(Buffer *b, size_t start, size_t end);
/* Mastering : met au niveau RMS cible puis saturation douce + plafond. */
void fx_master(Buffer *b, float target_rms, float ceiling);
/* Saturation tanh sur tout le buffer : drive > 1 = plus sale ; mix 0..1. */
void fx_drive(Buffer *b, float drive, float mix);
/* Bitcrusher sur une zone [start, end) : `bits` de résolution, `hold` = sous-échantillonnage. */
void fx_crush(Buffer *b, size_t start, size_t end, int bits, int hold);
/* Arrêt de bande : la zone [start, start+len) ralentit jusqu'à l'arrêt. */
void fx_tapestop(Buffer *b, size_t start, size_t len);

/* ---------- Sampler (sampler.c) ---------- */

/* Joue un morceau de `src` (à partir de src_beat) dans `dst` à `at`, pendant `dur` temps.
 * speed : 1 = normal, 2 = octave au-dessus, 0.5 = octave en dessous ; reverse : lecture à l'envers. */
void sample_play(Buffer *dst, double at, double dur, const Buffer *src, double src_beat,
                 double speed, int reverse, float gain, float pan);

/* ---------- Instruments (instruments.c) ---------- */
/* beat = position en temps ; dur = durée en temps ; vel dans [0,1] ; pan dans [-1,1] */

void drum_kick(Buffer *b, double beat, float vel);
void drum_snare(Buffer *b, double beat, float vel);
void drum_clap(Buffer *b, double beat, float vel);
void drum_hat(Buffer *b, double beat, float vel, int open, float pan);
void drum_bkick(Buffer *b, double beat, float vel);              /* kick "acoustique" de break */
void drum_bsnare(Buffer *b, double beat, float vel, float tune); /* caisse claire qui sonne */
void drum_ride(Buffer *b, double beat, float vel, float pan);    /* cymbale métallique */
void drum_gabber(Buffer *b, double beat, float vel);             /* kick gabber saturé */
void fx_crash(Buffer *b, double beat, float vel);
void fx_riser(Buffer *b, double beat, double dur, float vel);

void syn_bass(Buffer *b, double beat, double dur, int midi, float vel);
void syn_pad(Buffer *b, double beat, double dur, int midi, float vel, float bright);
void syn_bell(Buffer *b, double beat, int midi, float vel, float pan);
void syn_lead(Buffer *b, double beat, double dur, int midi, float vel, float pan);
void syn_pluck(Buffer *b, double beat, int midi, float vel, float pan);
void syn_reese(Buffer *b, double beat, double dur, int midi, float vel, float cutoff);
void syn_808(Buffer *b, double beat, double dur, int midi, float vel, float drive);
void syn_strings(Buffer *b, double beat, double dur, int midi, float vel, float pan);
void syn_hoover(Buffer *b, double beat, double dur, int midi, float vel, float pan);

#endif
