#include "comboclocks.h"

void combo_clock_range(const ComboSpec *spec, int slot, int *first, int *last)
{
    *first = spec->aux_first[slot - 2];
    *last = spec->aux_last[slot - 2];
    if (*first == 0 && *last == 0) *first = 10;
}

void combo_clock_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly)
{
    TaskWriter *data = &assembly->data;
    TaskWriter *init = &assembly->init;
    int slot, first, last;
    if (!plan->clocks) return;
    if (!plan->tick_ms || 1000u % plan->tick_ms != 0u) {
        data->ok = 0;
        return;
    }
    task_write(data, "C_CLOCK_RELOAD EQU %u\n", 1000u / plan->tick_ms);
    task_write(data, "C_CLOCK_PENDING DB 0\nC_CLOCK_EVENT DB 0\n");
    task_write(init, "    MOV C_CLOCK_PENDING,0\n    MOV C_CLOCK_EVENT,0\n");
    for (slot = 2; slot <= 3; slot++) {
        if (!(plan->clocks & (1u << (slot - 2)))) continue;
        combo_clock_range(spec, slot, &first, &last);
        task_write(data, "C_T%d_FIRST EQU %d\nC_T%d_LAST EQU %d\n", slot, first, slot, last);
        task_write(data, "C_T%d_VALUE DW C_T%d_FIRST\nC_T%d_STATE DB 0\n", slot, slot, slot);
        task_write(data, "C_T%d_TICKS DW C_CLOCK_RELOAD\nC_T%d_SKIP DW 0\nC_T%d_DIRTY DB 0\n",
                   slot, slot, slot);
        task_write(init, "    MOV C_T%d_VALUE,C_T%d_FIRST\n    MOV C_T%d_STATE,0\n", slot, slot, slot);
        task_write(init, "    MOV C_T%d_TICKS,C_CLOCK_RELOAD\n    MOV C_T%d_SKIP,0\n    MOV C_T%d_DIRTY,0\n",
                   slot, slot, slot);
    }
}

void combo_clock_action(const ComboRule *rule, TaskWriter *code)
{
    const char *operation;
    switch (rule->action) {
    case CA_CLOCK_START: operation = "START"; break;
    case CA_CLOCK_PAUSE: operation = "PAUSE"; break;
    case CA_CLOCK_RESET: operation = "RESET"; break;
    default: code->ok = 0; return;
    }
    task_write(code, "    CALL C_T%d_%s\n", rule->arg, operation);
}

void combo_clock_sync(const ComboPlan *plan, TaskWriter *code)
{
    int slot;
    for (slot = 2; slot <= 3; slot++) {
        if (plan->clocks & (1u << (slot - 2)))
            task_write(code, "    CALL C_T%d_SYNC\n", slot);
    }
}

void combo_clock_tick(const ComboPlan *plan, TaskWriter *code)
{
    int slot;
    for (slot = 2; slot <= 3; slot++) {
        if (plan->clocks & (1u << (slot - 2)))
            task_write(code, "    CALL C_T%d_TICK\n", slot);
    }
}

void combo_clock_done(const ComboPlan *plan, unsigned events, TaskWriter *code)
{
    int slot;
    if (!plan->clocks || !(events & (1u << CE_CLOCK_DONE))) return;
    task_write(code,
        "    MOV AL,C_CLOCK_PENDING\n"
        "    MOV C_CLOCK_PENDING,0\n"
        "    OR AL,AL\n"
        "    JZ C_CLOCK_NO_DONE\n");
    for (slot = 2; slot <= 3; slot++) {
        unsigned bit = 1u << (slot - 2);
        if (!(plan->clocks & bit)) continue;
        task_write(code, "    TEST AL,%u\n    JZ C_CLOCK_NEXT_%d\n", bit, slot);
        task_write(code,
            "    PUSH AX\n"
            "    MOV C_CLOCK_EVENT,%d\n"
            "    CALL C_EVENT_%d\n"
            "    POP AX\n"
            "C_CLOCK_NEXT_%d:\n", slot, CE_CLOCK_DONE, slot);
    }
    task_write(code, "C_CLOCK_NO_DONE:\n");
}

