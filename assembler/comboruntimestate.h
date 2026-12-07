#ifndef MICROASM_COMBO_RUNTIME_STATE_H
#define MICROASM_COMBO_RUNTIME_STATE_H

#include "combo_rules.h"

#define COMBO_RUNTIME_STATE_TEXT_CAP 64u

enum ComboRuntimePeriodState {
    COMBO_RUNTIME_PERIOD_STOPPED, COMBO_RUNTIME_PERIOD_RUNNING,
    COMBO_RUNTIME_PERIOD_PAUSED, COMBO_RUNTIME_PERIOD_PHASE
};

enum ComboRuntimeDelayState {
    COMBO_RUNTIME_DELAY_IDLE, COMBO_RUNTIME_DELAY_ACTIVE, COMBO_RUNTIME_DELAY_PHASE
};

/* Packed in the existing rule argument: slot in the high byte, state in
 * bits 0..6, logical complement in bit 7. Slots are 1..4. Phase overlaps
 * active/running; a completed delay with no remaining ticks is idle. */
int combo_is_runtime_state(int condition);
int combo_runtime_state_pack(int condition, unsigned slot, unsigned state, int negate);
int combo_runtime_state_unpack(int condition, int packed, unsigned *slot, unsigned *state, int *negate);
const char *combo_runtime_state_name(int condition, unsigned state);
int combo_runtime_state_format(char text[COMBO_RUNTIME_STATE_TEXT_CAP], int condition, int packed);

#endif
