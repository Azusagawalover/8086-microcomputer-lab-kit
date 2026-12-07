#include "comboperiodicasm.h"
#include "combopitanchor.h"

static unsigned slot_bit(unsigned slot)
{
    return slot && slot <= COMBO_PERIODIC_SLOTS ? 1u << (slot - 1u) : 0u;
}

void combo_periodic_data(unsigned active, ComboAsm *assembly)
{
    static const char *const fields[] = {
        "STATE", "PHASE", "PERIOD", "PERIOD_HI", "LEFT", "LEFT_HI", "SKIP", "PENDING"
    };
    static const unsigned offsets[] = {0, 1, 2, 4, 6, 8, 10, 12};
    unsigned slot, field;
    if (!active) return;
    task_write(&assembly->data, "C_PR_EVENT DB 0\n");
    task_write(&assembly->init, "    MOV C_PR_EVENT,0\n");
    for (field = 0; field < sizeof(offsets) / sizeof(offsets[0]); ++field)
        task_write(&assembly->data, "C_PR_O_%s EQU %u\n", fields[field], offsets[field]);
    for (slot = 1; slot <= COMBO_PERIODIC_SLOTS; ++slot) {
        if (!(active & slot_bit(slot))) continue;
        for (field = 0; field < sizeof(offsets) / sizeof(offsets[0]); ++field) {
            task_write(&assembly->data, "C_PR%u_%s %s 0\n", slot, fields[field],
                field < 2u || field == 7u ? "DB" : "DW");
            task_write(&assembly->init, "    MOV C_PR%u_%s,0\n", slot, fields[field]);
        }
    }
}

void combo_periodic_emit_arm(unsigned slot, int source, unsigned reload, TaskWriter *code)
{
    unsigned long ticks;
    if (!slot_bit(slot) || source < -COMBO_VAR_LIMIT || source == 0 || source > (int)COMBO_PERIODIC_MAX_MS) {
        code->ok = 0;
        return;
    }
    if (source < 0) {
        task_write(code, "    MOV AX,C_VAR_%d\n    CALL C_PR_TICKS\n", -source);
    } else {
        ticks = combo_periodic_ticks((unsigned)source, reload);
        if (!ticks) {
            code->ok = 0;
            return;
        }
        task_write(code, "    MOV AX,%u\n    MOV DX,%u\n",
            (unsigned)(ticks & 65535ul), (unsigned)(ticks >> 16));
    }
    task_write(code, "    MOV BX,OFFSET C_PR%u_STATE\n    CALL C_PR_ARM\n", slot);
}

void combo_periodic_emit_control(unsigned slot, int op, TaskWriter *code)
{
    static const char *const controls[] = {"PAUSE", "RESUME", "TOGGLE"};
    if (!slot_bit(slot) || op < COMBO_PERIODIC_PAUSE || op > COMBO_PERIODIC_TOGGLE) {
        code->ok = 0;
        return;
    }
    task_write(code, "    MOV BX,OFFSET C_PR%u_STATE\n    CALL C_PR_%s\n", slot, controls[op]);
}

void combo_periodic_emit_cancel(unsigned slot, TaskWriter *code)
{
    if (!slot_bit(slot)) {
        code->ok = 0;
        return;
    }
    task_write(code, "    MOV BX,OFFSET C_PR%u_STATE\n    CALL C_PR_CANCEL\n", slot);
}

void combo_periodic_emit_collect(unsigned active, TaskWriter *code)
{
    if (active) task_write(code, "    CALL C_PR_COLLECT\n");
}

void combo_periodic_emit_dispatch(unsigned active, int event, TaskWriter *code)
{
    unsigned slot;
    if (event < 0) return;
    for (slot = 1; slot <= COMBO_PERIODIC_SLOTS; ++slot) {
        if (!(active & slot_bit(slot))) continue;
        task_write(code,
            "    CMP C_PR%u_STATE,%u\n"
            "    JNE C_PR_NEXT%u\n"
            "    CMP C_PR%u_PENDING,0\n"
            "    JE C_PR_NEXT%u\n"
            "    DEC C_PR%u_PENDING\n"
            "    MOV C_PR_EVENT,%u\n"
            "    CALL C_EVENT_%d\n"
            "C_PR_NEXT%u:\n", slot, (unsigned)COMBO_PERIODIC_RUNNING, slot, slot,
            slot, slot, slot, event, slot);
    }
}

