#include "benchcheck.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *out;
    size_t cap, len;
    int failed;
    int warnings;
} Report;

static void init_report(Report *r, char *out, size_t cap)
{
    r->out = out;
    r->cap = cap;
    r->len = 0;
    r->failed = out == NULL || cap == 0;
    r->warnings = 0;
    if (!r->failed) out[0] = 0;
}

static void put(Report *r, const char *text)
{
    size_t n;
    if (r->failed) return;
    n = strlen(text);
    if (n >= r->cap - r->len) {
        r->failed = 1;
        return;
    }
    memcpy(r->out + r->len, text, n + 1);
    r->len += n;
}

static void warning(Report *r, const char *area, unsigned long row, const char *message)
{
    char title[64];
    ++r->warnings;
    if (row) sprintf(title, "[%s 第 %lu 行] ", area, row);
    else sprintf(title, "[%s] ", area);
    put(r, title);
    put(r, message);
    put(r, "\n");
}

const char *bench_pit(double clock_hz, double duration_ms, int channel,
                       int mode, int ioy, char *out, size_t cap)
{
    static const char *details[] = {
        "方式0：GATE 为高才计数，到时 OUT 升高并保持。",
        "方式1：用 GATE 上升沿启动单稳脉冲，可再次触发。",
        "方式2：周期输出，低脉冲宽度为一个输入时钟周期。",
        "方式3：方波输出，偶数初值的高、低电平各占半周期。",
        "方式4：装入初值启动，到时输出一个时钟周期的低脉冲。",
        "方式5：用 GATE 上升沿启动，到时输出一个时钟周期的低脉冲。"
    };
    Report report;
    double ideal, actual;
    unsigned long count, encoded;
    unsigned int base, ctrl;
    char line[320];

    init_report(&report, out, cap);
    if (report.failed) return "结果缓冲区不足。";
    if (channel < 0 || channel > 2) return "8254 计数器通道应为 0、1 或 2。";
    if (mode < 0 || mode > 5) return "8254 工作方式应为 0～5。";
    if (ioy < 0 || ioy > 3) return "片选应为 IOY0～IOY3。";
    if (!(clock_hz > 0.0 && clock_hz <= DBL_MAX &&
          duration_ms > 0.0 && duration_ms <= DBL_MAX))
        return "输入时钟频率和时长须为有限正数。";
    ideal = clock_hz * (duration_ms / 1000.0);
    if (!(ideal >= 0.5 && ideal < 65536.5)) {
        if (ideal < 0.5) return "四舍五入后计数值为 0。请延长时长或提高时钟频率。";
        return "四舍五入后计数值超过 65536。请缩短时长或降低时钟频率。";
    }
    count = (unsigned long)(ideal + 0.5);
    if ((mode == 2 || mode == 3) && count < 2)
        return "方式 2、3 的初值至少为 2。请延长时长或提高时钟频率。";
    actual = (double)count / clock_hz * 1000.0;
    if (!(actual > 0.0 && actual <= DBL_MAX)) return "实际时长超出可显示范围。";

    encoded = count & 0xFFFFUL;
    base = 0x600u + (unsigned)ioy * 0x40u;
    ctrl = ((unsigned)channel << 6) | 0x30u | ((unsigned)mode << 1);
    sprintf(line, "; 8254 通道 %d，%s\n", channel, details[mode]);
    put(&report, line);
    sprintf(line, "; 时钟 %.9g Hz，目标 %.9g ms，计算 %.9g 拍，取整 N=%lu。\n",
            clock_hz, duration_ms, ideal, count);
    put(&report, line);
    sprintf(line, "; 实际计数时长 %.9g ms，误差 %+.9g ms。\n", actual, actual - duration_ms);
    put(&report, line);
    if (count == 65536UL) put(&report, "; 二进制初值 65536 写作 0000H。\n");
    sprintf(line, "; IOY%d 接 CS，控制字 %s%02XH，先低字节、后高字节。\n",
            ioy, ctrl >= 0xA0u ? "0" : "", ctrl);
    put(&report, line);
    if (mode == 3 && (count & 1UL) != 0)
        put(&report, "; 方波奇数初值时，高电平比低电平多一个输入时钟周期。\n");
    sprintf(line, "    MOV DX,0%03XH\n    MOV AL,%s%02XH\n    OUT DX,AL\n"
                  "    MOV DX,0%03XH\n    MOV AL,%s%02XH\n    OUT DX,AL\n"
                  "    MOV AL,%s%02XH\n    OUT DX,AL\n",
            base + 6u, ctrl >= 0xA0u ? "0" : "", ctrl,
            base + (unsigned)channel * 2u, (encoded & 0xFFUL) >= 0xA0UL ? "0" : "",
            (unsigned)(encoded & 0xFFUL), (encoded >> 8) >= 0xA0UL ? "0" : "",
            (unsigned)(encoded >> 8));
    put(&report, line);
    if (!report.failed) return NULL;
    report.out[0] = 0;
    return "结果缓冲区不足。";
}

