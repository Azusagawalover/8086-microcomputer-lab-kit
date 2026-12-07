#include "legacy.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINES 32768u
#define NO_LINE UINT_MAX

enum LineKind {
    EMPTY, STATEMENT, EQUATE, DECLARATION, SEGMENT_OPEN, SEGMENT_CLOSE,
    DATA_DIRECTIVE, CODE_DIRECTIVE, STACK_DIRECTIVE, PROCEDURE, PROC_END,
    ENTRY_DIRECTIVE, PROGRAM_END
};

enum Area { OTHER_AREA, DATA_AREA, CODE_AREA, STACK_AREA };

typedef struct {
    const char *start;
    size_t length;
} Word;

typedef struct {
    const char *start, *next, *end, *args, *after_label;
    Word label, opcode;
    enum LineKind kind;
    enum Area area;
    int root, irq;
} Line;

typedef struct {
    Word name;
    unsigned definition;
    unsigned long value;
    int resolved, port_operand;
} Symbol;

typedef struct {
    const char *text;
    Line *lines;
    Symbol *symbols;
    unsigned count, table_size;
    LegacyScan *output;
} Scan;

static int horizontal(char ch)
{
    return ch == ' ' || ch == '\t';
}

static char upper(char ch)
{
    return ch >= 'a' && ch <= 'z' ? (char)(ch - 'a' + 'A') : ch;
}

static int name_character(char ch)
{
    ch = upper(ch);
    return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '_' || ch == '$' || ch == '@' || ch == '?' || ch == '.';
}

static const char *skip_space(const char *p, const char *end)
{
    while (p < end && horizontal(*p)) ++p;
    return p;
}

static Word read_word(const char **cursor, const char *end)
{
    Word word;
    const char *p = skip_space(*cursor, end);
    word.start = p;
    while (p < end && name_character(*p)) ++p;
    word.length = (size_t)(p - word.start);
    *cursor = p;
    return word;
}

static int same_word(Word a, Word b)
{
    size_t i;
    if (a.length != b.length) return 0;
    for (i = 0; i < a.length; ++i)
        if (upper(a.start[i]) != upper(b.start[i])) return 0;
    return 1;
}

static int is_word(Word word, const char *name)
{
    Word expected;
    expected.start = name;
    expected.length = strlen(name);
    return same_word(word, expected);
}

static int starts_word(Word word, const char *prefix)
{
    size_t length = strlen(prefix);
    if (word.length < length) return 0;
    word.length = length;
    return is_word(word, prefix);
}

static int contains_word(Word word, const char *needle)
{
    size_t length = strlen(needle);
    Word slice;
    for (slice.start = word.start, slice.length = length;
         length <= word.length && slice.start <= word.start + word.length - length;
         ++slice.start) {
        if (is_word(slice, needle)) return 1;
    }
    return 0;
}

static int word_length(Word word)
{
    return (int)(word.length > 48 ? 48 : word.length);
}

static int data_op(Word op)
{
    return is_word(op, "DB") || is_word(op, "DW") || is_word(op, "DD") ||
           is_word(op, "DF") || is_word(op, "DQ") || is_word(op, "DT") ||
           is_word(op, "BYTE") || is_word(op, "WORD") || is_word(op, "DWORD") ||
           is_word(op, "QWORD") || is_word(op, "TBYTE") || is_word(op, "LABEL");
}

static enum LineKind line_kind(Word op)
{
    if (data_op(op)) return DECLARATION;
    if (is_word(op, "EQU")) return EQUATE;
    if (is_word(op, "PROC")) return PROCEDURE;
    if (is_word(op, "ENDP")) return PROC_END;
    if (is_word(op, "SEGMENT")) return SEGMENT_OPEN;
    if (is_word(op, "ENDS")) return SEGMENT_CLOSE;
    if (is_word(op, ".DATA") || is_word(op, ".DATA?") || is_word(op, ".CONST") ||
        starts_word(op, ".FARDATA")) return DATA_DIRECTIVE;
    if (is_word(op, ".CODE")) return CODE_DIRECTIVE;
    if (is_word(op, ".STACK")) return STACK_DIRECTIVE;
    if (is_word(op, ".STARTUP")) return ENTRY_DIRECTIVE;
    if (is_word(op, "END")) return PROGRAM_END;
    return STATEMENT;
}

