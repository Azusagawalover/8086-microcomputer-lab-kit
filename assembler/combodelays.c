#include "combodelays.h"
#include "combopitanchor.h"

static unsigned slot_bit(unsigned slot)
{
    return slot >= 1u && slot <= COMBO_DELAY_SLOTS ? 1u << (slot - 1u) : 0u;
}

unsigned combo_delay_ticks(unsigned ms, unsigned tick_ms)
{
    if (!ms || ms > COMBO_DELAY_MAX_MS || !tick_ms || ms % tick_ms) return 0u;
    return ms / tick_ms;
}

unsigned long combo_delay_full_ticks(unsigned ms, unsigned reload)
{
    unsigned long interval;
    if (!ms || ms > COMBO_DELAY_MAX_MS || reload < 18u || reload > 65535u) return 0ul;
    interval = 1000ul * reload;
    return (18432ul * ms + interval - 1ul) / interval;
}

int combo_delay_model_arm(ComboDelayState *state, unsigned slot, unsigned ms, unsigned tick_ms)
{
    unsigned bit = slot_bit(slot);
    unsigned ticks = combo_delay_ticks(ms, tick_ms);
    if (!bit || !ticks) return 0;
    state->left[slot - 1u] = ticks;
    state->dirty |= bit;
    state->pending &= ~bit;
    state->full &= ~bit;
    state->phase &= ~bit;
    return 1;
}

int combo_delay_model_arm_full(ComboDelayState *state, unsigned slot, unsigned ms,
                               unsigned reload, unsigned old)
{
    unsigned bit = slot_bit(slot);
    unsigned long ticks = combo_delay_full_ticks(ms, reload);
    if (!bit || !ticks) return 0;
    state->left[slot - 1u] = (unsigned)ticks;
    state->skip[slot - 1u] = old;
    state->dirty &= ~bit;
    state->pending &= ~bit;
    state->full |= bit;
    state->phase |= bit;
    return 1;
}

void combo_delay_model_cancel(ComboDelayState *state, unsigned slot)
{
    unsigned bit = slot_bit(slot);
    if (!bit) return;
    state->left[slot - 1u] = 0u;
    state->skip[slot - 1u] = 0u;
    state->dirty &= ~bit;
    state->pending &= ~bit;
    state->full &= ~bit;
    state->phase &= ~bit;
}

void combo_delay_model_sync(ComboDelayState *state, unsigned queued)
{
    unsigned i;
    for (i = 0u; i < COMBO_DELAY_SLOTS; ++i)
        if (state->dirty & (1u << i)) state->skip[i] = queued;
    state->dirty = 0u;
}

void combo_delay_model_tick(ComboDelayState *state)
{
    unsigned i;
    for (i = 0u; i < COMBO_DELAY_SLOTS; ++i) {
        if (state->full & (1u << i)) continue;
        if (state->skip[i]) --state->skip[i];
        else if (state->left[i] && !--state->left[i]) state->pending |= 1u << i;
    }
}

void combo_delay_model_collect(ComboDelayState *state, unsigned fresh_and_old)
{
    unsigned i, bit, ticks, old;
    for (i = 0u; i < COMBO_DELAY_SLOTS; ++i) {
        bit = 1u << i;
        if (!(state->full & bit) || !state->left[i]) continue;
        old = state->skip[i];
        if (fresh_and_old <= old) {
            state->skip[i] -= fresh_and_old;
            continue;
        }
        state->skip[i] = 0u;
        ticks = fresh_and_old - old;
        if (state->phase & bit) {
            state->phase &= ~bit;
            --ticks;
        }
        if (ticks < state->left[i]) state->left[i] -= ticks;
        else {
            state->left[i] = 0u;
            state->pending |= bit;
        }
    }
}

int combo_delay_model_take(ComboDelayState *state, unsigned slot)
{
    unsigned bit = slot_bit(slot);
    if (!(state->pending & bit)) return 0;
    state->pending &= ~bit;
    return 1;
}

