#include "combovars.h"

#include <stdio.h>

const char *combo_var_name(const ComboSpec *spec, int slot, char fallback[8])
{
    if (slot < 1 || slot > COMBO_VAR_LIMIT) return "未知变量";
    if (spec && spec->var_name[slot - 1][0]) return spec->var_name[slot - 1];
    sprintf(fallback, "V%d", slot);
    return fallback;
}

static unsigned watched_slots(const ComboSpec *spec)
{
    unsigned mask = 0;
    int row;
    for (row = 0; row < spec->rows; row++)
        if (spec->rule[row].event == CE_VAR_CHANGED)
            mask |= 1u << (spec->rule[row].event_arg - 1);
    return mask;
}

void combo_var_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly)
{
    const unsigned watch = watched_slots(spec);
    unsigned bit;
    int slot;
    for (slot = 1, bit = 1u; slot <= COMBO_VAR_LIMIT; slot++, bit <<= 1) {
        if (plan->vars & bit) {
            task_write(&assembly->data, "C_VAR_%d DW 0\n", slot);
            task_write(&assembly->init, "    MOV C_VAR_%d,0\n", slot);
        }
        if (watch & bit) {
            task_write(&assembly->data, "C_VAR_PREV_%d DW 0\n", slot);
            task_write(&assembly->init, "    MOV C_VAR_PREV_%d,0\n", slot);
        }
    }
    if (watch) {
        task_write(&assembly->data, "C_VAR_EVENT DB 0\n");
        task_write(&assembly->init, "    MOV C_VAR_EVENT,0\n");
    }
}

void combo_var_action(const ComboRule *rule, int index, TaskWriter *code)
{
    const int slot = rule->arg;
    const int value = rule->extra;
    switch (rule->action) {
    case CA_VAR_SET:
        task_write(code, "    MOV C_VAR_%d,%u\n", slot, (unsigned)value);
        break;
    case CA_VAR_ADD:
        if (value < 0)
            task_write(code, "    SUB C_VAR_%d,%u\n    JNC C_VAR_ACTION_END_%d\n    MOV C_VAR_%d,0\n",
                       slot, (unsigned)-value, index, slot);
        else
            task_write(code, "    ADD C_VAR_%d,%u\n    JNC C_VAR_ACTION_END_%d\n    MOV C_VAR_%d,0FFFFH\n",
                       slot, (unsigned)value, index, slot);
        task_write(code, "C_VAR_ACTION_END_%d:\n", index);
        break;
    case CA_VAR_ADC:
    case CA_VAR_MAX_ADC:
    case CA_VAR_ACC_ADC:
        task_write(code,
            "    CMP C_ADC_VALID,0\n"
            "    JE C_VAR_ACTION_END_%d\n"
            "    XOR AH,AH\n"
            "    MOV AL,C_ADC_VALUE\n", index);
        if (rule->action == CA_VAR_ACC_ADC) {
            task_write(code, "    ADD C_VAR_%d,AX\n    JNC C_VAR_ACTION_END_%d\n    MOV C_VAR_%d,0FFFFH\n",
                       slot, index, slot);
        } else {
            if (rule->action == CA_VAR_MAX_ADC)
                task_write(code, "    CMP AX,C_VAR_%d\n    JBE C_VAR_ACTION_END_%d\n", slot, index);
            task_write(code, "    MOV C_VAR_%d,AX\n", slot);
        }
        task_write(code, "C_VAR_ACTION_END_%d:\n", index);
        break;
    case CA_VAR_COPY:
        task_write(code, "    MOV AX,C_VAR_%d\n    MOV C_VAR_%d,AX\n", value, slot);
        break;
    case CA_VAR_DIV:
        task_write(code,
            "    PUSH AX\n"
            "    PUSH BX\n"
            "    PUSH DX\n"
            "    MOV AX,C_VAR_%d\n"
            "    XOR DX,DX\n"
            "    MOV BX,%u\n"
            "    DIV BX\n"
            "    MOV C_VAR_%d,AX\n"
            "    POP DX\n"
            "    POP BX\n"
            "    POP AX\n", slot, (unsigned)value, slot);
        break;
    case CA_VAR_EXPORT:
        task_write(code, "    MOV AX,C_VAR_%d\n    MOV C_VALUE,AX\n", slot);
        break;
    case CA_VAR_TO_DAC:
        task_write(code,
            "    PUSH AX\n"
            "    MOV AX,C_VAR_%d\n"
            "    CMP AX,255\n"
            "    JBE C_VAR_DAC_READY_%d\n"
            "    MOV AL,0FFH\n"
            "C_VAR_DAC_READY_%d:\n"
            "    CALL DAC_WRITE\n"
            "    POP AX\n", slot, index, index);
        break;
    default:
        code->ok = 0;
        break;
    }
}

void combo_var_watch(const ComboSpec *spec, TaskWriter *code)
{
    const unsigned watch = watched_slots(spec);
    unsigned bit;
    int slot;
    /* Commit the snapshot before dispatch so a rule may change its own slot. */
    for (slot = 1, bit = 1u; slot <= COMBO_VAR_LIMIT; slot++, bit <<= 1) {
        if (!(watch & bit)) continue;
        task_write(code,
            "    MOV AX,C_VAR_%d\n"
            "    CMP AX,C_VAR_PREV_%d\n"
            "    JE C_VAR_UNCHANGED_%d\n"
            "    MOV C_VAR_PREV_%d,AX\n"
            "    MOV C_VAR_EVENT,%d\n"
            "    CALL C_EVENT_%d\n"
            "C_VAR_UNCHANGED_%d:\n",
            slot, slot, slot, slot, slot, CE_VAR_CHANGED, slot);
    }
}
