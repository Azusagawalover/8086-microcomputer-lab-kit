#include "labguide.h"
#include "peer_presets.h"
#include "parameters.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum {
    SWITCH_LED, PULSE_LED, PERIOD_LED, FIXED_DISPLAY, KEY_DISPLAY,
    COUNT_DOWN, COUNT_UP, ADC_DELAY, ADC_POLL, ADC_IRQ, DAC_WAVE,
    SRAM_WORD, ADC_DISPLAY, PRESET_COUNT
};

#define BIT(n) (1u << (n))
#define TIMERS (BIT(COUNT_DOWN) | BIT(COUNT_UP))
#define DIGITS (BIT(FIXED_DISPLAY) | BIT(KEY_DISPLAY) | TIMERS | BIT(ADC_DISPLAY))
#define LEDS (BIT(SWITCH_LED) | BIT(PULSE_LED) | BIT(PERIOD_LED) | BIT(ADC_DELAY) | BIT(ADC_POLL) | BIT(ADC_IRQ))
#define ADC_LED (BIT(ADC_DELAY) | BIT(ADC_POLL) | BIT(ADC_IRQ))
#define ADC_ALL (ADC_LED | BIT(ADC_DISPLAY))

typedef struct {
    unsigned matches;
    unsigned adjacent;
    int score;
    const char *words[9];
} Concept;

static const Concept concepts[] = {
    { BIT(SWITCH_LED), 0, 12, {"拨码", "拨动", "拨开关", "开关", "电平输入"} },
    { BIT(SRAM_WORD), 0, 12, {"SRAM", "内存", "存储器", "读回", "读写", "写入16"} },
    { BIT(PULSE_LED) | BIT(DAC_WAVE), 0, 9, {"KK1", "KK2", "单脉冲", "人工脉冲"} },
    { BIT(PULSE_LED), BIT(PERIOD_LED), 12, {"流水灯", "流水", "移灯", "移位", "循环移", "亮一盏", "轮流点亮"} },
    { LEDS, 0, 4, {"LED", "发光二极管", "数据灯", "点灯", "亮灯"} },
    { ADC_ALL, 0, 12, {"ADC", "ADC0809", "0809", "A/D", "模数", "采样", "电位器", "实验四", "实验4"} },
    { BIT(ADC_DELAY), ADC_LED, 12, {"延时采样", "延时转换", "软件延时", "延时法", "固定延时"} },
    { BIT(ADC_POLL), BIT(ADC_IRQ) | BIT(ADC_DISPLAY), 12, {"查询", "轮询", "PA7", "等待EOC", "查询法"} },
    { BIT(ADC_IRQ) | BIT(ADC_DISPLAY), BIT(ADC_POLL), 9, {"EOC", "转换结束", "完成中断", "采样中断"} },
    { BIT(DAC_WAVE), 0, 13, {"DAC", "0832", "D/A", "数模", "波形", "示波器"} },
    { BIT(DAC_WAVE), 0, 11, {"锯齿", "方波", "三角波", "阶梯波", "模拟输出"} },
    { BIT(PERIOD_LED) | TIMERS, 0, 13, {"8254", "PIT", "每秒", "定时器", "OUT0", "计时"} },
    { BIT(PERIOD_LED), TIMERS, 12, {"周期中断", "二进制计数", "计数灯", "定时点灯", "方式3", "方式 3"} },
    { BIT(FIXED_DISPLAY), BIT(KEY_DISPLAY), 12, {"固定显示", "学号", "123456", "段码"} },
    { DIGITS, 0, 5, {"数码管", "六位", "6位", "计时显示", "动态刷新", "段选", "位选"} },
    { BIT(KEY_DISPLAY) | TIMERS, BIT(PULSE_LED), 6, {"按键", "矩阵", "键盘", "扫键", "键值", "KEY_READ"} },
    { BIT(KEY_DISPLAY), 0, 12, {"滚动", "右边输入", "最右", "输入数字"} },
    { TIMERS, 0, 13, {"暂停", "继续", "清屏", "复位", "秒表", "MM:SS"} },
    { BIT(COUNT_DOWN), BIT(COUNT_UP), 18, {"倒计时", "倒数", "减计时", "剩余秒", "递减", "还剩"} },
    { BIT(COUNT_UP), BIT(COUNT_DOWN), 18, {"正计时", "计时累加", "从零开始", "从0开始", "正向计时"} },
    { BIT(ADC_DISPLAY), BIT(ADC_IRQ), 9, {"十进制", "采样显示", "显示采样", "采样值显示", "三位读数"} },
    { BIT(PULSE_LED) | BIT(PERIOD_LED) | BIT(ADC_IRQ) | BIT(ADC_DISPLAY) | TIMERS | BIT(DAC_WAVE),
      0, 3, {"8259", "中断", "MIR6", "MIR7", "ISR", "PIC"} },
    { BIT(SWITCH_LED) | BIT(PERIOD_LED) | DIGITS | ADC_LED,
      BIT(PULSE_LED), 2, {"8255", "并行口", "PPI", "PB", "IOY"} },
};

