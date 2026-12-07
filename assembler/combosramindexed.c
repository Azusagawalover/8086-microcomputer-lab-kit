#include "combosramindexed.h"

#include <stdio.h>

static int dynamic_access(int operation)
{
    return operation == COMBO_SRAM_LOAD_VAR || operation == COMBO_SRAM_STORE_VAR;
}

const char *combo_sram_indexed_access(const ComboSramLayout *layout, int operation, int arg, int extra,
                                     ComboSramIndexedAccess *access)
{
    unsigned record = (unsigned)arg >> 16;
    unsigned index = (unsigned)arg & 0xFFFFu;
    if (!layout || !record || record > COMBO_SRAM_RECORDS || !layout->record[record - 1u].count)
        return "先定义要访问的 SRAM 记录 R1～R4。";
    if (operation < 0 || operation >= COMBO_SRAM_INDEXED_COUNT) return "SRAM 扩展操作无效。";
    if (dynamic_access(operation) ? !index || index > COMBO_VAR_LIMIT : index != 0u)
        return "指定可变索引时，索引变量填 V1～V8。有效记录操作无需填写索引。";
    if (extra < 0 || (operation == COMBO_SRAM_CLEAR_VALID ? extra != 0 :
        (unsigned)extra > (operation == COMBO_SRAM_STORE_VAR ? COMBO_SRAM_VALUE_ADC : COMBO_VAR_LIMIT)))
        return "值使用通用值或 V1～V8。写入可选有效 ADC，清空标记无需填写值。";
    if (access) {
        access->operation = operation;
        access->record = record;
        access->index_slot = index;
        access->value_slot = (unsigned)extra;
    }
    return NULL;
}

void combo_sram_indexed_track(ComboSramLayout *layout, ComboSramSparsePlan *plan,
                             const ComboSramIndexedAccess *access)
{
    unsigned index = access->record - 1u, bit = 1u << index;
    if (!dynamic_access(access->operation)) plan->tracked |= bit;
    if (access->operation == COMBO_SRAM_NEXT_VALID) plan->scan |= bit;
    if (layout->record[index].width != 1u) return;
    if (access->operation == COMBO_SRAM_STORE_VAR) layout->byte_store = 1;
    if (access->operation == COMBO_SRAM_LOAD_VAR || access->operation == COMBO_SRAM_NEXT_VALID)
        layout->byte_load = 1;
}

static unsigned element_offset(const ComboSramRecord *record, unsigned index)
{
    return record->base + index * record->stride;
}

static unsigned mark_bit(unsigned offset)
{
    return 1u << (offset % 8u);
}

void combo_sram_valid_mark(ComboSramValidity *state, unsigned record, unsigned offset)
{
    unsigned index = record - 1u, mask = mark_bit(offset);
    unsigned char *bits = &state->marks[offset / 8u];
    if (*bits & mask) return;
    *bits |= (unsigned char)mask;
    if (!state->count[index]) state->first[index] = offset;
    ++state->count[index];
}

int combo_sram_valid_contains(const ComboSramValidity *state, unsigned offset)
{
    return offset < COMBO_SRAM_BYTES && (state->marks[offset / 8u] & mark_bit(offset)) != 0;
}

void combo_sram_valid_rewind(ComboSramValidity *state, unsigned record)
{
    state->next[record - 1u] = 0;
}

static void clear_valid(const ComboSramRecord *record, ComboSramValidity *state, unsigned slot)
{
    unsigned i, offset;
    for (i = 0; i < record->count; ++i) {
        offset = element_offset(record, i);
        state->marks[offset / 8u] &= (unsigned char)~mark_bit(offset);
    }
    state->count[slot] = state->next[slot] = state->first[slot] = 0;
}

static int next_valid(const ComboSramRecord *record, ComboSramValidity *state,
                      unsigned slot, unsigned *offset)
{
    unsigned visited, index = state->next[slot], at;
    if (!state->count[slot]) return 0;
    if (state->count[slot] == 1u) {
        at = state->first[slot];
        index = (at - record->base) / record->stride + 1u;
        state->next[slot] = index == record->count ? 0u : index;
        *offset = at;
        return 1;
    }
    for (visited = 0; visited < record->count; ++visited) {
        at = element_offset(record, index);
        if (++index == record->count) index = 0;
        if (!combo_sram_valid_contains(state, at)) continue;
        state->next[slot] = index;
        *offset = at;
        return 1;
    }
    return 0;
}

