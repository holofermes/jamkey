/*
 * jamkey core engine. SPDX-License-Identifier: MIT
 *
 * Dependency-free C99: hann window -> radix-2 FFT -> magnitude spectrum ->
 * spectral peaks -> HPCP -> Albrecht/Sha'ath key-profile template match.
 */
#include "jamkey.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Front-end parameters (chosen to track a standard HPCP key front-end). */
#define JAMKEY_MIN_PEAK_FREQ 25.0f
#define JAMKEY_MAX_PEAK_FREQ 3500.0f
#define JAMKEY_MAX_PEAKS 60
#define JAMKEY_PEAK_THRESHOLD 1.0e-4f
#define JAMKEY_REF_FREQ 440.0f

static const char *NOTE_NAMES[JAMKEY_NOTE_COUNT] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

/*
 * Primary key profiles: Albrecht & Shanahan (2013), derived from a large
 * genre-agnostic corpus of tonal music. C-relative pitch-class order.
 */
static const float ALBRECHT_MAJOR_PROFILE[JAMKEY_NOTE_COUNT] = {
    0.238f, 0.006f, 0.111f, 0.006f, 0.137f, 0.094f,
    0.016f, 0.214f, 0.009f, 0.080f, 0.008f, 0.081f
};

static const float ALBRECHT_MINOR_PROFILE[JAMKEY_NOTE_COUNT] = {
    0.220f, 0.006f, 0.104f, 0.123f, 0.019f, 0.103f,
    0.012f, 0.214f, 0.062f, 0.022f, 0.061f, 0.052f
};

/* Secondary profiles: Sha'ath (2011). The higher-correlating family wins. */
static const float SHAATH_MAJOR_PROFILE[JAMKEY_NOTE_COUNT] = {
    6.6f, 2.0f, 3.5f, 2.3f, 4.6f, 4.0f,
    2.5f, 5.2f, 2.4f, 3.7f, 2.3f, 3.4f
};

static const float SHAATH_MINOR_PROFILE[JAMKEY_NOTE_COUNT] = {
    6.5f, 2.7f, 3.5f, 5.4f, 2.6f, 3.5f,
    2.5f, 5.2f, 4.0f, 2.7f, 4.3f, 3.2f
};

JamKeyConfig jamkey_default_config(int sample_rate) {
    JamKeyConfig config;
    config.sample_rate = sample_rate;
    config.frame_size = 4096;
    config.hop_size = 4096;
    return config;
}

const char *jamkey_note_name(int tonic) {
    if (tonic < 0 || tonic >= JAMKEY_NOTE_COUNT) {
        return "?";
    }
    return NOTE_NAMES[tonic];
}

size_t jamkey_result_size(void) {
    return sizeof(JamKeyResult);
}

size_t jamkey_stream_size(void) {
    return sizeof(JamKeyStream);
}

static int is_power_of_two(int n) {
    return n > 0 && (n & (n - 1)) == 0;
}

/* In-place iterative radix-2 Cooley-Tukey FFT. n must be a power of two. */
static void fft_radix2(float *re, float *im, int n) {
    int i;
    int j;
    int k;
    int len;

    for (i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            float tr = re[i];
            float ti = im[i];
            re[i] = re[j];
            im[i] = im[j];
            re[j] = tr;
            im[j] = ti;
        }
    }

    for (len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)M_PI / (float)len;
        float wlen_r = cosf(ang);
        float wlen_i = sinf(ang);
        int half = len >> 1;
        for (i = 0; i < n; i += len) {
            float wr = 1.0f;
            float wi = 0.0f;
            for (k = 0; k < half; ++k) {
                int a = i + k;
                int b = i + k + half;
                float ur = re[a];
                float ui = im[a];
                float vr = re[b] * wr - im[b] * wi;
                float vi = re[b] * wi + im[b] * wr;
                float nwr;
                re[a] = ur + vr;
                im[a] = ui + vi;
                re[b] = ur - vr;
                im[b] = ui - vi;
                nwr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = nwr;
            }
        }
    }
}

typedef struct JamKeyPeak {
    float freq;
    float mag;
} JamKeyPeak;

