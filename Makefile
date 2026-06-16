CC      ?= cc
# Strict flags for our own code; the engine stays warning-clean.
STRICT  := -O2 -std=c99 -Wall -Wextra -pedantic -Icore -Iapps/cli
# Relaxed flags for the vendored miniaudio translation unit (third-party, needs POSIX).
RELAXED := -O2 -Icore -Iapps/cli
# miniaudio dlopens ALSA/PulseAudio at runtime, so only pthread/dl/m are linked.
LDLIBS  ?= -lm -lpthread -ldl

BUILD := build
OBJ   := $(BUILD)/jamkey.o $(BUILD)/main.o $(BUILD)/wav.o $(BUILD)/mic.o

.PHONY: all test clean

all: $(BUILD)/jamkey $(BUILD)/libjamkey.a

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/jamkey.o: core/jamkey.c core/jamkey.h | $(BUILD)
	$(CC) $(STRICT) -fPIC -c core/jamkey.c -o $@

$(BUILD)/main.o: apps/cli/main.c core/jamkey.h apps/cli/wav.h apps/cli/mic.h | $(BUILD)
	$(CC) $(STRICT) -c apps/cli/main.c -o $@

$(BUILD)/wav.o: apps/cli/wav.c apps/cli/wav.h | $(BUILD)
	$(CC) $(STRICT) -c apps/cli/wav.c -o $@

$(BUILD)/mic.o: apps/cli/mic.c apps/cli/mic.h apps/cli/vendor/miniaudio.h | $(BUILD)
	$(CC) $(RELAXED) -c apps/cli/mic.c -o $@

$(BUILD)/jamkey: $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDLIBS)

$(BUILD)/libjamkey.a: $(BUILD)/jamkey.o
	ar rcs $@ $<

test: $(BUILD)/jamkey
	@./$(BUILD)/jamkey file test/fixtures/c_major.wav --json       | grep -q '"label":"C major"'  || (echo FAIL c_major; exit 1)
	@./$(BUILD)/jamkey file test/fixtures/a_minor.wav --json       | grep -q '"label":"A minor"'  || (echo FAIL a_minor; exit 1)
	@./$(BUILD)/jamkey file test/fixtures/f_sharp_minor.wav --json | grep -q '"label":"F# minor"' || (echo FAIL f_sharp_minor; exit 1)
	@./$(BUILD)/jamkey stream test/fixtures/a_minor.wav --window 12 --hop 2 --json | tail -1 | grep -q '"label":"A minor"' || (echo FAIL stream; exit 1)
	@echo "tests passed"

clean:
	rm -rf $(BUILD)