/* A semicolon inside a quoted string can be data rather than a comment. */
static const char *comment_start(const char *start, const char *end)
{
    char quote = '\0';
    const char *p = start;
    while (p < end) {
        if (quote != '\0') {
            if (*p == quote) {
                if (p + 1 < end && p[1] == quote) ++p;
                else quote = '\0';
            }
        } else {
            if (*p == ';') return p;
            if (*p == '\'' || *p == '"') quote = *p;
        }
        ++p;
    }
    return end;
}

static void parse_line(Line *line, const char *start, const char *end, char *block_comment)
{
    const char *p, *q, *r;
    Word first, second;
    enum LineKind kind;
    line->start = start;
    line->next = end;
    if (*line->next == '\r') ++line->next;
    if (*line->next == '\n') ++line->next;
    line->after_label = line->next;
    if (*block_comment) {
        if (memchr(start, *block_comment, (size_t)(end - start)))
            *block_comment = '\0';
        /* MASM also discards the remainder of the closing COMMENT line. */
        return;
    }
    p = start;
    if (end - start >= 3 && (unsigned char)start[0] == 0xefu &&
        (unsigned char)start[1] == 0xbbu && (unsigned char)start[2] == 0xbfu)
        p += 3;
    first = read_word(&p, end);
    if (is_word(first, "COMMENT")) {
        p = skip_space(p, end);
        if (p < end && !memchr(p + 1, *p, (size_t)(end - p - 1)))
            *block_comment = *p;
        return;
    }
    line->end = comment_start(start, end);
    if (!first.length || first.start >= line->end) return;
    p = skip_space(p, line->end);
    if (p < line->end && *p == ':') {
        line->label = first;
        ++p;
        if (p < line->end && *p == ':') ++p;
        line->after_label = skip_space(p, line->end);
        if (line->after_label == line->end) line->after_label = line->next;
        line->opcode = read_word(&p, line->end);
        line->kind = line_kind(line->opcode);
        line->args = p;
        return;
    }
    if (p < line->end && *p == '=') {
        line->label = first;
        line->kind = EQUATE;
        line->args = p + 1;
        return;
    }
    q = p;
    second = read_word(&q, line->end);
    kind = line_kind(second);
    r = q;
    if (kind == DECLARATION && is_word(read_word(&r, line->end), "PTR")) kind = STATEMENT;
    if (kind == EQUATE || kind == PROCEDURE || kind == PROC_END ||
        kind == SEGMENT_OPEN || kind == SEGMENT_CLOSE || kind == DECLARATION) {
        line->label = first;
        line->opcode = second;
        line->kind = kind;
        line->args = q;
    } else {
        line->opcode = first;
        line->kind = line_kind(first);
        line->args = p;
    }
}

static enum Area area_for_segment(const Line *line)
{
    const char *p = line->args;
    Word attribute;
    int stack = 0, data = 0;
    while (p < line->end) {
        attribute = read_word(&p, line->end);
        if (!attribute.length) {
            if (p < line->end) ++p;
            continue;
        }
        if (is_word(attribute, "STACK")) stack = 1;
        if (is_word(attribute, "DATA") || is_word(attribute, "BSS") ||
            is_word(attribute, "CONST")) data = 1;
    }
    if (stack || starts_word(line->label, "STACK") ||
        is_word(line->label, "SSTACK") || is_word(line->label, "SSEG"))
        return STACK_AREA;
    if (data || starts_word(line->label, "DATA") || is_word(line->label, "DSEG") ||
        is_word(line->label, "DSEGMENT") || is_word(line->label, "CONST") ||
        is_word(line->label, "_DATA") || is_word(line->label, "BSS"))
        return DATA_AREA;
    return CODE_AREA;
}

static unsigned source_line_count(const char *text)
{
    const char *p;
    unsigned count = 0;
    for (p = text; *p; ++p) {
        if (*p == '\r' || *p == '\n') {
            ++count;
            if (*p == '\r' && p[1] == '\n') ++p;
        }
    }
    if (p != text && p[-1] != '\r' && p[-1] != '\n') ++count;
    return count;
}

