/* Minimal dependency-free WAV reader for the jamkey CLI. SPDX-License-Identifier: MIT */
#ifndef JAMKEY_WAV_H
#define JAMKEY_WAV_H

#include <stddef.h>

/* Load a WAV file as mono float32 (downmixing channels). Supports PCM 16/24-bit
 * and IEEE float32. On success returns 0 and fills *samples (caller frees),
 * *count, *sample_rate. Returns non-zero on error. */
int jamkey_wav_load_mono(const char *path, float **samples, size_t *count, int *sample_rate);

#endif /* JAMKEY_WAV_H */
