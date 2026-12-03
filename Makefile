#!/usr/bin/make -f
# Builds both plugins. Output goes to ./bin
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

test:
	$(CXX) -O2 -std=c++17 -o bin-test-audiofixer test/test_audiofixer.cpp && ./bin-test-audiofixer
	$(CXX) -O2 -std=c++17 -o bin-test-roomeq test/test_roomeq.cpp && ./bin-test-roomeq
	$(CXX) -O2 -std=c++17 -o bin-test-midverb test/test_midverb.cpp && ./bin-test-midverb

clean:
	$(MAKE) clean -C dpf/dgl
	$(MAKE) clean -C plugins/AudioFixer
	$(MAKE) clean -C plugins/RoomEQ
	$(MAKE) clean -C plugins/MidVerb
	rm -rf bin build bin-test-*

.PHONY: dgl plugins test
