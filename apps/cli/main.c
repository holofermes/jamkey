/* jamkey CLI. SPDX-License-Identifier: MIT */
#include "jamkey.h"
#include "mic.h"
#include "wav.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *mode_name(int is_minor) {
    return is_minor ? "minor" : "major";
}

static void print_json(const JamKeyResult *r) {
    printf("{\"label\":\"%s\",\"key\":\"%s\",\"mode\":\"%s\",\"confidence\":%.3f,"
           "\"alternatives\":[\"%s %s\",\"%s %s\"],\"profile\":\"%s\"}\n",
           r->label,
           jamkey_note_name(r->tonic), mode_name(r->is_minor), r->confidence,
           jamkey_note_name(r->second_tonic), mode_name(r->second_is_minor),
           jamkey_note_name(r->third_tonic), mode_name(r->third_is_minor),
           r->profile ? "shaath" : "albrecht");
    fflush(stdout);
}

static void print_human(const JamKeyResult *r) {
    printf("%-9s  confidence %.2f   alt: %s %s, %s %s\n",
           r->label, r->confidence,
           jamkey_note_name(r->second_tonic), mode_name(r->second_is_minor),
           jamkey_note_name(r->third_tonic), mode_name(r->third_is_minor));
    fflush(stdout);
}

static void print_result(const JamKeyResult *r, int as_json) {
    if (as_json) {
        print_json(r);
    } else {
        print_human(r);
    }
}

