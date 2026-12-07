#include "comboparse.h"
#include "comboadcband.h"
#include "comboadcbatch.h"
#include "combokeysequence.h"
#include "combomodes.h"
#include "comboarith.h"
#include "combocompare.h"
#include "combodacprompt.h"
#include "combodelays.h"
#include "combodisplayforms.h"
#include "comboexternal.h"
#include "combogestures.h"
#include "comboperiodic.h"
#include "comboruntimestate.h"
#include "combosequence.h"
#include "combosramrecords.h"
#include "task_rules.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char text[TASK_TEXT_CAP];
    unsigned original[TASK_TEXT_CAP + 1];
    const char *input;
} Normal;

typedef struct {
    const char *p, *end;
    const ComboNames *names;
} Phrase;

typedef struct {
    ComboSpec draft;
    ComboRule current;
    int have_event, event_used, guard_grouped, guard_invalid;
    const char *unused;
    const char *group_start, *trailing_guard, *guard_clause;
    int group_rows, guard_action_first;
    const char *sentence_start;
    int sentence_rows;
    const char *rule_anchor[COMBO_LIMIT];
    unsigned configured;
    int external_source, external_count;
    ComboNames names;
    unsigned attached_ranges;
    const char *attached_range[COMBO_LIMIT];
    int attached_valid[COMBO_LIMIT];
    int partial, overflow, notes_full;
    char *notes;
    size_t cap, used;
    ComboParseTrace *trace;
    ComboSourceSpan event_source, guard_source;
    Normal norm;
} Proposal;

static int digit(char c) { return c >= '0' && c <= '9'; }
static int spaces(char c) { return c == ' ' || c == '\t'; }
static int separator(char c) { return c == ',' || c == ';' || c == '\n' || c == '\r' || c == '!' || c == '?'; }

static unsigned rune(const unsigned char *bytes, unsigned *n) {
    unsigned c = bytes[0], i, min;
    *n = 1;
    if (c < 0x80u) return c;
    if (c >= 0xC2u && c < 0xE0u) { *n = 2; c &= 31u; min = 0x80u; }
    else if (c >= 0xE0u && c < 0xF0u) { *n = 3; c &= 15u; min = 0x800u; }
    else if (c >= 0xF0u && c < 0xF5u) { *n = 4; c &= 7u; min = 0x10000u; }
    else return 0xFFFFFFFFu;
    for (i = 1; i < *n; ++i) {
        if ((bytes[i] & 0xC0u) != 0x80u) return 0xFFFFFFFFu;
        c = (c << 6) | (bytes[i] & 63u);
    }
    if (c < min || c > 0x10FFFFu || (c >= 0xD800u && c <= 0xDFFFu)) return 0xFFFFFFFFu;
    return c;
}

static void markdown_cell(char *start, char *end) {
    char *p = start, *close;
    size_t width;
    while (p < end) {
        if (*p == '\\' && end - p >= 2) { p += 2; continue; }
        if (*p == '`') width = 1;
        else if (end - p >= 2 && p[0] == '*' && p[1] == '*') width = 2;
        else { ++p; continue; }

        close = p + width;
        while ((size_t)(end - close) >= width && memcmp(close, p, width)) ++close;
        if ((size_t)(end - close) >= width && close > p + width) {
            memset(p, ' ', width);
            memset(close, ' ', width);
            /* A code span is literal Markdown, but bold text may contain code. */
            if (width == 1) p = close;
        }
        p += width;
    }
}

static void markdown_table_line(char *start, char *end) {
    char *p;
    unsigned dashes = 0;
    while (start < end && spaces(*start)) ++start;
    while (end > start && spaces(end[-1])) --end;
    if (end - start < 2 || *start != '|' || end[-1] != '|') return;
    ++start;
    --end;
    if (memchr(start, '|', (size_t)(end - start))) return;

    start[-1] = *end = ' ';
    for (p = start; p < end && (spaces(*p) || *p == '-' || *p == ':'); ++p)
        if (*p == '-') ++dashes;
    if (p == end && dashes >= 3) memset(start, ' ', (size_t)(end - start));
    else markdown_cell(start, end);
}

static int normalize(Normal *n, const char *source) {
    unsigned in = 0, out = 0, c, len, i;
    size_t length;
    char *line, *end;
    if (!source || (length = strlen(source)) >= TASK_TEXT_CAP) return 0;
    n->input = source;
    /* Replace structural Markdown with spaces so selection still uses the pasted bytes. */
    memcpy(n->text, source, length + 1);
    for (line = n->text; *line; line = end) {
        end = line + strcspn(line, "\r\n");
        markdown_table_line(line, end);
        while (*end == '\r' || *end == '\n') ++end;
    }
    while (source[in]) {
        c = rune((const unsigned char *)n->text + in, &len);
        if (c == 0xFFFFFFFFu) return 0;
        if (c >= 0xFF01u && c <= 0xFF5Eu) c -= 0xFEE0u;
        else if (c == 0x3000u || c == 0x00A0u) c = ' ';
        else if (c == 0x3002u) c = ';';
        else if (c == 0x201Cu || c == 0x201Du || c == 0x2018u || c == 0x2019u) c = '"';
        if (c < 128u) {
            if ('a' <= c && c <= 'z') c -= 'a' - 'A';
            n->original[out] = in;
            n->text[out++] = (char)c;
        } else for (i = 0; i < len; ++i) {
            n->original[out] = in + i;
            n->text[out++] = source[in + i];
        }
        in += len;
    }
    n->original[out] = in;
    n->text[out] = '\0';
    return 1;
}

static void trim(Phrase *f) {
    while (f->p < f->end && spaces(*f->p)) ++f->p;
}

static int take(Phrase *f, const char *word) {
    size_t n = strlen(word);
    if ((size_t)(f->end - f->p) < n || memcmp(f->p, word, n)) return 0;
    f->p += n;
    trim(f);
    return 1;
}

static int any(Phrase *f, const char *const *words) {
    while (*words) if (take(f, *words++)) return 1;
    return 0;
}

static int resolved_name(Phrase *f, int kind, int *target) {
    Phrase q = *f;
    const ComboNameBinding *binding;
    size_t used;
    int quoted;
    if (!q.names || !q.names->count) return 0;
    quoted = take(&q, "\"");
    if (combo_name_prefix(q.names, kind, q.p, (size_t)(q.end - q.p), &binding, &used) != COMBO_NAME_OK)
        return 0;
    q.p += used;
    trim(&q);
    if (quoted && !take(&q, "\"")) return 0;
    *target = binding->target;
    *f = q;
    return 1;
}