static void collect_lines(Scan *scan)
{
    const char *p = scan->text;
    const char *end;
    unsigned i;
    Line *line;
    char comment = '\0';
    enum Area area = OTHER_AREA;
    for (i = 0; i < scan->count; ++i) {
        end = p;
        while (*end && *end != '\n' && *end != '\r') ++end;
        line = &scan->lines[i];
        parse_line(line, p, end, &comment);
        if (line->kind == SEGMENT_OPEN) area = area_for_segment(line);
        else if (line->kind == DATA_DIRECTIVE) area = DATA_AREA;
        else if (line->kind == CODE_DIRECTIVE) area = CODE_AREA;
        else if (line->kind == STACK_DIRECTIVE) area = STACK_AREA;
        line->area = area;
        if (line->kind == SEGMENT_CLOSE || line->kind == PROGRAM_END) area = OTHER_AREA;
        p = line->next;
    }
    scan->lines[scan->count].start = p;
}

static Symbol *find_symbol(Scan *scan, Word word)
{
    size_t i;
    unsigned hash = 2166136261u;
    unsigned index, step;
    Symbol *slot;
    if (!word.length) return NULL;
    for (i = 0; i < word.length; ++i)
        hash = (hash ^ (unsigned char)upper(word.start[i])) * 16777619u;
    index = hash & (scan->table_size - 1u);
    for (step = 0; step < scan->table_size; ++step) {
        slot = &scan->symbols[index];
        if (!slot->name.length || same_word(slot->name, word)) return slot;
        index = (index + 1u) & (scan->table_size - 1u);
    }
    return NULL;
}

static void collect_symbols(Scan *scan)
{
    unsigned i;
    Symbol *symbol;
    Line *line;
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (line->kind == PROC_END || line->kind == SEGMENT_CLOSE) continue;
        symbol = find_symbol(scan, line->label);
        if (symbol != NULL && !symbol->name.length) {
            symbol->name = line->label;
            symbol->definition = i;
        }
    }
}

static int literal_value(Word word, unsigned long *value)
{
    unsigned radix = 10;
    unsigned digit;
    char suffix, ch;
    size_t i = 0;
    unsigned long result = 0;
    if (!word.length || word.start[0] < '0' || word.start[0] > '9') return 0;
    suffix = upper(word.start[word.length - 1]);
    if (word.length > 2 && word.start[0] == '0' && upper(word.start[1]) == 'X') {
        radix = 16;
        i = 2;
    } else {
        if (suffix == 'H') radix = 16;
        else if (suffix == 'B') radix = 2;
        else if (suffix == 'O' || suffix == 'Q') radix = 8;
        if (radix != 10 || suffix == 'D') --word.length;
    }
    if (i == word.length) return 0;
    for (; i < word.length; ++i) {
        ch = upper(word.start[i]);
        if (ch >= '0' && ch <= '9') digit = (unsigned)(ch - '0');
        else if (ch >= 'A' && ch <= 'F') digit = (unsigned)(ch - 'A') + 10u;
        else return 0;
        if (digit >= radix || result > (ULONG_MAX - digit) / radix) return 0;
        result = result * radix + digit;
    }
    *value = result;
    return 1;
}

static int atom_value(Scan *scan, Word word, unsigned long *value)
{
    Symbol *symbol;
    if (literal_value(word, value)) return 1;
    symbol = find_symbol(scan, word);
    if (symbol == NULL || !symbol->resolved) return 0;
    *value = symbol->value;
    return 1;
}

static int equ_value(Scan *scan, const Line *line, unsigned long *value)
{
    const char *p = line->args;
    unsigned long lhs, rhs;
    char op;
    Word word = read_word(&p, line->end);
    if (!atom_value(scan, word, &lhs)) return 0;
    p = skip_space(p, line->end);
    while (p < line->end) {
        op = *p++;
        if (op != '+' && op != '-') return 0;
        word = read_word(&p, line->end);
        if (!atom_value(scan, word, &rhs)) return 0;
        if (op == '+') {
            if (ULONG_MAX - lhs < rhs) return 0;
            lhs += rhs;
        } else {
            if (lhs < rhs) return 0;
            lhs -= rhs;
        }
        p = skip_space(p, line->end);
    }
    *value = lhs;
    return 1;
}

