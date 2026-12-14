#!/bin/sh
# Compiles the engine to WebAssembly. Needs Emscripten (emcc).
set -e
cd "$(dirname "$0")/.."
emcc -std=c++20 -O2 -I. web/bindings.cpp Order.cpp Orderbook.cpp -o docs/engine.js \
  -sSINGLE_FILE=1 -sENVIRONMENT=web -sEXPORTED_RUNTIME_METHODS=cwrap
