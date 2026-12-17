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
src/flute.c        partition en texte (mini-notation) + modèle de flûte traversière
src/flute_table.h  spectre harmonique mesuré sur de vraies flûtes (généré)
tools/             calibration de la flûte sur des enregistrements réels
songs/<nom>.c      un morceau = un programme : partition + mixage
```

Chemin du signal : `songs/*.c` → buffers float stéréo → bus (effets) → réverbe
commune → master → WAV 16 bits → `ffmpeg` → MP3.

Les morceaux pour flûte s'écrivent dans une notation texte (voir `src/synth.h`) :
`d4:16 (a4 f5) !g5:4~ |` = doubles-croches, liaison, respiration, noire trillée, barre
de mesure (vérifiée à la compilation de la partition).

Pour créer un morceau : ajouter `songs/<nom>.c` avec un `main(argc, argv)` qui
écrit un WAV dans `argv[1]`, puis `make`.

## Morceaux

- `neon` — *Néons*, synthwave en la mineur, 100 BPM, 2:47.
- `ferraille` — *Ferraille*, breakcore en fa mineur, 186 BPM, 2:26. Break synthétisé puis
  découpé par algorithme, gabber, reese, section en 7/4.
- `allemande` — *Allemande en ré mineur*, flûte seule dans le style de Bach, 2:38.
  Composition originale ; flûte modélisée (souffle, langue, liaisons, trilles, respirations).

## Calibration de la flûte sur de vrais enregistrements

Le modèle de flûte est réglé sur des mesures faites sur les notes isolées de la banque
*Musical Instrument Samples* de l'University of Iowa Electronic Music Studios
(flûte, sans et avec vibrato, pp / mf / ff). Les enregistrements ne servent qu'à
l'analyse : ils ne sont pas dans le dépôt, et la musique reste entièrement synthétisée.

```sh
# 1. télécharger les fichiers Flute.*.aiff de theremin.music.uiowa.edu/MISflute.html,
#    les convertir en WAV mono dans un dossier, par ex. real/
python3 tools/flute_analyze.py real/ real.json      # mesures par note
python3 tools/flute_table.py real.json src/flute_table.h   # spectre harmonique mesuré
tools/flute_compare.sh real.json work/              # modèle vs réel, écart par écart
tools/flute_compare.sh real.json work/ -DVIB_CENTS=12      # essayer un réglage
```

Ce qui est mesuré et reproduit : niveau des 12 premières harmoniques selon la note et la
nuance, souffle entre les harmoniques (3 bandes), durée d'attaque selon le registre,
fluctuations de volume, de justesse et de chaque harmonique, vitesse et ampleur du vibrato.
