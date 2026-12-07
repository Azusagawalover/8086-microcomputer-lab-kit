#include "combodacplay.h"

const char *combo_dac_play_validate_table(const unsigned char *samples, unsigned count) {
    if (!samples || !count || count > COMBO_DAC_PLAY_MAX_SAMPLES)
        return "DAC 样点表应含 1～32 个字节。";
    return NULL;
}

const char *combo_dac_play_validate_stop(int stop_value) {
    if (stop_value < -1 || stop_value > 255)
        return "DAC 停止输出填 -1 保持，或填写 0～255。";
    return NULL;
}

const char *combo_dac_play_validate_start(unsigned cycles, int stop_value) {
    if (!cycles || cycles > COMBO_DAC_PLAY_MAX_CYCLES)
        return "DAC 播放周数应为 1～65535。";
    return combo_dac_play_validate_stop(stop_value);
}

static const char *play_start(ComboDacPlayback *state, unsigned cycles, int stop_value, int reverse) {
    const char *error;
    if (!state) return "DAC 播放状态不可用。";
    error = combo_dac_play_validate_start(cycles, stop_value);
    if (error) return error;
    state->remaining_cycles = cycles;
    state->index = 0;
    state->stop_value = stop_value;
    state->playing = 1;
    state->done = 0;
    state->reverse = reverse;
    state->paused = 0;
    return NULL;
}

const char *combo_dac_play_start(ComboDacPlayback *state, unsigned cycles, int stop_value) {
    return play_start(state, cycles, stop_value, 0);
}

const char *combo_dac_play_start_reverse(ComboDacPlayback *state, unsigned cycles, int stop_value) {
    return play_start(state, cycles, stop_value, 1);
}

int combo_dac_play_pause(ComboDacPlayback *state, int mode) {
    int was_paused;
    if (!state || !state->playing || mode < COMBO_DAC_PAUSE || mode > COMBO_DAC_PAUSE_TOGGLE)
        return 0;
    was_paused = state->paused;
    state->paused = mode == COMBO_DAC_PAUSE_TOGGLE ? !was_paused : mode == COMBO_DAC_PAUSE;
    return was_paused && !state->paused;
}

unsigned combo_dac_play_step(ComboDacPlayback *state, const unsigned char *samples,
                             unsigned count, unsigned *output) {
    if (!state || !output || combo_dac_play_validate_table(samples, count) ||
        !state->playing || state->paused || state->index >= count) return 0;
    if (!state->remaining_cycles) {
        state->playing = 0;
        state->done = 1;
        if (state->stop_value < 0) return COMBO_DAC_PLAY_DONE;
        *output = (unsigned)state->stop_value;
        return COMBO_DAC_PLAY_WRITE | COMBO_DAC_PLAY_DONE;
    }
    *output = samples[state->reverse ? count - 1u - state->index : state->index];
    ++state->index;
    if (state->index == count) {
        state->index = 0;
        --state->remaining_cycles;
    }
    return COMBO_DAC_PLAY_WRITE;
}

unsigned combo_dac_play_stop(ComboDacPlayback *state, int stop_value, unsigned *output) {
    if (!state || !output || combo_dac_play_validate_stop(stop_value)) return 0;
    state->index = 0;
    state->remaining_cycles = 0;
    state->stop_value = stop_value;
    state->playing = 0;
    state->done = 0;
    state->reverse = 0;
    state->paused = 0;
    if (stop_value < 0) return 0;
    *output = (unsigned)stop_value;
    return COMBO_DAC_PLAY_WRITE;
}