static const char *const hints[PRESET_COUNT] = {
    "MAIN 核对 PPI_READ_PA 与 PPI_WRITE_PB。接线改动先核对 PA 输入、PB 输出。",
    "DATA 的 LED_VALUE 决定起始灯。MAIN 的 ROL 决定移灯方向，用 KK1+ 产生移位事件。",
    "在「快捷参数」设定更新间隔，也可核对 INIT 的 PIT_MODE3 初值。MAIN 用 LED_VALUE 表示累计计数。",
    "编辑 DATA 的 FIXED_SEG。六个字节按从左到右排列，00H 表示空白。",
    "MAIN 的 KEY_READ 决定输入键，MOVE_DIGITS 决定移位方向。修改最后写入 DIGITS 的位置可改变新键落点。",
    "在「快捷参数」设定时长和暂停键。核对 MAIN 的 TIMER_KEYS、TIMER_START、TIMER_DONE 与 TIMER_REFRESH。",
    "在「快捷参数」设定终点和暂停键。核对 MAIN 的 TIMER_KEYS、TIMER_START、TIMER_DONE 与 TIMER_REFRESH。",
    "MAIN 使用 ADC_SAMPLE_DELAY。改变采样频率时核对软件延时与实际转换时间。",
    "MAIN 使用 ADC_SAMPLE_POLL。EOC 接 PA7，核对 8255 的 PA 输入方向和 EOC 低高顺序。",
    "MAIN 的 ADC_WAIT_EVENT 消费完成中断。核对 EOC 的 MIR 路由及 PIC_TAKE 调用。",
    "DATA 的 WAVE_KIND 决定起始波形。MAIN 的 WAVE_HOLD 附近设置各波形采样保持时间。",
    "MAIN 的 WRITE_WORDS 和 READ_WORDS 决定字数与偏移。检查 MEMORY_OK 和 8000:0000 起的内容。",
    "MAIN 的 ADC_WAIT_EVENT 等待完成中断，SEG_SHOW_U8 将采样码转为三位十进制。每轮保留 SEG_REFRESH。",
};

static int upper_ascii(unsigned char ch)
{
    return ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch;
}

static int symbol_char(unsigned char ch)
{
    int upper = upper_ascii(ch);
    return (upper >= 'A' && upper <= 'Z') || (upper >= '0' && upper <= '9') ||
           ch == '_' || ch == '@' || ch == '?' || ch == '$';
}

static int has_phrase(const char *query, const char *phrase)
{
    const char *p;
    size_t length = strlen(phrase);
    size_t i;
    for (p = query; *p; ++p) {
        if (p != query && symbol_char((unsigned char)phrase[0]) &&
            symbol_char((unsigned char)p[-1])) continue;
        for (i = 0; i < length && p[i]; ++i) {
            if (upper_ascii((unsigned char)p[i]) != upper_ascii((unsigned char)phrase[i])) break;
        }
        if (i == length && (!symbol_char((unsigned char)phrase[length - 1]) ||
                            !symbol_char((unsigned char)p[i]))) return 1;
    }
    return 0;
}

