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
src/fx.c           delay ping-pong, réverbe Freeverb, réverbe à convolution (salle synthétique,
                   FFT), sidechain, filtres, saturation, bitcrusher, arrêt de bande, mastering
src/instruments.c  kick, snare, clap, hats, crash, riser, basse, nappe, cloche FM, lead, Karplus-Strong,
                   kit de break, ride, kick gabber, reese, 808, cordes, hoover
src/sampler.c      relecture de tranches de buffers (découpe de breaks)
src/flute.c        partition en texte (mini-notation) + modèle de flûte traversière + sa salle
src/jazz.c         section rythmique jazz : contrebasse pincée (partiels inharmoniques), cymbales
                   ride/crash/charleston (centaines de modes résonants), caisse claire, grosse caisse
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

## Studio collaboratif temps réel (`studio/`, 100 % C + WASM)

Un DAW web temps réel entièrement écrit en C pur (moteur DSP + interface Canvas compilés en
WebAssembly sans Emscripten ni libc + serveur HTTP/SSE natif autonome en un seul binaire) :

```sh
make studio   # compile studio/build/studio.wasm (clang --target=wasm32 + wasm-ld) puis bin/studio
STUDIO_TOKEN="un-jeton-secret-de-16-caracteres-min" STUDIO_INSECURE_COOKIE=1 BIND=127.0.0.1:3007 ./bin/studio
```

- **Moteur DSP identique** (`studio/studio_dsp.h`) : compilé à la fois en `wasm32` (Web Audio
  `AudioWorklet` temps réel dans le navigateur) et en natif (`GET /api/export.wav`), reprenant
  les 6 instruments de *Labyrinthe* (batterie acoustique/breakcore, piano inharmonique, cordes de
  chambre, poly analogique Juno BBD, lead modulaire liquide, basse profonde + room/réverbe).
- **Interface 100 % C** (`studio/studio_ui.c`) : rendu logiciel dans un framebuffer RGBA32 blité
  sur `<canvas>`, pensé pour le tactile Android (transport `7/8`, `11/8`, `5/4`, `4/4`, séquenceur
  batterie 8 pistes, piano roll, table de mixage & 8 potentiomètres de timbre, marqueurs par mesure).
- **Collaboration en direct** (`studio/server.c`) : état partagé (`session.json`), flux SSE
  (`GET /api/events`) et API JSON (`GET/POST /api/state`, `POST /api/patch`, `POST /api/undo`,
  `GET /api/export.wav`) sécurisée par Bearer token (`CREDENTIALS_DIRECTORY/studio-token` ou `STUDIO_TOKEN`).

## Morceaux

- `neon` — *Néons*, synthwave en la mineur, 100 BPM, 2:47.
- `ferraille` — *Ferraille*, breakcore en fa mineur, 186 BPM, 2:26. Break synthétisé puis
  découpé par algorithme, gabber, reese, section en 7/4.
- `allemande` — *Allemande en ré mineur*, flûte seule dans le style de Bach, 2:38.
  Composition originale ; traverso modélisé (souffle, langue, liaisons, trilles, respirations,
  justesse de chaque doigté, rubato).
- `bitume` — *Bitume*, hard bop pour flûte, contrebasse et batterie, 168 BPM, 2:06. Composition
  originale : blues mineur en fa (mesure de batterie seule, intro sur le turnaround, thème ×2,
  trois chorus, thème, coda). Flûte moderne, croches swing, articulation bebop (contretemps
  attaqués et liés à la croche suivante), accents, attaques par en dessous, chutes, vibrato
  tardif ; un club plutôt qu'une église (salle de 1,1 s). Grille : Fm7 | B♭m7 | Fm7 | Cm7♭5 F7♭9 |
  B♭m7 | B♭m7 E♭7 | Fm7 | A♭m7 D♭7 | D♭7 | C7alt | Fm7 | Gm7♭5 C7♭9. La contrebasse joue en deux
  temps (blanches) pour l'intro et le premier thème, puis « marche » : fondamentale sur les
  changements d'accord, notes d'accord ou de gamme entre les deux, approche chromatique, par la
  quinte ou par ton sur le dernier temps avant l'accord suivant. La batterie : ride swing (le
  « skip » des temps 2 et 4 plus en retard que les croches de la flûte), charleston au pied sur
  2 et 4, grosse caisse effleurée sur chaque temps, comping de caisse claire en solo, roulements
  en triolets en fin de chorus, crash au début de chaque chorus, et elle souligne les accents du
  thème. Aucun échantillon : tout est synthétisé, puis mixé environ 6 dB sous la flûte.
