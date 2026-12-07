#include "comboadctime.h"

static int timed_mode(int mode)
{
    return mode == 1 || mode == 2;
}

unsigned long combo_adc_time_ticks(int adc_mode, unsigned ms, unsigned reload)
{
    unsigned long clocks, period;
    if (!timed_mode(adc_mode) || !ms || ms > COMBO_ADC_TIMEOUT_MAX_MS ||
        !reload || reload > 65536u) return 0UL;
    clocks = (unsigned long)ms * 18432UL;
    period = (unsigned long)reload * 1000UL;
    return (clocks + period - 1UL) / period + 1UL;
}

int combo_adc_time_arm(ComboAdcTime *time, unsigned long ticks)
{
    if (!time || time->hold || time->left || time->due || !ticks || ticks > 0xFFFFFFFFUL)
        return 0;
    time->left = ticks;
    time->dirty = 1;
    return 1;
}

void combo_adc_time_sync(ComboAdcTime *time, unsigned queued)
{
    if (!time || !time->dirty) return;
    time->skip = queued;
    time->dirty = 0;
}

void combo_adc_time_tick(ComboAdcTime *time)
{
    if (!time || time->dirty) return;
    if (time->skip) --time->skip;
    else if (time->left && !--time->left) time->due = 1;
}

void combo_adc_time_stop(ComboAdcTime *time)
{
    if (!time) return;
    time->left = 0;
    time->skip = 0;
    time->dirty = 0;
    time->due = 0;
}

void combo_adc_time_abandon(ComboAdcTime *time, int adc_mode, int busy_phase)
{
    if (!time) return;
    combo_adc_time_stop(time);
    if (!busy_phase || !timed_mode(adc_mode)) return;
    if (adc_mode == 2) time->hold = COMBO_ADC_TIME_WAIT_IRQ;
    else time->hold = busy_phase == 2 ? COMBO_ADC_TIME_WAIT_HIGH : COMBO_ADC_TIME_WAIT_LOW;
}

/* A consumed edge is never a new sample. Hold the conversion if the old
 * EOC cannot be distinguished from future requests. */
int combo_adc_time_observe(ComboAdcTime *time, int evidence)
{
    if (!time || !time->hold) return 0;
    if (time->hold == COMBO_ADC_TIME_WAIT_IRQ && evidence == COMBO_ADC_TIME_EOC_IRQ)
        time->hold = COMBO_ADC_TIME_READY;
    else if (time->hold == COMBO_ADC_TIME_WAIT_LOW && evidence == COMBO_ADC_TIME_PA7_LOW)
        time->hold = COMBO_ADC_TIME_WAIT_HIGH;
    else if (time->hold == COMBO_ADC_TIME_WAIT_HIGH && evidence == COMBO_ADC_TIME_PA7_HIGH)
        time->hold = COMBO_ADC_TIME_READY;
    return 1;
}

int combo_adc_time_expire(ComboAdcTime *time, int adc_mode, int busy_phase)
{
    if (!time || !time->due || !busy_phase || !timed_mode(adc_mode)) return 0;
    combo_adc_time_abandon(time, adc_mode, busy_phase);
    return 1;
}

void combo_adc_time_data(unsigned long ticks, ComboAsm *assembly)
{
    if (!ticks || ticks > 0xFFFFFFFFUL) {
        assembly->data.ok = 0;
        return;
    }
    task_write(&assembly->data,
        "C_ADC_TIME_START_LO EQU 0%04XH\n"
        "C_ADC_TIME_START_HI EQU 0%04XH\n"
        "C_ADC_TIME_LEFT_LO DW 0\n"
        "C_ADC_TIME_LEFT_HI DW 0\n"
        "C_ADC_TIME_SKIP DW 0\n"
        "C_ADC_TIME_PERIOD DB 0\n"
        "C_ADC_TIME_DUE DB 0\n", (unsigned)(ticks & 65535UL), (unsigned)(ticks >> 16));
    task_write(&assembly->init,
        "    CALL C_ADC_TIME_STOP\n"
        "    MOV C_ADC_TIME_PERIOD,0\n");
    combo_adc_time_guard_data(assembly);
}

void combo_adc_time_guard_data(ComboAsm *assembly)
{
    task_write(&assembly->data, "C_ADC_TIME_HOLD DB 0\n");
    task_write(&assembly->init, "    MOV C_ADC_TIME_HOLD,0\n");
}

