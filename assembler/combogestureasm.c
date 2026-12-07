#include "combogestureasm.h"
#include "combopitanchor.h"

static void write_state(ComboAsm *assembly, const char *name, const char *width, unsigned initial)
{
    task_write(&assembly->data, "%s %s %u\n", name, width, initial);
    task_write(&assembly->init, "    MOV %s,%u\n", name, initial);
}

void combo_gesture_emit_data(const ComboGestureConfig *config, ComboAsm *assembly)
{
    unsigned key;
    write_state(assembly, "C_G_KEY", "DB", COMBO_KEY_EMPTY);
    write_state(assembly, "C_G_RAW", "DB", COMBO_KEY_EMPTY);
    write_state(assembly, "C_G_FLAGS", "DB", 0);
    write_state(assembly, "C_G_BLOCKED", "DB", 0);
    write_state(assembly, "C_G_MATCHED", "DB", 0);
    write_state(assembly, "C_G_PHASE", "DB", 0);
    write_state(assembly, "C_G_QUALIFIED", "DB", 0);
    write_state(assembly, "C_G_SHORT_KEY", "DB", COMBO_KEY_EMPTY);
    write_state(assembly, "C_G_LONG_KEY", "DB", COMBO_KEY_EMPTY);
    write_state(assembly, "C_G_LEFT", "DW", 0);
    write_state(assembly, "C_G_SKIP", "DW", 0);
    write_state(assembly, "C_G_GAP", "DW", 0);
    write_state(assembly, "C_G_REPEATS", "DB", 0);
    task_write(&assembly->data, "C_G_EVENT_TABLE DB ");
    for (key = 0; key < COMBO_GESTURE_KEYS; ++key)
        task_write(&assembly->data, "%s%u", key ? "," : "", (unsigned)config->event[key]);
    task_write(&assembly->data, "\nC_G_HOLD_TABLE DW ");
    for (key = 0; key < COMBO_GESTURE_KEYS; ++key)
        task_write(&assembly->data, "%s%u", key ? "," : "", (unsigned)config->hold[key]);
    task_write(&assembly->data, "\nC_G_GAP_TABLE DW ");
    for (key = 0; key < COMBO_GESTURE_KEYS; ++key)
        task_write(&assembly->data, "%s%u", key ? "," : "", (unsigned)config->gap[key]);
    task_write(&assembly->data, "\n");
}

void combo_gesture_emit_observe(int led, TaskWriter *code)
{
    task_write(code,
        "    PUSH AX\n"
        "    MOV AL,%s\n"
        "    MOV AH,%s\n"
        "    CALL C_G_OBSERVE\n"
        "    POP AX\n", led ? "DT_RAW" : "LAST_RAW", led ? "DT_FRAMES" : "KEY_FRAMES");
}

void combo_gesture_emit_collect(TaskWriter *code)
{
    task_write(code, "    CALL C_G_COLLECT\n");
}

static void write_latched_event(TaskWriter *code, const char *kind, int event)
{
    if (event < 0) return;
    task_write(code,
        "    MOV AL,C_G_%s_KEY\n"
        "    CMP AL,0FH\n"
        "    JA C_G_NO_%s\n"
        "    MOV C_G_%s_KEY,0FFH\n"
        "    MOV C_KEY,AL\n"
        "    CALL C_EVENT_%d\n"
        "C_G_NO_%s:\n", kind, kind, kind, event, kind);
}

void combo_gesture_emit_dispatch(int short_event, int long_event, int repeat_event, TaskWriter *code)
{
    write_latched_event(code, "SHORT", short_event);
    if (long_event >= 0) {
        task_write(code, "    CMP C_G_MATCHED,0\n    JE C_G_NO_LONG\n");
        write_latched_event(code, "LONG", long_event);
    }
    if (repeat_event < 0) return;
    task_write(code,
        "    CMP C_G_MATCHED,0\n"
        "    JE C_G_NO_REPEAT\n"
        "    CMP C_G_REPEATS,0\n"
        "    JE C_G_NO_REPEAT\n"
        "    DEC C_G_REPEATS\n"
        "    MOV AL,C_G_KEY\n"
        "    MOV C_KEY,AL\n"
        "    CALL C_EVENT_%d\n"
        "C_G_NO_REPEAT:\n", repeat_event);
}

