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

void jamkey_wav_to_mono(const void *vdata, size_t frames, int channels, int bits, int fmt, float *out) {
    const unsigned char *data = (const unsigned char *)vdata;
    size_t i;
    int c;
    if (fmt == 1 && bits == 16) {
        const int16_t *s = (const int16_t *)vdata;
        for (i = 0; i < frames; ++i) {
            long acc = 0;
            for (c = 0; c < channels; ++c) {
                acc += s[i * (size_t)channels + (size_t)c];
            }
            out[i] = (float)acc / ((float)channels * 32768.0f);
        }
    } else if (fmt == 3 && bits == 32) {
        const float *s = (const float *)vdata;
        for (i = 0; i < frames; ++i) {
            double acc = 0.0;
            for (c = 0; c < channels; ++c) {
                acc += s[i * (size_t)channels + (size_t)c];
            }
            out[i] = (float)(acc / channels);
        }
    } else if (fmt == 1 && bits == 24) {
        for (i = 0; i < frames; ++i) {
            double acc = 0.0;
            for (c = 0; c < channels; ++c) {
                const unsigned char *p = data + (i * (size_t)channels + (size_t)c) * 3;
                int32_t v = ((int32_t)p[0] << 8) | ((int32_t)p[1] << 16) | ((int32_t)p[2] << 24);
                v >>= 8;
                acc += (double)v / 8388608.0;
            }
            out[i] = (float)(acc / channels);
        }
    } else {
        for (i = 0; i < frames; ++i) {
            out[i] = 0.0f;
        }
    }
}

/* Parse RIFF/fmt up to and including the 'data' chunk header. Works on a pipe (uses
 * fread to skip, never fseek). Leaves f positioned at the first PCM byte. */
int jamkey_wav_read_header(FILE *f, int *out_sr, int *out_channels, int *out_bits, int *out_fmt) {
    unsigned char hdr[12];
    int fmt = 0, channels = 0, bits = 0, have_fmt = 0;
    long sr = 0;

    if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) != 0 || memcmp(hdr + 8, "WAVE", 4) != 0) {
        return -1;
    }
    for (;;) {
        unsigned char ch[8];
        uint32_t id_size;
        if (fread(ch, 1, 8, f) != 8) {
            return -1;
        }
        id_size = rd_u32(ch + 4);
        if (memcmp(ch, "fmt ", 4) == 0) {
            unsigned char fb[40];
            uint32_t n = id_size > 40 ? 40 : id_size;
            uint32_t left = id_size > n ? id_size - n : 0;
            if (fread(fb, 1, n, f) != n) {
                return -1;
            }
            fmt = rd_u16(fb + 0);
            channels = rd_u16(fb + 2);
            sr = (long)rd_u32(fb + 4);
            bits = rd_u16(fb + 14);
            have_fmt = 1;
            while (left > 0) {
                unsigned char skip[256];
                uint32_t take = left > sizeof(skip) ? (uint32_t)sizeof(skip) : left;
                if (fread(skip, 1, take, f) != take) {
                    return -1;
                }
                left -= take;
            }
        } else if (memcmp(ch, "data", 4) == 0) {
            if (!have_fmt || channels < 1) {
                return -1;
            }
            *out_sr = (int)sr;
            *out_channels = channels;
            *out_bits = bits;
            *out_fmt = fmt;
            return 0; /* positioned at PCM */
        } else {
            uint32_t left = id_size + (id_size & 1);
            while (left > 0) {
                unsigned char skip[256];
                uint32_t take = left > sizeof(skip) ? (uint32_t)sizeof(skip) : left;
                if (fread(skip, 1, take, f) != take) {
                    return -1;
                }
                left -= take;
            }
        }
    }
}

int jamkey_wav_load_mono(const char *path, float **out_samples, size_t *out_count, int *out_sr) {
    FILE *f;
    int fmt = 0, channels = 0, bits = 0, sr = 0;
    unsigned char ch[8];
    unsigned char *data;
    size_t data_bytes, frames, bytes_per_sample;
    float *mono;

    f = fopen(path, "rb");
    if (!f) {
        return -1;
    }
    if (jamkey_wav_read_header(f, &sr, &channels, &bits, &fmt) != 0) {
        fclose(f);
        return -1;
    }
    /* The data chunk header was consumed by read_header; we re-derive its size by
     * reading to EOF. Simpler: read the remaining bytes. */
    {
        size_t cap = 1 << 20, len = 0;
        data = (unsigned char *)malloc(cap);
        if (!data) {
            fclose(f);
            return -1;
        }
        for (;;) {
            size_t got;
            if (len + (1 << 16) > cap) {
                unsigned char *nb = (unsigned char *)realloc(data, cap * 2);
                if (!nb) {
                    free(data);
                    fclose(f);
                    return -1;
                }
                data = nb;
                cap *= 2;
            }
            got = fread(data + len, 1, 1 << 16, f);
            len += got;
            if (got == 0) {
                break;
            }
        }
        data_bytes = len;
    }
    fclose(f);

    (void)ch;
    bytes_per_sample = (size_t)(bits / 8);
    if (bytes_per_sample == 0 || channels < 1) {
        free(data);
        return -1;
    }
    frames = data_bytes / (bytes_per_sample * (size_t)channels);
    mono = (float *)malloc(frames * sizeof(float) + 1);
    if (!mono) {
        free(data);
        return -1;
    }
    jamkey_wav_to_mono(data, frames, channels, bits, fmt, mono);
    free(data);
    *out_samples = mono;
    *out_count = frames;
    *out_sr = sr;
    return 0;
}
