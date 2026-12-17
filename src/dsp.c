/* dsp.c — buffers, WAV, tempo, oscillateurs, filtres, enveloppes. */
#include "synth.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- Buffers ---------- */

Buffer buf_new(size_t frames)
{
    Buffer b;
    b.len = frames;
    b.l = calloc(frames, sizeof(float));
    b.r = calloc(frames, sizeof(float));
    if (!b.l || !b.r) {
        fprintf(stderr, "buf_new: plus de mémoire (%zu frames)\n", frames);
        exit(1);
    }
    return b;
}

void buf_free(Buffer *b)
{
    free(b->l);
    free(b->r);
    b->l = b->r = NULL;
    b->len = 0;
}

void buf_mix(Buffer *dst, const Buffer *src, float gain)
{
    size_t n = dst->len < src->len ? dst->len : src->len;
    for (size_t i = 0; i < n; i++) {
        dst->l[i] += src->l[i] * gain;
        dst->r[i] += src->r[i] * gain;
    }
}

float buf_peak(const Buffer *b)
{
    float p = 0.0f;
    for (size_t i = 0; i < b->len; i++) {
        float a = fabsf(b->l[i]), c = fabsf(b->r[i]);
        if (a > p) p = a;
        if (c > p) p = c;
    }
    return p;
}

float buf_rms(const Buffer *b)
{
    double acc = 0.0;
    for (size_t i = 0; i < b->len; i++)
        acc += (double)b->l[i] * b->l[i] + (double)b->r[i] * b->r[i];
    return b->len ? (float)sqrt(acc / (2.0 * (double)b->len)) : 0.0f;
}

float pan_l(float pan) { return cosf((pan + 1.0f) * (float)PI / 4.0f); }
float pan_r(float pan) { return sinf((pan + 1.0f) * (float)PI / 4.0f); }

/* ---------- WAV 16 bits stéréo ---------- */

static void put_u32(FILE *f, uint32_t v)
{
    unsigned char c[4] = { v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff };
    fwrite(c, 1, 4, f);
}

static void put_u16(FILE *f, uint16_t v)
{
    unsigned char c[2] = { v & 0xff, (v >> 8) & 0xff };
    fwrite(c, 1, 2, f);
}

static int16_t to_s16(float x)
{
    /* dither TPDF (±1 LSB) pour éviter la distorsion de quantification */
    double v = (double)x * 32767.0 + (rnd() + rnd()) * 0.5;
    if (v > 32767.0) v = 32767.0;
    if (v < -32768.0) v = -32768.0;
    return (int16_t)lrint(v);
}

int wav_write(const char *path, const Buffer *b)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return -1;
    }
    uint32_t data_bytes = (uint32_t)(b->len * 4);
    fwrite("RIFF", 1, 4, f);
    put_u32(f, 36 + data_bytes);
    fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f);
    put_u32(f, 16);
    put_u16(f, 1);          /* PCM */
    put_u16(f, 2);          /* stéréo */
    put_u32(f, SR);
    put_u32(f, SR * 4);     /* octets par seconde */
    put_u16(f, 4);          /* octets par frame */
    put_u16(f, 16);         /* bits par échantillon */
    fwrite("data", 1, 4, f);
    put_u32(f, data_bytes);

    unsigned char chunk[4096 * 4];
    size_t i = 0;
    while (i < b->len) {
        size_t n = b->len - i < 4096 ? b->len - i : 4096;
        for (size_t k = 0; k < n; k++) {
            uint16_t l = (uint16_t)to_s16(b->l[i + k]);
            uint16_t r = (uint16_t)to_s16(b->r[i + k]);
            chunk[k * 4 + 0] = l & 0xff;
            chunk[k * 4 + 1] = l >> 8;
            chunk[k * 4 + 2] = r & 0xff;
            chunk[k * 4 + 3] = r >> 8;
        }
        fwrite(chunk, 4, n, f);
        i += n;
    }
    fclose(f);
    return 0;
}

/* ---------- Tempo ---------- */

static double g_bpm = 120.0;

void set_bpm(double bpm) { g_bpm = bpm; }
double beat_sec(double beats) { return beats * 60.0 / g_bpm; }
size_t beat_frame(double beats)
{
    double f = beat_sec(beats) * SR;
    return f <= 0.0 ? 0 : (size_t)llround(f);
}

/* ---------- Aléatoire (xorshift32, déterministe) ---------- */

static uint32_t g_rng = 0x12345678u;

void rnd_seed(uint32_t seed) { g_rng = seed ? seed : 1u; }

float rnd(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)((double)g_rng / 2147483648.0 - 1.0);
}

double mtof(double midi) { return 440.0 * pow(2.0, (midi - 69.0) / 12.0); }

/* ---------- Oscillateurs ---------- */

static double poly_blep(double t, double dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0;
    }
    if (t > 1.0 - dt) {
        t = (t - 1.0) / dt;
        return t * t + t + t + 1.0;
    }
    return 0.0;
}

static void advance(double *phase, double dt)
{
    *phase += dt;
    if (*phase >= 1.0) *phase -= floor(*phase);
}

float osc_sine(double *phase, double freq)
{
    float v = (float)sin(2.0 * PI * *phase);
    advance(phase, freq / SR);
    return v;
}

float osc_saw(double *phase, double freq)
{
    double dt = freq / SR, t = *phase;
    double v = 2.0 * t - 1.0 - poly_blep(t, dt);
    advance(phase, dt);
    return (float)v;
}

float osc_pulse(double *phase, double freq, double pw)
{
    double dt = freq / SR, t = *phase;
    double v = t < pw ? 1.0 : -1.0;
    v += poly_blep(t, dt);
    v -= poly_blep(fmod(t + 1.0 - pw, 1.0), dt);
    advance(phase, dt);
    return (float)v;
}

float osc_tri(double *phase, double freq)
{
    double t = *phase;
    float v = (float)(t < 0.5 ? 4.0 * t - 1.0 : 3.0 - 4.0 * t);
    advance(phase, freq / SR);
    return v;
}

/* ---------- SVF ---------- */

SVFOut svf(SVF *s, float x, float cutoff_hz, float res)
{
    if (cutoff_hz < 10.0f) cutoff_hz = 10.0f;
    if (cutoff_hz > SR * 0.45f) cutoff_hz = SR * 0.45f;
    if (res < 0.0f) res = 0.0f;
    if (res > 0.98f) res = 0.98f;
    float g = tanf((float)PI * cutoff_hz / SR);
    float k = 2.0f - 2.0f * res;
    float a1 = 1.0f / (1.0f + g * (g + k));
    float a2 = g * a1;
    float a3 = g * a2;
    float v3 = x - s->ic2;
    float v1 = a1 * s->ic1 + a2 * v3;
    float v2 = s->ic2 + a2 * s->ic1 + a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    SVFOut o = { v2, v1, x - k * v1 - v2 };
    return o;
}

/* ---------- ADSR ---------- */

static float ads(double t, double a, double d, double s)
{
    if (t < a) return (float)(t / a);
    if (t < a + d) return (float)(1.0 - (1.0 - s) * (t - a) / d);
    return (float)s;
}

float adsr(double t, double hold, double a, double d, double s, double r)
{
    if (t < 0.0) return 0.0f;
    if (t <= hold) return ads(t, a, d, s);
    double rt = t - hold;
    if (rt >= r) return 0.0f;
    float x = (float)(1.0 - rt / r);
    return ads(hold, a, d, s) * x * x;
}