static int peak_cmp_desc(const void *pa, const void *pb) {
    const JamKeyPeak *a = (const JamKeyPeak *)pa;
    const JamKeyPeak *b = (const JamKeyPeak *)pb;
    if (a->mag < b->mag) {
        return 1;
    }
    if (a->mag > b->mag) {
        return -1;
    }
    return 0;
}

static float dot_zscore(const float *a, const float *b) {
    float ma = 0.0f;
    float mb = 0.0f;
    float va = 0.0f;
    float vb = 0.0f;
    float score = 0.0f;
    int i;

    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        ma += a[i];
        mb += b[i];
    }
    ma /= (float)JAMKEY_NOTE_COUNT;
    mb /= (float)JAMKEY_NOTE_COUNT;

    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        float da = a[i] - ma;
        float db = b[i] - mb;
        va += da * da;
        vb += db * db;
    }

    va = sqrtf(va) + 1e-9f;
    vb = sqrtf(vb) + 1e-9f;
    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        score += ((a[i] - ma) / va) * ((b[i] - mb) / vb);
    }
    return score;
}

static void rotated_profile(const float *profile, int tonic, float *out) {
    int i;
    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        out[(tonic + i) % JAMKEY_NOTE_COUNT] = profile[i];
    }
}

static float clamp01(float value) {
    if (value < 0.0f) {
        return 0.0f;
    }
    if (value > 1.0f) {
        return 1.0f;
    }
    return value;
}

static float calibrated_confidence(float best, float second) {
    if (best <= 0.0f) {
        return 0.0f;
    }
    return clamp01((best - second) / best);
}

static void write_label(JamKeyResult *result, int tonic, int is_minor) {
    const char *note = jamkey_note_name(tonic);
    const char *mode = is_minor ? " minor" : " major";
    size_t pos = 0;
    while (*note && pos + 1 < sizeof(result->label)) {
        result->label[pos++] = *note++;
    }
    while (*mode && pos + 1 < sizeof(result->label)) {
        result->label[pos++] = *mode++;
    }
    result->label[pos] = '\0';
}

static void classify_with_profiles(
    const float *chroma,
    const float *major_profile,
    const float *minor_profile,
    JamKeyResult *result
) {
    float profile[JAMKEY_NOTE_COUNT];
    float best = -1000.0f;
    float second = -1000.0f;
    float third = -1000.0f;
    int best_tonic = 0;
    int best_minor = 0;
    int second_tonic = 0;
    int second_minor = 0;
    int third_tonic = 0;
    int third_minor = 0;
    int tonic;

    for (tonic = 0; tonic < JAMKEY_NOTE_COUNT; ++tonic) {
        float score;
        rotated_profile(major_profile, tonic, profile);
        score = dot_zscore(chroma, profile);
        if (score > best) {
            third = second; third_tonic = second_tonic; third_minor = second_minor;
            second = best; second_tonic = best_tonic; second_minor = best_minor;
            best = score; best_tonic = tonic; best_minor = 0;
        } else if (score > second) {
            third = second; third_tonic = second_tonic; third_minor = second_minor;
            second = score; second_tonic = tonic; second_minor = 0;
        } else if (score > third) {
            third = score; third_tonic = tonic; third_minor = 0;
        }

        rotated_profile(minor_profile, tonic, profile);
        score = dot_zscore(chroma, profile);
        if (score > best) {
            third = second; third_tonic = second_tonic; third_minor = second_minor;
            second = best; second_tonic = best_tonic; second_minor = best_minor;
            best = score; best_tonic = tonic; best_minor = 1;
        } else if (score > second) {
            third = second; third_tonic = second_tonic; third_minor = second_minor;
            second = score; second_tonic = tonic; second_minor = 1;
        } else if (score > third) {
            third = score; third_tonic = tonic; third_minor = 1;
        }
    }

    result->tonic = best_tonic;
    result->is_minor = best_minor;
    result->best_score = best;
    result->second_score = second;
    result->second_tonic = second_tonic;
    result->second_is_minor = second_minor;
    result->third_score = third;
    result->third_tonic = third_tonic;
    result->third_is_minor = third_minor;
    result->confidence = calibrated_confidence(best, second);
    write_label(result, best_tonic, best_minor);
}