static int code_line(const Line *line)
{
    return line->area == CODE_AREA || line->area == OTHER_AREA;
}

static int code_label(const Line *line)
{
    return code_line(line) && line->label.length &&
           (line->kind == STATEMENT || line->kind == PROCEDURE);
}

static unsigned named_label(Scan *scan, Word word)
{
    Symbol *symbol = find_symbol(scan, word);
    if (symbol == NULL || !symbol->name.length ||
        !code_label(&scan->lines[symbol->definition])) return NO_LINE;
    return symbol->definition;
}

static int startup_name(Word word)
{
    return is_word(word, "START") || is_word(word, "_START") ||
           is_word(word, "INIT") || is_word(word, "BEGIN") || is_word(word, "ENTRY");
}

static int main_name(Word word)
{
    return is_word(word, "MAIN") || is_word(word, "MAIN_LOOP") ||
           is_word(word, "MAINLOOP") || is_word(word, "_MAIN");
}

static unsigned find_entry(Scan *scan)
{
    unsigned i, found = NO_LINE, last_end = NO_LINE;
    const char *p;
    Word target;
    Line *line;
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (line->kind == PROGRAM_END) last_end = i;
        if (found == NO_LINE && (line->kind == ENTRY_DIRECTIVE ||
                                  (code_label(line) && startup_name(line->label))))
            found = i;
    }
    if (last_end != NO_LINE) {
        line = &scan->lines[last_end];
        p = line->args;
        target = read_word(&p, line->end);
        i = named_label(scan, target);
        if (i != NO_LINE) found = i;
    }
    return found;
}

static unsigned branch_label(Scan *scan, const Line *line)
{
    const char *p = line->args;
    Word target = read_word(&p, line->end);
    while (is_word(target, "NEAR") || is_word(target, "FAR") ||
           is_word(target, "SHORT") || is_word(target, "PTR"))
        target = read_word(&p, line->end);
    if (skip_space(p, line->end) != line->end) return NO_LINE;
    return named_label(scan, target);
}

static int interrupt_name(Word word)
{
    const char *p;
    Word suffix;
    size_t prefix_length;
    if (is_word(word, "ISR") || is_word(word, "INT_HANDLER")) return 1;
    prefix_length = starts_word(word, "MIR") || starts_word(word, "IRQ") ||
                    starts_word(word, "ISR") ? 3 : starts_word(word, "IR") ? 2 : 0;
    if (prefix_length == 0 ||
        (word.length > prefix_length && word.start[prefix_length] == '_')) {
        suffix = word;
        if (word.length > 8) {
            suffix.start = word.start + word.length - 8;
            suffix.length = 8;
            if (is_word(suffix, "_HANDLER")) return 1;
        }
        if (word.length <= 4) return 0;
        suffix.start = word.start + word.length - 4;
        suffix.length = 4;
        return is_word(suffix, "_ISR");
    }
    p = word.start + prefix_length;
    if (p == word.start + word.length || *p < '0' || *p > '9') return 0;
    while (p < word.start + word.length && *p >= '0' && *p <= '9') ++p;
    suffix.start = p;
    suffix.length = (size_t)(word.start + word.length - p);
    return !suffix.length || is_word(suffix, "H") ||
           is_word(suffix, "_ISR") || is_word(suffix, "_HANDLER");
}

static void identify_roots(Scan *scan)
{
    unsigned i, target;
    Line *line;
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (!code_line(line)) continue;
        if (line->kind == PROCEDURE) line->root = 1;
        if (code_label(line) && interrupt_name(line->label)) line->root = line->irq = 1;
        if (is_word(line->opcode, "CALL")) {
            target = branch_label(scan, line);
            if (target != NO_LINE) scan->lines[target].root = 1;
        }
    }
}

