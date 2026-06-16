/*
 * jamkey — real-time musical key detection.
 *
 * A dependency-free C99 engine: mono float samples in, a 24-class key
 * (12 tonics x major/minor) out. No heap allocation, no file I/O, no platform
 * dependencies — the same core runs on a desktop CLI, in WebAssembly, and on a
 * microcontroller.
 *
 * Pipeline: hann window -> radix-2 FFT -> magnitude spectrum -> spectral peaks
 * -> HPCP (12-bin chroma) -> key-profile template match.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef JAMKEY_H
#define JAMKEY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JAMKEY_NOTE_COUNT 12
#define JAMKEY_LABEL_SIZE 16
#define JAMKEY_MAX_FRAME_SIZE 8192

typedef enum JamKeyStatus {
    JAMKEY_OK = 0,
    JAMKEY_ERR_NULL = -1,
    JAMKEY_ERR_TOO_SHORT = -2,
    JAMKEY_ERR_BAD_CONFIG = -3
} JamKeyStatus;

typedef struct JamKeyConfig {
    int sample_rate;
    int frame_size; /* power of two, <= JAMKEY_MAX_FRAME_SIZE (default 4096) */
    int hop_size;   /* default 4096 (non-overlapping) */
} JamKeyConfig;

typedef struct JamKeyResult {
    int tonic;       /* 0=C, 1=C#, ... 11=B */
    int is_minor;
    float confidence;
    float best_score;
    float second_score;
    float chroma[JAMKEY_NOTE_COUNT];
    char label[JAMKEY_LABEL_SIZE]; /* e.g. "F# minor" */
    int second_tonic;
    int second_is_minor;
    float third_score;
    int third_tonic;
    int third_is_minor;
    int profile; /* which profile family won: 0=Albrecht, 1=Sha'ath */
} JamKeyResult;

/*
 * Streaming detector: integrates per-frame chroma into an exponential moving
 * average (a rolling accumulator) so a long effective window is maintained with
 * O(1) state, with hysteresis so the reported key does not flicker. Intended for
 * live input arriving in small hops.
 */
typedef struct JamKeyStream {
    JamKeyConfig config;
    float alpha;      /* per-frame EMA retention, derived from the integration time */
    float hysteresis; /* score margin a new key must beat to replace the shown key */
    float chroma[JAMKEY_NOTE_COUNT];
    int initialized;
    int frames_seen;
    int has_current;
    int cur_tonic;
    int cur_is_minor;
    int carry_len;
    float carry[JAMKEY_MAX_FRAME_SIZE];
} JamKeyStream;

/* Default config for a sample rate: frame_size = hop_size = 4096. */
JamKeyConfig jamkey_default_config(int sample_rate);

/* Batch detection over a whole buffer of mono float samples. */
JamKeyStatus jamkey_detect(
    const float *samples,
    size_t sample_count,
    const JamKeyConfig *config,
    JamKeyResult *result
);

/* Rolling/streaming detection.
 * integration_seconds sets the effective averaging window; hysteresis_margin is the
 * correlation margin required to switch the displayed key. Push successive hops of
 * audio; each push returns the current (hysteresis-stabilized) estimate. */
void jamkey_stream_init(
    JamKeyStream *stream,
    const JamKeyConfig *config,
    float integration_seconds,
    float hysteresis_margin
);

JamKeyStatus jamkey_stream_push(
    JamKeyStream *stream,
    const float *samples,
    size_t count,
    JamKeyResult *result
);

/* ABI helpers (size of opaque-ish structs, for bindings). */
size_t jamkey_result_size(void);
size_t jamkey_stream_size(void);

/* "C", "C#", ... "B", or "?" out of range. */
const char *jamkey_note_name(int tonic);

#ifdef __cplusplus
}
#endif

#endif /* JAMKEY_H */
