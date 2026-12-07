#include "combosramcapture.h"

static unsigned source_slot(int extra, unsigned field)
{
    return ((unsigned)extra >> (field * 4u)) & 0xFu;
}

static unsigned variable_bit(unsigned slot)
{
    return slot >= 1u && slot <= COMBO_VAR_LIMIT ? 1u << (slot - 1u) : 0u;
}

unsigned combo_sram_capture_slots(int arg, int extra)
{
    unsigned i, slot = ((unsigned)arg >> 4) & 0xFu;
    unsigned mask = variable_bit(slot);
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if ((unsigned)arg & (1u << i)) mask |= variable_bit(source_slot(extra, i));
    }
    return mask;
}

int combo_sram_capture_adc(int arg, int extra)
{
    unsigned i;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (((unsigned)arg & (1u << i)) && source_slot(extra, i) == COMBO_SRAM_VALUE_ADC) return 1;
    }
    return 0;
}

const char *combo_sram_capture_access(const ComboSramLayout *layout, int arg, int extra,
                                     ComboSramCapture *access)
{
    ComboSramCapture draft;
    unsigned i, selected = 0;
    if (!layout || arg < 0 || arg > 0x1FF || extra < 0 || extra > 0xFFFF)
        return "多字段 SRAM 参数无效。";
    draft.mask = (unsigned)arg & 0xFu;
    draft.index_slot = ((unsigned)arg >> 4) & 0xFu;
    draft.limit = COMBO_SRAM_BYTES;
    draft.adc = 0;
    draft.advance = ((unsigned)arg & 0x100u) != 0;
    if (!variable_bit(draft.index_slot)) return "共同索引须使用变量 V1～V8。";
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *record = &layout->record[i];
        unsigned slot = source_slot(extra, i);
        draft.source[i] = slot;
        if (!(draft.mask & (1u << i))) {
            if (slot) return "未选记录的字段值应为 0。";
            continue;
        }
        if (!record->count) return "先定义多字段操作用到的每个 SRAM 记录区。";
        if (slot > COMBO_SRAM_VALUE_ADC) return "数据来源使用通用值、V1～V8 或有效 ADC 值。";
        if (record->count < draft.limit) draft.limit = record->count;
        if (slot == COMBO_SRAM_VALUE_ADC) draft.adc = 1;
        ++selected;
    }
    if (selected < 2u) return "多字段操作须选择两个或更多不同的记录区。";
    if (access) *access = draft;
    return NULL;
}

void combo_sram_capture_track(ComboSramLayout *layout, const ComboSramCapture *access)
{
    unsigned i;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if ((access->mask & (1u << i)) && layout->record[i].width == 1u) layout->byte_store = 1;
    }
}

int combo_sram_capture_run(const ComboSramLayout *layout, const ComboSramSparsePlan *sparse,
                           ComboSramValidity *valid, const ComboSramCapture *access,
                           const unsigned values[COMBO_SRAM_VALUE_ADC + 1u], int adc_valid,
                           unsigned char memory[COMBO_SRAM_BYTES], ComboSramCaptureResult *result)
{
    unsigned index = values[access->index_slot], i, bit, committed = 0;
    ComboSramCaptureResult draft = {0};
    if (index >= access->limit || (access->adc && !adc_valid)) return 0;
    draft.next_index = index + (unsigned)access->advance;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *record = &layout->record[i];
        ComboSramWrite *write;
        if (!(access->mask & (1u << i))) continue;
        draft.offset = record->base + index * record->stride;
        draft.width = record->width;
        draft.value = values[access->source[i]];
        write = &draft.writes[draft.write_count++];
        write->offset = (unsigned short)draft.offset;
        write->width = (unsigned char)draft.width;
        write->value = (unsigned short)(draft.value & (draft.width == 1u ? 0xFFu : 0xFFFFu));
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        const ComboSramWrite *write;
        bit = 1u << i;
        if (!(access->mask & bit)) continue;
        write = &draft.writes[committed++];
        combo_sram_write(memory, write->offset, write->width, write->value);
        if (sparse->tracked & bit) combo_sram_valid_mark(valid, i + 1u, write->offset);
    }
    if (result && committed) *result = draft;
    return 1;
}