- `bwv1013_allemande`, `bwv1013_corrente`, `bwv1013_sarabande`, `bwv1013_bourree` — la Partita
  en la mineur BWV 1013 de Bach complète jouée au traverso modélisé, à partir des partitions texte
  `scores/bwv1013_*.txt` (Mutopia, domaine public) : Allemande (4/4, 4:06), Corrente (3/4, 3:03),
  Sarabande (3/4, 3:39) et Bourrée Anglaise (2/4, 2:13). Chaque note reçoit son propre geste
  (coup de langue baroque inégal *tu/du/ru*, enveloppe, embouchure, souffle, justesse expressive
  et vibrato) et des micro-variations physiques uniques.
- `sarabande_concert` — version « concert » de la Sarabande BWV 1013 (`songs/sarabande_concert.c`,
  3:55) : chaque note est sculptée à la main en C avec rubato mesure par mesure, respirations aux
  césures harmoniques et agréments baroques sur la reprise A' (appoggiatures, coulé, trilles,
  inégalité).
- `chaconne` — *Chaconne en mi mineur*, composition baroque originale pour traverso seul
  (`songs/chaconne.c`, 4:26, 80 mesures, 551 notes sculptées note par note en C). Thème de
  lamento grave en 3/4, 8 variations contrastées (cantabile orné, soupirs liés avec éclair
  napolitain, vagues de doubles-croches, bariolage à deux voix, orage sur deux octaves, oasis
  *Maggiore* en mi majeur et retour chromatique tragique), puis retour transfiguré du thème.
- `visage` — *Visage*, électronique modulaire / breakcore mélodique en fa# mineur, 7/8
  (`4+4+6`), 166 BPM, 3:26 (`songs/visage.c`). Dans l'esprit de *Your Face* de Venetian Snares :
  100 % composé (aucun générateur aléatoire), un même thème mélodique polyphonique du début à la
  fin avec passage de relais entre synthés (touches de verre FM qui s'effacent en jeu épuré quand
  le lead liquide ou le pincé Buchla LPG prennent le thème développé), micro-bruits mélodiques
  baladeurs en stéréo (bulles résonantes, ressorts accordés, rims céramiques) toujours consonants,
  déstructuration (canon décalé en 7/8, renversement sur la gamme), accalmie sans batterie en La
  majeur (*Océan de verre*), synthèse polyphonique des thèmes et coda *Version de verre*. 20
  timbres entièrement synthétisés sur mesure (kick boisé-caoutchouc, caisse claire céramique,
  fouet FM élastique, charleston en aiguilles de verre, cymbale-cloche modulée, etc.).
- `rapace` — *Rapace*, breakcore / IDM modulaire polyphonique et multi-tempos en ré mineur,
  2:26 (`songs/rapace.c`). Inspiré de *Former Eagle* (*Your Face*) de Venetian Snares : zéro
  sample, pas de 4/4 et aucune répétition mécanique ; 6 changements de tempo et de métrique
  (`92 BPM 7/8` → `118 BPM 11/8` → `156 BPM 9/8` → `78 BPM 5/4` → `134 BPM 13/8` →
  `172 BPM 7/8 & 5/8` → ritardando `84→64 BPM`). 6 synthés à grain complexe (voix principale à
  4 oscillateurs, wavefolder, 3 formants et peigne interne, orgue-cloche sur bande oxydée,
  cithare Karplus-Strong à dispersion allpass, lead hard-sync Chebyshev, basse grondante à
  formants mobiles, chœur de bande) et 8 voix de batterie breakcore claquante et mélodique
  (caisses claires à résonateur en peigne accordé chantant des arpèges en triples/quadruples-croches,
  toms/tablas modulaires mélodiques, charleston bronze 8 partiels FM, crash renversée,
  percussions ring-mod, arrêt de bande et bitcrush chirurgicaux).