void combo_adc_time_emit_arm_guard(TaskWriter *code, const char *end_label)
{
    task_write(code,
        "    CMP C_ADC_TIME_HOLD,0\n"
        "    JNE %s\n", end_label);
}

void combo_adc_time_emit_arm(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_TIME_ARM\n");
}

void combo_adc_time_emit_stop(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_TIME_STOP\n");
}

void combo_adc_time_emit_abandon(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_TIME_ABANDON\n");
}

void combo_adc_time_emit_poll_guard(TaskWriter *code, const char *end_label)
{
    task_write(code,
        "    CMP C_ADC_TIME_HOLD,0\n"
        "    JE C_ADC_TIME_POLL_OPEN\n"
        "    MOV DX,PPI_PA\n"
        "    IN AL,DX\n"
        "    CALL C_ADC_TIME_PA7_STALE\n"
        "    JMP %s\n"
        "C_ADC_TIME_POLL_OPEN:\n", end_label);
}

void combo_adc_time_emit_irq_guard(TaskWriter *code, const char *end_label)
{
    task_write(code,
        "    CMP C_ADC_TIME_HOLD,%d\n"
        "    JNE C_ADC_TIME_IRQ_OPEN\n"
        "    MOV C_ADC_TIME_HOLD,0\n"
        "    JMP %s\n"
        "C_ADC_TIME_IRQ_OPEN:\n", COMBO_ADC_TIME_WAIT_IRQ, end_label);
}

void combo_adc_time_emit_period_callback(int active, TaskWriter *code)
{
    task_write(code, "    MOV C_ADC_TIME_PERIOD,%u\n", active ? 1u : 0u);
}

void combo_adc_time_emit_tick(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_TIME_TICK\n");
}

void combo_adc_time_emit_check(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_TIME_CHECK\n");
}

static void write_control(TaskWriter *code, int adc_mode, int pit_irq)
{
    task_write(code,
        "\nC_ADC_TIME_ARM:\n"
        "    PUSHF\n"
        "    CLI\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV BX,C_PITQ\n"
        "    CMP C_ADC_TIME_PERIOD,0\n"
        "    JE C_ADC_TIME_SNAPSHOT_IRQ\n"
        "    DEC BX\n"
        "C_ADC_TIME_SNAPSHOT_IRQ:\n"
        "    XOR AX,AX\n"
        "    MOV AL,PIC_PENDING%d\n"
        "    CMP C_PIT_FIRST,0\n"
        "    JE C_ADC_TIME_SNAPSHOT_SUM\n"
        "    CMP AL,1\n"
        "    JBE C_ADC_TIME_SNAPSHOT_SUM\n"
        "    MOV AL,1\n"
        "C_ADC_TIME_SNAPSHOT_SUM:\n"
        "    ADD AX,BX\n"
        "    JNC C_ADC_TIME_SNAPSHOT_READY\n"
        "    MOV AX,0FFFFH\n"
        "C_ADC_TIME_SNAPSHOT_READY:\n"
        "    MOV C_ADC_TIME_SKIP,AX\n"
        "    MOV C_ADC_TIME_LEFT_LO,C_ADC_TIME_START_LO\n"
        "    MOV C_ADC_TIME_LEFT_HI,C_ADC_TIME_START_HI\n"
        "    MOV C_ADC_TIME_DUE,0\n"
        "    POP BX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n"
        "C_ADC_TIME_STOP:\n"
        "    MOV C_ADC_TIME_LEFT_LO,0\n"
        "    MOV C_ADC_TIME_LEFT_HI,0\n"
        "    MOV C_ADC_TIME_SKIP,0\n"
        "    MOV C_ADC_TIME_DUE,0\n"
        "    RET\n", pit_irq);
}

static void write_check(TaskWriter *code)
{
    task_write(code,
        "C_ADC_TIME_CHECK:\n"
        "    PUSHF\n"
        "    CMP C_ADC_TIME_DUE,0\n"
        "    JE C_ADC_TIME_CHECK_END\n"
        "    CMP C_ADC_BUSY,0\n"
        "    JE C_ADC_TIME_CHECK_END\n"
        "    CALL C_ADC_TIME_ABANDON\n"
        "    CALL C_ADC_EXPIRE\n"
        "C_ADC_TIME_CHECK_END:\n"
        "    POPF\n"
        "    RET\n");
}

