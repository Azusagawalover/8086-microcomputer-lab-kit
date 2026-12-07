#ifndef MICROASM_COMBO_DAC_PLAY_H
#define MICROASM_COMBO_DAC_PLAY_H

#include "taskbuild.h"

#define COMBO_DAC_PLAY_MAX_SAMPLES 32u
#define COMBO_DAC_PLAY_MAX_CYCLES 65535u

enum ComboDacPlayResult {
    COMBO_DAC_PLAY_WRITE = 1,
    COMBO_DAC_PLAY_DONE = 2
};

enum ComboDacPauseMode {
    COMBO_DAC_PAUSE = 0, COMBO_DAC_RESUME, COMBO_DAC_PAUSE_TOGGLE
};

typedef struct {
    unsigned index, remaining_cycles;
    int stop_value, playing, done, reverse, paused;
} ComboDacPlayback;

/* A stop value of -1 retains the latest DAC output. */
const char *combo_dac_play_validate_table(const unsigned char *samples, unsigned count);
const char *combo_dac_play_validate_start(unsigned cycles, int stop_value);
const char *combo_dac_play_validate_stop(int stop_value);

/* Start arms the first sample for the next step. The terminal step follows
 * the final sample so that sample receives the same dwell as the others.
 * Output changes only when the result includes COMBO_DAC_PLAY_WRITE.
 * Invalid parameters leave the state unchanged. A manual stop cancels done. */
const char *combo_dac_play_start(ComboDacPlayback *state, unsigned cycles, int stop_value);
const char *combo_dac_play_start_reverse(ComboDacPlayback *state, unsigned cycles, int stop_value);
/* Returns 1 only for a paused-to-playing transition. Holds DAC output and
 * logical position. The caller anchors the next scheduled dwell on resume. */
int combo_dac_play_pause(ComboDacPlayback *state, int mode);
unsigned combo_dac_play_step(ComboDacPlayback *state, const unsigned char *samples,
                             unsigned count, unsigned *output);
unsigned combo_dac_play_stop(ComboDacPlayback *state, int stop_value, unsigned *output);

/* Emit the matching state machine. DAC_WRITE accepts the sample in AL. The
 * pending emitter is optional and consumes natural completion exactly once. */
void combo_dac_play_emit_data(TaskWriter *data, TaskWriter *init,
                             const unsigned char *samples, unsigned count);
void combo_dac_play_emit_start(TaskWriter *code, unsigned cycles, int stop_value);
void combo_dac_play_emit_start_reverse(TaskWriter *code, unsigned cycles, int stop_value);
/* Preserves AX, sets CF only for an actual resume. */
void combo_dac_play_emit_pause(TaskWriter *code, int mode);
void combo_dac_play_emit_step(TaskWriter *code);
void combo_dac_play_emit_stop(TaskWriter *code, int stop_value);
void combo_dac_play_emit_helpers(TaskWriter *code);
void combo_dac_play_emit_pending(TaskWriter *code, int event_number);

#endif
