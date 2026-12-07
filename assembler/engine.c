#include "engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Generated arrays, with definitions matching engine.h. */
#include "asm_data.h"

#define ASM_VALID_MASK ((1u << M_COUNT) - 1u)
#define ASM_HAS(mask, id) (((mask) & (1u << (id))) != 0u)

typedef struct {
    char *out;
    size_t capacity;
    size_t used;
    int first;
    int failed;
} AsmWriter;

static char asm_error[256];

static const char *asm_safe(const char *value)
{
    return value != NULL ? value : "";
}

static void asm_append_n(AsmWriter *writer, const char *value, size_t length)
{
    if (writer->failed) return;
    if (length > writer->capacity - writer->used - 1u) {
        writer->failed = 1;
        return;
    }
    if (length != 0u) {
        memcpy(writer->out + writer->used, value, length);
        writer->used += length;
    }
    writer->out[writer->used] = '\0';
}

static void asm_append(AsmWriter *writer, const char *value)
{
    asm_append_n(writer, value, strlen(value));
}

static void asm_entry_begin(AsmWriter *writer)
{
    if (!writer->first) asm_append(writer, "\n");
    writer->first = 0;
}

static void asm_entry(AsmWriter *writer, const char *value)
{
    asm_entry_begin(writer);
    asm_append(writer, value);
}

static int asm_name_character(unsigned char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_';
}

/* Trim trailing whitespace as in the JavaScript builder, including UTF-8
 * whitespace pasted at the end of a code field.
 */
static int asm_whitespace(unsigned long codepoint)
{
    return (codepoint >= 0x09ul && codepoint <= 0x0Dul) ||
           codepoint == 0x20ul || codepoint == 0xA0ul ||
           codepoint == 0x1680ul ||
           (codepoint >= 0x2000ul && codepoint <= 0x200Aul) ||
           codepoint == 0x2028ul || codepoint == 0x2029ul ||
           codepoint == 0x202Ful || codepoint == 0x205Ful ||
           codepoint == 0x3000ul || codepoint == 0xFEFFul;
}

static size_t asm_trim_end(const char *value)
{
    size_t end;
    size_t start;
    size_t count;
    size_t index;
    unsigned long codepoint;
    unsigned char lead;
    unsigned char ch;
    int valid;
    value = asm_safe(value);
    end = strlen(value);
    while (end != 0u) {
        start = end - 1u;
        while (start != 0u &&
               (((unsigned char)value[start] & 0xC0u) == 0x80u)) --start;
        count = end - start;
        lead = (unsigned char)value[start];
        valid = 1;
        if (lead < 0x80u && count == 1u) {
            codepoint = lead;
        } else if (lead >= 0xC2u && lead <= 0xDFu && count == 2u) {
            codepoint = lead & 0x1Fu;
        } else if (lead >= 0xE0u && lead <= 0xEFu && count == 3u) {
            codepoint = lead & 0x0Fu;
        } else if (lead >= 0xF0u && lead <= 0xF4u && count == 4u) {
            codepoint = lead & 0x07u;
        } else {
            codepoint = 0ul;
            valid = 0;
        }
        for (index = start + 1u; valid && index < end; ++index) {
            ch = (unsigned char)value[index];
            if ((ch & 0xC0u) != 0x80u) valid = 0;
            codepoint = (codepoint << 6) | (ch & 0x3Fu);
        }
        if (!valid || !asm_whitespace(codepoint)) break;
        end = start;
    }
    return end;
}

static int asm_user_text_valid(const char *value, size_t length)
{
    size_t index;
    unsigned char ch, quote = 0;
    int comment = 0;
    for (index = 0u; index < length; ++index) {
        ch = (unsigned char)value[index];
        if (ch == '\n' || ch == '\r') {
            quote = 0;
            comment = 0;
            continue;
        }
        if (ch == '\t') continue;
        if (ch < 0x20u || ch == 0x7Fu) return 0;
        if (comment) continue;
        if (ch > 0x7Eu) return 0;
        if (quote) {
            if (ch == quote && index + 1u < length && (unsigned char)value[index + 1u] == quote)
                ++index;
            else if (ch == quote) quote = 0;
        } else if (ch == '\'' || ch == '"') quote = ch;
        else if (ch == ';') comment = 1;
    }
    return 1;
}