- `mercure` — *Mercure*, breakcore néo-classique / modulaire supersonique en do# mineur
  (et mineur hongrois), 2:09 (`songs/mercure.c`). Dans l'esprit des morceaux rapides et denses
  de Venetian Snares (*Red Orange 2*, *Stockpiles of Sentiment*, *Detrimentalist*) : 100 % C pur,
  zéro sample externe, 100 % composé. Moteur de breakcore *tracker* basé sur 8 cellules de break
  acoustique compressées synthétisées au démarrage (kick, snare, ghost, shuffle, ride, crash,
  piccolo, tom) puis découpées, renversées, pitch-shiftées, retriggées (1/32–1/128) et passées
  dans un résonateur en peigne accordé, avec pauses sèches coupées au scalpel, arrêt de bande et
  bitcrush. Polyphonie virtuose à 5 voix (piano préparé à 3 cordes en doubles-croches, cordes de
  chambre frottées, acide vipère, essaim FM 3 opérateurs, basse Reese) sur 6 mouvements et
  6 tempos (`194 BPM 7/8` → `208 BPM 11/8` → `126 BPM 5/4` → `198 BPM 13/8` → `214 BPM 7/8 & 5/8`
  → ritardando `98→72 BPM`).
- `eclipse` — *Éclipse*, breakcore néo-classique / modulaire rapide et dynamique en mi mineur,
  2:07 (`songs/eclipse.c`). Allie vitesse breakcore (`188 → 196 BPM` en `7/8`, 8 cellules de break
  acoustique compressées synthétisées en C pur, retriggers 1/32–1/128, caisses claires au peigne
  accordé, silence-choc, arrêt de bande et bitcrush) et cohérence musicale stricte : un seul thème
  mémorable en mi mineur (et son développement), un soliste clair à la fois (piano préparé à 3
  cordes, cordes de chambre frottées, lead modulaire à grain organique) et de vrais hauts et bas
  dynamiques en 6 actes (prélude de chambre sans batterie → entrée du break → montée & relais →
  accalmie totale en `5/4` → apogée à `196 BPM` → coda lente en ritardando).
