#include "timeline.h"
#include "parameters.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { TRACE_WAITING, TRACE_RUNNING, TRACE_PAUSED, TRACE_FINISHED };

static const char *const clock_names[] = {"18.432 kHz", "KK1+", "KK2+"};
static const char *const phase_names[] = {"等待启动", "计时中", "已暂停", "已到时"};

/* Normalize the known instruction sequence so indentation, CRLF and comments
 * may vary without changing the model. Return -1 for an overlong statement.
 */
static int next_statement(const char **input, char *line, size_t capacity)
{
    size_t length;
    const char *p;
    char ch;
    p = *input;
    while (*p) {
        length = 0;
        while (*p && *p != '\n' && *p != '\r' && *p != ';') {
            ch = *p++;
            if (ch == ' ' || ch == '\t') continue;
            if (length == capacity - 1u) return -1;
            if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
            line[length++] = ch;
        }
        while (*p && *p != '\n' && *p != '\r') ++p;
        while (*p == '\n' || *p == '\r') ++p;
        if (length) {
            *input = p;
            line[length] = '\0';
            return 1;
        }
    }
    *input = p;
    return 0;
}

static int read_literal(const char *text, const char *prefix, unsigned long *value)
{
    size_t length, prefix_length, index;
    unsigned base, digit;
    unsigned long result;
    char ch;
    prefix_length = strlen(prefix);
    if (strncmp(text, prefix, prefix_length) != 0) return 0;
    text += prefix_length;
    length = strlen(text);
    if (!length || *text < '0' || *text > '9') return 0;
    base = 10;
    if (text[length - 1] == 'H') {
        base = 16;
        --length;
    }
    result = 0;
    for (index = 0; index < length; ++index) {
        ch = text[index];
        if (ch >= '0' && ch <= '9') digit = (unsigned)(ch - '0');
        else if (ch >= 'A' && ch <= 'F') digit = (unsigned)(ch - 'A' + 10);
        else return 0;
        if (digit >= base || result > (65535UL - digit) / base) return 0;
        result = result * base + digit;
    }
    *value = result;
    return 1;
}

static int match_code(LabTrace *trace, const char *input, const char *reference)
{
    char actual[120], expected[120];
    int actual_state, expected_state;
    unsigned long value;
    while ((expected_state = next_statement(&reference, expected, sizeof(expected))) > 0) {
        actual_state = next_statement(&input, actual, sizeof(actual));
        if (actual_state <= 0) return 0;
        if (strcmp(expected, "MOVAX,4800H") == 0) {
            if (!read_literal(actual, "MOVAX,", &value)) return 0;
            if (!value) value = 65536UL;
            if (trace->preset == PARAMS_PIT_PRESET && value < 2UL) return 0;
            if (!trace->repeat_reload) trace->repeat_reload = value;
            trace->first_reload = value;
        } else if (strcmp(expected, "TIM_LIMITEQU10") == 0) {
            if (!read_literal(actual, "TIM_LIMITEQU", &value) || value != trace->limit) return 0;
        } else if (strcmp(expected, "CMPAL,0AH") == 0 ||
                   strcmp(expected, "CMPAL,0BH") == 0 ||
                   strcmp(expected, "CMPAL,0CH") == 0) {
            if (!read_literal(actual, "CMPAL,", &value) || value > 15UL) return 0;
            if (expected[7] == 'A') trace->start_key = (int)value;
            else if (expected[7] == 'C') trace->clear_key = (int)value;
            else if ((int)value != trace->pause_key) return 0;
        } else if (strcmp(expected, actual) != 0) return 0;
    }
    if (expected_state < 0) return 0;
    return next_statement(&input, actual, sizeof(actual)) == 0;
}

