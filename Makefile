#!/usr/bin/make -f
# Builds all the plugins. Output goes to ./bin
#   make            native build
#   make WINDOWS=true CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++   (cross-compile from Linux)

include dpf/Makefile.base.mk

all: dgl plugins

dgl:
	$(MAKE) -C dpf/dgl opengl

plugins: dgl
	$(MAKE) all -C plugins/AudioFixer
	$(MAKE) all -C plugins/RoomEQ
	$(MAKE) all -C plugins/MidVerb
	$(MAKE) all -C plugins/VoiceStudio
	$(MAKE) all -C plugins/MidEcho

RNNOISE_SRC = denoise rnn rnn_data pitch kiss_fft celt_lpc

test:
	$(CXX) -O2 -std=c++17 -o bin-test-audiofixer test/test_audiofixer.cpp && ./bin-test-audiofixer
	$(CXX) -O2 -std=c++17 -o bin-test-roomeq test/test_roomeq.cpp && ./bin-test-roomeq
	$(CXX) -O2 -std=c++17 -o bin-test-midverb test/test_midverb.cpp && ./bin-test-midverb
	$(CXX) -O2 -std=c++17 -o bin-test-midecho test/test_midecho.cpp && ./bin-test-midecho
	mkdir -p build-test && for f in $(RNNOISE_SRC); do $(CC) -O2 -w -Ithirdparty/rnnoise/include -c thirdparty/rnnoise/src/$$f.c -o build-test/$$f.o || exit 1; done
	$(CXX) -O2 -std=c++17 -Ithirdparty/rnnoise/include -o bin-test-voicestudio test/test_voicestudio.cpp build-test/*.o -lm && ./bin-test-voicestudio

clean:
	$(MAKE) clean -C dpf/dgl
	$(MAKE) clean -C plugins/AudioFixer
	$(MAKE) clean -C plugins/RoomEQ
	$(MAKE) clean -C plugins/MidVerb
	$(MAKE) clean -C plugins/VoiceStudio
	$(MAKE) clean -C plugins/MidEcho
	rm -rf bin build build-test bin-test-*

.PHONY: dgl plugins test
