#include "taskbuild.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODULE(m) (1u << (m))
#define BOARD_HZ 18432UL
#define MAX_TICK_MS 3555U
#define MAX_PERIOD_MS 65535

typedef struct {
    int preset, ppi;
    unsigned mask, irq;
    WireConfig wire;
} TaskHardware;

void task_writer_init(TaskWriter *writer, char *buffer, size_t capacity)
{
    writer->text = buffer;
    writer->capacity = capacity;
    writer->length = 0;
    writer->ok = buffer != NULL && capacity != 0;
    if (writer->ok) buffer[0] = 0;
}

void task_write(TaskWriter *writer, const char *format, ...)
{
    size_t remaining;
    int written;
    va_list args;
    if (!writer->ok) return;
    remaining = writer->capacity - writer->length;
    va_start(args, format);
#ifdef _WIN32
    written = _vsnprintf(writer->text + writer->length, remaining, format, args);
#else
    written = vsnprintf(writer->text + writer->length, remaining, format, args);
#endif
    va_end(args);
    if (written < 0 || (size_t)written >= remaining) {
        writer->text[writer->length] = 0;
        writer->ok = 0;
        return;
    }
    writer->length += (size_t)written;
    writer->text[writer->length] = 0;
}

const char *task_name(int kind)
{
    static const char *names[] = {
        "正计时", "倒计时", "开关跟随 LED", "流水灯", "数码管显示与滚动",
        "ADC 采样到 LED", "ADC 采样数码管显示", "DAC 波形", "SRAM 写入回读"
    };
    if (kind < 0 || kind >= TASK_KIND_COUNT) return "未选择题型";
    return names[kind];
}

static int is_timer(int kind)
{
    return kind == TASK_UP || kind == TASK_DOWN;
}

static int within(int value, int first, int last)
{
    return value >= first && value <= last;
}

void task_defaults(TaskSpec *out, int kind)
{
    int *v;
    memset(out, 0, sizeof(*out));
    v = out->v;
    v[R_KIND] = kind;
    v[R_FIRST] = 0;
    v[R_LAST] = 30;
    v[R_START_KEY] = -1;
    v[R_PAUSE_KEY] = -1;
    v[R_RESET_KEY] = -1;
    v[R_RESTART] = 1;
    v[R_KEEP_PHASE] = 1;
    v[R_FLASH_AT] = -1;
    v[R_FLASH_MS] = 500;
    v[R_FLASH_MASK] = 63;
    v[R_TRIGGER] = TASK_CLOCK;
    v[R_IRQ] = 6;
    v[R_STEP] = 1;
    v[R_WRAP] = 1;
    v[R_DIGITS] = 123;
    v[R_DIGIT_LEN] = 3;
    v[R_THRESHOLD] = -1;
    v[R_WAVE_KEY] = -1;
    v[R_MEM_COUNT] = 16;
    v[R_PPI] = 0;
    v[R_PIT] = 1;
    v[R_ADC] = 2;
    v[R_DAC] = 3;
    if (is_timer(kind)) {
        v[R_MS] = 1000;
        v[R_START_KEY] = 10;
        v[R_PAUSE_KEY] = 11;
        v[R_RESET_KEY] = 12;
        if (kind == TASK_DOWN) {
            v[R_FIRST] = 30;
            v[R_LAST] = 0;
        }
    } else if (kind == TASK_LED) {
        v[R_LAST] = 7;
        v[R_MS] = 1000;
    } else if (kind == TASK_SCROLL) {
        v[R_RIGHT] = 1;
    } else if (kind == TASK_ADC_DISPLAY) {
        v[R_ADC_WAIT] = TASK_ADC_IRQ;
    } else if (kind == TASK_DAC) {
        v[R_MS] = 10;
    }
}

