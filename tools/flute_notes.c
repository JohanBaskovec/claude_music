/*
 * flute_notes.c — banc d'essai : joue des notes isolées avec le modèle de flûte,
 * dans la même disposition que la banque de l'Iowa (gammes chromatiques, pp/mf/ff,
 * avec et sans vibrato), pour les passer dans tools/flute_analyze.py.
 *
 * Usage : flute_notes <dossier de sortie>
 */
#include "synth.h"

#include <stdio.h>

static void scale(const char *dir, const char *name, int lo, int hi, float dyn, float vib)
{
    static FluteNote notes[64];
    int n = 0;
    double t = 0.6;
    for (int m = lo; m <= hi; m++) {
        FluteNote *fn = &notes[n++];
        fn->start = t;
        fn->dur = 2.2;
        fn->midi = m;
        fn->dyn = dyn;
        fn->slur = 0;
        fn->trill = 0;
        fn->vib = vib;
        t += 3.2;
    }
    Buffer b = buf_new((size_t)((t + 0.5) * SR));
    flute_render(&b, notes, n);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.wav", dir, name);
    wav_write(path, &b);
    buf_free(&b);
}

int main(int argc, char **argv)
{
    flute_set_timbre(FLUTE_MODERN); /* on compare à la banque de l'Iowa (flûte moderne) */
    if (argc < 2) return 1;
    rnd_seed(7);
    static const char *dyn_name[3] = { "pp", "mf", "ff" };
    static const float dyn_val[3] = { 0.35f, 0.6f, 0.85f };
    for (int d = 0; d < 3; d++) {
        char name[64];
        snprintf(name, sizeof name, "Flute.nonvib.%s.B3B4", dyn_name[d]);
        scale(argv[1], name, 59, 71, dyn_val[d], 0.0f);
        snprintf(name, sizeof name, "Flute.nonvib.%s.C5B5", dyn_name[d]);
        scale(argv[1], name, 72, 83, dyn_val[d], 0.0f);
        snprintf(name, sizeof name, "Flute.nonvib.%s.C6B6", dyn_name[d]);
        scale(argv[1], name, 84, 95, dyn_val[d], 0.0f);
    }
    scale(argv[1], "Flute.vib.mf.B3B4", 59, 71, 0.6f, 1.0f);
    scale(argv[1], "Flute.vib.mf.C5B5", 72, 83, 0.6f, 1.0f);
    scale(argv[1], "Flute.vib.mf.C6B6", 84, 95, 0.6f, 1.0f);
    return 0;
}
