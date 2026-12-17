#!/bin/sh
# Rend les notes isolées du modèle (avec d'éventuels réglages -DNOM=valeur),
# les analyse, et les compare aux mesures des vrais enregistrements.
# Usage : tools/flute_compare.sh <real.json> <dossier de travail> [-DVIB_CENTS=12 ...]
set -e
REAL=$1; WORK=$2; shift 2
mkdir -p "$WORK/synth"
cc -O2 -Isrc "$@" -o "$WORK/flute_notes" tools/flute_notes.c src/dsp.c src/fx.c src/instruments.c src/sampler.c src/flute.c -lm
"$WORK/flute_notes" "$WORK/synth"
python3 -I tools/flute_analyze.py "$WORK/synth" "$WORK/synth.json" 2>/dev/null
python3 -I tools/flute_summary.py "$REAL" "$WORK/synth.json"
