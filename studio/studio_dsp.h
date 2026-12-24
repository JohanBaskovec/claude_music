#ifndef STUDIO_DSP_H
#define STUDIO_DSP_H

/*
 * studio_dsp.h — Moteur de synthèse temps réel 100 % C pur, identique entre :
 *   - studio.wasm (Web Audio AudioWorklet en direct sur Android/Desktop)
 *   - bin/studio  (export WAV 16 bits natif côté serveur)
 *
 * Zéro allocation dynamique, zéro sample externe, zéro dépendance libc.
 * Timbres inspirés directement de Labyrinthe (batterie acoustique/breakcore,
 * piano inharmonique, cordes de chambre, poly Juno BBD, lead liquide, basse profonde).
 */

#include "studio_model.h"

#define ST_MAX_DRUM_V   20
#define ST_MAX_PIANO_V  16
#define ST_MAX_STR_V    12
#define ST_MAX_POLY_V   12
#define ST_MAX_LEAD_V    6
#define ST_MAX_BASS_V    4

#define ST_ROOM_LEN   2048
#define ST_CHOR_LEN   2048
#define ST_LDEL_LEN   8192
#define ST_REV_COMBS     4
#define ST_REV_APS       2

/* PRNG rapide déterministe xorshift32 */
static inline float st_rnd(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

typedef struct { float lp, bp; } StSVF;

static inline void st_svf_tick(StSVF *f, float in, float cut, float q_damp, float sr, float *lp, float *bp, float *hp)
{
    float fc = st_clampf(cut, 25.0f, sr * 0.40f);
    float g = 2.0f * st_sinf(ST_PI * fc / sr);
    if (g > 0.85f) g = 0.85f;
    float damp = st_clampf(1.0f - q_damp, 0.08f, 1.0f);
    float h = in - f->lp - damp * f->bp;
    f->bp += g * h;
    f->lp += g * f->bp;
    if (lp) *lp = f->lp;
    if (bp) *bp = f->bp;
    if (hp) *hp = h;
}

typedef struct { float s1, s2, s3, s4; } StLadder;

static inline float st_ladder_tick(StLadder *f, float in, float cut, float res, float sr)
{
    float fc = st_clampf(cut, 40.0f, sr * 0.34f);
    float g = st_tanf(ST_PI * fc / (2.0f * sr));
    float k = res * 3.55f;
    float out = 0.0f;
    for (int os = 0; os < 2; os++) {
        float u = st_tanhf(in - k * (f->s4 - 0.25f * in));
        f->s1 += g * (st_tanhf(u)     - st_tanhf(f->s1));
        f->s2 += g * (st_tanhf(f->s1) - st_tanhf(f->s2));
        f->s3 += g * (st_tanhf(f->s2) - st_tanhf(f->s3));
        f->s4 += g * (st_tanhf(f->s3) - st_tanhf(f->s4));
        out += f->s4 * 0.5f;
    }
    return out;
}

static inline float st_poly_blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float st_saw(float *ph, float f, float sr)
{
    float dt = f / sr;
    float p = *ph;
    float y = 2.0f * p - 1.0f - st_poly_blep(p, dt);
    p += dt;
    if (p >= 1.0f) p -= 1.0f;
    *ph = p;
    return y;
}

static inline float st_pulse(float *ph, float f, float pw, float sr)
{
    float dt = f / sr;
    float p = *ph;
    float y = (p < pw ? 1.0f : -1.0f) + st_poly_blep(p, dt) - st_poly_blep(p >= pw ? p - pw : p - pw + 1.0f, dt);
    p += dt;
    if (p >= 1.0f) p -= 1.0f;
    *ph = p;
    return y;
}

static inline float st_tri(float *ph, float f, float sr)
{
    float p = *ph;
    float y = 4.0f * st_fabsf(p - 0.5f) - 1.0f;
    p += f / sr;
    if (p >= 1.0f) p -= 1.0f;
    *ph = p;
    return y;
}

/* ==================== VOIX TEMPS RÉEL ==================== */

typedef struct {
    int active;
    int kind;        /* DL_KICK..DL_TOM */
    float t, dur;
    float vel, pan, tune, tight;
    float p1, p2, ph[8], pb1, pb2, prev_m;
    StSVF f1, f2, f3, f4;
} StDrumVoice;

typedef struct {
    int active;
    float t, hold, total;
    float vel, pan, felt, inv_norm;
    int n_part;
    float cr1[10], ci1[10], dr1[10], di1[10];
    float cr2[10], ci2[10], dr2[10], di2[10];
    float amp[10], df[10], ds[10];
    StSVF f_ham, f_knock;
} StPianoVoice;

typedef struct {
    int active;
    float t, hold, total;
    float vel, pan, midi, hi_tame, cut_ceil;
    float ph[4];
    StSVF lp1[4], lp2[4], ros;
} StStringVoice;

typedef struct {
    int active;
    float t, hold, total;
    float vel, pan, f0, drift;
    float p1, p2, psub;
    StLadder flt;
} StPolyVoice;

typedef struct {
    int active;
    float t, hold, total;
    float vel, pan, midi, hi_tame, drift;
    float p1, p2, pm;
    StLadder flt;
    StSVF f_air;
} StLeadVoice;

typedef struct {
    int active;
    float t, hold, total;
    float vel, f0;
    float ps, p1, p2;
    StLadder flt;
} StBassVoice;

/* File d'attente pour roulements 1/32–1/64 sans bloquer le séquenceur */
typedef struct {
    int active;
    int delay_samples;
    int kind;
    float vel, tune, tight, pan;
} StPendDrum;

/* Réverbe stéréo Schroeder légère */
typedef struct {
    float cbuf_l[ST_REV_COMBS][1800];
    float cbuf_r[ST_REV_COMBS][1800];
    int   cpos_l[ST_REV_COMBS], cpos_r[ST_REV_COMBS];
    float clp_l[ST_REV_COMBS],  clp_r[ST_REV_COMBS];
    float abuf_l[ST_REV_APS][600];
    float abuf_r[ST_REV_APS][600];
    int   apos_l[ST_REV_APS], apos_r[ST_REV_APS];
} StReverb;

typedef struct {
    float sr;
    uint32_t rng;
    int playing;

    /* Position séquenceur */
    int cur_bar;
    int cur_step;
    double step_phase; /* en échantillons dans le step courant */

    /* Compteur temps chorus/delay */
    uint64_t sample_idx;

    /* Voix actives */
    StDrumVoice   drums[ST_MAX_DRUM_V];
    StPianoVoice  piano[ST_MAX_PIANO_V];
    StStringVoice strings[ST_MAX_STR_V];
    StPolyVoice   poly[ST_MAX_POLY_V];
    StLeadVoice   lead[ST_MAX_LEAD_V];
    StBassVoice   bass[ST_MAX_BASS_V];
    StPendDrum    pend[32];

    /* Bus & FX temps réel */
    float room_l[ST_ROOM_LEN], room_r[ST_ROOM_LEN];
    int   room_pos;
    StSVF room_lp_l, room_lp_r;
    float drum_comp_env;

    float chor_l[ST_CHOR_LEN], chor_r[ST_CHOR_LEN];
    int   chor_pos;

    float ldel_l[ST_LDEL_LEN], ldel_r[ST_LDEL_LEN];
    int   ldel_pos;
    StSVF ldel_lp_l, ldel_lp_r;

    float bass_duck;
    StReverb rev;

    /* VU mètres temps réel */
    float vu_l, vu_r;
} StudioEngine;

static inline void st_engine_init(StudioEngine *e, float sr)
{
    st_memset(e, 0, sizeof(*e));
    e->sr = (sr >= 8000.0f && sr <= 192000.0f) ? sr : 44100.0f;
    e->rng = 0x51A7C0DEu;
}

static inline void st_engine_stop(StudioEngine *e)
{
    e->playing = 0;
    e->step_phase = 0.0;
}

/* ==================== DÉCLENCHEMENT DES VOIX ==================== */

static inline void st_trig_drum(StudioEngine *e, int kind, float vel, float tune, float tight, float pan)
{
    /* Trouve slot libre ou le plus vieux */
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_DRUM_V; i++) {
        if (!e->drums[i].active) { slot = i; break; }
        if (e->drums[i].t > oldest) { oldest = e->drums[i].t; slot = i; }
    }
    StDrumVoice *v = &e->drums[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->kind = kind;
    v->vel = vel;
    v->tune = tune;
    v->tight = tight;
    v->pan = pan;
    if (kind == DL_KICK) {
        v->dur = 0.25f;
        if (vel > 0.55f) e->bass_duck = 0.48f;
    } else if (kind == DL_SNARE || kind == DL_GHOST) {
        v->dur = 0.21f - 0.08f * tight;
    } else if (kind == DL_CH) {
        v->dur = 0.055f;
    } else if (kind == DL_OH) {
        v->dur = 0.24f;
    } else if (kind == DL_RIDE) {
        v->dur = 0.36f;
    } else {
        v->dur = 0.26f;
    }
}

static inline void st_schedule_drum(StudioEngine *e, int delay_samp, int kind, float vel, float tune, float tight, float pan)
{
    for (int i = 0; i < 32; i++) {
        if (!e->pend[i].active) {
            e->pend[i].active = 1;
            e->pend[i].delay_samples = delay_samp;
            e->pend[i].kind = kind;
            e->pend[i].vel = vel;
            e->pend[i].tune = tune;
            e->pend[i].tight = tight;
            e->pend[i].pan = pan;
            return;
        }
    }
}

static inline void st_trig_piano(StudioEngine *e, int midi, float hold_sec, float vel, float pan, float felt)
{
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_PIANO_V; i++) {
        if (!e->piano[i].active) { slot = i; break; }
        if (e->piano[i].t > oldest) { oldest = e->piano[i].t; slot = i; }
    }
    StPianoVoice *v = &e->piano[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->hold = hold_sec;
    float nat_rel = 0.95f + 1.8f * st_expf(-(float)(midi - 36) / 28.0f);
    v->total = hold_sec + st_fminf(nat_rel, 1.8f);
    v->vel = vel;
    v->pan = pan;
    v->felt = felt;

    float f0 = st_mtof((float)midi);
    float B = 0.000045f * st_powf(2.0f, (float)(midi - 48) / 14.0f);
    if (B > 0.004f) B = 0.004f;
    float bright_slope = 0.90f + 1.35f * (1.0f - vel) + 1.25f * felt;
    float reg_speed = st_powf(2.0f, (float)(midi - 52) / 26.0f);

    float norm = 0.0f;
    int np = 0;
    for (int h = 1; h <= 10; h++) {
        float fn = f0 * (float)h * st_sqrtf(1.0f + B * (float)(h * h));
        if (fn > e->sr * 0.38f) break;
        float w1 = ST_TAU * fn / e->sr;
        float det = 1.0f + (0.00058f + 0.00016f * (float)(midi % 5)) * ((h & 1) ? 1.0f : -0.8f);
        float w2 = ST_TAU * (fn * det) / e->sr;
        v->dr1[np] = st_cosf(w1); v->di1[np] = st_sinf(w1);
        v->dr2[np] = st_cosf(w2); v->di2[np] = st_sinf(w2);
        float p0 = (float)h * 0.61f + (float)midi * 0.37f;
        v->cr1[np] = st_cosf(p0); v->ci1[np] = st_sinf(p0);
        v->cr2[np] = st_cosf(p0 + 0.18f); v->ci2[np] = st_sinf(p0 + 0.18f);

        float comb = 0.25f + 0.75f * st_fabsf(st_sinf(ST_PI * (float)h / 7.4f));
        float spec = comb / st_powf((float)h, bright_slope);
        if (h == 1 && midi < 48) spec *= 0.74f;
        if (h == 2 && midi < 54) spec *= 1.22f;
        v->amp[np] = spec;
        v->df[np] = (2.6f + 0.062f * (float)(h * h)) * reg_speed;
        v->ds[np] = (0.58f + 0.22f * (float)h) * reg_speed;
        norm += spec;
        np++;
    }
    v->n_part = np;
    v->inv_norm = norm > 0.01f ? (1.12f / st_sqrtf(norm)) : 1.0f;
}

static inline void st_trig_strings(StudioEngine *e, int midi, float hold_sec, float vel, float pan, float warmth)
{
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_STR_V; i++) {
        if (!e->strings[i].active) { slot = i; break; }
        if (e->strings[i].t > oldest) { oldest = e->strings[i].t; slot = i; }
    }
    StStringVoice *v = &e->strings[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->hold = hold_sec;
    v->total = hold_sec + 0.65f;
    v->vel = vel;
    v->pan = pan;
    v->midi = (float)midi;
    float hi_ex = (midi > 74) ? (float)(midi - 74) : 0.0f;
    v->hi_tame = 1.0f / (1.0f + 0.045f * hi_ex);
    v->cut_ceil = st_clampf(2200.0f + 3200.0f * warmth - 160.0f * hi_ex, 1600.0f, 5200.0f);
    v->ph[0] = 0.07f; v->ph[1] = 0.31f; v->ph[2] = 0.59f; v->ph[3] = 0.83f;
}

static inline void st_trig_poly(StudioEngine *e, int midi, float hold_sec, float vel, float pan)
{
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_POLY_V; i++) {
        if (!e->poly[i].active) { slot = i; break; }
        if (e->poly[i].t > oldest) { oldest = e->poly[i].t; slot = i; }
    }
    StPolyVoice *v = &e->poly[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->hold = hold_sec;
    v->total = hold_sec + 0.72f;
    v->vel = vel;
    v->pan = pan;
    v->f0 = st_mtof((float)midi);
    v->p1 = 0.07f; v->p2 = 0.43f; v->psub = 0.19f;
}

static inline void st_trig_lead(StudioEngine *e, int midi, float hold_sec, float vel, float pan)
{
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_LEAD_V; i++) {
        if (!e->lead[i].active) { slot = i; break; }
        if (e->lead[i].t > oldest) { oldest = e->lead[i].t; slot = i; }
    }
    StLeadVoice *v = &e->lead[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->hold = hold_sec;
    v->total = hold_sec + 0.45f;
    v->vel = vel;
    v->pan = pan;
    v->midi = (float)midi;
    v->hi_tame = (midi > 76) ? (1.0f / (1.0f + 0.04f * (float)(midi - 76))) : 1.0f;
    v->p2 = 0.33f;
}

static inline void st_trig_bass(StudioEngine *e, int midi, float hold_sec, float vel)
{
    /* Monophonique/duophonique doux : coupe proprement les basses anciennes */
    int slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < ST_MAX_BASS_V; i++) {
        if (!e->bass[i].active) { slot = i; break; }
        if (e->bass[i].t > oldest) { oldest = e->bass[i].t; slot = i; }
    }
    StBassVoice *v = &e->bass[slot];
    st_memset(v, 0, sizeof(*v));
    v->active = 1;
    v->hold = hold_sec;
    v->total = hold_sec + 0.09f;
    v->vel = vel;
    v->f0 = st_mtof((float)midi);
    v->p2 = 0.37f;
}