static int key_value(char c) {
    if (digit(c)) return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int zh_digit(unsigned c) {
    switch (c) {
    case 0x96F6: case 0x3007: return 0;
    case 0x4E00: return 1;
    case 0x4E8C: case 0x4E24: return 2;
    case 0x4E09: return 3;
    case 0x56DB: return 4;
    case 0x4E94: return 5;
    case 0x516D: return 6;
    case 0x4E03: return 7;
    case 0x516B: return 8;
    case 0x4E5D: return 9;
    }
    return -1;
}

static int decimal(Phrase *f, int *value, int *width) {
    const char *p = f->p, *start = p;
    int n = 0, sub = 0, last_unit = 10000, unit, d, count = 0;
    unsigned c, len;
    if (p < f->end && digit(*p)) {
        while (p < f->end && digit(*p)) {
            d = *p++ - '0';
            if (n > (INT_MAX - d) / 10) return 0;
            n = n * 10 + d;
        }
        count = (int)(p - start);
    } else {
        while (p < f->end) {
            c = rune((const unsigned char *)p, &len);
            d = zh_digit(c);
            if (d >= 0) {
                if (n > 9999) return 0;
                n = n * 10 + d;
                ++count;
            } else {
                if (c == 0x5341u) unit = 10;
                else if (c == 0x767Eu) unit = 100;
                else if (c == 0x5343u) unit = 1000;
                else break;
                if (unit >= last_unit || n > 9) return 0;
                sub += (n ? n : 1) * unit;
                last_unit = unit;
                n = 0;
            }
            p += len;
        }
    }
    if (p == start) return 0;
    f->p = p;
    trim(f);
    *value = n + sub;
    if (width) *width = last_unit < 10000 ? 0 : count;
    return 1;
}

static int display_digits(Phrase *f, int *value, int *width) {
    Phrase q = *f;
    int quoted = take(&q, "\""), number, count;
    if (!decimal(&q, &number, &count) || count < 1 || count > 6 ||
        (quoted && !take(&q, "\""))) return 0;
    *value = number;
    *width = count;
    *f = q;
    return 1;
}

static int display_hex_digits(Phrase *f, int explicitly_hex, int *value, int *width) {
    Phrase q = *f;
    int quoted = take(&q, "\""), prefix = take(&q, "0X");
    const char *start = q.p;
    int count = 0, digit_value, hex_letter = 0, number = 0, suffix;
    while (q.p < q.end && (digit_value = key_value(*q.p)) >= 0) {
        if (++count > 6) return 0;
        number = number * 16 + digit_value;
        if (digit_value >= 10) hex_letter = 1;
        ++q.p;
    }
    trim(&q);
    suffix = take(&q, "H");
    if (!count || (quoted && !take(&q, "\""))) return 0;
    /* Bare ADC denotes the sampled source. Quotes and numeric markers permit its glyphs. */
    if (!explicitly_hex && !prefix && !suffix &&
        (!hex_letter || (!quoted && count == 3 && !memcmp(start, "ADC", 3)))) return 0;
    *value = number;
    *width = count;
    *f = q;
    return 1;
}

static int number(Phrase *f, int *value) {
    Phrase q = *f;
    int prefix = take(&q, "0X"), d, n = 0, count = 0;
    while (q.p < q.end && (d = key_value(*q.p)) >= 0) {
        if (n > (INT_MAX - d) / 16) return 0;
        n = n * 16 + d;
        ++q.p;
        ++count;
    }
    if (count && (take(&q, "H") || prefix)) {
        trim(&q);
        *f = q; *value = n;
        return 1;
    }
    return !prefix && decimal(f, value, NULL);
}

static int time_ms(Phrase *f, int *value, int implied_one) {
    Phrase q = *f;
    int whole, fraction = 0, scale = 1, unit, fraction_ms, divisor, rest, saved, result;
    if (take(&q, "半秒")) {
        *value = 500; *f = q;
        return 1;
    }
    if (!decimal(&q, &whole, NULL)) {
        if (implied_one && take(&q, "秒")) { *value = 1000; *f = q; return 1; }
        if (q.p == q.end || *q.p != '.' || q.p + 1 == q.end || !digit(q.p[1])) return 0;
        whole = 0;
    }
    if (take(&q, ".")) {
        if (q.p == q.end || !digit(*q.p)) return 0;
        while (q.p < q.end && digit(*q.p)) {
            /* Integral milliseconds in the supported units need at most five significant fractional places. */
            if (scale < 100000) { scale *= 10; fraction = fraction * 10 + *q.p - '0'; }
            else if (*q.p != '0') return 0;
            ++q.p;
        }
        trim(&q);
    }
    if (take(&q, "毫秒") || take(&q, "MS")) unit = 1;
    else if (take(&q, "秒钟") || take(&q, "秒") || take(&q, "S")) unit = 1000;
    else if (take(&q, "分钟")) unit = 60000;
    else return 0;
    divisor = unit;
    rest = scale;
    while (rest) { saved = divisor % rest; divisor = rest; rest = saved; }
    scale /= divisor;
    if (fraction % scale) return 0;
    fraction_ms = (fraction / scale) * (unit / divisor);
    if (whole > (INT_MAX - fraction_ms) / unit) return 0;
    result = whole * unit + fraction_ms;
    if (!result) return 0;
    *f = q; *value = result;
    return 1;
}

static int key_event(Phrase *f, int *value) {
    Phrase q = *f;
    int asked = take(&q, "按下") || take(&q, "按") || take(&q, "单击");
    Phrase name = q;
    int quote, k;
    if (resolved_name(&name, COMBO_NAME_KEY, &k)) {
        static const char suffix[] = "键";
        const char *stop = name.p;
        while (stop > q.p && (spaces(stop[-1]) || stop[-1] == '"')) --stop;
        if (asked || take(&name, suffix) ||
            ((size_t)(stop - q.p) >= sizeof(suffix)-1 && !memcmp(stop - (sizeof(suffix)-1), suffix, sizeof(suffix)-1))) {
            take(&name, suffix);
            *value = k;
            *f = name;
            return 1;
        }
    }
    quote = take(&q, "\"");
    if (q.p == q.end || (k = key_value(*q.p)) < 0) return 0;
    ++q.p;
    trim(&q);
    if (quote && !take(&q, "\"")) return 0;
    if (!take(&q, "键") && (!asked || (q.p < q.end && ((unsigned char)*q.p < 128u)) ||
                           take(&q, "个") || take(&q, "次") || take(&q, "号"))) return 0;
    *f = q; *value = k;
    return 1;
}

static int kk_source(Phrase *f) {
    Phrase q = *f;
    int selected;
    if (take(&q, "KK1+") || take(&q, "KK1")) selected = 1;
    else if (take(&q, "KK2+") || take(&q, "KK2")) selected = 2;
    else return 0;
    if (q.p < q.end && digit(*q.p)) return 0;
    *f = q;
    return selected;
}

static int pulse_event(Phrase *f, int *which) {
    Phrase q = *f;
    int source;
    if (!take(&q, "每个") && !take(&q, "每次") && !take(&q, "按下")) take(&q, "按");
    source = kk_source(&q);
    if (!source) return 0;
    if (!take(&q, "单脉冲后") && !take(&q, "触发后") && !take(&q, "脉冲后") &&
        !take(&q, "来脉冲时") && !take(&q, "触发") && !take(&q, "单脉冲"))
        take(&q, "脉冲");
    *which = source == 1 ? CE_KK1 : CE_KK2;
    *f = q;
    return 1;
}

static const char *const delay_names[] = {"单次延时槽", "单次延时", "一次性延时", "延时槽", "延时", NULL};

static int delay_slot(Phrase *f, int *slot) {
    Phrase q = *f;
    int ordinal, selected = 1;
    if (!any(&q, delay_names)) return 0;
    ordinal = take(&q, "第");
    if (decimal(&q, &selected, NULL)) take(&q, "号");
    else if (ordinal) return 0;
    if (selected < 1 || (unsigned)selected > COMBO_DELAY_SLOTS) return 0;
    *slot = selected;
    *f = q;
    return 1;
}

static int delay_done(Phrase *f, int *slot) {
    static const char *const endings[] = {"到时后", "结束后", "到点后", "到时", "结束", NULL};
    Phrase q = *f;
    int selected;
    if (!delay_slot(&q, &selected) || !any(&q, endings)) return 0;
    *slot = selected;
    *f = q;
    return 1;
}

static const char *const periodic_names[] = {"周期任务槽", "周期任务", "周期槽", NULL};
static const char *const periodic_start[] = {"重新启动", "重新开始", "重启", "启动", "开始", NULL};
static const char *const periodic_stop[] = {"取消", "停止", "撤销", NULL};
static const char *const periodic_interval[] = {"间隔", "周期", "每隔", "以", NULL};

static int periodic_slot(Phrase *f, int *slot) {
    Phrase q = *f;
    int selected;
    if (!any(&q, periodic_names)) return 0;
    take(&q, "第");
    if (!decimal(&q, &selected, NULL) || selected < 1 || (unsigned)selected > COMBO_PERIODIC_SLOTS)
        return 0;
    take(&q, "号");
    *f = q;
    *slot = selected;
    return 1;
}

static int periodic_due(Phrase *f, int *slot) {
    static const char *const due[] = {"到期之后", "到期后", "到期时", "到期", "到点后", "到点时", "到时后", "到时", NULL};
    Phrase q = *f;
    int selected;
    if (!take(&q, "每当")) take(&q, "每次");
    if (!periodic_slot(&q, &selected)) return 0;
    take(&q, "每次");
    if (!any(&q, due)) return 0;
    *f = q;
    *slot = selected;
    return 1;
}

static int switch_change(Phrase *f, int *mask) {
    Phrase q = *f;
    int n = 255;
    if (take(&q, "开关K") || take(&q, "K")) {
        if (q.p == q.end || *q.p < '0' || *q.p > '7') return 0;
        n = 1 << (*q.p++ - '0');
        trim(&q);
    } else if (take(&q, "开关掩码")) {
        if (!number(&q, &n) || n < 1 || n > 255) return 0;
    } else if (!take(&q, "拨码开关") && !take(&q, "开关")) return 0;
    if (!take(&q, "变化时") && !take(&q, "改变时") && !take(&q, "发生变化后") &&
        !take(&q, "变化后") && !take(&q, "变化")) return 0;
    *mask = n;
    *f = q;
    return 1;
}

static int aux_clock(Phrase *f, int *slot) {
    Phrase q = *f;
    int n;
    if (resolved_name(&q, COMBO_NAME_CLOCK, &n) && n >= 2 && n <= 3) {
        *slot = n;
        *f = q;
        return 1;
    }
    q = *f;
    if (!take(&q, "附加计时器")) take(&q, "计时器");
    if (!take(&q, "T") || !decimal(&q, &n, NULL) || n < 2 || n > 3) return 0;
    take(&q, "计时器");
    *slot = n;
    *f = q;
    return 1;
}

static int named_variable(Phrase *f, int *slot) {
    Phrase q = *f;
    int n;
    if (resolved_name(&q, COMBO_NAME_VARIABLE, &n)) {
        *slot = n;
        *f = q;
        return 1;
    }
    take(&q, "变量");
    if (!take(&q, "V") || !decimal(&q, &n, NULL) || n < 1 || n > COMBO_VAR_LIMIT) return 0;
    *slot = n;
    *f = q;
    return 1;
}

static int aux_clock_done(Phrase *f, int *slot) {
    static const char *const endings[] = {
        "到达终点后", "到达终点时", "计时结束后", "计时到时后",
        "到时后", "结束后", "到达终点", "到时时", "到时", NULL
    };
    Phrase q = *f;
    int n;
    if (!aux_clock(&q, &n) || !any(&q, endings)) return 0;
    *slot = n;
    *f = q;
    return 1;
}

static int named_variable_changed(Phrase *f, int *slot) {
    static const char *const changes[] = {"发生变化后", "改变后", "变化时", "变化后", "变化", NULL};
    Phrase q = *f;
    int n;
    if (!named_variable(&q, &n)) return 0;
    take(&q, "值");
    if (!any(&q, changes)) return 0;
    *slot = n;
    *f = q;
    return 1;
}

static unsigned gesture_kind(int event_kind) {
    switch (event_kind) {
    case CE_KEY_SHORT: return COMBO_GESTURE_SHORT;
    case CE_KEY_LONG: return COMBO_GESTURE_LONG;
    case CE_KEY_REPEAT: return COMBO_GESTURE_REPEAT;
    }
    return 0;
}

static int gesture_key(Phrase *q, int *key) {
    int quoted;
    if (!resolved_name(q, COMBO_NAME_KEY, key)) {
        quoted = take(q, "\"");
        if (q->p == q->end || (*key = key_value(*q->p)) < 0) return 0;
        ++q->p;
        trim(q);
        if (quoted && !take(q, "\"")) return 0;
    }
    take(q, "键");
    return 1;
}

static void gesture_ending(Phrase *q) {
    if (!take(q, "之后") && !take(q, "后")) take(q, "时");
}

/* The leading verb has already committed to gesture syntax. Require both
 * durations for a repeat so a malformed repeat cannot become a long press. */
static int gesture_event(Phrase *q, int *which, int *arg, int short_press) {
    int key, hold_ms = 500, gap_ms = 0;
    if (!gesture_key(q, &key)) return 0;
    *which = short_press ? CE_KEY_SHORT : CE_KEY_LONG;
    if (!short_press) {
        if ((!take(q, "满") && !take(q, "达到")) || !time_ms(q, &hold_ms, 0))
            return 0;
    }
    gesture_ending(q);
    if (take(q, "每隔") || take(q, "每")) {
        if (short_press || !time_ms(q, &gap_ms, 0) || !take(q, "连发")) return 0;
        *which = CE_KEY_REPEAT;
        gesture_ending(q);
    }
    return combo_gesture_pack(gesture_kind(*which), (unsigned)key,
                              (unsigned)hold_ms, (unsigned)gap_ms, arg);
}

#include "comboadcbandparse.inc"

static int event(Phrase *f, ComboRule *r, int external_source) {
    static const char *const startup[] = {"上电时", "上电后", "上电", "启动时", "初始化后", NULL};
    static const char *const periods[] = {"每隔", "每", "周期为", NULL};
    static const char *const relative[] = {
        "计时运行期间", "计时运行时", "计时运行中", "计时运行态", "运行态", "计时未暂停时", NULL
    };
    static const char *const adc_done[] = {
        "ADC转换完成后", "ADC转换完成", "ADC采样完成后", "ADC采样完成",
        "ADC 采样完成后", "ADC 采样完成", "ADC完成后", "ADC完成",
        "采样完成后", "采样完成", "转换完成后", "EOC到来后", NULL
    };
    static const char *const adc_timeout[] = {"ADC转换超时后", "ADC采样超时后", "ADC超时后", "ADC超时时", "ADC采样超时", "ADC超时", "采样超时后", NULL};
    static const char *const timer_done[] = {"倒计时结束后", "计时结束后", "达到计时终点后", "倒计时到零后", "计时到时后", "计时到点后", "计时到时", "到零后", "到时后", "到时", NULL};
    static const char *const sram_done[] = {"SRAM回读完成后", "SRAM回读后", "SRAM校验完成后", "回读完成后", "回读后", NULL};
    static const char *const any_key[] = {"按下任意键", "按任意键", "任意键按下", "任意按键后", NULL};
    static const char *const var_change[] = {"用户变量变化时", "变量值变化时", "变量变化时", "变量改变后", "计数值变化时", NULL};
    static const char *const ext_done[] = {"外部脉冲计数完成后", "外部计数完成后", "外部计数到时后",
        "OUT0中断后", "终点中断后", "终点中断", NULL};
    Phrase q = *f, base;
    int which, arg = 0;
    take(&q, "当");
    base = q;
    if (any(&q, relative) && any(&q, periods) && time_ms(&q, &arg, 1)) {
        which = CE_RUN_PERIOD;
    } else {
        q = base;
        arg = 0;
        if (any(&q, startup)) which = CE_BOOT;
        else if (pulse_event(&q, &which)) {}
        else if (periodic_due(&q, &arg)) which = CE_PERIODIC_SLOT;
        else if (any(&q, periods)) {
            if (!time_ms(&q, &arg, 1)) return 0;
            which = CE_PERIOD;
        } else if (adc_band_event(&q, &arg)) which = CE_ADC_BAND;
        else if (any(&q, adc_done)) which = CE_ADC_DONE;
        else if (any(&q, adc_timeout)) which = CE_ADC_TIMEOUT;
        else if (aux_clock_done(&q, &arg)) which = CE_CLOCK_DONE;
        else if (delay_done(&q, &arg)) which = CE_DELAY_DONE;
        else if (external_source && any(&q, ext_done)) which = CE_EXT_DONE;
        else if (any(&q, timer_done)) which = CE_TIMER_DONE;
        else if (any(&q, sram_done)) which = CE_SRAM_DONE;
        else if (switch_change(&q, &arg)) which = CE_SWITCH_CHANGED;
        else if (named_variable_changed(&q, &arg)) which = CE_VAR_CHANGED;
        else if (any(&q, var_change)) which = CE_VALUE_CHANGED;
        else if (any(&q, any_key)) which = CE_KEY_ANY;
        else if (take(&q, "短按")) {
            if (!gesture_event(&q, &which, &arg, 1)) return 0;
        } else if (take(&q, "长按") || take(&q, "按住")) {
            if (!gesture_event(&q, &which, &arg, 0)) return 0;
        } else if (key_event(&q, &arg)) {
            which = CE_KEY;
            if (!take(&q, "之后") && !take(&q, "后")) take(&q, "时");
        }
        else return 0;
    }
    if ((which == CE_PERIOD || which == CE_RUN_PERIOD) && arg > 65535) return 0;
    *f = q;
    r->event = which;
    r->event_arg = arg;
    return 1;
}

enum Comparison {
    CMP_GE = COMBO_COMPARE_GE, CMP_LT = COMBO_COMPARE_LT, CMP_GT = COMBO_COMPARE_GT,
    CMP_LE = COMBO_COMPARE_LE, CMP_EQ = COMBO_COMPARE_EQ, CMP_NE = COMBO_COMPARE_NE
};

static int comparison(Phrase *f, int *op) {
    static const char *const ge[] = {"大于或等于", "大于等于", "不低于", "不少于", "至少", ">=", "≥", NULL};
    static const char *const lt[] = {"小于", "低于", "少于", "<", NULL};
    static const char *const gt[] = {"大于", "高于", "超过", ">", NULL};
    static const char *const le[] = {"小于或等于", "小于等于", "不高于", "不大于", "至多", "<=", "≤", NULL};
    static const char *const eq[] = {"等于", "为", "==", "=", NULL};
    static const char *const ne[] = {"不等于", "不为", "!=", "<>", "≠", NULL};
    if (any(f, ge)) *op = CMP_GE;
    else if (any(f, le)) *op = CMP_LE;
    else if (any(f, ne)) *op = CMP_NE;
    else if (any(f, lt)) *op = CMP_LT;
    else if (any(f, gt)) *op = CMP_GT;
    else if (any(f, eq)) *op = CMP_EQ;
    else return 0;
    return 1;
}

static int waveform(Phrase *p, int *value);

static const char *const condition_intro[] = {
    "当且仅当", "仅在", "仅当", "只有", "只在", "如果", "当", "若", "在", NULL
};

static int explicit_guard_intro(Phrase q) {
    static const char *const forms[] = {
        "当且仅当", "仅在", "仅当", "只有", "只在", "如果", "若", "除非", "前提是", "当", NULL
    };
    Phrase known = q;
    if (take(&known, "当前")) return 0;
    return any(&q, forms);
}

static void condition_lead(Phrase *f) {
    Phrase q = *f;
    if (!take(&q, "当前")) any(f, condition_intro);
}
static const char *const adc_operands[] = {"最近一次有效ADC采样值", "最近有效ADC采样值",
    "最近一次有效采样值", "最近有效采样值",
    "ADC采样值", "ADC读数", "ADC值", "ADC", "采样值", "采样读数", NULL};

static int compare_operand(Phrase *f, int *operand) {
    if (any(f, adc_operands)) {
        *operand = COMBO_OPERAND_ADC;
        return 1;
    }
    if (!named_variable(f, operand)) return 0;
    if (!take(f, "的值")) take(f, "值");
    return 1;
}

static int arithmetic_operator(Phrase *f, unsigned *operation) {
    static const char *const add[] = {"加上", "加", "+", NULL};
    static const char *const subtract[] = {"减去", "减", "-", NULL};
    static const char *const multiply[] = {"乘以", "乘", "×", "*", NULL};
    static const char *const divide[] = {"除以", "除", "÷", "/", NULL};
    static const char *const modulo[] = {"取余", "取模", "%", NULL};
    if (any(f, add)) *operation = COMBO_ARITH_ADD;
    else if (any(f, subtract)) *operation = COMBO_ARITH_SUB;
    else if (any(f, multiply)) *operation = COMBO_ARITH_MUL;
    else if (any(f, divide)) *operation = COMBO_ARITH_DIV;
    else if (any(f, modulo)) *operation = COMBO_ARITH_MOD;
    else return 0;
    return 1;
}

static int runtime_subject(Phrase *f, int *kind) {
    Phrase q = *f;
    int family;
    take(&q, "当前");
    if (any(&q, periodic_names)) family = CC_PERIODIC_STATE;
    else if (any(&q, delay_names)) family = CC_DELAY_STATE;
    else return 0;
    if (kind) *kind = family;
    *f = q;
    return 1;
}

static int runtime_condition(Phrase *f, int *kind, int *argument) {
    static const char *const edge[] = {"等待首个新边沿", "等待新边沿", NULL};
    static const char *const running[] = {"正在运行", "运行中", "运行", NULL};
    static const char *const waiting[] = {"正在等待", "等待中", "等待", NULL};
    static const char *const paused[] = {"已暂停", "暂停中", "暂停", NULL};
    static const char *const stopped[] = {"已停止", "停止", "停用", NULL};
    static const char *const negation[] = {"并不处于", "并未", "并非", "不处于", "没有", "不在", "不是", "未", "非", NULL};
    Phrase q = *f;
    int selected, family, packed, negate;
    unsigned state;
    if (!runtime_subject(&q, &family)) return 0;
    take(&q, "第");
    if (!decimal(&q, &selected, NULL) || selected < 1 ||
        (unsigned)selected > (family == CC_PERIODIC_STATE ? COMBO_PERIODIC_SLOTS : COMBO_DELAY_SLOTS))
        return 0;
    take(&q, "号");
    negate = any(&q, negation);
    if (!take(&q, "处于") && !take(&q, "为")) take(&q, "在");
    if (any(&q, edge))
        state = family == CC_PERIODIC_STATE ? COMBO_RUNTIME_PERIOD_PHASE : COMBO_RUNTIME_DELAY_PHASE;
    else if (any(&q, running) || (family == CC_DELAY_STATE && any(&q, waiting)))
        state = family == CC_PERIODIC_STATE ? COMBO_RUNTIME_PERIOD_RUNNING : COMBO_RUNTIME_DELAY_ACTIVE;
    else if (family == CC_PERIODIC_STATE && any(&q, paused)) state = COMBO_RUNTIME_PERIOD_PAUSED;
    else if (family == CC_PERIODIC_STATE ? any(&q, stopped) : take(&q, "空闲"))
        state = family == CC_PERIODIC_STATE ? COMBO_RUNTIME_PERIOD_STOPPED : COMBO_RUNTIME_DELAY_IDLE;
    else return 0;
    take(&q, "状态");
    packed = combo_runtime_state_pack(family, (unsigned)selected, state, negate);
    if (packed < 0) return 0;
    *kind = family;
    *argument = packed;
    *f = q;
    return 1;
}

static int condition(Phrase *f, ComboRule *r) {
    enum { GUARD_ADC, GUARD_TIMER, GUARD_VALUE, GUARD_DISTANCE, GUARD_NAMED };
    static const char *const running[] = {"计时运行时", "计时运行中", "计时运行", "正在计时", "运行中", "运行时", NULL};
    static const char *const paused[] = {"计时暂停时", "计时暂停中", "已暂停", "暂停时", "暂停中", NULL};
    static const char *const passed[] = {"SRAM通过", "SRAM校验成功", "校验通过", "校验成功", "回读正确", NULL};
    static const char *const failed[] = {"SRAM失败", "SRAM校验失败", "校验失败", "回读出错", "回读错误", NULL};
    static const char *const timer[] = {"当前秒数", "当前计时值", "计时值", "计时秒数", "秒数", NULL};
    static const char *const value[] = {"计数值", "变量值", "计数", "变量", NULL};
    static const char *const distance[] = {"距离计时终点", "距计时终点", "距离终点", "距终点", NULL};
    Phrase q = *f;
    int kind, n = 0, op, family, left = 0, right;
    condition_lead(&q);
    if (runtime_condition(&q, &kind, &n)) {}
    else if (any(&q, running)) kind = CC_RUNNING;
    else if (any(&q, paused)) kind = CC_PAUSED;
    else if (any(&q, failed)) kind = CC_SRAM_BAD;
    else if (any(&q, passed)) kind = CC_SRAM_OK;
    else if (take(&q, "ADC数据有效") || take(&q, "采样值有效") || take(&q, "ADC有效")) kind = CC_ADC_VALID;
    else if (take(&q, "ADC正在转换") || take(&q, "ADC忙")) kind = CC_ADC_BUSY;
    else if (take(&q, "ADC已超时") || take(&q, "ADC标记超时")) kind = CC_ADC_FAILED;
    else if (take(&q, "计时待机") || take(&q, "计时空闲")) kind = CC_TIMER_IDLE;
    else if (take(&q, "计时已到时") || take(&q, "计时已结束")) kind = CC_TIMER_DONE;
    else if (take(&q, "显示已冻结") || take(&q, "数码管已冻结")) kind = CC_DISPLAY_FROZEN;
    else if (take(&q, "SRAM校验中") || take(&q, "SRAM正在校验") || take(&q, "SRAM忙")) kind = CC_SRAM_BUSY;
    else if (take(&q, "标志位为1") || take(&q, "标志为1") || take(&q, "标志已置位")) kind = CC_FLAG_SET;
    else if (take(&q, "标志位为0") || take(&q, "标志为0") || take(&q, "标志未置位")) kind = CC_FLAG_CLEAR;
    else if (take(&q, "上次按键为") || take(&q, "最后按键为")) {
        if (!resolved_name(&q, COMBO_NAME_KEY, &n)) {
            if (q.p == q.end || (n = key_value(*q.p)) < 0) return 0;
            ++q.p;
            trim(&q);
        }
        take(&q, "键");
        kind = CC_KEY_IS;
    } else if (take(&q, "DAC波形为") || take(&q, "波形为")) {
        if (!waveform(&q, &n)) return 0;
        kind = CC_DAC_WAVE;
    } else if (take(&q, "LED掩码")) {
        if (!number(&q, &n) || n < 1 || n > 255 ||
            (!take(&q, "全亮") && !take(&q, "均点亮") && !take(&q, "全置位"))) return 0;
        kind = CC_LED_MASK;
    } else if (take(&q, "开关K") || take(&q, "K")) {
        if (q.p == q.end || *q.p < '0' || *q.p > '7') return 0;
        n = 1 << (*q.p++ - '0');
        trim(&q);
        if (take(&q, "打开") || take(&q, "置1") || take(&q, "为1") || take(&q, "拨上")) kind = CC_SW_MASK;
        else if (take(&q, "关闭") || take(&q, "置0") || take(&q, "为0") || take(&q, "拨下")) kind = CC_SW_CLEAR;
        else return 0;
    } else {
        if (compare_operand(&q, &left)) family = left == COMBO_OPERAND_ADC ? GUARD_ADC : GUARD_NAMED;
        else if (any(&q, timer)) family = GUARD_TIMER;
        else if (any(&q, value)) family = GUARD_VALUE;
        else if (any(&q, distance)) family = GUARD_DISTANCE;
        else return 0;
        if (family == GUARD_DISTANCE && take(&q, "不超过")) op = CMP_LE;
        else if (!comparison(&q, &op)) return 0;
        if ((family == GUARD_ADC || family == GUARD_NAMED) && compare_operand(&q, &right)) {
            Phrase trailing = q;
            unsigned arithmetic;
            if (arithmetic_operator(&trailing, &arithmetic)) return 0;
            kind = CC_COMPARE_OPERANDS;
            n = combo_compare_pack((unsigned)left, (unsigned)right, (unsigned)op);
        } else {
            if (!number(&q, &n)) return 0;
            if (op == CMP_EQ || op == CMP_NE) {
                if ((family != GUARD_VALUE && family != GUARD_NAMED) || n > 65535) return 0;
                if (family == GUARD_NAMED) kind = op == CMP_EQ ? CC_VAR_EQ : CC_VAR_NE;
                else kind = op == CMP_EQ ? CC_VALUE_EQ : CC_VALUE_NE;
            } else if (family == GUARD_TIMER || family == GUARD_DISTANCE) {
                take(&q, "秒");
                if (op == CMP_GT) { if (n >= 5999) return 0; ++n; }
                if (op == CMP_LT) { if (!n) return 0; --n; }
                if (n > 5999) return 0;
                if (family == GUARD_DISTANCE)
                    kind = op == CMP_GE || op == CMP_GT ? CC_TIME_LEFT_GE : CC_TIME_LEFT_LE;
                else kind = op == CMP_GE || op == CMP_GT ? CC_TIME_GE : CC_TIME_LE;
            } else {
                int maximum = family == GUARD_ADC ? 255 : 65535;
                if (n > maximum) return 0;
                if (op == CMP_GT || op == CMP_LE) {
                    if (n == maximum) return 0;
                    ++n;
                }
                if (family == GUARD_ADC) kind = op == CMP_GE || op == CMP_GT ? CC_ADC_GE : CC_ADC_LT;
                else if (family == GUARD_NAMED) kind = op == CMP_GE || op == CMP_GT ? CC_VAR_GE : CC_VAR_LT;
                else kind = op == CMP_GE || op == CMP_GT ? CC_VALUE_GE : CC_VALUE_LT;
            }
            if (family == GUARD_NAMED) n |= left << 16;
        }
    }
    if (!take(&q, "的时候") && !take(&q, "时")) take(&q, "时刻");
    *f = q;
    r->condition = kind;
    r->condition_arg = n;
    return 1;
}

static void clear_guard(ComboRule *r) {
    r->condition = CC_ALWAYS;
    r->condition_arg = 0;
    r->logic = CL_SINGLE;
    r->condition2 = CC_ALWAYS;
    r->condition_arg2 = 0;
    r->condition3 = CC_ALWAYS;
    r->condition_arg3 = 0;
}

static int same_branch_guard(const ComboRule *first, const ComboRule *second) {
    return first->logic == second->logic &&
           first->condition == second->condition && first->condition_arg == second->condition_arg &&
           first->condition2 == second->condition2 && first->condition_arg2 == second->condition_arg2 &&
           first->condition3 == second->condition3 && first->condition_arg3 == second->condition_arg3;
}

static int condition_join(Phrase *f) {
    static const char *const joins[] = {"并且", "且", "同时满足", "而且", "以及", "并", "及", NULL};
    static const char *const alternatives[] = {"或者", "或", NULL};
    if (any(f, alternatives)) return CL_OR;
    if (any(f, joins)) return CL_AND;
    return CL_SINGLE;
}

typedef struct {
    int kind, argument;
} GuardAtom;

typedef struct {
    GuardAtom atom[3];
    int count, logic, grouped;
} GuardExpression;

enum GuardMatch { GUARD_INVALID = -1, GUARD_NONE, GUARD_VALID };

static int guard_expression(Phrase *f, GuardExpression *expression, int depth);

static int guard_operand(Phrase *f, GuardExpression *expression, int depth) {
    Phrase q = *f;
    ComboRule atom;
    condition_lead(&q);
    if (take(&q, "(")) {
        if (depth == 4 || guard_expression(&q, expression, depth + 1) != GUARD_VALID ||
            !take(&q, ")")) return GUARD_INVALID;
        expression->grouped = 1;
        *f = q;
        return GUARD_VALID;
    }
    if (!condition(f, &atom)) return runtime_subject(&q, NULL) ? GUARD_INVALID : GUARD_NONE;
    expression->atom[0].kind = atom.condition;
    expression->atom[0].argument = atom.condition_arg;
    expression->count = 1;
    expression->logic = CL_SINGLE;
    expression->grouped = 0;
    return GUARD_VALID;
}

static void combine_guards(GuardExpression *left, const GuardExpression *right, int link) {
    int i;
    if (left->count == 1 && right->count == 1) left->logic = link;
    else if (left->logic == link || right->logic == link)
        left->logic = link == CL_AND ? CL_AND3 : CL_OR3;
    else if (left->count == 1)
        left->logic = link == CL_AND ? CL_A_AND_GROUP : CL_A_OR_GROUP;
    else
        left->logic = link == CL_AND ? CL_GROUP_AND_C : CL_GROUP_OR_C;
    for (i = 0; i < right->count; ++i) left->atom[left->count++] = right->atom[i];
    left->grouped = left->grouped || right->grouped;
}

/* One binary link per level, with a straight three-way list allowed inside
   parentheses. Outside a group, preserve “并” when it introduces an action. */
static int guard_expression(Phrase *f, GuardExpression *expression, int depth) {
    Phrase q = *f, after;
    GuardExpression right;
    int link, extra, status;
    status = guard_operand(&q, expression, depth);
    if (status != GUARD_VALID) return status;
    after = q;
    if (depth) take(&after, ",");
    link = condition_join(&after);
    if (link == CL_SINGLE) {
        *f = q;
        return GUARD_VALID;
    }
    status = guard_operand(&after, &right, depth);
    if (status == GUARD_NONE && link == CL_AND &&
        (!expression->grouped || after.p < after.end)) {
        *f = q;
        return GUARD_VALID;
    }
    if (status != GUARD_VALID || expression->count + right.count > 3)
        return GUARD_INVALID;

    combine_guards(expression, &right, link);
    q = after;
    if (depth) take(&after, ",");
    extra = condition_join(&after);
    if (extra != CL_SINGLE) {
        status = guard_operand(&after, &right, depth);
        if (status == GUARD_VALID) {
            if (!depth || expression->count != 2 || right.count != 1 || extra != expression->logic)
                return GUARD_INVALID;
            combine_guards(expression, &right, extra);
            q = after;
        } else if (status == GUARD_INVALID || extra == CL_OR || (expression->grouped && after.p == after.end)) {
            return GUARD_INVALID;
        }
    }
    *f = q;
    return GUARD_VALID;
}

static int guard(Phrase *f, ComboRule *r, int *grouped) {
    Phrase q = *f, trailing;
    GuardExpression expression;
    int status = guard_expression(&q, &expression, 0);
    if (status != GUARD_VALID) {
        if (status == GUARD_NONE && explicit_guard_intro(q))
            return GUARD_INVALID;
        return status;
    }
    trailing = q;
    if (take(&trailing, ")")) return GUARD_INVALID;
    clear_guard(r);
    r->logic = expression.logic;
    r->condition = expression.atom[0].kind;
    r->condition_arg = expression.atom[0].argument;
    if (expression.count > 1) {
        r->condition2 = expression.atom[1].kind;
        r->condition_arg2 = expression.atom[1].argument;
    }
    if (expression.count > 2) {
        r->condition3 = expression.atom[2].kind;
        r->condition_arg3 = expression.atom[2].argument;
    }
    *f = q;
    *grouped = expression.grouped;
    return GUARD_VALID;
}

typedef struct {
    const char *words;
    int action, arg, condition;
} FixedAction;

static const FixedAction fixed[] = {
    {"暂停或继续计时", CA_TIMER_PAUSE, 0, CC_ALWAYS},
    {"暂停或继续", CA_TIMER_PAUSE, 0, CC_ALWAYS},
    {"切换暂停/继续", CA_TIMER_PAUSE, 0, CC_ALWAYS},
    {"切换暂停", CA_TIMER_PAUSE, 0, CC_ALWAYS},
    {"开始计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"启动计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"计时启动", CA_TIMER_START, 0, CC_ALWAYS},
    {"启动倒计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"启动正计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"开始倒计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"开始正计时", CA_TIMER_START, 0, CC_ALWAYS},
    {"暂停计时", CA_TIMER_PAUSE, 0, CC_RUNNING},
    {"暂停", CA_TIMER_PAUSE, 0, CC_RUNNING},
    {"继续计时", CA_TIMER_PAUSE, 0, CC_PAUSED},
    {"恢复计时", CA_TIMER_PAUSE, 0, CC_PAUSED},
    {"继续", CA_TIMER_PAUSE, 0, CC_PAUSED},
    {"停止计时并触发到时", CA_TIMER_STOP, 1, CC_ALWAYS},
    {"停止计时并保持", CA_TIMER_STOP, 0, CC_ALWAYS},
    {"停止计时", CA_TIMER_STOP, 0, CC_ALWAYS},
    {"计时复位", CA_TIMER_RESET, 0, CC_ALWAYS},
    {"复位计时", CA_TIMER_RESET, 0, CC_ALWAYS},
    {"复位", CA_TIMER_RESET, 0, CC_ALWAYS},
    {"计时推进一秒", CA_TIMER_STEP, 0, CC_ALWAYS},
    {"计时进一格", CA_TIMER_STEP, 0, CC_ALWAYS},
    {"计时一步", CA_TIMER_STEP, 0, CC_ALWAYS},
    {"更新计时", CA_TIMER_STEP, 0, CC_ALWAYS},
    {"启动ADC转换", CA_ADC_START, 0, CC_ALWAYS},
    {"启动ADC采样", CA_ADC_START, 0, CC_ALWAYS},
    {"启动ADC", CA_ADC_START, 0, CC_ALWAYS},
    {"启动 ADC", CA_ADC_START, 0, CC_ALWAYS},
    {"启动采样", CA_ADC_START, 0, CC_ALWAYS},
    {"取消ADC转换", CA_ADC_CANCEL, 0, CC_ALWAYS},
    {"取消ADC采样", CA_ADC_CANCEL, 0, CC_ALWAYS},
    {"取消采样", CA_ADC_CANCEL, 0, CC_ALWAYS},
    {"重试ADC采样", CA_ADC_START, 0, CC_ALWAYS},
    {"ADC采样", CA_ADC_START, 0, CC_ALWAYS},
    {"采样一次", CA_ADC_START, 0, CC_ALWAYS},
    {"采样", CA_ADC_START, 0, CC_ALWAYS},
    {"数码管显示当前时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"数码管显示剩余时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"数码管显示时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"显示当前时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"显示剩余时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"显示计时值", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"显示时间", CA_DISPLAY_TIME, 0, CC_ALWAYS},
    {"数码管显示采样结果", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"数码管显示采样值", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"数码管显示ADC", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"显示采样结果", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"显示采样值", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"显示ADC值", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"显示ADC", CA_DISPLAY_ADC, 0, CC_ALWAYS},
    {"显示计数值", CA_DISPLAY_VALUE, 0, CC_ALWAYS},
    {"显示变量值", CA_DISPLAY_VALUE, 0, CC_ALWAYS},
    {"数码管清屏", CA_DISPLAY_CLEAR, 0, CC_ALWAYS},
    {"清空显示", CA_DISPLAY_CLEAR, 0, CC_ALWAYS},
    {"清屏", CA_DISPLAY_CLEAR, 0, CC_ALWAYS},
    {"冻结或恢复显示", CA_DISPLAY_FREEZE, 2, CC_ALWAYS},
    {"切换冻结", CA_DISPLAY_FREEZE, 2, CC_ALWAYS},
    {"解除冻结", CA_DISPLAY_FREEZE, 0, CC_ALWAYS},
    {"恢复显示", CA_DISPLAY_FREEZE, 0, CC_ALWAYS},
    {"恢复刷新", CA_DISPLAY_FREEZE, 0, CC_ALWAYS},
    {"冻结显示", CA_DISPLAY_FREEZE, 1, CC_ALWAYS},
    {"保持当前显示", CA_DISPLAY_FREEZE, 1, CC_ALWAYS},
    {"切换数码管亮灭", CA_DISPLAY_BLINK, 2, CC_ALWAYS},
    {"熄灭数码管", CA_DISPLAY_BLINK, 1, CC_ALWAYS},
    {"点亮数码管", CA_DISPLAY_BLINK, 0, CC_ALWAYS},
    {"LED显示采样值", CA_LED_ADC, 0, CC_ALWAYS},
    {"LED输出采样值", CA_LED_ADC, 0, CC_ALWAYS},
    {"LED显示ADC值", CA_LED_ADC, 0, CC_ALWAYS},
    {"LED输出ADC", CA_LED_ADC, 0, CC_ALWAYS},
    {"LED随开关", CA_LED_SWITCH, 0, CC_ALWAYS},
    {"LED跟随开关", CA_LED_SWITCH, 0, CC_ALWAYS},
    {"LED复制开关", CA_LED_SWITCH, 0, CC_ALWAYS},
    {"点亮全部LED", CA_LED_SET, 255, CC_ALWAYS},
    {"全部LED点亮", CA_LED_SET, 255, CC_ALWAYS},
    {"LED全亮", CA_LED_SET, 255, CC_ALWAYS},
    {"关闭全部LED", CA_LED_SET, 0, CC_ALWAYS},
    {"关闭LED", CA_LED_SET, 0, CC_ALWAYS},
    {"LED全灭", CA_LED_SET, 0, CC_ALWAYS},
    {"熄灭LED", CA_LED_SET, 0, CC_ALWAYS},
    {"DAC输出采样值", CA_DAC_ADC, 0, CC_ALWAYS},
    {"DAC输出ADC值", CA_DAC_ADC, 0, CC_ALWAYS},
    {"采样值送到DAC", CA_DAC_ADC, 0, CC_ALWAYS},
    {"采样值送入DAC", CA_DAC_ADC, 0, CC_ALWAYS},
    {"采样值送DAC", CA_DAC_ADC, 0, CC_ALWAYS},
    {"采样送DAC", CA_DAC_ADC, 0, CC_ALWAYS},
    {"DAC输出当前波形的下一个样点", CA_DAC_NEXT, 0, CC_ALWAYS},
    {"DAC输出所选波形的下一个样点", CA_DAC_NEXT, 0, CC_ALWAYS},
    {"DAC输出下一个样点", CA_DAC_NEXT, 0, CC_ALWAYS},
    {"DAC步进一步", CA_DAC_NEXT, 0, CC_ALWAYS},
    {"采样值写入SRAM", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"采样值记入SRAM", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"采样值存入SRAM", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"记录ADC采样", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"记录采样值", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"记入SRAM", CA_SRAM_LOG_ADC, 0, CC_ALWAYS},
    {"SRAM读写校验", CA_SRAM_VERIFY, 0, CC_ALWAYS},
    {"校验SRAM", CA_SRAM_VERIFY, 0, CC_ALWAYS},
    {"验证SRAM", CA_SRAM_VERIFY, 0, CC_ALWAYS},
    {"SRAM校验", CA_SRAM_VERIFY, 0, CC_ALWAYS},
    {"ADC采样值存入变量", CA_VALUE_ADC, 0, CC_ALWAYS},
    {"ADC值存入变量", CA_VALUE_ADC, 0, CC_ALWAYS},
    {"采样值赋给变量", CA_VALUE_ADC, 0, CC_ALWAYS},
    {"变量取ADC采样值", CA_VALUE_ADC, 0, CC_ALWAYS},
    {"开关值存入变量", CA_VALUE_SWITCH, 0, CC_ALWAYS},
    {"开关值赋给变量", CA_VALUE_SWITCH, 0, CC_ALWAYS},
    {"变量取开关值", CA_VALUE_SWITCH, 0, CC_ALWAYS},
    {"标志位置位", CA_FLAG_SET, 1, CC_ALWAYS},
    {"标志位清零", CA_FLAG_SET, 0, CC_ALWAYS},
    {"标志位翻转", CA_FLAG_TOGGLE, 0, CC_ALWAYS},
    {"设置标志", CA_FLAG_SET, 1, CC_ALWAYS},
    {"清除标志", CA_FLAG_SET, 0, CC_ALWAYS},
    {"翻转标志", CA_FLAG_TOGGLE, 0, CC_ALWAYS}
};

static int implied(ComboRule *r, int required) {
    int a, b, c;
    if (required == CC_ALWAYS) return 1;
    if (r->logic >= CL_AND3) {
        /* For a monotone group, the action's prerequisite is guaranteed
           when the formula fails with every other predicate true. */
        a = r->condition == required;
        b = r->condition2 == required;
        c = r->condition3 == required;
        switch (r->logic) {
        case CL_AND3: return a || b || c;
        case CL_OR3: return a && b && c;
        case CL_A_AND_GROUP: return a || (b && c);
        case CL_A_OR_GROUP: return a && (b || c);
        case CL_GROUP_AND_C: return (a && b) || c;
        case CL_GROUP_OR_C: return (a || b) && c;
        }
        return 0;
    }
    if (r->logic == CL_OR)
        return r->condition == required && r->condition2 == required;
    if (r->condition == required || (r->logic == CL_AND && r->condition2 == required)) return 1;
    if (r->logic == CL_AND) return 0;
    if (r->condition == CC_ALWAYS) r->condition = required;
    else {
        r->logic = CL_AND;
        r->condition2 = required;
        r->condition_arg2 = 0;
    }
    return 1;
}

static int ends_action(Phrase q) {
    return q.p == q.end ||
           take(&q, "并且") || take(&q, "同时") || take(&q, "并") || take(&q, "且") ||
           take(&q, "然后") || take(&q, "再") || take(&q, "以及") || take(&q, "、");
}

static int fixed_action(Phrase *f, ComboRule *r, const ComboSpec *spec) {
    size_t i;
    Phrase q;
    /* Prefer entire actions. A shorter word must not capture the front of
       an unrecognized action such as “显示剩余毫秒”。 */
    for (i = 0; i < sizeof(fixed) / sizeof(fixed[0]); ++i) {
        q = *f;
        if (take(&q, fixed[i].words) && ends_action(q)) {
            if (!strcmp(fixed[i].words, "记入SRAM") && r->event != CE_ADC_DONE) return 0;
            if (strstr(fixed[i].words, "剩余时间") && spec->timer_last != 0) return 0;
            if (strstr(fixed[i].words, "倒计时") && spec->timer_first < spec->timer_last) return 0;
            if (strstr(fixed[i].words, "正计时") && spec->timer_first > spec->timer_last) return 0;
            if (!implied(r, fixed[i].condition)) return 0;
            r->action = fixed[i].action;
            r->arg = fixed[i].arg;
            *f = q;
            return 1;
        }
    }
    return 0;
}

static int waveform(Phrase *p, int *value) {
    if (take(p, "锯齿波") || take(p, "锯齿")) *value = 0;
    else if (take(p, "矩形波") || take(p, "方波")) *value = 1;
    else if (take(p, "三角波") || take(p, "三角")) *value = 2;
    else if (take(p, "阶梯波") || take(p, "阶梯")) *value = 3;
    else return 0;
    return 1;
}

static int edge_display_slot(Phrase *f, int *position, int *width) {
    Phrase q = *f;
    int count, right = take(&q, "右");
    if (!right && !take(&q, "左")) return 0;
    if (!take(&q, "侧")) take(&q, "边");
    take(&q, "的");
    if (!decimal(&q, &count, NULL) || count < 1 || count > 6) return 0;
    if (take(&q, "位")) take(&q, "数码管");
    else if (!take(&q, "个") || !take(&q, "数码管")) return 0;
    take(&q, "上");
    *position = right ? 7 - count : 1;
    *width = count;
    *f = q;
    return 1;
}

static int display_slot(Phrase *f, int *position, int *width) {
    static const char *const ranges[] = {"至", "到", "~", "-", "—", NULL};
    Phrase q = *f;
    int first, last, x, mask;
    take(&q, "在");
    if (resolved_name(&q, COMBO_NAME_DISPLAY, &mask)) {
        for (first = 1; !(mask & 1); ++first) mask >>= 1;
        for (last = first; mask > 1; ++last) mask >>= 1;
        if (!take(&q, "内")) take(&q, "上");
        *position = first;
        *width = last - first + 1;
        *f = q;
        return 1;
    }
    if (edge_display_slot(&q, position, width)) { *f = q; return 1; }
    x = take(&q, "X");
    if (!x && !take(&q, "第")) return 0;
    if (!decimal(&q, &first, NULL) || first < 1 || first > 6) return 0;
    last = first;
    if (any(&q, ranges)) {
        if (!take(&q, "X")) take(&q, "第");
        if (!decimal(&q, &last, NULL) || last < first || last > 6) return 0;
    }
    if (!take(&q, "位") && !x) return 0;
    *position = first;
    *width = last - first + 1;
    *f = q;
    return 1;
}

enum { DISPLAY_UNALIGNED, DISPLAY_ALIGN_LEFT, DISPLAY_ALIGN_RIGHT };

static int display_alignment(Phrase *f) {
    static const char *const left[] = {"左对齐", "靠左", "居左", NULL};
    static const char *const right[] = {"右对齐", "靠右", "居右", NULL};
    if (any(f, left)) return DISPLAY_ALIGN_LEFT;
    if (any(f, right)) return DISPLAY_ALIGN_RIGHT;
    return DISPLAY_UNALIGNED;
}

static int literal_display(Phrase *f, int *kind, int *value, int *layout) {
    Phrase q = *f, suffix;
    int first, width, digits, number, alignment, after, offset, packed, hex, explicitly_hex;
    if (!display_slot(&q, &first, &width)) return 0;
    alignment = display_alignment(&q);
    if (!take(&q, "显示")) return 0;
    explicitly_hex = take(&q, "十六进制");
    hex = display_hex_digits(&q, explicitly_hex, &number, &digits);
    if (!hex && (explicitly_hex || !display_digits(&q, &number, &digits))) return 0;
    suffix = q;
    take(&suffix, "并");
    after = display_alignment(&suffix);
    if (after) {
        if (alignment && alignment != after) return 0;
        alignment = after;
        q = suffix;
    }
    if (!alignment && digits != width) return 0;
    offset = alignment == DISPLAY_ALIGN_RIGHT ? width-digits : 0;
    packed = combo_display_window_layout(first, width, offset, digits);
    if (packed < 0) return 0;
    *kind = CA_DISPLAY_WINDOW;
    *value = number;
    *layout = packed | (hex ? COMBO_WINDOW_HEX : 0);
    *f = q;
    return 1;
}

static int clear_display_slot(Phrase *f, int *kind, int *value, int *layout) {
    static const char *const clear[] = {"清空", "清除", NULL};
    static const char *const content[] = {"的显示内容", "显示内容", "的内容", "内容", "显示", NULL};
    Phrase q = *f;
    int first, width;
    if (any(&q, clear)) {
        if (!display_slot(&q, &first, &width)) return 0;
    } else if (!display_slot(&q, &first, &width) || !any(&q, clear)) return 0;
    any(&q, content);
    *kind = CA_DISPLAY_WINDOW;
    *value = 0;
    *layout = combo_display_window_layout(first, width, 0, 0);
    *f = q;
    return 1;
}

static int recurring_event(int event) {
    return event == CE_PERIOD || event == CE_RUN_PERIOD || event == CE_PERIODIC_SLOT;
}

static int zone_operation(Phrase *f, int event, int *kind, int *mode) {
    static const struct {
        const char *words;
        int action, mode;
    } operations[] = {
        {"恢复显示", CA_ZONE_BLINK, 0}, {"点亮", CA_ZONE_BLINK, 0},
        {"熄灭", CA_ZONE_BLINK, 1}, {"切换亮灭", CA_ZONE_BLINK, 2},
        {"恢复更新", CA_ZONE_FREEZE, 0}, {"恢复刷新", CA_ZONE_FREEZE, 0},
        {"解除冻结", CA_ZONE_FREEZE, 0}, {"冻结显示", CA_ZONE_FREEZE, 1},
        {"冻结", CA_ZONE_FREEZE, 1}, {"切换冻结", CA_ZONE_FREEZE, 2},
        {"恢复实时显示", CA_ZONE_HOLD_VISIBLE, 0}, {"解除保持", CA_ZONE_HOLD_VISIBLE, 0},
        {"保持当前画面", CA_ZONE_HOLD_VISIBLE, 1}, {"切换画面保持", CA_ZONE_HOLD_VISIBLE, 2}
    };
    size_t i;
    for (i = 0; i < sizeof(operations) / sizeof(operations[0]); i++) {
        if (!take(f, operations[i].words)) continue;
        *kind = operations[i].action;
        *mode = operations[i].mode;
        return 1;
    }
    if (recurring_event(event) && take(f, "闪烁")) {
        *kind = CA_ZONE_BLINK;
        *mode = 2;
        return 1;
    }
    return 0;
}

static int zone_action(Phrase *f, int event, int *kind, int *mask, int *mode) {
    Phrase q = *f;
    int position, width, action_kind, operation;
    take(&q, "让");
    if (display_slot(&q, &position, &width)) {
        if (!zone_operation(&q, event, &action_kind, &operation)) return 0;
    } else if (zone_operation(&q, event, &action_kind, &operation)) {
        if (!display_slot(&q, &position, &width)) return 0;
    } else if (take(&q, "保持") && display_slot(&q, &position, &width) && take(&q, "当前画面")) {
        action_kind = CA_ZONE_HOLD_VISIBLE;
        operation = 1;
    } else return 0;
    *kind = action_kind;
    *mask = ((1 << width) - 1) << (position - 1);
    *mode = operation;
    *f = q;
    return 1;
}

static int segmented_display(Phrase *f, int *kind, int *position, int *width) {
    static const char *const adc_hex[] = {"ADC十六进制采样码", "ADC十六进制值",
        "ADC十六进制结果", "ADC十六进制", "十六进制采样码", "十六进制采样值", NULL};
    static const char *const adc_decimal[] = {"ADC十进制采样码", "ADC十进制采样值",
        "ADC十进制值", "十进制ADC采样码", "十进制采样码", "十进制采样值",
        "ADC值", "ADC", "采样值", "采样码", "采样结果", NULL};
    Phrase q = *f;
    int slot, count;
    if (!display_slot(&q, &slot, &count)) return 0;
    take(&q, "继续");
    if (!take(&q, "显示")) return 0;
    if (any(&q, adc_hex)) {
        if (count != 2) return 0;
        *kind = CA_DISPLAY_ADC_HEX_AT;
    } else if (take(&q, "计时分秒") || take(&q, "分秒") || take(&q, "计时值")) {
        if (count != 4) return 0;
        *kind = CA_DISPLAY_TIME_AT;
    } else if (take(&q, "当前计时秒数") || take(&q, "计时秒数") ||
               take(&q, "当前秒数") || take(&q, "秒数")) {
        *kind = CA_DISPLAY_SECONDS_AT;
    } else if (take(&q, "ADC低位") || take(&q, "采样值低位")) {
        *kind = CA_DISPLAY_ADC_AT;
    } else if (any(&q, adc_decimal)) {
        if (count < 3) return 0;
        *kind = CA_DISPLAY_ADC_AT;
    } else if (take(&q, "变量值") || take(&q, "计数值") || take(&q, "变量")) {
        *kind = CA_DISPLAY_VALUE_AT;
    } else return 0;
    *position = slot;
    *width = count;
    *f = q;
    return 1;
}

static int typed_display(Phrase *f, int *kind, int *slot, int *mask) {
    static const char *const hex_suffix[] = {
        "的十六进制值", "十六进制值", "的十六进制", "十六进制", NULL
    };
    Phrase q = *f;
    int first, count, selected, op, hex;
    if (!display_slot(&q, &first, &count)) return 0;
    take(&q, "继续");
    hex = take(&q, "以十六进制");
    if (!take(&q, "显示")) return 0;
    if (aux_clock(&q, &selected)) {
        if (hex) return 0;
        take(&q, "的");
        if (!take(&q, "当前秒数") && !take(&q, "计时值") && !take(&q, "秒数")) return 0;
        op = CA_CLOCK_SHOW;
    } else if (named_variable(&q, &selected)) {
        if (any(&q, hex_suffix)) hex = 1;
        else if (!take(&q, "的值")) take(&q, "值");
        op = CA_VAR_SHOW;
    } else return 0;
    *kind = op;
    *slot = selected;
    *mask = (((1 << count) - 1) << (first - 1)) | (hex ? COMBO_VAR_DISPLAY_HEX : 0);
    *f = q;
    return 1;
}

static int clock_operation(Phrase *f, int *kind) {
    static const char *const start[] = {"重新启动", "开始计时", "启动", "开始", NULL};
    static const char *const pause[] = {"暂停或继续", "暂停/继续", "暂停与继续", "切换暂停", NULL};
    static const char *const reset[] = {"复位", "重置", NULL};
    if (any(f, pause)) *kind = CA_CLOCK_PAUSE;
    else if (any(f, reset)) *kind = CA_CLOCK_RESET;
    else if (any(f, start)) *kind = CA_CLOCK_START;
    else return 0;
    return 1;
}

static int clock_action(Phrase *f, int *kind, int *slot) {
    Phrase q = *f;
    Phrase base;
    int selected, op;
    take(&q, "只");
    base = q;
    if (!(aux_clock(&q, &selected) && clock_operation(&q, &op))) {
        q = base;
        if (!clock_operation(&q, &op) || !aux_clock(&q, &selected)) return 0;
    }
    take(&q, "计时");
    if (op == CA_CLOCK_PAUSE) {
        if (!take(&q, "并保留不足一秒的计时进度"))
            take(&q, "并保留不足1秒的计时进度");
    }
    *kind = op;
    *slot = selected;
    *f = q;
    return 1;
}

static int variable_operation(Phrase *f, int *kind, int *argument) {
    int n, sign = 1;
    if (take(f, "置为") || take(f, "设为")) {
        if (!number(f, &n) || n > 65535) return 0;
        *kind = CA_VAR_SET;
    } else if (take(f, "清零")) {
        n = 0;
        *kind = CA_VAR_SET;
    } else if (take(f, "递增")) {
        n = 1;
        *kind = CA_VAR_ADD;
    } else if (take(f, "递减")) {
        n = -1;
        *kind = CA_VAR_ADD;
    } else if (take(f, "整数除以") || take(f, "除以")) {
        if (!number(f, &n) || n == 0 || n > 65535) return 0;
        if (!take(f, "后向下取整")) take(f, "向下取整");
        *kind = CA_VAR_DIV;
    } else {
        if (take(f, "减")) sign = -1;
        else if (!take(f, "加")) return 0;
        if (!number(f, &n) || n > 65535) return 0;
        n *= sign;
        *kind = CA_VAR_ADD;
    }
    *argument = n;
    return 1;
}

static int variable_action(Phrase *f, int *kind, int *slot, int *argument) {
    static const char *const assign_adc[] = {
        "有效ADC采样值", "有效ADC值", "ADC采样值", "ADC值", "有效采样值", "采样值", "采样码", NULL
    };
    static const char *const destination[] = {"写入", "存入", "赋给", "记录到", NULL};
    static const char *const to_dac[] = {"送到DAC", "送入DAC", "送DAC", NULL};
    Phrase q = *f;
    int selected, source, n = 0, op;
    if (named_variable(&q, &selected)) {
        if (any(&q, to_dac)) op = CA_VAR_TO_DAC;
        else if (take(&q, "复制到") || take(&q, "写入") || take(&q, "存入") || take(&q, "赋给")) {
            if (take(&q, "通用变量") || take(&q, "通用值")) op = CA_VAR_EXPORT;
            else {
                source = selected;
                if (!named_variable(&q, &selected)) return 0;
                n = source;
                op = CA_VAR_COPY;
            }
        } else if (!variable_operation(&q, &op, &n)) return 0;
    } else if (take(&q, "设置")) {
        if (!named_variable(&q, &selected) || (!take(&q, "为") && !take(&q, "=")) ||
            !number(&q, &n) || n > 65535) return 0;
        op = CA_VAR_SET;
    } else if (take(&q, "记录ADC最大值到") || take(&q, "记录最大采样值到")) {
        if (!named_variable(&q, &selected)) return 0;
        op = CA_VAR_MAX_ADC;
    } else if (take(&q, "DAC输出") || take(&q, "向DAC输出")) {
        if (!named_variable(&q, &selected)) return 0;
        op = CA_VAR_TO_DAC;
    } else {
        if (!any(&q, assign_adc)) return 0;
        if (take(&q, "累加到") || take(&q, "加到")) op = CA_VAR_ACC_ADC;
        else if (any(&q, destination)) op = CA_VAR_ADC;
        else return 0;
        if (!named_variable(&q, &selected)) return 0;
    }
    *kind = op;
    *slot = selected;
    *argument = n;
    *f = q;
    return 1;
}

static int arithmetic_expression(Phrase *f, int *argument) {
    Phrase q = *f;
    int left, right;
    unsigned operation;
    if (!compare_operand(&q, &left) || !arithmetic_operator(&q, &operation) ||
        !compare_operand(&q, &right)) return 0;
    if (operation == COMBO_ARITH_DIV) {
        if (take(&q, "的余数") || take(&q, "取余")) operation = COMBO_ARITH_MOD;
        else if (!take(&q, "向下取整")) take(&q, "取整");
    }
    *argument = combo_arith_pack((unsigned)left, (unsigned)right, operation);
    *f = q;
    return 1;
}

static int arithmetic_action(Phrase *f, int *kind, int *destination, int *argument) {
    static const char *const assignment[] = {"计算为", "设为", "置为", "等于", "=", NULL};
    static const char *const output[] = {"写入", "存入", "保存到", "赋给", NULL};
    Phrase q = *f;
    int slot, expression;
    if (named_variable(&q, &slot) && any(&q, assignment)) {
        if (!arithmetic_expression(&q, &expression)) return 0;
    } else {
        q = *f;
        if (!arithmetic_expression(&q, &expression)) return 0;
        take(&q, "的结果");
        if (!any(&q, output) || !named_variable(&q, &slot)) return 0;
    }
    *kind = CA_VAR_ARITHMETIC;
    *destination = slot;
    *argument = expression;
    *f = q;
    return 1;
}

static int sram_index(Phrase *f, int *index) {
    Phrase q = *f;
    int ordinal, n;
    if (!take(&q, "SRAM")) return 0;
    ordinal = take(&q, "第");
    if (!ordinal && !take(&q, "索引") && !take(&q, "字索引")) return 0;
    if (!decimal(&q, &n, NULL)) return 0;
    if (ordinal) {
        if (n < 1 || !take(&q, "字")) return 0;
        --n;
    }
    if (n > 8191) return 0;
    *index = n;
    *f = q;
    return 1;
}

static int sram_action(Phrase *f, int *kind, int *index) {
    Phrase q = *f;
    if (take(&q, "变量写入") || take(&q, "变量存入")) {
        if (!sram_index(&q, index)) return 0;
        *kind = CA_SRAM_STORE_VALUE;
    } else if (take(&q, "从") || take(&q, "读取")) {
        if (!sram_index(&q, index) ||
            (!take(&q, "读入变量") && !take(&q, "读到变量") && !take(&q, "到变量"))) return 0;
        *kind = CA_SRAM_LOAD_VALUE;
    } else {
        if (!sram_index(&q, index) ||
            (!take(&q, "读入变量") && !take(&q, "读到变量"))) return 0;
        *kind = CA_SRAM_LOAD_VALUE;
    }
    *f = q;
    return 1;
}

static int sram_record_name(Phrase *f, int *record) {
    Phrase q = *f;
    int selected;
    if (!take(&q, "SRAM") || (!take(&q, "记录") && !take(&q, "表")) ||
        !take(&q, "R") || !decimal(&q, &selected, NULL) || selected < 1 || selected > 4)
        return 0;
    *record = selected;
    *f = q;
    return 1;
}

static int sram_record_index(Phrase *f, int *index, int *variable) {
    Phrase q = *f;
    int n, ordinal = take(&q, "第");
    if (!ordinal && !take(&q, "索引")) return 0;
    if (!ordinal && named_variable(&q, index)) {
        *variable = 1;
        *f = q;
        return 1;
    }
    if (!decimal(&q, &n, NULL)) return 0;
    if (ordinal && (!n || !take(&q, "条"))) return 0;
    n -= ordinal;
    if (n >= (int)COMBO_SRAM_BYTES) return 0;
    *index = n;
    *variable = 0;
    *f = q;
    return 1;
}

static int sram_record_value(Phrase *f, int *slot, int reading) {
    static const char *const adc[] = {"有效ADC采样值", "ADC采样值", "ADC值", "ADC 值", "采样码", NULL};
    if (named_variable(f, slot)) return 1;
    if (take(f, "通用值") || take(f, "当前值") || take(f, "通用变量")) {
        *slot = 0;
        return 1;
    }
    if (!reading && any(f, adc)) {
        *slot = COMBO_SRAM_VALUE_ADC;
        return 1;
    }
    return 0;
}

static int sram_record_action(Phrase *f, int *kind, int *arg, int *extra) {
    static const char *const reset[] = {"重置", "复位", NULL};
    static const char *const order[] = {"顺序", "逐条", "循环", NULL};
    static const char *const write[] = {"写入", "存入", NULL};
    static const char *const read[] = {"读取到", "读入", "读到", "读出到", NULL};
    static const char *const valid_read[] = {"逐条读取有效记录到", "顺序读取有效记录到", NULL};
    Phrase q = *f;
    int record, index = 0, slot = 0, action, sequential, variable = 0;
    if (take(&q, "清空")) {
        if (!sram_record_name(&q, &record)) return 0;
        take(&q, "的");
        if (!take(&q, "有效标记")) return 0;
        action = CA_SRAM_RECORD_CLEAR_VALID;
    } else if (take(&q, "读取")) {
        if (!sram_record_name(&q, &record)) return 0;
        take(&q, "的");
        if (!take(&q, "有效条数") || !take(&q, "到") || !sram_record_value(&q, &slot, 1)) return 0;
        action = CA_SRAM_RECORD_VALID_COUNT;
    } else if (any(&q, reset)) {
        if (!sram_record_name(&q, &record)) return 0;
        take(&q, "的");
        if (!take(&q, "读写索引") && !take(&q, "索引")) return 0;
        action = CA_SRAM_RECORD_REWIND;
    } else if (take(&q, "从")) {
        if (!sram_record_name(&q, &record)) return 0;
        if (any(&q, valid_read)) {
            action = CA_SRAM_RECORD_NEXT_VALID;
        } else {
            sequential = any(&q, order);
            if (!sequential && !sram_record_index(&q, &index, &variable)) return 0;
            if (!any(&q, read)) return 0;
            action = sequential ? CA_SRAM_RECORD_NEXT : variable ? CA_SRAM_RECORD_LOAD_VAR : CA_SRAM_RECORD_LOAD;
        }
        if (!sram_record_value(&q, &slot, 1)) return 0;
    } else {
        if (!sram_record_value(&q, &slot, 0)) return 0;
        sequential = any(&q, order);
        if (!any(&q, write) || !sram_record_name(&q, &record)) return 0;
        if (!sequential && !sram_record_index(&q, &index, &variable)) return 0;
        action = sequential ? CA_SRAM_RECORD_APPEND : variable ? CA_SRAM_RECORD_STORE_VAR : CA_SRAM_RECORD_STORE;
    }
    *arg = (record << 16) | index;
    *extra = slot;
    *kind = action;
    *f = q;
    return 1;
}

static int sram_group_name(Phrase *f, int *record) {
    return sram_record_name(f, record) || (take(f, "R") && decimal(f, record, NULL) &&
           *record >= 1 && *record <= (int)COMBO_SRAM_RECORDS);
}

static int sram_group_index(Phrase *f, int *index) {
    take(f, "同时");
    return (take(f, "以") || take(f, "按")) && named_variable(f, index) &&
           (take(f, "为索引") || take(f, "索引"));
}

static int sram_capture_action(Phrase *f, int *kind, int *arg, int *extra) {
    static const char *const write[] = {"写入", "存入", "保存到", NULL};
    static const char *const join[] = {"、", "和", "及", NULL};
    Phrase q = *f;
    int index, record, source, advance = 0, step, count = 0;
    unsigned mask = 0, packed = 0, bit;
    if (!sram_group_index(&q, &index)) return 0;
    take(&q, "同时");
    if (!take(&q, "将")) take(&q, "把");
    do {
        if (!sram_record_value(&q, &source, 0) || !any(&q, write)) return 0;
        if (!sram_group_name(&q, &record)) return 0;
        bit = 1u << (record - 1);
        if (mask & bit) return 0;
        mask |= bit;
        packed |= (unsigned)source << ((record - 1) * 4);
        ++count;
    } while (any(&q, join));
    if (count < 2) return 0;
    if (take(&q, "并在写入成功后") || take(&q, "写入成功后")) {
        if (!take(&q, "将")) take(&q, "把");
        if (!take(&q, "索引加") || !decimal(&q, &step, NULL) || step != 1) return 0;
        advance = 1;
    }
    *kind = CA_SRAM_CAPTURE_FIELDS;
    *arg = (advance << 8) | (index << 4) | (int)mask;
    *extra = (int)packed;
    *f = q;
    return 1;
}

static int sram_group_read_action(Phrase *f, int *kind, int *arg, int *extra) {
    static const char *const join[] = {"、", "和", "及", NULL};
    static const char *const read[] = {"读取到", "读出到", "读入", "读到", "到", NULL};
    static const char *const valid[] = {"仅在全部字段有效时", "仅在所有字段有效时", "在全部字段有效时", NULL};
    Phrase q = *f;
    int index, record, target, count = 0, step;
    unsigned mask = 0, packed = 0, bit, options = 0;
    if (!sram_group_index(&q, &index)) return 0;
    if (any(&q, valid)) options |= COMBO_SRAM_GROUP_READ_VALID;
    if (!take(&q, "从") && !take(&q, "读取")) return 0;
    do {
        if (count) take(&q, "从");
        if (!sram_group_name(&q, &record) || !any(&q, read) || !sram_record_value(&q, &target, 1)) return 0;
        bit = 1u << (record - 1);
        if (mask & bit) return 0;
        mask |= bit;
        packed |= (unsigned)target << ((record - 1) * 4);
        ++count;
    } while (any(&q, join));
    if (count < 2) return 0;
    if (take(&q, "并在读取成功后") || take(&q, "读取成功后")) {
        if (!take(&q, "将")) take(&q, "把");
        if (!take(&q, "索引加") || !decimal(&q, &step, NULL) || step != 1) return 0;
        options |= 0x100u;
    }
    *kind = CA_SRAM_READ_FIELDS;
    *arg = (int)(options | ((unsigned)index << 4) | mask);
    *extra = (int)packed;
    *f = q;
    return 1;
}

static int sram_record_width(Phrase *f, int *width) {
    Phrase q = *f;
    take(&q, ",");
    if ((!take(&q, "每条") && !take(&q, "宽度")) || !decimal(&q, width, NULL) ||
        !take(&q, "字节")) return 0;
    *f = q;
    return 1;
}

static int sram_record_stride(Phrase *f, int *stride) {
    Phrase q = *f;
    take(&q, ",");
    if (!take(&q, "步长") || !decimal(&q, stride, NULL) || !take(&q, "字节")) return 0;
    *f = q;
    return 1;
}

static int sram_record_base(Phrase *f, int *base) {
    int count = 0, n = 0, digit;
    if (!take(f, "8000:")) return number(f, base);
    while (f->p < f->end && (digit = key_value(*f->p)) >= 0) {
        if (++count > 4) return 0;
        n = n * 16 + digit;
        ++f->p;
    }
    if (!count) return 0;
    take(f, "H");
    trim(f);
    *base = n;
    return 1;
}

static int sram_record_definition(Phrase *f, ComboRule *row) {
    static const char *const boot[] = {"上电时", "启动时", "上电后", NULL};
    static const char *const start[] = {"起始地址", "起始偏移", "起点", "从", NULL};
    Phrase q = *f;
    ComboSramRecord record;
    int slot, base, count, stride = 0, width;
    any(&q, boot);
    if (!take(&q, "定义") || !sram_record_name(&q, &slot)) return 0;
    take(&q, ",");
    if (!any(&q, start)) return 0;
    if (!sram_record_base(&q, &base)) return 0;
    take(&q, "开始");
    take(&q, ",");
    if ((!take(&q, "共") && !take(&q, "条数")) || !decimal(&q, &count, NULL)) return 0;
    take(&q, "条");
    if (sram_record_stride(&q, &stride)) {
        if (!sram_record_width(&q, &width)) return 0;
    } else {
        if (!sram_record_width(&q, &width)) return 0;
        if (!sram_record_stride(&q, &stride)) stride = width;
    }
    if (q.p != q.end && !separator(*q.p)) return 0;
    record.base = (unsigned)base;
    record.count = (unsigned)count;
    record.stride = (unsigned)stride;
    record.width = (unsigned)width;
    memset(row, 0, sizeof(*row));
    if (combo_sram_record_pack((unsigned)slot, &record, &row->arg, &row->extra)) return 0;
    row->event = CE_BOOT;
    row->action = CA_SRAM_RECORD_DEFINE;
    *f = q;
    return 1;
}

static int pit_wave_action(Phrase *f, int *kind, int *period) {
    static const char *const change[] = {"设置为", "设置成", "设为", "改成", "改为", "切到", "切换为", "为", NULL};
    Phrase q = *f;
    if (!take(&q, "8254")) return 0;
    take(&q, "计数器0");
    take(&q, "OUT0");
    if (!take(&q, "方波周期") || !any(&q, change) || !time_ms(&q, period, 0)) return 0;
    *kind = CA_PIT_WAVE;
    *f = q;
    return 1;
}

static int delay_action(Phrase *f, int *kind, int *slot, int *duration) {
    static const char *const start[] = {"重新启动", "重新开始", "启动", "开始", "安排", NULL};
    static const char *const stop[] = {"取消", "停止", "撤销", NULL};
    static const char *const length[] = {"设为", "设定为", "时长为", "时长", "为", ":", NULL};
    static const char *const complete[] = {"至少等待", "不少于", "至少", NULL};
    Phrase q = *f, value;
    int selected = 1, ms = 0, act, full = 0;

    if (any(&q, stop)) {
        if (!delay_slot(&q, &selected)) return 0;
        act = CA_DELAY_CANCEL;
    } else {
        if (!any(&q, start)) return 0;
        value = q;
        if (delay_slot(&q, &selected)) {
            any(&q, length);
            full = any(&q, complete);
            time_ms(&q, &ms, 0);
        }
        if (!ms) {
            selected = 1;
            q = value;
            if (any(&q, delay_names)) {
                any(&q, length);
                full = any(&q, complete);
                if (!time_ms(&q, &ms, 0)) return 0;
            } else {
                full = any(&q, complete);
                if (!time_ms(&q, &ms, 0) || !any(&q, delay_names)) return 0;
            }
        }
        if ((unsigned)ms > COMBO_DELAY_MAX_MS) return 0;
        act = full ? CA_DELAY_ARM_FULL : CA_DELAY_ARM;
    }
    *kind = act;
    *slot = selected;
    *duration = ms;
    *f = q;
    return 1;
}

static int periodic_action_head(Phrase *f, int *kind, int *extra) {
    Phrase q = *f;
    int act, mode = 0;
    take(&q, "将");
    take(&q, "把");
    if (any(&q, periodic_start)) act = CA_PERIODIC_ARM;
    else if (any(&q, periodic_stop)) act = CA_PERIODIC_CANCEL;
    else {
        act = CA_PERIODIC_PAUSE;
        if (take(&q, "暂停或继续")) mode = COMBO_PERIODIC_TOGGLE;
        else if (take(&q, "暂停")) mode = COMBO_PERIODIC_PAUSE;
        else if (take(&q, "继续") || take(&q, "恢复")) mode = COMBO_PERIODIC_RESUME;
        else return 0;
    }
    *f = q;
    *kind = act;
    *extra = mode;
    return 1;
}

static int periodic_action(Phrase *f, int *kind, int *slot, int *extra) {
    Phrase q = *f;
    int act, selected, setting, by;
    if (!periodic_action_head(&q, &act, &setting) || !periodic_slot(&q, &selected)) return 0;
    if (act == CA_PERIODIC_ARM) {
        take(&q, ",");
        by = take(&q, "以");
        if (!by && !any(&q, periodic_interval)) return 0;
        if (!by && !take(&q, "设为") && !take(&q, "取")) take(&q, "为");
        if (named_variable(&q, &setting)) {
            if (!take(&q, "毫秒") && !take(&q, "MS")) return 0;
            setting = -setting;
        } else if (!time_ms(&q, &setting, 0) || (unsigned)setting > COMBO_PERIODIC_MAX_MS) return 0;
        if (by && !take(&q, "为间隔") && !take(&q, "为周期")) return 0;
    }
    *f = q;
    *kind = act;
    *slot = selected;
    *extra = setting;
    return 1;
}

static int periodic_action_intent(Phrase f) {
    int act, extra;
    return periodic_action_head(&f, &act, &extra) && any(&f, periodic_names);
}

static int external_pulses(Phrase *f, int *count) {
    Phrase q = *f;
    int pulses;
    if (!decimal(&q, &pulses, NULL) || (unsigned)pulses < COMBO_EXT_MIN_PULSES ||
        (unsigned)pulses > COMBO_EXT_MAX_PULSES) return 0;
    take(&q, "个");
    take(&q, "有效");
    if (!take(&q, "脉冲")) return 0;
    *count = pulses;
    *f = q;
    return 1;
}

static int external_action(Phrase *f, const Proposal *p, int *kind, int *count, int *source) {
    static const char *const start[] = {"重新开始外部脉冲计数", "启动外部脉冲计数", "开始外部脉冲计数",
        "启动外部计数", "开始外部计数", "开始本轮脉冲计数", "开始新一轮脉冲计数",
        "重新开始一轮", "开始新一轮", NULL};
    Phrase q = *f;
    int pulses = p->external_count;
    if (!p->external_source) return 0;
    if (take(&q, "按") && !external_pulses(&q, &pulses)) return 0;
    if (!pulses || !any(&q, start)) return 0;
    *kind = CA_EXT_ARM;
    *count = pulses;
    *source = p->external_source;
    *f = q;
    return 1;
}

static int adc_bound_batch_size(Phrase *f, int *count, int *repeat) {
    Phrase q = *f;
    int n, continuous;
    if (take(&q, "单次收集")) continuous = 0;
    else if (take(&q, "连续收集每批")) continuous = 1;
    else return 0;
    if (!decimal(&q, &n, NULL) || n < 1 || n > (int)COMBO_ADC_BATCH_MAX ||
        !take(&q, "个") || !take(&q, "有效")) return 0;
    take(&q, "ADC");
    if (!take(&q, "样本") && !take(&q, "采样值")) return 0;
    *count = n;
    *repeat = continuous;
    *f = q;
    return 1;
}

static int adc_bound_batch_action(Phrase *f, int *kind, int *count, int *options) {
    Phrase q = *f;
    int session, repeat;
    if (!take(&q, "在") || !any(&q, adc_session_names) ||
        !adc_session_number(&q, &session) || !take(&q, "内") ||
        !adc_bound_batch_size(&q, count, &repeat)) return 0;
    *kind = CA_ADC_BATCH_START;
    *options = combo_adc_batch_options((unsigned)repeat, (unsigned)session);
    *f = q;
    return 1;
}

static int adc_bound_batch_intent(Phrase f) {
    return take(&f, "在") && any(&f, adc_session_names);
}

static int action(Phrase *f, ComboRule *r, const Proposal *p) {
    static const char *const blink[] = {"闪烁数码管", "数码管闪烁", "闪烁显示", "闪屏", NULL};
    static const char *const left[] = {"向左移", "左移", "向D7移", NULL};
    static const char *const right[] = {"向右移", "右移", "向D0移", NULL};
    Phrase q = *f, base;
    int selected, n = 0, width = 0, act = CA_COUNT;
    const ComboSpec *spec = &p->draft;
    take(&q, "将");
    take(&q, "把");
    if (fixed_action(&q, r, spec)) { *f = q; return 1; }
    base = q;
    if (adc_band_mean_action(&q, r->event, &act, &n) ||
        typed_display(&q, &act, &n, &width) || literal_display(&q, &act, &n, &width) ||
        clear_display_slot(&q, &act, &n, &width) ||
        clock_action(&q, &act, &n) ||
        arithmetic_action(&q, &act, &n, &width) || variable_action(&q, &act, &n, &width) ||
        segmented_display(&q, &act, &n, &width) ||
        zone_action(&q, r->event, &act, &n, &width) || sram_capture_action(&q, &act, &n, &width) ||
        sram_group_read_action(&q, &act, &n, &width) ||
        sram_record_action(&q, &act, &n, &width) ||
        sram_action(&q, &act, &n) ||
        pit_wave_action(&q, &act, &n) || delay_action(&q, &act, &n, &width) ||
        adc_session_action(&q, &act, &n, &width) || adc_bound_batch_action(&q, &act, &n, &width) ||
        periodic_action(&q, &act, &n, &width) ||
        external_action(&q, p, &act, &n, &width)) {
        /* Keep the explicitly specified positions and addresses. */
    } else if (any(&q, blink)) {
        if (!recurring_event(r->event)) return 0;
        act = CA_DISPLAY_BLINK;
        n = 2;
    } else if (take(&q, "数码管向左移") || take(&q, "数码管左移") ||
               take(&q, "数码管向右移") || take(&q, "数码管右移")) {
        size_t direction_len = (size_t)(q.p - base.p);
        Phrase direction = {base.p, base.p + direction_len, NULL};
        selected = take(&direction, "数码管向左移") || take(&direction, "数码管左移") ? -1 : 1;
        take(&q, "动");
        if (!decimal(&q, &n, NULL) || n < 1 || n > 5 || !take(&q, "位")) return 0;
        take(&q, "并");
        if (take(&q, "循环")) width = 1;
        else if (!take(&q, "补空白") && !take(&q, "补空")) return 0;
        n *= selected;
        act = CA_DISPLAY_SHIFT;
    } else if (take(&q, "数码管显示") || take(&q, "显示")) {
        if (!display_digits(&q, &n, &width)) return 0;
        act = CA_DISPLAY_TEXT;
    } else if (take(&q, "LED") || take(&q, "流水灯")) {
        if (take(&q, "输出") || take(&q, "显示") || take(&q, "置为")) {
            if (!number(&q, &n) || n > 255) return 0;
            act = CA_LED_SET;
        } else {
            if (any(&q, left)) selected = 1;
            else if (any(&q, right)) selected = -1;
            else return 0;
            take(&q, "动");
            if (!decimal(&q, &n, NULL) || n < 1 || n > 7 || !take(&q, "位")) return 0;
            n *= selected;
            if (take(&q, "并补零") || take(&q, "补零") || take(&q, "空位补0")) act = CA_LED_SHIFT_ZERO;
            else {
                if (!take(&q, "并循环")) take(&q, "循环");
                act = CA_LED_SHIFT;
            }
        }
    } else if (take(&q, "仅点亮D") || take(&q, "只亮D")) {
        if (!decimal(&q, &n, NULL) || n > 7) return 0;
        n = 1 << n;
        act = CA_LED_SET;
    } else if (take(&q, "点亮D") || take(&q, "熄灭D") || take(&q, "翻转D")) {
        Phrase operation = {base.p, q.p, NULL};
        if (take(&operation, "点亮D")) width = 1;
        else if (take(&operation, "翻转D")) width = 2;
        if (!decimal(&q, &n, NULL) || n > 7) return 0;
        n = 1 << n;
        act = CA_LED_BITS;
    } else if (take(&q, "切换DAC为") || take(&q, "DAC选择") || take(&q, "DAC波形选择")) {
        if (!waveform(&q, &n)) return 0;
        act = CA_DAC_SELECT;
    } else if (take(&q, "DAC输出") || take(&q, "向DAC输出")) {
        if (waveform(&q, &n)) {
            if (!take(&q, "下一个样点") && !take(&q, "样点") && !recurring_event(r->event)) return 0;
            act = CA_DAC_STEP;
        } else {
            if (!number(&q, &n) || n > 255) return 0;
            act = CA_DAC_SET;
        }
    } else if (take(&q, "计数值") || take(&q, "计数变量") || take(&q, "变量")) {
        if (take(&q, "置为") || take(&q, "设为") || take(&q, "=")) {
            if (!number(&q, &n) || n > 65535) return 0;
            act = CA_VALUE_SET;
        } else if (take(&q, "清零")) act = CA_VALUE_SET;
        else if (take(&q, "递增")) { n = 1; act = CA_VALUE_ADD; }
        else if (take(&q, "递减")) { n = -1; act = CA_VALUE_ADD; }
        else {
            if (take(&q, "加")) selected = 1;
            else if (take(&q, "减")) selected = -1;
            else return 0;
            if (!number(&q, &n) || n > 32767) return 0;
            n *= selected;
            act = CA_VALUE_ADD;
        }
    } else {
        int explicit_timer;
        q = base;
        explicit_timer = take(&q, "计时");
        if (take(&q, "减")) selected = -1;
        else if (take(&q, "加")) selected = 1;
        else selected = 0;
        if (selected != 0 && decimal(&q, &n, NULL) && n == 1 &&
            (take(&q, "秒") || explicit_timer)) {
            if (spec->timer_first == spec->timer_last ||
                (selected > 0) != (spec->timer_last > spec->timer_first)) return 0;
            act = CA_TIMER_STEP;
            n = 0;
        }
    }
    if (act == CA_COUNT || !ends_action(q)) return 0;
    *f = q;
    r->action = act;
    r->arg = n;
    r->extra = width;
    return 1;
}

static int assign(Proposal *p, unsigned index, int *field, int value) {
    if ((p->configured & (1u << index)) && *field != value) return 0;
    p->configured |= 1u << index;
    *field = value;
    return 1;
}

static ComboSourceSpan original_span(const Proposal *p, const char *lo, const char *hi);

static int assign_setting(Proposal *p, unsigned index, int *field, int value, int kind, Phrase phrase) {
    ComboSettingSource *setting;
    if (!assign(p, index, field, value)) return 0;
    if (p->trace) {
        setting = &p->trace->setting[kind];
        if (setting->source.begin == setting->source.end) {
            setting->source = original_span(p, phrase.p, phrase.end);
            setting->value = value;
        }
    }
    return 1;
}

static int seconds(Phrase *f, int *out) {
    Phrase q = *f;
    int value;
    if (time_ms(&q, &value, 0)) {
        if (value % 1000 != 0 || value / 1000 > 5999) return 0;
        *out = value / 1000;
        *f = q;
        return 1;
    }
    if (!decimal(&q, &value, NULL) || value > 5999) return 0;
    /* Zero seconds is allowed here, despite zero periods being invalid. */
    take(&q, "秒");
    *out = value;
    *f = q;
    return 1;
}

static unsigned aux_range_bit(int slot) {
    return 1u << (slot + 10);
}

static int aux_range(Phrase q, int *start, int *end) {
    int first, last, direction = 0;
    if (take(&q, "计时范围") || take(&q, "范围")) {
        if (!take(&q, ":")) take(&q, "=");
        take(&q, "从");
    } else if (!take(&q, "从")) return 0;
    if (!seconds(&q, &first)) return 0;
    if (take(&q, "倒计时") || take(&q, "倒数")) direction = -1;
    else if (take(&q, "正计时") || take(&q, "正数")) direction = 1;
    if ((!take(&q, "到") && !take(&q, "至") && !take(&q, "~")) ||
        !seconds(&q, &last) || first == last ||
        (direction == -1 && first < last) || (direction == 1 && first > last)) return 0;
    take(&q, "停止");
    if (q.p != q.end) return 0;
    *start = first;
    *end = last;
    return 1;
}

static int set_aux_range(Proposal *p, int slot, int first, int last) {
    int index = slot - 2;
    unsigned flag = aux_range_bit(slot);
    if ((p->configured & flag) &&
        (p->draft.aux_first[index] != first || p->draft.aux_last[index] != last))
        return 0;
    p->configured |= flag;
    p->draft.aux_first[index] = first;
    p->draft.aux_last[index] = last;
    return 1;
}

static int aux_clock_config(Proposal *p, Phrase q) {
    int slot, first, last;
    return aux_clock(&q, &slot) && aux_range(q, &first, &last) &&
           set_aux_range(p, slot, first, last);
}

static int timer_config(Proposal *p, Phrase q) {
    Phrase original = q;
    int first, last = 0, direction, n;
    if (take(&q, "计时范围") || take(&q, "计时从") || take(&q, "倒计时从") ||
        take(&q, "正计时从") || take(&q, "从")) {
        if (!seconds(&q, &first)) return 0;
        if (take(&q, "到") || take(&q, "至") || take(&q, "~")) {
            if (!seconds(&q, &last)) return 0;
            take(&q, "停止");
        } else if (take(&q, "倒计时") || take(&q, "开始倒计时")) last = 0;
        else return 0;
    } else {
        q = original;
        if (take(&q, "倒计时")) direction = -1;
        else if (take(&q, "正计时")) direction = 1;
        else direction = 0;
        if (direction) {
            if (!seconds(&q, &n)) return 0;
        } else {
            if (!seconds(&q, &n)) return 0;
            if (take(&q, "倒计时")) direction = -1;
            else if (take(&q, "正计时")) direction = 1;
            else return 0;
        }
        first = direction == -1 ? n : 0;
        last = direction == 1 ? n : 0;
    }
    if (q.p != q.end || first == last) return 0;
    if ((p->configured & (1u << 9)) &&
        (p->draft.timer_first != first || p->draft.timer_last != last)) return 0;
    p->configured |= 1u << 9;
    p->draft.timer_first = first;
    p->draft.timer_last = last;
    return 1;
}

static int external_config(Proposal *p, Phrase f) {
    static const char *const links[] = {"接到", "接至", "接", "->", "→", NULL};
    static const char *const finish[] = {"OUT0才发中断", "OUT0发中断", "OUT0产生中断",
        "由OUT0发出中断", "触发终点中断", NULL};
    static const char *const ignore[] = {"之后忽略额外脉冲", "以后忽略多余脉冲",
        "到达终点后忽略额外脉冲", "完成后忽略额外脉冲", NULL};
    Phrase q = f;
    int source = kk_source(&q), count;
    if (source && any(&q, links)) {
        if (take(&q, "8254")) take(&q, "的");
        if (!take(&q, "CLK0")) return 0;
        if (take(&q, "并")) {
            if (!take(&q, "作为外部时钟")) return 0;
        } else take(&q, "作为外部时钟");
        return q.p == q.end && assign_setting(p, 14, &p->external_source, source,
                                             COMBO_SETTING_CLK0_SOURCE, f);
    }

    q = f;
    take(&q, "每轮");
    if (take(&q, "累计") || take(&q, "计满") || take(&q, "外部计数的目标为")) {
        if (!external_pulses(&q, &count)) return 0;
        if (q.p < q.end && (!take(&q, "后") || !any(&q, finish))) return 0;
        return q.p == q.end && assign(p, 15, &p->external_count, count);
    }
    if (!p->external_source || !p->external_count) return 0;
    return (any(&q, finish) || any(&q, ignore)) && q.p == q.end;
}

static int hardware(Proposal *p, Phrase f) {
    static const char *const source[][4] = {
        {"8254OUT0", "8254 OUT0", "OUT0", NULL},
        {"ADC EOC", "ADCEOC", "EOC", NULL},
        {"KK1+", "KK1", NULL}, {"KK2+", "KK2", NULL}
    };
    static const char *const chip[][4] = {
        {"8255", "PPI", NULL}, {"8254", "PIT", NULL},
        {"ADC0809", "0809", "ADC", NULL}, {"DAC0832", "0832", "DAC", NULL}
    };
    static const char *const links[] = {"接到", "接至", "接", "使用", "选", "->", "→", "=", ":", NULL};
    Phrase q;
    int i, n;
    unsigned attached;
    for (attached = 0; attached < p->attached_ranges; ++attached)
        if (p->attached_range[attached] == f.p) return p->attached_valid[attached];
    if (aux_clock_config(p, f) || external_config(p, f)) return 1;
    for (i = 0; i < 4; ++i) {
        q = f;
        if (any(&q, source[i]) && any(&q, links) && take(&q, "MIR") &&
            decimal(&q, &n, NULL) && (n == 6 || n == 7) && q.p == q.end)
            return assign_setting(p, (unsigned)(i + 4), &p->draft.route[i], n,
                                  COMBO_SETTING_OUT0_MIR + i, f);
    }
    for (i = 0; i < 4; ++i) {
        q = f;
        if (any(&q, chip[i]) && any(&q, links) && take(&q, "IOY") &&
            decimal(&q, &n, NULL) && n <= 3 && q.p == q.end)
            return assign_setting(p, (unsigned)i, &p->draft.io[i], n, COMBO_SETTING_PPI_IOY + i, f);
    }
    q = f;
    if (take(&q, "ADC")) {
        if (!take(&q, "采用") && !take(&q, "使用")) take(&q, "方式");
        take(&q, ":");
        if (take(&q, "PA7查询") || take(&q, "查询") || take(&q, "轮询")) n = 1;
        else if (take(&q, "EOC中断") || take(&q, "EOC 中断") || take(&q, "中断")) n = 2;
        else if (take(&q, "软件延时") || take(&q, "延时")) n = 0;
        else return 0;
        take(&q, "方式");
        if (q.p == q.end)
            return assign_setting(p, 8, &p->draft.adc_mode, n, COMBO_SETTING_ADC_MODE, f);
        return 0;
    }
    q = f;
    if (take(&q, "SRAM") && (take(&q, "字数") || take(&q, "长度"))) {
        take(&q, ":");
        take(&q, "=");
        if (decimal(&q, &n, NULL) && n > 0 && n <= 8192) {
            take(&q, "个");
            take(&q, "字");
            if (q.p == q.end) return assign(p, 10, &p->draft.sram_words, n);
        }
        return 0;
    }
    q = f;
    if (take(&q, "SRAM") && (take(&q, "偏移") || take(&q, "起始偏移"))) {
        take(&q, ":");
        take(&q, "=");
        if (number(&q, &n) && n <= 16382 && q.p == q.end)
            return assign(p, 11, &p->draft.sram_offset, n);
        return 0;
    }
    return timer_config(p, f);
}

static void append_note(Proposal *p, const char *text, size_t size) {
    if (p->notes_full) return;
    if (size >= p->cap - p->used) {
        p->notes_full = 1;
        return;
    }
    memcpy(p->notes + p->used, text, size);
    p->used += size;
    p->notes[p->used] = '\0';
}

static void note(Proposal *p, const char *s) { append_note(p, s, strlen(s)); }

static ComboSourceSpan original_span(const Proposal *p, const char *lo, const char *hi) {
    ComboSourceSpan span;
    while (hi > lo && spaces(hi[-1])) --hi;
    span.begin = p->norm.original[lo - p->norm.text];
    span.end = p->norm.original[hi - p->norm.text];
    return span;
}

typedef struct {
    const char *name, *end;
    int kind, target;
} NameStatement;

static int name_target(Phrase *f, int kind, NameStatement *statement) {
    Phrase q = *f;
    int target, first, width;
    q.names = NULL;
    if ((!kind || kind == COMBO_NAME_CLOCK) && aux_clock(&q, &target)) kind = COMBO_NAME_CLOCK;
    else if ((!kind || kind == COMBO_NAME_DISPLAY) && display_slot(&q, &first, &width)) {
        kind = COMBO_NAME_DISPLAY;
        target = ((1 << width) - 1) << (first - 1);
    } else if ((!kind || kind == COMBO_NAME_VARIABLE) && named_variable(&q, &target)) kind = COMBO_NAME_VARIABLE;
    else if ((!kind || kind == COMBO_NAME_KEY) && key_event(&q, &target)) kind = COMBO_NAME_KEY;
    else return 0;
    statement->kind = kind;
    statement->target = target;
    f->p = q.p;
    return 1;
}

static int statement_name(Phrase *f, NameStatement *statement, int leading) {
    Phrase q = *f;
    const char *end;
    int quoted = take(&q, "\"");
    statement->name = q.p;
    for (end = q.p; end < q.end; ++end) {
        if (quoted ? *end == '"' : (leading && (*end == '=' || *end == ':'))) break;
    }
    if ((quoted && end == q.end) || end == q.p) return 0;
    statement->end = end;
    while (statement->end > statement->name && spaces(statement->end[-1])) --statement->end;
    q.p = end + quoted;
    trim(&q);
    *f = q;
    return statement->name < statement->end;
}

static int read_name_statement(Phrase f, NameStatement *statement) {
    static const char *const naming[] = {"命名为", "称为", "称作", "叫作", "记作", NULL};
    static const char *const links[] = {"=", ":", "对应", "表示", "是", NULL};
    static const char *const reserved_values[] = {"ADC十进制采样值", "ADC采样值", "ADC读数", "ADC值", "ADC",
        "采样值", "采样结果", "计数值", "变量值", "变量", "当前秒数", "计时值", "秒数", "T1", NULL};
    Phrase q = f, name;
    NameStatement reserved;
    int kind = COMBO_NAME_ANY;

    if (!take(&q, "把")) take(&q, "将");
    if (!name_target(&q, COMBO_NAME_ANY, statement) || !any(&q, naming) ||
        !statement_name(&q, statement, 0) || q.p != q.end) {
        q = f;
        if (take(&q, "计时器别名")) kind = COMBO_NAME_CLOCK;
        else if (take(&q, "显示区别名")) kind = COMBO_NAME_DISPLAY;
        else if (take(&q, "按键别名")) kind = COMBO_NAME_KEY;
        else if (take(&q, "变量别名")) kind = COMBO_NAME_VARIABLE;
        if (!statement_name(&q, statement, 1) || !any(&q, links) ||
            !name_target(&q, kind, statement) || q.p != q.end) return 0;
    }
    name.p = statement->name;
    name.end = statement->end;
    name.names = NULL;
    /* Canonical identifiers cannot be rebound. */
    if (name_target(&name, COMBO_NAME_ANY, &reserved) && name.p == name.end) return 0;
    name.p = statement->name;
    if ((name.end - name.p == 1 && key_value(*name.p) >= 0) ||
        any(&name, condition_intro)) return 0;
    name.p = statement->name;
    if (any(&name, reserved_values) && name.p == name.end) return 0;
    return 1;
}

static void trace_fragment(ComboSourceSpan *spans, unsigned *count, unsigned *omitted,
                           ComboSourceSpan span) {
    if (*count < COMBO_TRACE_FRAGMENT_LIMIT) spans[(*count)++] = span;
    else ++*omitted;
}

static void unknown(Proposal *p, const char *lo, const char *hi) {
    char prefix[80];
    unsigned line = 1, i;
    ComboSourceSpan span;
    while (hi > lo && (spaces(hi[-1]) || separator(hi[-1]))) --hi;
    if (lo >= hi) return;
    span = original_span(p, lo, hi);
    if (p->trace)
        trace_fragment(p->trace->pending, &p->trace->pending_count, &p->trace->pending_omitted, span);
    for (i = 0; i < span.begin; ++i) if (p->norm.input[i] == '\n' ||
        (p->norm.input[i] == '\r' && p->norm.input[i + 1] != '\n')) ++line;
    sprintf(prefix, "第 %u 行待补：「", line);
    note(p, prefix);
    append_note(p, p->norm.input + span.begin, span.end - span.begin);
    note(p, "」\r\n");
    p->partial = 1;
}

static void collect_name_statement(Proposal *p, Phrase f) {
    NameStatement name;
    ComboSourceSpan spelling, source;
    int status;
    if (!read_name_statement(f, &name)) return;
    spelling = original_span(p, name.name, name.end);
    source = original_span(p, f.p, f.end);
    status = combo_name_define(&p->names, name.kind, p->norm.input + spelling.begin,
                               spelling.end - spelling.begin, name.target, source);
    if (status == COMBO_NAME_AMBIGUOUS) {
        note(p, "同一名称有不同的目标，引用该名称的要求待核对。\r\n");
        unknown(p, f.p, f.end);
    } else if (status != COMBO_NAME_OK) {
        note(p, "名称无效或数量超过上限，请核对别名声明。\r\n");
        unknown(p, f.p, f.end);
    }
}

static const char *const position_clock[] = {"左计时器", "右计时器"};

static void collect_position_clocks(Proposal *p) {
    const ComboNameBinding *other;
    const char *spelling;
    size_t width;
    int position, slot;
    for (position = 0; position < 2; ++position) {
        spelling = strstr(p->norm.text, position_clock[position]);
        width = strlen(position_clock[position]);
        if (!spelling || combo_name_lookup(&p->names, COMBO_NAME_CLOCK,
                position_clock[position], width, NULL) != COMBO_NAME_UNKNOWN) continue;
        slot = position + 2;
        if (combo_name_lookup(&p->names, COMBO_NAME_CLOCK, position_clock[1-position],
                strlen(position_clock[1-position]), &other) == COMBO_NAME_OK && other->target == slot)
            slot = 5 - slot;
        if (combo_name_define(&p->names, COMBO_NAME_CLOCK, spelling, width, slot,
                original_span(p, spelling, spelling + width)) != COMBO_NAME_OK)
            unknown(p, spelling, spelling + width);
    }
}

static void reserve_bound_variables(Proposal *p) {
    unsigned i;
    char *label;
    for (i = 0; i < p->names.count; ++i) {
        const ComboNameBinding *name = &p->names.binding[i];
        if (name->ambiguous || name->kind != COMBO_NAME_VARIABLE) continue;
        label = p->draft.var_name[name->target-1];
        if (*label) continue;
        if (strlen(name->name) < COMBO_VAR_NAME_CAP) strcpy(label, name->name);
        else sprintf(label, "V%d", name->target);
    }
}

static void flush_unused(Proposal *p, const char *end) {
    if (p->unused && !p->event_used) unknown(p, p->unused, end);
    p->unused = NULL;
}

static void discard_event_group(Proposal *p, const char *start, const char *end) {
    if (p->group_start) {
        start = p->group_start;
        if (p->trace)
            memset(&p->trace->rule[p->group_rows], 0,
                   (size_t)(p->draft.rows - p->group_rows) * sizeof(p->trace->rule[0]));
        memset(&p->rule_anchor[p->group_rows], 0,
               (size_t)(p->draft.rows - p->group_rows) * sizeof(p->rule_anchor[0]));
        p->draft.rows = p->group_rows;
    } else if (p->unused) start = p->unused;
    p->unused = NULL;
    p->trailing_guard = NULL;
    unknown(p, start, end);
}

static void finish_guarded_actions(Proposal *p, const char *end) {
    int first = p->guard_action_first - 1, i, action_guard = 0, relative_dac = 0;
    const ComboRule *head;
    p->guard_action_first = 0;
    if (first < 0 || first + 1 >= p->draft.rows) return;
    head = &p->draft.rule[first];
    for (i = first; i < p->draft.rows; ++i) {
        const ComboRule *row = &p->draft.rule[i];
        if (row->event != head->event || row->event_arg != head->event_arg) return;
        action_guard |= !same_branch_guard(&p->current, row);
        relative_dac |= (head->event == CE_PERIOD || head->event == CE_RUN_PERIOD) &&
            row->action == CA_DAC_TABLE_STEP;
    }
    if (action_guard) {
        const size_t count = (size_t)(p->draft.rows - first);
        if (p->trace) memset(&p->trace->rule[first], 0, count * sizeof p->trace->rule[0]);
        memset(&p->rule_anchor[first], 0, count * sizeof p->rule_anchor[0]);
        p->draft.rows = first;
        unknown(p, p->guard_clause ? p->guard_clause : p->group_start, end);
        p->partial = 1;
        note(p, "同一条件下的动作含独立运行条件，请分别写明各动作的条件或确认整组执行方式。\r\n");
        return;
    }
    if (relative_dac) return;
    for (i = first + 1; i < p->draft.rows; ++i) {
        ComboRule *row = &p->draft.rule[i];
        row->event = CE_CHAIN;
        row->event_arg = 0;
        clear_guard(row);
    }
}

static void reset_event(Proposal *p, const char *end) {
    if (p->trailing_guard) discard_event_group(p, p->trailing_guard, end);
    flush_unused(p, end);
    finish_guarded_actions(p, end);
    memset(&p->current, 0, sizeof(p->current));
    memset(&p->event_source, 0, sizeof(p->event_source));
    memset(&p->guard_source, 0, sizeof(p->guard_source));
    p->have_event = 0;
    p->event_used = 0;
    p->guard_grouped = 0;
    p->guard_clause = NULL;
    p->group_start = NULL;
    p->group_rows = p->draft.rows;
}

static void invalid_guard(Proposal *p, Phrase fragment) {
    discard_event_group(p, fragment.p, fragment.end);
    reset_event(p, fragment.p);
    p->guard_invalid = 1;
}

static int attached_requirement(const Proposal *p) {
    return p->guard_invalid || p->current.condition != CC_ALWAYS || (p->have_event && !p->event_used);
}

static int retain_attached_structure(Proposal *p, const char *start, const char *end) {
    Phrase whole = {start, end, &p->names};
    if (!attached_requirement(p)) return 0;
    invalid_guard(p, whole);
    note(p, "该结构仍附带未处理的触发或条件，请核对整组要求。\r\n");
    return 1;
}

static int unresolved_tail(Phrase f) {
    static const char *const restrictions[] = {
        "或者", "或", "还是", "除非", "但仅", "但只", "前提是", "不得", "禁止", "不要",
        "不执行", "不输出", "不能输出", "不允许", "未经", "否则", NULL
    };
    take(&f, "实际上");
    return any(&f, restrictions);
}

static int sentence_choice(Phrase f) {
    if (!take(&f, "两者") && !take(&f, "二者")) take(&f, "两个动作");
    return take(&f, "二选一") || take(&f, "只能选其一") || take(&f, "只选其中之一");
}

static int continuation_after_semicolon(const Proposal *p, const char *next, const char *end) {
    const char *raw = p->norm.input + p->norm.original[next - p->norm.text - 1];
    Phrase tail = {next, end, &p->names};
    if (*raw != ';' && strncmp(raw, "；", strlen("；"))) return 0;
    trim(&tail);
    return sentence_choice(tail) || take(&tail, "前提是") || take(&tail, "但仅") ||
           take(&tail, "但只") || take(&tail, "除非");
}

static int distance_kind(int condition) {
    return condition == CC_TIME_LEFT_LE || condition == CC_TIME_LEFT_GE;
}

static void phrase(Proposal *p, Phrase f, int declaration_allowed) {
    static const char *const glue[] = {
        "然后", "并且", "同时", "以及", "并", "且", "再", "随后", "接着", "、", "则", "才", "就", "让", "时", NULL
    };
    ComboRule row;
    NameStatement definition;
    Phrase q;
    const char *rest;
    int fresh_condition = 0, linked_tail = 0, link, matched, grouped;
    trim(&f);
    if (f.p == f.end) return;
    if (declaration_allowed && read_name_statement(f, &definition)) return;
    if (hardware(p, f)) {
        if (p->trace)
            trace_fragment(p->trace->hardware, &p->trace->hardware_count, &p->trace->hardware_omitted,
                           original_span(p, f.p, f.end));
        return;
    }
    if (p->have_event && !p->event_used && p->current.condition != CC_ALWAYS) {
        q = f;
        link = condition_join(&q);
        row = p->current;
        if (link != CL_SINGLE && p->guard_grouped && q.p == q.end) {
            invalid_guard(p, f);
            return;
        }
        if (link != CL_SINGLE && condition(&q, &row)) {
            if (p->current.logic != CL_SINGLE) {
                invalid_guard(p, f);
                return;
            }
            p->current.logic = link;
            p->current.condition2 = row.condition;
            p->current.condition_arg2 = row.condition_arg;
            if (p->trace) p->guard_source.end = original_span(p, f.p, q.p).end;
            fresh_condition = 1;
            f = q;
        }
    }
    while (f.p < f.end) {
        rest = f.p;
        row = p->current;
        q = f;
        if (sentence_choice(f)) {
            if (p->sentence_start) {
                p->group_start = p->sentence_start;
                p->group_rows = p->sentence_rows;
            }
            invalid_guard(p, f);
            note(p, "请先选定该句要求的动作。\r\n");
            return;
        }
        if (unresolved_tail(f)) {
            invalid_guard(p, f);
            note(p, "请明确同一触发下的条件、动作和值。备选动作和否定限制需先核对。\r\n");
            return;
        }
        if (event(&q, &row, p->external_source)) {
            int leading_guard = !p->have_event && p->unused &&
                p->current.condition != CC_ALWAYS;
            if (p->have_event && !p->event_used) {
                invalid_guard(p, f);
                return;
            }
            finish_guarded_actions(p, rest);
            if (!leading_guard) flush_unused(p, rest);
            if (!fresh_condition && !leading_guard) {
                clear_guard(&row);
                p->guard_grouped = 0;
                p->guard_clause = NULL;
                memset(&p->guard_source, 0, sizeof(p->guard_source));
            }
            if (p->trace) p->event_source = original_span(p, rest, q.p);
            p->group_start = leading_guard ? p->unused : rest;
            p->group_rows = p->draft.rows;
            p->current = row;
            p->have_event = 1;
            p->event_used = 0;
            p->unused = rest;
            f = q;
            continue;
        }
        if (adc_session_event_intent(f)) {
            invalid_guard(p, f);
            note(p, "ADC 确认需明确 1～4 号会话、门限、方向和首次确认策略。\r\n");
            return;
        }
        if (adc_band_intent(f)) {
            invalid_guard(p, f);
            note(p, "请明确 ADC 跨越的方向和门限。连续确认可写「ADC采样连续3次不低于128确认上穿时」，次数为 1～16。\r\n");
            return;
        }
        q = f;
        matched = guard(&q, &row, &grouped);
        if (matched == GUARD_INVALID) {
            invalid_guard(p, f);
            return;
        }
        if (matched == GUARD_VALID) {
            /* A new guard here could extend a group without an explicit link. */
            if (fresh_condition || (p->current.condition != CC_ALWAYS && p->have_event && !p->event_used)) {
                invalid_guard(p, f);
                return;
            }
            finish_guarded_actions(p, rest);
            p->guard_clause = p->have_event && p->event_used ? rest :
                (p->group_start ? p->group_start : rest);
            if (p->have_event && p->event_used) p->trailing_guard = rest;
            p->current = row;
            p->guard_grouped = grouped;
            if (p->trace) p->guard_source = original_span(p, rest, q.p);
            fresh_condition = 1;
            if (p->have_event) p->event_used = 0;
            if (!p->unused) p->unused = rest;
            f = q;
            continue;
        }
        if (any(&f, glue)) {
            linked_tail = p->have_event && p->event_used;
            if (linked_tail && f.p == f.end) {
                Phrase tail = {rest, f.end, f.names};
                invalid_guard(p, tail);
                return;
            }
            continue;
        }
        q = f;
        if (p->have_event && action(&q, &row, p)) {
            if (p->draft.rows >= COMBO_LIMIT) { p->overflow = 1; return; }
            if (p->current.condition != CC_ALWAYS && !p->guard_action_first)
                p->guard_action_first = p->draft.rows + 1;
            if (p->trace) {
                ComboRuleSource *source = &p->trace->rule[p->draft.rows];
                source->event = p->event_source;
                source->condition = p->guard_source;
                source->action = original_span(p, rest, q.p);
            }
            p->rule_anchor[p->draft.rows] = p->group_start;
            p->draft.rule[p->draft.rows++] = row;
            p->event_used = 1;
            p->trailing_guard = NULL;
            p->unused = NULL;
            fresh_condition = 0;
            linked_tail = 0;
            f = q;
            continue;
        }
        if (adc_band_mean_intent(f)) {
            invalid_guard(p, f);
            note(p, "本次确认样本均值请放在 ADC 阈值确认事件的动作中，并注明输出到 DAC 或写入 V1～V8。\r\n");
        } else if (adc_bound_batch_intent(f)) {
            invalid_guard(p, f);
            note(p, "会话批次需明确会话号、样本数和单次或连续收集方式。\r\n");
        } else if (adc_session_action_intent(f)) {
            invalid_guard(p, f);
            note(p, "请写明控制事件和 1～4 号会话，可用「重新开启ADC确认1号」或「关闭ADC确认1号」。\r\n");
        } else if (linked_tail || p->guard_action_first || p->trailing_guard ||
                   (p->guard_grouped && !p->event_used)) invalid_guard(p, f);
        else if (p->have_event && !p->event_used && p->unused &&
                 (gesture_kind(p->current.event) || p->current.event == CE_PERIODIC_SLOT ||
                  periodic_action_intent(f))) {
            unknown(p, p->unused, f.end);
            p->unused = NULL;
            reset_event(p, f.end);
        } else {
            unknown(p, rest, f.end);
            reset_event(p, rest);
        }
        return;
    }
}

static void initialize(Proposal *p) {
    int i;
    p->draft.active = 1;
    p->draft.adc_mode = 2;
    p->draft.timer_first = 0;
    p->draft.timer_last = 30;
    p->draft.sram_words = 16;
    for (i = 0; i < 4; ++i) p->draft.io[i] = i;
}

static int timer_condition(int c) {
    return c == CC_RUNNING || c == CC_PAUSED || c == CC_TIME_GE ||
           c == CC_TIME_LE || c == CC_TIMER_IDLE || c == CC_TIMER_DONE || distance_kind(c);
}

static int adc_condition(int c, int arg) {
    return c == CC_ADC_GE || c == CC_ADC_LT || c == CC_ADC_VALID ||
           c == CC_ADC_BUSY || c == CC_ADC_FAILED ||
           (c == CC_COMPARE_OPERANDS && combo_compare_uses_adc(arg));
}

static int sram_condition(int c) {
    return c == CC_SRAM_OK || c == CC_SRAM_BAD || c == CC_SRAM_BUSY;
}

static unsigned clock_slot_mask(int slot) {
    return slot >= 2 && slot <= 3 ? 1u << (slot - 2) : 0;
}

static unsigned clock_condition(int kind, int slot) {
    return kind >= CC_CLOCK_RUNNING && kind <= CC_CLOCK_DONE ? clock_slot_mask(slot) : 0;
}

static void link_gesture_cutoffs(Proposal *p) {
    unsigned cutoff[COMBO_GESTURE_KEYS] = {0};
    unsigned conflicts = 0, defaults = 0, key, hold_ms, gap_ms, kind;
    int i;
    for (i = 0; i < p->draft.rows; ++i) {
        const ComboRule *r = &p->draft.rule[i];
        kind = gesture_kind(r->event);
        if (kind != COMBO_GESTURE_LONG && kind != COMBO_GESTURE_REPEAT) continue;
        if (!combo_gesture_unpack(kind, r->event_arg, &key, &hold_ms, &gap_ms)) continue;
        if (cutoff[key] && cutoff[key] != hold_ms) conflicts |= 1u << key;
        cutoff[key] = hold_ms;
    }
    for (i = 0; i < p->draft.rows; ++i) {
        ComboRule *r = &p->draft.rule[i];
        if (r->event != CE_KEY_SHORT || !combo_gesture_unpack(COMBO_GESTURE_SHORT, r->event_arg,
                &key, &hold_ms, &gap_ms)) continue;
        if (conflicts & (1u << key)) continue;
        if (cutoff[key]) combo_gesture_pack(COMBO_GESTURE_SHORT, key, cutoff[key], 0, &r->event_arg);
        else defaults++;
    }
    if (defaults) note(p, "未写明同键长按阈值时，短按以 500 毫秒为界，并在松开后触发。\r\n");
    if (conflicts) {
        note(p, "同一按键有不同的长按或连发起始时间，请核对阈值。\r\n");
        p->partial = 1;
    }
}

static void runtime_targets(int condition, int argument, unsigned *periodic, unsigned *delay, unsigned *phase) {
    unsigned slot, state, bit;
    if (!combo_runtime_state_unpack(condition, argument, &slot, &state, NULL)) return;
    bit = 1u << (slot - 1u);
    if (condition == CC_PERIODIC_STATE) *periodic |= bit;
    else {
        *delay |= bit;
        if (state == COMBO_RUNTIME_DELAY_PHASE) *phase |= bit;
    }
}

static int adc_completion_event(int event_kind) {
    return event_kind == CE_ADC_DONE || event_kind == CE_ADC_TIMEOUT ||
        event_kind == CE_ADC_BATCH_DONE || event_kind == CE_ADC_BAND;
}

static int adc_initial_producer(const ComboSpec *spec) {
    int i, trigger = CE_COUNT;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *r = &spec->rule[i];
        if (!combo_group_member(r->event)) trigger = r->event;
        if (r->action == CA_ADC_START && trigger != CE_COUNT && !adc_completion_event(trigger)) return 1;
    }
    return 0;
}

static int adc_session_requirements(Proposal *p) {
    ComboAdcBandPlan watched;
    ComboAdcBand band;
    unsigned controls = 0, arms = 0, watches = 0, id, bit;
    int i;
    char line[200];
    memset(&watched, 0, sizeof(watched));
    for (i = 0; i < p->draft.rows; ++i) {
        const ComboRule *r = &p->draft.rule[i];
        const char *error;
        if (r->action == CA_ADC_BAND_SESSION) {
            bit = 1u << (r->arg - 1);
            controls |= bit;
            if (r->extra == COMBO_ADC_BAND_SESSION_ARM) arms |= bit;
        }
        if (r->event != CE_ADC_BAND || !combo_adc_band_decode_confirm(r->event_arg, &band, NULL) || !band.session)
            continue;
        watches |= 1u << (band.session - 1);
        error = combo_adc_band_watch(&watched, r->event_arg);
        if (error) {
            note(p, error);
            note(p, "\r\n");
            p->partial = 1;
        }
    }
    if (!(controls | watches)) return 0;
    if (!(p->configured & (1u << 8))) {
        note(p, "待补 ADC 完成方式，请明确 EOC 中断、PA7 查询或软件延时。\r\n");
        p->partial = 1;
    }
    if (!adc_initial_producer(&p->draft)) {
        note(p, "待补启动 ADC 采样的规则，例如按键启动或指定周期任务到期后启动首次采样。\r\n");
        p->partial = 1;
    }
    for (id = 1; id <= COMBO_ADC_BAND_SESSION_LIMIT; ++id) {
        bit = 1u << (id - 1u);
        if ((controls & ~watches) & bit)
            sprintf(line, "待补 ADC 确认%u号的阈值确认事件。\r\n", id);
        else if ((watches & ~arms) & bit)
            sprintf(line, "待补重新开启 ADC 确认%u号的触发事件。\r\n", id);
        else continue;
        note(p, line);
        p->partial = 1;
    }
    return 1;
}

static void defaults_note(Proposal *p) {
    char line[180];
    int i, uses_timer = 0, uses_adc = 0, uses_sram = 0, timeout = 0, uses_external = 0;
    unsigned aux = 0, periodic_used = 0, periodic_armed = 0;
    unsigned delay_used = 0, delay_phase_used = 0, delay_armed = 0, delay_full_armed = 0;
    for (i = 0; i < p->draft.rows; ++i) {
        const ComboRule *r = &p->draft.rule[i];
        const int second = r->logic == CL_SINGLE ? CC_ALWAYS : r->condition2;
        const int third = r->logic >= CL_AND3 ? r->condition3 : CC_ALWAYS;
        if (r->action == CA_EXT_ARM) uses_external = 1;
        if (r->event == CE_PERIODIC_SLOT) periodic_used |= 1u << (r->event_arg - 1);
        if (r->action == CA_PERIODIC_ARM) periodic_armed |= 1u << (r->arg - 1);
        if (r->action == CA_PERIODIC_PAUSE || r->action == CA_PERIODIC_CANCEL)
            periodic_used |= 1u << (r->arg - 1);
        if (r->action == CA_DELAY_ARM || r->action == CA_DELAY_ARM_FULL) delay_armed |= 1u << (r->arg - 1);
        if (r->action == CA_DELAY_ARM_FULL) delay_full_armed |= 1u << (r->arg - 1);
        runtime_targets(r->condition, r->condition_arg, &periodic_used, &delay_used, &delay_phase_used);
        runtime_targets(second, r->condition_arg2, &periodic_used, &delay_used, &delay_phase_used);
        runtime_targets(third, r->condition_arg3, &periodic_used, &delay_used, &delay_phase_used);
        if (r->event == CE_TIMER_DONE || r->event == CE_RUN_PERIOD ||
            r->action <= CA_TIMER_STEP || r->action == CA_TIMER_STOP ||
            r->action == CA_DISPLAY_TIME || r->action == CA_DISPLAY_TIME_AT ||
            r->action == CA_DISPLAY_SECONDS_AT ||
            timer_condition(r->condition) || timer_condition(second) || timer_condition(third)) uses_timer = 1;
        if (r->event == CE_CLOCK_DONE) aux |= clock_slot_mask(r->event_arg);
        if (r->action >= CA_CLOCK_START && r->action <= CA_CLOCK_SHOW) aux |= clock_slot_mask(r->arg);
        aux |= clock_condition(r->condition, r->condition_arg);
        aux |= clock_condition(second, r->condition_arg2);
        aux |= clock_condition(third, r->condition_arg3);
        if (r->event == CE_ADC_DONE || r->event == CE_ADC_BAND || r->action == CA_ADC_START || r->action == CA_DISPLAY_ADC ||
            r->event == CE_ADC_TIMEOUT || r->action == CA_ADC_CANCEL ||
            r->action == CA_DISPLAY_ADC_AT || r->action == CA_DISPLAY_ADC_HEX_AT ||
            r->action == CA_LED_ADC || r->action == CA_DAC_ADC || r->action == CA_SRAM_LOG_ADC ||
            r->action == CA_VALUE_ADC || r->action == CA_VAR_ADC ||
            r->action == CA_VAR_MAX_ADC || r->action == CA_VAR_ACC_ADC ||
            ((r->action == CA_SRAM_RECORD_STORE || r->action == CA_SRAM_RECORD_APPEND ||
              r->action == CA_SRAM_RECORD_STORE_VAR) &&
             r->extra == COMBO_SRAM_VALUE_ADC) ||
            (r->action == CA_SRAM_CAPTURE_FIELDS && combo_sram_capture_adc(r->arg, r->extra)) ||
            (r->action == CA_VAR_ARITHMETIC && combo_arith_uses_adc(r->extra)) ||
            adc_condition(r->condition, r->condition_arg) || adc_condition(second, r->condition_arg2) ||
            adc_condition(third, r->condition_arg3)) uses_adc = 1;
        if (r->event == CE_ADC_TIMEOUT) timeout = 1;
        if (r->event == CE_SRAM_DONE || r->action == CA_SRAM_VERIFY || r->action == CA_SRAM_LOG_ADC ||
            r->action == CA_SRAM_LOAD_VALUE || r->action == CA_SRAM_STORE_VALUE ||
            sram_condition(r->condition) || sram_condition(second) || sram_condition(third)) uses_sram = 1;
        if ((r->action == CA_SRAM_LOAD_VALUE || r->action == CA_SRAM_STORE_VALUE) &&
            r->arg >= p->draft.sram_words) {
            sprintf(line, "第 %d 条规则的 SRAM 索引超出当前长度。请核对 SRAM 字数及索引。\r\n", i + 1);
            note(p, line);
            p->partial = 1;
        }
    }
    for (i = 0; (unsigned)i < COMBO_PERIODIC_SLOTS; ++i) {
        if (!((periodic_used & ~periodic_armed) & (1u << i))) continue;
        sprintf(line, "待补周期任务%d的启动动作和间隔。\r\n", i + 1);
        note(p, line);
        p->partial = 1;
    }
    for (i = 0; (unsigned)i < COMBO_DELAY_SLOTS; ++i) {
        const unsigned bit = 1u << i;
        if ((delay_phase_used & ~delay_full_armed) & bit)
            sprintf(line, "待补单次延时%d的至少等待启动规则，才能判断是否在等待新边沿。\r\n", i + 1);
        else if ((delay_used & ~delay_armed) & bit)
            sprintf(line, "待补单次延时%d的启动动作和时长。\r\n", i + 1);
        else continue;
        note(p, line);
        p->partial = 1;
    }
    if (uses_timer && !(p->configured & (1u << 9))) {
        sprintf(line, "待核对默认计时起止值 %d～%d 秒。可单写「计时从 %d 到 %d 秒」。\r\n",
                p->draft.timer_first, p->draft.timer_last, p->draft.timer_first, p->draft.timer_last);
        note(p, line);
        p->partial = 1;
    }
    for (i = 2; i <= 3; ++i) {
        if (!(aux & clock_slot_mask(i)) || (p->configured & aux_range_bit(i))) continue;
        sprintf(line, "待核对 T%d 默认计时范围 10 到 0 秒。可单写「T%d从 5 到 0 秒」。\r\n", i, i);
        note(p, line);
        p->partial = 1;
    }
    if (!adc_session_requirements(p) && uses_adc && !(p->configured & (1u << 8)))
        note(p, "待核对默认 ADC EOC 中断方式及配线。\r\n");
    if (timeout && p->draft.adc_mode == 0) {
        note(p, "ADC 超时事件需要 PA7 查询或 EOC 中断方式，请核对 ADC 方式。\r\n");
        p->partial = 1;
    }
    if (uses_sram && !(p->configured & ((1u << 10) | (1u << 11))))
        note(p, "待核对默认 SRAM 偏移 0、长度 16 字。\r\n");
    if (p->external_count && !p->external_source) {
        note(p, "待核对外部脉冲来源。可单写「KK1+接8254的CLK0」。\r\n");
        p->partial = 1;
    } else if (p->external_source && !uses_external) {
        note(p, "待补外部脉冲计数的启动事件和数量。可写「按A键按6个脉冲开始新一轮」。\r\n");
        p->partial = 1;
    } else if (uses_external) {
        note(p, "外部计数按实际 CLK0 脉冲数计算。请核对 OUT0 的 MIR 路由。\r\n");
    }
}

/* Keep an interval after a comma attached to a bare periodic start. An
 * unsupported tail must not become a separate fixed-period event. */
static int periodic_comma(const char *start, const char *comma, const char *end) {
    Phrase next = {comma + 1, end, NULL};
    const char *p;
    int quote = 0, selected;
    trim(&next);
    if (!any(&next, periodic_interval)) return 0;
    for (p = start; p < comma; ++p) {
        Phrase head = {p, comma, NULL};
        if (*p == '"') quote = !quote;
        if (quote || !any(&head, periodic_start) || !any(&head, periodic_names)) continue;
        take(&head, "第");
        if (decimal(&head, &selected, NULL)) take(&head, "号");
        if (head.p == head.end) return 1;
    }
    return 0;
}

static int adc_band_comma(const char *start, const char *comma, const char *end) {
    Phrase trigger = {start, end, NULL};
    int arg;
    take(&trigger, "当");
    return adc_band_event(&trigger, &arg) && trigger.p > comma;
}

static int next_fragment(const char **cursor, const char *end, Phrase *fragment, char *separator_out) {
    const char *q = *cursor, *start;
    int quote = 0, parentheses = 0;
    while (q < end && spaces(*q)) ++q;
    if (q == end) { *cursor = q; return 0; }
    start = q;
    while (q < end && (quote || !separator(*q) ||
                        (*q == ',' && (parentheses || periodic_comma(start, q, end) || adc_band_comma(start, q, end))) ||
                        (*q == '!' && q + 1 < end && q[1] == '='))) {
        if (*q == '"') quote = !quote;
        else if (!quote && *q == '(') ++parentheses;
        else if (!quote && *q == ')' && parentheses) --parentheses;
        ++q;
    }
    fragment->p = start;
    fragment->end = q;
    *separator_out = q == end ? '\0' : *q;
    *cursor = q == end ? q : q + 1;
    while (fragment->end > start && spaces(fragment->end[-1])) --fragment->end;
    return 1;
}

static void collect_attached_ranges(Proposal *p, const char *cursor, const char *end) {
    Phrase fragment, q;
    ComboRule start;
    int slot = 0, op, first, last;
    unsigned index;
    char delimiter;
    fragment.names = &p->names;
    while (next_fragment(&cursor, end, &fragment, &delimiter)) {
        q = fragment;
        if (slot && (take(&q, "从") || take(&q, "范围") || take(&q, "计时范围"))) {
            index = p->attached_ranges;
            if (index < COMBO_LIMIT) {
                p->attached_range[index] = fragment.p;
                p->attached_valid[index] = aux_range(fragment, &first, &last) &&
                                           set_aux_range(p, slot, first, last);
                ++p->attached_ranges;
            }
        }
        slot = 0;
        q = fragment;
        if (delimiter == ',' && event(&q, &start, 0) &&
            (start.event == CE_BOOT || start.event == CE_KEY) && clock_action(&q, &op, &slot) &&
            op == CA_CLOCK_START && q.p == q.end) continue;
        slot = 0;
    }
}

typedef struct {
    ComboWaveSequence sequence;
    Phrase heading, pulse, period[COMBO_WAVE_SEQUENCE_LIMIT], ending, reset;
    const char *end;
} WavePrompt;

static int wave_boundary(Phrase f) {
    return f.p == f.end || separator(*f.p);
}

static int wave_next_clause(Phrase *f) {
    int found = 0;
    while (f->p < f->end && separator(*f->p)) {
        ++f->p;
        trim(f);
        found = 1;
    }
    return found;
}

typedef struct {
    ComboDisplayScroll settings;
    Phrase initial, motion, reset;
    const char *end;
    int method_choice;
} ScrollPrompt;

static void optional_item_number(Phrase *f) {
    Phrase q = *f;
    int n;
    if (take(&q, "(") && decimal(&q, &n, NULL) && take(&q, ")")) *f = q;
}

static int scroll_clock_method(Phrase *f) {
    Phrase q = *f;
    int hardware = 0;
    take(&q, "使用");
    if (!take(&q, "软件延时")) {
        if (!take(&q, "8254")) return 0;
        while (take(&q, "\r") || take(&q, "\n")) {}
        if (!take(&q, "定时")) return 0;
        hardware = 1;
    }
    *f = q;
    return 1 + hardware;
}

static int scroll_clock_annotation(Phrase *f, int *choice) {
    Phrase q = *f;
    int method, other = 0;
    if (!take(&q, "(")) return 1;
    take(&q, "可用");
    method = scroll_clock_method(&q);
    if (!method) return 0;
    take(&q, ",");
    if (take(&q, "也可用") || take(&q, "或者") || take(&q, "或")) {
        other = scroll_clock_method(&q);
        if (!other) return 0;
    }
    if ((method != 2 && other != 2) || !take(&q, ")")) return 0;
    *choice = !!other;
    *f = q;
    return 1;
}

static int scroll_reset(Phrase *f, int *key) {
    static const char *const reset[] = {"回到初始位置", "恢复初始位置", "返回起始位置", "复位显示", NULL};
    Phrase q = *f;
    int selected;
    if (!key_event(&q, &selected)) return 0;
    take(&q, "后");
    if (!any(&q, reset) || !wave_boundary(q)) return 0;
    *key = selected;
    *f = q;
    return 1;
}

static int read_scroll_prompt(Phrase q, ScrollPrompt *scroll) {
    static const char *const periods[] = {"每隔", "每过", "每", NULL};
    static const char *const subjects[] = {"这组数字", "显示内容", "数字", "它", NULL};
    static const char *const right[] = {"向右移动", "右移", NULL};
    static const char *const left[] = {"向左移动", "左移", NULL};
    static const char *const holds[] = {"移到边缘后保持", "到边缘后保持", "保持", NULL};
    ComboDisplayScroll *settings = &scroll->settings;
    Phrase next;
    int initial, width, repeated, digits, steps, parentheses;
    memset(scroll, 0, sizeof(*scroll));
    settings->reset_key = -1;
    optional_item_number(&q);
    scroll->initial.p = q.p;
    if (!take(&q, "上电时")) take(&q, "启动时");
    if (!display_slot(&q, &initial, &width) || !take(&q, "显示") ||
        !display_digits(&q, &settings->content, &settings->content_width) ||
        width != settings->content_width) return 0;
    scroll->initial.end = q.p;

    if (!wave_next_clause(&q)) return 0;
    scroll->motion.p = q.p;
    if (!any(&q, periods) || !time_ms(&q, &settings->period_ms, 0) ||
        !scroll_clock_annotation(&q, &scroll->method_choice)) return 0;
    if (display_digits(&q, &repeated, &digits)) {
        if (repeated != settings->content || digits != settings->content_width) return 0;
    } else any(&q, subjects);
    if (any(&q, right)) {
        settings->direction = 1;
        settings->first = initial;
        settings->width = 7 - initial;
    } else if (any(&q, left)) {
        settings->direction = -1;
        settings->first = 1;
        settings->width = initial + width - 1;
    } else return 0;
    if (settings->width <= width || !decimal(&q, &steps, NULL) || steps != 1 || !take(&q, "位")) return 0;
    take(&q, "并");
    parentheses = take(&q, "(");
    if (take(&q, "循环")) settings->mode = COMBO_SCROLL_LOOP;
    else if (take(&q, "往返")) settings->mode = COMBO_SCROLL_BOUNCE;
    else if (any(&q, holds)) settings->mode = COMBO_SCROLL_HOLD;
    else return 0;
    if ((parentheses && !take(&q, ")")) || !wave_boundary(q)) return 0;
    scroll->motion.end = q.p;

    next = q;
    if (wave_next_clause(&next)) {
        scroll->reset.p = next.p;
        if (scroll_reset(&next, &settings->reset_key)) {
            scroll->reset.end = next.p;
            q = next;
        }
    }
    scroll->end = q.p;
    return 1;
}

typedef struct {
    ComboDigitForm settings;
    Phrase input, display, confirm, clear, result, full;
    const char *end;
    int explicit_maximum;
} KeypadPrompt;

static int keypad_boundary(Phrase q) {
    return wave_boundary(q) || take(&q, "、");
}

static int keypad_next_clause(Phrase *f) {
    return wave_next_clause(f) || take(f, "、");
}

static int keypad_width(Phrase *f, int *width, int *full) {
    static const char *const prefixes[] = {"用矩阵键盘输入", "用键盘输入", "从矩阵键盘输入",
        "从键盘输入", "通过矩阵键盘输入", "通过键盘输入", "输入", NULL};
    static const char *const digits[] = {"数字", "数值", "整数", "数", NULL};
    Phrase q = *f;
    int n, maximum;
    if (!any(&q, prefixes)) return 0;
    maximum = take(&q, "最多") || take(&q, "不超过") || take(&q, "至多");
    if (!decimal(&q, &n, NULL) || n < 1 || n > 6 || !take(&q, "位")) return 0;
    take(&q, "十进制");
    if (!any(&q, digits)) return 0;
    *width = n;
    *full = !maximum;
    *f = q;
    return 1;
}

static int keypad_display(Phrase *f, int *first, int width) {
    static const char *const values[] = {"正在输入的数字", "正在输入的值", "当前输入值", "当前输入",
        "输入的数字", "输入的数值", "输入值", "输入内容", NULL};
    Phrase q = *f;
    int position, display_width;
    if (display_slot(&q, &position, &display_width)) {
        if (!take(&q, "显示") || !any(&q, values)) return 0;
    } else if (!any(&q, values) || !display_slot(&q, &position, &display_width) ||
               !take(&q, "显示")) return 0;
    if (display_width != width || !keypad_boundary(q)) return 0;
    *first = position;
    *f = q;
    return 1;
}

static int keypad_result(Phrase *f, int *slot) {
    static const char *const results[] = {"确认结果", "确认值", "已确认值", "结果", NULL};
    static const char *const destination[] = {"写入", "存入", "保存到", "记录到", "送入", NULL};
    Phrase q = *f;
    take(&q, "确认后");
    if (!take(&q, "把")) take(&q, "将");
    any(&q, results);
    if (!any(&q, destination) || !named_variable(&q, slot) || !keypad_boundary(q)) return 0;
    *f = q;
    return 1;
}

static int keypad_key(Phrase *f, int *key, int *confirm, int *result) {
    static const char *const save[] = {"确认本次输入", "确认当前输入", "确认输入", "确认", "提交", NULL};
    static const char *const erase[] = {"清除当前输入", "清空当前输入", "清除编辑区", "清空输入",
        "清除输入", "清除", "清空", NULL};
    Phrase q = *f;
    int selected, is_confirm, result_slot = 0;
    if (key_event(&q, &selected)) {
        take(&q, "后");
        is_confirm = any(&q, save);
        if (!is_confirm && !any(&q, erase)) return 0;
        if (is_confirm && take(&q, "并") && !keypad_result(&q, &result_slot)) return 0;
    } else {
        is_confirm = take(&q, "确认键");
        if (!is_confirm && !take(&q, "清除键") && !take(&q, "清空键")) return 0;
        if (!take(&q, "为") && !take(&q, "=")) take(&q, ":");
        if (!key_event(&q, &selected)) {
            if (q.p == q.end || (selected = key_value(*q.p)) < 0) return 0;
            ++q.p;
            trim(&q);
        }
    }
    if (!keypad_boundary(q)) return 0;
    *key = selected;
    *confirm = is_confirm;
    *result = result_slot;
    *f = q;
    return 1;
}

static int keypad_full(Phrase *f, int width, int *full) {
    static const char *const required[] = {"只有输入满", "必须输入满", "需输满", "输满", NULL};
    static const char *const flexible[] = {"输入至少一位即可确认", "允许不足位数确认", "不满位也可确认", NULL};
    Phrase q = *f;
    int n, is_full = 1;
    if (any(&q, flexible)) is_full = 0;
    else if (!take(&q, "输满才能确认")) {
        if (!any(&q, required) || !decimal(&q, &n, NULL) || n != width || !take(&q, "位")) return 0;
        take(&q, "后");
        if (!take(&q, "才能确认") && !take(&q, "才可确认")) return 0;
    }
    if (!keypad_boundary(q)) return 0;
    *full = is_full;
    *f = q;
    return 1;
}

static int keypad_maximum(Phrase *f, int *maximum) {
    static const char *const subject[] = {"输入上限", "数值上限", "最大值", "上限", NULL};
    Phrase q = *f;
    int n;
    if (!any(&q, subject)) return 0;
    if (!take(&q, "为") && !take(&q, "=")) take(&q, ":");
    if (!number(&q, &n) || !keypad_boundary(q)) return 0;
    *maximum = n;
    *f = q;
    return 1;
}

static int keypad_configuration(Phrase f) {
    static const char *const options[] = {"输入上限", "数值上限", "最大值", "上限", "只有输入满",
        "必须输入满", "需输满", "输满", "确认键", "清除键", "清空键", NULL};
    return any(&f, options);
}

static int read_keypad_prompt(Phrase q, KeypadPrompt *prompt) {
    static const char *const titles[] = {"矩阵键盘数字输入", "键盘数字输入", "数字输入", NULL};
    static const int default_maximum[] = {0, 9, 99, 999, 9999, 99999, 999999};
    ComboDigitForm *settings = &prompt->settings;
    Phrase next, source;
    int selected, is_confirm, result, full, maximum, *key;
    memset(prompt, 0, sizeof(*prompt));
    settings->confirm_key = settings->clear_key = -1;
    optional_item_number(&q);
    prompt->input.p = q.p;
    if (any(&q, titles) && !take(&q, ":") && !keypad_next_clause(&q)) return 0;
    if (!keypad_width(&q, &settings->width, &settings->require_full)) return 0;
    settings->maximum = default_maximum[settings->width];
    prompt->input.end = q.p;
    if (!take(&q, "并") && !keypad_next_clause(&q)) return 0;
    take(&q, "并");
    prompt->display.p = q.p;
    if (!keypad_display(&q, &settings->first, settings->width)) return 0;
    prompt->display.end = q.p;
    for (;;) {
        next = q;
        if (!keypad_next_clause(&next)) break;
        source = next;
        if (keypad_key(&next, &selected, &is_confirm, &result)) {
            key = is_confirm ? &settings->confirm_key : &settings->clear_key;
            if (*key >= 0 && *key != selected) return 0;
            *key = selected;
            source.end = next.p;
            if (is_confirm) prompt->confirm = source;
            else prompt->clear = source;
            if (result) {
                if (settings->result_slot && settings->result_slot != result) return 0;
                settings->result_slot = result;
                prompt->result = source;
            }
        } else if (keypad_result(&next, &result)) {
            if (settings->result_slot && settings->result_slot != result) return 0;
            settings->result_slot = result;
            source.end = next.p;
            prompt->result = source;
        } else if (keypad_full(&next, settings->width, &full)) {
            if (prompt->full.p && settings->require_full != full) return 0;
            settings->require_full = full;
            source.end = next.p;
            prompt->full = source;
        } else if (keypad_maximum(&next, &maximum)) {
            if (prompt->explicit_maximum && settings->maximum != maximum) return 0;
            prompt->explicit_maximum = 1;
            settings->maximum = maximum;
        } else {
            if (keypad_configuration(next)) return 0;
            break;
        }
        q = next;
    }
    if (settings->confirm_key < 0 || settings->clear_key < 0) return 0;
    prompt->end = q.p;
    return 1;
}

#define COMBO_WAIT_ACTION_LIMIT 4
#define COMBO_WAIT_CONTROL_LIMIT 4

typedef struct {
    ComboRule rule;
    Phrase trigger, action;
} WaitControl;

typedef struct {
    ComboRule arm, done[COMBO_WAIT_ACTION_LIMIT];
    Phrase trigger, duration, timeout, condition, action[COMBO_WAIT_ACTION_LIMIT];
    WaitControl control[COMBO_WAIT_CONTROL_LIMIT];
    const char *end, *issue;
    int controls, actions;
} CompactWait;

static const char *const wait_again[] = {
    "重新开始延时", "重新开始等待", "重新开始计时", "重新计时", "重新延时", "重新等待", NULL
};

static int wait_event(Phrase *f, ComboRule *rule) {
    Phrase q = *f;
    take(&q, "当");
    if (!take(&q, "每次") && !take(&q, "每当")) take(&q, "每逢");
    if (take(&q, "收到") || take(&q, "每收到")) {
        if (!pulse_event(&q, &rule->event)) return 0;
        rule->event_arg = 0;
    } else if (!event(&q, rule, 0) || (rule->event != CE_BOOT && rule->event != CE_KEY &&
        rule->event != CE_KK1 && rule->event != CE_KK2 && rule->event != CE_ADC_DONE)) return 0;
    *f = q;
    return 1;
}

static int read_wait_control(Phrase *f, WaitControl *control) {
    static const char *const cancel[] = {"取消本次延时", "取消这次延时", "取消本次等待", "取消这次等待",
        "取消延时", "取消等待", "撤销延时", "撤销等待", "取消", NULL};
    Phrase q = *f;
    int key, bare_key = 0;
    memset(control, 0, sizeof(*control));
    control->trigger = q;
    if (!take(&q, "再次")) take(&q, "再");
    if (!wait_event(&q, &control->rule)) {
        q = *f;
        if (q.p == q.end || (key = key_value(*q.p)) < 0) return 0;
        ++q.p;
        trim(&q);
        control->rule.event = CE_KEY;
        control->rule.event_arg = key;
        bare_key = 1;
    } else if (control->rule.event == CE_BOOT) return 0;
    control->trigger.end = q.p;
    control->action = q;
    if (!bare_key && any(&q, wait_again)) control->rule.action = CA_DELAY_ARM_FULL;
    else {
        if (!take(&q, "可") && bare_key) return 0;
        if (!any(&q, cancel)) return 0;
        control->rule.action = CA_DELAY_CANCEL;
    }
    if (!wave_boundary(q)) return 0;
    control->action.end = q.p;
    *f = q;
    return 1;
}

static int same_wait_event(const ComboRule *a, const ComboRule *b) {
    return a->event == b->event && a->event_arg == b->event_arg;
}

static void add_wait_control(CompactWait *wait, const WaitControl *control) {
    int i;
    if (same_wait_event(&wait->arm, &control->rule)) {
        if (control->rule.action == CA_DELAY_CANCEL)
            wait->issue = "同一触发不能同时启动和取消这次等待。";
        return;
    }
    for (i = 0; i < wait->controls; ++i) {
        if (!same_wait_event(&wait->control[i].rule, &control->rule)) continue;
        if (wait->control[i].rule.action != control->rule.action)
            wait->issue = "同一触发不能同时重启和取消这次等待。";
        return;
    }
    if (wait->controls == COMBO_WAIT_CONTROL_LIMIT) {
        wait->issue = "这次等待的重启和取消触发过多，请拆开核对。";
    } else {
        wait->control[wait->controls++] = *control;
    }
}

static int used_delay_action(int kind) {
    return kind == CA_DELAY_ARM || kind == CA_DELAY_ARM_FULL || kind == CA_DELAY_CANCEL;
}

static int read_wait_actions(Phrase *f, const Proposal *p, CompactWait *wait) {
    static const char *const glue[] = {"并且", "然后", "同时", "以及", "并", "且", "再", "、", NULL};
    const char *cursor = f->p;
    Phrase part = *f, source;
    ComboRule step, initial;
    int grouped, status;
    char delimiter;
    memset(&initial, 0, sizeof(initial));
    initial.event = CE_DELAY_DONE;
    if (!next_fragment(&cursor, f->end, &part, &delimiter) || part.p == part.end) return 0;
    source = part;
    status = guard(&part, &initial, &grouped);
    if (status == GUARD_INVALID) return 0;
    if (status == GUARD_VALID) {
        source.end = part.p;
        wait->condition = source;
        if (part.p == part.end &&
            (delimiter != ',' || !next_fragment(&cursor, f->end, &part, &delimiter))) return 0;
        take(&part, "则");
    }
    for (;;) {
        if (wait->actions == COMBO_WAIT_ACTION_LIMIT) return 0;
        if (wait->actions) {
            memset(&step, 0, sizeof(step));
            step.event = CE_DELAY_DONE;
        } else step = initial;
        source = part;
        if (!action(&part, &step, p) || used_delay_action(step.action)) return 0;
        if (wait->actions) {
            if (step.condition != CC_ALWAYS || step.logic != CL_SINGLE) return 0;
            step.event = CE_CHAIN;
        }
        source.end = part.p;
        wait->action[wait->actions] = source;
        wait->done[wait->actions++] = step;
        if (part.p == part.end) break;
        if (!any(&part, glue)) return 0;
    }
    f->p = delimiter ? cursor - 1 : cursor;
    return 1;
}

static int read_compact_wait(Phrase q, const Proposal *p, CompactWait *wait) {
    static const char *const wait_words[] = {"等待", "延时", "等", NULL};
    static const char *const when_due[] = {"等待结束后", "等待到期后", "超时后", "到期后", NULL};
    Phrase next, due;
    WaitControl control;
    int full, duration;
    memset(wait, 0, sizeof(*wait));
    wait->trigger.p = q.p;
    if (!wait_event(&q, &wait->arm)) return 0;
    wait->trigger.end = q.p;
    take(&q, "先");
    wait->duration.p = q.p;
    full = take(&q, "至少等待") || any(&q, wait_again);
    if (!full) {
        if (!any(&q, wait_words)) return 0;
        full = take(&q, "至少") || take(&q, "不少于");
    }
    if (!time_ms(&q, &duration, 0) || (unsigned)duration > COMBO_DELAY_MAX_MS) return 0;
    if (!take(&q, "以后") && !take(&q, "之后")) take(&q, "后");
    wait->duration.end = q.p;
    next = q;
    wave_next_clause(&next);
    due = next;
    if (any(&next, when_due)) {
        wait->timeout = due;
        wait->timeout.end = next.p;
        q = next;
    }
    take(&q, ",");
    if (!take(&q, "再")) take(&q, "然后");
    if (!read_wait_actions(&q, p, wait)) return 0;
    wait->arm.action = full ? CA_DELAY_ARM_FULL : CA_DELAY_ARM;
    wait->arm.extra = duration;

    for (;;) {
        next = q;
        if (!wave_next_clause(&next) || !read_wait_control(&next, &control)) break;
        add_wait_control(wait, &control);
        q = next;
    }
    wait->end = q.p;
    return 1;
}

static int wave_list_separator(Phrase *f) {
    return take(f, "、") || take(f, ",") || take(f, "→") || take(f, "/");
}

static int wave_heading(Phrase *f, int *source) {
    static const char *const pulses[] = {"单次脉冲", "单脉冲", "脉冲", NULL};
    static const char *const change[] = {"切换", "改变", "调整", NULL};
    Phrase q = *f, from = q;
    int input;
    take(&q, "用");
    input = kk_source(&q);
    if (!input) q = from;
    else take(&q, "的");
    if (any(&q, pulses) && any(&q, change) && take(&q, "8254")) {
        take(&q, "计数器0");
        if (!take(&q, "方波周期")) return 0;
    } else {
        q = from;
        input = 0;
        if (!take(&q, "8254") ||
            (!take(&q, "分档方波") && !take(&q, "方波周期切换") && !take(&q, "方波换档")))
            return 0;
    }
    if (!wave_boundary(q)) return 0;
    *source = input;
    *f = q;
    return 1;
}

static int wave_initial(Phrase *f, int *period) {
    static const char *const starts[] = {"初始周期", "初始", "上电时", "启动时", NULL};
    static const char *const values[] = {"设为", "为", "输出", NULL};
    Phrase q = *f;
    if (!any(&q, starts)) return 0;
    any(&q, values);
    if (!time_ms(&q, period, 0)) return 0;
    take(&q, "的方波");
    if (!wave_boundary(q)) return 0;
    *f = q;
    return 1;
}

static int wave_ordinals(Phrase *f) {
    Phrase q = *f, next;
    int n = 0, stated, followed_by_times;
    if (take(&q, "前")) {
        if (!decimal(&q, &n, NULL) || n < 1 || n >= COMBO_WAVE_SEQUENCE_LIMIT ||
            !take(&q, "次")) return 0;
        *f = q;
        return n;
    }
    if (!take(&q, "第")) return 0;
    for (;;) {
        if (!decimal(&q, &stated, NULL) || stated != ++n || n >= COMBO_WAVE_SEQUENCE_LIMIT)
            return 0;
        followed_by_times = take(&q, "次");
        next = q;
        if (!wave_list_separator(&next)) break;
        take(&next, "第");
        if (!decimal(&next, &stated, NULL)) break;
        wave_list_separator(&q);
        take(&q, "第");
    }
    if (!followed_by_times) return 0;
    *f = q;
    return n;
}

static int wave_steps(Phrase *f, int *source, int *ordinals) {
    static const char *const repeat[] = {"每来一次", "每次", "每个", NULL};
    static const char *const pulses[] = {"单次脉冲", "单脉冲", "脉冲", "触发", NULL};
    static const char *const change[] = {"切换到", "切换为", "切到", "改为", "改成", "设为", NULL};
    Phrase q = *f;
    int input, first = kk_source(&q), n = wave_ordinals(&q);
    if (!n && !any(&q, repeat) && !first) return 0;
    input = first ? first : kk_source(&q);
    if (input) take(&q, "的");
    if (!any(&q, pulses)) return 0;
    take(&q, "之后");
    take(&q, "后");
    take(&q, "时");
    take(&q, "就");
    take(&q, "依次");
    take(&q, "将周期");
    if (!any(&q, change)) return 0;
    *ordinals = n;
    *source = input;
    *f = q;
    return 1;
}

static int wave_ending(Phrase *f, int last, int first_after_last, int *wrap) {
    static const char *const after[] = {"到最后一档后", "随后", "以后", "之后", NULL};
    Phrase q = *f;
    int specified;
    if (!any(&q, after)) {
        if (!take(&q, "从第") || !decimal(&q, &specified, NULL) ||
            specified != first_after_last || !take(&q, "次")) return 0;
        take(&q, "脉冲");
        if (!take(&q, "开始") && !take(&q, "起")) return 0;
    }
    if (take(&q, "保持")) {
        take(&q, "在");
        if (time_ms(&q, &specified, 0) && specified != last) return 0;
        take(&q, "不变");
        *wrap = 0;
    } else if (take(&q, "循环")) {
        take(&q, "切换");
        *wrap = 1;
    } else return 0;
    if (!wave_boundary(q)) return 0;
    *f = q;
    return 1;
}

static int wave_reset(Phrase *f, int initial, int *key) {
    static const char *const reset[] = {"恢复", "回到", "重新输出", NULL};
    static const char *const names[] = {"初始周期", "初始档", "初始方波", NULL};
    Phrase q = *f;
    int value, selected;
    if (!key_event(&q, &selected)) return 0;
    take(&q, "后");
    if (!any(&q, reset)) return 0;
    if (!any(&q, names) && (!time_ms(&q, &value, 0) || value != initial)) return 0;
    if (!wave_boundary(q)) return 0;
    *key = selected;
    *f = q;
    return 1;
}

static int read_wave_prompt(Phrase q, WavePrompt *wave) {
    ComboWaveSequence *sequence = &wave->sequence;
    const char *start;
    Phrase next;
    int chosen, n, i = 1;
    memset(wave, 0, sizeof(*wave));
    sequence->reset_key = -1;
    wave->heading.p = q.p;
    if (!wave_heading(&q, &sequence->source)) return 0;
    wave->heading.end = q.p;
    if (!wave_next_clause(&q)) return 0;
    wave->period[0].p = q.p;
    if (!wave_initial(&q, &sequence->period_ms[0])) return 0;
    wave->period[0].end = q.p;
    if (!wave_next_clause(&q)) return 0;
    wave->pulse.p = q.p;
    if (!wave_steps(&q, &chosen, &n)) return 0;
    wave->pulse.end = q.p;
    if (chosen && sequence->source && sequence->source != chosen) return 0;
    if (chosen) sequence->source = chosen;
    for (;;) {
        if (i >= COMBO_WAVE_SEQUENCE_LIMIT) return 0;
        start = q.p;
        if (!time_ms(&q, &sequence->period_ms[i], 0)) return 0;
        wave->period[i].p = start;
        wave->period[i++].end = q.p;
        next = q;
        if (!wave_list_separator(&next) || !time_ms(&next, &chosen, 0)) break;
        wave_list_separator(&q);
    }
    if ((n && n != i - 1) || !wave_boundary(q) || !wave_next_clause(&q)) return 0;
    sequence->count = i;
    wave->ending.p = q.p;
    if (!wave_ending(&q, sequence->period_ms[i-1], i, &sequence->wrap)) return 0;
    wave->ending.end = q.p;
    next = q;
    if (wave_next_clause(&next)) {
        start = next.p;
        if (wave_reset(&next, sequence->period_ms[0], &sequence->reset_key)) {
            wave->reset.p = start;
            wave->reset.end = next.p;
            q = next;
        }
    }
    wave->end = q.p;
    return 1;
}

static ComboSourceSpan wave_span(const Proposal *p, Phrase f) {
    ComboSourceSpan empty = {0, 0};
    return f.p ? original_span(p, f.p, f.end) : empty;
}

static void append_wave_prompt(Proposal *p, const WavePrompt *wave) {
    ComboWaveSequence sequence = wave->sequence;
    int first = p->draft.rows, i;
    const char *error;
    char line[180];
    if (!sequence.source) sequence.source = 1;
    error = combo_wave_sequence_expand(&p->draft, &sequence, NULL);
    if (error) {
        unknown(p, wave->heading.p, wave->end);
        note(p, error);
        note(p, "\r\n");
        return;
    }
    if (!wave->sequence.source) {
        if (sequence.reset_key >= 0)
            note(p, "待确认脉冲来源，当前候选暂用 KK1+。如用 KK2+，请在题面注明后重新识别。\r\n");
        else {
            sprintf(line, "待确认脉冲来源，当前候选暂用 KK1+。可将第 %d 条计数规则改为 KK2+。\r\n", first + 3);
            note(p, line);
        }
        p->partial = 1;
    }
    note(p, "8254 方波使用计数器 0，请核对 CLK0 接板载 18.432 kHz。\r\n");
    if (!p->trace) return;
    for (i = first; i < p->draft.rows; i++) {
        const ComboRule *row = &p->draft.rule[i];
        ComboRuleSource *trace = &p->trace->rule[i];
        int stage;
        if (i - first <= 1) {
            trace->event = wave_span(p, wave->heading);
            trace->action = wave_span(p, wave->period[0]);
        } else if (row->event == CE_KEY ||
                   (row->event == CE_CHAIN && p->draft.rule[i-1].event == CE_KEY)) {
            trace->event = trace->action = wave_span(p, wave->reset);
        } else if (row->action == CA_PIT_WAVE || row->action == CA_VAR_SET) {
            if (row->event == CE_CHAIN) stage = p->draft.rule[i-1].extra;
            else if (row->action == CA_VAR_SET) stage = row->extra;
            else stage = row->condition_arg & 65535;
            trace->event = wave_span(p, stage ? wave->pulse : wave->ending);
            trace->action = wave_span(p, wave->period[stage]);
        } else {
            trace->event = wave_span(p, wave->pulse);
            trace->action = wave_span(p, wave->ending);
        }
    }
}

static void append_scroll_prompt(Proposal *p, const ScrollPrompt *scroll) {
    int first = p->draft.rows, i;
    const char *error = combo_display_scroll_expand(&p->draft, &scroll->settings, NULL);
    if (error) {
        unknown(p, scroll->initial.p, scroll->end);
        note(p, error);
        note(p, "\r\n");
        return;
    }
    if (scroll->method_choice) note(p, "数码管移位采用题面允许的 8254 定时。\r\n");
    if (!p->trace) return;
    for (i = first; i < p->draft.rows; ++i) {
        const ComboRule *rule = &p->draft.rule[i];
        Phrase source = scroll->motion;
        if (i == first) source = scroll->initial;
        else if (rule->event == CE_KEY || rule->event == CE_CHAIN) source = scroll->reset;
        p->trace->rule[i].event = p->trace->rule[i].action = original_span(p, source.p, source.end);
    }
}

/* Reinsert a deferred expansion as a group so its chains stay adjacent. */
static void place_source_group(Proposal *p, int first, int count, const char *anchor) {
    ComboRule tail[COMBO_LIMIT];
    ComboRuleSource source[COMBO_LIMIT];
    int i, place = first;
    for (i = 0; i < first; ++i)
        if (p->rule_anchor[i] && p->rule_anchor[i] > anchor) { place = i; break; }
    if (place < first) {
        memcpy(tail, &p->draft.rule[first], (size_t)count * sizeof tail[0]);
        memmove(&p->draft.rule[place + count], &p->draft.rule[place],
                (size_t)(first - place) * sizeof tail[0]);
        memcpy(&p->draft.rule[place], tail, (size_t)count * sizeof tail[0]);
        memmove(&p->rule_anchor[place + count], &p->rule_anchor[place],
                (size_t)(first - place) * sizeof p->rule_anchor[0]);
        if (p->trace) {
            memcpy(source, &p->trace->rule[first], (size_t)count * sizeof source[0]);
            memmove(&p->trace->rule[place + count], &p->trace->rule[place],
                    (size_t)(first - place) * sizeof source[0]);
            memcpy(&p->trace->rule[place], source, (size_t)count * sizeof source[0]);
        }
    }
    for (i = 0; i < count; ++i) p->rule_anchor[place + i] = anchor;
}

static void place_source_rows(Proposal *p, int first, const char *anchor) {
    place_source_group(p, first, p->draft.rows - first, anchor);
}

static void append_keypad_prompt(Proposal *p, const KeypadPrompt *keypad) {
    ComboRuleSource *trace;
    int first = p->draft.rows, result;
    char line[160];
    const char *error;
    if (!keypad->explicit_maximum && keypad->settings.maximum > 65535)
        error = "五位或六位输入须指定不超过 65535 的数值上限。";
    else error = combo_digit_form_expand(&p->draft, &keypad->settings, NULL, NULL, &result);
    if (error) {
        unknown(p, keypad->input.p, keypad->end);
        note(p, error);
        note(p, "\r\n");
        return;
    }
    sprintf(line, "键盘输入显示区左补零，清除键只清空当前输入。确认值存入 V%d。\r\n", result);
    note(p, line);
    if (p->trace) {
        trace = &p->trace->rule[first];
        trace[0].event = trace[0].action = wave_span(p, keypad->display);
        trace[1].event = trace[1].action = wave_span(p, keypad->input);
        trace[2].event = wave_span(p, keypad->input);
        trace[2].action = wave_span(p, keypad->display);
        trace[3].event = wave_span(p, keypad->confirm);
        trace[3].condition = wave_span(p, keypad->full.p ? keypad->full : keypad->input);
        trace[3].action = wave_span(p, keypad->result.p ? keypad->result : keypad->confirm);
        trace[4].event = trace[4].action = wave_span(p, keypad->clear);
        trace[5].event = trace[5].action = wave_span(p, keypad->clear);
    }
    place_source_group(p, first, 1, keypad->display.p);
    place_source_group(p, first + 1, 1, keypad->input.p);
    place_source_group(p, first + 2, 1, keypad->input.p);
    place_source_group(p, first + 3, 1, keypad->confirm.p);
    place_source_group(p, first + 4, 2, keypad->clear.p);
}

static int free_delay_slot(const ComboSpec *spec, unsigned reserved) {
    unsigned used = reserved;
    int i, slot;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->event == CE_DELAY_DONE && row->event_arg >= 1 && (unsigned)row->event_arg <= COMBO_DELAY_SLOTS)
            used |= 1u << (row->event_arg - 1);
        if (used_delay_action(row->action) && row->arg >= 1 && (unsigned)row->arg <= COMBO_DELAY_SLOTS)
            used |= 1u << (row->arg - 1);
    }
    for (slot = 1; (unsigned)slot <= COMBO_DELAY_SLOTS; ++slot)
        if (!(used & (1u << (slot - 1)))) return slot;
    return 0;
}

