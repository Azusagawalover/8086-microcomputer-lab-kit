#include "combosramrecords.h"

#include <stdio.h>
#include <string.h>

static char layout_error[192];

static const char *record_range(const ComboSramRecord *record)
{
    if (record->width != 1u && record->width != 2u) return "SRAM 记录宽度须为 1 字节或 2 字节。";
    if (record->base >= COMBO_SRAM_BYTES || !record->count || record->count > COMBO_SRAM_BYTES ||
        record->stride < record->width || record->stride > COMBO_SRAM_BYTES)
        return "SRAM 起点、条数或步长无效。记录步长不能小于单条宽度。";
    if (record->width > COMBO_SRAM_BYTES - record->base ||
        record->count - 1u > (COMBO_SRAM_BYTES - record->base - record->width) / record->stride)
        return "SRAM 最后一条记录超出 8000:0000～3FFF 的 16 KB 范围。";
    return NULL;
}

static int valid_slot(unsigned slot)
{
    return slot >= 1u && slot <= COMBO_SRAM_RECORDS;
}

const char *combo_sram_record_pack(unsigned slot, const ComboSramRecord *record,
                                  int *arg, int *extra)
{
    const char *error;
    if (!valid_slot(slot)) return "SRAM 记录编号须为 R1～R4。";
    if (!record || !arg || !extra) return "缺少 SRAM 记录参数。";
    error = record_range(record);
    if (error) return error;
    *arg = (int)((slot << 16) | ((record->width - 1u) << 14) | record->base);
    *extra = (int)(((record->count - 1u) << 14) | (record->stride - 1u));
    return NULL;
}

const char *combo_sram_record_define(ComboSramLayout *layout, int arg, int extra)
{
    const char *error;
    ComboSramRecord record;
    unsigned id = (unsigned)arg >> 16;
    if (!layout || !valid_slot(id) || ((unsigned)arg & 0x8000u) || extra < 0 || extra > 0x0FFFFFFF)
        return "SRAM 记录定义参数无效。";
    if (layout->record[id - 1u].count) return "同一个 SRAM 记录编号只能定义一次。";
    record.base = (unsigned)arg & 0x3FFFu;
    record.width = 1u + (((unsigned)arg >> 14) & 1u);
    record.count = 1u + ((unsigned)extra >> 14);
    record.stride = 1u + ((unsigned)extra & 0x3FFFu);
    error = record_range(&record);
    if (error) return error;
    layout->record[id - 1u] = record;
    return NULL;
}

static const char *occupy(const ComboSramRecord *record, unsigned slot, unsigned char *used,
                          unsigned legacy_begin, unsigned legacy_end)
{
    unsigned i, byte, first, address, mask;
    const char *error = record_range(record);
    if (error) return error;
    for (i = 0; i < record->count; ++i) {
        first = record->base + i * record->stride;
        for (byte = 0; byte < record->width; ++byte) {
            address = first + byte;
            mask = 1u << (address % 8u);
            if (address >= legacy_begin && address < legacy_end) {
                sprintf(layout_error, "SRAM 记录 R%u 的 %04XH 与原有 SRAM 字区重叠。", slot, address);
                return layout_error;
            }
            if (used[address / 8u] & mask) {
                sprintf(layout_error, "SRAM 记录 R%u 的 %04XH 与其他记录重叠。", slot, address);
                return layout_error;
            }
            used[address / 8u] |= (unsigned char)mask;
        }
    }
    return NULL;
}

const char *combo_sram_record_check(const ComboSramLayout *layout,
                                   int legacy_base, int legacy_words, int legacy_active)
{
    unsigned char used[COMBO_SRAM_BYTES / 8u] = {0};
    unsigned legacy_begin = 0, legacy_end = 0, i;
    const char *error;
    if (!layout) return "缺少 SRAM 记录布局。";
    if (legacy_active) {
        if (legacy_base < 0 || legacy_base > 0x3FFE || legacy_words < 1 ||
            legacy_words > (0x4000 - legacy_base) / 2)
            return "原有 SRAM 字区超出 16 KB 范围。";
        legacy_begin = (unsigned)legacy_base;
        legacy_end = legacy_begin + 2u * (unsigned)legacy_words;
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!layout->record[i].count) continue;
        error = occupy(&layout->record[i], i + 1u, used, legacy_begin, legacy_end);
        if (error) return error;
    }
    return NULL;
}

