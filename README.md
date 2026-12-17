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
src/flute_table.h  spectre harmonique mesuré sur une flûte moderne (Iowa, généré)
src/traverso_table.h  spectre et justesse mesurés sur un traverso (BWV 1013, généré)
tools/             calibration de la flûte sur des enregistrements réels, lecteur de partition
songs/<nom>.c      un morceau = un programme : partition + mixage
scores/*.txt       partitions texte jouées par bin/play_score
```

Chemin du signal : `songs/*.c` → buffers float stéréo → bus (effets) → réverbe
commune → master → WAV 16 bits → `ffmpeg` → MP3.

Les morceaux pour flûte s'écrivent dans une notation texte (voir `src/synth.h`) :
`d4:16 (a4 f5) !g5:4~ |` = doubles-croches, liaison, respiration, noire trillée, barre
de mesure (vérifiée à la compilation de la partition).

Une partition texte seule se joue aussi avec `bin/play_score partition.txt <bpm> sortie.wav`
(lignes commençant par `#` = commentaires).

Pour créer un morceau : ajouter `songs/<nom>.c` avec un `main(argc, argv)` qui
écrit un WAV dans `argv[1]`, puis `make`.

## Morceaux

- `neon` — *Néons*, synthwave en la mineur, 100 BPM, 2:47.
- `ferraille` — *Ferraille*, breakcore en fa mineur, 186 BPM, 2:26. Break synthétisé puis
  découpé par algorithme, gabber, reese, section en 7/4.
- `allemande` — *Allemande en ré mineur*, flûte seule dans le style de Bach, 2:38.
  Composition originale ; traverso modélisé (souffle, langue, liaisons, trilles, respirations,
  justesse de chaque doigté, rubato).
- `bwv1013_allemande` — l'Allemande de la Partita BWV 1013 de Bach jouée par le même modèle,
  à partir de la partition texte `scores/bwv1013_allemande.txt` (Mutopia, domaine public), pour
  la comparer à un vrai flûtiste.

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

### Traverso : un vrai flûtiste baroque, partition en main

Deuxième étape : comparer le modèle à une *interprétation* complète. Enregistrement :
Alex Murray, traverso, Partita BWV 1013 ([Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Johann_Sebastian_Bach_-_Partita_for_flute_alone.ogg),
CC BY-SA 2.0) ; partition : [Mutopia](https://www.mutopiaproject.org/cgibin/piece-info.cgi?id=1528)
(domaine public). Ni l'un ni l'autre n'est nécessaire pour compiler les morceaux.

```sh
python3 tools/ly2notes.py bwv1013.ly allemande score.json        # LilyPond -> notes (reprises dépliées)
TUNE_CENTS=-115 python3 tools/align.py score.json real.wav bin/ aligned.json tmp/
#   le modèle joue la partition à tempo fixe, puis alignement audio/audio (DTW, tools/dtw2.c) ;
#   l'enregistrement est au diapason baroque (La ≈ 412 Hz, -115 cents)
TUNE_CENTS=-115 python3 tools/check_align.py aligned.json real.wav   # 96 % des notes à la bonne hauteur
TUNE_CENTS=-115 python3 tools/perf_analyze.py aligned.json real.wav perf_real.json
python3 tools/perf_render.py perf_real.json notes.txt model_al.json  # le modèle rejoue la même interprétation
bin/render_notes notes.txt model.wav ar
python3 tools/perf_analyze.py model_al.json model.wav perf_model.json
python3 tools/perf_compare.py perf_real.json perf_model.json         # écarts, mesure par mesure
python3 tools/traverso_table.py perf_real.json src/flute_table.h src/traverso_table.h
```

Ce que cette comparaison a appris au modèle (timbre « traverso », par défaut) :

- **Timbre** : le traverso est bien plus rond que la flûte moderne enregistrée de près
  (H2 vers -22 dB sous la fondamentale dans le médium, contre -3 dB). Table mesurée note par note.
- **Nuance** : jouer plus fort ne rend pas le son plus brillant ni plus soufflé.
- **Justesse** : chaque doigté a sa couleur, de -22 à +19 cents (fa#, la bas ; do, fa hauts).
- **Articulation** : 83 % des notes détachées, creux de -11 dB ; liaisons = l'ancienne note
  s'efface pendant ~30 ms, sans glissando.
- **Rubato** : la double croche du premier temps dure jusqu'à 1,8 fois plus quand elle est
  suivie d'un grand saut (basse d'une polyphonie implicite), 1,35 au troisième temps ; le temps
  fort n'est pas joué plus fort. Niveau variable de quelques dB d'une note à l'autre.
- **Hauteur** : petite instabilité rapide permanente ; vibrato surtout d'intensité.

### Cinq flûtistes en concert, sans partition

Troisième étape : d'autres flûtistes, d'autres salles (Wikimedia Commons, licences libres) :
*Syrinx* de Debussy (Sarah Bassingthwaighte, flûte moderne), Caprices 1 et 8 de Stamitz
(Kristina Martincová, en concert), deux Caprices de Karg-Elert, plus le BWV 1013 d'Alex Murray.
Pas besoin de partition : ces pièces sont monophoniques, `tools/transcribe.py` retrouve les
notes (validé sur le BWV 1013 : 92 % des notes retrouvées, attaques à 2 ms près).

```sh
python3 tools/transcribe.py syrinx.wav tr.json                    # notes + diapason
TUNE_CENTS=-19 python3 tools/perf_analyze.py tr.json syrinx.wav perf.json
python3 tools/sound_analyze.py tr.json syrinx_stereo.wav snd.json -19   # attaques, fins, vibrato, salle
python3 tools/perf_render.py perf.json notes.txt model_al.json && bin/render_notes notes.txt model.wav arm
#   (m = flûte moderne) puis mêmes analyses sur model.wav, et :
python3 tools/sound_compare.py syrinx:snd.json:snd_model.json
```

Ce que les cinq s'accordent à faire, et que le modèle fait désormais :

- **Attaque** : une petite bouffée d'air (+3 à +5 dB au-dessus du souffle tenu, ~20 ms), et le
  timbre de la note est là d'emblée (le modèle commençait terne, harmoniques en retard).
- **Fin de phrase** : le son s'éteint en 90–140 ms, pas net, et l'air un peu après lui.
- **Vibrato** (flûte moderne) : 5,3–5,7 Hz, ±11–14 cents, ±2–3 dB, installé en ~0,3 s, hauteur
  et intensité déphasées. Le traverso baroque ne vibre que sur quelques notes longues (12 %).
- **Souffle** : en salle, la flûte moderne paraît ~6 dB moins soufflée que de près (Iowa).