static void asm_user_entry(AsmWriter *writer, const char *value, size_t length)
{
    size_t index;
    char ch;
    value = asm_safe(value);
    asm_entry_begin(writer);
    for (index = 0u; index < length; ++index) {
        ch = value[index];
        if (ch == '\r') {
            ch = '\n';
            if (index + 1u < length && value[index + 1u] == '\n') ++index;
        }
        asm_append_n(writer, &ch, 1u);
    }
}

static const char *asm_module_field(const AsmModule *module, int kind)
{
    if (kind == 0) return asm_safe(module->equ);
    if (kind == 1) return asm_safe(module->data);
    if (kind == 2) return asm_safe(module->init);
    return asm_safe(module->code);
}

static int asm_has_section(unsigned mask, int kind)
{
    int index;
    for (index = 0; index < M_COUNT; ++index) {
        if (ASM_HAS(mask, index) &&
            asm_trim_end(asm_module_field(&asm_modules[index], kind)) != 0u)
            return 1;
    }
    return 0;
}

static int asm_write_manual_pic(AsmWriter *writer, const char *code, size_t length)
{
    static const char irq6_done[] = "\nPIC_IRQ6_DONE:\n";
    static const char irq7_done[] = "\nPIC_IRQ7_DONE:\n";
    static const char eoi[] =
        "    MOV AL,20H              ; 通知主片 8259 本路中断服务结束。\n"
        "    OUT 20H,AL\n";
    const char *icw4 = strstr(code, "\n    MOV AL,03H ");
    const char *after_icw4;
    const char *irq6;
    const char *irq7;
    const char *end = code + length;
    if (icw4 == NULL) return 0;
    ++icw4;
    after_icw4 = strchr(icw4, '\n');
    if (after_icw4 == NULL) return 0;
    ++after_icw4;
    irq6 = strstr(after_icw4, irq6_done);
    if (irq6 == NULL) return 0;
    irq6 += sizeof(irq6_done) - 1u;
    irq7 = strstr(irq6, irq7_done);
    if (irq7 == NULL) return 0;
    irq7 += sizeof(irq7_done) - 1u;
    if (irq7 > end) return 0;

    asm_append_n(writer, code, (size_t)(icw4 - code));
    asm_append(writer, "    MOV AL,01H              ; ICW4=01H：8086 方式、手动 EOI。\n");
    /* Both paths into each DONE label still have AX saved on the stack. */
    asm_append_n(writer, after_icw4, (size_t)(irq6 - after_icw4));
    asm_append(writer, eoi);
    asm_append_n(writer, irq6, (size_t)(irq7 - irq6));
    asm_append(writer, eoi);
    asm_append_n(writer, irq7, (size_t)(end - irq7));
    return 1;
}

static int asm_sections(AsmWriter *writer, unsigned mask, int kind, int pic_eoi)
{
    int index;
    const char *value;
    size_t length;
    for (index = 0; index < M_COUNT; ++index) {
        if (!ASM_HAS(mask, index)) continue;
        value = asm_module_field(&asm_modules[index], kind);
        length = asm_trim_end(value);
        if (length == 0u) continue;
        asm_entry_begin(writer);
        asm_append(writer, "; -- ");
        asm_append(writer, asm_modules[index].title);
        asm_append(writer, " --\n");
        if (index == M_PIC && kind == 3 && pic_eoi == ASM_EOI_MANUAL) {
            if (!asm_write_manual_pic(writer, value, length)) return 0;
        } else {
            asm_append_n(writer, value, length);
        }
    }
    return 1;
}

unsigned asm_expand(unsigned mask)
{
    unsigned previous;
    int index;
    mask &= ASM_VALID_MASK;
    do {
        previous = mask;
        for (index = 0; index < M_COUNT; ++index) {
            if (ASM_HAS(mask, index)) mask |= asm_modules[index].deps;
        }
        mask &= ASM_VALID_MASK;
    } while (mask != previous);
    return mask;
}

