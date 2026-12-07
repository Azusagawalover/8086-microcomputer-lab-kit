#ifndef MICROASM_COMBO_VARS_H
#define MICROASM_COMBO_VARS_H

#include "combo.h"

/* Slots are one-based. The fallback buffer holds the default label. */
const char *combo_var_name(const ComboSpec *spec, int slot, char fallback[8]);

/* The planner validates all slot references and collects them in plan->vars. */
void combo_var_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly);
void combo_var_action(const ComboRule *rule, int index, TaskWriter *code);

/* Each watched slot dispatches at most once per main-loop pass. */
void combo_var_watch(const ComboSpec *spec, TaskWriter *code);

#endif