int lab_search(const char *query, int ids[13])
{
    int scores[PRESET_COUNT] = {0};
    char short_id[4];
    size_t i, j;
    int preset, best, count = 0;
    if (query == NULL || ids == NULL || !*query) return 0;
    for (i = 0; i < sizeof(concepts) / sizeof(concepts[0]); ++i) {
        const Concept *concept = &concepts[i];
        for (j = 0; j < sizeof(concept->words) / sizeof(concept->words[0]) && concept->words[j]; ++j) {
            if (has_phrase(query, concept->words[j])) break;
        }
        if (j == sizeof(concept->words) / sizeof(concept->words[0]) || !concept->words[j]) continue;
        for (preset = 0; preset < PRESET_COUNT; ++preset) {
            if (concept->matches & BIT(preset)) scores[preset] += concept->score;
            else if (concept->adjacent & BIT(preset)) scores[preset] += 2;
        }
    }
    for (preset = 0; preset < PRESET_COUNT; ++preset) {
        memcpy(short_id, asm_presets[preset].id, 3);
        short_id[3] = '\0';
        if (has_phrase(query, short_id) || has_phrase(query, asm_presets[preset].id)) scores[preset] += 100;
    }
    for (;;) {
        best = -1;
        for (preset = 0; preset < PRESET_COUNT; ++preset) {
            if (scores[preset] > 0 && (best == -1 || scores[preset] > scores[best])) best = preset;
        }
        if (best == -1) return count;
        ids[count++] = best;
        scores[best] = 0;
    }
}

const char *lab_hint(int preset)
{
    if (preset < 0 || preset >= PRESET_COUNT) return "可用部件、操作动作或例程编号检索。";
    return hints[preset];
}

typedef struct {
    char *text;
    size_t capacity;
    size_t length;
    int truncated;
} Guide;

static void report(Guide *guide, const char *fmt, ...)
{
    va_list ap;
    size_t remaining;
    int count;
    if (guide->truncated) return;
    remaining = guide->capacity - guide->length;
    va_start(ap, fmt);
    count = vsnprintf(guide->text + guide->length, remaining, fmt, ap);
    va_end(ap);
    if (count < 0 || (size_t)count >= remaining) {
        guide->text[guide->length] = '\0';
        guide->truncated = 1;
    } else guide->length += (size_t)count;
}

static int horizontal(char c)
{
    return c == ' ' || c == '\t';
}

typedef struct {
    const char *start;
    const char *end;
} Statement;

static Statement next_statement(const char **text)
{
    Statement line;
    const char *p = *text;
    for (;;) {
        while (horizontal(*p)) ++p;
        line.start = p;
        while (*p && *p != ';' && *p != '\r' && *p != '\n') ++p;
        line.end = p;
        while (line.end > line.start && horizontal(line.end[-1])) --line.end;
        while (*p && *p != '\r' && *p != '\n') ++p;
        if (*p == '\r') ++p;
        if (*p == '\n') ++p;
        if (line.start != line.end || !*p) {
            *text = p;
            return line;
        }
    }
}

static int same_statement(Statement a, Statement b)
{
    int word_boundary = 0;
    /* Whitespace may vary around punctuation. Keep boundaries between words. */
    while (a.start != a.end && b.start != b.end) {
        const char *first = a.start;
        const char *second = b.start;
        while (a.start != a.end && horizontal(*a.start)) ++a.start;
        while (b.start != b.end && horizontal(*b.start)) ++b.start;
        if (a.start == a.end || b.start == b.end) break;
        if (word_boundary && symbol_char((unsigned char)*a.start) &&
            ((first == a.start) != (second == b.start))) return 0;
        if (upper_ascii((unsigned char)*a.start) != upper_ascii((unsigned char)*b.start)) return 0;
        word_boundary = symbol_char((unsigned char)*a.start);
        ++a.start;
        ++b.start;
    }
    return a.start == a.end && b.start == b.end;
}

static int same_statements(const char *a, const char *b)
{
    for (;;) {
        Statement left = next_statement(&a);
        Statement right = next_statement(&b);
        if (!same_statement(left, right)) return 0;
        if (left.start == left.end) return 1;
    }
}

