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
/* Réverbe à convolution sur une salle synthétique (bruit à décroissance
   exponentielle dépendant de la fréquence) : rt60 aux médiums en secondes,
   hf = fréquence au-delà de laquelle la queue s'éteint vite. Ajoute dans out. */
void fx_hall(const Buffer *in, Buffer *out, float rt60, float hf, uint32_t seed);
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
/* Normalise la crête à `peak`, sans saturation. */
void fx_normalize(Buffer *b, float peak);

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

/* ---------- Flûte (flute.c) ---------- */

typedef struct {
    double start, dur; /* secondes ; dur = durée qui sonne réellement */
    double midi;
    float dyn;         /* pression de souffle, ~0.4 (p) à ~0.8 (f) */
    int slur;          /* liée à la précédente : pas de coup de langue */
    int trill;         /* 0 = non, sinon demi-tons jusqu'à la note supérieure */
    float vib;         /* profondeur du vibrato (1 = vibrato moyen d'un flûtiste moderne) */
    float bpos;        /* position dans la mesure (noires) ; rempli par flute_parse */
    float qdur;        /* durée écrite (noires) ; 0 = pas de rubato (notes posées à la main) */
    float bar_beats;   /* noires par mesure (0 ou 4 = 4/4, 3 = 3/4, 2 = 2/4) */
    float scoop;       /* attaque « par en dessous » (jazz) : la note part n demi-tons plus bas */
    float fall;        /* chute en fin de note (jazz) : n demi-tons, le son s'éteint en tombant */
    /* Identité physique & expressive propre à chaque note (0 = neutre / auto) */
    float shape;       /* enveloppe : -1 = soupir/diminuendo, 0 = cloche, +1 = crescendo/élan */
    float color;       /* embouchure : -1 = rentrée/sombre/voilée, +1 = ouverte/claire */
    float air;         /* souffle relatif : -0.5 = pur/centré, +0.5 = intime/soufflé */
    float tongue;      /* coup de langue baroque : -1 = « ru » doux, 0 = « du », +1 = « tu » net */
    float cents;       /* inflexion expressive de justesse en cents (sensibles, appoggiatures) */
    float vib_rate;    /* vitesse propre du vibrato en Hz (0 = défaut) */
    float vib_delay;   /* délai d'entrée du vibrato en s (0 = défaut) */
} FluteNote;

/* Timbre : flûte moderne (Iowa) ou traverso baroque (mesuré sur un enregistrement de BWV 1013,
 * avec la justesse propre à chaque doigté). Traverso par défaut. */
enum { FLUTE_MODERN = 0, FLUTE_TRAVERSO = 1 };
void flute_set_timbre(int timbre);

/* État de lecture d'une partition, conservé d'un appel à l'autre (reprises). */
typedef struct {
    double bpm, sec, pos; /* pos en noires, sec en secondes */
    double dur, stretch;  /* durée courante (noires), étirement du tempo */
    double bar_beats;     /* noires par mesure (4.0 par défaut, changé par =3/4, =2/4...) */
    float dyn, vib;
    int bar, in_slur, tied;
} ScoreState;

/*
 * Notation (un jeton par espace) :
 *   d4 f#5 bb4      note : lettre, altération (# ou b), octave
 *   :16 :8 :4 :2 :1 durée (avec '.' pour pointée), gardée pour les notes suivantes
 *   r               silence
 *   ( ... )         notes liées (pas de coup de langue)
 *   +               liaison de tenue vers la note suivante (même hauteur, fusionne les durées)
 *   !               respiration avant la note
 *   ~  %            trille à la note supérieure, ton / demi-ton
 *   ^               point d'orgue
 *   @0.6            nuance (pression)   *1.1  étirement du tempo   ~v0.5  vibrato
 *   =3/4  =2/4      chiffrage de mesure (4/4 par défaut)
 *   |               barre de mesure (vérifiée ; la 1re mesure peut être une anacrouse)
 */
void score_init(ScoreState *st, double bpm, double start_sec);
int  flute_parse(const char *score, ScoreState *st, float dyn_scale, FluteNote *out, int n, int max);
/* Interprétation : rubato mesuré (on s'attarde sur les temps forts, surtout avant un saut),
 * puis durées jouées (legato dans les liaisons, coup de langue sinon). */
void flute_articulate(FluteNote *notes, int n);
void flute_render(Buffer *b, const FluteNote *notes, int n);
/* Salle commune à tous les rendus de flûte (morceaux et outils de calibrage) :
 * filtre le son sec (passe-haut 110 Hz) en place et écrit dans mix le son sec
 * plus la réverbe (pré-délai 28 ms, salle synthétique de 2,6 s). */
void flute_room(Buffer *dry, Buffer *mix);
/* Même chose pour une autre salle : réverbération rt60 (s), aigus de la queue (Hz), niveau du
 * champ réverbéré, pré-délai (s). flute_room = flute_room_ex(dry, mix, 2.6, 6000, 0.24, 0.028). */
void flute_room_ex(Buffer *dry, Buffer *mix, float rt60, float hf, float wet, double predelay);

/* ---------- Section rythmique jazz (jazz.c) : temps en secondes ---------- */

void jazz_seed(uint32_t seed);
void jazz_drums_init(void);   /* fabrique les cymbales (une fois) */
/* contrebasse pizzicato : dur = durée tenue (s), midi fractionnaire possible */
void jazz_bass(Buffer *b, double t, double dur, double midi, float vel, float pan);
void jazz_ride(Buffer *b, double t, float vel);
void jazz_crash(Buffer *b, double t, float vel);
void jazz_hat_foot(Buffer *b, double t, float vel);
void jazz_snare(Buffer *b, double t, float vel);
void jazz_kick(Buffer *b, double t, float vel);

#endif