int combo_sram_indexed_run(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                           ComboSramValidity *state, ComboSramCursors *cursors,
                           const ComboSramIndexedAccess *access, unsigned char memory[COMBO_SRAM_BYTES],
                           unsigned dynamic_index, unsigned *value, int adc_valid, unsigned *offset)
{
    unsigned slot = access->record - 1u, address;
    const ComboSramRecord *record = &layout->record[slot];
    if (access->operation == COMBO_SRAM_VALID_COUNT) {
        *value = state->count[slot];
        return COMBO_SRAM_COUNTED;
    }
    if (access->operation == COMBO_SRAM_CLEAR_VALID) {
        clear_valid(record, state, slot);
        cursors->read[slot] = cursors->write[slot] = 0;
        return COMBO_SRAM_CLEARED;
    }
    if (access->operation == COMBO_SRAM_NEXT_VALID) {
        if (!next_valid(record, state, slot, &address)) return COMBO_SRAM_SKIPPED;
    } else {
        if (dynamic_index >= record->count || (access->value_slot == COMBO_SRAM_VALUE_ADC && !adc_valid))
            return COMBO_SRAM_SKIPPED;
        address = element_offset(record, dynamic_index);
    }
    if (offset) *offset = address;
    if (access->operation == COMBO_SRAM_STORE_VAR) {
        combo_sram_write(memory, address, record->width, *value);
        if (plan->tracked & (1u << slot)) combo_sram_valid_mark(state, access->record, address);
        return COMBO_SRAM_WRITTEN;
    }
    *value = combo_sram_read(memory, address, record->width);
    return COMBO_SRAM_READ;
}

static unsigned bitmap_size(const ComboSramRecord *record)
{
    return (record->count + 7u) / 8u;
}

void combo_sram_sparse_data(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                            TaskWriter *data, TaskWriter *init)
{
    unsigned i, slot;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(plan->tracked & (1u << i))) continue;
        slot = i + 1u;
        task_write(data, "C_SRV_COUNT_%u DW 0\nC_SRV_BITS_%u DB %u DUP(0)\n",
                   slot, slot, bitmap_size(&layout->record[i]));
        if (plan->scan & (1u << i)) task_write(data, "C_SRV_NEXT_%u DW 0\nC_SRV_FIRST_%u DW 0\n", slot, slot);
        task_write(init, "    CALL C_SRV_CLEAR_%u\n", slot);
    }
}

void combo_sram_sparse_emit_mark(const ComboSramSparsePlan *plan, unsigned record, TaskWriter *code)
{
    if (plan->tracked & (1u << (record - 1u))) task_write(code, "    CALL C_SRV_MARK_%u\n", record);
}

void combo_sram_sparse_emit_rewind(const ComboSramSparsePlan *plan, unsigned record, TaskWriter *code)
{
    if (plan->scan & (1u << (record - 1u))) task_write(code, "    MOV C_SRV_NEXT_%u,0\n", record);
}

static void emit_transfer(const ComboSramIndexedAccess *access, unsigned width, TaskWriter *code)
{
    char storage[24];
    const char *value = "C_VALUE";
    if (access->value_slot == COMBO_SRAM_VALUE_ADC) value = "C_ADC_VALUE";
    else if (access->value_slot) {
        sprintf(storage, "C_VAR_%u", access->value_slot);
        value = storage;
    }
    if (access->operation == COMBO_SRAM_VALID_COUNT) {
        task_write(code, "    PUSH AX\n    MOV AX,C_SRV_COUNT_%u\n    MOV %s,AX\n    POP AX\n",
                   access->record, value);
    } else if (access->operation == COMBO_SRAM_STORE_VAR) {
        if (access->value_slot == COMBO_SRAM_VALUE_ADC)
            task_write(code, "    XOR AX,AX\n    MOV AL,%s\n", value);
        else task_write(code, "    MOV AX,%s\n", value);
        task_write(code, "    CALL %s\n", width == 1u ? "C_SR_WRITE_BYTE" : "SRAM_WRITE_WORD");
    } else {
        task_write(code, "    CALL %s\n    MOV %s,AX\n",
                   width == 1u ? "C_SR_READ_BYTE" : "SRAM_READ_WORD", value);
    }
}

