/* Presentation layer for complete source. Imported files can remove these
 * comments without changing executable text or user-authored annotations. */

typedef struct {
    const char *context;
    const char *line;
    const char *text;
    int inline_note;
} TeachingNote;

typedef struct {
    const char *name;
    const char *text;
} TeachingSymbol;

#include "teaching_comment_data.h"
#include "teaching_generated_notes.h"

static const char teaching_marker[] = "; · ";
static const char teaching_header[] = "; TDX-PITE 8086 实验例程  ";
static const char teaching_empty_main[] = "; 在这里写主循环。";
static const char teaching_choose_mode[] = "要自动运行，请在「部件模式」选具体功能。手动拼装时，可在 INIT 或 MAIN 调用以下入口。";

static const TeachingSymbol teaching_module_usage[] = {
    {"PPI_SET_MODE:", "8255 已在 START 设置方向。PA 接拨码时设输入，在 MAIN 用 CALL PPI_READ_PA，AL 得到拨码值。"},
    {"PIT_MODE3:", "8254 需要装入初值。CLK0 接 18.432 kHz 时，在 INIT 写 MOV AX,4800H 和 CALL PIT_MODE3，OUT0 每秒一个周期。"},
    {"PIC_INSTALL:", "8259 已安装向量。MAIN 按接线取事件，MIR6 用 CALL PIC_TAKE6，MIR7 用 CALL PIC_TAKE7，AL 得到事件数。"},
    {"SEG_REFRESH:", "数码管用 PA 位选、PB 段选。INIT 写 MOV AL,12 和 CALL SEG_SHOW_U8，MAIN 每轮用 CALL SEG_REFRESH 刷新。"},
    {"KEY_READ:", "矩阵键盘用 PA0～PA3 输出列选、PC0～PC3 输入行值。MAIN 每轮用 CALL KEY_READ，AL 为新键码，FFH 表示无事件。"},
    {"ADC_SAMPLE_DELAY:", "ADC0809 延时采样可在 MAIN 用 CALL ADC_SAMPLE_DELAY，AL 得到样点。把 ADJ 接到对应的 IN，并按通道接 A/B/C。"},
    {"ADC_SAMPLE_POLL:", "ADC 查询需把 EOC 接到设为输入的 PA7。MAIN 用 CALL ADC_SAMPLE_POLL，AL 得到样点，接线异常时可能一直等待。"},
    {"DAC_WRITE:", "TLC7528 用 AL 传样点。INIT 写 XOR AL,AL 和 CALL DAC_WRITE 将输出置零，MAIN 按所需节拍送后续样点。"},
    {"PLAY_SAW:", "DAC 整轮入口可在 MAIN 手动调用：PLAY_SAW、PLAY_SQUARE、PLAY_TRIANGLE、PLAY_STAIRS。每次默认约 1 秒。"},
    {"SRAM_READ_WORD:", "SRAM 按 MY0 对应的 8000H 段访问。INIT 或 MAIN 写 XOR SI,SI 和 CALL SRAM_READ_WORD，AX 得到首字。"},
    {0, 0}
};

static int teaching_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

static char teaching_upper(char ch)
{
    return ch >= 'a' && ch <= 'z' ? (char)(ch - 'a' + 'A') : ch;
}

static const char *teaching_comment(const char *line, const char *end)
{
    char quote = 0;
    while (line < end) {
        if (quote) {
            if (*line == quote) {
                if (line + 1 < end && line[1] == quote) ++line;
                else quote = 0;
            }
        } else if (*line == '\'' || *line == '"') quote = *line;
        else if (*line == ';') break;
        ++line;
    }
    return line;
}

static const char *teaching_end(const char *line)
{
    return line + strcspn(line, "\r\n");
}

static size_t teaching_newline(const char *end)
{
    if (*end == '\r') return end[1] == '\n' ? 2u : 1u;
    return *end == '\n' ? 1u : 0u;
}

static int teaching_known_note(const char *text, size_t size);

