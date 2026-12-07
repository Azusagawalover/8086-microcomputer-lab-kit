#ifndef MICROASM_COMBO_MODES_H
#define MICROASM_COMBO_MODES_H

#include "combo_rules.h"

#define COMBO_MODE_STEP_LIMIT 8
#define COMBO_MODE_ACTION_LIMIT 4

typedef struct {
    int action, arg, extra;
} ComboModeAction;

typedef struct {
    int actions;
    ComboModeAction action[COMBO_MODE_ACTION_LIMIT];
} ComboModeStep;

typedef struct {
    int event, event_arg;  /* Event argument uses the selected event's rule encoding. */
    int reset_key;        /* -1 or a key 0..15 distinct from a keypad trigger. */
    int wrap, count;      /* 0 holds the last stage, 1 wraps to the first. Count is 2..8. */
    ComboModeStep step[COMBO_MODE_STEP_LIMIT];
    ComboRule guard;       /* Only condition fields and logic are used. Zero means no guard. */
    int every;             /* 0 or 1 means every event; 2..65535 aggregate that many events. */
} ComboModeSequence;

int combo_mode_event_supported(int event);
int combo_mode_has_guard(const ComboModeSequence *sequence);

/* Collect explicit variable references from the supplied action tuples. */
unsigned combo_mode_variables(const ComboModeSequence *sequence);

/* Append atomically and reserve a variable unused by both the existing draft and
 * the supplied actions. Resource and cross-rule checks belong to combo_plan.
 *
 * Rows, in order:
 * - Boot VAR_SET to zero followed by the initial stage's CE_CHAIN actions.
 * - Wrap: one VAR_STEP_LIMIT with a negative bound, then for stages 0..count-1
 *   the first action guarded by the new stage and any remaining CE_CHAIN actions.
 * - Hold: for target stages count-1..1, VAR_SET guarded by target-1 followed by
 *   all of the target stage's CE_CHAIN actions.
 * - Optional reset KEY VAR_SET to zero followed by the initial stage's actions.
 * With a guard, both transition forms instead clear a snapshot, capture the
 * old stage if the predicate is true, and advance it with a chain. Outputs are
 * guarded by the saved old stage, from zero through the last eligible stage.
 * Aggregated events use the snapshot form plus an explicit event counter.
 * Guarded and aggregated triggers require separate wording before combining.
 *
 * All transitions use the original event. Reset always reapplies the first
 * stage, including when it is already current. On failure both outputs are intact.
 */
const char *combo_mode_expand(ComboSpec *spec, const ComboModeSequence *sequence, int *stage_slot);

#endif