static void emit_source(unsigned slot, TaskWriter *code)
{
    if (slot == COMBO_SRAM_VALUE_ADC)
        task_write(code, "    XOR AX,AX\n    MOV AL,C_ADC_VALUE\n");
    else if (slot) task_write(code, "    MOV AX,C_VAR_%u\n", slot);
    else task_write(code, "    MOV AX,C_VALUE\n");
    task_write(code, "    PUSH AX\n");
}

static void emit_field(const ComboSramRecord *record, unsigned item, TaskWriter *code)
{
    task_write(code,
               "    MOV AX,DI\n    MOV BX,%u\n    MUL BX\n"
               "    MOV SI,AX\n    ADD SI,%u\n"
               "    MOV AX,[BP-%u]\n    CALL %s\n",
               record->stride, record->base, item * 2u,
               record->width == 1u ? "C_SR_WRITE_BYTE" : "SRAM_WRITE_WORD");
}

void combo_sram_capture_emit(unsigned row, TaskWriter *code)
{
    task_write(code, "    CALL C_SRCAP_ROW_%u\n", row);
}

void combo_sram_capture_helper(const ComboSramLayout *layout, const ComboSramSparsePlan *sparse,
                               const ComboSramCapture *access, unsigned row, TaskWriter *code)
{
    unsigned i, item = 0;
    task_write(code, "\nC_SRCAP_ROW_%u:\n    PUSHF\n", row);
    if (access->adc) task_write(code,
        "    CMP C_ADC_VALID,0\n    JNE C_SRCAP_CHECK_%u\n    JMP C_SRCAP_DONE_%u\nC_SRCAP_CHECK_%u:\n",
        row, row, row);
    task_write(code,
        "    PUSH DI\n    MOV DI,C_VAR_%u\n    CMP DI,%u\n"
        "    JB C_SRCAP_SAVE_%u\n    POP DI\n    JMP C_SRCAP_DONE_%u\nC_SRCAP_SAVE_%u:\n",
        access->index_slot, access->limit, row, row, row);
    task_write(code,
        "    PUSH AX\n    PUSH BX\n    PUSH DX\n    PUSH SI\n    PUSH BP\n    MOV BP,SP\n");
    /* Capture every input before emitting the first write. BP addresses the
     * saved words through SS. The device helpers preserve DI and BP. */
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(access->mask & (1u << i))) continue;
        if (access->source[i] == access->index_slot) task_write(code, "    PUSH DI\n");
        else emit_source(access->source[i], code);
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(access->mask & (1u << i))) continue;
        emit_field(&layout->record[i], ++item, code);
        combo_sram_sparse_emit_mark(sparse, i + 1u, code);
    }
    if (access->advance) task_write(code, "    INC DI\n    MOV C_VAR_%u,DI\n", access->index_slot);
    task_write(code,
        "    MOV SP,BP\n    POP BP\n    POP SI\n    POP DX\n    POP BX\n    POP AX\n    POP DI\n"
        "C_SRCAP_DONE_%u:\n    POPF\n    RET\n", row);
}

void combo_sram_capture_describe(int arg, int extra, TaskWriter *code)
{
    unsigned i, slot;
    task_write(code, "共同索引 V%u", ((unsigned)arg >> 4) & 0xFu);
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!((unsigned)arg & (1u << i))) continue;
        slot = source_slot(extra, i);
        task_write(code, "，R%u 取", i + 1u);
        if (slot == COMBO_SRAM_VALUE_ADC) task_write(code, "ADC");
        else if (slot) task_write(code, "V%u", slot);
        else task_write(code, "通用值");
    }
    if ((unsigned)arg & 0x100u) task_write(code, "，写成功后索引加 1");
}