/* MASM COMMENT accepts any delimiter, including semicolon. */
static int teaching_block_line(const char *line, const char *end, char *delimiter)
{
    const char *keyword = "COMMENT";
    if (*delimiter) {
        if (memchr(line, *delimiter, (size_t)(end - line))) *delimiter = 0;
        return 1;
    }
    while (line < end && teaching_space(*line)) ++line;
    while (*keyword && line < end && teaching_upper(*line) == *keyword) {
        ++line;
        ++keyword;
    }
    if (*keyword || line == end || !teaching_space(*line)) return 0;
    while (line < end && teaching_space(*line)) ++line;
    if (line == end) return 1;
    *delimiter = *line++;
    if (memchr(line, *delimiter, (size_t)(end - line))) *delimiter = 0;
    return 1;
}

void asm_remove_teaching_notes(char *source)
{
    const char *line, *end, *comment, *first;
    char *out;
    size_t eol, keep;
    char delimiter = 0;
    if (!source) return;
    out = source;
    for (line = source; *line; line = end + eol) {
        end = teaching_end(line);
        eol = teaching_newline(end);
        comment = teaching_block_line(line, end, &delimiter) ?
            end : teaching_comment(line, end);
        if ((size_t)(end - comment) >= sizeof(teaching_marker) - 1 &&
            !memcmp(comment, teaching_marker, sizeof(teaching_marker) - 1) &&
            teaching_known_note(comment + sizeof(teaching_marker) - 1,
                (size_t)(end - comment) - (sizeof(teaching_marker) - 1))) {
            first = line;
            while (first < comment && teaching_space(*first)) ++first;
            if (first == comment) continue;
            if (comment - first >= 2 && comment[-2] == ' ' && comment[-1] == ' ') {
                keep = (size_t)(comment - line) - 2u;
                memmove(out, line, keep);
                out += keep;
                memmove(out, end, eol);
                out += eol;
                continue;
            }
        }
        keep = (size_t)(end - line) + eol;
        memmove(out, line, keep);
        out += keep;
    }
    *out = 0;
}

static int teaching_key(char *key, size_t capacity, const char *from, const char *end)
{
    size_t length = 0;
    while (from < end) {
        if (!teaching_space(*from)) {
            if (length + 1 >= capacity) return 0;
            key[length++] = teaching_upper(*from);
        }
        ++from;
    }
    key[length] = 0;
    return length != 0u;
}

static const char *teaching_token(const char *from, const char *end,
                                  char *name, size_t capacity)
{
    const char *start = from;
    while (from < end && asm_name_character((unsigned char)*from)) ++from;
    if ((size_t)(from - start) >= capacity || from == start) name[0] = 0;
    else teaching_key(name, capacity, start, from);
    return from;
}

static int teaching_has_text(const char *from, const char *end, const char *text)
{
    size_t length = strlen(text);
    while ((size_t)(end - from) >= length) {
        if (!memcmp(from, text, length)) return 1;
        ++from;
    }
    return 0;
}

static unsigned teaching_lookup(const TeachingNote *notes, const char *context,
                                const char *key, int inline_note,
                                const char **matches, unsigned capacity)
{
    unsigned count = 0;
    while (notes->line && count < capacity) {
        if (notes->inline_note == inline_note && !strcmp(notes->line, key) &&
            !strcmp(notes->context, context)) matches[count++] = notes->text;
        ++notes;
    }
    return count;
}

static const char *teaching_generated(const char *name)
{
    const TeachingSymbol *entry;
    for (entry = teaching_generated_symbols; entry->name; ++entry)
        if (!strcmp(name, entry->name)) return entry->text;
    for (entry = teaching_generated_prefixes; entry->name; ++entry)
        if (!strncmp(name, entry->name, strlen(entry->name))) return entry->text;
    return NULL;
}

