#include "combosramread.h"

const char *combo_sram_group_read_access(const ComboSramLayout *layout, int arg, int extra,
                                         ComboSramGroupRead *access)
{
    ComboSramGroupRead draft;
    ComboSramCapture common;
    const char *error;
    unsigned i, slot, used = 0;
    if (arg < 0 || arg > 0x3FF || extra < 0 || extra > 0xFFFF)
        return "多字段读取参数无效。";
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!((unsigned)arg & (1u << i))) continue;
        slot = ((unsigned)extra >> (i * 4u)) & 0xFu;
        if (slot > COMBO_VAR_LIMIT) return "多字段读取目标填通用值或 V1～V8。";
        if (used & (1u << slot)) return "同一次多字段读取应使用不同的目标变量。";
        used |= 1u << slot;
    }
    error = combo_sram_capture_access(layout, arg & 0x1FF, extra, &common);
    if (error) return error;
    if (common.advance && (used & (1u << common.index_slot)))
        return "自动推进索引时，读取目标与共同索引应使用不同变量。";
    draft.mask = common.mask;
    draft.index_slot = common.index_slot;
    draft.limit = common.limit;
    draft.advance = common.advance;
    draft.only_valid = ((unsigned)arg & COMBO_SRAM_GROUP_READ_VALID) != 0;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) draft.destination[i] = common.source[i];
    if (access) *access = draft;
    return NULL;
}

void combo_sram_group_read_track(ComboSramLayout *layout, ComboSramSparsePlan *sparse,
                                 const ComboSramGroupRead *access)
{
    unsigned i;
    if (access->only_valid) sparse->tracked |= access->mask;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if ((access->mask & (1u << i)) && layout->record[i].width == 1u) layout->byte_load = 1;
    }
}

int combo_sram_group_read_run(const ComboSramLayout *layout, const ComboSramValidity *valid,
                              const ComboSramGroupRead *access, unsigned values[COMBO_VAR_LIMIT + 1u],
                              const unsigned char memory[COMBO_SRAM_BYTES])
{
    unsigned offsets[COMBO_SRAM_RECORDS], words[COMBO_SRAM_RECORDS];
    unsigned i, index = values[access->index_slot];
    if (index >= access->limit) return 0;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *record = &layout->record[i];
        if (!(access->mask & (1u << i))) continue;
        offsets[i] = record->base + index * record->stride;
        if (access->only_valid && !combo_sram_valid_contains(valid, offsets[i])) return 0;
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(access->mask & (1u << i))) continue;
        words[i] = combo_sram_read(memory, offsets[i], layout->record[i].width);
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (access->mask & (1u << i)) values[access->destination[i]] = words[i];
    }
    if (access->advance) values[access->index_slot] = index + 1u;
    return 1;
}

void combo_sram_group_read_emit(unsigned row, TaskWriter *code)
{
    task_write(code, "    CALL C_SRREAD_ROW_%u\n", row);
}

static void emit_valid_guard(unsigned mask, unsigned row, TaskWriter *code)
{
    unsigned i;
    task_write(code, "    MOV BX,DI\n    MOV CL,3\n    SHR BX,CL\n"
                     "    MOV CX,DI\n    AND CL,7\n    MOV AL,1\n    SHL AL,CL\n");
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(mask & (1u << i))) continue;
        task_write(code, "    TEST C_SRV_BITS_%u[BX],AL\n    JNZ C_SRREAD_VALID_%u_%u\n"
                         "    JMP C_SRREAD_DONE_%u\nC_SRREAD_VALID_%u_%u:\n",
                         i + 1u, row, i + 1u, row, row, i + 1u);
    }
}

static void emit_read(const ComboSramRecord *record, TaskWriter *code)
{
    task_write(code, "    MOV AX,DI\n    MOV BX,%u\n    MUL BX\n"
                     "    MOV SI,AX\n    ADD SI,%u\n    CALL %s\n    PUSH AX\n",
                     record->stride, record->base,
                     record->width == 1u ? "C_SR_READ_BYTE" : "SRAM_READ_WORD");
}

void combo_sram_group_read_helper(const ComboSramLayout *layout, const ComboSramGroupRead *access,
                                  unsigned row, TaskWriter *code)
{
    unsigned i, item = 0;
    task_write(code, "\nC_SRREAD_ROW_%u:\n    PUSHF\n"
                     "    PUSH AX\n    PUSH BX\n    PUSH CX\n    PUSH DX\n"
                     "    PUSH SI\n    PUSH DI\n    PUSH BP\n    MOV BP,SP\n"
                     "    MOV DI,C_VAR_%u\n    CMP DI,%u\n    JB C_SRREAD_CHECKED_%u\n"
                     "    JMP C_SRREAD_DONE_%u\nC_SRREAD_CHECKED_%u:\n",
                     row, access->index_slot, access->limit, row, row, row);
    if (access->only_valid) emit_valid_guard(access->mask, row, code);
    /* All bytes and words are collected through SRAM helpers before writing
     * any of the new values back to the ordinary variable area. */
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (access->mask & (1u << i)) emit_read(&layout->record[i], code);
    }
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!(access->mask & (1u << i))) continue;
        task_write(code, "    MOV AX,[BP-%u]\n", ++item * 2u);
        if (access->destination[i]) task_write(code, "    MOV C_VAR_%u,AX\n", access->destination[i]);
        else task_write(code, "    MOV C_VALUE,AX\n");
    }
    if (access->advance) task_write(code, "    INC DI\n    MOV C_VAR_%u,DI\n", access->index_slot);
    task_write(code, "C_SRREAD_DONE_%u:\n    MOV SP,BP\n    POP BP\n    POP DI\n    POP SI\n"
                     "    POP DX\n    POP CX\n    POP BX\n    POP AX\n    POPF\n    RET\n", row);
}

void combo_sram_group_read_describe(int arg, int extra, TaskWriter *code)
{
    unsigned i, slot;
    task_write(code, "共同索引 V%u", ((unsigned)arg >> 4) & 0xFu);
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!((unsigned)arg & (1u << i))) continue;
        slot = ((unsigned)extra >> (i * 4u)) & 0xFu;
        task_write(code, "，R%u 读到", i + 1u);
        if (slot) task_write(code, "V%u", slot);
        else task_write(code, "通用值");
    }
    if ((unsigned)arg & COMBO_SRAM_GROUP_READ_VALID) task_write(code, "，全部有效才读取");
    if ((unsigned)arg & 0x100u) task_write(code, "，读成功后索引加 1");
}