void combo_delay_data(unsigned active, ComboAsm *assembly)
{
    combo_delay_data_full(active, 0u, assembly);
}

void combo_delay_data_full(unsigned active, unsigned full, ComboAsm *assembly)
{
    unsigned slot;
    if (!active) return;
    task_write(&assembly->data, "C_DELAY_PENDING DB 0\nC_DELAY_EVENT DB 0\n");
    task_write(&assembly->init, "    MOV C_DELAY_PENDING,0\n    MOV C_DELAY_EVENT,0\n");
    for (slot = 1u; slot <= COMBO_DELAY_SLOTS; ++slot) {
        if (!(active & slot_bit(slot))) continue;
        task_write(&assembly->data, "C_DELAY%u_LEFT DW 0\nC_DELAY%u_SKIP DW 0\nC_DELAY%u_DIRTY DB 0\n",
                   slot, slot, slot);
        task_write(&assembly->init, "    MOV C_DELAY%u_LEFT,0\n    MOV C_DELAY%u_SKIP,0\n    MOV C_DELAY%u_DIRTY,0\n",
                   slot, slot, slot);
        if (!(full & slot_bit(slot))) continue;
        task_write(&assembly->data, "C_DELAY%u_HI DW 0\nC_DELAY%u_FULL DB 0\nC_DELAY%u_PHASE DB 0\n",
                   slot, slot, slot);
        task_write(&assembly->init, "    MOV C_DELAY%u_HI,0\n    MOV C_DELAY%u_FULL,0\n    MOV C_DELAY%u_PHASE,0\n",
                   slot, slot, slot);
    }
}

void combo_delay_emit_arm_full(unsigned slot, unsigned ms, unsigned reload, TaskWriter *code)
{
    unsigned long ticks = combo_delay_full_ticks(ms, reload);
    if (!slot_bit(slot) || !ticks) {
        code->ok = 0;
        return;
    }
    task_write(code, "    MOV AX,%u\n    MOV DX,%u\n    CALL C_DELAY%u_ARM_FULL\n",
               (unsigned)(ticks & 65535ul), (unsigned)(ticks >> 16), slot);
}

void combo_delay_emit_arm(unsigned slot, unsigned ms, unsigned tick_ms, TaskWriter *code)
{
    unsigned ticks = combo_delay_ticks(ms, tick_ms);
    if (!slot_bit(slot) || !ticks) {
        code->ok = 0;
        return;
    }
    task_write(code, "    MOV AX,%u\n    CALL C_DELAY%u_ARM\n", ticks, slot);
}

void combo_delay_emit_cancel(unsigned slot, TaskWriter *code)
{
    if (!slot_bit(slot)) {
        code->ok = 0;
        return;
    }
    task_write(code, "    CALL C_DELAY%u_CANCEL\n", slot);
}

static void call_slots(unsigned active, TaskWriter *code, const char *operation)
{
    unsigned slot;
    for (slot = 1u; slot <= COMBO_DELAY_SLOTS; ++slot)
        if (active & slot_bit(slot)) task_write(code, "    CALL C_DELAY%u_%s\n", slot, operation);
}

void combo_delay_sync(unsigned active, TaskWriter *code)
{
    call_slots(active, code, "SYNC");
}

void combo_delay_tick(unsigned active, TaskWriter *code)
{
    call_slots(active, code, "TICK");
}

void combo_delay_emit_collect(unsigned full, TaskWriter *code)
{
    if (full) task_write(code, "    CALL C_DELAY_FULL_COLLECT\n");
}

void combo_delay_done(unsigned active, unsigned event, TaskWriter *code)
{
    unsigned slot, bit;
    for (slot = 1u; slot <= COMBO_DELAY_SLOTS; ++slot) {
        bit = slot_bit(slot);
        if (!(active & bit)) continue;
        task_write(code,
            "    TEST C_DELAY_PENDING,%u\n"
            "    JZ C_DELAY_NEXT%u\n"
            "    AND C_DELAY_PENDING,0%02XH\n"
            "    MOV C_DELAY_EVENT,%u\n"
            "    CALL C_EVENT_%u\n"
            "C_DELAY_NEXT%u:\n", bit, slot, 255u - bit, slot, event, slot);
    }
}

