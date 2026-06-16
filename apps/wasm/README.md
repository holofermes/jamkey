# jamkey — WebAssembly target (planned)

Compile the core to WASM with emscripten and drive it from Web Audio:

    emcc ../../core/jamkey.c jamkey_wasm.c -O3 -Icore \
      -s EXPORTED_FUNCTIONS='["_jamkey_stream_init","_jamkey_stream_push",...]' \
      -s MODULARIZE -o jamkey.js

The core is pure C99 with no platform deps, so it compiles to WASM unchanged.
Plan: `jamkey_wasm.c` exports detect/stream; a small TS wrapper feeds getUserMedia /
AudioWorklet buffers into `jamkey_stream_push` and renders the key.
