# Chaque fichier songs/<nom>.c est un morceau : make produit out/<nom>.mp3
CC      ?= cc
CFLAGS  ?= -O2 -std=gnu11 -Wall -Wextra
CFLAGS  += -Isrc
LDLIBS  = -lm

ENGINE  = src/dsp.c src/fx.c src/instruments.c src/sampler.c src/flute.c src/jazz.c
SONGS   = $(basename $(notdir $(wildcard songs/*.c)))

PARTITA = bwv1013_allemande bwv1013_corrente bwv1013_sarabande bwv1013_bourree

all: $(SONGS:%=out/%.mp3) $(PARTITA:%=out/%.mp3)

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

# Partita BWV 1013 complète jouée par le modèle
out/bwv1013_allemande.wav: bin/play_score scores/bwv1013_allemande.txt
	@mkdir -p out
	./bin/play_score scores/bwv1013_allemande.txt 66 $@

out/bwv1013_corrente.wav: bin/play_score scores/bwv1013_corrente.txt
	@mkdir -p out
	./bin/play_score scores/bwv1013_corrente.txt 130 $@ 0.4

out/bwv1013_sarabande.wav: bin/play_score scores/bwv1013_sarabande.txt
	@mkdir -p out
	./bin/play_score scores/bwv1013_sarabande.txt 54 $@ 0.75

out/bwv1013_bourree.wav: bin/play_score scores/bwv1013_bourree.txt
	@mkdir -p out
	./bin/play_score scores/bwv1013_bourree.txt 136 $@ 0.35

out/%.wav: bin/%
	@mkdir -p out
	./bin/$* $@

out/%.mp3: out/%.wav
	ffmpeg -y -loglevel error -i $< -codec:a libmp3lame -q:a 0 $@

studio:
	$(MAKE) -C studio all

clean:
	rm -rf bin out/*.wav studio/build

.PHONY: all clean studio
.PRECIOUS: out/%.wav bin/%