static void clear_full(TaskWriter *code, unsigned slot)
{
    task_write(code, "    MOV C_DELAY%u_HI,0\n    MOV C_DELAY%u_FULL,0\n    MOV C_DELAY%u_PHASE,0\n",
               slot, slot, slot);
}

static void write_controls(TaskWriter *code, unsigned slot, unsigned keep, int full)
{
    task_write(code,
        "\nC_DELAY%u_ARM:\n"
        "    MOV C_DELAY%u_LEFT,AX\n"
        "    MOV C_DELAY%u_DIRTY,1\n"
        "    AND C_DELAY_PENDING,0%02XH\n", slot, slot, slot, keep);
    if (full) clear_full(code, slot);
    task_write(code, "    RET\n");
    task_write(code,
        "C_DELAY%u_CANCEL:\n"
        "    MOV C_DELAY%u_LEFT,0\n"
        "    MOV C_DELAY%u_SKIP,0\n"
        "    MOV C_DELAY%u_DIRTY,0\n"
        "    AND C_DELAY_PENDING,0%02XH\n", slot, slot, slot, slot, keep);
    if (full) clear_full(code, slot);
    task_write(code, "    RET\n");
}

static void write_progress(TaskWriter *code, unsigned slot, unsigned bit, int full)
{
    task_write(code,
        "C_DELAY%u_SYNC:\n"
        "    CMP C_DELAY%u_DIRTY,0\n"
        "    JE C_DELAY%u_SYNC_END\n"
        "    MOV AX,C_PITQ\n"
        "    MOV C_DELAY%u_SKIP,AX\n"
        "    MOV C_DELAY%u_DIRTY,0\n"
        "C_DELAY%u_SYNC_END:\n"
        "    RET\n", slot, slot, slot, slot, slot, slot);
    task_write(code, "C_DELAY%u_TICK:\n", slot);
    if (full) task_write(code, "    CMP C_DELAY%u_FULL,0\n    JNE C_DELAY%u_TICK_END\n", slot, slot);
    task_write(code,
        "    CMP C_DELAY%u_SKIP,0\n"
        "    JE C_DELAY%u_COUNT\n"
        "    DEC C_DELAY%u_SKIP\n"
        "    RET\n"
        "C_DELAY%u_COUNT:\n", slot, slot, slot, slot);
    task_write(code,
        "    CMP C_DELAY%u_LEFT,0\n"
        "    JE C_DELAY%u_TICK_END\n"
        "    DEC C_DELAY%u_LEFT\n"
        "    JNZ C_DELAY%u_TICK_END\n"
        "    OR C_DELAY_PENDING,%u\n"
        "C_DELAY%u_TICK_END:\n"
        "    RET\n", slot, slot, slot, slot, bit, slot);
}

static void write_anchor(TaskWriter *code, int pit_irq)
{
    task_write(code, "\n; 记住启动前已经到达的 PIT 中断，包括 8259 中尚未响应的边沿。\n");
    combo_emit_pit_anchor(code, pit_irq, "C_DELAY_FULL_ANCHOR");
}

static void write_full_controls(TaskWriter *code, unsigned slot, unsigned keep)
{
    task_write(code,
        "\nC_DELAY%u_ARM_FULL:\n"
        "    MOV C_DELAY%u_LEFT,AX\n"
        "    MOV C_DELAY%u_HI,DX\n"
        "    MOV C_DELAY%u_FULL,1\n"
        "    MOV C_DELAY%u_PHASE,1\n"
        "    MOV C_DELAY%u_DIRTY,0\n"
        "    AND C_DELAY_PENDING,0%02XH\n"
        "    CALL C_DELAY_FULL_ANCHOR\n"
        "    MOV C_DELAY%u_SKIP,AX\n"
        "    RET\n", slot, slot, slot, slot, slot, slot, keep, slot);
}