static void append_compact_wait(Proposal *p, const CompactWait *wait) {
    ComboRule *row;
    ComboRuleSource *source;
    const WaitControl *control;
    int i, first = p->draft.rows, slot = free_delay_slot(&p->draft, 0);
    if (wait->issue || !slot || first + wait->actions + wait->controls + 1 > COMBO_LIMIT) {
        unknown(p, wait->trigger.p, wait->end);
        note(p, wait->issue ? wait->issue : slot ? "单次等待需要更多规则位置。" :
            "单次等待需要空闲延时槽，当前四个延时槽均在使用。");
        note(p, "\r\n");
        return;
    }
    row = &p->draft.rule[p->draft.rows++];
    *row = wait->arm;
    row->arg = slot;
    if (p->trace) {
        source = &p->trace->rule[first];
        source->event = wave_span(p, wait->trigger);
        source->action = wave_span(p, wait->duration);
    }
    for (i = 0; i < wait->actions; ++i) {
        row = &p->draft.rule[p->draft.rows++];
        *row = wait->done[i];
        if (i == 0) row->event_arg = slot;
        if (p->trace) {
            source = &p->trace->rule[p->draft.rows - 1];
            source->event = wave_span(p, wait->timeout.p ? wait->timeout : wait->duration);
            source->condition = wave_span(p, wait->condition);
            source->action = wave_span(p, wait->action[i]);
        }
    }
    place_source_rows(p, first, wait->trigger.p);
    for (i = 0; i < wait->controls; ++i) {
        control = &wait->control[i];
        first = p->draft.rows;
        row = &p->draft.rule[p->draft.rows++];
        *row = control->rule;
        row->arg = slot;
        if (row->action == CA_DELAY_ARM_FULL) row->extra = wait->arm.extra;
        if (p->trace) {
            source = &p->trace->rule[p->draft.rows - 1];
            source->event = wave_span(p, control->trigger);
            source->action = wave_span(p, control->action);
        }
        place_source_rows(p, first, control->trigger.p);
    }
}