/* Best z-score correlation of a given key against a chroma, over both families. */
static float key_score(const float *chroma, int tonic, int is_minor) {
    float prof[JAMKEY_NOTE_COUNT];
    float s1;
    float s2;
    rotated_profile(is_minor ? ALBRECHT_MINOR_PROFILE : ALBRECHT_MAJOR_PROFILE, tonic, prof);
    s1 = dot_zscore(chroma, prof);
    rotated_profile(is_minor ? SHAATH_MINOR_PROFILE : SHAATH_MAJOR_PROFILE, tonic, prof);
    s2 = dot_zscore(chroma, prof);
    return s1 > s2 ? s1 : s2;
}

/*
 * One analysis frame -> 12-bin C-relative unit-max chroma in out.
 * Returns 1 if the frame was non-empty, 0 otherwise. Caller supplies scratch.
 */
static int frame_hpcp(
    const float *frame_samples,
    int n,
    int sample_rate,
    const float *window,
    float *re,
    float *im,
    float *mag,
    JamKeyPeak *peaks,
    float *out
) {
    int half = n / 2;
    int i;
    int k;
    int peak_count = 0;
    int kept;
    float frame_max = 0.0f;
    float log2f_const = logf(2.0f);

    for (i = 0; i < n; ++i) {
        re[i] = frame_samples[i] * window[i];
        im[i] = 0.0f;
    }
    fft_radix2(re, im, n);
    for (k = 0; k <= half; ++k) {
        mag[k] = sqrtf(re[k] * re[k] + im[k] * im[k]);
    }

    for (k = 1; k < half; ++k) {
        if (mag[k] > mag[k - 1] && mag[k] >= mag[k + 1] && mag[k] > JAMKEY_PEAK_THRESHOLD) {
            float denom = mag[k - 1] - 2.0f * mag[k] + mag[k + 1];
            float p = denom != 0.0f ? 0.5f * (mag[k - 1] - mag[k + 1]) / denom : 0.0f;
            float freq = ((float)k + p) * (float)sample_rate / (float)n;
            if (freq >= JAMKEY_MIN_PEAK_FREQ && freq <= JAMKEY_MAX_PEAK_FREQ) {
                peaks[peak_count].freq = freq;
                peaks[peak_count].mag = mag[k] - 0.25f * (mag[k - 1] - mag[k + 1]) * p;
                peak_count++;
            }
        }
    }

    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        out[i] = 0.0f;
    }
    if (peak_count == 0) {
        return 0;
    }
    qsort(peaks, (size_t)peak_count, sizeof(peaks[0]), peak_cmp_desc);
    kept = peak_count < JAMKEY_MAX_PEAKS ? peak_count : JAMKEY_MAX_PEAKS;

    for (i = 0; i < kept; ++i) {
        float freq = peaks[i].freq;
        float pmag = peaks[i].mag;
        float semis = 69.0f + 12.0f * (logf(freq / JAMKEY_REF_FREQ) / log2f_const);
        float pc = fmodf(semis, 12.0f);
        int b;
        if (pc < 0.0f) {
            pc += 12.0f;
        }
        for (b = 0; b < JAMKEY_NOTE_COUNT; ++b) {
            float d = pc - (float)b;
            float ad;
            while (d > 6.0f) { d -= 12.0f; }
            while (d < -6.0f) { d += 12.0f; }
            ad = d < 0.0f ? -d : d;
            if (ad <= 0.5f) {
                out[b] += pmag * cosf(ad / 0.5f * ((float)M_PI / 2.0f));
            }
        }
    }

    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        if (out[i] > frame_max) {
            frame_max = out[i];
        }
    }
    if (frame_max <= 0.0f) {
        return 0;
    }
    for (i = 0; i < JAMKEY_NOTE_COUNT; ++i) {
        out[i] /= frame_max;
    }
    return 1;
}

