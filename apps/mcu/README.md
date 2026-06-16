# jamkey — microcontroller target (planned)

The core (`core/jamkey.h` + `core/jamkey.c`) is already MCU-shaped: no heap, no file I/O,
no dependencies beyond libm, fixed-size stack scratch. Drop those two files into a
firmware project (Daisy Seed, Teensy 4.x, STM32H7, etc.).

Reference glue to add here: I2S/ADC capture -> `jamkey_stream_push` each hop ->
display the key on an OLED/LED. Swap the bundled radix-2 FFT for a platform FFT
(e.g. CMSIS-DSP) if available.