/* Déclenche tous les événements d'un step donné de la StudioSong */
static inline void st_trigger_step(StudioEngine *e, const StudioSong *s, int bar, int step, float step_sec)
{
    int any_solo = 0;
    for (int t = 0; t < ST_NUM_TRACKS; t++) if (s->solo[t]) any_solo = 1;

    int audible[ST_NUM_TRACKS];
    for (int t = 0; t < ST_NUM_TRACKS; t++) {
        audible[t] = any_solo ? (s->solo[t] != 0) : (s->mute[t] == 0);
    }

    static const float vel_map[4] = { 0.0f, 0.40f, 0.76f, 1.00f };
    float sn_tight = s->knobs[KNOB_SNARE_TIGHT];

    if (audible[TRK_DRUMS]) {
        for (int ln = 0; ln < ST_DRUM_LANES; ln++) {
            uint8_t lv = s->drums[bar][step][ln];
            if (!lv || lv > 3) continue;
            float vel = vel_map[lv];
            if (ln == DL_KICK)       st_trig_drum(e, DL_KICK,  vel, 48.0f, 0.0f, 0.0f);
            else if (ln == DL_SNARE) st_trig_drum(e, DL_SNARE, vel, 196.0f, sn_tight, (step & 2) ? 0.05f : -0.05f);
            else if (ln == DL_GHOST) st_trig_drum(e, DL_GHOST, vel * 0.45f, 222.0f, st_fminf(0.85f, sn_tight + 0.45f), (step & 1) ? 0.20f : -0.18f);
            else if (ln == DL_CH)    st_trig_drum(e, DL_CH,    vel * 0.72f, 4650.0f, 0.0f, 0.24f);
            else if (ln == DL_OH)    st_trig_drum(e, DL_OH,    vel * 0.76f, 4150.0f, 0.0f, 0.26f);
            else if (ln == DL_RIDE)  st_trig_drum(e, DL_RIDE,  vel * 0.78f, 3200.0f, 0.0f, 0.28f);
            else if (ln == DL_TOM)   st_trig_drum(e, DL_TOM,   vel * 0.88f, 128.0f + 16.0f * (float)(bar % 3), 0.0f, (step & 1) ? -0.34f : 0.34f);
            else if (ln == DL_ROLL) {
                /* Roulement breakcore 1/32–1/64 en 3 ou 4 coups serrés ! */
                int cnt = (lv == 3) ? 4 : 3;
                int step_samps = (int)(step_sec * e->sr);
                for (int r = 0; r < cnt; r++) {
                    float frac = (float)r / (float)cnt;
                    float rv = vel * (0.55f + 0.45f * frac);
                    float rf = 196.0f + 56.0f * frac;
                    float rp = -0.48f + 0.96f * frac;
                    if (r == 0) st_trig_drum(e, DL_SNARE, rv, rf, st_fminf(0.85f, sn_tight + 0.35f), rp);
                    else st_schedule_drum(e, (int)(frac * (float)step_samps), DL_SNARE, rv, rf, st_fminf(0.85f, sn_tight + 0.35f), rp);
                }
            }
        }
    }

    for (int m = 0; m < ST_MEL_TRACKS; m++) {
        int trk = m + 1;
        if (!audible[trk]) continue;
        uint16_t cnt = s->note_count[m];
        for (uint16_t i = 0; i < cnt; i++) {
            const StudioNote *n = &s->notes[m][i];
            if (n->bar == (uint8_t)bar && n->step == (uint8_t)step) {
                float vel = (float)n->vel * (1.0f / 127.0f);
                float hold = (float)n->len * step_sec * 0.96f;
                float pan = s->pan[trk];
                if (trk == TRK_PIANO) {
                    st_trig_piano(e, n->midi, hold * 1.15f, vel, pan, s->knobs[KNOB_PIANO_FELT]);
                } else if (trk == TRK_STRINGS) {
                    float spread = ((float)(i % 4) - 1.5f) * 0.24f;
                    st_trig_strings(e, n->midi, hold, vel, st_clampf(pan + spread, -0.85f, 0.85f), s->knobs[KNOB_STR_WARMTH]);
                } else if (trk == TRK_POLY) {
                    float spread = ((float)(i % 4) - 1.5f) * 0.28f;
                    st_trig_poly(e, n->midi, hold, vel, st_clampf(pan + spread, -0.85f, 0.85f));
                } else if (trk == TRK_LEAD) {
                    st_trig_lead(e, n->midi, hold, vel, pan);
                } else if (trk == TRK_BASS) {
                    st_trig_bass(e, n->midi, hold, vel);
                }
            }
        }
    }
}

