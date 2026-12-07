#include "combocompare.h"

static int operand_valid(unsigned operand)
{
    return operand >= 1 && operand <= COMBO_OPERAND_ADC;
}

int combo_operands_pack(unsigned left, unsigned right, unsigned operation, unsigned count)
{
    if (!operand_valid(left) || !operand_valid(right) || operation >= count || operation > 0xFu) return -1;
    return (int)((left << 8) | (right << 4) | operation);
}

int combo_operands_unpack(int argument, unsigned count, ComboOperands *operands)
{
    unsigned bits = (unsigned)argument;
    ComboOperands decoded;
    if (bits > 0xFFFu) return 0;
    decoded.left = bits >> 8;
    decoded.right = (bits >> 4) & 0xFu;
    decoded.operation = bits & 0xFu;
    if (combo_operands_pack(decoded.left, decoded.right, decoded.operation, count) < 0) return 0;
    if (operands) *operands = decoded;
    return 1;
}

int combo_compare_pack(unsigned left, unsigned right, unsigned operation)
{
    return combo_operands_pack(left, right, operation, COMBO_COMPARE_COUNT);
}

int combo_compare_unpack(int argument, ComboComparison *comparison)
{
    return combo_operands_unpack(argument, COMBO_COMPARE_COUNT, comparison);
}

static unsigned variable_bit(unsigned operand)
{
    return operand == COMBO_OPERAND_ADC ? 0u : 1u << (operand - 1);
}

unsigned combo_operands_variables(const ComboOperands *operands)
{
    return variable_bit(operands->left) | variable_bit(operands->right);
}

int combo_operands_use_adc(const ComboOperands *operands)
{
    return operands->left == COMBO_OPERAND_ADC || operands->right == COMBO_OPERAND_ADC;
}

int combo_operands_values(const ComboOperands *operands, const unsigned values[COMBO_VAR_LIMIT],
                          int adc_valid, unsigned adc_value, unsigned *left, unsigned *right)
{
    if (!adc_valid && combo_operands_use_adc(operands)) return 0;
    *left = operands->left == COMBO_OPERAND_ADC ? adc_value : values[operands->left - 1];
    *right = operands->right == COMBO_OPERAND_ADC ? adc_value : values[operands->right - 1];
    return 1;
}

unsigned combo_compare_variables(int argument)
{
    ComboComparison comparison;
    return combo_compare_unpack(argument, &comparison) ? combo_operands_variables(&comparison) : 0u;
}

int combo_compare_uses_adc(int argument)
{
    ComboComparison comparison;
    return combo_compare_unpack(argument, &comparison) && combo_operands_use_adc(&comparison);
}

int combo_compare_matches(int argument, const unsigned values[COMBO_VAR_LIMIT],
                          int adc_valid, unsigned adc_value)
{
    ComboComparison comparison;
    unsigned left, right;
    if (!combo_compare_unpack(argument, &comparison) ||
        !combo_operands_values(&comparison, values, adc_valid, adc_value, &left, &right)) return 0;
    switch (comparison.operation) {
    case COMBO_COMPARE_GE: return left >= right;
    case COMBO_COMPARE_LT: return left < right;
    case COMBO_COMPARE_GT: return left > right;
    case COMBO_COMPARE_LE: return left <= right;
    case COMBO_COMPARE_EQ: return left == right;
    case COMBO_COMPARE_NE: return left != right;
    }
    return 0;
}

void combo_compare_emit(TaskWriter *code, int argument, const char *fail)
{
    static const char *const false_jump[] = {"JB", "JAE", "JBE", "JA", "JNE", "JE"};
    static const unsigned reversed[] = {COMBO_COMPARE_LE, COMBO_COMPARE_GT, COMBO_COMPARE_LT,
        COMBO_COMPARE_GE, COMBO_COMPARE_EQ, COMBO_COMPARE_NE};
    ComboComparison comparison;
    unsigned operation;
    if (!combo_compare_unpack(argument, &comparison)) { code->ok = 0; return; }
    operation = comparison.operation;
    if (combo_operands_use_adc(&comparison)) {
        if (comparison.left != COMBO_OPERAND_ADC) {
            comparison.right = comparison.left;
            operation = reversed[operation];
        }
        task_write(code, "    CMP C_ADC_VALID,0\n    JE %s\n    XOR AH,AH\n    MOV AL,C_ADC_VALUE\n", fail);
    } else task_write(code, "    MOV AX,C_VAR_%u\n", comparison.left);
    if (comparison.right == COMBO_OPERAND_ADC) task_write(code, "    CMP AX,AX\n");
    else task_write(code, "    CMP AX,C_VAR_%u\n", comparison.right);
    task_write(code, "    %s %s\n", false_jump[operation], fail);
}
