#ifndef MICROASM_COMBO_PLAY_DRAFT_H
#define MICROASM_COMBO_PLAY_DRAFT_H

#include "comboplay.h"

/* Generate one deterministic UTF-8/LF script and verify it from reset using
 * the rule model. Both output buffers stay intact on failure. Assertions
 * are optional observations of the model, and the search is bounded. */
const char *combo_replay_draft(const ComboSpec *spec, int assertions,
                              char *script, size_t script_capacity,
                              char *report, size_t report_capacity);

#endif