static int reading(int operation)
{
    return operation == COMBO_SRAM_OP_LOAD || operation == COMBO_SRAM_OP_NEXT;
}

const char *combo_sram_record_access(const ComboSramLayout *layout, int operation,
                                    int arg, int extra, ComboSramAccess *access)
{
    unsigned id = (unsigned)arg >> 16;
    unsigned index = (unsigned)arg & 0xFFFFu;
    if (!layout || !valid_slot(id) || !layout->record[id - 1u].count)
        return "先定义要访问的 SRAM 记录 R1～R4。";
    if (operation < COMBO_SRAM_OP_LOAD || operation > COMBO_SRAM_OP_REWIND)
        return "SRAM 记录操作无效。";
    if (operation == COMBO_SRAM_OP_REWIND) {
        if (index || extra) return "SRAM 记录回到首条时，索引与附加值应为 0。";
    } else {
        if (operation == COMBO_SRAM_OP_APPEND || operation == COMBO_SRAM_OP_NEXT) {
            if (index) return "按顺序访问 SRAM 记录时，索引应为 0。";
        } else if (index >= layout->record[id - 1u].count) {
            return "SRAM 记录索引超出定义范围，首条索引为 0。";
        }
        if (extra < 0 || (unsigned)extra > (reading(operation) ? COMBO_VAR_LIMIT : COMBO_SRAM_VALUE_ADC))
            return "SRAM 记录值填 0（当前值）或 1～8（V1～V8），写入可填 9（ADC）。";
    }
    if (access) {
        access->operation = operation;
        access->record = id;
        access->index = index;
        access->value_slot = (unsigned)extra;
    }
    return NULL;
}

void combo_sram_record_track(ComboSramLayout *layout, const ComboSramAccess *access)
{
    unsigned bit = 1u << (access->record - 1u);
    if (access->operation == COMBO_SRAM_OP_NEXT) layout->read_cursor |= bit;
    if (access->operation == COMBO_SRAM_OP_APPEND) layout->write_cursor |= bit;
    if (layout->record[access->record - 1u].width != 1u || access->operation == COMBO_SRAM_OP_REWIND) return;
    if (reading(access->operation)) layout->byte_load = 1;
    else layout->byte_store = 1;
}

unsigned combo_sram_read(const unsigned char memory[COMBO_SRAM_BYTES], unsigned offset, unsigned width)
{
    unsigned value = memory[offset];
    if (width == 2u) value |= (unsigned)memory[offset + 1u] << 8;
    return value;
}

void combo_sram_write(unsigned char memory[COMBO_SRAM_BYTES], unsigned offset, unsigned width, unsigned value)
{
    memory[offset] = (unsigned char)value;
    if (width == 2u) memory[offset + 1u] = (unsigned char)(value >> 8);
}

int combo_sram_record_run(const ComboSramLayout *layout, ComboSramCursors *cursors,
                          const ComboSramAccess *access, unsigned char memory[COMBO_SRAM_BYTES],
                          unsigned *value, int adc_valid, unsigned *address)
{
    unsigned i = access->record - 1u, index = access->index, offset;
    const ComboSramRecord *record = &layout->record[i];
    if (access->operation == COMBO_SRAM_OP_REWIND) {
        cursors->read[i] = cursors->write[i] = 0;
        return 0;
    }
    if (access->value_slot == COMBO_SRAM_VALUE_ADC && !adc_valid) return 0;
    if (access->operation == COMBO_SRAM_OP_APPEND) {
        index = cursors->write[i];
        cursors->write[i] = (index + 1u) % record->count;
    } else if (access->operation == COMBO_SRAM_OP_NEXT) {
        index = cursors->read[i];
        cursors->read[i] = (index + 1u) % record->count;
    }
    offset = record->base + index * record->stride;
    if (reading(access->operation)) *value = combo_sram_read(memory, offset, record->width);
    else combo_sram_write(memory, offset, record->width, *value);
    if (address) *address = offset;
    return 1;
}

static void cursor_data(TaskWriter *data, TaskWriter *init, char type, unsigned slot, unsigned base)
{
    task_write(data, "C_SR_%c%u DW %u\n", type, slot, base);
    task_write(init, "    MOV C_SR_%c%u,%u\n", type, slot, base);
}