#define MAX_LINES 4096
#define ISR_ENTRY 1u
#define BAD_RETURN 2u
#define BAD_BALANCE 4u
#define STACK_RADIUS 16
#define STACK_UNKNOWN (STACK_RADIUS * 2 + 1)
#define STACK_SLOTS (STACK_UNKNOWN + 1)
#define UNKNOWN_VALUE (-1L)
#define CODE_SEGMENT_VALUE (-2L)
#define OFFSET_VALUE (-3L)

typedef struct { const char *s, *end; } Word;
typedef struct {
    Word label, op, args;
    const char *area;
    unsigned long number;
    unsigned flags;
    int jump;
} Line;
typedef struct {
    Line *lines;
    int size;
    int truncated;
} Program;
typedef struct { int line, stack; } State;

enum { AX_REG, BX_REG, CX_REG, DX_REG, SI_REG, DI_REG, BP_REG, SP_REG,
       DS_REG, ES_REG, SS_REG, REG_COUNT };

static int space(char c)
{
    return c == ' ' || c == '\t';
}

static char upper(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c + 'A' - 'a') : c;
}

static int name_char(char c)
{
    c = upper(c);
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '@' || c == '$' || c == '?' || c == '.';
}

static Word trim(Word w)
{
    while (w.s < w.end && space(*w.s)) ++w.s;
    while (w.end > w.s && space(w.end[-1])) --w.end;
    return w;
}

static Word take_word(Word *rest)
{
    Word word;
    while (rest->s < rest->end && space(*rest->s)) ++rest->s;
    word.s = rest->s;
    while (rest->s < rest->end && name_char(*rest->s)) ++rest->s;
    word.end = rest->s;
    return word;
}

static int equal(Word w, const char *ascii)
{
    while (w.s < w.end && *ascii) {
        if (upper(*w.s++) != *ascii++) return 0;
    }
    return w.s == w.end && *ascii == 0;
}

static int same(Word a, Word b)
{
    while (a.s < a.end && b.s < b.end) {
        if (upper(*a.s++) != upper(*b.s++)) return 0;
    }
    return a.s == a.end && b.s == b.end;
}

static int prefix(Word w, const char *ascii)
{
    while (w.s < w.end && *ascii) {
        if (upper(*w.s++) != *ascii++) return 0;
    }
    return !*ascii;
}

static int empty(Word w)
{
    return w.s == w.end;
}

static Word literal(const char *text)
{
    Word word;
    word.s = text;
    word.end = text + strlen(text);
    return word;
}

static void add_lines(Program *p, const char *text, const char *area)
{
    unsigned long number = 0;
    Word whole, first, second, probe;
    char quote;
    Line *line;
    while (*text) {
        ++number;
        whole.s = text;
        quote = 0;
        while (*text && *text != '\r' && *text != '\n') {
            if (quote) {
                if (quote == *text) quote = 0;
            } else if (*text == '\'' || *text == '"') {
                quote = *text;
            } else if (*text == ';') {
                break;
            }
            ++text;
        }
        whole.end = text;
        while (*text && *text != '\r' && *text != '\n') ++text;
        if (*text == '\r') ++text;
        if (*text == '\n') ++text;
        whole = trim(whole);
        if (empty(whole)) continue;
        if (p->size == MAX_LINES) {
            p->truncated = 1;
            return;
        }
        first = take_word(&whole);
        if (empty(first)) continue;
        line = &p->lines[p->size++];
        line->label = literal("");
        line->op = first;
        line->number = number;
        line->area = area;
        line->jump = -1;
        whole = trim(whole);
        if (!empty(whole) && *whole.s == ':') {
            ++whole.s;
            line->label = first;
            line->op = take_word(&whole);
        } else {
            probe = whole;
            second = take_word(&probe);
            if (equal(second, "PROC") || equal(second, "ENDP") ||
                equal(second, "EQU") || equal(second, "LABEL")) {
                line->label = first;
                line->op = second;
                whole = probe;
            }
        }
        line->args = trim(whole);
    }
}