static const char *validate_hardware(LabTrace *trace, const Project *p)
{
    static const int port_modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    unsigned mask, required;
    int i, active_io;
    mask = asm_expand(p->mask);
    required = (1u << M_PIT) | (1u << M_PIC) | (1u << M_PPI);
    if (p->preset != PARAMS_PIT_PRESET) required |= (1u << M_KEY) | (1u << M_SEG);
    if ((mask & required) != required) return "当前例程缺少时间线用到的模块，请核对模块列表。";
    if (p->preset == PARAMS_PIT_PRESET &&
        (mask & ((1u << M_SEG) | (1u << M_KEY)))) return "当前工程的 PB 被显示或键盘模块占用，请核对 LED 接线。";
    if (p->preset != PARAMS_PIT_PRESET && p->ppi != 0x81 && p->ppi != 0x89)
        return "该例程需要 PA/PB 输出、PC 低四位输入。请核对 8255 控制字。";
    active_io = 0;
    for (i = 0; i < 4; ++i) {
        if (!(mask & (1u << port_modules[i]))) continue;
        if (p->io[i] < 0 || p->io[i] > 3) return "IOY 取值超出范围。";
        if (active_io & (1 << p->io[i])) return "存在重复的 IOY 片选。请先处理片选冲突。";
        active_io |= 1 << p->io[i];
    }
    if (p->wire.pit_clock < 0 || p->wire.pit_clock > 2) return "CLK0 时钟选择超出范围。";
    trace->irq = p->wire.pit_irq;
    if (trace->irq != 0 && trace->irq != 6 && trace->irq != 7) return "OUT0 的 MIR 接线超出范围。";
    trace->clock = p->wire.pit_clock;
    if (trace->irq && (p->wire.kk1_irq == trace->irq || p->wire.kk2_irq == trace->irq ||
        ((mask & (1u << M_ADC)) && p->wire.adc_irq == trace->irq)))
        return "有两个信号接到同一个 MIR。请先处理接线冲突。";
    if ((trace->clock == 1 && p->wire.kk1_irq == 6) || (trace->clock == 2 && p->wire.kk2_irq == 6))
        return "CLK0 的单脉冲还直接驱动 MIR6。请断开这条额外中断线，再单独观察定时链路。";
    trace->irq_enabled = trace->irq != 0 && (p->irq & (1u << (trace->irq - 6))) != 0;
    return NULL;
}

/* Every format string below bounds its arguments independently of user text. */
static void record(LabTrace *trace, const char *format, ...)
{
    va_list args;
    char *line;
    int used;
    line = trace->log[trace->log_next];
    used = sprintf(line, "%04lu  ", ++trace->event_number);
    va_start(args, format);
    vsprintf(line + used, format, args);
    va_end(args);
    trace->log_next = (trace->log_next + 1u) % TRACE_HISTORY;
    if (trace->log_size < TRACE_HISTORY) ++trace->log_size;
}

const char *trace_init(LabTrace *trace, const Project *p)
{
    const AsmConfig *reference;
    const char *error;
    int section;
    if (!trace) return "时间线状态未就绪。";
    memset(trace, 0, sizeof(*trace));
    if (!p) return "工程未就绪。";
    trace->preset = p->preset;
    if (p->preset != PARAMS_PIT_PRESET && p->preset != PARAMS_DOWN_PRESET && p->preset != PARAMS_UP_PRESET)
        return "时间线支持 S03 定时 LED、S06 倒计时、S07 正计时。请选择其中一个例程。";
    for (section = 0; section < 3; ++section) {
        if (!memchr(p->code[section], '\0', EDIT_CAP))
            return "当前工程的代码片段超过可读取长度。";
    }
    if (p->preset != PARAMS_PIT_PRESET) {
        error = params_read(p->preset, p->code[1], p->code[2], p->code[0],
                            &trace->limit, &trace->pause_key, NULL);
        if (error) return error;
    }
    reference = &asm_presets[p->preset].cfg;
    if (!match_code(trace, p->code[0], reference->main) ||
        !match_code(trace, p->code[1], reference->data) ||
        !match_code(trace, p->code[2], reference->init) || !trace->first_reload)
        return "程序结构与时间线可识别的例程有差异。可保留时长、键码及 8254 初值的修改。";
    if (p->preset != PARAMS_PIT_PRESET && (trace->start_key == trace->pause_key ||
        trace->clear_key == trace->start_key || trace->clear_key == trace->pause_key))
        return "启动键、暂停键和清屏键需要不同的键值。";
    error = validate_hardware(trace, p);
    if (error) return error;
    trace->ready = 1;
    if (p->preset == PARAMS_PIT_PRESET) {
        trace->phase = TRACE_RUNNING;
        trace->remaining = trace->first_reload;
        trace->out0 = 1;
        record(trace, "PIT_MODE3 装入 %lu，PB 初值 00H。开始等待 OUT0 上升沿。", trace->first_reload);
    } else record(trace, "数码管熄灭。KEY_READ 等待 %X 键启动。", (unsigned)trace->start_key);
    return NULL;
}