static const TeachingNote teaching_common_notes[] = {
    {"", ".8086", "读代码时先核对板卡端口，再沿 START、MAIN 与各过程的入口阅读。", 0},
    {"", "DW128DUP(?)", "预留 128 个字，供 CALL、PUSH 和中断临时保存现场使用。", 1},
    {"", "STACK_TOPLABELWORD", "栈顶初始位置，入栈时 SP 向低地址移动。", 1},
    {"", "START:", "依次准备栈、数据段和所选部件，再进入主循环。", 0},
    {"", "MOVSP,OFFSETSTACK_TOP", "将 SP 指向预留空间末尾，第一次入栈从栈顶往下写。", 1},
    {"", "MOVDS,AX", "DS 指向 DATA，后面的变量和表通过这个段访问。", 1},
    {"", "MAIN:", "每轮从这里开始，按下方顺序执行各项处理。", 0},
    {"SEG_SHOW_MMSS", "CMPAX,5999", "AX 是总秒数。显示上限为 99 分 59 秒，即 5999 秒。", 1},
    {"SEG_TIME_IN_RANGE", "XORDX,DX", "字除法使用 DX:AX，清高字后被除数就是 AX 中的总秒数。", 1},
    {"SEG_TIME_IN_RANGE", "PUSHDX", "暂存除以 60 得到的秒数，给分钟拆位的过程会用到 DL。", 1},
    {"SEG_TIME_IN_RANGE", "MOVWORDPTRDIGITS,AX", "AL 是分钟十位段码，AH 是个位段码，分别写入左边两位。", 1},
    {"SEG_TIME_IN_RANGE", "POPAX", "把刚才保存的剩余秒数取到 AX，再调用一次拆位。", 1},
    {"SEG_TIME_IN_RANGE", "MOVWORDPTRDIGITS+2,AX", "把秒的两位段码放进中间两格。", 1},
    {0, 0, 0, 0}
};