static int lookup(const Program *p, Word name)
{
    int i, result = -1;
    if (empty(name)) return -1;
    for (i = 0; i < p->size; ++i) {
        if (equal(p->lines[i].op, "ENDP")) continue;
        if (!same(name, p->lines[i].label)) continue;
        if (result >= 0) return -1;
        result = i;
    }
    return result;
}

static long number(Word input)
{
    unsigned base, digit;
    unsigned long value = 0;
    char c;
    if (empty(input) || *input.s < '0' || *input.s > '9') return UNKNOWN_VALUE;
    base = 10;
    if (upper(input.end[-1]) == 'H') {
        base = 16;
        --input.end;
    }
    for (; input.s < input.end; ++input.s) {
        c = upper(*input.s);
        if (c >= '0' && c <= '9') digit = (unsigned)(c - '0');
        else if (c >= 'A' && c <= 'F') digit = (unsigned)(c - 'A' + 10);
        else return UNKNOWN_VALUE;
        if (digit >= base || value > (65535UL - digit) / base) return UNKNOWN_VALUE;
        value = value * base + digit;
    }
    return (long)value;
}

static long constant(const Program *p, Word word)
{
    long value;
    int label;
    value = number(word);
    if (value >= 0) return value;
    label = lookup(p, word);
    if (label >= 0 && equal(p->lines[label].op, "EQU"))
        return number(p->lines[label].args);
    return UNKNOWN_VALUE;
}

static int reg(Word w)
{
    static const char *names[] = {
        "AX","BX","CX","DX","SI","DI","BP","SP","DS","ES","SS"
    };
    int i;
    for (i = 0; i < REG_COUNT; ++i)
        if (equal(w, names[i])) return i;
    return -1;
}

static int reg_written(Word w)
{
    if (equal(w,"AL") || equal(w,"AH")) return AX_REG;
    if (equal(w,"BL") || equal(w,"BH")) return BX_REG;
    if (equal(w,"CL") || equal(w,"CH")) return CX_REG;
    if (equal(w,"DL") || equal(w,"DH")) return DX_REG;
    return reg(w);
}

static void operands(Word args, Word *left, Word *right)
{
    *left = args;
    right->s = right->end = args.end;
    for (; left->end > left->s && left->s < args.end; ++left->s) {
        if (*left->s == ',') {
            right->s = left->s + 1;
            left->end = left->s;
            break;
        }
    }
    left->s = args.s;
    *left = trim(*left);
    *right = trim(*right);
}

static long memory_address(const Program *p, Word w, const long *values, int *segment)
{
    char expr[96];
    char *in, *part, *bracket, *colon, *end;
    size_t n = 0;
    int index;
    *segment = DS_REG;
    for (; w.s < w.end; ++w.s) {
        if (space(*w.s)) continue;
        if (n + 1 >= sizeof(expr)) return UNKNOWN_VALUE;
        expr[n++] = upper(*w.s);
    }
    expr[n] = 0;
    in = !strncmp(expr, "WORDPTR", 7) ? expr + 7 : expr;
    bracket = strchr(in, '[');
    if (!bracket || n == 0 || expr[n - 1] != ']') return UNKNOWN_VALUE;
    expr[n - 1] = 0;
    part = bracket + 1;
    colon = strchr(part, ':');
    if (in != bracket) {
        if (colon || in + 3 != bracket || in[2] != ':') return UNKNOWN_VALUE;
        in[2] = 0;
        *segment = reg(literal(in));
    } else if (colon) {
        *colon = 0;
        *segment = reg(literal(part));
        part = colon + 1;
    }
    end = strchr(part, '[');
    if (end || *segment < DS_REG || *segment > SS_REG) return UNKNOWN_VALUE;
    index = reg(literal(part));
    if (index >= 0) {
        if (index != BX_REG && index != SI_REG && index != DI_REG && index != BP_REG)
            return UNKNOWN_VALUE;
        if (index == BP_REG && in == bracket && !colon) *segment = SS_REG;
        return values[index];
    }
    return constant(p, literal(part));
}