static int display_action(int kind) {
    return (kind >= CA_DISPLAY_TIME && kind <= CA_DISPLAY_BLINK) ||
           (kind >= CA_DISPLAY_TIME_AT && kind <= CA_DISPLAY_SHIFT) ||
           kind == CA_DISPLAY_SECONDS_AT || kind == CA_DISPLAY_ADC_HEX_AT ||
           kind == CA_ZONE_BLINK || kind == CA_ZONE_FREEZE || kind == CA_ZONE_HOLD_VISIBLE ||
           kind == CA_VAR_SHOW || kind == CA_CLOCK_SHOW || kind == CA_DISPLAY_WINDOW;
}

static void append_position_clock_display(Proposal *p) {
    const ComboNameBinding *name[2];
    ComboRule *rule;
    int i, boot = -1, left, right, starts = 0;
    if (p->draft.rows > COMBO_LIMIT - 2) return;
    for (i = 0; i < 2; ++i)
        if (combo_name_lookup(&p->names, COMBO_NAME_CLOCK, position_clock[i],
                strlen(position_clock[i]), &name[i]) != COMBO_NAME_OK) return;
    left = name[0]->target;
    right = name[1]->target;
    if (left == right || left < 2 || right < 2 ||
        !(p->configured & aux_range_bit(left)) || !(p->configured & aux_range_bit(right))) return;

    for (i = 0; i < p->draft.rows; ++i) {
        rule = &p->draft.rule[i];
        if (rule->action == CA_CLOCK_START) starts |= (1 << rule->arg);
        if (!display_action(rule->action)) continue;
        if (boot >= 0 || rule->event != CE_BOOT || rule->action != CA_DISPLAY_TEXT || rule->extra != 6)
            return;
        boot = i;
    }
    if (boot < 0 || !(starts & (1 << left)) || !(starts & (1 << right))) return;
    if (p->draft.rule[boot].arg / 1000 != p->draft.aux_first[left-2] ||
        p->draft.rule[boot].arg % 1000 != p->draft.aux_first[right-2]) return;
    for (i = 0; i < 2; ++i) {
        int index = p->draft.rows++;
        rule = &p->draft.rule[index];
        memset(rule, 0, sizeof(*rule));
        rule->event = CE_PERIOD;
        rule->event_arg = 100;
        rule->action = CA_CLOCK_SHOW;
        rule->arg = name[i]->target;
        rule->extra = i ? 56 : 7;
        if (p->trace) {
            p->trace->rule[index].event = name[i]->source;
            p->trace->rule[index].action = p->trace->rule[boot].action;
        }
    }
    note(p, "已按六位初始显示与左、右计时器的起点对应关系，添加左右三位的定时刷新。\r\n");
}

