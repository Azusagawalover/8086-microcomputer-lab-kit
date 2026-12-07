#ifndef MICROASM_COMBO_PIT_ANCHOR_H
#define MICROASM_COMBO_PIT_ANCHOR_H

#include "taskbuild.h"

/* A software pending count and an unacknowledged edge can both be old at
 * the anchor. Startup Mode 0 contributes at most one validated edge. */
static void combo_emit_pit_anchor(TaskWriter *code, int pit_irq, const char *label)
{
    task_write(code,
        "%s:\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV AH,PIC_PENDING%d\n"
        "    MOV AL,0AH\n"
        "    OUT 20H,AL\n"
        "    IN AL,20H\n"
        "    TEST AL,0%02XH\n"
        "    MOV AL,AH\n"
        "    MOV AH,0\n"
        "    JZ %s_FIRST\n"
        "    INC AX\n"
        "%s_FIRST:\n"
        "    CMP C_PIT_FIRST,0\n"
        "    JE %s_END\n"
        "    OR AX,AX\n"
        "    JZ %s_END\n"
        "    CALL PIT_OUT0\n"
        "    SHL AL,1\n"
        "    MOV AX,0\n"
        "    ADC AX,0\n"
        "%s_END:\n"
        "    POPF\n"
        "    RET\n", label, pit_irq, 1u << pit_irq, label, label, label, label, label);
}

#endif
