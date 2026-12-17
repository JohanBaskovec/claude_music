/*
 * play_score.c — joue une partition texte (notation de synth.h) avec le modèle de flûte,
 * dans la même salle que songs/allemande.c.
 * Usage : play_score partition.txt bpm sortie.wav [vibrato=0.5]
 * Les lignes qui commencent par '#' sont des commentaires.
 */
#include "synth.h"

#include <stdio.h>
#include <stdlib.h>

#define MAX_NOTES 8192

int main(int argc, char **argv)
{
    if (argc < 4) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *txt = calloc((size_t)len + 64, 1);
    if (fread(txt, 1, (size_t)len, f) != (size_t)len) return 1;
    fclose(f);
    for (char *p = txt; *p; ) {           /* commentaires : la ligne entière est ignorée */
        int line_start = p == txt || p[-1] == '\n';
        if (line_start && *p == '#')
            while (*p && *p != '\n') *p++ = ' ';
        else
            p++;
    }
    char head[64];
    snprintf(head, sizeof head, "~v%s ", argc > 4 ? argv[4] : "0.5");

    rnd_seed(1013);
    static FluteNote notes[MAX_NOTES];
    ScoreState st;
    score_init(&st, atof(argv[2]), 0.6);
    int n = flute_parse(head, &st, 1.0f, notes, 0, MAX_NOTES);
    n = flute_parse(txt, &st, 1.0f, notes, n, MAX_NOTES);
    flute_articulate(notes, n);
    fprintf(stderr, "%d notes, %d mesures\n", n, st.bar - 1);

    size_t frames = (size_t)((notes[n - 1].start + notes[n - 1].dur + 4.0) * SR);
    Buffer dry = buf_new(frames);
    flute_render(&dry, notes, n);
    Buffer master = buf_new(frames);
    flute_room(&dry, &master);
    fx_fade_out(&master, frames - (size_t)(1.5 * SR), frames);
    fx_normalize(&master, 0.89f);
    return wav_write(argv[3], &master);
}