static void emit_index_address(const ComboSramRecord *record, unsigned index_slot,
                               unsigned row, TaskWriter *code)
{
    task_write(code,
               "    MOV AX,C_VAR_%u\n"
               "    CMP AX,%u\n"
               "    JAE C_SRV_NO_ACCESS_%u\n"
               "    PUSH BX\n"
               "    PUSH DX\n"
               "    MOV BX,%u\n"
               "    MUL BX\n"
               "    MOV SI,AX\n"
               "    ADD SI,%u\n"
               "    POP DX\n"
               "    POP BX\n",
               index_slot, record->count, row, record->stride, record->base);
}

void combo_sram_indexed_emit(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                             const ComboSramIndexedAccess *access, unsigned row, TaskWriter *code)
{
    unsigned slot = access->record, index = slot - 1u, bit = 1u << index;
    const ComboSramRecord *record = &layout->record[index];
    if (access->operation == COMBO_SRAM_CLEAR_VALID) {
        task_write(code, "    CALL C_SRV_CLEAR_%u\n", slot);
        if (layout->read_cursor & bit) task_write(code, "    MOV C_SR_R%u,%u\n", slot, record->base);
        if (layout->write_cursor & bit) task_write(code, "    MOV C_SR_W%u,%u\n", slot, record->base);
        return;
    }
    if (access->operation == COMBO_SRAM_VALID_COUNT) {
        emit_transfer(access, record->width, code);
        return;
    }
    if (access->value_slot == COMBO_SRAM_VALUE_ADC)
        task_write(code, "    CMP C_ADC_VALID,0\n    JE C_SRV_NO_ADC_%u\n", row);
    task_write(code, "    PUSH AX\n    PUSH SI\n");
    if (access->operation == COMBO_SRAM_NEXT_VALID)
        task_write(code, "    CALL C_SRV_FIND_%u\n    JC C_SRV_NO_ACCESS_%u\n", slot, row);
    else emit_index_address(record, access->index_slot, row, code);
    emit_transfer(access, record->width, code);
    if (access->operation == COMBO_SRAM_STORE_VAR) combo_sram_sparse_emit_mark(plan, slot, code);
    task_write(code, "C_SRV_NO_ACCESS_%u:\n    POP SI\n    POP AX\n", row);
    if (access->value_slot == COMBO_SRAM_VALUE_ADC) task_write(code, "C_SRV_NO_ADC_%u:\n", row);
}

static void emit_mark_helper(const ComboSramRecord *record, unsigned slot, int scan, TaskWriter *code)
{
    task_write(code,
               "\nC_SRV_MARK_%u:\n"
               "    PUSHF\n    PUSH AX\n    PUSH BX\n    PUSH CX\n    PUSH DX\n"
               "    MOV AX,SI\n    SUB AX,%u\n    XOR DX,DX\n    MOV BX,%u\n    DIV BX\n"
               "    MOV DX,AX\n    MOV BX,AX\n    MOV CL,3\n    SHR BX,CL\n    AND AL,7\n"
               "    MOV CL,AL\n    MOV AL,1\n    SHL AL,CL\n"
               "    TEST C_SRV_BITS_%u[BX],AL\n    JNZ C_SRV_MARKED_%u\n"
               "    OR C_SRV_BITS_%u[BX],AL\n",
               slot, record->base, record->stride, slot, slot, slot);
    if (scan) task_write(code,
                         "    CMP C_SRV_COUNT_%u,0\n    JNE C_SRV_MARK_COUNT_%u\n"
                         "    MOV C_SRV_FIRST_%u,DX\nC_SRV_MARK_COUNT_%u:\n",
                         slot, slot, slot, slot);
    task_write(code,
               "    INC C_SRV_COUNT_%u\n"
               "C_SRV_MARKED_%u:\n"
               "    POP DX\n    POP CX\n    POP BX\n    POP AX\n    POPF\n    RET\n",
               slot, slot);
}