static void write_controls(TaskWriter *code, int slot, unsigned bit)
{
    task_write(code,
        "\nC_T%d_START:\n"
        "    MOV AL,1\n"
        "    JMP SHORT C_T%d_REARM\n"
        "C_T%d_RESET:\n"
        "    XOR AL,AL\n"
        "C_T%d_REARM:\n", slot, slot, slot, slot);
    task_write(code,
        "    MOV C_T%d_VALUE,C_T%d_FIRST\n"
        "    MOV C_T%d_TICKS,C_CLOCK_RELOAD\n"
        "    MOV C_T%d_STATE,AL\n"
        "    AND C_CLOCK_PENDING,0%02XH\n"
        "    MOV C_T%d_DIRTY,1\n"
        "    RET\n", slot, slot, slot, slot, 255u - bit, slot);
    task_write(code,
        "C_T%d_PAUSE:\n"
        "    CMP C_T%d_STATE,1\n"
        "    JE C_T%d_TOGGLE\n"
        "    CMP C_T%d_STATE,2\n"
        "    JNE C_T%d_PAUSE_DONE\n", slot, slot, slot, slot, slot);
    task_write(code,
        "C_T%d_TOGGLE:\n"
        "    XOR C_T%d_STATE,3\n"
        "    MOV C_T%d_DIRTY,1\n"
        "C_T%d_PAUSE_DONE:\n"
        "    RET\n", slot, slot, slot, slot);
}

static void write_progress(TaskWriter *code, int slot, unsigned bit, int ascending)
{
    task_write(code,
        "C_T%d_SYNC:\n"
        "    CMP C_T%d_DIRTY,0\n"
        "    JE C_T%d_SYNC_DONE\n"
        "    MOV AX,C_PITQ\n"
        "    MOV C_T%d_SKIP,AX\n"
        "    MOV C_T%d_DIRTY,0\n"
        "C_T%d_SYNC_DONE:\n"
        "    RET\n", slot, slot, slot, slot, slot, slot);
    task_write(code,
        "C_T%d_TICK:\n"
        "    CMP C_T%d_SKIP,0\n"
        "    JE C_T%d_TICK_RUNNING\n"
        "    DEC C_T%d_SKIP\n"
        "    RET\n"
        "C_T%d_TICK_RUNNING:\n", slot, slot, slot, slot, slot);
    task_write(code,
        "    CMP C_T%d_STATE,1\n"
        "    JNE C_T%d_TICK_DONE\n"
        "    DEC C_T%d_TICKS\n"
        "    JNZ C_T%d_TICK_DONE\n"
        "    MOV C_T%d_TICKS,C_CLOCK_RELOAD\n", slot, slot, slot, slot, slot);
    task_write(code,
        "    %s C_T%d_VALUE\n"
        "    CMP C_T%d_VALUE,C_T%d_LAST\n"
        "    JNE C_T%d_TICK_DONE\n"
        "    MOV C_T%d_STATE,3\n"
        "    OR C_CLOCK_PENDING,%u\n"
        "C_T%d_TICK_DONE:\n"
        "    RET\n", ascending ? "INC" : "DEC", slot, slot, slot, slot, slot, bit, slot);
}

void combo_clock_helpers(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *code)
{
    int slot, first, last;
    if (plan->clocks)
        task_write(code, "\n; 软件计时器共享 8254 节拍，各自保存进度和暂停余拍\n");
    for (slot = 2; slot <= 3; slot++) {
        unsigned bit = 1u << (slot - 2);
        if (!(plan->clocks & bit)) continue;
        combo_clock_range(spec, slot, &first, &last);
        write_controls(code, slot, bit);
        write_progress(code, slot, bit, first < last);
    }
}
