/* Live microphone capture via miniaudio. SPDX-License-Identifier: MIT */
#define MINIAUDIO_IMPLEMENTATION
#include "vendor/miniaudio.h"

#include "mic.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>

typedef struct AccumBuf {
    ma_mutex mutex;
    int mutex_ok;
    float *buf;
    size_t len;
    size_t cap;
} AccumBuf;

static volatile sig_atomic_t g_stop = 0;

static void on_sigint(int sig) {
    (void)sig;
    g_stop = 1;
}

static void data_callback(ma_device *device, void *output, const void *input, ma_uint32 frame_count) {
    AccumBuf *a = (AccumBuf *)device->pUserData;
    const float *in = (const float *)input;
    (void)output;
    if (!a || !in) {
        return;
    }
    ma_mutex_lock(&a->mutex);
    if (a->len + frame_count > a->cap) {
        size_t ncap = a->cap ? a->cap * 2 : (size_t)frame_count * 4;
        while (ncap < a->len + frame_count) {
            ncap *= 2;
        }
        float *nb = (float *)realloc(a->buf, ncap * sizeof(float));
        if (nb) {
            a->buf = nb;
            a->cap = ncap;
        } else {
            ma_mutex_unlock(&a->mutex);
            return; /* drop this block rather than overrun */
        }
    }
    memcpy(a->buf + a->len, in, (size_t)frame_count * sizeof(float));
    a->len += frame_count;
    ma_mutex_unlock(&a->mutex);
}

int jamkey_mic_capture(int sample_rate, float hop_seconds, jamkey_hop_fn on_hop, void *user) {
    AccumBuf accum;
    ma_device_config config;
    ma_device device;
    ma_uint32 hop_ms;

    memset(&accum, 0, sizeof(accum));

    config = ma_device_config_init(ma_device_type_capture);
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = (ma_uint32)sample_rate;
    config.dataCallback = data_callback;
    config.pUserData = &accum;

    if (ma_device_init(NULL, &config, &device) != MA_SUCCESS) {
        return -1;
    }
    if (ma_mutex_init(&accum.mutex) != MA_SUCCESS) {
        ma_device_uninit(&device);
        return -1;
    }
    accum.mutex_ok = 1;

    signal(SIGINT, on_sigint);
    if (ma_device_start(&device) != MA_SUCCESS) {
        ma_mutex_uninit(&accum.mutex);
        ma_device_uninit(&device);
        return -1;
    }

    hop_ms = (ma_uint32)(hop_seconds * 1000.0f);
    if (hop_ms < 10) {
        hop_ms = 10;
    }
    while (!g_stop) {
        float *snap = NULL;
        size_t n = 0;
        ma_sleep(hop_ms);
        ma_mutex_lock(&accum.mutex);
        if (accum.len > 0) {
            n = accum.len;
            snap = (float *)malloc(n * sizeof(float));
            if (snap) {
                memcpy(snap, accum.buf, n * sizeof(float));
            }
            accum.len = 0;
        }
        ma_mutex_unlock(&accum.mutex);
        if (snap) {
            on_hop(snap, n, user);
            free(snap);
        }
    }

    ma_device_uninit(&device);
    ma_mutex_uninit(&accum.mutex);
    free(accum.buf);
    return 0;
}