static int known_isr(Word w)
{
    return equal(w, "MIR6") || equal(w, "MIR7") || equal(w, "IRQ6") ||
           equal(w, "IRQ7") || equal(w, "IR6") || equal(w, "IR7") ||
           equal(w, "PIC_IRQ6") || equal(w, "PIC_IRQ7") ||
           equal(w, "IRQ6_HANDLER") || equal(w, "IRQ7_HANDLER") ||
           equal(w, "IR6_HANDLER") || equal(w, "IR7_HANDLER") ||
           equal(w, "ISR") || equal(w, "TIMER_ISR") || equal(w, "PIT_ISR") ||
           equal(w, "ADC_ISR") ||
           equal(w, "ISR6") || equal(w, "ISR7") ||
           equal(w, "IRQ6_ISR") || equal(w, "IRQ7_ISR") ||
           equal(w, "MIR6_ISR") || equal(w, "MIR7_ISR");
}

static int destructive(Word op)
{
    return equal(op,"ADD") || equal(op,"ADC") || equal(op,"SUB") ||
           equal(op,"SBB") || equal(op,"OR") || equal(op,"AND") ||
           equal(op,"XOR") || equal(op,"INC") || equal(op,"DEC") ||
           equal(op,"SHL") || equal(op,"SHR") || equal(op,"SAL") ||
           equal(op,"SAR") || equal(op,"ROL") || equal(op,"ROR") ||
           equal(op,"LEA") || equal(op,"IN") || equal(op,"NEG") ||
           equal(op,"NOT") || equal(op,"XCHG");
}