void combo_sram_record_data(const ComboSramLayout *layout, TaskWriter *data, TaskWriter *init)
{
    unsigned i;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (layout->read_cursor & (1u << i)) cursor_data(data, init, 'R', i + 1u, layout->record[i].base);
        if (layout->write_cursor & (1u << i)) cursor_data(data, init, 'W', i + 1u, layout->record[i].base);
    }
}

static void emit_cursor_advance(const ComboSramRecord *record, unsigned slot, char kind,
                                unsigned row, TaskWriter *code)
{
    if (record->count == 1u) return;
    task_write(code,
               "    ADD SI,%u\n"
               "    CMP SI,%u\n"
               "    JB C_SR_KEEP_%u\n"
               "    MOV SI,%u\n"
               "C_SR_KEEP_%u:\n"
               "    MOV C_SR_%c%u,SI\n",
               record->stride, record->base + record->count * record->stride,
               row, record->base, row, kind, slot);
}

static void emit_transfer(const ComboSramAccess *access, unsigned width, TaskWriter *code)
{
    char name[20];
    const char *value = "C_VALUE";
    if (access->value_slot == COMBO_SRAM_VALUE_ADC) value = "C_ADC_VALUE";
    else if (access->value_slot) {
        sprintf(name, "C_VAR_%u", access->value_slot);
        value = name;
    }
    if (reading(access->operation)) {
        task_write(code, "    CALL %s\n    MOV %s,AX\n",
                   width == 1u ? "C_SR_READ_BYTE" : "SRAM_READ_WORD", value);
    } else {
        if (access->value_slot == COMBO_SRAM_VALUE_ADC)
            task_write(code, "    XOR AX,AX\n    MOV AL,%s\n", value);
        else task_write(code, "    MOV AX,%s\n", value);
        task_write(code, "    CALL %s\n", width == 1u ? "C_SR_WRITE_BYTE" : "SRAM_WRITE_WORD");
    }
}

void combo_sram_record_emit(const ComboSramLayout *layout, const ComboSramAccess *access,
                            unsigned row, int mark_write, TaskWriter *code)
{
    unsigned slot = access->record, bit = 1u << (slot - 1u);
    const ComboSramRecord *record = &layout->record[slot - 1u];
    char cursor = 0;
    if (access->operation == COMBO_SRAM_OP_REWIND) {
        if (layout->read_cursor & bit) task_write(code, "    MOV C_SR_R%u,%u\n", slot, record->base);
        if (layout->write_cursor & bit) task_write(code, "    MOV C_SR_W%u,%u\n", slot, record->base);
        return;
    }
    if (access->value_slot == COMBO_SRAM_VALUE_ADC)
        task_write(code, "    CMP C_ADC_VALID,0\n    JE C_SR_SKIP_%u\n", row);
    task_write(code, "    PUSH AX\n    PUSH SI\n");
    if (access->operation == COMBO_SRAM_OP_APPEND) cursor = 'W';
    if (access->operation == COMBO_SRAM_OP_NEXT) cursor = 'R';
    if (cursor) task_write(code, "    MOV SI,C_SR_%c%u\n", cursor, slot);
    else task_write(code, "    MOV SI,%u\n", record->base + access->index * record->stride);
    emit_transfer(access, record->width, code);
    if (mark_write && !reading(access->operation)) task_write(code, "    CALL C_SRV_MARK_%u\n", slot);
    if (cursor) emit_cursor_advance(record, slot, cursor, row, code);
    task_write(code, "    POP SI\n    POP AX\n");
    if (access->value_slot == COMBO_SRAM_VALUE_ADC) task_write(code, "C_SR_SKIP_%u:\n", row);
}

static void byte_helper(int load, TaskWriter *code)
{
    task_write(code,
               "\nC_SR_%s_BYTE:\n"
               "    PUSH ES\n"
               "    PUSH DX\n"
               "    MOV DX,SRAM_SEG\n"
               "    MOV ES,DX\n", load ? "READ" : "WRITE");
    if (load) task_write(code, "    MOV AL,ES:[SI]\n    XOR AH,AH\n");
    else task_write(code, "    MOV ES:[SI],AL\n");
    task_write(code, "    POP DX\n    POP ES\n    RET\n");
}

void combo_sram_record_helpers(const ComboSramLayout *layout, TaskWriter *code)
{
    if (layout->byte_load) byte_helper(1, code);
    if (layout->byte_store) byte_helper(0, code);
}
