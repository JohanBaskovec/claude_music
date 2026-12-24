# Build 100% pure C collaborative studio:
#   1. studio/build/studio.wasm  (clang --target=wasm32 freestanding, zero libc/Emscripten)
#   2. studio/build/assets_gen.h (embedded HTML/JS/WASM via pure-C mkassets)
#   3. bin/studio                (single standalone Linux ELF binary, zero runtime deps)

CC        ?= cc
WASM_CC   ?= clang
CFLAGS    ?= -O2 -std=gnu11 -Wall -Wextra
WASMFLAGS ?= --target=wasm32 -O2 -Wall -Wextra -fno-builtin --no-standard-libraries \
             -Wl,--no-entry -Wl,--export-dynamic -Wl,--initial-memory=16777216

HEADERS = studio_math.h studio_model.h studio_dsp.h studio_json.h
ASSETS  = web/index.html web/bridge.js web/worklet.js build/studio.wasm

all: ../bin/studio

build:
	@mkdir -p build

build/studio.wasm: studio_ui.c $(HEADERS) | build
	$(WASM_CC) $(WASMFLAGS) -o $@ studio_ui.c

build/mkassets: mkassets.c | build
	$(CC) $(CFLAGS) -o $@ mkassets.c

build/assets_gen.h: build/mkassets $(ASSETS)
	./build/mkassets $@ \
		index_html  web/index.html \
		bridge_js   web/bridge.js \
		worklet_js  web/worklet.js \
		studio_wasm build/studio.wasm

../bin/studio: server.c $(HEADERS) build/assets_gen.h
	@mkdir -p ../bin
	$(CC) $(CFLAGS) -I. -Ibuild -pthread -o $@ server.c -lm

clean:
	rm -rf build ../bin/studio

.PHONY: all clean