static void find_vectors(Program *p, Report *report)
{
    long values[REG_COUNT], stack[64], value;
    Word handlers[REG_COUNT], table_handlers[64];
    Word left, right, rest, name;
    const char *segment_names[] = {"DS", "ES", "SS"};
    Line *line;
    int i, dest, src, seg, handler, slot, depth = 0;
    int previous_slot = -1;
    int previous_line = -20;
    int warned[2] = {0, 0};
    char message[220];

    for (i = 0; i < REG_COUNT; ++i) {
        values[i] = UNKNOWN_VALUE;
        handlers[i] = literal("");
    }
    for (i = 0; i < p->size; ++i) {
        line = &p->lines[i];
        if (!equal(line->op, "EQU") && !equal(line->op, "ENDP") &&
            known_isr(line->label)) line->flags |= ISR_ENTRY;
        operands(line->args, &left, &right);
        if (equal(line->op, "MOV")) {
            dest = reg(left);
            src = reg(right);
            if (dest >= 0) {
                value = UNKNOWN_VALUE;
                name = literal("");
                if (src >= 0) {
                    value = values[src];
                    name = handlers[src];
                } else if (equal(right, "CS")) {
                    value = CODE_SEGMENT_VALUE;
                } else {
                    rest = right;
                    if (equal(take_word(&rest), "OFFSET")) {
                        name = take_word(&rest);
                        if (!empty(name)) value = OFFSET_VALUE;
                    } else {
                        value = constant(p, right);
                    }
                }
                values[dest] = value;
                handlers[dest] = name;
            } else if (src >= 0) {
                value = memory_address(p, left, values, &seg);
                slot = -1;
                if ((value == 0x38 || value == 0x3C) && values[src] == OFFSET_VALUE) {
                    slot = value == 0x38 ? 0 : 1;
                    handler = lookup(p, handlers[src]);
                    if (handler >= 0) p->lines[handler].flags |= ISR_ENTRY;
                    previous_slot = slot;
                    previous_line = i;
                } else if ((value == 0x3A || value == 0x3E) &&
                           values[src] == CODE_SEGMENT_VALUE && i - previous_line <= 8 &&
                           previous_slot == (value == 0x3A ? 0 : 1)) {
                    slot = previous_slot;
                }
                if (slot >= 0 && !warned[slot] && values[seg] != 0) {
                    warned[slot] = 1;
                    sprintf(message, "写 MIR%d 向量时，未确认 %s=0000H。先保存该段寄存器、置零，再写向量。",
                            slot + 6, segment_names[seg - DS_REG]);
                    warning(report, line->area, line->number, message);
                }
                dest = reg_written(left);
                if (dest >= 0) values[dest] = UNKNOWN_VALUE;
            } else {
                dest = reg_written(left);
                if (dest >= 0) values[dest] = UNKNOWN_VALUE;
            }
        } else if ((equal(line->op,"XOR") || equal(line->op,"SUB")) &&
                   reg(left) >= 0 && same(left, right)) {
            values[reg(left)] = 0;
        } else if (equal(line->op,"PUSH") || equal(line->op,"PUSHF")) {
            if (depth < 64) {
                src = reg(left);
                stack[depth] = src >= 0 ? values[src] : UNKNOWN_VALUE;
                table_handlers[depth] = src >= 0 ? handlers[src] : literal("");
                ++depth;
            } else {
                depth = 0;
            }
        } else if (equal(line->op,"POP") || equal(line->op,"POPF")) {
            if (depth) --depth;
            else {
                stack[0] = UNKNOWN_VALUE;
                table_handlers[0] = literal("");
            }
            dest = reg(left);
            if (dest >= 0) {
                values[dest] = stack[depth];
                handlers[dest] = table_handlers[depth];
            }
        } else if (destructive(line->op)) {
            dest = reg_written(left);
            if (dest >= 0) values[dest] = UNKNOWN_VALUE;
        }
    }
}

static int branch(Word op)
{
    return (!empty(op) && upper(*op.s) == 'J') ||
           equal(op,"LOOP") || equal(op,"LOOPZ") || equal(op,"LOOPNZ") ||
           equal(op,"LOOPE") || equal(op,"LOOPNE");
}

static Word jump_name(Word args)
{
    Word name;
    name = take_word(&args);
    while (equal(name,"SHORT") || equal(name,"NEAR") || equal(name,"FAR") ||
           equal(name,"PTR")) name = take_word(&args);
    if (!empty(trim(args))) return literal("");
    return name;
}

static int next_depth(Line *line, int depth)
{
    Word left, right;
    long n;
    if (depth == STACK_UNKNOWN) return depth;
    if (equal(line->op,"PUSH") || equal(line->op,"PUSHF")) ++depth;
    else if (equal(line->op,"POP") || equal(line->op,"POPF")) --depth;
    else {
        operands(line->args, &left, &right);
        if (equal(left,"SP") && (equal(line->op,"ADD") || equal(line->op,"SUB"))) {
            n = number(right);
            if (n < 0 || (n & 1L) || n > STACK_RADIUS * 2) return STACK_UNKNOWN;
            depth += (equal(line->op,"SUB") ? 1 : -1) * (int)(n / 2);
        } else if ((equal(left,"SP") && destructive(line->op)) ||
                    (equal(left,"SP") && equal(line->op,"MOV")) ||
                    equal(line->op,"ENTER") || equal(line->op,"LEAVE") ||
                    equal(line->op,"PUSHA") || equal(line->op,"POPA")) {
            return STACK_UNKNOWN;
        }
    }
    return depth < 0 || depth >= STACK_UNKNOWN ? STACK_UNKNOWN : depth;
}

static void queue_state(const Program *p, State *queue, size_t *tail,
                        unsigned char *visited, int index, int depth, int entry)
{
    size_t pos;
    if (index < 0 || index >= p->size ||
        (index != entry && (p->lines[index].flags & ISR_ENTRY))) return;
    pos = (size_t)index * STACK_SLOTS + (size_t)depth;
    if (visited[pos]) return;
    visited[pos] = 1;
    queue[*tail].line = index;
    queue[*tail].stack = depth;
    ++*tail;
}

