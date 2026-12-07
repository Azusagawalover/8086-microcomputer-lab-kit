#include "comboexternal.h"

unsigned combo_ext_preload(unsigned pulses)
{
    if (pulses < COMBO_EXT_MIN_PULSES || pulses > COMBO_EXT_MAX_PULSES) return 0u;
    return pulses - 1u;
}

int combo_ext_model_arm(ComboExtState *state, unsigned pulses)
{
    unsigned preload = combo_ext_preload(pulses);
    if (!preload) return 0;
    state->left = preload;
    state->load_pending = 1;
    state->done = 0;
    return 1;
}

void combo_ext_model_pulse(ComboExtState *state)
{
    if (state->load_pending) state->load_pending = 0;
    else if (state->left && !--state->left) state->done = 1;
}

int combo_ext_model_take(ComboExtState *state)
{
    int done = state->done;
    state->done = 0;
    return done;
}

void combo_ext_data(ComboAsm *assembly)
{
    task_write(&assembly->data, "C_EXT_ARMED DB 0\nC_EXT_DONE DB 0\n");
    task_write(&assembly->init,
        "    MOV C_EXT_ARMED,0\n"
        "    MOV C_EXT_DONE,0\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,30H\n"
        "    OUT DX,AL           ; 先置 OUT0 为低电平，等待启动计数\n");
}

void combo_ext_action(const ComboRule *rule, TaskWriter *code)
{
    unsigned preload = combo_ext_preload((unsigned)rule->arg);
    if (!preload || (rule->extra != 1 && rule->extra != 2)) {
        code->ok = 0;
        return;
    }
    task_write(code,
        "    MOV AX,0%04XH       ; 第一个 CLK 装载，余下 %u 个 CLK 递减\n"
        "    CALL C_EXT_ARM\n", preload, preload);
}

void combo_ext_collect(int irq, TaskWriter *code)
{
    if (irq != 6 && irq != 7) {
        code->ok = 0;
        return;
    }
    task_write(code,
        "    CALL PIC_TAKE%d\n"
        "    OR AL,AL\n"
        "    JZ C_EXT_COLLECTED\n"
        "    CALL C_EXT_COLLECT\n"
        "C_EXT_COLLECTED:\n", irq);
}

void combo_ext_helpers(TaskWriter *code)
{
    task_write(code,
        "\nC_EXT_ARM:\n"
        "    MOV C_EXT_DONE,0\n"
        "    CALL PIT_MODE0\n"
        "    MOV C_EXT_ARMED,1\n"
        "    RET\n"
        "\nC_EXT_COLLECT:\n"
        "    CMP C_EXT_ARMED,0\n"
        "    JE C_EXT_COLLECT_END\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0E2H\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_CNT0\n"
        "    IN AL,DX\n"
        "    POPF\n"
        "    AND AL,0C0H         ; OUT0 为高且计数已装载才算完成\n"
        "    CMP AL,80H\n"
        "    JNE C_EXT_COLLECT_END\n"
        "    MOV C_EXT_ARMED,0\n"
        "    MOV C_EXT_DONE,1\n"
        "C_EXT_COLLECT_END:\n"
        "    RET\n");
}