static void emit_clear_helper(const ComboSramRecord *record, unsigned slot, int scan, TaskWriter *code)
{
    task_write(code,
               "\nC_SRV_CLEAR_%u:\n"
               "    PUSHF\n    PUSH AX\n    PUSH CX\n    PUSH DI\n    PUSH ES\n"
               "    PUSH DS\n    POP ES\n    CLD\n    XOR AL,AL\n"
               "    MOV DI,OFFSET C_SRV_BITS_%u\n    MOV CX,%u\n    REP STOSB\n"
               "    MOV C_SRV_COUNT_%u,0\n", slot, slot, bitmap_size(record), slot);
    if (scan) task_write(code, "    MOV C_SRV_NEXT_%u,0\n    MOV C_SRV_FIRST_%u,0\n", slot, slot);
    task_write(code, "    POP ES\n    POP DI\n    POP CX\n    POP AX\n    POPF\n    RET\n");
}

static void emit_find_helper(const ComboSramRecord *record, unsigned slot, TaskWriter *code)
{
    task_write(code,
               "\nC_SRV_FIND_%u:\n"
               "    PUSH BX\n    PUSH CX\n    PUSH DX\n    PUSH DI\n"
               "    CMP C_SRV_COUNT_%u,0\n    JNE C_SRV_FIND_START_%u\n"
               "    JMP C_SRV_FIND_EMPTY_%u\n"
               "C_SRV_FIND_START_%u:\n"
               "    CMP C_SRV_COUNT_%u,1\n    JNE C_SRV_FIND_MANY_%u\n"
               "    MOV DI,C_SRV_FIRST_%u\n    JMP C_SRV_FOUND_%u\n"
               "C_SRV_FIND_MANY_%u:\n    MOV DI,C_SRV_NEXT_%u\n    XOR DX,DX\n",
               slot, slot, slot, slot, slot, slot, slot, slot, slot, slot, slot);
    task_write(code,
               "C_SRV_SCAN_%u:\n"
               "    MOV BX,DI\n    MOV CL,3\n    SHR BX,CL\n"
               "    MOV AL,C_SRV_BITS_%u[BX]\n    OR AL,AL\n    JNZ C_SRV_TEST_BIT_%u\n"
               "    OR DI,7\n    JMP C_SRV_SCAN_STEP_%u\n"
               "C_SRV_TEST_BIT_%u:\n"
               "    MOV CX,DI\n    AND CL,7\n    MOV AH,1\n    SHL AH,CL\n"
               "    TEST AL,AH\n    JNZ C_SRV_FOUND_%u\n"
               "C_SRV_SCAN_STEP_%u:\n", slot, slot, slot, slot, slot, slot, slot);
    task_write(code,
               "    INC DI\n    CMP DI,%u\n    JB C_SRV_SCAN_%u\n"
               "    OR DX,DX\n    JNZ C_SRV_FIND_EMPTY_%u\n"
               "    INC DX\n    XOR DI,DI\n    JMP C_SRV_SCAN_%u\n"
               "C_SRV_FOUND_%u:\n"
               "    MOV AX,DI\n    INC DI\n    CMP DI,%u\n    JB C_SRV_KEEP_%u\n    XOR DI,DI\n"
               "C_SRV_KEEP_%u:\n"
               "    MOV C_SRV_NEXT_%u,DI\n    MOV BX,%u\n    MUL BX\n    MOV SI,AX\n    ADD SI,%u\n"
               "    CLC\n    JMP C_SRV_FIND_END_%u\n"
               "C_SRV_FIND_EMPTY_%u:\n    STC\n"
               "C_SRV_FIND_END_%u:\n    POP DI\n    POP DX\n    POP CX\n    POP BX\n    RET\n",
               record->count, slot, slot, slot, slot, record->count, slot, slot, slot,
               record->stride, record->base, slot, slot, slot);
}

void combo_sram_sparse_helpers(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                               TaskWriter *code)
{
    unsigned i, bit;
    int scan;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        bit = 1u << i;
        if (!(plan->tracked & bit)) continue;
        scan = (plan->scan & bit) != 0;
        emit_mark_helper(&layout->record[i], i + 1u, scan, code);
        emit_clear_helper(&layout->record[i], i + 1u, scan, code);
        if (scan) emit_find_helper(&layout->record[i], i + 1u, code);
    }
}
