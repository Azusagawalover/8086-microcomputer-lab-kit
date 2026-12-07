#ifndef MICROASM_COMBO_GESTURE_ASM_H
#define MICROASM_COMBO_GESTURE_ASM_H

#include "combo.h"
#include "combogestures.h"

/* Observe the raw/stability fields from the existing scanner after its one
 * scan. The bulk collector receives AL from the validated PIT collection. */
void combo_gesture_emit_data(const ComboGestureConfig *config, ComboAsm *assembly);
void combo_gesture_emit_observe(int led, TaskWriter *code);
void combo_gesture_emit_collect(TaskWriter *code);
void combo_gesture_emit_dispatch(int short_event, int long_event, int repeat_event, TaskWriter *code);
void combo_gesture_emit_helpers(int pit_irq, TaskWriter *code);

#endif