/* Mean of per-frame unit-max HPCP over all frames, then unit-max. */
static JamKeyStatus extract_chroma(
    const float *samples,
    size_t sample_count,
    const JamKeyConfig *config,
    float *chroma_out
) {
    int n = config->frame_size;
    int frame_count = 0;
    int note;
    size_t offset;
    float window[JAMKEY_MAX_FRAME_SIZE];
    float re[JAMKEY_MAX_FRAME_SIZE];
    float im[JAMKEY_MAX_FRAME_SIZE];
    float mag[JAMKEY_MAX_FRAME_SIZE / 2 + 1];
    JamKeyPeak peaks[JAMKEY_MAX_FRAME_SIZE / 2];
    float acc[JAMKEY_NOTE_COUNT];
    float chroma_max = 0.0f;

    if (!is_power_of_two(n)) {
        return JAMKEY_ERR_BAD_CONFIG;
    }
    for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
        acc[note] = 0.0f;
    }
    for (note = 0; note < n; ++note) {
        window[note] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * (float)note / (float)(n - 1));
    }

    for (offset = 0; offset + (size_t)n <= sample_count; offset += (size_t)config->hop_size) {
        float fh[JAMKEY_NOTE_COUNT];
        if (frame_hpcp(samples + offset, n, config->sample_rate, window, re, im, mag, peaks, fh)) {
            for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
                acc[note] += fh[note];
            }
            frame_count++;
        }
    }

    if (frame_count == 0) {
        return JAMKEY_ERR_TOO_SHORT;
    }
    for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
        acc[note] /= (float)frame_count;
        if (acc[note] > chroma_max) {
            chroma_max = acc[note];
        }
    }
    for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
        chroma_out[note] = chroma_max > 0.0f ? acc[note] / chroma_max : 0.0f;
    }
    return JAMKEY_OK;
}

/* Albrecht/Sha'ath dual classify; profile: 0=Albrecht, 1=Sha'ath. */
static void classify_dual(const float *chroma, JamKeyResult *result, int *profile) {
    JamKeyResult albrecht_result;
    JamKeyResult shaath_result;
    classify_with_profiles(chroma, ALBRECHT_MAJOR_PROFILE, ALBRECHT_MINOR_PROFILE, &albrecht_result);
    classify_with_profiles(chroma, SHAATH_MAJOR_PROFILE, SHAATH_MINOR_PROFILE, &shaath_result);
    if (albrecht_result.best_score >= shaath_result.best_score) {
        *result = albrecht_result;
        *profile = 0;
    } else {
        *result = shaath_result;
        *profile = 1;
    }
}

static int config_ok(const JamKeyConfig *config) {
    return config->sample_rate > 0 && config->frame_size > 32 && config->hop_size > 0 &&
           config->frame_size <= JAMKEY_MAX_FRAME_SIZE && is_power_of_two(config->frame_size);
}

JamKeyStatus jamkey_detect(
    const float *samples,
    size_t sample_count,
    const JamKeyConfig *config,
    JamKeyResult *result
) {
    int note;
    int profile;
    JamKeyStatus status;
    float chroma[JAMKEY_NOTE_COUNT];

    if (!samples || !config || !result) {
        return JAMKEY_ERR_NULL;
    }
    if (!config_ok(config)) {
        return JAMKEY_ERR_BAD_CONFIG;
    }
    if (sample_count < (size_t)config->frame_size) {
        return JAMKEY_ERR_TOO_SHORT;
    }

    memset(result, 0, sizeof(*result));
    status = extract_chroma(samples, sample_count, config, chroma);
    if (status != JAMKEY_OK) {
        return status;
    }
    classify_dual(chroma, result, &profile);
    result->profile = profile;
    for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
        result->chroma[note] = chroma[note];
    }
    return JAMKEY_OK;
}

void jamkey_stream_init(
    JamKeyStream *stream,
    const JamKeyConfig *config,
    float integration_seconds,
    float hysteresis_margin
) {
    float frames_per_sec;
    float n_frames;
    if (!stream || !config) {
        return;
    }
    memset(stream, 0, sizeof(*stream));
    stream->config = *config;
    frames_per_sec = (float)config->sample_rate / (float)config->hop_size;
    n_frames = integration_seconds * frames_per_sec;
    if (n_frames < 1.0f) {
        n_frames = 1.0f;
    }
    stream->alpha = expf(-1.0f / n_frames);
    stream->hysteresis = hysteresis_margin;
}

