#ifndef MICROASM_COMBO_SEQUENCE_H
#define MICROASM_COMBO_SEQUENCE_H

#include "combo_rules.h"

#define COMBO_WAVE_SEQUENCE_LIMIT 8
#define COMBO_WAVE_PERIOD_MAX_MS 3555

typedef struct {
    int source;      /* 1: KK1+, 2: KK2+. */
    int reset_key;   /* -1: no reset, 0..15: keypad key. */
    int wrap;        /* 0: hold the last period, 1: return to the first. */
    int count;       /* Includes the initial period. */
    int period_ms[COMBO_WAVE_SEQUENCE_LIMIT];
} ComboWaveSequence;

/* Both helpers append atomically and may report the reserved variable slot.
 * Expand preserves a parser draft for subsequent resource planning. Append
 * also validates the complete rule set immediately for the manual block. */
const char *combo_wave_sequence_expand(ComboSpec *spec, const ComboWaveSequence *sequence, int *slot);
const char *combo_wave_sequence_append(ComboSpec *spec, const ComboWaveSequence *sequence, int *slot);

#endif
