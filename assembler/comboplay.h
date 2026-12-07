#ifndef MICROASM_COMBO_PLAY_H
#define MICROASM_COMBO_PLAY_H

#include "combomodel.h"

#define COMBO_PLAYBACK_SCRIPT_CAP 8192u
#define COMBO_PLAYBACK_LINE_LIMIT 128u

/* Replay UTF-8 input from the initial rule model. The script and report
 * buffers must be distinct. Return NULL and replace the model on success.
 * On failure leave the model unchanged and describe diagnostics in report.
 * Display assertions use six digits or underscores for blank positions.
 * PIT assertions check the most recent reload, total reloads or entire
 * retained sequence (up to COMBO_MODEL_PIT_HISTORY reloads).
 * DAC and LED assertions compare counts or exact sequences of rule writes.
 * Keep the first COMBO_MODEL_OUTPUT_HISTORY bytes even when the total is higher.
 * Rule execution counts track action entry, including actions that emit no byte.
 * Delay assertions check remaining ticks, and whether the first fresh edge
 * has arrived in a slot configured to wait the full duration. Periodic checks
 * can inspect task status and remaining whole intervals. Gesture scripts
 * hold a key through tick commands and release one key or all keys.
 * 同轮 gives one pass containing multiple already pending inputs.
 * 检查规则 takes a 1-based row index and checks model action entry. */
const char *combo_playback(const ComboSpec *spec, const char *script, ComboModel *model,
                           char *report, size_t capacity);

#endif