void combo_dac_play_emit_data(TaskWriter *data, TaskWriter *init,
                             const unsigned char *samples, unsigned count) {
    unsigned i;
    if (combo_dac_play_validate_table(samples, count)) {
        data->ok = 0;
        return;
    }
    task_write(data, "C_DAC_PLAY_LENGTH EQU %u\nC_DAC_PLAY_BYTES DB ", count);
    for (i = 0; i < count; ++i) task_write(data, "%s%u", i ? "," : "", (unsigned)samples[i]);
    task_write(data,
               "\n"
               "C_DAC_PLAY_CYCLES DW 0\n"
               "C_DAC_PLAY_STOP_WORD DW 0FFFFH\n"
               "C_DAC_PLAY_POS DB 0\n"
               "C_DAC_PLAY_ON DB 0\n"
               "C_DAC_PLAY_REVERSE DB 0\n"
               "C_DAC_PLAY_PAUSED DB 0\n"
               "C_DAC_PLAY_DONE DB 0\n");
    task_write(init,
               "    MOV C_DAC_PLAY_CYCLES,0\n"
               "    MOV C_DAC_PLAY_STOP_WORD,0FFFFH\n"
               "    MOV C_DAC_PLAY_POS,0\n"
               "    MOV C_DAC_PLAY_ON,0\n"
               "    MOV C_DAC_PLAY_REVERSE,0\n"
               "    MOV C_DAC_PLAY_PAUSED,0\n"
               "    MOV C_DAC_PLAY_DONE,0\n");
}

static void emit_start(TaskWriter *code, unsigned cycles, int stop_value, int reverse) {
    if (combo_dac_play_validate_start(cycles, stop_value)) {
        code->ok = 0;
        return;
    }
    task_write(code,
               "    MOV C_DAC_PLAY_CYCLES,%u\n"
               "    MOV C_DAC_PLAY_STOP_WORD,0%04XH\n"
               "    MOV C_DAC_PLAY_POS,0\n"
               "    MOV C_DAC_PLAY_REVERSE,%d\n"
               "    MOV C_DAC_PLAY_PAUSED,0\n"
               "    MOV C_DAC_PLAY_DONE,0\n"
               "    MOV C_DAC_PLAY_ON,1\n",
               cycles, stop_value < 0 ? 65535u : (unsigned)stop_value, reverse);
}

void combo_dac_play_emit_start(TaskWriter *code, unsigned cycles, int stop_value) {
    emit_start(code, cycles, stop_value, 0);
}

void combo_dac_play_emit_start_reverse(TaskWriter *code, unsigned cycles, int stop_value) {
    emit_start(code, cycles, stop_value, 1);
}

void combo_dac_play_emit_pause(TaskWriter *code, int mode) {
    if (mode < COMBO_DAC_PAUSE || mode > COMBO_DAC_PAUSE_TOGGLE) {
        code->ok = 0;
        return;
    }
    task_write(code,
               "    PUSH AX\n"
               "    MOV AL,%d\n"
               "    CALL C_DAC_PLAY_PAUSE\n"
               "    POP AX\n", mode);
}

void combo_dac_play_emit_step(TaskWriter *code) {
    task_write(code, "    CALL C_DAC_PLAY_STEP\n");
}

void combo_dac_play_emit_stop(TaskWriter *code, int stop_value) {
    if (combo_dac_play_validate_stop(stop_value)) {
        code->ok = 0;
        return;
    }
    task_write(code,
               "    MOV C_DAC_PLAY_ON,0\n"
               "    MOV C_DAC_PLAY_REVERSE,0\n"
               "    MOV C_DAC_PLAY_PAUSED,0\n"
               "    MOV C_DAC_PLAY_DONE,0\n"
               "    MOV C_DAC_PLAY_CYCLES,0\n"
               "    MOV C_DAC_PLAY_POS,0\n"
               "    MOV C_DAC_PLAY_STOP_WORD,0%04XH\n",
               stop_value < 0 ? 65535u : (unsigned)stop_value);
    if (stop_value >= 0)
        task_write(code,
                   "    PUSH AX\n"
                   "    MOV AL,%u\n"
                   "    CALL DAC_WRITE\n"
                   "    POP AX\n",
                   (unsigned)stop_value);
}