static void write_full_progress(TaskWriter *code, unsigned slot, unsigned bit)
{
    task_write(code,
        "C_DELAY%u_COLLECT:\n"
        "    CMP C_DELAY%u_FULL,1\n"
        "    JNE C_DELAY%u_COLLECT_END\n"
        "    MOV AX,C_DELAY%u_LEFT\n"
        "    OR AX,C_DELAY%u_HI\n"
        "    JZ C_DELAY%u_COLLECT_END\n"
        "    MOV AX,CX\n"
        "    CMP AX,C_DELAY%u_SKIP\n"
        "    JA C_DELAY%u_AFTER_OLD\n"
        "    SUB C_DELAY%u_SKIP,AX\n"
        "    RET\n"
        "C_DELAY%u_AFTER_OLD:\n"
        "    SUB AX,C_DELAY%u_SKIP\n"
        "    MOV C_DELAY%u_SKIP,0\n", slot, slot, slot, slot, slot, slot, slot, slot, slot, slot, slot, slot);
    task_write(code,
        "    CMP C_DELAY%u_PHASE,0\n"
        "    JE C_DELAY%u_FULL_COUNT\n"
        "    MOV C_DELAY%u_PHASE,0\n"
        "    DEC AX\n"
        "    JZ C_DELAY%u_COLLECT_END\n"
        "C_DELAY%u_FULL_COUNT:\n"
        "    SUB C_DELAY%u_LEFT,AX\n"
        "    SBB C_DELAY%u_HI,0\n"
        "    JC C_DELAY%u_FULL_DONE\n"
        "    MOV AX,C_DELAY%u_LEFT\n"
        "    OR AX,C_DELAY%u_HI\n"
        "    JNZ C_DELAY%u_COLLECT_END\n", slot, slot, slot, slot, slot, slot, slot, slot, slot, slot, slot);
    task_write(code,
        "C_DELAY%u_FULL_DONE:\n"
        "    MOV C_DELAY%u_LEFT,0\n"
        "    MOV C_DELAY%u_HI,0\n"
        "    OR C_DELAY_PENDING,%u\n"
        "C_DELAY%u_COLLECT_END:\n"
        "    RET\n", slot, slot, slot, bit, slot);
}

static void write_full_collect(TaskWriter *code, unsigned full)
{
    task_write(code,
        "\n; 首个新边沿只建立相位，其后累计完整的 8254 节拍。\n"
        "C_DELAY_FULL_COLLECT:\n"
        "    PUSH AX\n"
        "    PUSH CX\n"
        "    XOR AH,AH\n"
        "    MOV CX,AX\n");
    call_slots(full, code, "COLLECT");
    task_write(code, "    POP CX\n    POP AX\n    RET\n");
}

void combo_delay_helpers(unsigned active, TaskWriter *code)
{
    combo_delay_helpers_full(active, 0u, 0, code);
}

void combo_delay_helpers_full(unsigned active, unsigned full, int pit_irq, TaskWriter *code)
{
    unsigned slot, bit;
    int supports_full;
    if (full && pit_irq != 6 && pit_irq != 7) {
        code->ok = 0;
        return;
    }
    if (active) task_write(code, "\n; 单次延时共用 8254 节拍，重新启动时跳过排队的旧节拍。\n");
    for (slot = 1u; slot <= COMBO_DELAY_SLOTS; ++slot) {
        bit = slot_bit(slot);
        if (!(active & bit)) continue;
        supports_full = (full & bit) != 0u;
        write_controls(code, slot, 255u - bit, supports_full);
        write_progress(code, slot, bit, supports_full);
        if (!supports_full) continue;
        write_full_controls(code, slot, 255u - bit);
        write_full_progress(code, slot, bit);
    }
    if (full) {
        write_anchor(code, pit_irq);
        write_full_collect(code, full);
    }
}