static int fixed_digits(const char *data, char display[7])
{
    static const unsigned char digits[16] = {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
        0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71
    };
    static const char label[] = "FIXED_SEG";
    Statement line;
    const char *p, *start, *end;
    unsigned value, base, digit;
    int i, j, known = 1;
    line = next_statement(&data);
    if (line.end - line.start <= (int)strlen(label)) return 0;
    for (i = 0; label[i]; ++i) {
        if (upper_ascii((unsigned char)line.start[i]) != label[i]) return 0;
    }
    p = line.start + i;
    if (!horizontal(*p)) return 0;
    while (p < line.end && horizontal(*p)) ++p;
    if (line.end - p < 3 || upper_ascii((unsigned char)p[0]) != 'D' ||
        upper_ascii((unsigned char)p[1]) != 'B' || !horizontal(p[2])) return 0;
    p += 2;
    for (i = 0; i < 6; ++i) {
        while (p < line.end && horizontal(*p)) ++p;
        start = p;
        while (p < line.end && symbol_char((unsigned char)*p)) ++p;
        end = p;
        if (start == end || *start < '0' || *start > '9') return 0;
        base = 10;
        if (upper_ascii((unsigned char)end[-1]) == 'H') {
            --end;
            base = 16;
        }
        if (start == end) return 0;
        value = 0;
        for (; start < end; ++start) {
            digit = (unsigned)upper_ascii((unsigned char)*start);
            if (digit >= '0' && digit <= '9') digit -= '0';
            else if (digit >= 'A' && digit <= 'F') digit -= 'A' - 10;
            else return 0;
            if (digit >= base) return 0;
            value = value * base + digit;
            if (value > 255u) return 0;
        }
        display[i] = '?';
        if (value == 0) display[i] = ' ';
        else {
            for (j = 0; j < 16 && digits[j] != value; ++j) {}
            if (j < 16) display[i] = "0123456789ABCDEF"[j];
            else known = 0;
        }
        while (p < line.end && horizontal(*p)) ++p;
        if (i < 5 && (p == line.end || *p++ != ',')) return 0;
    }
    if (p != line.end) return 0;
    line = next_statement(&data);
    if (line.start != line.end) return 0;
    display[known ? 6 : 0] = '\0';
    return 1;
}

typedef struct {
    const char *signal;
    int route;
    int irq;
    unsigned seconds;
    int pause_key;
    unsigned interval_ms;
    char fixed_display[7];
} Example;

static Example example_for(const Project *project)
{
    Example example;
    memset(&example, 0, sizeof(example));
    if (project->preset == PULSE_LED || project->preset == DAC_WAVE) {
        example.signal = "KK1+";
        example.route = project->wire.kk1_irq;
        example.irq = 7;
    } else if (project->preset == PERIOD_LED || project->preset == COUNT_DOWN || project->preset == COUNT_UP) {
        example.signal = "8254 OUT0";
        example.route = project->wire.pit_irq;
        example.irq = 6;
    } else if (project->preset == ADC_IRQ || project->preset == ADC_DISPLAY) {
        example.signal = "ADC EOC";
        example.route = project->wire.adc_irq;
        example.irq = 6;
    }
    return example;
}

static int matches_example(const Project *project, const AsmConfig *original, Example *example)
{
    char main[4096], data[4096], init[4096], needle[20];
    char *p;
    if (strlen(original->main) >= sizeof(main) || strlen(original->data) >= sizeof(data) ||
        strlen(original->init) >= sizeof(init)) return 0;
    if ((asm_expand(project->mask) & original->mask) != original->mask) return 0;
    strcpy(main, original->main);
    strcpy(data, original->data);
    strcpy(init, original->init);
    if (project->preset == PERIOD_LED || project->preset == COUNT_DOWN || project->preset == COUNT_UP) {
        if (params_read(project->preset, project->code[1], project->code[2], project->code[0],
                        &example->seconds, &example->pause_key, &example->interval_ms)) return 0;
        if (params_apply(project->preset, example->seconds, example->pause_key,
                         example->interval_ms, data, init, main, sizeof(data))) return 0;
    }
    if (project->preset == FIXED_DISPLAY) {
        if (!fixed_digits(project->code[1], example->fixed_display)) return 0;
    } else if (!same_statements(project->code[1], data)) return 0;
    if (!same_statements(project->code[2], init)) return 0;
    if (same_statements(project->code[0], main)) return 1;
    if (!example->signal || (example->route != 6 && example->route != 7) ||
        example->route == example->irq) return 0;
    sprintf(needle, "CALL PIC_TAKE%d", example->irq);
    for (p = strstr(main, needle); p; p = strstr(p + 1, needle)) {
        p[strlen(needle) - 1] = (char)('0' + example->route);
    }
    if (!same_statements(project->code[0], main)) return 0;
    example->irq = example->route;
    return 1;
}

