#ifndef STUDIO_MODEL_H
#define STUDIO_MODEL_H

/*
 * studio_model.h — Modèle de session musicale partagé entre :
 *   - studio.wasm (UI C + moteur DSP Web Audio temps réel)
 *   - bin/studio  (serveur HTTP/SSE natif C + export WAV/C)
 */

#include "studio_math.h"

#define ST_MAX_BARS     32
#define ST_MAX_STEPS    24  /* max 24 doubles-croches/mesure (ex. 11/8=22, 5/4=20, 7/8=14, 4/4=16) */
#define ST_DRUM_LANES    8
#define ST_NUM_TRACKS    6
#define ST_MEL_TRACKS    5
#define ST_MAX_NOTES   512
#define ST_NUM_KNOBS     8

enum {
    TRK_DRUMS   = 0,
    TRK_PIANO   = 1,
    TRK_STRINGS = 2,
    TRK_POLY    = 3,
    TRK_LEAD    = 4,
    TRK_BASS    = 5
};

enum {
    DL_KICK  = 0,
    DL_SNARE = 1,
    DL_GHOST = 2,
    DL_CH    = 3,
    DL_OH    = 4,
    DL_RIDE  = 5,
    DL_TOM   = 6,
    DL_ROLL  = 7
};

enum {
    KNOB_SNARE_TIGHT = 0,
    KNOB_PIANO_FELT  = 1,
    KNOB_STR_WARMTH  = 2,
    KNOB_POLY_CUT    = 3,
    KNOB_LEAD_WARMTH = 4,
    KNOB_BASS_BITE   = 5,
    KNOB_ROOM_MIX    = 6,
    KNOB_REVERB_MIX  = 7
};

enum {
    MARK_NONE   = 0,
    MARK_LIKE   = 1,
    MARK_CHANGE = 2
};

typedef struct {
    uint8_t bar;     /* 0 .. bars-1 */
    uint8_t step;    /* 0 .. bar_steps[bar]-1 */
    uint8_t len;     /* durée en doubles-croches (1..32) */
    uint8_t midi;    /* note MIDI 24..100 */
    uint8_t vel;     /* vélocité 1..127 */
} StudioNote;

typedef struct {
    uint32_t rev;
    char title[64];
    char feedback[256];

    float bpm;                        /* tempo global par défaut (50..240) */
    uint8_t steps_per_bar;            /* métrique globale par défaut (6..24) */
    uint8_t bars;                     /* 1..32 */
    uint8_t loop_start;               /* 0..bars-1 */
    uint8_t loop_end;                 /* 1..bars (exclusif) */
    uint8_t key_root;                 /* 0..11 (11 = Si / B) */
    uint8_t key_minor;                /* 1 = mineur, 0 = majeur */

    uint8_t bar_steps[ST_MAX_BARS];   /* 0 = hérite steps_per_bar, sinon 6..24 par mesure */
    float   bar_bpm[ST_MAX_BARS];     /* 0 = hérite bpm, sinon 50..240 par mesure */

    float   vol[ST_NUM_TRACKS];
    float   pan[ST_NUM_TRACKS];
    uint8_t mute[ST_NUM_TRACKS];
    uint8_t solo[ST_NUM_TRACKS];
    float   knobs[ST_NUM_KNOBS];

    uint8_t bar_mark[ST_MAX_BARS];
    uint8_t drums[ST_MAX_BARS][ST_MAX_STEPS][ST_DRUM_LANES];

    uint16_t   note_count[ST_MEL_TRACKS];
    StudioNote notes[ST_MEL_TRACKS][ST_MAX_NOTES];
} StudioSong;

static inline int st_bar_steps(const StudioSong *s, int bar)
{
    if (bar >= 0 && bar < ST_MAX_BARS && s->bar_steps[bar] >= 6 && s->bar_steps[bar] <= ST_MAX_STEPS)
        return (int)s->bar_steps[bar];
    return st_clampi((int)s->steps_per_bar, 6, ST_MAX_STEPS);
}

static inline float st_bar_bpm(const StudioSong *s, int bar)
{
    if (bar >= 0 && bar < ST_MAX_BARS && s->bar_bpm[bar] >= 40.0f && s->bar_bpm[bar] <= 260.0f)
        return s->bar_bpm[bar];
    return st_clampf(s->bpm, 50.0f, 240.0f);
}

