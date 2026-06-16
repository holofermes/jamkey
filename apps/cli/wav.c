/* Minimal dependency-free WAV reader. SPDX-License-Identifier: MIT */
#include "wav.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16(const unsigned char *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

int jamkey_wav_load_mono(const char *path, float **out_samples, size_t *out_count, int *out_sr) {
    FILE *f;
    unsigned char hdr[12];
    int fmt = 0, channels = 0, bits = 0, have_fmt = 0;
    long sr = 0;
    unsigned char *data = NULL;
    size_t data_bytes = 0;
    size_t frames = 0, i;
    int c;
    float *mono = NULL;

    f = fopen(path, "rb");
    if (!f) {
        return -1;
    }
    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        fclose(f);
        return -1;
    }
    for (;;) {
        unsigned char ch[8];
        uint32_t id_size;
        if (fread(ch, 1, 8, f) != 8) {
            break;
        }
        id_size = rd_u32(ch + 4);
        if (memcmp(ch, "fmt ", 4) == 0) {
            unsigned char fb[40];
            uint32_t n = id_size > 40 ? 40 : id_size;
            if (fread(fb, 1, n, f) != n) {
                fclose(f);
                free(data);
                return -1;
            }
            fmt = rd_u16(fb + 0);
            channels = rd_u16(fb + 2);
            sr = (long)rd_u32(fb + 4);
            bits = rd_u16(fb + 14);
            have_fmt = 1;
            if (id_size > n) {
                fseek(f, (long)(id_size - n), SEEK_CUR);
            }
        } else if (memcmp(ch, "data", 4) == 0) {
            data = (unsigned char *)malloc(id_size ? id_size : 1);
            if (!data) {
                fclose(f);
                return -1;
            }
            data_bytes = fread(data, 1, id_size, f);
            break;
        } else {
            fseek(f, (long)(id_size + (id_size & 1)), SEEK_CUR);
        }
    }
    fclose(f);
    if (!have_fmt || !data || channels < 1) {
        free(data);
        return -1;
    }

    if (fmt == 1 && bits == 16) {
        const int16_t *s = (const int16_t *)data;
        frames = data_bytes / (size_t)(2 * channels);
        mono = (float *)malloc(frames * sizeof(float) + 1);
        for (i = 0; i < frames; ++i) {
            long acc = 0;
            for (c = 0; c < channels; ++c) {
                acc += s[i * (size_t)channels + (size_t)c];
            }
            mono[i] = (float)acc / ((float)channels * 32768.0f);
        }
    } else if (fmt == 3 && bits == 32) {
        const float *s = (const float *)data;
        frames = data_bytes / (size_t)(4 * channels);
        mono = (float *)malloc(frames * sizeof(float) + 1);
        for (i = 0; i < frames; ++i) {
            double acc = 0.0;
            for (c = 0; c < channels; ++c) {
                acc += s[i * (size_t)channels + (size_t)c];
            }
            mono[i] = (float)(acc / channels);
        }
    } else if (fmt == 1 && bits == 24) {
        frames = data_bytes / (size_t)(3 * channels);
        mono = (float *)malloc(frames * sizeof(float) + 1);
        for (i = 0; i < frames; ++i) {
            double acc = 0.0;
            for (c = 0; c < channels; ++c) {
                const unsigned char *p = data + (i * (size_t)channels + (size_t)c) * 3;
                int32_t v = ((int32_t)p[0] << 8) | ((int32_t)p[1] << 16) | ((int32_t)p[2] << 24);
                v >>= 8;
                acc += (double)v / 8388608.0;
            }
            mono[i] = (float)(acc / channels);
        }
    } else {
        free(data);
        return -2;
    }
    free(data);
    if (!mono) {
        return -1;
    }
    *out_samples = mono;
    *out_count = frames;
    *out_sr = (int)sr;
    return 0;
}