static void describe_hardware(Guide *guide, const Project *project, unsigned mask)
{
    static const int modules[4] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *const devices[4] = {"8255", "8254", "ADC0809", "DAC"};
    static const char *const clocks[3] = {"板载 18.432 kHz", "KK1+ 单脉冲", "KK2+ 单脉冲"};
    static const char *const signals[4] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    int routes[4];
    size_t index;
    routes[0] = mask & BIT(M_PIT) ? project->wire.pit_irq : 0;
    routes[1] = mask & BIT(M_ADC) ? project->wire.adc_irq : 0;
    routes[2] = project->wire.kk1_irq;
    routes[3] = project->wire.kk2_irq;
    report(guide, "\n上电前核对当前工程\n");
    for (index = 0; index < 4; ++index) {
        int io = project->io[index];
        if (!(mask & BIT(modules[index]))) continue;
        if (io >= 0 && io <= 3) report(guide, "・%s CS 接 IOY%d，基址 %04XH。\n",
                                       devices[index], io, (unsigned)(0x600 + 0x40 * io));
    }
    if (mask & BIT(M_PPI)) report(guide, "・8255 控制字 %02XH。\n", (unsigned)project->ppi);
    if ((mask & BIT(M_PIT)) && project->wire.pit_clock >= 0 && project->wire.pit_clock <= 2)
        report(guide, "・8254 CLK0 使用 %s。\n", clocks[project->wire.pit_clock]);
    if (mask & BIT(M_PIC)) {
        report(guide, "・8259 放行的实验中断为 %s%s%s。\n",
               project->irq & 1u ? "MIR6" : "", project->irq == 3u ? "、" : "",
               project->irq & 2u ? "MIR7" : project->irq & 1u ? "" : "无");
        for (index = 0; index < 4; ++index) {
            if (routes[index] == 6 || routes[index] == 7)
                report(guide, "・%s 接 MIR%d。\n", signals[index], routes[index]);
        }
    }
    if (mask & BIT(M_ADC_POLL)) report(guide, "・ADC EOC 接 8255 PA7，PA 为输入。\n");
    if (mask & BIT(M_SEG)) report(guide, "・PA0～PA5 接位选，PB0～PB7 接段选。\n");
    if (mask & BIT(M_KEY)) report(guide, "・核对键盘 Y1～Y4 与 PC0～PC3，列信号和数码管位选共用。\n");
    if (mask & BIT(M_SRAM)) report(guide, "・SRAM CS 接 MY0。\n");
    if (!mask) report(guide, "・当前未选外接模块。\n");
}

static void timer_steps(Guide *guide, const Project *project, const Example *example)
{
    unsigned minutes = example->seconds / 60;
    unsigned seconds = example->seconds % 60;
    int down = project->preset == COUNT_DOWN;
    char pause = "0123456789ABCDEF"[example->pause_key];
    report(guide, "1. 运行后数码管暂时熄灭。按 A，显示 %02u:%02u 并开始%s计时。\n",
           down ? minutes : 0u, down ? seconds : 0u, down ? "倒" : "正");
    if (project->wire.pit_clock == 0) {
        report(guide, "2. 板载 18.432 kHz 配 4800H，约每秒%s一秒。\n", down ? "减" : "加");
    } else {
        report(guide, "2. 当前 CLK0 使用单脉冲，须累计输入脉冲才到计数终点。验收每秒更新时，CLK0 接板载 18.432 kHz。\n");
    }
    report(guide, "3. 运行中按 %c 暂停并保持数字，等两拍确认数字不变。再次按 %c 应从原值继续。\n", pause, pause);
    report(guide, "4. 自然到时保持 %02u:%02u。按 C 熄灭显示，再按 A 从初值重开。\n",
           down ? 0u : minutes, down ? 0u : seconds);
}

