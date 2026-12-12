#!/bin/sh
# Builds the app modules (bin/wasm/si-audio-fixer.wasm, bin/wasm/si-mid-verb.wasm) from the plugins' own DSP code.
# Needs clang with the wasm32 target, wasi-libc and libc++ for wasm32
#   (Ubuntu 24.04: apt-get install clang lld wasi-libc libc++-18-dev-wasm32 libc++abi-18-dev-wasm32 libclang-rt-18-dev-wasm32).
set -e
cd "$(dirname "$0")"
CXX=${CXX:-clang++}
mkdir -p ../bin/wasm
build() {
  $CXX --target=wasm32-wasi -O2 -std=c++17 -fno-exceptions -fno-rtti -mexec-model=reactor -I../common \
    -Wl,--no-entry -Wl,--strip-all -Wl,-z,stack-size=262144 -Wl,--initial-memory=16777216 -Wl,--max-memory=67108864 \
    -o "../bin/wasm/$2" "$1"
  echo "$2: $(wc -c < "../bin/wasm/$2") bytes"
}
build AudioFixerModule.cpp si-audio-fixer.wasm
build MidVerbModule.cpp si-mid-verb.wasm