void combo_dac_play_emit_helpers(TaskWriter *code) {
    task_write(code,
               "\n; 按节拍输出样点，下一拍再结束最后一个样点\n"
               "C_DAC_PLAY_STEP:\n"
               "    CMP C_DAC_PLAY_ON,0\n"
               "    JE C_DAC_PLAY_RETURN\n"
               "    CMP C_DAC_PLAY_PAUSED,0\n"
               "    JNE C_DAC_PLAY_RETURN\n"
               "    PUSH AX\n"
               "    PUSH BX\n"
               "    CMP C_DAC_PLAY_CYCLES,0\n"
               "    JE C_DAC_PLAY_FINISH\n"
               "    XOR BX,BX\n"
               "    MOV BL,C_DAC_PLAY_POS\n"
               "    CMP C_DAC_PLAY_REVERSE,0\n"
               "    JE C_DAC_PLAY_OUTPUT\n"
               "    MOV BL,C_DAC_PLAY_LENGTH-1\n"
               "    SUB BL,C_DAC_PLAY_POS\n"
               "C_DAC_PLAY_OUTPUT:\n"
               "    MOV AL,C_DAC_PLAY_BYTES[BX]\n"
               "    CALL DAC_WRITE\n"
               "    INC C_DAC_PLAY_POS\n"
               "    CMP C_DAC_PLAY_POS,C_DAC_PLAY_LENGTH\n"
               "    JB C_DAC_PLAY_RESTORE\n"
               "    MOV C_DAC_PLAY_POS,0\n"
               "    DEC C_DAC_PLAY_CYCLES\n"
               "    JMP SHORT C_DAC_PLAY_RESTORE\n"
               "C_DAC_PLAY_FINISH:\n"
               "    MOV C_DAC_PLAY_ON,0\n"
               "    MOV C_DAC_PLAY_DONE,1\n"
               "    MOV AX,C_DAC_PLAY_STOP_WORD\n"
               "    CMP AX,0FFFFH\n"
               "    JE C_DAC_PLAY_RESTORE\n"
               "    CALL DAC_WRITE\n"
               "C_DAC_PLAY_RESTORE:\n"
               "    POP BX\n"
               "    POP AX\n"
               "C_DAC_PLAY_RETURN:\n"
               "    RET\n"
               "\n; 暂停时保持输出。只在实际恢复时置 CF。\n"
               "C_DAC_PLAY_PAUSE:\n"
               "    CMP C_DAC_PLAY_ON,0\n"
               "    JE C_DAC_PLAY_PAUSE_UNCHANGED\n"
               "    CMP AL,1\n"
               "    JE C_DAC_PLAY_RESUME\n"
               "    CMP AL,2\n"
               "    JNE C_DAC_PLAY_SET_PAUSED\n"
               "    CMP C_DAC_PLAY_PAUSED,0\n"
               "    JNE C_DAC_PLAY_RESUME\n"
               "C_DAC_PLAY_SET_PAUSED:\n"
               "    MOV C_DAC_PLAY_PAUSED,1\n"
               "C_DAC_PLAY_PAUSE_UNCHANGED:\n"
               "    CLC\n"
               "    RET\n"
               "C_DAC_PLAY_RESUME:\n"
               "    CMP C_DAC_PLAY_PAUSED,0\n"
               "    JE C_DAC_PLAY_PAUSE_UNCHANGED\n"
               "    MOV C_DAC_PLAY_PAUSED,0\n"
               "    STC\n"
               "    RET\n");
}

void combo_dac_play_emit_pending(TaskWriter *code, int event_number) {
    if (event_number < 0) return;
    task_write(code,
               "    CMP C_DAC_PLAY_DONE,0\n"
               "    JE C_DAC_PLAY_DISPATCHED\n"
               "    MOV C_DAC_PLAY_DONE,0\n"
               "    CALL C_EVENT_%d\n"
               "C_DAC_PLAY_DISPATCHED:\n",
               event_number);
}
