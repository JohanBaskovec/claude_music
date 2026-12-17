/*
 * render_notes.c — joue une liste de notes avec le modèle de flûte (référence pour l'alignement
 * et pour la comparaison). Entrée texte : une ligne "début_s durée_s midi dyn liée" par note.
 * Usage : render_notes notes.txt sortie.wav [options]
 *   options : a = articuler (flute_articulate), r = salle (même réverbe que songs/allemande.c),
 *             m = flûte moderne (sinon traverso)
 */
#include "synth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 3) return 1;
    const char *opt = argc > 3 ? argv[3] : "";
    FILE *f = fopen(argv[1], "r");
    if (!f) return 1;
    int cap = 4096, n = 0;
    FluteNote *notes = calloc(cap, sizeof *notes);
    double s, d, m, dyn;
    int slur;
    while (n < cap && fscanf(f, "%lf %lf %lf %lf %d", &s, &d, &m, &dyn, &slur) == 5) {
        notes[n] = (FluteNote){ .start = s, .dur = d, .midi = m, .dyn = (float)dyn, .slur = slur, .vib = 0.6f };
        n++;
    }
    fclose(f);
    if (strchr(opt, 'm')) flute_set_timbre(FLUTE_MODERN);
    if (strchr(opt, 'a')) flute_articulate(notes, n);
    rnd_seed(11);
    double end = n ? notes[n - 1].start + notes[n - 1].dur + 1.5 : 1.0;
    size_t frames = (size_t)(end * SR);
    Buffer b = buf_new(frames);
    flute_render(&b, notes, n);
    if (strchr(opt, 'r')) {
        fx_highpass(&b, 110.0f);
        Buffer send = buf_new(frames), wet = buf_new(frames);
        size_t pre = (size_t)(0.028 * SR);
        for (size_t i = pre; i < frames; i++) {
            send.l[i] = b.l[i - pre];
            send.r[i] = b.r[i - pre];
        }
        fx_highpass(&send, 200.0f);
        fx_reverb(&send, &wet, 0.93f, 0.5f, 1.0f);
        fx_lowpass(&wet, 7000.0f);
        Buffer mix = buf_new(frames);
        buf_mix(&mix, &b, 0.8f);
        buf_mix(&mix, &wet, 0.07f);
        b = mix;
    }
    fx_normalize(&b, 0.9f);
    return wav_write(argv[2], &b);
}
