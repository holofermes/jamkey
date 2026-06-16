CC      ?= cc
CFLAGS  ?= -O2 -std=c99 -Wall -Wextra -pedantic -Icore -Iapps/cli
LDFLAGS ?= -lm

BUILD := build
CORE  := core/jamkey.c
CLI   := apps/cli/main.c apps/cli/wav.c

.PHONY: all test clean

all: $(BUILD)/jamkey $(BUILD)/libjamkey.a

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/jamkey: $(CORE) $(CLI) core/jamkey.h apps/cli/wav.h | $(BUILD)
	$(CC) $(CFLAGS) $(CORE) $(CLI) -o $@ $(LDFLAGS)

$(BUILD)/jamkey.o: $(CORE) core/jamkey.h | $(BUILD)
	$(CC) $(CFLAGS) -fPIC -c $(CORE) -o $@

$(BUILD)/libjamkey.a: $(BUILD)/jamkey.o
	ar rcs $@ $<

test: $(BUILD)/jamkey
	@./$(BUILD)/jamkey file test/fixtures/c_major.wav --json      | grep -q '"label":"C major"'  || (echo FAIL c_major; exit 1)
	@./$(BUILD)/jamkey file test/fixtures/a_minor.wav --json      | grep -q '"label":"A minor"'  || (echo FAIL a_minor; exit 1)
	@./$(BUILD)/jamkey file test/fixtures/f_sharp_minor.wav --json | grep -q '"label":"F# minor"' || (echo FAIL f_sharp_minor; exit 1)
	@echo "tests passed"

clean:
	rm -rf $(BUILD)
