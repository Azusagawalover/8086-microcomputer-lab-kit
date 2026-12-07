#ifndef MICROASM_COMBO_DELAYS_H
#define MICROASM_COMBO_DELAYS_H

#include "combo.h"

#define COMBO_DELAY_SLOTS 4u
#define COMBO_DELAY_MAX_MS 65535u
#define COMBO_DELAY_MAX_FULL_TICKS 67108ul

typedef struct {
    unsigned left[COMBO_DELAY_SLOTS];
    unsigned skip[COMBO_DELAY_SLOTS];
    unsigned dirty;
    unsigned pending;
    unsigned full;
    unsigned phase;
} ComboDelayState;

/* Slots are numbered 1..4. A new arm replaces any wait or pending completion
 * in that slot. A duration spans a positive whole number of base ticks. */
unsigned combo_delay_ticks(unsigned ms, unsigned tick_ms);
int combo_delay_model_arm(ComboDelayState *state, unsigned slot, unsigned ms, unsigned tick_ms);
/* Whole physical intervals, excluding the first fresh edge used to set phase. */
unsigned long combo_delay_full_ticks(unsigned ms, unsigned reload);
int combo_delay_model_arm_full(ComboDelayState *state, unsigned slot, unsigned ms,
                               unsigned reload, unsigned old);
void combo_delay_model_cancel(ComboDelayState *state, unsigned slot);

/* Synchronize arm requests against the shared queue before beginning a drain
 * and after running completion handlers. Tick once per drained base tick.
 * For each slot in ascending order, take and dispatch immediately so that a
 * handler can cancel another slot before its pending completion is taken. */
void combo_delay_model_sync(ComboDelayState *state, unsigned queued);
void combo_delay_model_tick(ComboDelayState *state);
void combo_delay_model_collect(ComboDelayState *state, unsigned fresh_and_old);
int combo_delay_model_take(ComboDelayState *state, unsigned slot);

/* 'active' contains bit 0 for slot 1 through bit 3 for slot 4.
 * The caller supplies C_PITQ, emits SYNC as above, and calls TICK once per
 * consumed tick. Dispatch completion from the main loop via C_DELAY_EVENT. */
void combo_delay_data(unsigned active, ComboAsm *assembly);
void combo_delay_emit_arm(unsigned slot, unsigned ms, unsigned tick_ms, TaskWriter *code);
void combo_delay_emit_cancel(unsigned slot, TaskWriter *code);
void combo_delay_sync(unsigned active, TaskWriter *code);
void combo_delay_tick(unsigned active, TaskWriter *code);
void combo_delay_done(unsigned active, unsigned event, TaskWriter *code);
void combo_delay_helpers(unsigned active, TaskWriter *code);

/* A full-mode slot consumes validated PIT IRQ batches before the legacy
 * queue is updated. The same slot may still be armed in the original mode. */
void combo_delay_data_full(unsigned active, unsigned full, ComboAsm *assembly);
void combo_delay_emit_arm_full(unsigned slot, unsigned ms, unsigned reload, TaskWriter *code);
void combo_delay_emit_collect(unsigned full, TaskWriter *code);
void combo_delay_helpers_full(unsigned active, unsigned full, int pit_irq, TaskWriter *code);

#endif