/* LAB05_2 has both the original per-point mode and the new full-cycle calls. */
static const TeachingNote teaching_lab05_cycle_notes[] = {
    {"LAB05_2", ".8086", "看锯齿波时只拨高 K0，再按接线单指定的 KK。DAC 从 00H 逐点升到 FFH，默认约一秒后回到 00H。", 0},
    {"LAB05_2", "PART_DAC_ONCE_RELOADSDW72,9216,36,3072",
        "四项是各波形的单点初值。修改第一项即可改变锯齿波的周期。", 1},
    {"LAB05_2", "PART_DAC_ONCE_COUNTSDW256,2,512,DAC_STAIR_LEVELS",
        "样点数按锯齿、方波、三角、阶梯排列。方波两点各保持一半周期。", 1},
    {"LAB05_2", "PART_DAC_WAVE_CALLSDWOFFSETPLAY_SAW,OFFSETPLAY_SQUARE,OFFSETPLAY_TRIANGLE,OFFSETPLAY_STAIRS",
        "存放四个整轮入口在 CODE 段内的偏移。KK 请求用这张表选择 PLAY 过程。", 0},
    {"LAB05_2", "PART_DAC_POINT_CALLSDWOFFSETDAC_SAW_STEP,OFFSETDAC_SQUARE_STEP,OFFSETPLAY_TRIANGLE_POINT,OFFSETDAC_STAIR_STEP",
        "这里存放每次只输出一个样点的入口。两张地址表都按同一波形编号排列。", 0},
    {"LAB05_2|START", "MOVDX,PIT_CTRL",
        "先让计数器 0 进入方式 0 并拉低 OUT0。每个样点写入 DAC 后，再装入这次停留的初值。", 0},
    {"LAB05_2|MAIN", "MAIN:",
        "可从已开中断的 MAIN 直接 CALL PLAY_SAW 等入口。播完一轮才执行后续指令。只播一次时，可在 CALL 后用 STOP: JMP STOP 停在原处。", 0},
    {"LAB05_2|MAIN", "CALLPART_DAC_ONCE_PUMP",
        "没有拨码播放请求时立即返回。有请求时调用对应的 PLAY 过程，整轮结束后返回。", 0},
    {"LAB05_2|PPI_WRITE_PA", "MOVDX,PPI_PA",
        "PA 设为输出时可用这个通用入口写位选。本题 PA 设为输入，用来读拨码。", 0},
    {"LAB05_2|PIC_IRQ6", "CALLPART_DAC_ONCE_IRQ",
        "这一路接 KK 时，调用选波过程读取 PA 低四位并保存播放请求。", 1},
    {"LAB05_2|PIC_IRQ7", "CALLPART_DAC_ONCE_IRQ",
        "这一路接 KK 时，调用选波过程读取 PA 低四位并保存播放请求。", 1},
    {"LAB05_2|PART_DAC_ONCE_IRQ", "PART_DAC_ONCE_IRQ:",
        "中断接收的一刻读取拨码。后续播放使用已存下的编号，因此中途拨动开关只影响下一次触发。", 0},
    {"LAB05_2|PART_DAC_ONCE_IRQ", "CMPPART_DAC_ONCE_BUSY,0",
        "状态 0 才允许接收。状态 1 已有请求，状态 2 已经开始播放。", 1},
    {"LAB05_2|PART_DAC_ONCE_IRQ", "ANDAL,0FH",
        "屏蔽 PA7～PA4。01H、02H、04H、08H 分别代表只拨高 K0、K1、K2、K3。", 1},
    {"LAB05_2|PART_DAC_ONCE_LATCH", "MOVPART_DAC_KIND,AL",
        "AL 已从拨码位图转换为波形编号 0～3，先存编号，再把状态置为待播。", 1},
    {"LAB05_2|PART_DAC_ONCE_PUMP", "SHLBX,1",
        "把编号乘 2 得到 DW 表的字节偏移。例如编号 2 对应偏移 4。", 1},
    {"LAB05_2|PART_DAC_ONCE_PUMP", "CALLWORDPTRPART_DAC_WAVE_CALLS[BX]",
        "从表项读到一个 16 位过程偏移，再调用对应的整轮入口。", 1},
    {"LAB05_2|DAC_SAW_STEP", "INCDAC_SAW_VALUE",
        "只更新内存里下次要写的值。DAC 继续输出这次已写入的电平。", 0},
    {"LAB05_2|PLAY_SAW", "PLAY_SAW:",
        "可直接从已开中断的 MAIN 调用。四个入口只传不同的 AL 编号，后面共用同一套播放过程。", 0},
    {"LAB05_2|PLAY_WAVE", "PLAY_WAVE:",
        "PLAY 入口已经保存原 AX。共用过程结束时恢复它，并用 RET 回到最初的 CALL。", 0},
    {"LAB05_2|PLAY_WAVE", "MOVBX,PART_DAC_ONCE_RELOADS[DI]",
        "BX 是单点计数初值，CX 是剩余样点数，SI 是当前点号，DI 保留该波形的字节偏移。", 0},
    {"LAB05_2|PLAY_WAVE", "MOVDAC_SAW_VALUE,0",
        "每次调用重置波形起点。方波从 FFH 开始，三角波从 00H 向上，阶梯索引从 0 开始。", 0},
    {"LAB05_2|PLAY_POINT", "CALLWORDPTRPART_DAC_POINT_CALLS[DI]",
        "先向 DAC 写当前点。DAC 会保持这个数字码的输出，直到下一次写入。", 1},
    {"LAB05_2|PLAY_POINT", "LOOPPLAY_POINT",
        "CX 减一后若仍非零，返回输出下一点。末点也完整执行过一次 WAIT_SAMPLE。", 1},
    {"LAB05_2|PLAY_POINT", "MOVPART_DAC_ONCE_BUSY,0",
        "先写 00H 回到基线，再开放下一次 KK 触发。", 1},
    {"LAB05_2|PLAY_TRIANGLE_POINT", "CMPSI,256",
        "点号 256 补一个 FFH，点号 511 补一个 00H，每个端点多保持一个样点时长。", 1},
    {"LAB05_2|WAIT_SAMPLE", "CALLPIC_TAKE6",
        "先取走上次残留的 IR6 事件，再装本点初值。", 1},
    {"LAB05_2|WAIT_SAMPLE", "CALLPIC_TAKE7",
        "先取走上次残留的 IR7 事件，再装本点初值。", 1},
    {"LAB05_2|WAIT_SAMPLE", "MOVAX,BX",
        "PIT_MODE0 用 AX 接收初值。装数后 OUT0 为低，计满才出现下一次上升沿。", 1},
    {"LAB05_2|WAIT_TIMER", "ORAL,AL",
        "AL 里是刚取走的定时事件数。OR 用它更新零标志，AL 为 0 时继续等待。", 1},
    {"LAB05_2|WAIT_TIMER", "TESTAL,80H",
        "读回确认 OUT0 已为高。若是旧中断且本次仍在计数，就继续等。", 1},
    {0, 0, 0, 0}
};

static int teaching_text_equals(const char *text, size_t size, const char *candidate)
{
    return strlen(candidate) == size && !memcmp(text, candidate, size);
}