static const char *check_isrs(Program *p, Report *report)
{
    size_t slots, head, tail;
    unsigned char *visited;
    State *queue;
    Line *line;
    State state;
    int i, entry, depth, exits, handlers = 0;

    for (i = 0; i < p->size; ++i) {
        line = &p->lines[i];
        if (line->flags & ISR_ENTRY) ++handlers;
        if (branch(line->op)) line->jump = lookup(p, jump_name(line->args));
    }
    if (!handlers) return NULL;
    slots = (size_t)p->size * STACK_SLOTS;
    visited = (unsigned char *)malloc(slots);
    queue = (State *)malloc(slots * sizeof(*queue));
    if (!visited || !queue) {
        free(visited);
        free(queue);
        return "内存不足，无法检查中断返回路径。";
    }
    for (entry = 0; entry < p->size && !report->failed; ++entry) {
        if (!(p->lines[entry].flags & ISR_ENTRY)) continue;
        memset(visited, 0, slots);
        head = tail = 0;
        queue_state(p, queue, &tail, visited, entry, STACK_RADIUS, entry);
        while (head != tail && !report->failed) {
            state = queue[head++];
            line = &p->lines[state.line];
            if (equal(line->op,"ENDP") || equal(line->op,"ENDS") ||
                equal(line->op,"END")) continue;
            exits = equal(line->op,"IRET") || equal(line->op,"IRETD") ||
                    equal(line->op,"RET") || equal(line->op,"RETN") ||
                    equal(line->op,"RETF");
            if (exits) {
                if (!prefix(line->op,"IRET") && !(line->flags & BAD_RETURN)) {
                    warning(report, line->area, line->number,
                            "中断入口有路径到达 RET。硬件中断要用 IRET 恢复标志和返回地址。");
                    line->flags |= BAD_RETURN;
                }
                if (state.stack != STACK_RADIUS && state.stack != STACK_UNKNOWN &&
                    !(line->flags & BAD_BALANCE)) {
                    warning(report, line->area, line->number,
                            "中断至少一条可见返回路径的 PUSH/POP 数量不平衡。检查对应条件跳转是否跳过现场恢复。");
                    line->flags |= BAD_BALANCE;
                }
                continue;
            }
            depth = next_depth(line, state.stack);
            if (line->jump >= 0)
                queue_state(p, queue, &tail, visited, line->jump, depth, entry);
            if (!equal(line->op,"JMP"))
                queue_state(p, queue, &tail, visited, state.line + 1, depth, entry);
        }
    }
    free(visited);
    free(queue);
    return NULL;
}

static void check_irq_reads(const Program *p, const Project *project, Report *report)
{
    unsigned int warnings = 0, routes = 0, bit;
    unsigned mask;
    int i, irq, connections[4];
    Word target;
    const Line *line;

    mask = asm_expand(project->mask);
    if (!(mask & (1u << M_PIC))) return;
    connections[0] = (mask & (1u << M_PIT)) ? project->wire.pit_irq : 0;
    connections[1] = (mask & (1u << M_ADC)) ? project->wire.adc_irq : 0;
    connections[2] = project->wire.kk1_irq;
    connections[3] = project->wire.kk2_irq;
    for (i = 0; i < 4; ++i) {
        irq = connections[i];
        if (irq == 6 || irq == 7) routes |= 1u << (irq - 6);
    }
    for (i = 0; i < p->size; ++i) {
        line = &p->lines[i];
        if (!equal(line->op,"CALL")) continue;
        target = jump_name(line->args);
        irq = equal(target,"PIC_TAKE6") ? 6 : equal(target,"PIC_TAKE7") ? 7 : 0;
        if (!irq || lookup(p, target) >= 0) continue;
        bit = 1u << (irq - 6);
        if (warnings & bit) continue;
        if (!(project->irq & bit)) {
            warning(report, line->area, line->number, irq == 6 ?
                "读取 MIR6 事件，但 PIC 屏蔽了 MIR6。" : "读取 MIR7 事件，但 PIC 屏蔽了 MIR7。");
            warnings |= bit;
        } else if (!(routes & bit)) {
            warning(report, line->area, line->number, irq == 6 ?
                "读取 MIR6 事件，但接线设置还没有指定 MIR6 的信号来源。" :
                "读取 MIR7 事件，但接线设置还没有指定 MIR7 的信号来源。");
            warnings |= bit;
        }
    }
}

