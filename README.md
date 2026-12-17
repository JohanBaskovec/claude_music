# claude_music

De la musique écrite entièrement en C : pas de samples, pas de bibliothèque audio.
Chaque son (batterie, basses, nappes, cloches, cordes pincées, réverbe…) est
calculé échantillon par échantillon.

## Utilisation

```sh
make            # compile et rend tous les morceaux -> out/<nom>.mp3
make clean
```

Dépendances : un compilateur C et `ffmpeg` (seulement pour encoder le WAV en MP3).

## Architecture

```
src/synth.h        API du moteur
src/dsp.c          buffers, export WAV, tempo, oscillateurs (polyBLEP), filtre SVF, ADSR
src/fx.c           delay ping-pong, réverbe Freeverb, sidechain, filtres, saturation,
                   bitcrusher, arrêt de bande, mastering
src/instruments.c  kick, snare, clap, hats, crash, riser, basse, nappe, cloche FM, lead, Karplus-Strong,
                   kit de break, ride, kick gabber, reese, 808, cordes, hoover
src/sampler.c      relecture de tranches de buffers (découpe de breaks)
songs/<nom>.c      un morceau = un programme : partition + mixage
```

Chemin du signal : `songs/*.c` → buffers float stéréo → bus (effets) → réverbe
commune → master → WAV 16 bits → `ffmpeg` → MP3.

Pour créer un morceau : ajouter `songs/<nom>.c` avec un `main(argc, argv)` qui
écrit un WAV dans `argv[1]`, puis `make`.

## Morceaux

- `neon` — *Néons*, synthwave en la mineur, 100 BPM, 2:47.
- `ferraille` — *Ferraille*, breakcore en fa mineur, 186 BPM, 2:26. Break synthétisé puis
  découpé par algorithme, gabber, reese, section en 7/4.
