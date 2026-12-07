#ifndef MICROASM_COMBO_COMPARE_H
#define MICROASM_COMBO_COMPARE_H

#include "combo_rules.h"
#include "taskbuild.h"

#define COMBO_OPERAND_ADC (COMBO_VAR_LIMIT + 1)

enum ComboCompareOperation {
    COMBO_COMPARE_GE, COMBO_COMPARE_LT, COMBO_COMPARE_GT, COMBO_COMPARE_LE,
    COMBO_COMPARE_EQ, COMBO_COMPARE_NE, COMBO_COMPARE_COUNT
};

typedef struct {
    unsigned left, right, operation;
} ComboOperands;
typedef ComboOperands ComboComparison;

int combo_operands_pack(unsigned left, unsigned right, unsigned operation, unsigned count);
int combo_operands_unpack(int argument, unsigned count, ComboOperands *operands);
unsigned combo_operands_variables(const ComboOperands *operands);
int combo_operands_use_adc(const ComboOperands *operands);
int combo_operands_values(const ComboOperands *operands, const unsigned values[COMBO_VAR_LIMIT],
                          int adc_valid, unsigned adc_value, unsigned *left, unsigned *right);

/* Operands 1..8 address V1..V8. ADC represents the last valid byte sample.
 * Packed rule argument: left << 8 | right << 4 | operation. */
int combo_compare_pack(unsigned left, unsigned right, unsigned operation);
int combo_compare_unpack(int argument, ComboComparison *comparison);
unsigned combo_compare_variables(int argument);
int combo_compare_uses_adc(int argument);
int combo_compare_matches(int argument, const unsigned values[COMBO_VAR_LIMIT],
                          int adc_valid, unsigned adc_value);
void combo_compare_emit(TaskWriter *code, int argument, const char *fail);

#endif