static void identify_port_operands(Scan *scan)
{
    unsigned i;
    const Line *line;
    const char *p;
    Word operand;
    Symbol *symbol;
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (!code_line(line) || !line->opcode.length) continue;
        p = line->args;
        operand = read_word(&p, line->end);
        if (is_word(line->opcode, "IN") ||
            (is_word(line->opcode, "MOV") && is_word(operand, "DX"))) {
            p = skip_space(p, line->end);
            if (p == line->end || *p++ != ',') continue;
            operand = read_word(&p, line->end);
        } else if (!is_word(line->opcode, "OUT")) continue;
        symbol = find_symbol(scan, operand);
        if (symbol != NULL && symbol->name.length) symbol->port_operand = 1;
    }
}

static int section_boundary(const Line *line)
{
    return line->kind == PROGRAM_END || line->kind == SEGMENT_OPEN ||
           line->kind == SEGMENT_CLOSE || line->kind == CODE_DIRECTIVE ||
           line->kind == DATA_DIRECTIVE || line->kind == STACK_DIRECTIVE;
}

static unsigned find_main(Scan *scan, unsigned entry)
{
    unsigned i, start = entry == NO_LINE ? 0u : entry, candidate_span = start;
    unsigned fallback = NO_LINE, target;
    Line *line;
    for (i = start; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (code_label(line) && main_name(line->label)) return i;
        if (entry != NO_LINE && i > entry && section_boundary(line)) break;
    }
    for (i = start; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (i > start && (section_boundary(line) || line->root)) {
            if (entry != NO_LINE || fallback != NO_LINE) break;
            candidate_span = i;
            continue;
        }
        if (!code_line(line) || !is_word(line->opcode, "JMP")) continue;
        target = branch_label(scan, line);
        if (target != NO_LINE && target >= candidate_span && target <= i &&
            (fallback == NO_LINE || target < fallback)) fallback = target;
    }
    return fallback;
}

static void identify_iret(Scan *scan, unsigned entry, unsigned main)
{
    unsigned i, root = NO_LINE, label = NO_LINE, handler;
    Line *line;
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (section_boundary(line) || line->kind == PROC_END)
            root = label = NO_LINE;
        if (!code_line(line)) continue;
        if (line->root || i == entry || i == main) root = i;
        if (code_label(line)) label = i;
        if (root != NO_LINE && scan->lines[root].kind != PROCEDURE &&
            !scan->lines[root].irq && (is_word(line->opcode, "RET") ||
            is_word(line->opcode, "RETN") || is_word(line->opcode, "RETF"))) {
            root = label = NO_LINE;
        }
        if (!is_word(line->opcode, "IRET") && !is_word(line->opcode, "IRETD")) continue;
        handler = root != NO_LINE && root != entry && root != main ? root : label;
        if (handler != NO_LINE && handler != entry && handler != main)
            scan->lines[handler].root = scan->lines[handler].irq = 1;
    }
}

static void add_part(Scan *scan, LegacyKind kind, int target, unsigned first,
                     unsigned past_last, const char *from, const char *title)
{
    LegacyPart *part;
    const char *end = scan->lines[past_last].start;
    if (from >= end || first >= past_last) return;
    if (scan->output->count == LEGACY_MAX_PARTS) {
        scan->output->truncated = 1;
        return;
    }
    part = &scan->output->parts[scan->output->count++];
    part->kind = kind;
    part->target = target;
    part->start = (size_t)(from - scan->text);
    part->end = (size_t)(end - scan->text);
    part->first_line = first + 1u;
    part->last_line = past_last;
    strcpy(part->title, title);
}

static void add_body(Scan *scan, LegacyKind kind, int target, unsigned label,
                     unsigned past_last, const char *title)
{
    const Line *line = &scan->lines[label];
    unsigned first = label;
    const char *from = line->after_label;
    if (from == line->next) ++first;
    add_part(scan, kind, target, first, past_last, from, title);
}

static unsigned block_end(Scan *scan, unsigned start, int include_endp)
{
    const Line *first = &scan->lines[start];
    const Line *line;
    unsigned i;
    for (i = start + 1u; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (section_boundary(line)) break;
        if (line->kind == PROC_END && same_word(line->label, first->label))
            return i + (include_endp != 0);
        if (line->root && (first->kind != PROCEDURE || line->kind == PROCEDURE)) break;
    }
    return i;
}

