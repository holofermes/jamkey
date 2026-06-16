/* Minimal dependency-free WAV reader for the jamkey CLI. SPDX-License-Identifier: MIT */
#ifndef JAMKEY_WAV_H
#define JAMKEY_WAV_H

#include <stddef.h>
#include <stdio.h>

/* Load a whole WAV file as mono float32 (downmixing channels). Supports PCM 16/24-bit
 * and IEEE float32. On success returns 0 and fills *samples (caller frees), *count,
 * *sample_rate. Returns non-zero on error. */
int jamkey_wav_load_mono(const char *path, float **samples, size_t *count, int *sample_rate);

/* Streaming: read a WAV header from an open stream (e.g. a pipe), leaving it positioned
 * at the first PCM sample. Returns 0 on success. The declared data size is not relied
 * upon, so callers read PCM until EOF. */
int jamkey_wav_read_header(FILE *f, int *sample_rate, int *channels, int *bits, int *fmt);

/* Convert `frames` interleaved samples (fmt=1 PCM / 3 float; bits=16/24/32) to mono
 * float32 in out (length >= frames). */
void jamkey_wav_to_mono(const void *data, size_t frames, int channels, int bits, int fmt, float *out);

#endif /* JAMKEY_WAV_H */