static void known_steps(Guide *guide, const Project *project, const Example *example)
{
    static const char *const steps[PRESET_COUNT] = {
        "1. 分别拨动 K0、K7，D0、D7 应各自跟随。\n2. 留一只开关不动，其对应灯应保持原状态。\n",
        "1. 运行后 D0 点亮。给 KK1+ 一个完整脉冲，亮位移动一位。\n2. 连续测试至 D7，再打一拍应回到 D0。\n",
        NULL,
        NULL,
        "1. 显示起始为空，从键盘依次按 1、2、A、F，最新键出现在最右。\n2. 按满六位后再按一键，最左一位被移出。长按一次只新增一个键。\n",
        NULL,
        NULL,
        "1. 慢慢转动 ADJ，在 LED 上观察采样码变化。\n2. 停在某位置观察数值是否大致稳定。读数异常时先核对 ADC 时钟和软件延时。\n",
        "1. 慢慢转动 ADJ，观察 LED 是否跟随采样码变化。\n2. LED 无响应时检查 EOC、PA7 与 8255 的 PA 输入方向。\n",
        "1. 慢慢转动 ADJ，观察 LED 是否跟随采样码变化。\n2. LED 卡住时检查转换之后 EOC 的上升沿和 MIR 路由。\n",
        "1. 在 DAC OUT 观察起始锯齿波。\n2. 每给 KK1+ 一个完整脉冲，依次为方波、三角波、阶梯波，再回到锯齿波。\n",
        "1. 运行至 INT 3。观察 8000:0000 起的 32 字节，依次为 00 00、01 00，直到 0F 00。\n2. 核对 MEMORY_OK 为 1。若为 0，查 MY0 和实际字偏移。\n",
        "1. 运行后数码管左三位显示 000～255 内的三位采样码，末三位空白。\n2. 慢转 ADJ，确认显示随采样值变化且各位仍持续刷新。\n",
    };
    if (project->preset == COUNT_DOWN || project->preset == COUNT_UP) {
        timer_steps(guide, project, example);
    } else if (project->preset == PERIOD_LED) {
        report(guide, "1. 运行后 LED 初始显示 00H，随后依次为 01H、02H，核对一次中断增加一次。\n");
        if (project->wire.pit_clock == 0)
            report(guide, "2. 板载时钟下两次更新约间隔 %u ms，计到 FFH 后回到 00H。\n", example->interval_ms);
        else report(guide, "2. CLK0 使用单脉冲，每累计到计数初值才更新。验收毫秒间隔时，CLK0 接板载时钟。\n");
    } else if (project->preset == FIXED_DISPLAY) {
        if (*example->fixed_display) report(guide, "1. 运行后从左到右连续显示「%s」，空格对应熄灭位。\n",
                                           example->fixed_display);
        else report(guide, "1. 对照 FIXED_SEG 六个段码，逐位检查实际点亮的段。\n");
        report(guide, "2. 若有错位、缺段或明显闪烁，检查 PA 位选和 PB 段选。\n");
    } else report(guide, "%s", steps[project->preset]);
}

static void troubleshooting(Guide *guide, unsigned mask, int known, int preset)
{
    report(guide, "\n现象不符时\n");
    if (mask & BIT(M_PPI)) report(guide, "・从 8255 CS、IOY 和端口方向查起，再测实际输入和输出。\n");
    if (mask & BIT(M_KEY)) report(guide, "・按键无响应时先核对列扫描和 PC0～PC3 的行输入，随后检查 KEY_READ。\n");
    if (mask & BIT(M_PIT)) report(guide, "・计数不走时依次查 CLK0、GATE0、8254 片选及 OUT0。读取 OUT0 时还需核对 RD。\n");
    if (mask & BIT(M_PIC)) report(guide, "・OUT0 或 EOC 已变化但程序未更新时，核对 MIR 路由、放行位和 MAIN 消费的 PIC_TAKE 入口。\n");
    if (mask & BIT(M_SEG)) report(guide, "・显示无变化时看 DIGITS 缓冲是否更新，再检查主循环是否持续 SEG_REFRESH。\n");
    if (mask & BIT(M_ADC)) report(guide, "・采样值固定时检查输入通道、ADJ、ADC CLK、CS 和读写时序，再查等待转换的逻辑。\n");
    if (mask & BIT(M_DAC)) report(guide, "・无输出或波形异常时检查 DAC CS、样点输出和示波器接法。\n");
    if ((mask & BIT(M_SRAM)) && (!known || preset != SRAM_WORD))
        report(guide, "・存储读写不一致时检查 MY0、总线与字节／字访问偏移。\n");
    if (!mask) report(guide, "・先核对程序入口、段寄存器和题目中的输入条件。\n");
}