/* --- tiny flag parsing --- */
static int has_flag(int argc, char **argv, const char *name) {
    int i;
    for (i = 0; i < argc; ++i) {
        if (strcmp(argv[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}

static float flag_float(int argc, char **argv, const char *name, float fallback) {
    int i;
    for (i = 0; i < argc - 1; ++i) {
        if (strcmp(argv[i], name) == 0) {
            return (float)atof(argv[i + 1]);
        }
    }
    return fallback;
}

static int flag_int(int argc, char **argv, const char *name, int fallback) {
    int i;
    for (i = 0; i < argc - 1; ++i) {
        if (strcmp(argv[i], name) == 0) {
            return atoi(argv[i + 1]);
        }
    }
    return fallback;
}

static const char *flag_str(int argc, char **argv, const char *name, const char *fallback) {
    int i;
    for (i = 0; i < argc - 1; ++i) {
        if (strcmp(argv[i], name) == 0) {
            return argv[i + 1];
        }
    }
    return fallback;
}

static int cmd_file(const char *path, int as_json) {
    float *samples = NULL;
    size_t count = 0;
    int sr = 0;
    JamKeyConfig config;
    JamKeyResult result;
    JamKeyStatus status;

    if (jamkey_wav_load_mono(path, &samples, &count, &sr) != 0) {
        fprintf(stderr, "jamkey: could not read WAV (PCM16/24 or float32): %s\n", path);
        return 1;
    }
    config = jamkey_default_config(sr);
    status = jamkey_detect(samples, count, &config, &result);
    free(samples);
    if (status != JAMKEY_OK) {
        fprintf(stderr, "jamkey: detection failed (status %d)\n", (int)status);
        return 1;
    }
    print_result(&result, as_json);
    return 0;
}

/* Rolling detection simulated from a file: stream it in hops, like a live source. */
static int cmd_stream(const char *path, float window_s, float hop_s, float hyst, int as_json) {
    float *samples = NULL;
    size_t count = 0, off, hop_n;
    int sr = 0;
    JamKeyConfig config;
    JamKeyStream stream;
    JamKeyResult result;

    if (jamkey_wav_load_mono(path, &samples, &count, &sr) != 0) {
        fprintf(stderr, "jamkey: could not read WAV: %s\n", path);
        return 1;
    }
    config = jamkey_default_config(sr);
    jamkey_stream_init(&stream, &config, window_s, hyst);
    hop_n = (size_t)(hop_s * (float)sr);
    if (hop_n < 1) {
        hop_n = 1;
    }
    for (off = 0; off < count; off += hop_n) {
        size_t n = (off + hop_n <= count) ? hop_n : (count - off);
        if (jamkey_stream_push(&stream, samples + off, n, &result) == JAMKEY_OK) {
            print_result(&result, as_json);
        }
    }
    free(samples);
    return 0;
}

static int parse_format(const char *s, int *bits, int *fmt) {
    if (strcmp(s, "s16") == 0) { *bits = 16; *fmt = 1; return 0; }
    if (strcmp(s, "s24") == 0) { *bits = 24; *fmt = 1; return 0; }
    if (strcmp(s, "f32") == 0) { *bits = 32; *fmt = 3; return 0; }
    return -1;
}

/* Rolling detection from RAW interleaved PCM on stdin. Format is given by flags because
 * a pipe has no header (e.g. `pw-record ... - | jamkey stream -`). */
static int cmd_stream_stdin(int rate, int channels, const char *fmtstr,
                            float window_s, float hop_s, float hyst, int as_json) {
    int sr = rate, bits = 0, fmt = 0;
    size_t hop_n, bytes_per_frame;
    unsigned char *raw;
    float *mono;
    JamKeyConfig config;
    JamKeyStream stream;
    JamKeyResult result;

    if (channels < 1 || rate <= 0 || parse_format(fmtstr, &bits, &fmt) != 0) {
        fprintf(stderr, "jamkey: stdin needs --rate N --channels N --format s16|s24|f32\n");
        return 1;
    }
    config = jamkey_default_config(sr);
    jamkey_stream_init(&stream, &config, window_s, hyst);
    hop_n = (size_t)(hop_s * (float)sr);
    if (hop_n < 1) {
        hop_n = 1;
    }
    bytes_per_frame = (size_t)(bits / 8) * (size_t)channels;
    if (bytes_per_frame == 0) {
        fprintf(stderr, "jamkey: unsupported WAV format on stdin\n");
        return 1;
    }
    raw = (unsigned char *)malloc(hop_n * bytes_per_frame);
    mono = (float *)malloc(hop_n * sizeof(float));
    if (!raw || !mono) {
        free(raw);
        free(mono);
        return 1;
    }
    for (;;) {
        size_t got = fread(raw, bytes_per_frame, hop_n, stdin);
        if (got == 0) {
            break;
        }
        jamkey_wav_to_mono(raw, got, channels, bits, fmt, mono);
        if (jamkey_stream_push(&stream, mono, got, &result) == JAMKEY_OK) {
            print_result(&result, as_json);
        }
    }
    free(raw);
    free(mono);
    return 0;
}

/* Live rolling detection from the microphone. */
typedef struct MicCtx {
    JamKeyStream stream;
    int as_json;
} MicCtx;

static void mic_on_hop(const float *samples, size_t count, void *user) {
    MicCtx *c = (MicCtx *)user;
    JamKeyResult result;
    if (jamkey_stream_push(&c->stream, samples, count, &result) == JAMKEY_OK) {
        print_result(&result, c->as_json);
    }
}

static int cmd_mic(float window_s, float hop_s, float hyst, int as_json) {
    MicCtx ctx;
    JamKeyConfig config = jamkey_default_config(44100);
    int rc;
    ctx.as_json = as_json;
    jamkey_stream_init(&ctx.stream, &config, window_s, hyst);
    fprintf(stderr, "jamkey: listening (integrate %.0fs, hop %.1fs). Ctrl-C to stop.\n",
            window_s, hop_s);
    rc = jamkey_mic_capture(44100, hop_s, mic_on_hop, &ctx);
    if (rc != 0) {
        fprintf(stderr, "jamkey: could not open an input device.\n");
        return 1;
    }
    return 0;
}

static void usage(void) {
    fprintf(stderr,
            "jamkey - real-time musical key detection\n"
            "\n"
            "usage:\n"
            "  jamkey file <path.wav> [--json]\n"
            "      detect the key of a whole file\n"
            "  jamkey stream <path.wav> [--window 24] [--hop 2] [--json]\n"
            "      rolling detection, simulated by streaming the file in hops\n"
            "  jamkey stream - [--rate 44100] [--channels 1] [--format s16] [--window 24] [--hop 2]\n"
            "      rolling detection from RAW PCM on stdin (format s16|s24|f32)\n"
            "      e.g. system audio on PipeWire:\n"
            "        pw-record --target <sink> --rate 44100 --channels 1 --format s16 - \\\n"
            "          | jamkey stream -\n"
            "  jamkey mic [--window 24] [--hop 2] [--json]\n"
            "      rolling detection from the microphone (Ctrl-C to stop)\n"
            "\n"
            "  --window S      integration window in seconds (default 24)\n"
            "  --hop S         seconds between updates (default 2)\n"
            "  --hysteresis H  margin to switch the shown key (default 0.05)\n");
}

int main(int argc, char **argv) {
    int as_json = has_flag(argc, argv, "--json");
    float window_s = flag_float(argc, argv, "--window", 24.0f);
    float hop_s = flag_float(argc, argv, "--hop", 2.0f);
    float hyst = flag_float(argc, argv, "--hysteresis", 0.05f);

    if (argc >= 3 && strcmp(argv[1], "file") == 0) {
        return cmd_file(argv[2], as_json);
    }
    if (argc >= 3 && strcmp(argv[1], "stream") == 0) {
        if (strcmp(argv[2], "-") == 0) {
            int rate = flag_int(argc, argv, "--rate", 44100);
            int channels = flag_int(argc, argv, "--channels", 1);
            const char *fmt = flag_str(argc, argv, "--format", "s16");
            return cmd_stream_stdin(rate, channels, fmt, window_s, hop_s, hyst, as_json);
        }
        return cmd_stream(argv[2], window_s, hop_s, hyst, as_json);
    }
    if (argc >= 2 && strcmp(argv[1], "mic") == 0) {
        return cmd_mic(window_s, hop_s, hyst, as_json);
    }
    usage();
    return 2;
}