static void append_dac_prompt(Proposal *p, const ComboDacPrompt *dac) {
    ComboRule *start, *step;
    const int first = p->draft.rows;
    char report[180];
    if (first > COMBO_LIMIT - 2) {
        unknown(p, dac->start.begin, dac->stop.end);
        note(p, "DAC 样点播放需要两条规则，当前规则空间不足。\r\n");
        return;
    }
    p->draft.dac_sample_count = dac->sample_count;
    memcpy(p->draft.dac_samples, dac->samples, dac->sample_count);
    start = &p->draft.rule[p->draft.rows++];
    memset(start, 0, sizeof(*start));
    start->event = dac->key < 0 ? CE_BOOT : CE_KEY;
    start->event_arg = dac->key < 0 ? 0 : dac->key;
    start->action = CA_DAC_TABLE_START;
    start->arg = (int)dac->cycles;
    start->extra = dac->stop_value;
    step = &p->draft.rule[p->draft.rows++];
    memset(step, 0, sizeof(*step));
    step->event = CE_PERIOD;
    step->event_arg = (int)dac->interval_ms;
    step->action = CA_DAC_TABLE_STEP;
    sprintf(report, "DAC 样点表 %u 点，%u ms/点，%u ms/轮，共 %u 轮。请在硬件页核对样点顺序。\r\n",
            dac->sample_count, dac->interval_ms, dac->cycle_ms, dac->cycles);
    note(p, report);
    if (p->trace) {
        p->trace->rule[first].event = original_span(p, dac->start.begin, dac->start.end);
        p->trace->rule[first].action = original_span(p, dac->repeats.begin, dac->stop.end);
        p->trace->rule[first + 1].event = original_span(p, dac->cycle.begin, dac->cycle.end);
        p->trace->rule[first + 1].action = original_span(p, dac->sample_list.begin, dac->sample_list.end);
    }
    place_source_group(p, first, 1, dac->start.begin);
    place_source_group(p, first + 1, 1, dac->cycle.begin);
}