/* AX holds the duration in ms. Accumulate the 32-bit quotient in DX:AX
 * while shifting the dividend out into DI:SI. */
static void write_ticker(unsigned reload, TaskWriter *code)
{
    unsigned long denominator = (unsigned long)reload * 125ul;
    unsigned long rounding = denominator - 1ul;
    task_write(code,
        "\n; AX 的毫秒数换算为完整的硬件节拍，向上取整。\n"
        "C_PR_TICKS:\n"
        "    PUSH CX\n"
        "    PUSH SI\n"
        "    PUSH DI\n"
        "    MOV CX,2304\n"
        "    MUL CX\n"
        "    ADD AX,%u\n"
        "    ADC DX,%u\n"
        "    XOR SI,SI\n"
        "    XOR DI,DI\n"
        "    MOV CX,32\n"
        "C_PR_DIV_BIT:\n"
        "    SHL AX,1\n"
        "    RCL DX,1\n"
        "    RCL SI,1\n"
        "    RCL DI,1\n"
        "    CMP DI,%u\n"
        "    JB C_PR_DIV_NEXT\n"
        "    JA C_PR_DIV_SUB\n"
        "    CMP SI,%u\n"
        "    JB C_PR_DIV_NEXT\n"
        "C_PR_DIV_SUB:\n"
        "    SUB SI,%u\n"
        "    SBB DI,%u\n"
        "    INC AX\n"
        "C_PR_DIV_NEXT:\n"
        "    LOOP C_PR_DIV_BIT\n"
        "    POP DI\n"
        "    POP SI\n"
        "    POP CX\n"
        "    RET\n", (unsigned)(rounding & 65535ul), (unsigned)(rounding >> 16),
        (unsigned)(denominator >> 16), (unsigned)(denominator & 65535ul),
        (unsigned)(denominator & 65535ul), (unsigned)(denominator >> 16));
}

static void write_controls(TaskWriter *code)
{
    task_write(code,
        "\nC_PR_ARM:\n"
        "    MOV [BX+C_PR_O_PERIOD],AX\n"
        "    MOV [BX+C_PR_O_PERIOD_HI],DX\n"
        "    MOV [BX+C_PR_O_LEFT],AX\n"
        "    MOV [BX+C_PR_O_LEFT_HI],DX\n"
        "    OR AX,DX\n"
        "    JZ C_PR_CANCEL\n"
        "    MOV BYTE PTR [BX+C_PR_O_PENDING],0\n"
        "    JMP C_PR_BEGIN\n"
        "C_PR_CANCEL:\n"
        "    MOV BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    MOV BYTE PTR [BX+C_PR_O_PHASE],0\n"
        "    MOV WORD PTR [BX+C_PR_O_PERIOD],0\n"
        "    MOV WORD PTR [BX+C_PR_O_PERIOD_HI],0\n"
        "    MOV WORD PTR [BX+C_PR_O_LEFT],0\n"
        "    MOV WORD PTR [BX+C_PR_O_LEFT_HI],0\n"
        "    MOV WORD PTR [BX+C_PR_O_SKIP],0\n"
        "    MOV BYTE PTR [BX+C_PR_O_PENDING],0\n"
        "    RET\n", (unsigned)COMBO_PERIODIC_STOPPED);
    task_write(code,
        "C_PR_TOGGLE:\n"
        "    CMP BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    JNE C_PR_RESUME\n"
        "C_PR_PAUSE:\n"
        "    CMP BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    JNE C_PR_CONTROL_END\n"
        "    MOV BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    MOV BYTE PTR [BX+C_PR_O_PENDING],0\n"
        "    MOV BYTE PTR [BX+C_PR_O_PHASE],0\n"
        "    MOV WORD PTR [BX+C_PR_O_SKIP],0\n"
        "    RET\n"
        "C_PR_RESUME:\n"
        "    CMP BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    JNE C_PR_CONTROL_END\n"
        "C_PR_BEGIN:\n"
        "    CALL C_PR_ANCHOR\n"
        "    MOV [BX+C_PR_O_SKIP],AX\n"
        "    MOV BYTE PTR [BX+C_PR_O_PHASE],1\n"
        "    MOV BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "C_PR_CONTROL_END:\n"
        "    RET\n", (unsigned)COMBO_PERIODIC_RUNNING, (unsigned)COMBO_PERIODIC_RUNNING,
        (unsigned)COMBO_PERIODIC_PAUSED, (unsigned)COMBO_PERIODIC_PAUSED, (unsigned)COMBO_PERIODIC_RUNNING);
}