static void write_anchor(int pit_irq, TaskWriter *code)
{
    task_write(code, "\n; 记录按键确认前积压的 PIT 中断，包括 8259 中尚未响应的边沿。\n");
    combo_emit_pit_anchor(code, pit_irq, "C_G_ANCHOR");
}

static void write_observe(TaskWriter *code)
{
    task_write(code,
        "\n; 手势沿用原始键值与三帧消抖。多键时等待全部松开。\n"
        "C_G_OBSERVE:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    CALL C_G_OBSERVE_BODY\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n"
        "C_G_OBSERVE_BODY:\n"
        "    MOV C_G_RAW,AL\n"
        "    MOV C_G_MATCHED,0\n"
        "    CMP AH,%u\n"
        "    JB C_G_OBSERVE_END\n"
        "    CMP AL,0FFH\n"
        "    JE C_G_RELEASE\n"
        "    CMP AL,0FH\n"
        "    JA C_G_BLOCK\n"
        "    CMP C_G_BLOCKED,0\n"
        "    JNE C_G_OBSERVE_END\n"
        "    CMP AL,C_G_KEY\n"
        "    JE C_G_OBSERVE_MATCH\n"
        "    CMP C_G_KEY,0FFH\n"
        "    JNE C_G_BLOCK\n"
        "    JMP C_G_ARM\n"
        "C_G_OBSERVE_MATCH:\n"
        "    MOV C_G_MATCHED,1\n"
        "C_G_OBSERVE_END:\n"
        "    RET\n", COMBO_GESTURE_STABLE_FRAMES);
    task_write(code,
        "C_G_BLOCK:\n"
        "    MOV C_G_BLOCKED,1\n"
        "    JMP C_G_RESET\n"
        "C_G_RELEASE:\n"
        "    MOV C_G_BLOCKED,0\n"
        "    CMP C_G_QUALIFIED,0\n"
        "    JNE C_G_RESET\n"
        "    TEST C_G_FLAGS,%u\n"
        "    JZ C_G_RESET\n"
        "    MOV AL,C_G_KEY\n"
        "    MOV C_G_SHORT_KEY,AL\n"
        "C_G_RESET:\n"
        "    MOV C_G_KEY,0FFH\n"
        "    MOV C_G_MATCHED,0\n"
        "    MOV C_G_FLAGS,0\n"
        "    MOV C_G_PHASE,0\n"
        "    MOV C_G_QUALIFIED,0\n"
        "    MOV C_G_LONG_KEY,0FFH\n"
        "    MOV C_G_LEFT,0\n"
        "    MOV C_G_SKIP,0\n"
        "    MOV C_G_GAP,0\n"
        "    MOV C_G_REPEATS,0\n"
        "    RET\n", COMBO_GESTURE_SHORT);
    task_write(code,
        "C_G_ARM:\n"
        "    XOR BH,BH\n"
        "    MOV BL,AL\n"
        "    MOV AL,C_G_EVENT_TABLE[BX]\n"
        "    OR AL,AL\n"
        "    JZ C_G_BLOCK\n"
        "    MOV C_G_KEY,BL\n"
        "    MOV C_G_FLAGS,AL\n"
        "    MOV C_G_MATCHED,1\n"
        "    SHL BX,1\n"
        "    MOV AX,C_G_HOLD_TABLE[BX]\n"
        "    MOV C_G_LEFT,AX\n"
        "    MOV AX,C_G_GAP_TABLE[BX]\n"
        "    MOV C_G_GAP,AX\n"
        "    MOV C_G_PHASE,1\n"
        "    CALL C_G_ANCHOR\n"
        "    MOV C_G_SKIP,AX\n"
        "    RET\n");
}