static unsigned gcd(unsigned a, unsigned b)
{
    while (b != 0) {
        unsigned remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

static int period_used(const int *v)
{
    switch (v[R_KIND]) {
    case TASK_UP:
    case TASK_DOWN:
        return 1;
    case TASK_LED:
        return v[R_TRIGGER] == TASK_CLOCK;
    case TASK_SCROLL:
        return v[R_TRIGGER] == TASK_CLOCK && v[R_MS] != 0;
    case TASK_ADC_LED:
    case TASK_ADC_DISPLAY:
    case TASK_DAC:
        return v[R_MS] != 0;
    default:
        return 0;
    }
}

const char *task_tick(const TaskSpec *spec, unsigned *ms, unsigned *reload)
{
    const int *v;
    unsigned base;
    unsigned long count;
    if (ms) *ms = 0;
    if (reload) *reload = 0;
    if (!spec) return "请选择题型和时钟。";
    v = spec->v;
    if (!within(v[R_KIND], 0, TASK_KIND_COUNT - 1)) return "请选择题型。";
    if (!period_used(v)) return NULL;
    if (!within(v[R_MS], 1, MAX_PERIOD_MS))
        return "时间间隔应为 1～65535 毫秒。";
    base = (unsigned)v[R_MS];
    if (is_timer(v[R_KIND]) && v[R_FLASH_AT] >= 0) {
        if (!within(v[R_FLASH_MS], 1, MAX_PERIOD_MS))
            return "闪烁的每次亮灭间隔应为 1～65535 毫秒。";
        base = gcd(base, (unsigned)v[R_FLASH_MS]);
    }
    if (base > MAX_TICK_MS)
        return "18.432 kHz 下基础节拍最多 3555 毫秒。请缩短间隔或选用较短的闪烁节拍。";
    count = (BOARD_HZ * base + 500UL) / 1000UL;
    if (count < 2UL || count > 65536UL)
        return "8254 二进制方式 3 要求初值在 2～65536。";
    if (ms) *ms = base;
    if (reload) *reload = (unsigned)count;
    return NULL;
}

static void add_timer(TaskHardware *hardware, int irq)
{
    hardware->mask |= MODULE(M_PIT) | MODULE(M_PIC);
    hardware->wire.pit_irq = irq;
    hardware->irq |= 1u << (irq - 6);
}

static void add_pulse(TaskHardware *hardware, int trigger, int irq)
{
    hardware->mask |= MODULE(M_PIC);
    if (trigger == TASK_KK1) hardware->wire.kk1_irq = irq;
    else hardware->wire.kk2_irq = irq;
    hardware->irq |= 1u << (irq - 6);
}

static void add_adc_irq(TaskHardware *hardware, int irq)
{
    hardware->mask |= MODULE(M_PIC);
    hardware->wire.adc_irq = irq;
    hardware->irq |= 1u << (irq - 6);
}

static void add_key(TaskHardware *hardware)
{
    hardware->mask |= MODULE(M_KEY);
    hardware->ppi = 0x89;
}

static const char *timer_fields(const int *v)
{
    int span;
    if (v[R_TRIGGER] != TASK_CLOCK) return "正倒计时使用 8254 板载时钟。";
    if (!within(v[R_FIRST], 0, 5999) || !within(v[R_LAST], 0, 5999))
        return "起始值和终点须为 0～5999 秒。";
    span = abs(v[R_FIRST] - v[R_LAST]);
    if ((v[R_KIND] == TASK_UP && v[R_FIRST] >= v[R_LAST]) ||
        (v[R_KIND] == TASK_DOWN && v[R_FIRST] <= v[R_LAST]))
        return "正计时的起点须小于终点，倒计时的起点须大于终点。";
    if (!within(v[R_START_KEY], -1, 15) || !within(v[R_PAUSE_KEY], -1, 15) ||
        !within(v[R_RESET_KEY], -1, 15))
        return "键码填 0～F。启动可选自动，暂停和复位可选禁用。";
    if ((v[R_START_KEY] >= 0 && (v[R_START_KEY] == v[R_PAUSE_KEY] ||
                                 v[R_START_KEY] == v[R_RESET_KEY])) ||
        (v[R_PAUSE_KEY] >= 0 && v[R_PAUSE_KEY] == v[R_RESET_KEY]))
        return "启动、暂停、复位使用不同的按键。";
    if (!within(v[R_RESET], 0, 2) || !within(v[R_FINISH], 0, 1) ||
        !within(v[R_RESTART], 0, 1) || !within(v[R_KEEP_PHASE], 0, 1) ||
        !within(v[R_SECONDS], 0, 1))
        return "检查复位、显示和暂停方式。";
    if (v[R_FLASH_AT] != -1 && !within(v[R_FLASH_AT], 1, span))
        return "闪烁阈值须在 1 秒至计时跨度之间，关闭时选择禁用。";
    if (v[R_FLASH_AT] >= 0 && !within(v[R_FLASH_MASK], 1, 63))
        return "请选择需要闪烁的数码管位。";
    if (v[R_AUX_DAC] && !within(v[R_WAVE], 0, 3))
        return "请选择组合题的 DAC 波形类型。";
    return NULL;
}

static const char *digital_fields(const int *v)
{
    static const int maxima[] = {0, 9, 99, 999, 9999, 99999, 999999};
    if (!within(v[R_RIGHT], 0, 1) || !within(v[R_WRAP], 0, 1))
        return "请选择移位方向和到达边界后的动作。";
    if (v[R_TRIGGER] == TASK_KEY && !within(v[R_START_KEY], -1, 15))
        return "按键触发可选任意键或键码 0～F。";
    if (v[R_KIND] == TASK_LED) {
        if (!within(v[R_FIRST], 0, 7) || !within(v[R_LAST], 0, 7))
            return "起始和终点 LED 应为 D0～D7。";
        if (v[R_RIGHT] ? v[R_FIRST] < v[R_LAST] : v[R_FIRST] > v[R_LAST])
            return "方向与端点冲突。向 D0 移动时起始编号须大于或等于终点。";
        if (!within(v[R_STEP], 1, 7)) return "流水灯步幅应为 1～7。";
    } else {
        if (!within(v[R_DIGIT_LEN], 1, 6) || !within(v[R_DIGITS], 0, maxima[v[R_DIGIT_LEN]]))
            return "显示内容须为 1～6 位十进制数字，位数选项可保留前导零。";
        if (!within(v[R_STEP], 1, 5)) return "数码管滚动步幅应为 1～5。";
    }
    return NULL;
}

static const char *setup_hardware(const TaskSpec *spec, TaskHardware *hardware)
{
    const int *v;
    const char *error = NULL;
    int kind, target, opposite, i;
    unsigned occupied = 0;
    static const int modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *ioy_errors[] = {
        "8255 的片选应为 IOY0～IOY3。", "8254 的片选应为 IOY0～IOY3。",
        "ADC 的片选应为 IOY0～IOY3。", "DAC 的片选应为 IOY0～IOY3。"
    };
    static const char *conflicts[] = {
        "8255 占用的 IOY 已有其他器件。", "8254 的 IOY 与 8255 冲突。",
        "ADC 的 IOY 与 8255 或 8254 冲突。", "DAC 的 IOY 与其他器件冲突。"
    };
    if (!spec) return "请选择题型。";
    v = spec->v;
    kind = v[R_KIND];
    if (!within(kind, 0, TASK_KIND_COUNT - 1)) return "请选择题型。";
    if (!within(v[R_TRIGGER], TASK_CLOCK, TASK_KEY)) return "请选择事件触发来源。";
    if (!within(v[R_IRQ], 6, 7)) return "系统中断应选 MIR6 或 MIR7。";
    if (!within(v[R_AUX_DAC], 0, 1) || (v[R_AUX_DAC] && !is_timer(kind)))
        return "组合 DAC 输出应与正计时或倒计时一起使用。";
    memset(hardware, 0, sizeof(*hardware));
    target = v[R_IRQ];
    opposite = target == 6 ? 7 : 6;
    hardware->ppi = 0x89;
    switch (kind) {
    case TASK_UP:
    case TASK_DOWN:
        error = timer_fields(v);
        hardware->preset = kind == TASK_UP ? 6 : 5;
        hardware->mask = MODULE(M_SEG);
        if (v[R_START_KEY] >= 0 || v[R_PAUSE_KEY] >= 0 || v[R_RESET_KEY] >= 0)
            add_key(hardware);
        add_timer(hardware, target);
        if (v[R_AUX_DAC]) hardware->mask |= MODULE(M_DAC);
        break;
    case TASK_SWITCH:
        hardware->preset = 0;
        hardware->mask = MODULE(M_PPI);
        hardware->ppi = 0x90;
        break;
    case TASK_LED:
    case TASK_SCROLL:
        error = digital_fields(v);
        hardware->preset = kind == TASK_LED ? (v[R_TRIGGER] == TASK_CLOCK ? 2 : 1)
                                           : (v[R_TRIGGER] == TASK_KEY ? 4 : 3);
        hardware->mask = kind == TASK_LED ? MODULE(M_PPI) : MODULE(M_SEG);
        if (kind == TASK_LED) hardware->ppi = 0x80;
        if (period_used(v)) add_timer(hardware, target);
        if (v[R_TRIGGER] == TASK_KK1 || v[R_TRIGGER] == TASK_KK2)
            add_pulse(hardware, v[R_TRIGGER], target);
        if (v[R_TRIGGER] == TASK_KEY) add_key(hardware);
        break;
    case TASK_ADC_LED:
    case TASK_ADC_DISPLAY:
        if (!within(v[R_ADC_WAIT], TASK_ADC_DELAY, TASK_ADC_IRQ))
            return "请选择 ADC 的延时、PA7 查询或 EOC 中断方式。";
        if (kind == TASK_ADC_DISPLAY && v[R_ADC_WAIT] == TASK_ADC_POLL)
            return "数码管需要 PA 输出，PA7 查询需要输入。请换延时或 EOC 中断。";
        if (v[R_TRIGGER] != TASK_CLOCK)
            return "ADC 可连续采样，或由 8254 板载时钟定期采样。";
        if (!within(v[R_THRESHOLD], -1, 255) || !within(v[R_ADC_ACTION], 0, 2))
            return "ADC 阈值应为 0～255，关闭时选择禁用。";
        hardware->preset = kind == TASK_ADC_DISPLAY ? 12 : 7 + v[R_ADC_WAIT];
        hardware->mask = MODULE(M_ADC) | MODULE(M_PPI);
        hardware->ppi = kind == TASK_ADC_LED ? 0x90 : 0x89;
        if (kind == TASK_ADC_DISPLAY) hardware->mask |= MODULE(M_SEG);
        if (v[R_ADC_WAIT] == TASK_ADC_POLL) hardware->mask |= MODULE(M_ADC_POLL);
        if (v[R_ADC_WAIT] == TASK_ADC_IRQ) add_adc_irq(hardware, target);
        if (period_used(v)) add_timer(hardware, v[R_ADC_WAIT] == TASK_ADC_IRQ ? opposite : target);
        break;
    case TASK_DAC:
        if (!within(v[R_WAVE], 0, 3) || !within(v[R_WAVE_KEY], -1, 15))
            return "请选择 DAC 波形和可选的切换键。";
        if (v[R_TRIGGER] == TASK_KEY && v[R_WAVE_KEY] == -1)
            return "矩阵键盘切换波形须指定键码 0～F。";
        hardware->preset = 10;
        hardware->mask = MODULE(M_DAC);
        if (v[R_TRIGGER] == TASK_KK1 || v[R_TRIGGER] == TASK_KK2) {
            if (v[R_WAVE_KEY] >= 0) return "选择单脉冲切换时，请将矩阵键设为禁用。";
            add_pulse(hardware, v[R_TRIGGER], target);
        } else if (v[R_WAVE_KEY] >= 0) add_key(hardware);
        if (period_used(v)) add_timer(hardware, hardware->irq ? opposite : target);
        break;
    case TASK_SRAM:
        if (!within(v[R_MEM_ADDR], 0, 0x3FFE) || !within(v[R_MEM_COUNT], 1, 0x2000) ||
            v[R_MEM_COUNT] > (0x4000 - v[R_MEM_ADDR]) / 2)
            return "SRAM 写读范围须在 8000:0000 的 16 KB MY0 窗口内，每个字占两字节。";
        if (!within(v[R_PATTERN], 0, 2)) return "请选择 SRAM 写入模式。";
        hardware->preset = 11;
        hardware->mask = MODULE(M_SRAM);
        break;
    }
    if (error) return error;
    error = task_tick(spec, NULL, NULL);
    if (error) return error;
    hardware->mask = asm_expand(hardware->mask);
    for (i = 0; i < 4; i++) {
        int io = v[R_PPI + i];
        unsigned bit;
        if (!within(io, 0, 3)) return ioy_errors[i];
        if (!(hardware->mask & MODULE(modules[i]))) continue;
        bit = 1u << io;
        if (occupied & bit) return conflicts[i];
        occupied |= bit;
    }
    return NULL;
}

const char *task_validate(const TaskSpec *spec)
{
    TaskHardware hardware;
    return setup_hardware(spec, &hardware);
}

void task_config(const Project *project, AsmConfig *config)
{
    config->mask = project->mask;
    memcpy(config->io, project->io, sizeof(config->io));
    config->ppi = project->ppi;
    config->irq = project->irq;
    config->pic_eoi = project->pic_eoi;
    config->name = project->preset >= 0 && project->preset < 13 ?
        asm_presets[project->preset].id : "CUSTOM";
    config->main = project->code[0];
    config->data = project->code[1];
    config->init = project->code[2];
}

static int editor_text(char *out, const char *in, const char *prefix)
{
    size_t pos = 0;
    unsigned characters = 0;
    unsigned char byte;
    if (prefix) {
        size_t length = strlen(prefix);
        const char *p;
        for (p = prefix; *p; p++)
            if (((unsigned char)*p & 0xC0u) != 0x80u) characters++;
        memcpy(out, prefix, length);
        pos = length;
    }
    while (*in) {
        byte = (unsigned char)*in++;
        if (byte == '\r' || byte == '\n') {
            if (byte == '\r' && *in == '\n') in++;
            if (pos > EDIT_CAP - 3u) return 0;
            out[pos++] = '\r';
            out[pos++] = '\n';
            characters += 2;
        } else {
            if (pos >= EDIT_CAP - 1u) return 0;
            out[pos++] = (char)byte;
            if ((byte & 0xC0u) != 0x80u) characters += (byte < 0xF0u) ? 1u : 2u;
        }
        if (characters >= PROJECT_EDITOR_CAP) return 0;
    }
    out[pos] = 0;
    return 1;
}

const char *task_build(const TaskSpec *spec, Project *out)
{
    TaskHardware hardware;
    Project *draft;
    AsmConfig cfg;
    char *scratch;
    const char *error;
    int kind, i;
    if (!out) return "缺少生成目标。";
    error = setup_hardware(spec, &hardware);
    if (error) return error;
    draft = (Project *)calloc(1, sizeof(*draft));
    scratch = (char *)malloc(EDIT_CAP);
    if (!draft || !scratch) {
        free(draft);
        free(scratch);
        return "可用内存不足。";
    }
    draft->preset = hardware.preset;
    draft->mask = hardware.mask;
    draft->ppi = hardware.ppi;
    draft->irq = hardware.irq;
    draft->wire = hardware.wire;
    for (i = 0; i < 4; i++) draft->io[i] = spec->v[R_PPI + i];
    kind = spec->v[R_KIND];
    if (is_timer(kind)) error = task_timer(spec, draft);
    else if (kind <= TASK_SCROLL) error = task_digital(spec, draft);
    else error = task_analog(spec, draft);
    for (i = 0; !error && i < 3; i++) {
        if (!editor_text(scratch, draft->code[i], i == 0 ? TASK_GENERATED_MARKER "\r\n" : NULL))
            error = "生成的代码超出编辑区容量。";
        else strcpy(draft->code[i], scratch);
    }
    if (!error) {
        task_config(draft, &cfg);
        error = check_calls(&cfg);
        if (!error) error = wire_build(&cfg, &draft->wire, scratch, EDIT_CAP);
        if (!error) *out = *draft;
    }
    free(scratch);
    free(draft);
    return error;
}