static void start_timer(LabTrace *trace)
{
    trace->phase = TRACE_RUNNING;
    trace->remaining = trace->first_reload;
    trace->out0 = 0;
}

const char *trace_key(LabTrace *trace, int hex_key)
{
    if (!trace || !trace->ready) return "请先初始化当前工程的时间线。";
    if (hex_key < 0 || hex_key > 15) return "键值须为 0～F。";
    if (trace->preset == PARAMS_PIT_PRESET) return "此 LED 例程使用定时时钟。请推进时钟输入。";
    if (hex_key == trace->start_key) {
        trace->value = trace->preset == PARAMS_DOWN_PRESET ? trace->limit : 0;
        start_timer(trace);
        record(trace, "按 %X → 清旧事件，PIT_MODE0 装入 %lu → 显示 %02u:%02u。",
               (unsigned)hex_key, trace->first_reload, trace->value / 60, trace->value % 60);
    } else if (hex_key == trace->pause_key && trace->phase == TRACE_RUNNING) {
        trace->phase = TRACE_PAUSED;
        record(trace, "按 %X → 暂停，保持 %02u:%02u。已装入的计数器可走完一拍。",
               (unsigned)hex_key, trace->value / 60, trace->value % 60);
    } else if (hex_key == trace->pause_key && trace->phase == TRACE_PAUSED) {
        start_timer(trace);
        record(trace, "按 %X → 继续，清旧事件并重装 %lu。", (unsigned)hex_key, trace->first_reload);
    } else if (hex_key == trace->clear_key) {
        trace->phase = TRACE_WAITING;
        record(trace, "按 %X → 清屏，等待下次启动。", (unsigned)hex_key);
    } else record(trace, "按 %X → 当前状态下无对应动作。", (unsigned)hex_key);
    return NULL;
}

static void terminal_event(LabTrace *trace)
{
    int led;
    led = trace->preset == PARAMS_PIT_PRESET;
    trace->out0 = 1;
    trace->remaining = led ? trace->repeat_reload : 0;
    if (trace->irq != 6 || !trace->irq_enabled) {
        if (!trace->irq) record(trace, "OUT0 上升 → OUT0 未接到 MIR → 显示保持。");
        else if (!trace->irq_enabled)
            record(trace, "OUT0 上升 → MIR%d 被屏蔽 → 显示保持。", trace->irq);
        else record(trace, "OUT0 上升 → MIR%d 有事件，主循环取 MIR6 → 显示保持。", trace->irq);
        return;
    }
    if (led) {
        trace->value = (trace->value + 1u) & 0xFFu;
        record(trace, "OUT0 上升 → MIR6 → PIC_TAKE6 → PB %02XH。", trace->value);
        return;
    }
    if (trace->phase != TRACE_RUNNING) {
        record(trace, "OUT0 上升 → MIR6 → PIC_TAKE6。当前为%s，显示保持。", phase_names[trace->phase]);
        return;
    }
    if (trace->preset == PARAMS_DOWN_PRESET) --trace->value;
    else ++trace->value;
    if ((trace->preset == PARAMS_DOWN_PRESET && !trace->value) ||
        (trace->preset == PARAMS_UP_PRESET && trace->value >= trace->limit)) {
        trace->phase = TRACE_FINISHED;
        record(trace, "OUT0 上升 → MIR6 → 秒数更新 → %02u:%02u，到时保持显示。",
               trace->value / 60, trace->value % 60);
    } else {
        trace->remaining = trace->repeat_reload;
        trace->out0 = 0;
        record(trace, "OUT0 上升 → MIR6 → 秒数更新 → 数码管 %02u:%02u，方式 0 重装。",
               trace->value / 60, trace->value % 60);
    }
}

