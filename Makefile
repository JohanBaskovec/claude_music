# Chaque fichier songs/<nom>.c est un morceau : make produit out/<nom>.mp3
CC      ?= cc
CFLAGS  ?= -O2 -std=gnu11 -Wall -Wextra
CFLAGS  += -Isrc
LDLIBS  = -lm

ENGINE  = src/dsp.c src/fx.c src/instruments.c src/sampler.c src/flute.c src/jazz.c
SONGS   = $(basename $(notdir $(wildcard songs/*.c)))

all: $(SONGS:%=out/%.mp3) out/bwv1013_allemande.mp3

bin/%: songs/%.c $(ENGINE) src/synth.h
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ songs/$*.c $(ENGINE) $(LDLIBS)

# outils (calibration, rendu d'une partition texte)
bin/%: tools/%.c $(ENGINE) src/synth.h
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ tools/$*.c $(ENGINE) $(LDLIBS)

bin/dtw2: tools/dtw2.c
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# BWV 1013 joué par le modèle, pour comparer à l'enregistrement réel
out/bwv1013_allemande.wav: bin/play_score scores/bwv1013_allemande.txt
	@mkdir -p out
	./bin/play_score scores/bwv1013_allemande.txt 66 $@

out/%.wav: bin/%
	@mkdir -p out
	./bin/$* $@

out/%.mp3: out/%.wav
	ffmpeg -y -loglevel error -i $< -codec:a libmp3lame -q:a 0 $@

clean:
	rm -rf bin out/*.wav

.PHONY: all clean
.PRECIOUS: out/%.wav bin/%