static void report_data_blocks(Scan *scan)
{
    const Line *line;
    unsigned i, end;
    char title[160];
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (line->kind != DATA_DIRECTIVE &&
            (line->kind != SEGMENT_OPEN || line->area != DATA_AREA)) continue;
        for (end = i + 1u; end < scan->count && !section_boundary(&scan->lines[end]); ++end) {
            /* Find the end of the segment body. */
        }
        if (line->label.length)
            sprintf(title, "数据段 %.*s（段内声明）", word_length(line->label), line->label.start);
        else
            sprintf(title, "数据段 %.*s（段内声明）", word_length(line->opcode), line->opcode.start);
        add_part(scan, LEGACY_DATA, 1, i + 1u, end, line->next, title);
    }
}

static void report_core(Scan *scan, unsigned entry, unsigned main)
{
    unsigned end;
    const Line *line;
    char title[160];
    if (entry != NO_LINE && entry != main) {
        end = block_end(scan, entry, 0);
        if (main != NO_LINE && main > entry && main < end) end = main;
        add_body(scan, LEGACY_INIT, 2, entry, end, "初始化候选（入口到循环前）");
    }
    if (main == NO_LINE) return;
    line = &scan->lines[main];
    end = block_end(scan, main, 0);
    sprintf(title, "主循环候选 %.*s", word_length(line->label), line->label.start);
    if (is_word(line->label, "MAIN") || line->kind == PROCEDURE)
        add_body(scan, LEGACY_MAIN, 0, main, end, title);
    else
        add_part(scan, LEGACY_MAIN, 0, main, end, line->start, title);
}

static void report_procedures(Scan *scan, unsigned entry, unsigned main)
{
    unsigned i, end;
    const Line *line;
    char title[160];
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (!line->root || i == entry || i == main) continue;
        end = block_end(scan, i, 1);
        if (line->irq)
            sprintf(title, "中断入口 %.*s（手动复用）", word_length(line->label), line->label.start);
        else
            sprintf(title, "子程序 %.*s（手动复用）", word_length(line->label), line->label.start);
        add_part(scan, line->irq ? LEGACY_ISR : LEGACY_PROC, -1, i, end, line->start, title);
    }
}

static int port_name(Word label)
{
    return starts_word(label, "PIT") || starts_word(label, "PPI") ||
           starts_word(label, "PIC") || starts_word(label, "ADC") ||
           starts_word(label, "DAC") || starts_word(label, "IOY") ||
           starts_word(label, "PORT") || starts_word(label, "ICW") ||
           starts_word(label, "OCW") || starts_word(label, "CNT") ||
           contains_word(label, "8254") || contains_word(label, "8255") ||
           contains_word(label, "8259");
}

static void report_equates(Scan *scan)
{
    unsigned i, bank;
    int port;
    unsigned long value;
    const Line *line;
    Symbol *symbol;
    char title[160];
    for (i = 0; i < scan->count; ++i) {
        line = &scan->lines[i];
        if (line->kind != EQUATE || !line->label.length) continue;
        symbol = find_symbol(scan, line->label);
        port = port_name(line->label) || (symbol != NULL && symbol->port_operand);
        if (!equ_value(scan, line, &value)) {
            sprintf(title, "%s %.*s（含表达式）", port ? "端口候选" : "常量",
                    word_length(line->label), line->label.start);
            add_part(scan, port ? LEGACY_PORT : LEGACY_DATA, 1,
                     i, i + 1u, line->start, title);
            continue;
        }
        if (symbol != NULL && symbol->definition == i) {
            symbol->resolved = 1;
            symbol->value = value;
        }
        if (port && value >= 0x600u && value <= 0x6ffu) {
            bank = (unsigned)(value - 0x600u) / 0x40u;
            sprintf(title, "端口 %04lXH · IOY%u · %.*s", value, bank,
                    word_length(line->label), line->label.start);
        } else if (port && (value == 0x20u || value == 0x21u ||
                            value == 0xa0u || value == 0xa1u)) {
            sprintf(title, "8259 端口 %02lXH · %.*s", value,
                    word_length(line->label), line->label.start);
        } else if (value <= 0xffffu && starts_word(line->label, "PORT")) {
            sprintf(title, "端口候选 %04lXH · %.*s", value,
                    word_length(line->label), line->label.start);
        } else {
            sprintf(title, "常量 %.*s", word_length(line->label), line->label.start);
            add_part(scan, LEGACY_DATA, 1, i, i + 1u, line->start, title);
            continue;
        }
        add_part(scan, LEGACY_PORT, 1, i, i + 1u, line->start, title);
    }
}