const char *trace_tick(LabTrace *trace, unsigned steps)
{
    unsigned advanced;
    if (!trace || !trace->ready) return "请先初始化当前工程的时间线。";
    if (!steps || steps > TRACE_MAX_STEPS) return "推进数量应为 1～1000。";
    for (advanced = 0; advanced < steps && trace->remaining; ++advanced) {
        if (trace->clock) --trace->remaining;
        else trace->remaining = 0;
        if (!trace->remaining) terminal_event(trace);
    }
    if (trace->clock && advanced) {
        record(trace, "%s 送入 %u 个 CLK0 脉冲。当前计数尚余 %lu。",
               clock_names[trace->clock], steps, trace->remaining);
    }
    if (advanced < steps)
        record(trace, "余下 %u 次输入。计数器当前未重装，OUT0 保持。", steps - advanced);
    return NULL;
}

typedef struct {
    char *text;
    size_t capacity;
    size_t used;
    int overflow;
} TraceOutput;

static void append(TraceOutput *output, const char *line)
{
    size_t length;
    if (output->overflow) return;
    length = strlen(line);
    if (output->capacity - output->used <= length + 1u) {
        output->overflow = 1;
        return;
    }
    memcpy(output->text + output->used, line, length);
    output->used += length;
    output->text[output->used++] = '\n';
    output->text[output->used] = '\0';
}

const char *trace_render(const LabTrace *trace, char *out, size_t capacity)
{
    TraceOutput output;
    char line[TRACE_LINE_CAP];
    char bits[9];
    unsigned i, index;
    if (!out || !capacity) return "时间线显示缓冲区不足。";
    *out = '\0';
    if (!trace || !trace->ready) return "请先初始化当前工程的时间线。";
    output.text = out;
    output.capacity = capacity;
    output.used = 0;
    output.overflow = 0;
    if (trace->preset == PARAMS_PIT_PRESET) {
        for (i = 0; i < 8; ++i) bits[i] = trace->value & (0x80u >> i) ? '1' : '0';
        bits[8] = '\0';
        sprintf(line, "S03 周期 LED 计数  PB=%02XH  LED D7～D0=%s", trace->value, bits);
    } else if (trace->phase == TRACE_WAITING) {
        sprintf(line, "%s  数码管已熄灭  %s", asm_presets[trace->preset].id, phase_names[trace->phase]);
    } else {
        sprintf(line, "%s  数码管 %02u:%02u  %s", asm_presets[trace->preset].id,
                trace->value / 60, trace->value % 60, phase_names[trace->phase]);
    }
    append(&output, line);
    if (trace->preset != PARAMS_PIT_PRESET) {
        sprintf(line, "长度 %u 秒  %X 启动  %X 暂停／继续  %X 清屏",
                trace->limit, (unsigned)trace->start_key, (unsigned)trace->pause_key, (unsigned)trace->clear_key);
        append(&output, line);
    }
    if (trace->clock) {
        sprintf(line, "CLK0=%s。每次推进输入一个脉冲，当前计数尚余 %lu。",
                clock_names[trace->clock], trace->remaining);
    } else {
        sprintf(line, "CLK0=18.432 kHz。一次推进走完一拍（装入值 %lu，约 %.3f ms）。",
                trace->remaining ? trace->remaining : trace->first_reload,
                (trace->remaining ? trace->remaining : trace->first_reload) / 18.432);
    }
    append(&output, line);
    if (!trace->irq) append(&output, "OUT0 未接入系统中断，主循环收不到定时事件。");
    else if (!trace->irq_enabled) {
        sprintf(line, "OUT0 → MIR%d，但 MIR%d 被屏蔽。", trace->irq, trace->irq);
        append(&output, line);
    } else if (trace->irq != 6) append(&output, "OUT0 → MIR7，当前程序从 PIC_TAKE6 取事件。");
    else append(&output, "OUT0 → MIR6，主循环通过 PIC_TAKE6 消费事件。");
    append(&output, "本页按例程逻辑推演。实际波形、定时和接线以实验箱验证为准。");
    append(&output, "");
    if (trace->event_number > TRACE_HISTORY) append(&output, "仅显示最近 24 条事件。");
    for (i = 0; i < trace->log_size; ++i) {
        index = (trace->log_next + TRACE_HISTORY - trace->log_size + i) % TRACE_HISTORY;
        append(&output, trace->log[index]);
    }
    return output.overflow ? "时间线显示缓冲区不足。" : NULL;
}