static void write_abandon(TaskWriter *code, int adc_mode, int has_timing)
{
    task_write(code, "C_ADC_TIME_ABANDON:\n    PUSHF\n");
    if (has_timing) combo_adc_time_emit_stop(code);
    task_write(code,
        "    CMP C_ADC_BUSY,0\n"
        "    JE C_ADC_TIME_ABANDON_END\n");
    if (adc_mode == 1)
        task_write(code,
            "    CMP C_ADC_BUSY,2\n"
            "    JE C_ADC_TIME_LATE_HIGH\n"
            "    MOV C_ADC_TIME_HOLD,%d\n"
            "    JMP C_ADC_TIME_ABANDON_END\n"
            "C_ADC_TIME_LATE_HIGH:\n"
            "    MOV C_ADC_TIME_HOLD,%d\n", COMBO_ADC_TIME_WAIT_LOW, COMBO_ADC_TIME_WAIT_HIGH);
    else task_write(code, "    MOV C_ADC_TIME_HOLD,%d\n", COMBO_ADC_TIME_WAIT_IRQ);
    task_write(code,
        "C_ADC_TIME_ABANDON_END:\n"
        "    POPF\n"
        "    RET\n");
}

static void write_stale_poll(int adc_mode, TaskWriter *code)
{
    if (adc_mode == 1)
        task_write(code,
            "C_ADC_TIME_PA7_STALE:\n"
            "    CMP C_ADC_TIME_HOLD,%d\n"
            "    JNE C_ADC_TIME_STALE_HIGH\n"
            "    TEST AL,ADC_EOC_MASK\n"
            "    JNZ C_ADC_TIME_STALE_END\n"
            "    MOV C_ADC_TIME_HOLD,%d\n"
            "    JMP C_ADC_TIME_STALE_END\n"
            "C_ADC_TIME_STALE_HIGH:\n"
            "    TEST AL,ADC_EOC_MASK\n"
            "    JZ C_ADC_TIME_STALE_END\n"
            "    MOV C_ADC_TIME_HOLD,0\n"
            "C_ADC_TIME_STALE_END:\n"
            "    RET\n", COMBO_ADC_TIME_WAIT_LOW, COMBO_ADC_TIME_WAIT_HIGH);
}

void combo_adc_time_guard_helpers(int adc_mode, TaskWriter *code)
{
    if (!timed_mode(adc_mode)) {
        code->ok = 0;
        return;
    }
    write_abandon(code, adc_mode, 0);
    write_stale_poll(adc_mode, code);
}

static void write_clock(TaskWriter *code)
{
    task_write(code,
        "C_ADC_TIME_TICK:\n"
        "    PUSHF\n"
        "    CMP C_ADC_TIME_SKIP,0\n"
        "    JE C_ADC_TIME_ELAPSE\n"
        "    DEC C_ADC_TIME_SKIP\n"
        "    JMP C_ADC_TIME_TICK_END\n"
        "C_ADC_TIME_ELAPSE:\n"
        "    CMP C_ADC_TIME_LEFT_LO,0\n"
        "    JNE C_ADC_TIME_SUBTRACT\n"
        "    CMP C_ADC_TIME_LEFT_HI,0\n"
        "    JE C_ADC_TIME_TICK_END\n"
        "C_ADC_TIME_SUBTRACT:\n"
        "    SUB C_ADC_TIME_LEFT_LO,1\n"
        "    SBB C_ADC_TIME_LEFT_HI,0\n"
        "    JNZ C_ADC_TIME_TICK_END\n"
        "    CMP C_ADC_TIME_LEFT_LO,0\n"
        "    JNE C_ADC_TIME_TICK_END\n"
        "    MOV C_ADC_TIME_DUE,1\n"
        "C_ADC_TIME_TICK_END:\n"
        "    POPF\n"
        "    RET\n");
}

void combo_adc_time_helpers(int adc_mode, int pit_irq, TaskWriter *code)
{
    if (!timed_mode(adc_mode) || (pit_irq != 6 && pit_irq != 7)) {
        code->ok = 0;
        return;
    }
    write_control(code, adc_mode, pit_irq);
    write_abandon(code, adc_mode, 1);
    write_check(code);
    write_stale_poll(adc_mode, code);
    write_clock(code);
}
