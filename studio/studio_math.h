#ifndef STUDIO_MATH_H
#define STUDIO_MATH_H

/*
 * studio_math.h — Mathématiques flottantes autonomes partagées entre :
 *   - cible native Linux (délègue à <math.h>)
 *   - cible wasm32 freestanding (zéro libc, zéro Emscripten !)
 */

#include <stdint.h>
#include <stddef.h>

#define ST_PI  3.14159265358979323846f
#define ST_TAU 6.28318530717958647692f

#ifndef __wasm__

#include <math.h>
#include <string.h>

static inline float st_fabsf(float x) { return fabsf(x); }
static inline float st_sqrtf(float x) { return x > 0.0f ? sqrtf(x) : 0.0f; }
static inline float st_floorf(float x) { return floorf(x); }
static inline float st_sinf(float x) { return sinf(x); }
static inline float st_cosf(float x) { return cosf(x); }
static inline float st_tanf(float x) { return tanf(x); }
static inline float st_expf(float x) { return expf(x); }
static inline float st_powf(float a, float b) { return powf(a, b); }
static inline float st_tanhf(float x) { return tanhf(x); }
static inline float st_fmaxf(float a, float b) { return a > b ? a : b; }
static inline float st_fminf(float a, float b) { return a < b ? a : b; }
static inline void *st_memset(void *d, int v, size_t n) { return memset(d, v, n); }
static inline void *st_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
static inline size_t st_strlen(const char *s) { return strlen(s); }

#else /* __wasm__ freestanding */

static inline float st_fabsf(float x) { return x < 0.0f ? -x : x; }
static inline float st_fmaxf(float a, float b) { return a > b ? a : b; }
static inline float st_fminf(float a, float b) { return a < b ? a : b; }
static inline float st_sqrtf(float x) { return x > 0.0f ? __builtin_sqrtf(x) : 0.0f; }
static inline float st_floorf(float x) { return __builtin_floorf(x); }

void *memset(void *d, int v, size_t n)
{
    unsigned char *p = (unsigned char *)d;
    for (size_t i = 0; i < n; i++) p[i] = (unsigned char)v;
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *dst = (unsigned char *)d;
    const unsigned char *src = (const unsigned char *)s;
    for (size_t i = 0; i < n; i++) dst[i] = src[i];
    return d;
}

static inline void *st_memset(void *d, int v, size_t n) { return memset(d, v, n); }
static inline void *st_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }

static inline size_t st_strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

/* Minimax sin/cos sur [-pi, pi] — précision < 1e-6 */
static inline float st_sinf(float x)
{
    /* Réduction de plage à [-pi, pi] */
    float k = st_floorf((x + ST_PI) * (1.0f / ST_TAU));
    x -= k * ST_TAU;
    if (x > 1.57079632679f) x = ST_PI - x;
    else if (x < -1.57079632679f) x = -ST_PI - x;
    float x2 = x * x;
    return x * (1.0f + x2 * (-0.16666667f + x2 * (0.0083333310f + x2 * (-0.0001984090f + x2 * 0.0000027526f))));
}

static inline float st_cosf(float x)
{
    return st_sinf(x + 1.57079632679f);
}

static inline float st_tanf(float x)
{
    float c = st_cosf(x);
    if (st_fabsf(c) < 1e-6f) c = c < 0.0f ? -1e-6f : 1e-6f;
    return st_sinf(x) / c;
}

/* exp2f(x) précis par décomposition entier + polynôme degré 5 sur [0, 1] */
static inline float st_exp2f(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 127.0f) x = 127.0f;
    float fi = st_floorf(x);
    int i = (int)fi;
    float f = x - fi;
    float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    union { uint32_t u; float f; } u;
    u.u = (uint32_t)(i + 127) << 23;
    return u.f * p;
}

static inline float st_expf(float x)
{
    return st_exp2f(x * 1.4426950408889634f);
}

/* log2f(x) précis pour x > 0 */
static inline float st_log2f(float x)
{
    if (x <= 1e-30f) return -100.0f;
    union { float f; uint32_t u; } u;
    u.f = x;
    int e = (int)((u.u >> 23) & 0xFF) - 127;
    u.u = (u.u & 0x007FFFFFu) | 0x3F800000u;
    float m = u.f;
    /* Réduction vers [sqrt(0.5), sqrt(2)] */
    if (m > 1.41421356f) { m *= 0.5f; e += 1; }
    float y = (m - 1.0f) / (m + 1.0f);
    float y2 = y * y;
    float ln_m = 2.0f * y * (1.0f + y2 * (0.33333333f + y2 * (0.2f + y2 * 0.14285714f)));
    return (float)e + ln_m * 1.4426950408889634f;
}

static inline float st_powf(float a, float b)
{
    if (a <= 0.0f) return 0.0f;
    return st_exp2f(b * st_log2f(a));
}

static inline float st_tanhf(float x)
{
    if (x > 9.0f) return 1.0f;
    if (x < -9.0f) return -1.0f;
    float e = st_expf(2.0f * x);
    return (e - 1.0f) / (e + 1.0f);
}

#endif /* __wasm__ */

static inline float st_clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline int st_clampi(int x, int lo, int hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float st_mtof(float midi)
{
    return 440.0f * st_powf(2.0f, (midi - 69.0f) * (1.0f / 12.0f));
}

static inline float st_pan_l(float p) { return st_cosf((p + 1.0f) * (ST_PI * 0.25f)); }
static inline float st_pan_r(float p) { return st_sinf((p + 1.0f) * (ST_PI * 0.25f)); }

#endif /* STUDIO_MATH_H */