static const char *lab_acceptance_parts(Guide *guide, const Project *project,
                                         const AsmConfig *cfg)
{
    char wiring[16000u + PART_WIRE_CAP];
    const char *error = parts_wiring(&project->parts, cfg, &project->wire, wiring, sizeof(wiring));
    report(guide, "上箱验收 · %s\n", cfg->name);
    if (error) report(guide, "・部件配置待修正：%s\n", error);
    else {
        report(guide, "断电后按当前部件配置接线，再在 TDX 编译、链接和运行。\n\n%s\n", wiring);
        report(guide, "按当前部件模式验收\n");
        report(guide, "1. 记录所选模式的初始输出，再逐项验证按键、脉冲、定时或采样触发。\n");
        report(guide, "2. 核对配置的通道、信号路由和预期输出，再测试重复与临界条件。\n");
    }
    return guide->truncated ? "验收输出缓冲区不足。" : NULL;
}

const char *lab_acceptance(const Project *project, char *out, size_t capacity)
{
    Guide guide;
    AsmConfig cfg;
    Example example;
    const PeerPreset *peer;
    char wiring[16384];
    const char *error;
    unsigned mask;
    int known, ready = 1;
    if (!out || capacity == 0) return "验收输出缓冲区不足。";
    out[0] = '\0';
    if (!project || project->preset < 0 || project->preset >= PEER_PRESET_LIMIT) return "工程无效。";
    guide.text = out;
    guide.capacity = capacity;
    guide.length = 0;
    guide.truncated = 0;
    peer = peer_preset_at(project->preset);
    if (peer) {
        report(&guide, "上箱验收 · %s\n", peer->title);
        report(&guide, "按原例程接线和操作。手改完整 ASM 后，按实际源码复核。\n\n%s", peer->wiring);
        return guide.truncated ? "验收输出缓冲区不足。" : NULL;
    }
    mask = asm_expand(project->mask);
    memset(&cfg, 0, sizeof(cfg));
    cfg.mask = project->mask;
    memcpy(cfg.io, project->io, sizeof(cfg.io));
    cfg.ppi = project->ppi;
    cfg.irq = project->irq;
    cfg.pic_eoi = project->pic_eoi;
    cfg.name = project->preset < PRESET_COUNT ? asm_presets[project->preset].id : "CUSTOM";
    cfg.main = project->code[0];
    cfg.data = project->code[1];
    cfg.init = project->code[2];
    if (parts_active(&project->parts) ||
        (project->preset == PRESET_COUNT && !project->task.active && !project->combo.active &&
         parts_manual_dac_active(&project->parts, cfg.name, cfg.mask)))
        return lab_acceptance_parts(&guide, project, &cfg);
    example = example_for(project);
    known = project->preset < PRESET_COUNT &&
            matches_example(project, &asm_presets[project->preset].cfg, &example);

    report(&guide, "上箱验收 · %s\n", cfg.name);
    report(&guide, "断电接线，在 TDX 编译、链接并加载后运行。以下现象由工程内容推导，现场记录实际结果。\n");
    describe_hardware(&guide, project, mask);
    error = wire_build(&cfg, &project->wire, wiring, sizeof(wiring));
    if (error) {
        report(&guide, "・接线配置待修正：%s\n", error);
        ready = 0;
    }
    error = check_calls(&cfg);
    if (error) {
        report(&guide, "・代码调用待修正：%s\n", error);
        ready = 0;
    }
    if (known && example.signal && example.route != example.irq) {
        report(&guide, "・程序读取 MIR%d 事件。请让 %s 的实际中断来源与程序一致。\n", example.irq, example.signal);
        ready = 0;
    }
    if (known && project->preset == SWITCH_LED && project->ppi != 0x90) {
        report(&guide, "・拨码开关需 PA 输入，核对 8255 控制字 90H。\n");
        ready = 0;
    }

    if (known) {
        report(&guide, "\n%s\n", ready ? "操作和预期现象" : "改正以上项目后再验收");
        known_steps(&guide, project, &example);
    } else {
        report(&guide, "\n按当前程序验收\n");
        report(&guide, "1. MAIN、USER DATA 或 USER INIT 已自定义，先从实际代码记录初始输出及触发条件。\n");
        report(&guide, "2. 一次只操作一种输入，核对其处理入口和输出。再测试重复、无输入和边界值。\n");
    }
    troubleshooting(&guide, mask, known, project->preset);
    if (guide.truncated) return "验收输出缓冲区不足。";
    return NULL;
}