static int teaching_known_note(const char *text, size_t size)
{
    const TeachingNote *sets[] = {
        teaching_common_notes, teaching_module_notes, teaching_example_notes,
        teaching_lab05_cycle_notes
    };
    const TeachingSymbol *symbols[] = {
        teaching_generated_symbols, teaching_generated_prefixes, teaching_module_usage
    };
    const TeachingNote *note;
    const TeachingSymbol *entry;
    size_t i;
    if (teaching_text_equals(text, size, teaching_choose_mode)) return 1;
    for (i = 0; i < sizeof(sets) / sizeof(sets[0]); ++i)
        for (note = sets[i]; note->line; ++note)
            if (teaching_text_equals(text, size, note->text)) return 1;
    for (i = 0; i < sizeof(symbols) / sizeof(symbols[0]); ++i)
        for (entry = symbols[i]; entry->name; ++entry)
            if (teaching_text_equals(text, size, entry->text)) return 1;
    return 0;
}

static unsigned teaching_usage_modules(const char *line)
{
    const char *end, *comment;
    char key[128], delimiter = 0;
    unsigned found = 0, i;
    int continued = 0, continues;
    for (; *line; line = end + teaching_newline(end)) {
        end = teaching_end(line);
        if (teaching_block_line(line, end, &delimiter)) continue;
        comment = teaching_comment(line, end);
        while (comment > line && teaching_space(comment[-1])) --comment;
        continues = comment > line && comment[-1] == '\\';
        if (!continued && !continues && teaching_key(key, sizeof(key), line, comment)) {
            if (!strcmp(key, "CODEENDS")) break;
            for (i = 0; teaching_module_usage[i].name; ++i) {
                if (!strcmp(key, teaching_module_usage[i].name)) found |= 1u << i;
            }
        }
        continued = continues;
    }
    return found;
}

static void teaching_emit(AsmWriter *writer, size_t *left, const char *text,
                           const char *line, size_t indent, const char *eol,
                           size_t eol_length, int inline_note)
{
    size_t length;
    if (!text) return;
    length = strlen(text) + sizeof(teaching_marker) - 1 +
        (inline_note ? 2u : indent + eol_length);
    if (length > *left) return;
    *left -= length;
    if (inline_note) asm_append_n(writer, "  ", 2);
    else asm_append_n(writer, line, indent);
    asm_append_n(writer, teaching_marker, sizeof(teaching_marker) - 1);
    asm_append(writer, text);
    if (!inline_note) asm_append_n(writer, eol, eol_length);
}

