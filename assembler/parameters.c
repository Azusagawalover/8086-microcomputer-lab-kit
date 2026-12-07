#include "parameters.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char *begin;
    const char *end;
} Span;

typedef struct {
    Span span;
    unsigned long value;
} Operand;

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t';
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static char upper(char ch)
{
    if (ch >= 'a' && ch <= 'z') return (char)(ch - 'a' + 'A');
    return ch;
}

static int is_name_char(char ch)
{
    char c = upper(ch);
    return is_digit(ch) || (c >= 'A' && c <= 'Z') ||
           ch == '_' || ch == '$' || ch == '@' || ch == '?' || ch == '.';
}

static void skip_space(Span *line)
{
    while (line->begin < line->end && is_space(*line->begin)) ++line->begin;
}

/* Read complete statements without modifying indentation, comments or EOLs. */
static Span next_statement(const char **text)
{
    Span statement;
    const char *end;
    const char *comment;
    statement.begin = *text;
    end = *text;
    while (*end && *end != '\r' && *end != '\n') ++end;
    *text = end;
    if (**text == '\r') ++*text;
    if (**text == '\n') ++*text;
    comment = (const char *)memchr(statement.begin, ';', (size_t)(end - statement.begin));
    statement.end = comment ? comment : end;
    while (statement.end > statement.begin && is_space(statement.end[-1])) --statement.end;
    skip_space(&statement);
    return statement;
}

static int word(Span *line, const char *expected)
{
    const char *p;
    skip_space(line);
    p = line->begin;
    while (*expected) {
        if (p == line->end || upper(*p) != *expected) return 0;
        ++p;
        ++expected;
    }
    if (p != line->end && is_name_char(*p)) return 0;
    line->begin = p;
    return 1;
}

static int number(Span line, Operand *result)
{
    const char *last;
    const char *p;
    unsigned base;
    unsigned long value;
    unsigned digit;
    char c;

    skip_space(&line);
    if (line.begin == line.end || !is_digit(*line.begin)) return 0;
    last = line.end;
    base = 10;
    if (upper(last[-1]) == 'H') {
        --last;
        base = 16;
    }
    value = 0;
    for (p = line.begin; p < last; ++p) {
        c = upper(*p);
        if (is_digit(c)) digit = (unsigned)(c - '0');
        else if (c >= 'A' && c <= 'F') digit = (unsigned)(c - 'A' + 10);
        else return 0;
        if (digit >= base || value > (65535UL - digit) / base) return 0;
        value = value * base + digit;
    }
    result->span = line;
    result->value = value;
    return 1;
}

/* Result 1 = precise numeric statement, -1 = matching prefix, invalid number. */
static int numeric_statement(Span line, const char *op, const char *arg,
                             int comma, Operand *result)
{
    if (!word(&line, op) || !word(&line, arg)) return 0;
    skip_space(&line);
    if (comma) {
        if (line.begin == line.end || *line.begin != ',') return -1;
        ++line.begin;
    }
    return number(line, result) ? 1 : -1;
}

static int final_statement(Span line, const char *op, const char *arg)
{
    if (!word(&line, op) || !word(&line, arg)) return 0;
    skip_space(&line);
    return line.begin == line.end;
}

static int unique_equ(const char *text, const char *name, Operand *operand)
{
    int found;
    int status;
    found = 0;
    while (*text) {
        status = numeric_statement(next_statement(&text), name, "EQU", 0, operand);
        if (status < 0) return 0;
        if (status > 0 && ++found > 1) return 0;
    }
    return found == 1;
}

/* Match the immediately previous real statement, skipping blank/comment lines. */
static int unique_pair(const char *text, const char *op, const char *reg,
                       const char *following_op, const char *target, Operand *operand)
{
    Span previous;
    Span line;
    int found;
    int status;

    previous.begin = text;
    previous.end = text;
    found = 0;
    while (*text) {
        line = next_statement(&text);
        if (line.begin == line.end) continue;
        if (final_statement(line, following_op, target)) {
            status = numeric_statement(previous, op, reg, 1, operand);
            if (status < 0) return 0;
            if (status > 0 && ++found > 1) return 0;
        }
        previous = line;
    }
    return found == 1;
}

static int is_timer(int preset)
{
    return preset == PARAMS_DOWN_PRESET || preset == PARAMS_UP_PRESET;
}

static const char *find_timer(const char *data, const char *main,
                              Operand *seconds, Operand *pause_key)
{
    if (!data || !unique_equ(data, "TIM_LIMIT", seconds))
        return "需要一行唯一的 TIM_LIMIT EQU 数值。";
    if (!main || !unique_pair(main, "CMP", "AL", "JE", "TIMER_PAUSE", pause_key))
        return "需要一处唯一的 CMP AL,键值，下一条指令是 JE TIMER_PAUSE。";
    return NULL;
}

static const char *find_interval(const char *init, Operand *count)
{
    if (!init || !unique_pair(init, "MOV", "AX", "CALL", "PIT_MODE3", count))
        return "初始化区域需要一处唯一的 MOV AX,计数值，下一条指令是 CALL PIT_MODE3。";
    return NULL;
}

