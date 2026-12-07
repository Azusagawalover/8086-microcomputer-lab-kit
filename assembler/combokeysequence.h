#ifndef MICROASM_COMBO_KEY_SEQUENCE_H
#define MICROASM_COMBO_KEY_SEQUENCE_H

#include "combomodes.h"

#define COMBO_KEY_SEQUENCE_LIMIT 8u
#define COMBO_KEY_SEQUENCE_ACTION_LIMIT 4u

typedef struct {
    unsigned key_count, key[COMBO_KEY_SEQUENCE_LIMIT], duration_ms;
    int reset_wrong;
    unsigned success_count, timeout_count;
    ComboModeAction success[COMBO_KEY_SEQUENCE_ACTION_LIMIT];
    ComboModeAction timeout[COMBO_KEY_SEQUENCE_ACTION_LIMIT];
} ComboKeySequence;

typedef struct {
    int stage_slot, snapshot_slot, delay_slot;
    int boot_row, snapshot_row, key_row[COMBO_KEY_SEQUENCE_LIMIT];
    int wrong_row, success_row, timeout_row;
} ComboKeySequenceInfo;

/* One complete-duration window begins on the first accepted key. Every
 * press takes one stage at most; a wrong press either does nothing or
 * cancels the attempt. An accepted final key wins on the expiry pass.
 * Result rows are zero-based (-1 for an omitted branch or output). On
 * failure the specification and optional result are unchanged. */
const char *combo_key_sequence_expand(ComboSpec *spec, const ComboKeySequence *sequence,
                                      ComboKeySequenceInfo *result);

#endif