void asm_annotate(char *source, size_t capacity)
{
    AsmWriter writer;
    size_t length, extra, eol_length, indent;
    char *result, key[256], name[128], label[128] = "", preset[64] = "";
    char context[sizeof(preset) + sizeof(label)];
    const char *line, *end, *comment, *first, *token_end, *op, *notes_start, *last;
    const char *matches[4], *inline_note, *eol;
    unsigned i, count, j;
    int declaration, is_label, continued = 0, continues, in_code = 0, lab05_cycle;
    char delimiter = 0;
    if (!source || strncmp(source, teaching_header, sizeof(teaching_header) - 1)) return;
    length = strlen(source);
    if (length >= capacity) return;
    extra = capacity - length - 1;
    if (extra > ASM_TEACHING_ALLOWANCE) extra = ASM_TEACHING_ALLOWANCE;
    if (!extra) return;
    result = (char *)malloc(length + extra + 1);
    if (!result) return;
    writer.out = result;
    writer.capacity = length + extra + 1;
    writer.used = 0;
    writer.first = 1;
    writer.failed = 0;
    result[0] = 0;
    first = source + sizeof(teaching_header) - 1;
    teaching_token(first, teaching_end(first), preset, sizeof(preset));
    lab05_cycle = !strcmp(preset, "LAB05_2") && strstr(source, "\nPLAY_WAVE:") &&
                  strstr(source, "\nPART_DAC_ONCE_PUMP:");
    notes_start = source;
    for (line = source; *line; line = end + eol_length) {
        end = teaching_end(line);
        eol_length = teaching_newline(end);
        if (teaching_block_line(line, end, &delimiter)) {
            asm_append_n(&writer, line, (size_t)(end - line) + eol_length);
            notes_start = end + eol_length;
            continue;
        }
        comment = teaching_comment(line, end);
        last = comment;
        while (last > line && teaching_space(last[-1])) --last;
        continues = last > line && last[-1] == '\\';
        if (continued || continues) {
            asm_append_n(&writer, line, (size_t)(end - line) + eol_length);
            notes_start = end + eol_length;
            continued = continues;
            continue;
        }
        first = line;
        while (first < comment && teaching_space(*first)) ++first;
        if (!teaching_key(key, sizeof(key), first, comment)) {
            if (!strcmp(label, "MAIN") && teaching_text_equals(comment,
                    (size_t)(end - comment), teaching_empty_main)) {
                unsigned modules = teaching_usage_modules(end + eol_length);
                indent = (size_t)(first - line);
                eol = eol_length ? end : "\n";
                if (modules && !teaching_has_text(notes_start, end, teaching_choose_mode))
                    teaching_emit(&writer, &extra, teaching_choose_mode, line, indent,
                                  eol, eol_length ? eol_length : 1u, 0);
                for (i = 0; teaching_module_usage[i].name; ++i) {
                    const char *note = teaching_module_usage[i].text;
                    if ((modules & (1u << i)) && !teaching_has_text(notes_start, end, note))
                        teaching_emit(&writer, &extra, note, line, indent,
                                      eol, eol_length ? eol_length : 1u, 0);
                }
            }
            asm_append_n(&writer, line, (size_t)(end - line) + eol_length);
            continue;
        }
        indent = (size_t)(first - line);
        token_end = teaching_token(first, comment, name, sizeof(name));
        op = token_end;
        while (op < comment && teaching_space(*op)) ++op;
        is_label = op < comment && *op == ':' && name[0];
        if (is_label) strcpy(label, name);
        if (!strcmp(key, "CODESEGMENT")) in_code = 1;
        if (!strcmp(key, "DATASEGMENT") || !strcmp(key, "CODESEGMENT") ||
            !strcmp(key, "DATAENDS") || !strcmp(key, "SSTACKENDS")) label[0] = 0;
        declaration = comment - op >= 3 && teaching_space(op[2]) &&
            teaching_upper(op[0]) == 'D' &&
            (teaching_upper(op[1]) == 'B' || teaching_upper(op[1]) == 'W');
        if (label[0]) sprintf(context, "%s|%s", preset, label);
        else strcpy(context, preset);
        inline_note = NULL;
        eol = eol_length ? end : "\n";
        for (i = 0; i < 2; ++i) {
            unsigned limit = i ? 1u : sizeof(matches) / sizeof(matches[0]);
            count = lab05_cycle ?
                teaching_lookup(teaching_lab05_cycle_notes, context, key, i, matches, limit) : 0;
            if (!count)
                count = teaching_lookup(teaching_module_notes, label, key, i, matches, limit);
            if (!count && label[0] && (!in_code || !strcmp(label, "START")))
                count = teaching_lookup(teaching_module_notes, "", key, i, matches, limit);
            if (!count && preset[0])
                count = teaching_lookup(teaching_example_notes, context, key, i, matches, limit);
            if (!count)
                count = teaching_lookup(teaching_common_notes, label, key, i, matches, limit);
            if (!count && (!strcmp(label, "START") || !strcmp(label, "MAIN")))
                count = teaching_lookup(teaching_common_notes, "", key, i, matches, limit);
            if (!count && name[0] && i == (unsigned)declaration && (declaration || is_label)) {
                matches[0] = teaching_generated(name);
                if (matches[0]) count = 1;
            }
            for (j = 0; j < count; ++j) {
                const char *note = matches[j];
                if (teaching_has_text(notes_start, end, note)) continue;
                if (i && comment == end && !is_label) inline_note = note;
                else teaching_emit(&writer, &extra, note, line, indent, eol,
                                   eol_length ? eol_length : 1u, 0);
            }
        }
        asm_append_n(&writer, line, (size_t)(end - line));
        teaching_emit(&writer, &extra, inline_note, line, 0, NULL, 0, 1);
        asm_append_n(&writer, end, eol_length);
        notes_start = end + eol_length;
    }
    if (!writer.failed) memcpy(source, result, writer.used + 1);
    free(result);
}
