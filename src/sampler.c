/* sampler.c — relecture de morceaux de buffers (découpe de breaks). */
#include "synth.h"

#include <math.h>

void sample_play(Buffer *dst, double at, double dur, const Buffer *src, double src_beat,
                 double speed, int reverse, float gain, float pan)
{
    size_t d0 = beat_frame(at);
    size_t d1 = beat_frame(at + dur);
    if (d1 <= d0) return;
    size_t n = d1 - d0;
    double s0 = beat_sec(src_beat) * SR;
    double span = (double)n * speed;
    float gl = pan_l(pan) * 1.41421356f * gain, gr = pan_r(pan) * 1.41421356f * gain;
    const size_t fade = 66; /* 1.5 ms : évite les clics aux coupes */

    for (size_t i = 0; i < n; i++) {
        double pos = reverse ? s0 + span - (double)i * speed : s0 + (double)i * speed;
        if (pos < 0.0 || pos >= (double)(src->len - 1)) continue;
        size_t k = (size_t)pos;
        float fr = (float)(pos - (double)k);
        float l = src->l[k] + fr * (src->l[k + 1] - src->l[k]);
        float r = src->r[k] + fr * (src->r[k + 1] - src->r[k]);
        size_t edge = i < n - 1 - i ? i : n - 1 - i;
        float g = edge < fade ? (float)edge / (float)fade : 1.0f;
        buf_put(dst, d0 + i, l * g * gl, r * g * gr);
    }
}