static const char *inspect(Program *program, Report *report)
{
    const char *error;
    if (program->truncated)
        warning(report, "扫描范围", 0, "只检查前 4096 条非空汇编行。");
    find_vectors(program, report);
    error = check_isrs(program, report);
    if (error) return error;
    if (!report->warnings)
        put(report, "未发现本检查覆盖的中断向量、ISR 返回、栈平衡或配置问题。\n");
    return report->failed ? "诊断结果超过缓冲区容量。" : NULL;
}

const char *bench_check_text(const char *source, char *out, size_t cap)
{
    Program program;
    Report report;
    const char *error;
    init_report(&report, out, cap);
    if (report.failed) return "结果缓冲区不足。";
    if (!source) return "没有可检查的 ASM 文本。";
    memset(&program, 0, sizeof(program));
    program.lines = (Line *)calloc(MAX_LINES, sizeof(*program.lines));
    if (!program.lines) return "内存不足，无法检查汇编代码。";
    add_lines(&program, source, "ASM");
    error = inspect(&program, &report);
    free(program.lines);
    return error;
}

static const char *bench_check_parts(const Project *project, const AsmConfig *cfg,
                                     char *out, size_t cap)
{
    const size_t source_cap = 3u * EDIT_CAP + 40000u + 4u * PART_ZONE_CAP + 2u * PART_TEXT_CAP;
    char wiring[16000u + PART_WIRE_CAP];
    char *source = (char *)malloc(source_cap);
    const char *error;
    if (!source) return "内存不足，无法检查部件代码。";
    error = parts_build(&project->parts, cfg, &project->wire, source, source_cap,
                        wiring, sizeof(wiring));
    if (!error) error = bench_check_text(source, out, cap);
    free(source);
    return error;
}

const char *bench_check(const Project *project, char *out, size_t cap)
{
    Program program;
    Report report;
    AsmConfig cfg;
    const char *error, *result;
    char *wiring;
    int i;

    init_report(&report, out, cap);
    if (report.failed) return "结果缓冲区不足。";
    if (!project) return "没有可检查的配置。";
    for (i = 0; i < 3; ++i) {
        if (!memchr(project->code[i], 0, EDIT_CAP)) return "代码片段没有结束符。";
    }
    cfg.mask = project->mask;
    memcpy(cfg.io, project->io, sizeof(cfg.io));
    cfg.ppi = project->ppi;
    cfg.irq = project->irq;
    cfg.pic_eoi = project->pic_eoi;
    cfg.name = project->preset >= 0 && project->preset < 13 ?
               asm_presets[project->preset].id : "CUSTOM";
    cfg.main = project->code[0];
    cfg.data = project->code[1];
    cfg.init = project->code[2];

    if (parts_active(&project->parts) ||
        (project->preset == 13 && !project->task.active && !project->combo.active &&
         parts_manual_dac_active(&project->parts, cfg.name, cfg.mask)))
        return bench_check_parts(project, &cfg, out, cap);

    wiring = (char *)malloc(16000u);
    if (!wiring) return "内存不足，无法检查接线配置。";
    error = wire_build(&cfg, &project->wire, wiring, 16000u);
    if (error) warning(&report, "模块及接线", 0, error);
    free(wiring);
    error = check_calls(&cfg);
    if (error) warning(&report, "模块调用", 0, error);

    memset(&program, 0, sizeof(program));
    program.lines = (Line *)calloc(MAX_LINES, sizeof(*program.lines));
    if (!program.lines) return "内存不足，无法检查汇编代码。";
    add_lines(&program, cfg.data, "DATA");
    add_lines(&program, cfg.init, "INIT");
    add_lines(&program, cfg.main, "MAIN");
    check_irq_reads(&program, project, &report);
    result = inspect(&program, &report);
    free(program.lines);
    return result;
}