static inline void st_copy_str(char *dst, const char *src, size_t cap)
{
    size_t i = 0;
    if (cap == 0) return;
    while (src && src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static inline int st_song_add_note(StudioSong *s, int mel_idx, int bar, int step, int len, int midi, int vel)
{
    if (mel_idx < 0 || mel_idx >= ST_MEL_TRACKS) return -1;
    if (bar < 0 || bar >= ST_MAX_BARS || step < 0 || step >= ST_MAX_STEPS) return -1;
    if (midi < 24 || midi > 100) return -1;
    if (len < 1) len = 1;
    if (len > 32) len = 32;
    if (vel < 1) vel = 1;
    if (vel > 127) vel = 127;

    /* Remplace si une note existe déjà exactement au même (bar, step, midi) */
    uint16_t cnt = s->note_count[mel_idx];
    for (uint16_t i = 0; i < cnt; i++) {
        StudioNote *n = &s->notes[mel_idx][i];
        if (n->bar == (uint8_t)bar && n->step == (uint8_t)step && n->midi == (uint8_t)midi) {
            n->len = (uint8_t)len;
            n->vel = (uint8_t)vel;
            return (int)i;
        }
    }
    if (cnt >= ST_MAX_NOTES) return -1;
    StudioNote *n = &s->notes[mel_idx][cnt];
    n->bar  = (uint8_t)bar;
    n->step = (uint8_t)step;
    n->len  = (uint8_t)len;
    n->midi = (uint8_t)midi;
    n->vel  = (uint8_t)vel;
    s->note_count[mel_idx] = (uint16_t)(cnt + 1);
    return (int)cnt;
}

static inline int st_song_del_note(StudioSong *s, int mel_idx, int bar, int step, int midi)
{
    if (mel_idx < 0 || mel_idx >= ST_MEL_TRACKS) return 0;
    uint16_t cnt = s->note_count[mel_idx];
    for (uint16_t i = 0; i < cnt; i++) {
        StudioNote *n = &s->notes[mel_idx][i];
        if (n->bar == (uint8_t)bar && n->step == (uint8_t)step && n->midi == (uint8_t)midi) {
            s->notes[mel_idx][i] = s->notes[mel_idx][cnt - 1];
            s->note_count[mel_idx] = (uint16_t)(cnt - 1);
            return 1;
        }
    }
    return 0;
}

static inline void st_song_sanitize(StudioSong *s)
{
    s->bpm = st_clampf(s->bpm, 50.0f, 240.0f);
    if (s->steps_per_bar < 6 || s->steps_per_bar > ST_MAX_STEPS) s->steps_per_bar = 14;
    if (s->bars < 1) s->bars = 1;
    if (s->bars > ST_MAX_BARS) s->bars = ST_MAX_BARS;
    if (s->loop_start >= s->bars) s->loop_start = 0;
    if (s->loop_end <= s->loop_start || s->loop_end > s->bars) s->loop_end = s->bars;
    s->key_root %= 12;
    s->key_minor = s->key_minor ? 1 : 0;
    for (int t = 0; t < ST_NUM_TRACKS; t++) {
        s->vol[t] = st_clampf(s->vol[t], 0.0f, 1.5f);
        s->pan[t] = st_clampf(s->pan[t], -1.0f, 1.0f);
        s->mute[t] = s->mute[t] ? 1 : 0;
        s->solo[t] = s->solo[t] ? 1 : 0;
    }
    for (int k = 0; k < ST_NUM_KNOBS; k++) s->knobs[k] = st_clampf(s->knobs[k], 0.0f, 1.0f);
    for (int b = 0; b < ST_MAX_BARS; b++) {
        if (s->bar_mark[b] > 2) s->bar_mark[b] = 0;
        if (s->bar_steps[b] != 0 && (s->bar_steps[b] < 6 || s->bar_steps[b] > ST_MAX_STEPS))
            s->bar_steps[b] = 0;
        if (s->bar_bpm[b] != 0.0f) s->bar_bpm[b] = st_clampf(s->bar_bpm[b], 50.0f, 240.0f);
    }
    for (int m = 0; m < ST_MEL_TRACKS; m++) {
        if (s->note_count[m] > ST_MAX_NOTES) s->note_count[m] = ST_MAX_NOTES;
    }
}

/* Session initiale inspirée de Labyrinthe (8 mesures en si mineur 7/8, 168 BPM) */
static inline void st_song_init_default(StudioSong *s)
{
    st_memset(s, 0, sizeof(*s));
    s->rev = 1;
    st_copy_str(s->title, "Labyrinthe Live (7/8 Bm)", sizeof(s->title));
    st_copy_str(s->feedback, "Pret ! Touche PLAY et sculpte en direct.", sizeof(s->feedback));

    s->bpm = 168.0f;
    s->steps_per_bar = 14; /* 7/8 = 4+4+6 */
    s->bars = 8;
    s->loop_start = 0;
    s->loop_end = 8;
    s->key_root = 11;  /* B */
    s->key_minor = 1;  /* minor */

    s->vol[TRK_DRUMS]   = 0.96f; s->pan[TRK_DRUMS]   =  0.00f;
    s->vol[TRK_PIANO]   = 0.92f; s->pan[TRK_PIANO]   =  0.14f;
    s->vol[TRK_STRINGS] = 0.78f; s->pan[TRK_STRINGS] = -0.18f;
    s->vol[TRK_POLY]    = 0.64f; s->pan[TRK_POLY]    =  0.00f;
    s->vol[TRK_LEAD]    = 0.84f; s->pan[TRK_LEAD]    = -0.08f;
    s->vol[TRK_BASS]    = 0.86f; s->pan[TRK_BASS]    =  0.00f;

    s->knobs[KNOB_SNARE_TIGHT] = 0.25f;
    s->knobs[KNOB_PIANO_FELT]  = 0.16f;
    s->knobs[KNOB_STR_WARMTH]  = 0.58f;
    s->knobs[KNOB_POLY_CUT]    = 0.48f;
    s->knobs[KNOB_LEAD_WARMTH] = 0.65f;
    s->knobs[KNOB_BASS_BITE]   = 0.62f;
    s->knobs[KNOB_ROOM_MIX]    = 0.30f;
    s->knobs[KNOB_REVERB_MIX]  = 0.28f;

    /* Accords Bm9 -> Gmaj7#11 -> Em9 -> F#7 -> Bm11 -> Dmaj9/A -> C#m7b5 -> F#7b9 */
    static const uint8_t ch[8][4] = {
        { 47, 54, 57, 61 }, { 43, 50, 54, 61 }, { 40, 47, 50, 54 }, { 42, 49, 52, 58 },
        { 47, 54, 57, 64 }, { 45, 50, 54, 61 }, { 49, 55, 59, 64 }, { 42, 49, 55, 58 },
    };
    static const uint8_t roots[8] = { 35, 31, 40, 42, 35, 33, 37, 42 };

    /* Batterie acoustique 7/8 vivante sur 8 mesures */
    for (int b = 0; b < 8; b++) {
        int m4 = b & 3;
        s->drums[b][0][DL_KICK] = 3;
        s->drums[b][m4 == 1 ? 3 : (m4 == 2 ? 5 : 6)][DL_KICK] = 2;
        s->drums[b][8][DL_KICK] = 3;
        if (m4 == 1 || m4 == 3) s->drums[b][13][DL_KICK] = 2;

        s->drums[b][4][DL_SNARE]  = 3;
        s->drums[b][10][DL_SNARE] = 3;
        s->drums[b][2][DL_GHOST]  = 1;
        s->drums[b][7][DL_GHOST]  = 2;
        s->drums[b][9][DL_GHOST]  = 1;
        s->drums[b][12][DL_GHOST] = 1;

        for (int st = 0; st < 14; st++) {
            if (st % 2 == 0 || st == 7 || st == 11) {
                if (st == 12 && (b & 1)) s->drums[b][st][DL_OH] = 2;
                else if (st == 0 || st == 4 || st == 8) s->drums[b][st][DL_RIDE] = 2;
                else s->drums[b][st][DL_CH] = (st % 4 == 0) ? 2 : 1;
            }
        }
        if (m4 == 2) s->drums[b][11][DL_TOM] = 2;
        if (b == 3)  s->drums[b][11][DL_ROLL] = 2;
        if (b == 7) { s->drums[b][10][DL_ROLL] = 3; s->drums[b][12][DL_ROLL] = 3; }
    }

    /* Piano : thème principal sur mesures 0..3, ponctuations sur 4..7 */
    static const uint8_t pmel[][5] = {
        {0, 0, 2, 66, 92}, {0, 2, 5, 74, 118}, {0, 7, 3, 73, 105}, {0, 10, 4, 71, 100},
        {1, 0, 3, 69, 102}, {1, 3, 5, 78, 122}, {1, 8, 3, 76, 110}, {1, 11, 3, 74, 102},
        {2, 2, 2, 71, 104}, {2, 4, 4, 79, 120}, {2, 8, 3, 78, 108}, {2, 11, 3, 74, 100},
        {3, 0, 5, 73, 112}, {3, 5, 4, 70, 108}, {3, 9, 2, 71, 102}, {3, 11, 3, 73, 106},
        {4, 0, 2, 74, 108}, {4, 2, 5, 81, 124}, {4, 7, 2, 79, 114}, {4, 9, 2, 78, 110}, {4, 11, 3, 76, 106},
        {5, 0, 4, 78, 116}, {5, 4, 4, 76, 108}, {5, 8, 3, 74, 104}, {5, 11, 3, 71, 98},
        {6, 0, 4, 79, 116}, {6, 4, 4, 76, 110}, {6, 8, 3, 71, 102}, {6, 11, 3, 73, 106},
        {7, 0, 4, 74, 110}, {7, 4, 4, 73, 108}, {7, 8, 6, 70, 112},
    };
    for (size_t i = 0; i < sizeof(pmel) / sizeof(pmel[0]); i++)
        st_song_add_note(s, TRK_PIANO - 1, pmel[i][0], pmel[i][1], pmel[i][2], pmel[i][3], pmel[i][4]);

    /* Cordes de chambre : nappes harmoniques expressives sur mesures 4..7 */
    for (int b = 4; b < 8; b++) {
        for (int k = 0; k < 4; k++)
            st_song_add_note(s, TRK_STRINGS - 1, b, 0, 14, ch[b][k], 84);
    }

    /* Poly Juno BBD : accords doux sur les 8 mesures */
    for (int b = 0; b < 8; b++) {
        for (int k = 0; k < 4; k++)
            st_song_add_note(s, TRK_POLY - 1, b, 0, 13, ch[b][k], 76);
    }

    /* Lead modulaire liquide : répond sur mesures 4..7 */
    static const uint8_t lmel[][5] = {
        {4, 0, 2, 74, 106}, {4, 2, 4, 78, 118}, {4, 6, 2, 76, 104}, {4, 8, 3, 74, 110}, {4, 11, 3, 73, 104},
        {5, 0, 4, 81, 118}, {5, 4, 4, 78, 110}, {5, 8, 3, 76, 106}, {5, 11, 3, 74, 102},
        {6, 0, 4, 79, 116}, {6, 4, 4, 76, 110}, {6, 8, 3, 71, 102}, {6, 11, 3, 73, 108},
        {7, 0, 4, 78, 112}, {7, 4, 4, 76, 108}, {7, 8, 6, 73, 112},
    };
    for (size_t i = 0; i < sizeof(lmel) / sizeof(lmel[0]); i++)
        st_song_add_note(s, TRK_LEAD - 1, lmel[i][0], lmel[i][1], lmel[i][2], lmel[i][3], lmel[i][4]);

    /* Basse profonde sur les 8 mesures */
    for (int b = 0; b < 8; b++) {
        int r = roots[b], nr = roots[(b + 1) & 7];
        st_song_add_note(s, TRK_BASS - 1, b, 0,  6, r,      118);
        st_song_add_note(s, TRK_BASS - 1, b, 6,  2, r + 7,  102);
        st_song_add_note(s, TRK_BASS - 1, b, 8,  4, r + 12, 110);
        st_song_add_note(s, TRK_BASS - 1, b, 12, 2, nr,     106);
    }
}

#endif /* STUDIO_MODEL_H */