static int has_room(const char *buffer, size_t cap,
                    const Operand *operand, const char *replacement)
{
    size_t kept;
    kept = strlen(buffer) - (size_t)(operand->span.end - operand->span.begin);
    return kept < cap && strlen(replacement) < cap - kept;
}

static void replace_number(char *buffer, const Operand *operand, const char *replacement)
{
    char *first;
    char *last;
    size_t count;
    first = buffer + (operand->span.begin - buffer);
    last = buffer + (operand->span.end - buffer);
    count = strlen(replacement);
    memmove(first + count, last, strlen(last) + 1);
    memcpy(first, replacement, count);
}

static unsigned read_milliseconds(unsigned long count)
{
    unsigned long ms;
    ms = (count * 1000UL + 9216UL) / 18432UL;
    if (!ms) return 1;
    if (ms > PARAMS_MAX_INTERVAL_MS) return PARAMS_MAX_INTERVAL_MS;
    return (unsigned)ms;
}

const char *params_read(int preset, const char *data, const char *init,
                        const char *main, unsigned *seconds, int *pause_key,
                        unsigned *interval_ms)
{
    Operand duration;
    Operand pause;
    Operand count;
    unsigned sec;
    unsigned ms;
    int key;
    const char *error;

    sec = 0;
    ms = 0;
    key = -1;
    if (is_timer(preset)) {
        error = find_timer(data, main, &duration, &pause);
        if (error) return error;
        if (duration.value < 1 || duration.value > PARAMS_MAX_SECONDS)
            return "计时长度必须为 1～5999 秒。";
        if (pause.value > 15) return "暂停键必须为 0～F。";
        sec = (unsigned)duration.value;
        key = (int)pause.value;
    } else if (preset == PARAMS_PIT_PRESET) {
        error = find_interval(init, &count);
        if (error) return error;
        if (!count.value) return "8254 计数值必须为 1～65535。";
        ms = read_milliseconds(count.value);
    } else {
        return "此例程没有快捷参数。";
    }
    if (seconds) *seconds = sec;
    if (pause_key) *pause_key = key;
    if (interval_ms) *interval_ms = ms;
    return NULL;
}

const char *params_apply(int preset, unsigned seconds, int pause_key,
                         unsigned interval_ms, char *data, char *init,
                         char *main, size_t cap)
{
    Operand duration;
    Operand pause;
    Operand reserved;
    Operand count;
    unsigned long ticks;
    unsigned long start_key;
    unsigned long clear_key;
    char duration_text[16];
    char pause_text[16];
    char count_text[16];
    const char *error;

    if (is_timer(preset)) {
        if (!data || !main || data == main ||
            !memchr(data, '\0', cap) || !memchr(main, '\0', cap))
            return "程序片段超过可编辑长度。";
        if (seconds < 1 || seconds > PARAMS_MAX_SECONDS)
            return "计时长度必须为 1～5999 秒。";
        if (pause_key < 0 || pause_key > 15) return "暂停键必须为 0～F。";
        error = find_timer(data, main, &duration, &pause);
        if (error) return error;
        start_key = 10;
        clear_key = 12;
        if (unique_pair(main, "CMP", "AL", "JE", "TIMER_START", &reserved))
            start_key = reserved.value;
        if (unique_pair(main, "CMP", "AL", "JNE", "TIMER_DRAW", &reserved))
            clear_key = reserved.value;
        if ((unsigned long)pause_key == start_key || (unsigned long)pause_key == clear_key)
            return "暂停键与启动键或清屏键冲突。";

        sprintf(duration_text, "%u", seconds);
        sprintf(pause_text, "%02XH", (unsigned)pause_key);
        if ((duration.value != seconds && !has_room(data, cap, &duration, duration_text)) ||
            (pause.value != (unsigned)pause_key && !has_room(main, cap, &pause, pause_text)))
            return "修改后的程序片段超过可编辑长度。";

        if (duration.value != seconds) replace_number(data, &duration, duration_text);
        if (pause.value != (unsigned)pause_key) replace_number(main, &pause, pause_text);
        return NULL;
    }

    if (preset != PARAMS_PIT_PRESET) return "此例程没有快捷参数。";
    if (!init || !memchr(init, '\0', cap)) return "程序片段超过可编辑长度。";
    if (interval_ms < 1 || interval_ms > PARAMS_MAX_INTERVAL_MS)
        return "定时间隔必须为 1～3555 毫秒。";
    ticks = ((unsigned long)interval_ms * 18432UL + 500UL) / 1000UL;
    if (ticks < 1 || ticks > 65535UL) return "8254 计数值必须为 1～65535。";
    error = find_interval(init, &count);
    if (error) return error;
    if (ticks == count.value) return NULL;

    sprintf(count_text, ticks >= 0xA000UL ? "0%04lXH" : "%04lXH", ticks);
    if (!has_room(init, cap, &count, count_text))
        return "修改后的程序片段超过可编辑长度。";
    replace_number(init, &count, count_text);
    return NULL;
}