#include "comboadcparse.inc"
#include "comboelseparse.inc"
#include "combomodeparse.inc"
#include "combokeyseqparse.inc"
#include "combowindowparse.inc"
#include "comboadcbatchscopeparse.inc"
#include "comboadcwindowparse.inc"

const char *combo_parse_traced(const char *utf8, ComboSpec *out, char *notes,
                               size_t cap, int *complete, ComboParseTrace *trace) {
    Proposal p;
    AdcPrompt adc = {0};
    AdcBoundResults bound_adc = {0};
    Phrase fragment;
    WavePrompt saved_wave, wave;
    ScrollPrompt saved_scroll[COMBO_LIMIT], scroll;
    KeypadPrompt saved_keypad, keypad;
    ModePrompt saved_modes[COMBO_VAR_LIMIT], mode;
    KeySequencePrompt saved_keys[COMBO_DELAY_SLOTS], keys;
    CompactWait saved_wait[COMBO_DELAY_SLOTS], wait;
    WindowPrompt saved_windows[COMBO_DELAY_SLOTS], window;
    AdcWindowPrompt saved_adc_windows[COMBO_ADC_BAND_SESSION_LIMIT], adc_window;
    ComboDacPrompt saved_dac, dac;
    ComboDacPromptStatus dac_status;
    const char *dac_issue, *dac_end;
    const char *q, *end, *recognized_end;
    char summary[160];
    char delimiter;
    int waves = 0, scrolls = 0, keypads = 0, dac_tables = 0, waits = 0, i;
    int modes = 0, mode_status;
    int key_sequences = 0, key_status;
    int windows = 0, window_status;
    int adc_windows = 0, adc_window_status;
    int defer_adc, before_adc_windows, added_adc_window, bound_windows = 0;
    int declaration_start = 1, declaration_allowed;
    size_t length;
    if (complete) *complete = 0;
    if (trace) memset(trace, 0, sizeof(*trace));
    if (!out || !notes || cap < 2) return "组合识别缺少输出缓冲区。";
    memset(&p, 0, sizeof(p));
    memset(&saved_dac, 0, sizeof(saved_dac));
    p.notes = notes;
    p.cap = cap;
    p.trace = trace;
    notes[0] = '\0';
    if (!normalize(&p.norm, utf8)) return "题面过长或含无效 UTF-8。";
    initialize(&p);
    q = p.norm.text;
    end = q + strlen(q);
    fragment.names = &p.names;
    while (next_fragment(&q, end, &fragment, &delimiter)) {
        if (declaration_start && delimiter != ',') collect_name_statement(&p, fragment);
        declaration_start = delimiter != ',';
    }
    collect_position_clocks(&p);
    reserve_bound_variables(&p);
    collect_attached_ranges(&p, p.norm.text, end);
    if (trace) trace->names = p.names;
    q = p.norm.text;
    while (next_fragment(&q, end, &fragment, &delimiter)) hardware(&p, fragment);
    if (!(p.configured & (1u << 9)) && strstr(p.norm.text, "倒计时") && !strstr(p.norm.text, "正计时")) {
        p.draft.timer_first = 30;
        p.draft.timer_last = 0;
    }
    q = p.norm.text;
    declaration_start = 1;
    while (next_fragment(&q, end, &fragment, &delimiter)) {
        Phrase remainder = {fragment.p, end, &p.names};
        ComboRule definition;
        if (delimiter == ';' && continuation_after_semicolon(&p, q, end)) delimiter = ',';
        if (!p.sentence_start) {
            p.sentence_start = fragment.p;
            p.sentence_rows = p.draft.rows;
        }
        declaration_allowed = declaration_start && delimiter != ',';
        declaration_start = delimiter != ',';
        recognized_end = NULL;
        if (adc_bound_completion(remainder, &p, &bound_adc, &recognized_end)) {
            reset_event(&p, fragment.p);
            memset(&adc.continuation, 0, sizeof adc.continuation);
            q = recognized_end;
            if (q < end && separator(*q)) ++q;
            declaration_start = 1;
            p.guard_invalid = 0;
            p.sentence_start = NULL;
            continue;
        }
        adc_window_status = read_adc_window_prompt(remainder, &p, &adc_window);
        if (adc_window_status != MODE_UNRELATED) {
            if (!retain_attached_structure(&p, adc_window.trigger.p, adc_window.end)) {
                if (adc_window_status == MODE_COMPLETE && (unsigned)adc_windows < COMBO_ADC_BAND_SESSION_LIMIT)
                    saved_adc_windows[adc_windows++] = adc_window;
                else {
                    unknown(&p, adc_window.trigger.p, adc_window.end);
                    note(&p, adc_window.issue ? adc_window.issue : "ADC 确认等待超过可用会话数量。");
                    note(&p, "\r\n");
                }
            }
            reset_event(&p, fragment.p);
            memset(&adc.continuation, 0, sizeof adc.continuation);
            q = adc_window.end;
            if (q < end && separator(*q)) {
                declaration_start = *q != ',';
                if (declaration_start) { p.guard_invalid = 0; p.sentence_start = NULL; }
                ++q;
            }
            continue;
        }
        window_status = read_window_prompt(remainder, &p, &window);
        if (window_status != MODE_UNRELATED) {
            if (!retain_attached_structure(&p, window.source[0].p, window.end)) {
                if (window_status == MODE_COMPLETE && (unsigned)windows < COMBO_DELAY_SLOTS)
                    saved_windows[windows++] = window;
                else {
                    unknown(&p, window.source[0].p, window.end);
                    note(&p, window.issue ? window.issue : "混合事件窗口超过可用延时槽，请分段整理。");
                    note(&p, "\r\n");
                }
            }
            reset_event(&p, fragment.p);
            memset(&adc.continuation, 0, sizeof adc.continuation);
            q = window.end;
            if (q < end && separator(*q)) {
                declaration_start = *q != ',';
                if (declaration_start) { p.guard_invalid = 0; p.sentence_start = NULL; }
                ++q;
            }
            continue;
        }
        key_status = read_key_sequence_prompt(remainder, &p, &keys);
        if (key_status != MODE_UNRELATED) {
            if (attached_requirement(&p)) {
                key_status = MODE_NEEDS_REVIEW;
                keys.issue = "顺序按键仍附带未处理的触发或条件，请核对整组要求。";
            }
            if (key_status == MODE_COMPLETE && (unsigned)key_sequences < COMBO_DELAY_SLOTS)
                saved_keys[key_sequences++] = keys;
            else {
                unknown(&p, keys.heading.p, keys.end);
                note(&p, keys.issue ? keys.issue : "顺序按键组超过可用延时槽，请分段整理。");
                note(&p, "\r\n");
            }
            reset_event(&p, fragment.p);
            memset(&adc.continuation, 0, sizeof adc.continuation);
            q = keys.end;
            if (q < end && separator(*q)) {
                declaration_start = *q != ',';
                if (declaration_start) { p.guard_invalid = 0; p.sentence_start = NULL; }
                ++q;
            }
            continue;
        }
        mode_status = read_mode_prompt(remainder, &p, &mode);
        if (mode_status != MODE_UNRELATED) {
            if (attached_requirement(&p)) {
                mode_status = MODE_NEEDS_REVIEW;
                mode.issue = "当前切换模式语法不接续前置事件或条件，请保留这些条件并分开核对。";
            }
            if (mode_status == MODE_COMPLETE && modes < COMBO_VAR_LIMIT) saved_modes[modes++] = mode;
            else {
                unknown(&p, mode.heading.p, mode.end);
                note(&p, mode.issue ? mode.issue : "切换模式组超过可用变量槽，请分段整理。");
                note(&p, "\r\n");
            }
            reset_event(&p, fragment.p);
            memset(&adc.continuation, 0, sizeof adc.continuation);
            q = mode.end;
            if (q < end && separator(*q)) {
                declaration_start = *q != ',';
                if (declaration_start) { p.guard_invalid = 0; p.sentence_start = NULL; }
                ++q;
            }
            continue;
        }
        if (!p.guard_invalid && consume_else_prompt(&p, remainder, &q)) {
            declaration_start = 1;
            p.sentence_start = NULL;
            memset(&adc.continuation, 0, sizeof adc.continuation);
            if (p.overflow) break;
            continue;
        }
        if (!p.guard_invalid && sram_record_definition(&remainder, &definition)) {
            reset_event(&p, fragment.p);
            if (p.draft.rows >= COMBO_LIMIT) {
                if (trace) memset(trace->rule, 0, sizeof(trace->rule));
                return "识别结果超过 64 条规则，请分段填写。";
            }
            if (trace) {
                ComboRuleSource *source = &trace->rule[p.draft.rows];
                source->action = original_span(&p, fragment.p, remainder.p);
            }
            p.draft.rule[p.draft.rows++] = definition;
            q = remainder.p;
            continue;
        }
        dac_status = combo_dac_prompt_read(fragment.p, end, &dac, &dac_end, &dac_issue);
        if (dac_status != COMBO_DAC_PROMPT_UNRELATED) {
            recognized_end = dac_end;
            ++dac_tables;
            if (dac_tables == 2) {
                if (saved_dac.start.begin) unknown(&p, saved_dac.start.begin, saved_dac.stop.end);
                note(&p, "同一份工程只支持一张 DAC 样点表，请核对各段要求。\r\n");
            }
            if (dac_status == COMBO_DAC_PROMPT_COMPLETE &&
                (attached_requirement(&p) || (p.have_event && !dac.trigger_explicit))) {
                dac_status = COMBO_DAC_PROMPT_NEEDS_REVIEW;
                dac_issue = "请把 DAC 样点播放写成独立语句并注明启动条件。";
            }
            if (dac_status == COMBO_DAC_PROMPT_COMPLETE && dac_tables == 1)
                saved_dac = dac;
            else {
                unknown(&p, fragment.p, recognized_end);
                if (dac_issue) {
                    note(&p, dac_issue);
                    note(&p, "\r\n");
                }
            }
        } else if (read_wave_prompt(remainder, &wave)) {
            if (!retain_attached_structure(&p, fragment.p, wave.end)) {
                if (!waves) saved_wave = wave;
                else {
                    if (waves == 1) {
                        unknown(&p, saved_wave.heading.p, saved_wave.end);
                        note(&p, "同一计数器只生成一组方波换档，请核对多组周期顺序。\r\n");
                    }
                    unknown(&p, wave.heading.p, wave.end);
                }
                ++waves;
            }
            recognized_end = wave.end;
        } else if (read_scroll_prompt(remainder, &scroll)) {
            if (!retain_attached_structure(&p, fragment.p, scroll.end)) {
                if (scrolls < COMBO_LIMIT) saved_scroll[scrolls++] = scroll;
                else unknown(&p, scroll.initial.p, scroll.end);
            }
            recognized_end = scroll.end;
        } else if (read_keypad_prompt(remainder, &keypad)) {
            if (!retain_attached_structure(&p, fragment.p, keypad.end)) {
                if (!keypads) saved_keypad = keypad;
                else {
                    if (keypads == 1) {
                        unknown(&p, saved_keypad.input.p, saved_keypad.end);
                        note(&p, "一个键盘输入规则组使用数字键 0～9，请核对多个输入任务的切换条件。\r\n");
                    }
                    unknown(&p, keypad.input.p, keypad.end);
                }
                ++keypads;
            }
            recognized_end = keypad.end;
        } else if (read_compact_wait(remainder, &p, &wait)) {
            if (!retain_attached_structure(&p, fragment.p, wait.end)) {
                if ((unsigned)waits < COMBO_DELAY_SLOTS) saved_wait[waits++] = wait;
                else {
                    unknown(&p, wait.trigger.p, wait.end);
                    note(&p, "单次等待最多使用四个延时槽。\r\n");
                }
            }
            recognized_end = wait.end;
        }
        if (recognized_end) {
            reset_event(&p, fragment.p);
            q = recognized_end;
            if (q < end && separator(*q)) {
                declaration_start = *q != ',';
                if (declaration_start) { p.guard_invalid = 0; p.sentence_start = NULL; }
                ++q;
            }
            continue;
        }
        if (!p.guard_invalid && adc_prompt_fragment(&p, &adc, fragment, delimiter)) {
            if (delimiter != ',') { p.guard_invalid = 0; p.sentence_start = NULL; }
            continue;
        }
        if (p.guard_invalid) unknown(&p, fragment.p, fragment.end);
        else phrase(&p, fragment, declaration_allowed);
        if (delimiter != ',') {
            reset_event(&p, fragment.end);
            p.guard_invalid = 0;
            p.sentence_start = NULL;
        }
        if (p.overflow) break;
    }
    if (p.overflow) {
        if (trace) memset(trace->rule, 0, sizeof(trace->rule));
        return "识别结果超过 64 条规则，请分段填写。";
    }
    reset_event(&p, end);
    reserve_mode_variables(&p, saved_modes, modes);
    reserve_key_sequence_variables(&p, saved_keys, key_sequences);
    reserve_window_variables(&p, saved_windows, windows);
    if (waves == 1) append_wave_prompt(&p, &saved_wave);
    for (i = 0; i < scrolls; ++i) append_scroll_prompt(&p, &saved_scroll[i]);
    if (keypads == 1) append_keypad_prompt(&p, &saved_keypad);
    for (i = 0; i < waits; ++i) append_compact_wait(&p, &saved_wait[i]);
    append_position_clock_display(&p);
    for (i = 0; i < adc_windows; ++i) bound_windows |= saved_adc_windows[i].batch_samples != 0;
    defer_adc = adc_windows && (adc.samples || adc.outputs) &&
        ((adc.samples && !adc.repeat) || !adc_initial_producer(&p.draft));
    if (adc.samples && (bound_windows || bound_adc.clauses ||
        (adc_batch_collector_scopes(&p.draft) & ~1u) || strstr(p.norm.text, "在ADC确认") ||
        strstr(p.norm.text, "在ADC阈值确认"))) defer_adc = 1;
    if (!defer_adc) append_adc_prompt(&p, &adc);
    if (dac_tables == 1 && saved_dac.start.begin) append_dac_prompt(&p, &saved_dac);
    for (i = 0; i < modes; ++i) append_mode_prompt(&p, &saved_modes[i]);
    for (i = 0; i < key_sequences; ++i) append_key_sequence_prompt(&p, &saved_keys[i]);
    for (i = 0; i < windows; ++i) append_window_prompt(&p, &saved_windows[i]);
    before_adc_windows = p.draft.rows;
    for (i = 0; i < adc_windows; ++i) append_adc_window_prompt(&p, &saved_adc_windows[i]);
    added_adc_window = p.draft.rows > before_adc_windows;
    validate_adc_bound_starts(&p);
    if (defer_adc) {
        if (adc.samples && (adc_batch_collector_scopes(&p.draft) & ~1u))
            adc_prompt_pending(&p, &adc, "同一工程只有一个 ADC 批次收集器，请明确只收集全局样本还是会话内样本。");
        else if (added_adc_window && adc.samples && !adc.repeat)
            adc_prompt_pending(&p, &adc, "单次批次会停止采样。请确认是否还要在每次重开等待时继续采样。");
        else append_adc_prompt(&p, &adc);
    }
    append_adc_bound_results(&p, &bound_adc, adc.samples != 0);
    link_gesture_cutoffs(&p);
    defaults_note(&p);
    if (!p.draft.rows) {
        if (!p.used) note(&p, "例如「每隔 250 毫秒启动ADC，ADC完成后显示采样值」。");
        return "缺少明确的事件和动作。可以在规则表手动添加。";
    }
    sprintf(summary, "识别 %d 条候选规则，%s。请核对每条规则及硬件配置后再确认。\r\n",
            p.draft.rows, p.partial ? "有待补或待确认的要求" : "已匹配输入语句");
    length = strlen(summary);
    if (p.notes_full || length + p.used >= p.cap) {
        if (trace) memset(trace->rule, 0, sizeof(trace->rule));
        return "识别报告超过容量，请分段填写。";
    }
    memmove(notes + length, notes, p.used + 1);
    memcpy(notes, summary, length);
    if (complete) *complete = !p.partial;
    *out = p.draft;
    return NULL;
}

const char *combo_parse_complete(const char *utf8, ComboSpec *out, char *notes,
                                 size_t cap, int *complete) {
    return combo_parse_traced(utf8, out, notes, cap, complete, NULL);
}

const char *combo_parse(const char *utf8, ComboSpec *out, char *notes, size_t cap) {
    return combo_parse_complete(utf8, out, notes, cap, NULL);
}
