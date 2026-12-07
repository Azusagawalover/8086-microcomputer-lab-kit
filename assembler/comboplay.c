#include "comboplay.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    int kind;
    int default_pulse;
    const char *argument_error;
} PlaybackCommand;

typedef struct {
    unsigned inputs, checks, failures;
} PlaybackCounts;

static const PlaybackCommand commands[] = {
    {"按键", COMBO_INPUT_KEY, 0, "按键后填写一个 0～F 的键码。"},
    {"按住", COMBO_INPUT_KEY_DOWN, 0, "按住后填写一个 0～F 的键码。"},
    {"节拍", COMBO_INPUT_TICK, 0, "节拍后填写推进次数。"},
    {"ADC", COMBO_INPUT_ADC, 0, "ADC 后填写输入值。"},
    {"PA", COMBO_INPUT_SWITCH, 0, "PA 后填写开关位图。"},
    {"KK1", COMBO_INPUT_KK1, 1, "KK1 后可填写脉冲数。"},
    {"KK2", COMBO_INPUT_KK2, 1, "KK2 后可填写脉冲数。"},
    {"SRAM失败", COMBO_INPUT_FAIL_SRAM, 0, "SRAM失败后填写字首字节偏移。"}
};

static char upper_ascii(char c)
{
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

static int same_word(const char *a, const char *b)
{
    while (*a && upper_ascii(*a) == upper_ascii(*b)) {
        ++a;
        ++b;
    }
    return !*a && !*b;
}

static unsigned space_width(const char *p)
{
    if (*p == ' ' || *p == '\t') return 1u;
    if (strncmp(p, "\xE3\x80\x80", 3) == 0) return 3u;
    return 0u;
}

static char *next_word(char **cursor)
{
    char *word, *end;
    unsigned span;
    while ((span = space_width(*cursor)) != 0u) *cursor += span;
    if (!**cursor) return NULL;
    word = *cursor;
    end = word;
    while (*end && !(span = space_width(end))) ++end;
    *cursor = end;
    if (*end) {
        *end = '\0';
        *cursor += span;
    }
    return word;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = upper_ascii(c);
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int unsigned_number(const char *text, int key, unsigned limit, unsigned *value)
{
    size_t length;
    unsigned base = 10u, n = 0u;
    int digit;
    if (!text || !*text) return 0;
    length = strlen(text);
    if (key && length == 1u && (digit = hex_digit(*text)) >= 0 && (unsigned)digit <= limit) {
        *value = (unsigned)digit;
        return 1;
    }
    if (length >= 2u && text[0] == '0' && upper_ascii(text[1]) == 'X') {
        text += 2;
        length -= 2u;
        base = 16u;
    } else if (upper_ascii(text[length - 1u]) == 'H') {
        --length;
        base = 16u;
    }
    if (!length) return 0;
    while (length--) {
        digit = hex_digit(*text++);
        if (digit < 0 || (unsigned)digit >= base || (unsigned)digit > limit ||
            n > (limit - (unsigned)digit) / base) return 0;
        n = n * base + (unsigned)digit;
    }
    *value = n;
    return 1;
}

static int unsigned_word(const char *text, int key, unsigned *value)
{
    return unsigned_number(text, key, 65535u, value);
}

static void check_result(TaskWriter *w, PlaybackCounts *counts, unsigned line,
                         int match, const char *target, const char *expected, const char *actual)
{
    counts->checks++;
    if (!match) counts->failures++;
    task_write(w, "第 %u 行 %s · %s · 期望 %s，实际 %s。\n",
        line, match ? "通过" : "未通过", target, expected, actual);
}

static const char *check_display(const ComboModel *m, char *arg, TaskWriter *w,
                                 PlaybackCounts *counts, unsigned line)
{
    char actual[7];
    unsigned i;
    if (!arg || strlen(arg) != 6u) return "检查显示须填写六位数字，空位用 _。";
    combo_model_visible_frame(m, actual);
    for (i = 0; i < 6u; ++i) {
        if (arg[i] != '_' && hex_digit(arg[i]) < 0)
            return "检查显示允许 0～9、A～F 和 _。";
        arg[i] = upper_ascii(arg[i]);
        if (actual[i] == ' ') actual[i] = '_';
    }
    if (!m->plan.display) return "当前规则未使用数码管。";
    check_result(w, counts, line, !strcmp(arg, actual), "数码管", arg, actual);
    return NULL;
}

static const char *check_rule(const ComboModel *model, const char *argument, TaskWriter *writer,
                              PlaybackCounts *counts, unsigned line)
{
    unsigned row;
    int covered;
    char name[32];
    if (!unsigned_number(argument, 0, (unsigned)model->spec.rows, &row) || !row)
        return "检查规则后填写现有的规则行号，从 1 开始。";
    covered = combo_rule_covered(model, row - 1u);
    sprintf(name, "规则 %u", row);
    check_result(writer, counts, line, covered, name, "已执行", covered ? "已执行" : "未执行");
    if (!covered) combo_rule_explain_missing(model, row - 1u, writer);
    return NULL;
}

static const char *check_value(const ComboModel *m, const char *var, const char *arg,
                              TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    unsigned expected, actual, slot;
    if (!var || !unsigned_word(arg, 0, &expected))
        return "检查变量后填写 V编号 和 0～65535 的值。";
    if (!strcmp(var, "通用值")) {
        actual = m->value;
    } else {
        if (strlen(var) != 2u || upper_ascii(*var) != 'V' ||
            var[1] < '1' || (unsigned)(var[1] - '0') > COMBO_VAR_LIMIT)
            return "变量编号应介于 V1 和 V8。";
        slot = (unsigned)(var[1] - '1');
        if (!(m->plan.vars & (1u << slot))) return "该变量未被当前规则使用。";
        actual = m->values[slot];
    }
    counts->checks++;
    if (expected != actual) counts->failures++;
    task_write(w, "第 %u 行 %s · %s · 期望 %u，实际 %u。\n",
        line, expected == actual ? "通过" : "未通过", var, expected, actual);
    return NULL;
}

static const char *check_pit_reload(const ComboModel *m, const char *arg, TaskWriter *w,
                                    PlaybackCounts *counts, unsigned line)
{
    char expected_text[16], actual_text[24];
    unsigned expected;
    if (!unsigned_word(arg, 0, &expected)) return "检查8254初值后填写一个 16 位值。";
    if (!m->plan.pit_wave) return "当前规则未配置 8254 方波输出。";
    sprintf(expected_text, "%04XH", expected);
    if (m->pit_wave_writes) sprintf(actual_text, "%04XH", m->pit_wave_reload);
    else strcpy(actual_text, "尚未重装");
    check_result(w, counts, line, m->pit_wave_writes && m->pit_wave_reload == expected,
                 "8254 初值", expected_text, actual_text);
    return NULL;
}

static const char *check_pit_writes(const ComboModel *m, const char *arg, TaskWriter *w,
                                    PlaybackCounts *counts, unsigned line)
{
    char expected_text[16], actual_text[16];
    unsigned expected;
    if (!unsigned_number(arg, 0, UINT_MAX, &expected)) return "检查8254重装次数后填写一个非负整数。";
    if (!m->plan.pit_wave) return "当前规则未配置 8254 方波输出。";
    sprintf(expected_text, "%u", expected);
    sprintf(actual_text, "%u", m->pit_wave_writes);
    check_result(w, counts, line, m->pit_wave_writes == expected, "8254 重装次数",
                 expected_text, actual_text);
    return NULL;
}

static void format_reloads(char *text, size_t capacity, const unsigned short *values, unsigned writes)
{
    TaskWriter writer;
    unsigned i, available = writes < COMBO_MODEL_PIT_HISTORY ? writes : COMBO_MODEL_PIT_HISTORY;
    task_writer_init(&writer, text, capacity);
    if (!writes) task_write(&writer, "尚未重装");
    for (i = 0u; i < available; ++i) {
        task_write(&writer, "%s%04XH", i ? " " : "", (unsigned)values[i]);
    }
    if (writes > available) task_write(&writer, " …（共 %u 次）", writes);
}

static const char *check_pit_sequence(const ComboModel *m, char *args, TaskWriter *w,
                                      PlaybackCounts *counts, unsigned line)
{
    unsigned short expected[COMBO_MODEL_PIT_HISTORY];
    char expected_text[COMBO_MODEL_PIT_HISTORY * 6u + 64u];
    char actual_text[sizeof(expected_text)], *token;
    unsigned count = 0u, value;
    while ((token = next_word(&args)) != NULL) {
        if (count == COMBO_MODEL_PIT_HISTORY || !unsigned_word(token, 0, &value))
            return "检查8254重装序列须填写 1～16 个有效的 16 位初值。";
        expected[count++] = (unsigned short)value;
    }
    if (!count) return "检查8254重装序列须填写 1～16 个有效的 16 位初值。";
    if (!m->plan.pit_wave) return "当前规则未配置 8254 方波输出。";
    format_reloads(expected_text, sizeof(expected_text), expected, count);
    format_reloads(actual_text, sizeof(actual_text), m->pit_wave_history, m->pit_wave_writes);
    check_result(w, counts, line,
        count == m->pit_wave_writes && !memcmp(expected, m->pit_wave_history, count * sizeof(expected[0])),
        "8254 重装序列", expected_text, actual_text);
    return NULL;
}

static const char *check_byte_output(const ComboModel *m, const char *arg, int dac,
                                     TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    char expected_text[16], actual_text[24];
    unsigned expected, actual = dac ? m->dac : m->led;
    int observed = !dac || m->dac_valid;
    if (!unsigned_number(arg, 0, 255u, &expected)) return "输出检查须填写一个 0～255 的值。";
    if (dac ? !m->plan.dac : !m->plan.led) return "当前规则未使用所选输出。";
    sprintf(expected_text, "%02XH", expected);
    if (observed) sprintf(actual_text, "%02XH", actual);
    else strcpy(actual_text, "尚无输出");
    check_result(w, counts, line, observed && expected == actual, dac ? "DAC" : "LED", expected_text, actual_text);
    return NULL;
}

static const char *check_count(const ComboCount *counter, const char *arg, const char *name,
                               TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    unsigned expected;
    char expected_text[16], actual_text[32];
    if (!unsigned_number(arg, 0, UINT_MAX, &expected)) return "次数检查须填写一个有效的非负整数。";
    sprintf(expected_text, "%u", expected);
    sprintf(actual_text, "%s%u", counter->overflow ? "超过 " : "", counter->count);
    check_result(w, counts, line, !counter->overflow && counter->count == expected,
                 name, expected_text, actual_text);
    return NULL;
}

static const char *check_rule_count(const ComboModel *m, const char *row_text, const char *arg,
                                    TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    unsigned row;
    char name[40];
    if (!unsigned_number(row_text, 0, (unsigned)m->spec.rows, &row) || !row)
        return "检查规则次数须填写当前工程的规则行号和期望次数。";
    sprintf(name, "规则 %u 执行次数", row);
    return check_count(&m->rule_counts[row - 1u], arg, name, w, counts, line);
}

static const char *check_output_count(const ComboModel *m, const char *arg, int dac,
                                      TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    const ComboOutputHistory *history = dac ? &m->dac_history : &m->led_history;
    if (dac ? !m->plan.dac : !m->plan.led) return "当前规则未使用所选输出。";
    return check_count(&history->writes, arg, dac ? "DAC 写入次数" : "LED 写入次数", w, counts, line);
}

static void format_history(char *text, size_t capacity, const ComboOutputHistory *history)
{
    TaskWriter writer;
    const ComboCount *total = &history->writes;
    unsigned i, available = total->count < COMBO_MODEL_OUTPUT_HISTORY ? total->count : COMBO_MODEL_OUTPUT_HISTORY;
    task_writer_init(&writer, text, capacity);
    if (!available) task_write(&writer, "无");
    for (i = 0; i < available; ++i)
        task_write(&writer, "%s%02XH", i ? " " : "", (unsigned)history->bytes[i]);
    if (total->count > available)
        task_write(&writer, " …（仅保留前 %u 次写入，写入%s %u 次，无法比较完整序列）",
                   available, total->overflow ? "超过" : "共", total->count);
}

static const char *check_output_sequence(const ComboModel *m, char *args, int dac,
                                         TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    static const char *const syntax = "写入序列须填写 1～64 个字节，或填“无”。";
    const ComboOutputHistory *history = dac ? &m->dac_history : &m->led_history;
    ComboOutputHistory expected;
    char expected_text[COMBO_MODEL_OUTPUT_HISTORY * 5u + 160u];
    char actual_text[sizeof(expected_text)], *token = next_word(&args);
    unsigned byte;
    memset(&expected, 0, sizeof(expected));
    if (!token) return syntax;
    if (!strcmp(token, "无")) {
        if (next_word(&args)) return syntax;
    } else {
        for (; token; token = next_word(&args)) {
            if (expected.writes.count == COMBO_MODEL_OUTPUT_HISTORY ||
                !unsigned_number(token, 0, 255u, &byte)) return syntax;
            expected.bytes[expected.writes.count++] = (unsigned char)byte;
        }
    }
    if (dac ? !m->plan.dac : !m->plan.led) return "当前规则未使用所选输出。";
    format_history(expected_text, sizeof(expected_text), &expected);
    format_history(actual_text, sizeof(actual_text), history);
    check_result(w, counts, line,
                 !history->writes.overflow && history->writes.count == expected.writes.count &&
                 !memcmp(history->bytes, expected.bytes, expected.writes.count),
                 dac ? "DAC 写入序列" : "LED 写入序列", expected_text, actual_text);
    return NULL;
}

static const char *check_delay(const ComboModel *m, const char *slot_text, const char *ticks_text,
                               int phase, TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    unsigned slot, expected, actual;
    char name[32], expected_text[16], actual_text[16];
    if (!unsigned_number(slot_text, 0, COMBO_DELAY_SLOTS, &slot) || !slot ||
        !unsigned_number(ticks_text, 0, phase ? 1u : COMBO_DELAY_MAX_FULL_TICKS, &expected))
        return phase ? "检查延时相位后填写槽号 1～4 和 0 或 1。"
                     : "检查延时后填写槽号 1～4 和剩余拍数 0～67108。";
    if (!(m->plan.delays & (1u << (slot - 1u)))) return "当前规则未配置该延时。";
    if (phase) {
        if (!(m->plan.delay_full & (1u << (slot - 1u)))) return "该延时槽未配置完整时长模式。";
        actual = (m->delays.phase >> (slot - 1u)) & 1u;
    } else actual = m->delays.left[slot - 1u];
    sprintf(name, "延时 %u %s", slot, phase ? "等待新边沿" : "剩余拍数");
    sprintf(expected_text, "%u", expected);
    sprintf(actual_text, "%u", actual);
    check_result(w, counts, line, expected == actual, name, expected_text, actual_text);
    return NULL;
}

static const char *check_periodic(const ComboModel *m, const char *number, const char *want,
                                  int status, TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    const ComboPeriodicSlot *slot;
    unsigned index, expected;
    char name[36], expected_text[16], actual_text[16];
    if (!unsigned_number(number, 0, COMBO_PERIODIC_SLOTS, &index) || !index || !want)
        return "周期检查需要任务编号 1～4 和期望值。";
    if (!(m->plan.periodic & (1u << (index - 1u)))) return "当前规则未配置该周期任务。";
    slot = &m->periodic.slot[index - 1u];
    sprintf(name, "周期任务 %u %s", index, status ? "状态" : "剩余拍数");
    if (status) {
        for (expected = COMBO_PERIODIC_STOPPED; expected <= COMBO_PERIODIC_PAUSED; ++expected)
            if (!strcmp(want, combo_periodic_status_name(expected))) break;
        if (expected > COMBO_PERIODIC_PAUSED) return "检查周期状态只接受 停止、运行 或 暂停。";
        check_result(w, counts, line, expected == slot->status, name, want, combo_periodic_status_name(slot->status));
        return NULL;
    }
    if (!unsigned_number(want, 0, (unsigned)COMBO_PERIODIC_MAX_TICKS, &expected))
        return "检查周期余拍须填写 0～67108。";
    sprintf(expected_text, "%u", expected);
    sprintf(actual_text, "%lu", slot->remaining);
    check_result(w, counts, line, expected == slot->remaining, name, expected_text, actual_text);
    return NULL;
}

static int physical_sram_value(const char *offset_text, const char *width_text, const char *value_text,
                                ComboSramWrite *entry)
{
    unsigned offset, width, value;
    if (!unsigned_number(offset_text, 0, COMBO_SRAM_BYTES - 1u, &offset) ||
        !unsigned_number(width_text, 0, 2u, &width) || !width || width > COMBO_SRAM_BYTES - offset ||
        !unsigned_number(value_text, 0, width == 1u ? 255u : 65535u, &value)) return 0;
    entry->offset = (unsigned short)offset;
    entry->width = (unsigned char)width;
    entry->value = (unsigned short)value;
    return 1;
}

static const char *check_sram(const ComboModel *m, const char *offset_text, const char *width_text,
                              const char *expected_arg, TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    ComboSramWrite expected;
    unsigned actual;
    char name[32], expected_text[12], actual_text[12];
    if (!physical_sram_value(offset_text, width_text, expected_arg, &expected))
        return "检查SRAM 后填写 16 KB 内的字节偏移、宽度 1 或 2，以及对应范围的期望值。";
    if (!m->plan.sram) return "当前规则未使用 SRAM。";
    actual = combo_sram_read(m->sram_memory, expected.offset, expected.width);
    sprintf(name, "SRAM 8000:%04X", (unsigned)expected.offset);
    sprintf(expected_text, "%0*XH", (int)(expected.width * 2u), (unsigned)expected.value);
    sprintf(actual_text, "%0*XH", (int)(expected.width * 2u), actual);
    check_result(w, counts, line, expected.value == actual, name, expected_text, actual_text);
    return NULL;
}

static int sram_record_number(const char *text, unsigned *slot)
{
    return text && strlen(text) == 2u && upper_ascii(*text) == 'R' &&
        unsigned_number(text + 1, 0, COMBO_SRAM_RECORDS, slot) && *slot;
}

static const char *check_sram_valid(const ComboModel *m, const char *record_text, const char *count_text,
                                    TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    unsigned slot, expected, actual;
    char name[38], expected_text[12], actual_text[12];
    if (!sram_record_number(record_text, &slot) ||
        !unsigned_number(count_text, 0, COMBO_SRAM_BYTES, &expected))
        return "检查SRAM有效 后填写 R1～R4 及期望有效条数。";
    if (!(m->plan.sram_sparse.tracked & (1u << (slot - 1u))))
        return "当前规则未记录该 SRAM 区的有效条数。";
    actual = m->sram_valid.count[slot - 1u];
    sprintf(name, "SRAM R%u 有效条数", slot);
    sprintf(expected_text, "%u", expected);
    sprintf(actual_text, "%u", actual);
    check_result(w, counts, line, actual == expected, name, expected_text, actual_text);
    return NULL;
}

typedef struct {
    unsigned slot, index, offset, width;
} ReplaySramLocation;

static const char *sram_record_location(const ComboModel *m, const char *record_text, const char *index_text,
                                        ReplaySramLocation *location)
{
    const ComboSramRecord *record;
    if (!sram_record_number(record_text, &location->slot)) return "SRAM 记录编号须为 R1～R4。";
    record = &m->plan.records.record[location->slot - 1u];
    if (!record->count) return "当前规则未定义该 SRAM 记录。";
    if (!unsigned_number(index_text, 0, record->count - 1u, &location->index))
        return "SRAM 记录索引超出定义范围，首条索引为 0。";
    location->offset = record->base + record->stride * location->index;
    location->width = record->width;
    return NULL;
}

static const char *check_sram_record(const ComboModel *m, const char *record_text, const char *index_text,
                                     const char *expected_arg, int validity, TaskWriter *w,
                                     PlaybackCounts *counts, unsigned line)
{
    ReplaySramLocation at;
    unsigned expected, actual;
    char name[72], expected_text[12], actual_text[12];
    const char *error = sram_record_location(m, record_text, index_text, &at);
    if (error) return error;
    if (validity) {
        if (!unsigned_number(expected_arg, 0, 1u, &expected)) return "SRAM 记录有效标记须填 0 或 1。";
        if (!(m->plan.sram_sparse.tracked & (1u << (at.slot - 1u)))) return "当前规则未跟踪该 SRAM 记录的有效标记。";
        actual = (unsigned)combo_sram_valid_contains(&m->sram_valid, at.offset);
        sprintf(name, "SRAM R%u[%u] 有效标记（8000:%04XH）", at.slot, at.index, at.offset);
        sprintf(expected_text, "%u", expected);
        sprintf(actual_text, "%u", actual);
    } else {
        if (!unsigned_number(expected_arg, 0, at.width == 1u ? 255u : 65535u, &expected))
            return "SRAM 记录期望值超出定义的字宽。";
        actual = combo_sram_read(m->sram_memory, at.offset, at.width);
        sprintf(name, "SRAM R%u[%u]（8000:%04XH）", at.slot, at.index, at.offset);
        sprintf(expected_text, "%0*XH", (int)(at.width * 2u), expected);
        sprintf(actual_text, "%0*XH", (int)(at.width * 2u), actual);
    }
    check_result(w, counts, line, actual == expected, name, expected_text, actual_text);
    return NULL;
}

static const char *sram_sequence_entry(const ComboModel *m, const char *first, const char *second,
                                        const char *value_text, ComboSramWrite *entry)
{
    ReplaySramLocation at;
    const char *error;
    unsigned value;
    if (upper_ascii(*first) != 'R') {
        if (physical_sram_value(first, second, value_text, entry)) return NULL;
        return "SRAM 写入序列的物理项须填写 16 KB 内的字节偏移、宽度 1 或 2 及对应的值。";
    }
    error = sram_record_location(m, first, second, &at);
    if (error) return error;
    if (!unsigned_number(value_text, 0, at.width == 1u ? 255u : 65535u, &value))
        return "SRAM 记录期望值超出定义的字宽。";
    entry->offset = (unsigned short)at.offset;
    entry->width = (unsigned char)at.width;
    entry->value = (unsigned short)value;
    return NULL;
}

static void format_sram_write(char text[64], const ComboSramWrite *entry)
{
    sprintf(text, "8000:%04XH，%u 字节，%0*XH", (unsigned)entry->offset, (unsigned)entry->width,
            (int)(entry->width * 2u), (unsigned)entry->value);
}

static const char *check_sram_sequence(const ComboModel *m, char *args, TaskWriter *w,
                                       PlaybackCounts *counts, unsigned line)
{
    static const char *const syntax = "SRAM 写入序列须填 1～64 项，或填“无”。每项填偏移、宽度、值，或记录编号、索引、值。";
    const ComboSramHistory *history = &m->sram_history;
    ComboSramWrite expected[COMBO_MODEL_SRAM_HISTORY];
    const char *first = next_word(&args), *second, *value, *error;
    unsigned i, used = 0;
    char name[64], expected_text[64], actual_text[64];
    if (!m->plan.sram) return "当前规则未使用 SRAM。";
    if (!first) return syntax;
    if (!strcmp(first, "无")) {
        if (next_word(&args)) return syntax;
    } else {
        for (; first; first = next_word(&args)) {
            second = next_word(&args);
            value = next_word(&args);
            if (used == COMBO_MODEL_SRAM_HISTORY || !second || !value) return syntax;
            error = sram_sequence_entry(m, first, second, value, &expected[used]);
            if (error) return error;
            ++used;
        }
    }
    if (history->writes.count > COMBO_MODEL_SRAM_HISTORY || history->writes.overflow)
        return "SRAM 写入超过 64 次，只保留前 64 项，无法核对完整序列。可以核对写入次数。";
    for (i = 0; i < used && i < history->writes.count; ++i) {
        const ComboSramWrite *want = &expected[i], *actual = &history->first[i];
        if (want->offset == actual->offset && want->width == actual->width && want->value == actual->value) continue;
        sprintf(name, "SRAM 第 %u 次写入", i + 1u);
        format_sram_write(expected_text, want);
        format_sram_write(actual_text, actual);
        check_result(w, counts, line, 0, name, expected_text, actual_text);
        return NULL;
    }
    sprintf(expected_text, "%u 次", used);
    sprintf(actual_text, "%u 次", history->writes.count);
    check_result(w, counts, line, used == history->writes.count, "SRAM 写入序列", expected_text, actual_text);
    return NULL;
}

static const char *check_adc(const ComboModel *m, const char *arg, TaskWriter *w,
                             PlaybackCounts *counts, unsigned line)
{
    char expected_text[16], actual_text[32];
    unsigned expected;
    if (!unsigned_number(arg, 0, 255u, &expected)) return "检查ADC须填写一个 0～255 的值。";
    if (!m->plan.adc) return "当前规则未使用 ADC。";
    sprintf(expected_text, "%u", expected);
    if (m->adc_valid) sprintf(actual_text, "%u", m->adc);
    else strcpy(actual_text, "尚无有效采样");
    check_result(w, counts, line, m->adc_valid && expected == m->adc,
                 "最近有效 ADC", expected_text, actual_text);
    return NULL;
}

static const char *check_adc_state(const ComboModel *m, const char *arg, TaskWriter *w,
                                   PlaybackCounts *counts, unsigned line)
{
    const char *actual;
    if (!arg || (strcmp(arg, "空闲") && strcmp(arg, "忙") && strcmp(arg, "超时")))
        return "检查ADC状态须填写空闲、忙或超时。";
    if (!m->plan.adc) return "当前规则未使用 ADC。";
    actual = m->adc_busy ? "忙" : m->adc_timeout ? "超时" : "空闲";
    check_result(w, counts, line, !strcmp(arg, actual), "ADC 状态", arg, actual);
    return NULL;
}

static const char *check_adc_hold(const ComboModel *m, const char *arg, TaskWriter *w,
                                  PlaybackCounts *counts, unsigned line)
{
    unsigned expected, actual;
    if (!unsigned_number(arg, 0, 1u, &expected)) return "检查ADC隔离须填写 0 或 1。";
    if (!m->plan.adc_guard) return "当前规则未配置 ADC 迟到转换隔离。";
    actual = m->adc_time.hold != COMBO_ADC_TIME_READY;
    check_result(w, counts, line, expected == actual, "ADC 隔离",
                 expected ? "1" : "0", actual ? "1" : "0");
    return NULL;
}

static const char *check_adc_statistic(const ComboModel *m, const char *item, const char *arg,
                                       TaskWriter *w, PlaybackCounts *counts, unsigned line)
{
    char target[32], expected_text[16], actual_text[32];
    unsigned expected, actual = 0;
    int statistic, ready;
    for (statistic = 0; item && statistic < COMBO_ADC_BATCH_STAT_COUNT; ++statistic)
        if (!strcmp(item, combo_adc_batch_stat_name(statistic))) break;
    if (!item || statistic == COMBO_ADC_BATCH_STAT_COUNT || !unsigned_word(arg, 0, &expected))
        return "检查ADC统计须填写均值、最小值、最大值、总和或样本数，再填写期望值。";
    if (!m->plan.adc_batch) return "当前规则未配置 ADC 批量采样。";
    ready = combo_adc_batch_read(&m->adc_batch, statistic, &actual);
    sprintf(target, "ADC 批次%s", combo_adc_batch_stat_name(statistic));
    sprintf(expected_text, "%u", expected);
    if (ready) sprintf(actual_text, "%u", actual);
    else strcpy(actual_text, "尚无完整批次");
    check_result(w, counts, line, ready && expected == actual, target, expected_text, actual_text);
    return NULL;
}

static const char *replay_frame(ComboModel *m, char *line, PlaybackCounts *counts)
{
    ComboFrame frame = {0, 0, 0, 0};
    const char *tag, *error;
    unsigned bit, index;
    while ((tag = next_word(&line)) != NULL) {
        for (index = 0; index < sizeof(commands) / sizeof(commands[0]); ++index)
            if (same_word(tag, commands[index].name)) break;
        if (index == sizeof(commands) / sizeof(commands[0]) || commands[index].kind > COMBO_INPUT_KK2)
            return "同轮支持按键、节拍、ADC、PA、KK1 和 KK2。";
        bit = 1u << commands[index].kind;
        if (frame.inputs & bit) return "同轮中的每种输入只能出现一次。";
        frame.inputs |= bit;
        if (bit == COMBO_FRAME_KEY && !unsigned_word(next_word(&line), 1, &frame.key))
            return "同轮按键后需要键码 0～F。";
        if (bit == COMBO_FRAME_ADC && !unsigned_word(next_word(&line), 0, &frame.adc))
            return "同轮 ADC 后需要 0～255 的输入码。";
        if (bit == COMBO_FRAME_SWITCH && !unsigned_word(next_word(&line), 0, &frame.switches))
            return "同轮 PA 后需要 0～255 的开关掩码。";
    }
    error = combo_model_frame(m, &frame);
    if (!error) ++counts->inputs;
    return error;
}

static const char *replay_line(ComboModel *m, char *line, TaskWriter *w,
                                PlaybackCounts *counts, unsigned number)
{
    char *command, *first, *second, *comment;
    const PlaybackCommand *entry;
    const char *error;
    unsigned i, value;
    comment = strpbrk(line, "#;");
    if (comment) *comment = '\0';
    command = next_word(&line);
    if (!command) return NULL;
    if (same_word(command, "检查8254重装序列"))
        return check_pit_sequence(m, line, w, counts, number);
    if (same_word(command, "检查LED写入序列") || same_word(command, "检查DAC写入序列"))
        return check_output_sequence(m, line, same_word(command, "检查DAC写入序列"), w, counts, number);
    if (same_word(command, "检查SRAM写入序列"))
        return check_sram_sequence(m, line, w, counts, number);
    if (same_word(command, "同轮")) return replay_frame(m, line, counts);
    first = next_word(&line);
    second = next_word(&line);
    if (!strcmp(command, "检查规则")) {
        if (second) return "检查规则只接受一个规则行号。";
        return check_rule(m, first, w, counts, number);
    }
    if (!strcmp(command, "检查规则次数")) {
        if (next_word(&line)) return "检查规则次数只接受行号和期望次数。";
        return check_rule_count(m, first, second, w, counts, number);
    }
    if (!strcmp(command, "检查显示")) {
        if (second) return "检查显示只接受一个六位显示值。";
        return check_display(m, first, w, counts, number);
    }
    if (!strcmp(command, "检查变量")) {
        if (next_word(&line)) return "检查变量只接受变量编号和期望值。";
        return check_value(m, first, second, w, counts, number);
    }
    if (!strcmp(command, "检查延时") || !strcmp(command, "检查延时相位")) {
        if (next_word(&line)) return "延时检查只接受槽号和期望值。";
        return check_delay(m, first, second, !strcmp(command, "检查延时相位"), w, counts, number);
    }
    if (!strcmp(command, "检查周期状态") || !strcmp(command, "检查周期余拍")) {
        if (next_word(&line)) return "周期检查只接受任务编号和期望值。";
        return check_periodic(m, first, second, !strcmp(command, "检查周期状态"), w, counts, number);
    }
    if (same_word(command, "检查SRAM")) {
        const char *third = next_word(&line);
        if (next_word(&line)) return "检查SRAM 只接受字节偏移、宽度和期望值。";
        return check_sram(m, first, second, third, w, counts, number);
    }
    if (same_word(command, "检查SRAM有效")) {
        if (next_word(&line)) return "检查SRAM有效 只接受记录编号和期望条数。";
        return check_sram_valid(m, first, second, w, counts, number);
    }
    if (same_word(command, "检查SRAM写入次数")) {
        if (second) return "SRAM 写入次数检查只接受一个期望值。";
        if (!m->plan.sram) return "当前规则未使用 SRAM。";
        return check_count(&m->sram_history.writes, first, "SRAM 写入次数", w, counts, number);
    }
    if (same_word(command, "检查SRAM记录") || same_word(command, "检查SRAM记录有效")) {
        const char *third = next_word(&line);
        if (!third || next_word(&line)) return "SRAM 记录检查需要记录编号、从 0 开始的索引和期望值。";
        return check_sram_record(m, first, second, third, same_word(command, "检查SRAM记录有效"), w, counts, number);
    }
    if (same_word(command, "检查8254初值")) {
        if (second) return "检查8254初值只接受一个值。";
        return check_pit_reload(m, first, w, counts, number);
    }
    if (same_word(command, "检查8254重装次数")) {
        if (second) return "检查8254重装次数只接受一个值。";
        return check_pit_writes(m, first, w, counts, number);
    }
    if (same_word(command, "检查LED") || same_word(command, "检查DAC")) {
        if (second) return "输出检查只接受一个值。";
        return check_byte_output(m, first, same_word(command, "检查DAC"), w, counts, number);
    }
    if (same_word(command, "检查LED写入次数") || same_word(command, "检查DAC写入次数")) {
        if (second) return "写入次数检查只接受一个期望值。";
        return check_output_count(m, first, same_word(command, "检查DAC写入次数"), w, counts, number);
    }
    if (same_word(command, "检查ADC")) {
        if (second) return "检查ADC只接受一个采样值。";
        return check_adc(m, first, w, counts, number);
    }
    if (same_word(command, "检查ADC状态")) {
        if (second) return "检查ADC状态只接受一个状态。";
        return check_adc_state(m, first, w, counts, number);
    }
    if (same_word(command, "检查ADC隔离")) {
        if (second) return "检查ADC隔离只接受一个值。";
        return check_adc_hold(m, first, w, counts, number);
    }
    if (same_word(command, "检查ADC统计")) {
        if (next_word(&line)) return "检查ADC统计只接受统计项和期望值。";
        return check_adc_statistic(m, first, second, w, counts, number);
    }
    if (!strcmp(command, "松开")) {
        value = COMBO_KEY_EMPTY;
        if (second || (first && !unsigned_number(first, 1, 15u, &value)))
            return "松开后可填写 0～F 的键码，省略则松开全部。";
        error = combo_model_input(m, COMBO_INPUT_KEY_UP, value);
        if (!error) counts->inputs++;
        return error;
    }
    for (i = 0u; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        entry = &commands[i];
        if (!same_word(command, entry->name)) continue;
        value = 1u;
        if (second || ((first || !entry->default_pulse) &&
            !unsigned_word(first, entry->kind == COMBO_INPUT_KEY || entry->kind == COMBO_INPUT_KEY_DOWN, &value)))
            return entry->argument_error;
        error = combo_model_input(m, entry->kind, value);
        if (!error) counts->inputs++;
        return error;
    }
    return "无法识别回放指令。";
}

const char *combo_playback(const ComboSpec *spec, const char *script, ComboModel *model,
                           char *report, size_t capacity)
{
    char text[COMBO_PLAYBACK_SCRIPT_CAP], *cursor, *line;
    unsigned number = 0u;
    size_t length;
    TaskWriter writer;
    PlaybackCounts counts = {0u, 0u, 0u};
    const char *error;
    ComboModel *draft;

    task_writer_init(&writer, report, capacity);
    if (!writer.ok) return "回放报告缓冲区不足。";
    if (!spec || !script || !model) {
        error = "请提供组合规则和回放脚本。";
        task_write(&writer, "%s\n", error);
        return error;
    }
    for (length = 0u; length < sizeof(text) && script[length]; ++length) {}
    if (length == sizeof(text)) {
        error = "脚本超出 8191 字节。";
        task_write(&writer, "%s\n", error);
        return error;
    }
    memcpy(text, script, length + 1u);
    cursor = text;
    if (strncmp(cursor, "\xEF\xBB\xBF", 3) == 0) cursor += 3;
    task_write(&writer, "调试序列回放\n\n");
    if (!writer.ok) return "回放报告缓冲区不足。";
    draft = (ComboModel *)malloc(sizeof(*draft));
    if (!draft) {
        error = "回放可用内存不足。";
        task_write(&writer, "%s\n", error);
        return error;
    }
    error = combo_model_init(draft, spec);
    if (error) task_write(&writer, "无法初始化模型 · %s\n", error);
    while (!error && *cursor) {
        line = cursor;
        while (*cursor && *cursor != '\r' && *cursor != '\n') ++cursor;
        if (*cursor == '\r') {
            *cursor++ = '\0';
            if (*cursor == '\n') ++cursor;
        } else if (*cursor == '\n') *cursor++ = '\0';
        ++number;
        error = number > COMBO_PLAYBACK_LINE_LIMIT ? "脚本超出 128 行。" :
                replay_line(draft, line, &writer, &counts, number);
        if (error) task_write(&writer, "第 %u 行 · %s\n", number, error);
        if (!writer.ok) break;
    }
    if (!error && writer.ok) {
        if (!counts.inputs && !counts.checks) {
            error = "脚本中没有输入或检查。";
            task_write(&writer, "%s\n", error);
        }
        else {
            task_write(&writer, "\n输入 %u 条，检查 %u 项，通过 %u 项。\n\n",
                counts.inputs, counts.checks, counts.checks - counts.failures);
            combo_rule_coverage_report(draft, &writer);
            if (writer.ok)
                error = combo_model_report(draft, report + writer.length, capacity - writer.length);
            if (!error && counts.failures) error = "回放检查未通过。";
        }
    }
    if (!writer.ok) error = "回放报告缓冲区不足。";
    if (!error) *model = *draft;
    free(draft);
    return error;
}