const char *asm_build(const AsmConfig *cfg, char *out, size_t capacity)
{
    static const int address_modules[4] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *prefixes[4] = {"PPI", "PIT", "ADC", "DAC"};
    static const int bases[4] = {0x600, 0x640, 0x680, 0x6C0};
    const char *allocated[4];
    unsigned mask;
    unsigned pic_mask;
    int pic_eoi = ASM_EOI_AUTO;
    size_t data_length;
    size_t init_length;
    size_t main_length;
    int index;
    int selected_io;
    char line[128];
    char hex_value[16];
    const char *name;
    const char *data;
    const char *init;
    const char *main_code;
    AsmWriter writer;

    if (out != NULL && capacity != 0u) out[0] = '\0';
    if (cfg == NULL) return "配置为空。";
    if (out == NULL || capacity == 0u) return "输出缓冲区不足。";
    if ((cfg->mask & ~ASM_VALID_MASK) != 0u) return "模块选择无效。";
    mask = asm_expand(cfg->mask);
    for (index = 0; index < 4; ++index) allocated[index] = NULL;
    for (index = 0; index < 4; ++index) {
        if (!ASM_HAS(mask, address_modules[index])) continue;
        selected_io = cfg->io[index];
        if (selected_io < 0 || selected_io > 3) {
            sprintf(asm_error, "为 %s 选择 IOY0～IOY3。", prefixes[index]);
            return asm_error;
        }
        if (allocated[selected_io] != NULL) {
            sprintf(asm_error, "%s 和 %s 都占用 IOY%d，请换一个片选。",
                    allocated[selected_io], prefixes[index], selected_io);
            return asm_error;
        }
        allocated[selected_io] = prefixes[index];
    }
    if (ASM_HAS(mask, M_PPI)) {
        if ((cfg->ppi & ~0x1B) != 0x80)
            return "请选择列出的 8255 控制字。";
        if ((ASM_HAS(mask, M_SEG) || ASM_HAS(mask, M_KEY)) && (cfg->ppi & 0x12))
            return "键盘／数码管需要 PA 输出。若要同时采集 ADC，请改用 ADC 延时或中断方式，避开 PA7 查询。";
        if (ASM_HAS(mask, M_KEY) && !(cfg->ppi & 0x01))
            return "键盘需要 PC0～PC3 输入，控制字选 81H 或 89H。";
        if (ASM_HAS(mask, M_ADC_POLL) && !(cfg->ppi & 0x10))
            return "ADC 查询模块要求 PA7 为输入，8255 控制字选 90H。";
    }
    pic_mask = 0xEFu;
    if (ASM_HAS(mask, M_PIC)) {
        if (cfg->irq == 0u || (cfg->irq & ~3u) != 0u)
            return "选了 8259 时，请放行实际接线的 MIR6 或 MIR7。";
        pic_eoi = cfg->pic_eoi;
        if (pic_eoi != ASM_EOI_AUTO && pic_eoi != ASM_EOI_MANUAL)
            return "请选择 8259 的 EOI 模式。";
        if ((cfg->irq & 1u) != 0u) pic_mask &= ~0x40u;
        if ((cfg->irq & 2u) != 0u) pic_mask &= ~0x80u;
    }
    data = asm_safe(cfg->data);
    init = asm_safe(cfg->init);
    main_code = asm_safe(cfg->main);
    data_length = asm_trim_end(data);
    init_length = asm_trim_end(init);
    main_length = asm_trim_end(main_code);
    if (!asm_user_text_valid(data, data_length))
        return "DATA 区的汇编语句需用 ASCII。中文可写在半角分号 ; 后作为注释。";
    if (!asm_user_text_valid(init, init_length))
        return "INIT 区的汇编语句需用 ASCII。中文可写在半角分号 ; 后作为注释。";
    if (!asm_user_text_valid(main_code, main_length))
        return "MAIN 区的汇编语句需用 ASCII。中文可写在半角分号 ; 后作为注释。";

    writer.out = out;
    writer.capacity = capacity;
    writer.used = 0u;
    writer.first = 1;
    writer.failed = 0;

    asm_entry_begin(&writer);
    asm_append(&writer, "; TDX-PITE 8086 实验例程  ");
    name = cfg->name;
    if (name == NULL || *name == '\0') name = "CUSTOM";
    while (*name != '\0') {
        if (asm_name_character((unsigned char)*name)) asm_append_n(&writer, name, 1u);
        ++name;
    }
    asm_entry(&writer, "; 接线见同目录的接线单。");
    asm_entry(&writer, ".8086");
    asm_entry(&writer, "");
    asm_entry(&writer, "; ===== 板卡配置与端口常量 =====");
    for (index = 0; index < 4; ++index) {
        if (!ASM_HAS(mask, address_modules[index])) continue;
        selected_io = cfg->io[index];
        sprintf(line, "%s_BASE EQU %04XH ; 片选 IOY%d",
                prefixes[index], bases[selected_io], selected_io);
        asm_entry(&writer, line);
    }
    if (ASM_HAS(mask, M_PPI)) {
        sprintf(line, "PPI_CONTROL EQU %02XH ; 8255 方式和端口方向", cfg->ppi);
        asm_entry(&writer, line);
    }
    if (ASM_HAS(mask, M_PIC)) {
        if (pic_mask >= 0xA0u) sprintf(hex_value, "0%02XH", pic_mask);
        else sprintf(hex_value, "%02XH", pic_mask);
        sprintf(line, "PIC_MASK EQU %s ; 位为 0 时放行，IR4 用于 TDX 通信", hex_value);
        asm_entry(&writer, line);
    }
    if (ASM_HAS(mask, M_SRAM)) asm_entry(&writer, "SRAM_SEG EQU 8000H ; MY0 对应 8000:0000 起始窗口");
    asm_entry(&writer, "");
    asm_sections(&writer, mask, 0, ASM_EOI_AUTO);
    asm_entry(&writer, "");
    asm_entry(&writer, "SSTACK SEGMENT STACK");
    asm_entry(&writer, "    DW 128 DUP(?)");
    asm_entry(&writer, "STACK_TOP LABEL WORD");
    asm_entry(&writer, "SSTACK ENDS");
    asm_entry(&writer, "");
    asm_entry(&writer, "DATA SEGMENT");
    if (!asm_has_section(mask, 1) && data_length == 0u)
        asm_entry(&writer, "CORE_ANCHOR DB 0");
    asm_sections(&writer, mask, 1, ASM_EOI_AUTO);
    asm_entry(&writer, "; ===== 用户变量与常量（USER DATA） =====");
    asm_user_entry(&writer, data, data_length);
    asm_entry(&writer, "DATA ENDS");
    asm_entry(&writer, "");
    asm_entry(&writer, "CODE SEGMENT");
    asm_entry(&writer, "    ASSUME CS:CODE, DS:DATA, SS:SSTACK");
    asm_entry(&writer, "START:");
    asm_entry(&writer, "    CLI");
    asm_entry(&writer, "    MOV AX,SSTACK");
    asm_entry(&writer, "    MOV SS,AX");
    asm_entry(&writer, "    MOV SP,OFFSET STACK_TOP");
    asm_entry(&writer, "    MOV AX,DATA");
    asm_entry(&writer, "    MOV DS,AX");
    asm_sections(&writer, mask, 2, ASM_EOI_AUTO);
    asm_entry(&writer, "; ===== 用户初始化（USER INIT，此时中断关闭） =====");
    asm_user_entry(&writer, init, init_length);
    if (ASM_HAS(mask, M_PIC))
        asm_entry(&writer, "    CALL PIC_INSTALL             ; 安装中断向量并配置 8259");
    asm_entry(&writer, "    STI");
    asm_entry(&writer, "");
    asm_entry(&writer, "; ===== 主循环（MAIN） =====");
    asm_entry(&writer, "MAIN:");
    if (main_length == 0u) asm_entry(&writer, "    ; 在这里写主循环。");
    else asm_user_entry(&writer, main_code, main_length);
    asm_entry(&writer, "    JMP MAIN");
    asm_entry(&writer, "");
    if (!asm_sections(&writer, mask, 3, pic_eoi))
        return "8259 模板缺少手动 EOI 的插入位置。";
    asm_entry(&writer, "");
    asm_entry(&writer, "CODE ENDS");
    asm_entry(&writer, "END START");
    asm_entry(&writer, "");
    if (writer.failed) return "输出缓冲区不足。";
    return NULL;
}

#include "teaching_notes.inc"