static int data_anchor(Scan *scan, unsigned i)
{
    const Line *line = &scan->lines[i];
    const Line *following;
    unsigned next;
    if (!line->label.length || line->area == STACK_AREA) return 0;
    if (line->kind == DECLARATION) return 1;
    if (line->kind != STATEMENT || line->opcode.length) return 0;
    for (next = i + 1u; next < scan->count; ++next) {
        following = &scan->lines[next];
        if (following->kind == EMPTY) continue;
        return following->kind == DECLARATION && !following->label.length;
    }
    return 0;
}

static void report_labels(Scan *scan, unsigned entry, unsigned main)
{
    unsigned i, end;
    const Line *line, *following;
    char title[160];
    for (i = 0; i < scan->count; ++i) {
        if (scan->output->truncated) return;
        line = &scan->lines[i];
        if (data_anchor(scan, i)) {
            for (end = i + 1u; end < scan->count; ++end) {
                following = &scan->lines[end];
                if (following->kind != EMPTY &&
                    (following->kind != DECLARATION || following->label.length)) break;
            }
            sprintf(title, "数据声明 %.*s", word_length(line->label), line->label.start);
            add_part(scan, LEGACY_DATA, 1, i, end, line->start, title);
            continue;
        }
        if (!code_label(line) || line->root || i == entry || i == main) continue;
        for (end = i + 1u; end < scan->count; ++end) {
            following = &scan->lines[end];
            if (following->label.length || section_boundary(following)) break;
        }
        sprintf(title, "标签 %.*s（手动复用）", word_length(line->label), line->label.start);
        add_part(scan, LEGACY_LABEL, -1, i, end, line->start, title);
    }
}

const char *legacy_scan(const char *utf8, LegacyScan *out)
{
    Scan scan;
    size_t size = 0;
    unsigned entry, main;
    if (out == NULL) return "缺少旧 ASM 的分析结果缓冲区。";
    out->count = 0;
    out->truncated = 0;
    if (utf8 == NULL || !*utf8) return "旧 ASM 文件为空。";
    while (size <= LEGACY_MAX_BYTES && utf8[size]) ++size;
    if (size > LEGACY_MAX_BYTES) return "旧 ASM 文件解码后超过 512 KB。";
    scan.count = source_line_count(utf8);
    if (scan.count > MAX_LINES) return "旧 ASM 文件超过 32768 行。";
    scan.table_size = 16;
    while (scan.table_size < scan.count * 2u) scan.table_size *= 2u;
    scan.text = utf8;
    scan.output = out;
    scan.lines = (Line *)calloc((size_t)scan.count + 1u, sizeof(*scan.lines));
    scan.symbols = (Symbol *)calloc(scan.table_size, sizeof(*scan.symbols));
    if (scan.lines == NULL || scan.symbols == NULL) {
        free(scan.lines);
        free(scan.symbols);
        return "没有足够内存分析这份旧 ASM。";
    }
    collect_lines(&scan);
    collect_symbols(&scan);
    identify_roots(&scan);
    identify_port_operands(&scan);
    entry = find_entry(&scan);
    main = find_main(&scan, entry);
    identify_iret(&scan, entry, main);
    add_part(&scan, LEGACY_RAW, -1, 0, scan.count, utf8, "完整源码（预览／复制）");
    report_data_blocks(&scan);
    report_core(&scan, entry, main);
    report_procedures(&scan, entry, main);
    report_equates(&scan);
    report_labels(&scan, entry, main);
    free(scan.lines);
    free(scan.symbols);
    return NULL;
}
