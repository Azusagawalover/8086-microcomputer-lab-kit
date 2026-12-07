#ifndef MICROASM_COMBO_PERIODIC_ASM_H
#define MICROASM_COMBO_PERIODIC_ASM_H

#include "combo.h"
#include "comboperiodic.h"

/* Masks use bits 0..3 for slots 1..4. Positive ARM source is milliseconds;
 * negative source reads the corresponding V1..V8 as milliseconds. */
void combo_periodic_data(unsigned active, ComboAsm *assembly);
void combo_periodic_emit_arm(unsigned slot, int source, unsigned reload, TaskWriter *code);
void combo_periodic_emit_control(unsigned slot, int op, TaskWriter *code);
void combo_periodic_emit_cancel(unsigned slot, TaskWriter *code);
void combo_periodic_emit_collect(unsigned active, TaskWriter *code);
void combo_periodic_emit_dispatch(unsigned active, int event, TaskWriter *code);
void combo_periodic_helpers(unsigned active, unsigned variable, int pit_irq, unsigned reload, TaskWriter *code);

#endif
