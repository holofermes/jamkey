/* jamkey CLI. SPDX-License-Identifier: MIT */
#include "jamkey.h"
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
}

static void print_human(const JamKeyResult *r) {
    printf("%-9s  confidence %.2f   alt: %s %s, %s %s\n",
           r->label, r->confidence,
           jamkey_note_name(r->second_tonic), mode_name(r->second_is_minor),
           jamkey_note_name(r->third_tonic), mode_name(r->third_is_minor));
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
    if (as_json) {
        print_json(&result);
    } else {
        print_human(&result);
    }
    return 0;
}

static void usage(void) {
    fprintf(stderr,
            "jamkey - real-time musical key detection\n"
            "\n"
            "usage:\n"
            "  jamkey file <path.wav> [--json]   detect the key of a WAV file\n"
            "\n"
            "(live mic / rolling mode is provided by the library API:\n"
            " jamkey_stream_init / jamkey_stream_push)\n");
}

int main(int argc, char **argv) {
    if (argc >= 3 && strcmp(argv[1], "file") == 0) {
        int as_json = (argc >= 4 && strcmp(argv[3], "--json") == 0);
        return cmd_file(argv[2], as_json);
    }
    usage();
    return 2;
}
