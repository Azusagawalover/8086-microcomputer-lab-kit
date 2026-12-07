#ifndef MICROASM_COMBO_SRAM_CAPTURE_H
#define MICROASM_COMBO_SRAM_CAPTURE_H

#include "combosramindexed.h"

typedef struct {
    unsigned mask, index_slot, limit;
    unsigned source[COMBO_SRAM_RECORDS];
    int adc, advance;
} ComboSramCapture;

typedef struct {
    unsigned offset, width, value, next_index;
    unsigned write_count;
    ComboSramWrite writes[COMBO_SRAM_RECORDS];
} ComboSramCaptureResult;

/* arg = index variable (V1..V8) in bits 7..4, selected R1..R4 in bits 3..0.
 * Bit 8 advances the index after a complete capture. extra stores one
 * four-bit value source per R1..R4, in ascending order.
 * Sources: 0 current value, 1..8 Vn, 9 latest valid ADC. Unselected fields
 * must be zero. Layout planning validates the byte ranges and overlap first. */
const char *combo_sram_capture_access(const ComboSramLayout *layout, int arg, int extra,
                                     ComboSramCapture *access);
unsigned combo_sram_capture_slots(int arg, int extra);
int combo_sram_capture_adc(int arg, int extra);
void combo_sram_capture_track(ComboSramLayout *layout, const ComboSramCapture *access);

/* Values are mapped as source numbers above, including slot 0 and ADC slot 9.
 * Return 0 with memory, marks and result unchanged on any preflight failure.
 * Return 1 after the selected fields are written. Offset, width and value
 * describe the last field (value before truncation). The writes array holds
 * committed values in ascending record order, truncated to each field width.
 * next_index is the resulting shared index. */
int combo_sram_capture_run(const ComboSramLayout *layout, const ComboSramSparsePlan *sparse,
                           ComboSramValidity *valid, const ComboSramCapture *access,
                           const unsigned values[COMBO_SRAM_VALUE_ADC + 1u], int adc_valid,
                           unsigned char memory[COMBO_SRAM_BYTES], ComboSramCaptureResult *result);

void combo_sram_capture_emit(unsigned row, TaskWriter *code);
void combo_sram_capture_helper(const ComboSramLayout *layout, const ComboSramSparsePlan *sparse,
                               const ComboSramCapture *access, unsigned row, TaskWriter *code);
void combo_sram_capture_describe(int arg, int extra, TaskWriter *code);

#endif
