#ifndef MICROASM_COMBO_BLOCKS_H
#define MICROASM_COMBO_BLOCKS_H

#include "combo_rules.h"

#define COMBO_BLOCK_FIELDS 8
#define COMBO_BLOCK_KEYS_DEFAULT "A B C"
#define COMBO_BLOCK_BAND_COUNTS_DEFAULT "1/1"

enum ComboBlockKind { COMBO_BLOCK_NUMBER, COMBO_BLOCK_KEY, COMBO_BLOCK_KEYS, COMBO_BLOCK_BAND_COUNTS };
enum ComboBlockIndex {
    COMBO_BLOCK_TIMER, COMBO_BLOCK_SECONDS, COMBO_BLOCK_ADC_PERIOD,
    COMBO_BLOCK_ADC_DISPLAY, COMBO_BLOCK_ADC_STORE, COMBO_BLOCK_FINISH_BLINK,
    COMBO_BLOCK_LED_FLOW, COMBO_BLOCK_ADC_DAC, COMBO_BLOCK_DAC_WAVE,
    COMBO_BLOCK_SRAM_VERIFY, COMBO_BLOCK_SRAM_RESULT, COMBO_BLOCK_DISPLAY_KEY,
    COMBO_BLOCK_AUX_CLOCK, COMBO_BLOCK_AUX_DISPLAY, COMBO_BLOCK_ADC_STATS,
    COMBO_BLOCK_KEY_PHASE, COMBO_BLOCK_CLOCK_PHASE,
    COMBO_BLOCK_ADC_MEAN, COMBO_BLOCK_PIT_WAVE, COMBO_BLOCK_PULSE_COUNT,
    COMBO_BLOCK_DELAY, COMBO_BLOCK_DISPLAY_SCROLL, COMBO_BLOCK_DIGIT_FORM,
    COMBO_BLOCK_EXT_CLOCK, COMBO_BLOCK_SRAM_RECORD, COMBO_BLOCK_SRAM_RECORD_KEYS,
    COMBO_BLOCK_ADC_BATCH, COMBO_BLOCK_ADC_BATCH_BIND,
    COMBO_BLOCK_DAC_TABLE, COMBO_BLOCK_SRAM_CAPTURE, COMBO_BLOCK_SRAM_GROUP_READ,
    COMBO_BLOCK_ADC_BAND, COMBO_BLOCK_KEY_SEQUENCE,
    COMBO_BLOCK_COUNT
};

typedef struct {
    const char *name;
    int kind, initial, minimum, maximum;
} ComboBlockField;

typedef struct {
    const char *name, *description;
    int fields, rules;
    ComboBlockField field[COMBO_BLOCK_FIELDS];
} ComboBlock;

int combo_block_count(void);
const ComboBlock *combo_block_info(int index);

/* NULL values selects the published defaults. Return a message on failure;
 * the rule list, question and hardware settings stay intact. */
const char *combo_block_append(ComboSpec *spec, int index,
                               const int values[COMBO_BLOCK_FIELDS]);
/* One text field is supported for the timed keys or ADC confirmation counts.
 * NULL selects that field's default. Numeric field behavior is unchanged. */
const char *combo_block_append_text(ComboSpec *spec, int index,
                                    const int values[COMBO_BLOCK_FIELDS], const char *text);

#endif