JamKeyStatus jamkey_stream_push(
    JamKeyStream *stream,
    const float *samples,
    size_t count,
    JamKeyResult *result
) {
    int n;
    int note;
    int profile;
    size_t total;
    size_t pos;
    size_t left;
    size_t kf;
    float window[JAMKEY_MAX_FRAME_SIZE];
    float re[JAMKEY_MAX_FRAME_SIZE];
    float im[JAMKEY_MAX_FRAME_SIZE];
    float mag[JAMKEY_MAX_FRAME_SIZE / 2 + 1];
    JamKeyPeak peaks[JAMKEY_MAX_FRAME_SIZE / 2];
    float frame[JAMKEY_MAX_FRAME_SIZE];
    float fh[JAMKEY_NOTE_COUNT];
    JamKeyResult cand;

    if (!stream || !samples || !result) {
        return JAMKEY_ERR_NULL;
    }
    n = stream->config.frame_size;
    if (!config_ok(&stream->config)) {
        return JAMKEY_ERR_BAD_CONFIG;
    }
    for (note = 0; note < n; ++note) {
        window[note] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * (float)note / (float)(n - 1));
    }

    total = (size_t)stream->carry_len + count;
    pos = 0;
    while (pos + (size_t)n <= total) {
        size_t c;
        for (c = 0; c < (size_t)n; ++c) {
            size_t j = pos + c;
            frame[c] = (j < (size_t)stream->carry_len) ? stream->carry[j]
                                                        : samples[j - (size_t)stream->carry_len];
        }
        if (frame_hpcp(frame, n, stream->config.sample_rate, window, re, im, mag, peaks, fh)) {
            if (!stream->initialized) {
                for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
                    stream->chroma[note] = fh[note];
                }
                stream->initialized = 1;
            } else {
                for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
                    stream->chroma[note] = stream->alpha * stream->chroma[note] +
                                           (1.0f - stream->alpha) * fh[note];
                }
            }
            stream->frames_seen++;
        }
        pos += (size_t)stream->config.hop_size;
    }

    left = total - pos;
    if (left > (size_t)JAMKEY_MAX_FRAME_SIZE) {
        left = (size_t)JAMKEY_MAX_FRAME_SIZE;
    }
    for (kf = 0; kf < left; ++kf) {
        size_t j = pos + kf;
        stream->carry[kf] = (j < (size_t)stream->carry_len) ? stream->carry[j]
                                                           : samples[j - (size_t)stream->carry_len];
    }
    stream->carry_len = (int)left;

    if (!stream->initialized) {
        memset(result, 0, sizeof(*result));
        return JAMKEY_ERR_TOO_SHORT;
    }

    classify_dual(stream->chroma, &cand, &profile);

    if (!stream->has_current) {
        stream->cur_tonic = cand.tonic;
        stream->cur_is_minor = cand.is_minor;
        stream->has_current = 1;
    } else if (!(cand.tonic == stream->cur_tonic && cand.is_minor == stream->cur_is_minor)) {
        float cand_score = key_score(stream->chroma, cand.tonic, cand.is_minor);
        float cur_score = key_score(stream->chroma, stream->cur_tonic, stream->cur_is_minor);
        if (cand_score - cur_score > stream->hysteresis) {
            stream->cur_tonic = cand.tonic;
            stream->cur_is_minor = cand.is_minor;
        }
    }

    *result = cand;
    result->tonic = stream->cur_tonic;
    result->is_minor = stream->cur_is_minor;
    result->profile = profile;
    result->confidence = calibrated_confidence(cand.best_score, cand.second_score);
    write_label(result, stream->cur_tonic, stream->cur_is_minor);
    for (note = 0; note < JAMKEY_NOTE_COUNT; ++note) {
        result->chroma[note] = stream->chroma[note];
    }
    return JAMKEY_OK;
}
