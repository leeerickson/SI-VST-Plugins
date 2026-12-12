#!/usr/bin/make -f
# Builds all the plugins. Output goes to ./bin
#   make            native build
#   make WINDOWS=true CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++   (cross-compile from Linux)

include dpf/Makefile.base.mk

all: dgl plugins

.PHONY: wasm

# Apply our small DPF patches once (safe to run again)
patch-dpf:
	@for p in patches/*.patch; do \
	  if git -C dpf apply --reverse --check ../$$p 2>/dev/null; then :; \
	  else git -C dpf apply ../$$p && echo "applied $$p"; fi; \
	done

dgl: patch-dpf
	$(MAKE) -C dpf/dgl opengl

plugins: dgl
	$(MAKE) all -C plugins/AudioFixer
	$(MAKE) all -C plugins/RoomEQ
	$(MAKE) all -C plugins/MidVerb
	$(MAKE) all -C plugins/VoiceStudio
	$(MAKE) all -C plugins/MidEcho
	$(MAKE) all -C plugins/Upmixer
	$(MAKE) all -C plugins/Chorus
	$(MAKE) all -C plugins/Flanger
	$(MAKE) all -C plugins/Delay
	$(MAKE) all -C plugins/Reverb
	$(MAKE) all -C plugins/Compressor
	$(MAKE) all -C plugins/EQ
	$(MAKE) all -C plugins/Orbit
	$(MAKE) all -C plugins/Leveler
	$(MAKE) all -C plugins/Limiter
	$(MAKE) all -C plugins/Meter
	$(MAKE) all -C plugins/Harmony
	$(MAKE) all -C plugins/Tune
	$(MAKE) all -C plugins/ChordSender
	$(MAKE) all -C plugins/Talkover

RNNOISE_SRC = denoise rnn rnn_data pitch kiss_fft celt_lpc

test:
	$(CXX) -O2 -std=c++17 -o bin-test-audiofixer test/test_audiofixer.cpp && ./bin-test-audiofixer
	$(CXX) -O2 -std=c++17 -pthread -o bin-test-roomeq test/test_roomeq.cpp && ./bin-test-roomeq
	$(CXX) -O2 -std=c++17 -o bin-test-midverb test/test_midverb.cpp && ./bin-test-midverb
	$(CXX) -O2 -std=c++17 -o bin-test-midecho test/test_midecho.cpp && ./bin-test-midecho
	$(CXX) -O2 -std=c++17 -o bin-test-upmix test/test_upmix.cpp && ./bin-test-upmix
	$(CXX) -O2 -std=c++11 -o bin-test-fx test/test_fx.cpp && ./bin-test-fx
	$(CXX) -O2 -std=c++11 -o bin-test-eq-dynamic test/test_eq_dynamic.cpp && ./bin-test-eq-dynamic
	$(CXX) -O2 -std=c++11 -o bin-test-orbit test/test_orbit.cpp && ./bin-test-orbit
	$(CXX) -O2 -std=c++11 -o bin-test-loudness test/test_loudness.cpp && ./bin-test-loudness
	$(CXX) -O2 -std=c++11 -o bin-test-meter test/test_meter.cpp && ./bin-test-meter
	$(CXX) -O2 -std=c++11 -o bin-test-harmony test/test_harmony.cpp && ./bin-test-harmony
	$(CXX) -O2 -std=c++11 -o bin-test-tune test/test_tune.cpp && ./bin-test-tune
	$(CXX) -O2 -std=c++11 -o bin-test-mono test/test_mono.cpp && ./bin-test-mono
	$(CXX) -O2 -std=c++11 -o bin-test-chordbus test/test_chordbus.cpp -lrt && ./bin-test-chordbus
	$(CXX) -O2 -std=c++11 -o bin-test-talkover test/test_talkover.cpp -lrt && ./bin-test-talkover
	$(CXX) -O2 -std=c++11 -o bin-test-extras test/test_extras.cpp && ./bin-test-extras
	mkdir -p build-test && for f in $(RNNOISE_SRC); do $(CC) -O2 -w -Ithirdparty/rnnoise/include -c thirdparty/rnnoise/src/$$f.c -o build-test/$$f.o || exit 1; done
	$(CXX) -O2 -std=c++17 -Ithirdparty/rnnoise/include -o bin-test-voicestudio test/test_voicestudio.cpp build-test/*.o -lm && ./bin-test-voicestudio

# App modules (WebAssembly) for the Recital Show Player: wasm/build.sh, then their test
wasm:
	wasm/build.sh
	node test/test_wasm.js

# Independent loudness check against pyloudnorm (pip install numpy pyloudnorm)
xcheck:
	$(CXX) -O2 -std=c++11 -o bin-test-xcheck-kmeter test/xcheck/kmeter_cli.cpp
	python3 test/xcheck/xcheck_loudness.py ./bin-test-xcheck-kmeter

clean:
	$(MAKE) clean -C dpf/dgl
	$(MAKE) clean -C plugins/AudioFixer
	$(MAKE) clean -C plugins/RoomEQ
	$(MAKE) clean -C plugins/MidVerb
	$(MAKE) clean -C plugins/VoiceStudio
	$(MAKE) clean -C plugins/MidEcho
	$(MAKE) clean -C plugins/Upmixer
	$(MAKE) clean -C plugins/Chorus
	$(MAKE) clean -C plugins/Flanger
	$(MAKE) clean -C plugins/Delay
	$(MAKE) clean -C plugins/Reverb
	$(MAKE) clean -C plugins/Compressor
	$(MAKE) clean -C plugins/EQ
	$(MAKE) clean -C plugins/Orbit
	$(MAKE) clean -C plugins/Leveler
	$(MAKE) clean -C plugins/Limiter
	$(MAKE) clean -C plugins/Meter
	$(MAKE) clean -C plugins/Harmony
	$(MAKE) clean -C plugins/Tune
	$(MAKE) clean -C plugins/ChordSender
	$(MAKE) clean -C plugins/Talkover
	rm -rf bin build build-test bin-test-*

.PHONY: dgl plugins test xcheck patch-dpf
