#ifndef MICROASM_COMBO_DAC_PROMPT_H
#define MICROASM_COMBO_DAC_PROMPT_H

#include "combodacplay.h"

typedef enum {
    COMBO_DAC_PROMPT_UNRELATED = 0,
    COMBO_DAC_PROMPT_NEEDS_REVIEW,
    COMBO_DAC_PROMPT_COMPLETE
} ComboDacPromptStatus;

typedef struct {
    const char *begin, *end;
} ComboDacPromptSpan;

typedef struct {
    unsigned sample_count, interval_ms, cycle_ms, cycles;
    unsigned char samples[COMBO_DAC_PLAY_MAX_SAMPLES];
    int key, stop_value; /* -1 selects startup or holding the last DAC value, respectively. */
    int trigger_explicit;
    ComboDacPromptSpan start, sample_list, cycle, repeats, stop;
} ComboDacPrompt;

/* Read one DAC sample-table sentence from normalized UTF-8. All spans
 * refer to this same input. A complete sentence leaves next at the separator
 * after the stop value or at end. Review consumes the whole affected sentence
 * through the next hard separator. Only COMPLETE changes out. */
ComboDacPromptStatus combo_dac_prompt_read(const char *text, const char *end,
                                           ComboDacPrompt *out, const char **next,
                                           const char **issue);

#endif
