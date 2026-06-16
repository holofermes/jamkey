/* Live microphone capture for the jamkey CLI (miniaudio). SPDX-License-Identifier: MIT */
#ifndef JAMKEY_MIC_H
#define JAMKEY_MIC_H

#include <stddef.h>

/* Called every hop with the mono float audio captured since the last hop. */
typedef void (*jamkey_hop_fn)(const float *samples, size_t count, void *user);

/* Capture mono float32 from the default input device at sample_rate, invoking on_hop
 * every hop_seconds with the audio accumulated since the previous call. Runs until
 * SIGINT (Ctrl-C). Returns 0 on success, non-zero if the device could not be opened. */
int jamkey_mic_capture(int sample_rate, float hop_seconds, jamkey_hop_fn on_hop, void *user);

#endif /* JAMKEY_MIC_H */
