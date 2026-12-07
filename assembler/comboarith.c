#include "comboarith.h"

int combo_arith_pack(unsigned left, unsigned right, unsigned operation)
{
    return combo_operands_pack(left, right, operation, COMBO_ARITH_COUNT);
}

int combo_arith_unpack(int argument, ComboArithmetic *expression)
{
    return combo_operands_unpack(argument, COMBO_ARITH_COUNT, expression);
}

unsigned combo_arith_variables(int argument)
{
    ComboArithmetic expression;
    return combo_arith_unpack(argument, &expression) ? combo_operands_variables(&expression) : 0u;
}

int combo_arith_uses_adc(int argument)
{
    ComboArithmetic expression;
    return combo_arith_unpack(argument, &expression) && combo_operands_use_adc(&expression);
}

int combo_arith_eval(int argument, const unsigned values[COMBO_VAR_LIMIT],
                     int adc_valid, unsigned adc_value, unsigned *result)
{
    ComboArithmetic expression;
    unsigned left, right;
    unsigned long value;
    if (!combo_arith_unpack(argument, &expression) ||
        !combo_operands_values(&expression, values, adc_valid, adc_value, &left, &right)) return 0;
    switch (expression.operation) {
    case COMBO_ARITH_ADD: value = (unsigned long)left + right; break;
    case COMBO_ARITH_SUB: value = left < right ? 0 : left - right; break;
    case COMBO_ARITH_MUL: value = (unsigned long)left * right; break;
    case COMBO_ARITH_DIV:
        if (!right) return 0;
        value = left / right;
        break;
    case COMBO_ARITH_MOD:
        if (!right) return 0;
        value = left % right;
        break;
    default: return 0;
    }
    *result = value > 65535ul ? 65535u : (unsigned)value;
    return 1;
}

void combo_arith_emit(TaskWriter *code, int destination, int argument, int row)
{
    ComboArithmetic expression;
    if (destination < 1 || destination > COMBO_VAR_LIMIT || !combo_arith_unpack(argument, &expression)) {
        code->ok = 0;
        return;
    }
    if (combo_operands_use_adc(&expression))
        task_write(code, "    CMP C_ADC_VALID,0\n    JE C_VAR_ARITH_END_%d\n", row);
    if (expression.left == COMBO_OPERAND_ADC)
        task_write(code, "    XOR AH,AH\n    MOV AL,C_ADC_VALUE\n");
    else task_write(code, "    MOV AX,C_VAR_%u\n", expression.left);
    if (expression.right == COMBO_OPERAND_ADC)
        task_write(code, "    XOR BH,BH\n    MOV BL,C_ADC_VALUE\n");
    else task_write(code, "    MOV BX,C_VAR_%u\n", expression.right);

    switch (expression.operation) {
    case COMBO_ARITH_ADD:
        task_write(code, "    ADD AX,BX\n    JNC C_VAR_ARITH_STORE_%d\n    MOV AX,0FFFFH\n", row);
        break;
    case COMBO_ARITH_SUB:
        task_write(code, "    SUB AX,BX\n    JNC C_VAR_ARITH_STORE_%d\n    XOR AX,AX\n", row);
        break;
    case COMBO_ARITH_MUL:
        task_write(code, "    MUL BX\n    OR DX,DX\n    JZ C_VAR_ARITH_STORE_%d\n    MOV AX,0FFFFH\n", row);
        break;
    case COMBO_ARITH_DIV:
    case COMBO_ARITH_MOD:
        task_write(code, "    OR BX,BX\n    JZ C_VAR_ARITH_END_%d\n    XOR DX,DX\n    DIV BX\n", row);
        if (expression.operation == COMBO_ARITH_MOD) task_write(code, "    MOV AX,DX\n");
        break;
    }
    task_write(code, "C_VAR_ARITH_STORE_%d:\n    MOV C_VAR_%d,AX\nC_VAR_ARITH_END_%d:\n", row, destination, row);
}
