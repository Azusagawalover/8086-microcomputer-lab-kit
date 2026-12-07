#ifndef MICROASM_COMBO_ARITH_H
#define MICROASM_COMBO_ARITH_H

#include "combocompare.h"

enum ComboArithmeticOperation {
    COMBO_ARITH_ADD, COMBO_ARITH_SUB, COMBO_ARITH_MUL, COMBO_ARITH_DIV, COMBO_ARITH_MOD,
    COMBO_ARITH_COUNT
};

typedef ComboOperands ComboArithmetic;

int combo_arith_pack(unsigned left, unsigned right, unsigned operation);
int combo_arith_unpack(int argument, ComboArithmetic *expression);
unsigned combo_arith_variables(int argument);
int combo_arith_uses_adc(int argument);

/* Invalid ADC input or a zero divisor leaves *result unchanged. */
int combo_arith_eval(int argument, const unsigned values[COMBO_VAR_LIMIT],
                     int adc_valid, unsigned adc_value, unsigned *result);
void combo_arith_emit(TaskWriter *code, int destination, int argument, int row);

#endif