- `obsidienne` — *Obsidienne*, breakcore néo-classique & modulaire haute définition en fa mineur,
  2:12 (`songs/obsidienne.c`, `184 → 96 → 194 BPM`, `7/8` & `5/4`). Sound design physique, modal,
  spectral et suréchantillonné en C pur (zéro sample) : violoncelle/alto physique (excitation
  d'archet Helmholtz + colophane + banc modal de caisse en bois à 12 modes), piano préparé physique
  (marteau feutre non-linéaire `dx^2.5` + 3 cordes à dispersion allpass d'ordre 4 + table
  d'harmonie à 8 modes + résonance sympathique globale sur 12 cordes), synthé West-Coast Buchla
  (Through-Zero FM + wavefolder 2 étages suréchantillonné 2× + Vactrol LPG + micro-shimmer stéréo
  + hystérésis de bande), chœur spectral à 24 partiels indépendants, basse Neuro multi-bande à
  phaser allpass 6 étages stéréo, acide Ladder 4 pôles non-linéaire suréchantillonné 4×, batterie
  physique (caisses claires à 12 modes de Bessel + timbre excité non-linéairement par la peau,
  cymbales bronze à 32 modes couplés, pièce FDN 4 canaux, compresseur FET) et mastering Mid/Side.
- `labyrinthe` — *Labyrinthe*, breakcore néo-classique & analogique haute fidélité en si mineur,
  2:38 (`songs/labyrinthe.c`, `92 → 168 → 184 → 86 → 190 → 72 BPM`, mesures impaires `7/8`,
  `11/8` et `5/4`, 100 % C pur, zéro sample). Chaque instrument a été sculpté et audité en solo
  en laboratoire avant la composition : batterie acoustique réaliste (grosse caisse feutre/bois
  sèche, caisse claire à peau vite amortie + timbre multi-bande évolutif, cymbales bronze B20 à
  16 partiels FM-brouillés et chatoiement de cloche, toms boisés, 16 premières réflexions stéréo
  de pièce, compresseur bus 4 ms, reverse-snares et roulements breakcore 1/32–1/128), piano de
  concert / feutré à inharmonicité exacte (`f_n = n f_0 sqrt(1 + B n^2)`) sur 2 cordes couplées
  à double décroissance, quatuor/ensemble de cordes de chambre (6 archets asynchrones indépendants
  par note avec EQ bois stéréo), poly-synthé analogique Prophet/Juno à filtre Ladder 4 pôles 2× et
  chorus BBD stéréo, lead modulaire liquide velouté, basse analogique profonde et micro-percussions
  cristallines. Arc dramatique en 6 actes avec thème central unique, pause-choc *Stockpiles*,
  arrêt de bande, accalmie *Clairière* en Ré majeur (`5/4`) et climax orchestral/breakcore ciselé.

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

- **Attaque** : une petite bouffée d'air au-dessus du souffle tenu (voir ci-dessous), et le
  timbre de la note est là presque d'emblée (le modèle commençait terne, harmoniques en retard).
- **Fin de phrase** : le son s'éteint en 90–140 ms, pas net, et l'air un peu après lui.
- **Vibrato** (flûte moderne) : 5,3–5,7 Hz, ±11–14 cents, ±2–3 dB, installé en ~0,3 s, hauteur
  et intensité déphasées. Le traverso baroque ne vibre que sur quelques notes longues (12 %).
- **Souffle** : en salle, la flûte moderne paraît ~6 dB moins soufflée que de près (Iowa).

### La « cymbale » des attaques

Remarque à l'écoute : chaque attaque évoquait une cymbale effleurée à la brosse. Quatre causes,
trouvées en mesurant (`tools/attack_hf.py`, `tools/noise_floor.py`, `tools/attack_noise.py`) :

```sh
python3 tools/attack_noise.py tr.json syrinx.wav -19 --profil   # souffle d'attaque par bande, dans le temps
python3 tools/noise_floor.py tr.json syrinx.wav -19             # souffle tenu vs fond des silences
python3 tools/attack_hf.py tr.json syrinx.wav -19               # aigu des attaques vs note tenue
```

- **Un vrai clic** sur chaque note liée après une note détachée : le petit creux de souffle au
  changement de doigté était instantané (impulsions 40 à 90 fois au-dessus du fond aigu).
  Il se creuse désormais en quelques ms. Même traitement pour tout ce qui changeait d'un coup
  au début d'une note : gain de chaque harmonique, souffle qui dépend du registre.
- **Le souffle d'attaque était un bruit blanc** jusqu'à 14 kHz, déclenché avec le son. Chez
  les cinq flûtistes, il *précède* le son de 10 à 40 ms (un « h » soufflé, puis la note parle),
  culmine vers 1–2 kHz (+7 à +10 dB au-dessus du souffle tenu), puis décroît vers l'aigu :
  +4 à +5 dB vers 4–6 kHz, +1 à +3 au-delà. Le modèle le reproduit bande par bande, en restant
  sous les vrais flûtistes au-dessus de 6 kHz.
- **La réverbe Freeverb sonnait métallique** : sa réponse impulsionnelle a peu de modes, très
  étroits (fine structure du spectre ±18 dB, contre ±5,6 dB pour un vrai bruit), avec un RT60 de
  4,7 s. Sur un souffle bref, la queue « chante » sur des fréquences discrètes. La flûte joue
  maintenant dans une salle à convolution (`fx_hall`) : réponse impulsionnelle de bruit
  gaussien (densité d'échos maximale dès le départ), gauche et droite indépendantes, RT60 de
  2,6 s aux médiums (fins de pièces des enregistrements), plus court dans l'aigu. Son niveau est
  calé sur les creux entre notes détachées du BWV 1013 (médiane −10,3 dB, réel −10,2).
- **L'inspiration** entre les phrases était un souffle large bande : elle est désormais sombre
  et discrète.

Restait un chuintement « cymbale » *pendant* les notes, alors que le niveau du souffle tenu était
déjà celui des vrais flûtistes. En cause, sa texture : `tools/noise_texture.py` retire le son
de chaque note tenue (moyenne synchrone sur la période) et examine ce qui reste.

```sh
python3 tools/noise_texture.py tr.json syrinx.wav -19   # souffle tenu : peigne, pulsation, niveau
```

- Chez les cinq flûtistes, le souffle est **filtré par le tube** : +9 à +12 dB près des
  harmoniques par rapport à mi-chemin vers 1–3 kHz, de moins en moins vers l'aigu. Il est
  aussi **légèrement pulsé** au rythme de la note au-dessus de 3 kHz (énergie ±4 à 16 %).
  Le modèle produisait un bruit plat et constant ; un tel bruit ne fusionne pas avec le son,
  l'oreille l'entend comme une source à part.
- Le souffle passe maintenant dans un peigne accordé sur la période, avec des pertes vers
  l'aigu dans la boucle (comme un tuyau), puis sa partie aiguë est modulée à chaque période.
  Mesuré avec la salle : peigne +8 à +10 dB vers 1–3 kHz, pulsation 0,08 à 0,13.


### Trop régulier : la vie des notes et la variété des attaques

Un son paraît synthétique quand il est trop régulier. Deux mesures de plus, sur les cinq
flûtistes et sur le modèle rejouant exactement leurs notes :

```sh
python3 tools/fluct_analyze.py tr.json syrinx.wav -19   # fluctuations à l'intérieur des notes tenues
```

- **À l'intérieur des notes**, le niveau de la fondamentale, le timbre (H2-H1, H3-H1) et la
  hauteur bougent sans cesse, lentement (< 3 Hz) comme vite (3–40 Hz) : niveau ±0,5 à 1,6 dB,
  timbre ±1 à 3 dB selon les flûtistes. Le modèle était 2 à 4 fois trop stable, surtout en
  traverso. Le souffle a maintenant des ondulations (1–5 Hz) et des fluctuations rapides, qui
  s'installent au fil de la note (une note brève reste tenue), et souffler plus fort fait
  légèrement monter la note. Défaut corrigé au passage : pendant une note tenue, le souffle
  remontait vite mais redescendait avec la lenteur d'une fin de phrase, ce qui gommait ses creux.
- **D'une attaque à l'autre**, la bouffée d'air varie de 4 à 8 dB et la couleur des premières
  millisecondes de 4 à 9 dB (écarts interquartiles). Chaque attaque du modèle tire maintenant sa
  force, sa couleur (plus claire ou plus ronde) et la vitesse d'arrivée de ses harmoniques.
  Le traverso parle aussi plus vite (fondamentale en ~25 ms, réel 22).
- **Liaisons** : la nouvelle note part en phase avec l'ancienne et le fondu est plus court ;
  creux médian −2,8 dB (réel −3,3), sans les creux profonds qu'on entendait comme un hoquet.
- Dispersion des niveaux note à note sur le BWV 1013 : identique au réel à 0,3 dB près.

### « Un batteur derrière » : un modèle d'oreille, et la forme des fins de notes

Toutes les mesures de souffle étaient au niveau des vrais flûtistes, et pourtant on entendait
encore un balai sur une cymbale à chaque attaque. Une mesure de niveau dit *combien* de souffle il
y a ; elle ne dit pas si l'oreille l'entend comme un bruit à part ou comme une partie de la note.
D'où un petit modèle d'oreille :

```sh
python3 tools/noise_audibility.py tr.json syrinx.wav -19            # attaques des notes longues
python3 tools/noise_audibility.py tr.json syrinx.wav -19 --toutes   # « bat-il au rythme des notes ? »
```

À chaque instant (trames de 23 ms, pas de 5 ms) et dans chaque bande critique (1 Bark), il sépare
le souffle (les creux du spectre entre les raies) de la note (le reste), calcule ce que la note
masque (étalement de Schroeder, indice de masquage d'un son tonal, masquage vers l'avant, seuil
d'audition : le principe des codeurs MP3), et additionne ce qui dépasse. Pour chaque début de
note, notes rapides comprises, il trace ce souffle audible de -50 à +80 ms.

Ce qu'il a montré :

- Les mesures précédentes ne regardaient que les notes **longues** ; or la plupart des notes
  détachées sont rapides (637 sur 1018 dans le BWV), et chacune recevait la même bouffée. Chez
  le modèle, le souffle audible restait bas puis jaillissait d'un coup au départ du son ; chez les
  vrais flûtistes, il monte progressivement dès -40 ms et culmine dans le silence entre les notes.
- La cause : **la forme de la fin des notes**. Une vraie note détachée s'éteint sur ses ~100
  dernières ms (-7 à -20 dB) avant le coup de langue suivant, pendant que le souffle continue.
  Celle du modèle restait pleine puis se coupait net en ~20 ms, avec la bouffée en plein dans ce
  trou : un petit « tchk » à chaque note. Maintenant, elle s'éteint sur ~130 ms (-11 dB), le
  souffle continue pendant le coup de langue (raccourci à 10 ms), et la bouffée est trois fois plus
  discrète. Creux entre notes détachées : médiane -10,7 dB (réel -10,2), distribution identique.
- Sur les 10 % de notes où le souffle « bat » le plus fort : 304 à 367 avant, 211 à 281 après,
  pour 244 à 331 chez les vrais flûtistes.
- Un bug du tour précédent : la couleur aléatoire de l'attaque (des aigus plus ou moins
  brillants, censés s'effacer en 30 ms) revenait à pleine force à chaque note **liée**, soit un
  éclair d'aigus jusqu'à +27 dB sur une liaison sur deux. Corrigé : 90e centile de l'éclair 4-12 kHz
  aux liaisons 4,5 à 6,1 dB (réel 3,9 à 7,1). Corrigé aussi : une liaison qui tombait pendant le
  fondu de la précédente (note liée très brève) coupait l'ancienne voix d'un coup (un clic).

### « Comme un MP3 très compressé » : l'air aigu qui manquait

Un MP3 trop compressé supprime le fond de bruit aigu et ne garde que les pics du spectre.
C'était exactement le spectre du modèle. Pendant les notes tenues des cinq flûtistes, le souffle
(creux entre les raies, par bande critique) est à peu près plat de 3,5 à 13 kHz, à ~-45 à -56 dB
sous la note, puis retombe au-delà de 14 kHz. Il dépasse le bruit de fond de l'enregistrement de
7 à 22 dB : c'est bien la flûte. Le modèle, lui, plongeait dès 5 kHz, avec 15 à 27 dB de moins
vers 8–10 kHz : il ne restait que des harmoniques sur un fond vide. Ce vide datait des
premiers réglages (souffle coupé au-dessus de 4,5 kHz pour chasser une « cymbale » qui venait en
fait des attaques).

Le modèle a maintenant un **air aigu**, calé bande par bande sur la médiane des flûtistes :
- bruit propre (partager la source du souffle creusait un trou vers 5–6 kHz) ;
- 5–13 kHz, puis une chute rapide au-delà (un fond plat jusqu'à 20 kHz sifflerait) ;
- il suit le souffle lentement : aucun coup à l'attaque, et il continue pendant les coups de langue ;
- il pulse un peu avec la note (mesuré : ±7 à 8 %, réel 4 à 16 %).

`tools/harm_fluct.py` a écarté une autre piste : les harmoniques aiguës du modèle ne scintillent pas
trop. Chez les vrais flûtistes, elles bougent même plus et de façon moins liée (salle comprise).

### Le souffle dans la zone de présence

Un dernier « un peu de bruit » : où le souffle du modèle est-il plus audible que celui des vrais
flûtistes ? (Bruit moins seuil de masquage, par bande critique, pendant les notes tenues.) Le modèle
était au milieu de la fourchette des cinq flûtistes, mais face au vrai traverso (celui des deux
morceaux), il avait 2 à 5 dB de souffle de trop entre 2,5 et 4,5 kHz : la zone où l'oreille est
la plus sensible. Un creux en cloche (-7 dB à 3,6 kHz, Q ~1) sur le souffle du traverso, et
seulement lui, le ramène au niveau du vrai flûtiste. La note n'est pas touchée.

### « Encore clairement un bruit blanc » : un souffle qui ne bougeait pas

Les niveaux étaient justes, mais pas le mouvement. Au-dessus de 5 kHz, il n'y a presque plus que du
souffle : c'est là qu'on peut le suivre sans le confondre avec la note (`tools/breath_motion.py`,
trajectoire autour de chaque attaque). Chez le vrai traverso, ce souffle aigu vit avec le jeu : il
bondit de ~8 dB au coup de langue (le « t », +5,6 dB au-dessus de la note 20 ms après l'attaque,
~0 après 80 ms), et il se creuse ou se relâche avec la fin de chaque note. Celui du modèle était
plat d'un bout à l'autre de la phrase : un sifflement de fond, indépendant de la musique. C'est
le principe même du « bruit blanc » entendu à part : l'oreille regroupe ce qui naît et meurt
ensemble, et met de côté ce qui ne bouge pas.

L'erreur venait d'une mesure précédente : « pendant le coup de langue, le souffle continue ». Elle
lisait le bruit entre les harmoniques, où se loge aussi la réverbération de la note : en séparant
le modèle en deux pistes (note seule, souffle seul), on voit que cette lecture n'est fiable
qu'au-dessus de ~2,5 kHz. Désormais, l'air aigu s'éteint avec la note détachée (dB pour dB),
reste bas pendant le coup de langue, et repart avec un court « t » au coup de langue suivant
(traverso). Sous 5 kHz, le souffle ne change pas (mesuré : il ne baisse que de ~2 dB avant le coup
de langue). Dans l'allemande, l'enveloppe du souffle aigu bougeait de 0,9 dB (échelle 80–320 ms) ;
elle bouge maintenant de 2,9 dB, contre 3,8 chez le vrai flûtiste. Le souffle audible au rythme des
notes reste sous celui des vrais flûtistes (pas de retour du « batteur »), et le souffle des
attaques du traverso se rapproche du vrai (médiane 4,5 dB, réel 5,4 ; avant : ~2).

### « Le grave est très faible, ça fait encore un peu synthé »

Écouté côte à côte avec le vrai traverso (même passage, même volume) :

- **Le grave.** Sous la note la plus grave, le vrai enregistrement n'est pas vide : un grondement
  sourd, 20–150 Hz, à ~-29 dB sous la note, régulier, présent tant que le flûtiste joue et sans
  lien avec chaque note (l'air de la salle, le souffle qui atteint le micro). Le modèle n'avait rien
  sous ~250 Hz (-47 dB) : un son « hors sol », sans poids. La salle du modèle (`flute_room`) ajoute
  maintenant ce grondement, au niveau mesuré (-28,6 dB), qui suit le jeu lentement (~1,5 s).
- **Le timbre figé.** À l'intérieur d'une note, l'équilibre des harmoniques du vrai traverso bouge
  sans cesse (H2-H1, H3-H1 : ~2 dB, 3 à 40 Hz) ; celui du modèle, sans la salle, bougeait 3 fois
  moins (~0,5 dB). Un timbre immobile est une signature de synthétiseur. Chaque harmonique a
  désormais son propre frémissement rapide (traverso), et le souffle fluctue un peu plus vite :
  dans la note, hauteur 4,5 / 7,6 / 9,1 cents (réel 3,5 / 7,1 / 9,9), H2-H1 1,7 dB au rythme du
  vibrato et 2,2 dB plus vite (réel 2,3 et 2,1).