/* ==================== RENDU AUDIO ÉCHANTILLON PAR ÉCHANTILLON ==================== */

static inline void st_engine_process(StudioEngine *e, const StudioSong *s, float *out_l, float *out_r, int nframes)
{
    static const int rev_cl[ST_REV_COMBS] = { 1116, 1356, 1491, 1617 };
    static const int rev_cr[ST_REV_COMBS] = { 1139, 1379, 1514, 1640 };
    static const int rev_al[ST_REV_APS]   = { 225, 556 };
    static const int rev_ar[ST_REV_APS]   = { 248, 579 };
    static const int rm_l[6] = { 142, 277, 439, 683, 941, 1327 };
    static const int rm_r[6] = { 167, 311, 491, 739, 1021, 1453 };
    static const float rm_g[6] = { 0.30f, 0.24f, 0.19f, 0.15f, 0.11f, 0.08f };
    static const float cym_r[8] = { 1.000f, 1.113f, 1.241f, 1.387f, 1.562f, 1.781f, 2.043f, 2.381f };
    static const float str_det[4] = { -0.065f, -0.022f, +0.024f, +0.068f };
    static const float str_vib[4] = { 4.9f, 5.25f, 5.55f, 5.85f };
    static const float str_pan[4] = { -0.30f, -0.10f, +0.10f, +0.30f };

    float sr = e->sr;
    float inv_sr = 1.0f / sr;

    int loop_s = s->loop_start < s->bars ? s->loop_start : 0;
    int loop_e = (s->loop_end > loop_s && s->loop_end <= s->bars) ? s->loop_end : s->bars;

    float poly_cut = 280.0f + 1650.0f * s->knobs[KNOB_POLY_CUT];
    float lead_warm = s->knobs[KNOB_LEAD_WARMTH];
    float bass_bite = s->knobs[KNOB_BASS_BITE];
    float room_mix = s->knobs[KNOB_ROOM_MIX];
    float rev_mix  = s->knobs[KNOB_REVERB_MIX];

    float ga = st_expf(-1.0f / (0.004f * sr));
    float gr = st_expf(-1.0f / (0.055f * sr));
    float duck_dec = st_expf(-1.0f / (0.065f * sr));

    float peak_l = 0.0f, peak_r = 0.0f;

    for (int f = 0; f < nframes; f++) {
        /* 1. Avance du séquenceur avec métrique et BPM propres à chaque mesure ! */
        if (e->playing) {
            if (e->cur_bar < loop_s || e->cur_bar >= loop_e) {
                e->cur_bar = loop_s;
                e->cur_step = 0;
            }
            int spb = st_bar_steps(s, e->cur_bar);
            float step_sec = (60.0f / st_bar_bpm(s, e->cur_bar)) * 0.25f;
            double step_samps = (double)step_sec * (double)sr;

            if (e->step_phase <= 0.0) {
                if (e->cur_step < 0 || e->cur_step >= spb) e->cur_step = 0;
                st_trigger_step(e, s, e->cur_bar, e->cur_step, step_sec);
            }
            e->step_phase += 1.0;
            if (e->step_phase >= step_samps) {
                e->step_phase -= step_samps;
                e->cur_step++;
                if (e->cur_step >= spb) {
                    e->cur_step = 0;
                    e->cur_bar++;
                    if (e->cur_bar >= loop_e) e->cur_bar = loop_s;
                    step_sec = (60.0f / st_bar_bpm(s, e->cur_bar)) * 0.25f;
                }
                st_trigger_step(e, s, e->cur_bar, e->cur_step, step_sec);
            }
        }

        /* Roulements planifiés */
        for (int p = 0; p < 32; p++) {
            if (!e->pend[p].active) continue;
            if (e->pend[p].delay_samples <= 0) {
                st_trig_drum(e, e->pend[p].kind, e->pend[p].vel, e->pend[p].tune, e->pend[p].tight, e->pend[p].pan);
                e->pend[p].active = 0;
            } else {
                e->pend[p].delay_samples--;
            }
        }

        /* 2. Bus BATTERIE */
        float dr_l = 0.0f, dr_r = 0.0f;
        for (int i = 0; i < ST_MAX_DRUM_V; i++) {
            StDrumVoice *v = &e->drums[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->dur) { v->active = 0; continue; }
            float nz = st_rnd(&e->rng);

            if (v->kind == DL_KICK) {
                float freq = v->tune + 148.0f * st_expf(-t * 68.0f) + 105.0f * st_expf(-t * 320.0f);
                float sub = st_sinf(ST_TAU * v->p1) * st_expf(-t * 14.0f);
                float o2  = st_sinf(ST_TAU * v->p2) * st_expf(-t * 42.0f) * 0.22f;
                v->p1 += freq * inv_sr; if (v->p1 >= 1.0f) v->p1 -= 1.0f;
                v->p2 += freq * 1.98f * inv_sr; if (v->p2 >= 1.0f) v->p2 -= 1.0f;
                float b1 = 0.0f, b2 = 0.0f, sub_lp = 0.0f;
                if (t < 0.014f) {
                    st_svf_tick(&v->f1, nz, 3300.0f, 0.35f, sr, 0, &b1, 0);
                    st_svf_tick(&v->f2, nz,  900.0f, 0.40f, sr, 0, &b2, 0);
                    b1 *= st_expf(-t * 460.0f) * 0.72f;
                    b2 *= st_expf(-t * 210.0f) * 0.44f;
                }
                st_svf_tick(&v->f3, sub + o2, 320.0f, 0.15f, sr, &sub_lp, 0, 0);
                float sig = st_tanhf((sub_lp * 1.18f + b1 + b2) * 1.28f) * v->vel * 0.92f;
                if (t < 0.0005f) sig *= t * 2000.0f;
                dr_l += sig; dr_r += sig;
            } else if (v->kind == DL_SNARE || v->kind == DL_GHOST) {
                float freq = v->tune * (1.0f + 0.42f * st_expf(-t * 150.0f));
                float head = st_sinf(ST_TAU * v->p1) * st_expf(-t * (48.0f + 22.0f * v->tight)) * 0.54f
                           + st_sinf(ST_TAU * v->p2) * st_expf(-t * 85.0f) * 0.16f;
                v->p1 += freq * inv_sr; if (v->p1 >= 1.0f) v->p1 -= 1.0f;
                v->p2 += freq * 1.59f * inv_sr; if (v->p2 >= 1.0f) v->p2 -= 1.0f;
                float stk = 0.0f, slap = 0.0f, wlp = 0.0f, wire = 0.0f;
                if (t < 0.008f) {
                    st_svf_tick(&v->f1, nz, 3100.0f, 0.45f, sr, 0, &stk, 0);
                    stk *= st_expf(-t * 600.0f) * 1.32f;
                }
                st_svf_tick(&v->f2, nz, 780.0f, 0.30f, sr, 0, &slap, 0);
                slap *= st_expf(-t * 72.0f) * 0.48f;
                float w_cut = 3000.0f + 7400.0f * st_expf(-t * 28.0f);
                st_svf_tick(&v->f3, nz, w_cut, 0.20f, sr, &wlp, 0, 0);
                st_svf_tick(&v->f4, wlp, 1150.0f, 0.15f, sr, 0, 0, &wire);
                float w_dec = 16.0f + 18.0f * v->tight;
                wire *= st_expf(-t * w_dec) * (1.0f + 0.22f * st_sinf(ST_TAU * 190.0f * t)) * 0.90f;
                float end_f = (v->dur - t < 0.004f) ? (v->dur - t) * 250.0f : 1.0f;
                float sig = st_tanhf((head + stk + slap + wire) * 1.32f) * end_f * v->vel * 0.84f;
                dr_l += sig * st_pan_l(v->pan);
                dr_r += sig * st_pan_r(v->pan);
            } else if (v->kind == DL_TOM) {
                float freq = v->tune * (1.0f + 0.38f * st_expf(-t * 42.0f));
                float body = st_sinf(ST_TAU * v->p1) * st_expf(-t * 14.0f) * 0.80f
                           + st_sinf(ST_TAU * v->p2) * st_expf(-t * 36.0f) * 0.22f;
                v->p1 += freq * inv_sr; if (v->p1 >= 1.0f) v->p1 -= 1.0f;
                v->p2 += freq * 1.59f * inv_sr; if (v->p2 >= 1.0f) v->p2 -= 1.0f;
                float stk = 0.0f;
                if (t < 0.008f) {
                    st_svf_tick(&v->f1, nz, 2200.0f, 0.45f, sr, 0, &stk, 0);
                    stk *= st_expf(-t * 440.0f) * 0.52f;
                }
                float sig = st_tanhf((body + stk) * 1.25f) * v->vel * 0.78f;
                dr_l += sig * st_pan_l(v->pan);
                dr_r += sig * st_pan_r(v->pan);
            } else {
                /* Bronze B20 Hats / Ride */
                float m = 0.0f;
                for (int k = 0; k < 8; k++) {
                    float s0 = st_sinf(ST_TAU * v->ph[k] + 1.15f * v->prev_m);
                    v->prev_m = s0;
                    m += s0 * (1.0f / (1.0f + 0.12f * (float)k));
                    v->ph[k] += (v->tune * cym_r[k]) * inv_sr;
                    if (v->ph[k] >= 1.0f) v->ph[k] -= 1.0f;
                }
                float bell = 0.0f;
                if (v->kind == DL_RIDE) {
                    bell = (st_sinf(ST_TAU * v->pb1) * 0.10f + st_sinf(ST_TAU * v->pb2) * 0.07f) * st_expf(-t * 4.5f);
                    v->pb1 += 2980.0f * inv_sr; if (v->pb1 >= 1.0f) v->pb1 -= 1.0f;
                    v->pb2 += 4370.0f * inv_sr; if (v->pb2 >= 1.0f) v->pb2 -= 1.0f;
                }
                float metal = 0.0f, air = 0.0f, stk = 0.0f;
                st_svf_tick(&v->f1, m * 0.18f, v->kind == DL_RIDE ? 3500.0f : 5600.0f, 0.18f, sr, 0, 0, &metal);
                st_svf_tick(&v->f2, nz,        v->kind == DL_RIDE ? 4800.0f : 7200.0f, 0.15f, sr, 0, 0, &air);
                if (t < 0.009f) {
                    st_svf_tick(&v->f3, nz, v->kind == DL_RIDE ? 4400.0f : 6200.0f, 0.60f, sr, 0, &stk, 0);
                    stk *= st_expf(-t * 420.0f) * (v->kind == DL_RIDE ? 0.90f : 0.42f);
                }
                float dec = (v->kind == DL_CH ? 6.2f : 4.2f) / st_fmaxf(v->dur, 0.03f);
                float env = st_expf(-t * dec);
                if (t < 0.001f) env *= t * 1000.0f;
                float sig = st_tanhf((metal + air * 0.52f + stk + bell) * 1.2f) * env * v->vel * 0.46f;
                dr_l += sig * st_pan_l(v->pan);
                dr_r += sig * st_pan_r(v->pan);
            }
            v->t += inv_sr;
        }

        /* Early room + compresseur bus batterie 4 ms */
        e->room_l[e->room_pos] = dr_l;
        e->room_r[e->room_pos] = dr_r;
        float rml = 0.0f, rmr = 0.0f;
        for (int k = 0; k < 6; k++) {
            float sign = (k & 1) ? -1.0f : 1.0f;
            int il = (e->room_pos - rm_l[k]) & (ST_ROOM_LEN - 1);
            int ir = (e->room_pos - rm_r[k]) & (ST_ROOM_LEN - 1);
            rml += sign * rm_g[k] * (e->room_l[il] * 0.72f + e->room_r[il] * 0.28f);
            rmr += sign * rm_g[k] * (e->room_r[ir] * 0.72f + e->room_l[ir] * 0.28f);
        }
        e->room_pos = (e->room_pos + 1) & (ST_ROOM_LEN - 1);
        float rml_f = 0.0f, rmr_f = 0.0f;
        st_svf_tick(&e->room_lp_l, rml, 5600.0f, 0.15f, sr, &rml_f, 0, 0);
        st_svf_tick(&e->room_lp_r, rmr, 5600.0f, 0.15f, sr, &rmr_f, 0, 0);
        dr_l += rml_f * room_mix;
        dr_r += rmr_f * room_mix;

        float dx = st_fmaxf(st_fabsf(dr_l), st_fabsf(dr_r));
        e->drum_comp_env = (dx > e->drum_comp_env)
            ? (ga * e->drum_comp_env + (1.0f - ga) * dx)
            : (gr * e->drum_comp_env + (1.0f - gr) * dx);
        float dgain = (e->drum_comp_env > 0.36f) ? st_powf(e->drum_comp_env / 0.36f, -0.75f) : 1.0f;
        dr_l = st_tanhf(dr_l * dgain * 1.22f) * 0.94f * s->vol[TRK_DRUMS];
        dr_r = st_tanhf(dr_r * dgain * 1.22f) * 0.94f * s->vol[TRK_DRUMS];

        /* 3. Bus PIANO */
        float pi_l = 0.0f, pi_r = 0.0f;
        for (int i = 0; i < ST_MAX_PIANO_V; i++) {
            StPianoVoice *v = &e->piano[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->total) { v->active = 0; continue; }
            float sum = 0.0f;
            for (int k = 0; k < v->n_part; k++) {
                float r1 = v->cr1[k] * v->dr1[k] - v->ci1[k] * v->di1[k];
                float i1 = v->cr1[k] * v->di1[k] + v->ci1[k] * v->dr1[k];
                v->cr1[k] = r1; v->ci1[k] = i1;
                float r2 = v->cr2[k] * v->dr2[k] - v->ci2[k] * v->di2[k];
                float i2 = v->cr2[k] * v->di2[k] + v->ci2[k] * v->dr2[k];
                v->cr2[k] = r2; v->ci2[k] = i2;
                float ef = st_expf(-t * v->df[k]);
                float es = st_expf(-t * v->ds[k]);
                float sv = (i1 * (0.58f * ef + 0.42f * es) + i2 * (0.42f * ef + 0.58f * es)) * 0.5f;
                sum += sv * v->amp[k];
            }
            sum *= v->inv_norm;
            float atk_t = 0.0022f + 0.0045f * (1.0f - v->vel) + 0.003f * v->felt;
            float atk = (t < atk_t) ? (t / atk_t) : 1.0f;
            float thump = 0.0f;
            if (t < 0.020f) {
                float nz = st_rnd(&e->rng), hlp = 0.0f, kbp = 0.0f;
                st_svf_tick(&v->f_ham,   nz, 1200.0f + 2000.0f * v->vel, 0.25f, sr, &hlp, 0, 0);
                st_svf_tick(&v->f_knock, nz, 280.0f, 0.45f, sr, 0, &kbp, 0);
                thump = (hlp * st_expf(-t * 210.0f) * 0.14f + kbp * st_expf(-t * 140.0f) * 0.20f) * (0.4f + 0.6f * v->vel);
            }
            float damp = (t < v->hold) ? 1.0f : st_expf(-(t - v->hold) * 5.2f);
            float sig = st_tanhf((sum * atk + thump) * 1.15f) * damp * v->vel * 0.54f;
            pi_l += sig * st_pan_l(v->pan);
            pi_r += sig * st_pan_r(v->pan);
            v->t += inv_sr;
        }
        pi_l *= s->vol[TRK_PIANO];
        pi_r *= s->vol[TRK_PIANO];

        /* 4. Bus CORDES DE CHAMBRE */
        float st_l = 0.0f, st_r = 0.0f;
        for (int i = 0; i < ST_MAX_STR_V; i++) {
            StStringVoice *v = &e->strings[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->total) { v->active = 0; continue; }
            float atk = 0.11f;
            float env = (t < atk) ? (t / atk) : ((t < v->hold) ? 1.0f : st_expf(-(t - v->hold) * 4.5f));
            float vib_d = (t > 0.15f ? st_fminf((t - 0.15f) * 3.0f, 1.0f) : 0.0f) * 0.12f;
            float sl = 0.0f, sr_v = 0.0f;
            for (int p = 0; p < 4; p++) {
                float m = v->midi + str_det[p] + vib_d * st_sinf(ST_TAU * str_vib[p] * t + (float)p * 1.5f);
                float freq = st_mtof(m);
                float saw = st_saw(&v->ph[p], freq, sr);
                float cut = st_fminf(freq * (2.0f + 2.0f * env * v->vel) + 460.0f, v->cut_ceil);
                float w1 = 0.0f, w2 = 0.0f;
                st_svf_tick(&v->lp1[p], saw, cut, 0.12f, sr, &w1, 0, 0);
                st_svf_tick(&v->lp2[p], w1,  cut * 1.32f, 0.10f, sr, &w2, 0, 0);
                float az = st_clampf(v->pan + str_pan[p], -1.0f, 1.0f);
                sl   += w2 * st_pan_l(az);
                sr_v += w2 * st_pan_r(az);
            }
            float air = 0.0f;
            st_svf_tick(&v->ros, st_rnd(&e->rng), 2300.0f, 0.30f, sr, 0, &air, 0);
            float g = env * v->vel * v->hi_tame * 0.16f;
            st_l += (sl + air * 0.08f) * g;
            st_r += (sr_v + air * 0.08f) * g;
            v->t += inv_sr;
        }
        st_l *= s->vol[TRK_STRINGS];
        st_r *= s->vol[TRK_STRINGS];

        /* 5. Bus POLY ANALOGIQUE + CHORUS BBD JUNO */
        float po_l = 0.0f, po_r = 0.0f;
        for (int i = 0; i < ST_MAX_POLY_V; i++) {
            StPolyVoice *v = &e->poly[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->total) { v->active = 0; continue; }
            v->drift = v->drift * 0.9994f + st_rnd(&e->rng) * 0.0005f;
            float freq = v->f0 * (1.0f + v->drift * 0.16f);
            float pw = 0.42f + 0.14f * st_sinf(ST_TAU * 0.65f * t + v->f0 * 0.01f);
            float vco = st_saw(&v->p1, freq * 0.9972f, sr) * 0.46f
                      + st_pulse(&v->p2, freq * 1.0029f, pw, sr) * 0.40f
                      + st_tri(&v->psub, freq * 0.5f, sr) * 0.24f;
            float env_a = (t < 0.025f) ? (t * 40.0f) : ((t < v->hold) ? (0.72f + 0.28f * st_expf(-(t - 0.025f) * 3.0f)) : 0.72f * st_expf(-(t - v->hold) * 3.8f));
            float env_f = (t < 0.030f) ? (t * 33.3f) : (0.35f + 0.65f * st_expf(-(t - 0.030f) * 2.5f));
            float cut = poly_cut + 1250.0f * env_f;
            float sig = st_ladder_tick(&v->flt, vco * 0.84f, cut, 0.30f, sr) * env_a * v->vel * 0.42f;
            po_l += sig * st_pan_l(v->pan);
            po_r += sig * st_pan_r(v->pan);
            v->t += inv_sr;
        }
        /* Chorus BBD stéréo */
        e->chor_l[e->chor_pos] = po_l;
        e->chor_r[e->chor_pos] = po_r;
        float ct = (float)(e->sample_idx & 0xFFFFFFu) * inv_sr;
        int cd1 = (int)((6.5f + 2.2f * st_sinf(ST_TAU * 0.42f * ct)) * 0.001f * sr);
        int cd2 = (int)((7.3f + 2.2f * st_cosf(ST_TAU * 0.51f * ct)) * 0.001f * sr);
        float cwl = e->chor_l[(e->chor_pos - cd1) & (ST_CHOR_LEN - 1)];
        float cwr = e->chor_r[(e->chor_pos - cd2) & (ST_CHOR_LEN - 1)];
        e->chor_pos = (e->chor_pos + 1) & (ST_CHOR_LEN - 1);
        po_l = (po_l * 0.78f + cwl * 0.48f) * s->vol[TRK_POLY];
        po_r = (po_r * 0.78f + cwr * 0.48f) * s->vol[TRK_POLY];

        /* 6. Bus LEAD LIQUIDE MODULAIRE + micro-écho stéréo */
        float ld_l = 0.0f, ld_r = 0.0f;
        for (int i = 0; i < ST_MAX_LEAD_V; i++) {
            StLeadVoice *v = &e->lead[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->total) { v->active = 0; continue; }
            v->drift = v->drift * 0.9992f + st_rnd(&e->rng) * 0.0006f;
            float vib = (t > 0.13f ? st_fminf((t - 0.13f) * 3.8f, 1.0f) : 0.0f) * 0.12f * st_sinf(ST_TAU * 5.2f * t);
            float freq = st_mtof(v->midi + vib + v->drift * 0.28f);
            float fm_i = (0.40f + 0.48f * lead_warm) * st_expf(-t * 15.0f) + 0.07f;
            float fmv = st_sinf(ST_TAU * v->p1 + fm_i * st_sinf(ST_TAU * v->pm));
            float body = st_tri(&v->p2, freq * 0.999f, sr) * 0.48f + st_saw(&v->p1, freq * 1.0012f, sr) * 0.25f + fmv * 0.50f;
            v->pm += (freq * 2.001f) * inv_sr;
            if (v->pm >= 1.0f) v->pm -= 1.0f;
            float env = (t < 0.012f) ? (t * 83.3f) : ((t < v->hold) ? (0.72f + 0.28f * st_expf(-(t - 0.012f) * 4.0f)) : 0.72f * st_expf(-(t - v->hold) * 5.5f));
            float grain = 0.0f;
            st_svf_tick(&v->f_air, st_rnd(&e->rng), st_fminf(freq * 2.2f + 760.0f, 5000.0f), 0.42f, sr, 0, &grain, 0);
            grain *= (0.036f + 0.11f * st_expf(-t * 42.0f));
            float cut = st_fminf(520.0f + (1700.0f + 1150.0f * lead_warm) * (0.30f + 0.70f * st_expf(-t * 5.5f)) * env, 3900.0f);
            float flt = st_ladder_tick(&v->flt, (body + grain) * 0.90f, cut, 0.35f, sr);
            float sig = flt * env * v->vel * v->hi_tame * 0.72f;
            ld_l += sig * st_pan_l(v->pan);
            ld_r += sig * st_pan_r(v->pan);
            v->t += inv_sr;
        }
        /* Subtil micro-écho stéréo sur le lead */
        float dl_l = e->ldel_l[(e->ldel_pos - 4800) & (ST_LDEL_LEN - 1)];
        float dl_r = e->ldel_r[(e->ldel_pos - 7200) & (ST_LDEL_LEN - 1)];
        float dfl = 0.0f, dfr = 0.0f;
        st_svf_tick(&e->ldel_lp_l, dl_l, 4200.0f, 0.15f, sr, &dfl, 0, 0);
        st_svf_tick(&e->ldel_lp_r, dl_r, 4200.0f, 0.15f, sr, &dfr, 0, 0);
        e->ldel_l[e->ldel_pos] = ld_l + dfr * 0.28f;
        e->ldel_r[e->ldel_pos] = ld_r + dfl * 0.28f;
        e->ldel_pos = (e->ldel_pos + 1) & (ST_LDEL_LEN - 1);
        ld_l = (ld_l + dfl * 0.26f) * s->vol[TRK_LEAD];
        ld_r = (ld_r + dfr * 0.26f) * s->vol[TRK_LEAD];

        /* 7. Bus BASSE PROFONDE (avec sidechain kick temps réel !) */
        float ba = 0.0f;
        for (int i = 0; i < ST_MAX_BASS_V; i++) {
            StBassVoice *v = &e->bass[i];
            if (!v->active) continue;
            float t = v->t;
            if (t >= v->total) { v->active = 0; continue; }
            float sub = st_sinf(ST_TAU * v->ps) * 0.74f;
            v->ps += v->f0 * inv_sr; if (v->ps >= 1.0f) v->ps -= 1.0f;
            float osc = st_saw(&v->p1, v->f0 * 0.997f, sr) * 0.55f + st_pulse(&v->p2, v->f0 * 1.003f, 0.34f, sr) * 0.45f;
            float env = (t < 0.005f) ? (t * 200.0f) : ((t < v->hold) ? (0.78f + 0.22f * st_expf(-t * 8.0f)) : 0.78f * st_expf(-(t - v->hold) * 28.0f));
            float cut = 140.0f + (400.0f + 1300.0f * bass_bite) * st_expf(-t * 11.0f);
            float mid = st_ladder_tick(&v->flt, osc * 1.12f, cut, 0.42f, sr);
            ba += st_tanhf((sub + mid * (0.58f + 0.42f * bass_bite)) * 1.15f) * env * v->vel * 0.74f;
            v->t += inv_sr;
        }
        e->bass_duck *= duck_dec;
        ba *= (1.0f - e->bass_duck) * s->vol[TRK_BASS];

        /* 8. Réverbe Hall stéréo commune (piano + cordes + poly + lead) */
        float send_l = pi_l * 0.36f + st_l * 0.55f + po_l * 0.42f + ld_l * 0.34f;
        float send_r = pi_r * 0.36f + st_r * 0.55f + po_r * 0.42f + ld_r * 0.34f;
        float rl = 0.0f, rr = 0.0f;
        for (int c = 0; c < ST_REV_COMBS; c++) {
            int pl = e->rev.cpos_l[c], pr = e->rev.cpos_r[c];
            float ol = e->rev.cbuf_l[c][pl];
            float or_v = e->rev.cbuf_r[c][pr];
            e->rev.clp_l[c] = ol * 0.76f + e->rev.clp_l[c] * 0.24f;
            e->rev.clp_r[c] = or_v * 0.76f + e->rev.clp_r[c] * 0.24f;
            e->rev.cbuf_l[c][pl] = send_l + e->rev.clp_l[c] * 0.83f;
            e->rev.cbuf_r[c][pr] = send_r + e->rev.clp_r[c] * 0.83f;
            e->rev.cpos_l[c] = (pl + 1) % rev_cl[c];
            e->rev.cpos_r[c] = (pr + 1) % rev_cr[c];
            rl += ol; rr += or_v;
        }
        rl *= 0.25f; rr *= 0.25f;
        for (int a = 0; a < ST_REV_APS; a++) {
            int pl = e->rev.apos_l[a], pr = e->rev.apos_r[a];
            float bl = e->rev.abuf_l[a][pl], br = e->rev.abuf_r[a][pr];
            e->rev.abuf_l[a][pl] = rl + bl * 0.5f;
            e->rev.abuf_r[a][pr] = rr + br * 0.5f;
            rl = bl - rl * 0.5f;
            rr = br - rr * 0.5f;
            e->rev.apos_l[a] = (pl + 1) % rev_al[a];
            e->rev.apos_r[a] = (pr + 1) % rev_ar[a];
        }

        /* 9. Somme master + limiteur doux analogique */
        float ml = dr_l + pi_l + st_l + po_l + ld_l + ba + rl * rev_mix;
        float mr = dr_r + pi_r + st_r + po_r + ld_r + ba + rr * rev_mix;
        ml = st_tanhf(ml * 0.88f) * 0.94f;
        mr = st_tanhf(mr * 0.88f) * 0.94f;

        out_l[f] = ml;
        out_r[f] = mr;
        if (st_fabsf(ml) > peak_l) peak_l = st_fabsf(ml);
        if (st_fabsf(mr) > peak_r) peak_r = st_fabsf(mr);
        e->sample_idx++;
    }

    e->vu_l = e->vu_l * 0.72f + peak_l * 0.28f;
    e->vu_r = e->vu_r * 0.72f + peak_r * 0.28f;
}

#endif /* STUDIO_DSP_H */
