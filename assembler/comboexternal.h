#ifndef MICROASM_COMBO_EXTERNAL_H
#define MICROASM_COMBO_EXTERNAL_H

#include "combo.h"

#define COMBO_EXT_MIN_PULSES 2u
#define COMBO_EXT_MAX_PULSES 65536u

typedef struct {
    unsigned left;
    int load_pending, done;
} ComboExtState;

/* Physical clock pulses include the first clock that transfers the preload
 * into the counting element. A zero return indicates an invalid window. */
unsigned combo_ext_preload(unsigned pulses);
int combo_ext_model_arm(ComboExtState *state, unsigned pulses);
void combo_ext_model_pulse(ComboExtState *state);
int combo_ext_model_take(ComboExtState *state);

/* Emit these only for an external CLK0 project. The caller supplies the sole
 * MIR route for OUT0 and dispatches C_EXT_DONE after input handling. */
void combo_ext_data(ComboAsm *assembly);
void combo_ext_action(const ComboRule *rule, TaskWriter *code);
void combo_ext_collect(int irq, TaskWriter *code);
void combo_ext_helpers(TaskWriter *code);

#endif