static void write_collect(unsigned active, TaskWriter *code)
{
    unsigned slot;
    task_write(code,
        "\n; 先滤除旧中断和首个新边沿，再按批累计完整节拍。\n"
        "C_PR_COLLECT:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "    PUSH SI\n"
        "    PUSH DI\n"
        "    XOR AH,AH\n"
        "    MOV CX,AX\n");
    for (slot = 1; slot <= COMBO_PERIODIC_SLOTS; ++slot)
        if (active & slot_bit(slot))
            task_write(code, "    MOV BX,OFFSET C_PR%u_STATE\n    CALL C_PR_COLLECT_SLOT\n", slot);
    task_write(code,
        "    POP DI\n"
        "    POP SI\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n"
        "C_PR_COLLECT_SLOT:\n"
        "    CMP BYTE PTR [BX+C_PR_O_STATE],%u\n"
        "    JE C_PR_COLLECT_ACTIVE\n"
        "    RET\n"
        "C_PR_COLLECT_ACTIVE:\n"
        "    MOV AX,CX\n"
        "    CMP AX,[BX+C_PR_O_SKIP]\n"
        "    JA C_PR_COLLECT_FRESH\n"
        "    SUB [BX+C_PR_O_SKIP],AX\n"
        "    RET\n"
        "C_PR_COLLECT_FRESH:\n"
        "    SUB AX,[BX+C_PR_O_SKIP]\n"
        "    MOV WORD PTR [BX+C_PR_O_SKIP],0\n"
        "    CMP BYTE PTR [BX+C_PR_O_PHASE],0\n"
        "    JE C_PR_COLLECT_ELAPSED\n"
        "    MOV BYTE PTR [BX+C_PR_O_PHASE],0\n"
        "    DEC AX\n"
        "C_PR_COLLECT_ELAPSED:\n"
        "    CMP WORD PTR [BX+C_PR_O_LEFT_HI],0\n"
        "    JNE C_PR_SUB_LEFT\n"
        "    CMP AX,[BX+C_PR_O_LEFT]\n"
        "    JAE C_PR_DUE\n"
        "C_PR_SUB_LEFT:\n"
        "    SUB [BX+C_PR_O_LEFT],AX\n"
        "    SBB WORD PTR [BX+C_PR_O_LEFT_HI],0\n"
        "    RET\n", (unsigned)COMBO_PERIODIC_RUNNING);
    task_write(code,
        "C_PR_DUE:\n"
        "    SUB AX,[BX+C_PR_O_LEFT]\n"
        "    MOV SI,[BX+C_PR_O_PERIOD]\n"
        "    MOV DI,[BX+C_PR_O_PERIOD_HI]\n"
        "    OR DI,DI\n"
        "    JNZ C_PR_DUE_LONG\n"
        "    XOR DX,DX\n"
        "    DIV SI\n"
        "    SUB SI,DX\n"
        "    INC AX\n"
        "    JMP SHORT C_PR_QUEUE\n"
        "C_PR_DUE_LONG:\n"
        "    SUB SI,AX\n"
        "    SBB DI,0\n"
        "    MOV AX,1\n"
        "C_PR_QUEUE:\n"
        "    MOV [BX+C_PR_O_LEFT],SI\n"
        "    MOV [BX+C_PR_O_LEFT_HI],DI\n"
        "    XOR DX,DX\n"
        "    MOV DL,[BX+C_PR_O_PENDING]\n"
        "    ADD AX,DX\n"
        "    CMP AX,%u\n"
        "    JBE C_PR_QUEUE_SAVE\n"
        "    MOV AL,%u\n"
        "C_PR_QUEUE_SAVE:\n"
        "    MOV [BX+C_PR_O_PENDING],AL\n"
        "    RET\n", COMBO_PERIODIC_MAX_PENDING, COMBO_PERIODIC_MAX_PENDING);
}

void combo_periodic_helpers(unsigned active, unsigned variable, int pit_irq, unsigned reload, TaskWriter *code)
{
    if (!active) return;
    if ((pit_irq != 6 && pit_irq != 7) || !combo_periodic_ticks(1u, reload)) {
        code->ok = 0;
        return;
    }
    if (variable) write_ticker(reload, code);
    combo_emit_pit_anchor(code, pit_irq, "C_PR_ANCHOR");
    write_controls(code);
    write_collect(active, code);
}
