#ifndef MICROASM_COMBO_CLOCKS_H
#define MICROASM_COMBO_CLOCKS_H

#include "combo.h"

/* Slot 2 or 3. A legacy configuration with both endpoints zero uses 10 -> 0. */
void combo_clock_range(const ComboSpec *spec, int slot, int *first, int *last);

/* The collector supplies one shared C_PITQ. Synchronize before consuming a
 * queued tick, and also on iterations where no ticks are pending. Then call
 * tick once per consumed tick. Dispatch simultaneous completions by slot. */
void combo_clock_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly);
void combo_clock_action(const ComboRule *rule, TaskWriter *code);
void combo_clock_sync(const ComboPlan *plan, TaskWriter *code);
void combo_clock_tick(const ComboPlan *plan, TaskWriter *code);
void combo_clock_done(const ComboPlan *plan, unsigned events, TaskWriter *code);
void combo_clock_helpers(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *code);

#endif