static void write_collect(TaskWriter *code)
{
    task_write(code,
        "\n; 跳过启动前的中断和第一个新边沿，再累计完整节拍。\n"
        "C_G_COLLECT:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH DX\n"
        "    CALL C_G_COLLECT_BODY\n"
        "    POP DX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n"
        "C_G_COLLECT_BODY:\n"
        "    CMP C_G_FLAGS,0\n"
        "    JNE C_G_COLLECT_ACTIVE\n"
        "    RET\n"
        "C_G_COLLECT_ACTIVE:\n"
        "    XOR AH,AH\n"
        "    CMP AX,C_G_SKIP\n"
        "    JA C_G_COLLECT_FRESH\n"
        "    SUB C_G_SKIP,AX\n"
        "    RET\n"
        "C_G_COLLECT_FRESH:\n"
        "    SUB AX,C_G_SKIP\n"
        "    MOV C_G_SKIP,0\n"
        "    CMP C_G_MATCHED,0\n"
        "    JNE C_G_COLLECT_MATCH\n"
        "    RET\n"
        "C_G_COLLECT_MATCH:\n"
        "    CMP C_G_PHASE,0\n"
        "    JE C_G_COLLECT_TICKS\n"
        "    MOV C_G_PHASE,0\n"
        "    DEC AX\n"
        "    JNZ C_G_COLLECT_TICKS\n"
        "    RET\n"
        "C_G_COLLECT_TICKS:\n"
        "    CMP C_G_QUALIFIED,0\n"
        "    JNE C_G_REPEAT_STEP\n"
        "    CMP AX,C_G_LEFT\n"
        "    JB C_G_COLLECT_DEC\n"
        "    SUB AX,C_G_LEFT\n"
        "    MOV C_G_QUALIFIED,1\n"
        "    MOV BX,C_G_GAP\n"
        "    MOV C_G_LEFT,BX\n");
    task_write(code,
        "    TEST C_G_FLAGS,%u\n"
        "    JZ C_G_NO_LONG_AT_CUTOFF\n"
        "    MOV BL,C_G_KEY\n"
        "    MOV C_G_LONG_KEY,BL\n"
        "    JMP C_G_REPEAT_STEP\n"
        "C_G_NO_LONG_AT_CUTOFF:\n"
        "    TEST C_G_FLAGS,%u\n"
        "    JZ C_G_COLLECT_END\n"
        "    MOV C_G_REPEATS,1\n"
        "C_G_REPEAT_STEP:\n"
        "    TEST C_G_FLAGS,%u\n"
        "    JZ C_G_COLLECT_END\n"
        "    CMP AX,C_G_LEFT\n"
        "    JB C_G_COLLECT_DEC\n"
        "    SUB AX,C_G_LEFT\n"
        "    MOV BX,C_G_GAP\n"
        "    OR BX,BX\n"
        "    JZ C_G_COLLECT_END\n"
        "    XOR DX,DX\n"
        "    DIV BX\n"
        "    SUB BX,DX\n"
        "    MOV C_G_LEFT,BX\n"
        "    INC AX\n"
        "    XOR BX,BX\n"
        "    MOV BL,C_G_REPEATS\n"
        "    ADD AX,BX\n"
        "    CMP AX,%u\n"
        "    JBE C_G_REPEAT_SAVE\n"
        "    MOV AL,%u\n"
        "C_G_REPEAT_SAVE:\n"
        "    MOV C_G_REPEATS,AL\n"
        "    RET\n"
        "C_G_COLLECT_DEC:\n"
        "    SUB C_G_LEFT,AX\n"
        "C_G_COLLECT_END:\n"
        "    RET\n", COMBO_GESTURE_LONG, COMBO_GESTURE_REPEAT, COMBO_GESTURE_REPEAT,
        COMBO_GESTURE_MAX_PENDING, COMBO_GESTURE_MAX_PENDING);
}

void combo_gesture_emit_helpers(int pit_irq, TaskWriter *code)
{
    if (pit_irq != 6 && pit_irq != 7) {
        code->ok = 0;
        return;
    }
    write_anchor(pit_irq, code);
    write_observe(code);
    write_collect(code);
}
