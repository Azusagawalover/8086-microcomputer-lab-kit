#ifndef MICROASM_COMBO_DAC_INPUT_H
#define MICROASM_COMBO_DAC_INPUT_H

#include <stddef.h>
#include "combodacplay.h"

#define COMBO_DAC_INPUT_TEXT_CAPACITY (6u * COMBO_DAC_PLAY_MAX_SAMPLES + 1u)

typedef enum {
    COMBO_DAC_INPUT_OK = 0,
    COMBO_DAC_INPUT_EMPTY,
    COMBO_DAC_INPUT_SYNTAX,
    COMBO_DAC_INPUT_RANGE,
    COMBO_DAC_INPUT_TOO_MANY,
    COMBO_DAC_INPUT_ARGUMENT
} ComboDacInputStatus;

typedef struct {
    unsigned sample;
    size_t offset;
} ComboDacInputLocation;

/* The destination must have room for COMBO_DAC_PLAY_MAX_SAMPLES bytes.
 * On failure, samples and count are unchanged. The optional error location
 * identifies the one-based sample and zero-based byte offset. */
ComboDacInputStatus combo_dac_input_parse(const char *text, unsigned char *samples,
                                         unsigned *count, ComboDacInputLocation *where);

/* Format as MASM-style hex literals, eight samples per line. A zero result
 * leaves the destination unchanged. */
int combo_dac_input_format(char *text, size_t capacity, const unsigned char *samples,
                           unsigned count);

#endif
