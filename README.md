# jamkey

Real-time musical **key detection** — point it at music and get the key (e.g. `F# minor`).

A dependency-free **C99 engine**: mono float samples in, a 24-class key (12 tonics ×
major/minor) out. No heap allocation, no file I/O, no platform dependencies in the core
— the same code runs as a desktop CLI, in WebAssembly, and on a microcontroller. MIT
licensed, clean-room (not a port of any GPL library).

```
hann window → radix-2 FFT → spectral peaks → HPCP (12-bin chroma) → key-profile match
```

## Build & run

```bash
make

# whole-file detection
./build/jamkey file song.wav
./build/jamkey file song.wav --json

# live rolling detection from the microphone (Ctrl-C to stop)
./build/jamkey mic --window 24 --hop 2

# rolling detection simulated by streaming a file in hops (no mic needed)
./build/jamkey stream song.wav --window 24 --hop 2

# rolling detection from RAW PCM on stdin (format set by flags)
some-source | ./build/jamkey stream - --rate 44100 --channels 1 --format s16
```

```
$ ./build/jamkey file song.wav
F# minor   confidence 0.33   alt: A major, C# minor
```

`mic` and `stream` integrate over `--window` seconds but print every `--hop` seconds,
with `--hysteresis` so the shown key stays steady.

### Capturing system audio (what's playing through your speakers)

Pipe your sound server's output into `jamkey stream -` (raw PCM, so the `--format`
must match what the source emits).

**Linux / PipeWire** — capture the monitor of your output sink (`wpctl status` shows
the `*` default sink and its id). The `-P stream.capture.sink=true` is essential:
without it, targeting a sink falls back to your **microphone**.

```bash
pw-record --target <sink-id-or-name> -P stream.capture.sink=true \
  --rate 44100 --channels 1 --format s16 - \
  | ./build/jamkey stream -
```

Verify it's the speakers and not the mic: while it runs, `pw-link -l` should show
`pw-record` fed by `...:monitor_FL/FR`, not by your mic's `capture_MONO`.

**Linux / PulseAudio** — `parec --format=s16le --rate=44100 --channels=1 -d <sink>.monitor | ./build/jamkey stream -`.
**macOS** — route output through a loopback device (BlackHole/Loopback) and use `jamkey mic`.

## Library API

The whole engine is `core/jamkey.h` + `core/jamkey.c` — two files you can drop into any
project. No dependencies beyond the C math library.

```c
#include "jamkey.h"

JamKeyConfig cfg = jamkey_default_config(44100);
JamKeyResult r;
if (jamkey_detect(samples, sample_count, &cfg, &r) == JAMKEY_OK) {
    printf("%s\n", r.label);   /* "F# minor" */
}
```

### Streaming (rolling accumulator)

For live input, integrate over a long window but update continuously, with hysteresis so
the reported key doesn't flicker. O(1) state per update — ideal for MCU/live use.

```c
JamKeyStream s;
jamkey_stream_init(&s, &cfg, /*integration_seconds=*/24.0f, /*hysteresis=*/0.05f);
for (;;) {
    /* feed each new hop of audio as it arrives */
    if (jamkey_stream_push(&s, hop_samples, hop_count, &r) == JAMKEY_OK) {
        show(r.label);
    }
}
```

## Layout

```
core/        the engine — pure C99, zero deps (jamkey.h + jamkey.c)
apps/cli/    the `jamkey` native binary (tiny WAV reader; mic via the stream API)
apps/wasm/   WebAssembly target (emscripten) — planned
apps/mcu/    microcontroller reference glue (I2S/ADC + display) — planned
eval/        ground-truth accuracy harness (dev only)
test/        synthetic known-key fixtures + `make test`
```

## Accuracy

Key detection is inherently bounded — the whole field plateaus in the mid-70s
MIREX-weighted accuracy, and ambiguous/short/noisy material is genuinely hard. jamkey is
a fast, embeddable template detector in that tier: right most of the time, often
musically-close (relative/fifth) when wrong. Treat it as a jamming aid, not an oracle —
and prefer a longer streaming window for stability.

## License

MIT — see `LICENSE`. The **core engine** (`core/`) is an independent implementation with
no third-party code; it uses the Albrecht–Shanahan and Sha'ath key profiles (published
research). The CLI vendors **miniaudio** (`apps/cli/vendor/miniaudio.h`, public-domain /
MIT-0) for microphone capture — permissive and compatible. The library itself depends on
nothing but the C math library.
