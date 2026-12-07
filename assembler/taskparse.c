#include "taskparse.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

typedef struct {
    char text[TASK_TEXT_CAP];
    unsigned source[TASK_TEXT_CAP + 1];
} Normalized;

typedef struct {
    const char *first, *last;
} Span;

typedef struct {
    Normalized normalized;
    TaskSpec *spec;
    TaskEvidence *ev;
} Parser;

static unsigned codepoint(const unsigned char *s, int *bytes) {
    unsigned ch = *s, value, minimum;
    int len, i;
    *bytes = 1;
    if (ch < 128u) return ch;
    if (ch >= 0xC2u && ch < 0xE0u) {
        len = 2; value = ch & 31u; minimum = 0x80u;
    } else if (ch >= 0xE0u && ch < 0xF0u) {
        len = 3; value = ch & 15u; minimum = 0x800u;
    } else if (ch >= 0xF0u && ch < 0xF5u) {
        len = 4; value = ch & 7u; minimum = 0x10000u;
    } else return 0xFFFFFFFFu;
    for (i = 1; i < len; ++i) {
        if ((s[i] & 0xC0u) != 0x80u) return 0xFFFFFFFFu;
        value = (value << 6) | (s[i] & 63u);
    }
    if (value < minimum || value > 0x10FFFFu || (value >= 0xD800u && value <= 0xDFFFu))
        return 0xFFFFFFFFu;
    *bytes = len;
    return value;
}

static int normalize(const char *text, Normalized *n) {
    size_t pos = 0, written = 0;
    unsigned ch;
    int len, i;
    if (!text || strlen(text) >= TASK_TEXT_CAP) return 0;
    while (text[pos]) {
        ch = codepoint((const unsigned char *)text + pos, &len);
        if (ch == 0xFFFFFFFFu) return 0;
        if (ch >= 0xFF01u && ch <= 0xFF5Eu) ch -= 0xFEE0u;
        else if (ch == 0x3000u || ch == 0x00A0u) ch = ' ';
        else if (ch == 0x3002u) ch = ';';
        else if (ch == 0x201Cu || ch == 0x201Du) ch = '"';
        else if (ch == 0x2018u || ch == 0x2019u) ch = '\'';
        if (ch < 128u) {
            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
            n->source[written] = (unsigned)pos;
            n->text[written++] = (char)ch;
        } else {
            for (i = 0; i < len; ++i) {
                n->source[written] = (unsigned)pos + (unsigned)i;
                n->text[written++] = text[pos + i];
            }
        }
        pos += (size_t)len;
    }
    n->source[written] = (unsigned)pos;
    n->text[written] = '\0';
    return 1;
}

static int digit(char ch) { return ch >= '0' && ch <= '9'; }
static int word(char ch) { return digit(ch) || (ch >= 'A' && ch <= 'Z') || ch == '_'; }
static int gap(char ch) { return ch == ' ' || ch == '\t'; }

static int starts(const char *at, const char *end, const char *s) {
    size_t count = strlen(s);
    return (size_t)(end - at) >= count && !memcmp(at, s, count);
}

static const char *seek(Span span, const char *phrase) {
    const char *p;
    size_t len = strlen(phrase);
    for (p = span.first; (size_t)(span.last - p) >= len; ++p)
        if (!memcmp(p, phrase, len)) return p;
    return NULL;
}

static const char *earliest(Span span, const char *const *words) {
    const char *p, *best = NULL;
    for (; *words; ++words) {
        p = seek(span, *words);
        if (p && (!best || p < best)) best = p;
    }
    return best;
}

static int has(Span span, const char *s) { return seek(span, s) != NULL; }

static Span make_span(const char *p, const char *end) {
    Span s;
    s.first = p;
    s.last = end;
    return s;
}

static Span tail(Span s, const char *p) { return make_span(p, s.last); }
static Span head(Span s, const char *p) { return make_span(s.first, p); }

static const char *spaces(const char *p, const char *end) {
    while (p < end && gap(*p)) ++p;
    return p;
}

static int negated(Span span, const char *at) {
    static const char *const words[] = {"不", "无需", "禁止", "不用", "取消", NULL};
    const char *end = at;
    size_t n;
    unsigned i;
    while (end > span.first && gap(end[-1])) --end;
    for (i = 0; words[i]; ++i) {
        n = strlen(words[i]);
        if ((size_t)(end - span.first) >= n && !memcmp(end - n, words[i], n)) return 1;
    }
    return 0;
}

static void record(Parser *p, int field, int value, int status, const char *first, const char *last) {
    TaskEvidence *ev = &p->ev[field];
    unsigned from, to;
    if (ev->status == TASK_CONFLICT) return;
    if ((status == TASK_FOUND || status == TASK_CONFLICT) &&
        ev->status == TASK_FOUND && p->spec->v[field] != value) status = TASK_CONFLICT;
    if (status == TASK_REVIEW && ev->status == TASK_FOUND) return;
    from = p->normalized.source[first - p->normalized.text];
    to = p->normalized.source[last - p->normalized.text];
    if (status == TASK_CONFLICT && ev->length) {
        if (ev->start < from) from = ev->start;
        if (ev->start + ev->length > to) to = ev->start + ev->length;
    }
    ev->start = from;
    ev->length = to - from;
    ev->status = (unsigned char)status;
    if (status != TASK_CONFLICT) p->spec->v[field] = value;
}

static void review(Parser *p, int field, const char *first, const char *last) {
    record(p, field, p->spec->v[field], TASK_REVIEW, first, last);
}

static void note_choices(Parser *p, int field, Span s, const char *word0,
                         int val0, const char *word1, int val1) {
    const char *q;
    if (word0) {
        q = seek(s, word0);
        if (q && !negated(s, q)) record(p, field, val0, TASK_FOUND, q, q + strlen(word0));
    }
    if (word1) {
        q = seek(s, word1);
        if (q && !negated(s, q)) record(p, field, val1, TASK_FOUND, q, q + strlen(word1));
    }
}

static int chinese_digit(unsigned ch) {
    switch (ch) {
    case 0x96F6u: case 0x3007u: return 0;
    case 0x4E00u: return 1;
    case 0x4E8Cu: case 0x4E24u: return 2;
    case 0x4E09u: return 3;
    case 0x56DBu: return 4;
    case 0x4E94u: return 5;
    case 0x516Du: return 6;
    case 0x4E03u: return 7;
    case 0x516Bu: return 8;
    case 0x4E5Du: return 9;
    }
    return -1;
}

static const char *integer(const char *p, const char *end, int *out, int *width) {
    const char *start = p;
    unsigned ch;
    int n = 0, d, len, unit, total = 0, prev = 10000, unit_seen = 0;
    if (width) *width = 0;
    if (p < end && digit(*p)) {
        while (p < end && digit(*p)) {
            d = *p++ - '0';
            if (n > (INT_MAX - d) / 10) return NULL;
            n = n * 10 + d;
        }
        if (width) *width = (int)(p - start);
        *out = n;
        return p;
    }
    while (p < end) {
        ch = codepoint((const unsigned char *)p, &len);
        if (p + len > end) break;
        d = chinese_digit(ch);
        if (d >= 0) {
            if (n > 999) return NULL;
            n = n * 10 + d;
            if (width) ++*width;
        } else {
            if (ch == 0x5341u) unit = 10;
            else if (ch == 0x767Eu) unit = 100;
            else if (ch == 0x5343u) unit = 1000;
            else break;
            if (unit >= prev || n > 9) return NULL;
            if (n == 0) n = 1;
            total += n * unit;
            unit_seen = 1;
            n = 0;
            prev = unit;
        }
        p += len;
    }
    if (p == start) return NULL;
    if (width && unit_seen) *width = 0;
    *out = total + n;
    return p;
}

static int hexdigit(char ch) {
    if (digit(ch)) return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static const char *hex_number(const char *p, const char *end, int *value, int allow_bare) {
    const char *start;
    int n = 0, d, prefixed = starts(p, end, "0X");
    if (prefixed) p += 2;
    start = p;
    while (p < end && (d = hexdigit(*p)) >= 0) {
        if (n > (INT_MAX - d) / 16) return NULL;
        n = n * 16 + d;
        ++p;
    }
    if (p == start) return NULL;
    if (p < end && *p == 'H') ++p;
    else if (!prefixed && !allow_bare) return NULL;
    if (p < end && word(*p)) return NULL;
    *value = n;
    return p;
}

static const char *parse_number(const char *p, const char *end, int *out) {
    const char *q = hex_number(p, end, out, 0);
    return q ? q : integer(p, end, out, NULL);
}

/* Time tokens carry an explicit suffix or MM:SS delimiter. */
static const char *duration(const char *p, const char *end, int *ms) {
    const char *q, *r;
    int number, fraction, denom, scale, seconds, sign = 1;
    double value;
    if (p < end && *p == '-') { sign = -1; ++p; }
    else if (starts(p, end, "负")) { sign = -1; p += sizeof("负") - 1; }
    if (starts(p, end, "半秒")) {
        *ms = sign * 500;
        return p + sizeof("半秒") - 1;
    }
    q = integer(p, end, &number, NULL);
    if (!q && p + 1 < end && *p == '.' && digit(p[1])) { q = p; number = 0; }
    if (!q) return NULL;
    q = spaces(q, end);
    if (q + 1 < end && *q == ':') {
        r = integer(q + 1, end, &seconds, NULL);
        if (r && seconds < 60 && number <= 9999 && (r == end || !word(*r))) {
            *ms = sign * (number * 60 + seconds) * 1000;
            return r;
        }
        return NULL;
    }
    value = number;
    if (q < end && *q == '.') {
        ++q;
        if (q == end || !digit(*q)) return NULL;
        fraction = 0; denom = 1;
        while (q < end && digit(*q)) {
            if (denom < 1000000) {
                fraction = fraction * 10 + (*q - '0');
                denom *= 10;
            }
            ++q;
        }
        value += (double)fraction / denom;
        q = spaces(q, end);
    }
    scale = 1000;
    if (starts(q, end, "毫秒")) { scale = 1; q += sizeof("毫秒") - 1; }
    else if (starts(q, end, "MS") && (q + 2 == end || !word(q[2]))) { scale = 1; q += 2; }
    else if (starts(q, end, "秒钟")) q += sizeof("秒钟") - 1;
    else if (starts(q, end, "秒")) q += sizeof("秒") - 1;
    else if (q < end && *q == 'S' && (q + 1 == end || !word(q[1]))) ++q;
    else if (starts(q, end, "分钟") || starts(q, end, "分")) {
        scale = 60000;
        q += starts(q, end, "分钟") ? sizeof("分钟") - 1 : sizeof("分") - 1;
        r = spaces(q, end);
        r = integer(r, end, &seconds, NULL);
        if (r && seconds < 60 && starts(r, end, "秒")) {
            value += seconds / 60.0;
            q = r + sizeof("秒") - 1;
        }
    } else return NULL;
    if (value * scale >= (double)INT_MAX - 1.0) return NULL;
    *ms = sign * (int)(value * scale + 0.5);
    return q;
}

static int boundary(Span s, const char *p, size_t n) {
    return (p == s.first || !word(p[-1])) && ((size_t)(s.last - p) == n || !word(p[n]));
}

static const char *word_at(Span s, const char *what) {
    size_t n = strlen(what);
    const char *p = s.first;
    while ((p = seek(make_span(p, s.last), what)) != NULL) {
        if (boundary(s, p, n)) return p;
        ++p;
    }
    return NULL;
}

static const char *latest(Span span, const char *const *phrases) {
    const char *at, *p, *best = NULL;
    for (; *phrases; ++phrases) {
        p = span.first;
        while ((at = seek(make_span(p, span.last), *phrases)) != NULL) {
            if (!best || at > best) best = at;
            p = at + 1;
        }
    }
    return best;
}

static int close_to(const char *p, const char *earlier, unsigned distance) {
    return earlier && (size_t)(p - earlier) <= distance;
}

static const char *after_phrase(Span s, const char *at, const char *phrase) {
    const char *p = spaces(at + strlen(phrase), s.last);
    while (p < s.last && (*p == ':' || *p == '=' || *p == '"' || *p == '\'' || *p == '(')) {
        p = spaces(p + 1, s.last);
    }
    return p;
}

static const char *first_of(Span s, const char *a, const char *b) {
    const char *x = seek(s, a), *y = seek(s, b);
    return !x ? y : !y || x < y ? x : y;
}

static const char *mention_of_adc(Span s) {
    static const char *const cues[] = {"ADC0809", "ADC", "0809", "A/D", "A／D", "模数", "采样", "电位器", NULL};
    return earliest(s, cues);
}

static const char *mention_of_dac(Span s) {
    static const char *const cues[] = {"DAC0832", "DAC", "0832", "D/A", "D／A", "数模", "锯齿", "矩形波", "三角波", "阶梯波", NULL};
    return earliest(s, cues);
}

static int infer_family(Span s, const char **evidence, int *status) {
    static const char *const down[] = {"倒计时", "倒数", "减计时", "倒计", "倒着计时", "往下数", NULL};
    static const char *const up[] = {"正计时", "正向计时", "秒表", "正计", "累加计时", "往上数", NULL};
    static const char *const lamps[] = {"LED", "数据灯", "发光二极管", "流水灯", "点灯", "移灯", NULL};
    static const char *const displays[] = {"数码管", "段选", "位选", "六位显示", "十进制显示", "滚动显示", "显示数字", "显示学号", NULL};
    static const char *const memory[] = {"SRAM", "8000:", "读回", "存储器", "内存验证", NULL};
    static const char *const generic_timer[] = {"计时", "暂停", "计秒", "计到", "00:", NULL};
    const char *a = earliest(s, down), *b = earliest(s, up), *adc, *dac, *mem, *lamp, *display;
    *status = TASK_FOUND;
    if (a || b) {
        *evidence = a && (!b || a < b) ? a : b;
        if (a && b) *status = TASK_CONFLICT;
        return b && (!a || b < a) ? TASK_UP : TASK_DOWN;
    }
    adc = mention_of_adc(s);
    dac = mention_of_dac(s);
    mem = earliest(s, memory);
    lamp = earliest(s, lamps);
    display = earliest(s, displays);
    if (adc) {
        *evidence = adc;
        if (dac || mem || (lamp && display)) *status = TASK_CONFLICT;
        return display ? TASK_ADC_DISPLAY : TASK_ADC_LED;
    }
    if (dac || mem) {
        *evidence = dac && (!mem || dac < mem) ? dac : mem;
        if (dac && mem) *status = TASK_CONFLICT;
        return dac && (!mem || dac < mem) ? TASK_DAC : TASK_SRAM;
    }
    if (lamp) {
        *evidence = lamp;
        if (display) *status = TASK_CONFLICT;
        if ((has(s, "开关") || has(s, "拨码")) && !has(s, "移位") &&
            !has(s, "移灯") && !has(s, "流水灯") && !has(s, "单脉冲"))
            return TASK_SWITCH;
        return TASK_LED;
    }
    *evidence = earliest(s, generic_timer);
    if (*evidence) {
        *status = TASK_REVIEW;
        return has(s, "递减") || has(s, "减一") || has(s, "减1") ? TASK_DOWN : TASK_UP;
    }
    if (display) {
        *evidence = display;
        return TASK_SCROLL;
    }
    *status = TASK_UNSET;
    return TASK_UP;
}

static int is_timer(int kind) { return kind == TASK_UP || kind == TASK_DOWN; }

static void ports(Parser *p, Span s) {
    static const char *const port_names[][5] = {
        {"8255", "PPI", NULL},
        {"8254", "PIT", NULL},
        {"ADC0809", "ADC", "0809", "A/D", NULL},
        {"DAC0832", "DAC", "0832", "D/A", NULL}
    };
    const char *at, *scan = s.first, *q, *nearest;
    int i, field, distance, best, same;
    while ((at = seek(make_span(scan, s.last), "IOY")) != NULL) {
        scan = at + 3;
        if (at > s.first && word(at[-1])) continue;
        q = spaces(scan, s.last);
        if (q == s.last || *q < '0' || *q > '3' || (q + 1 < s.last && word(q[1]))) continue;
        best = 1000; field = -1; same = 0;
        for (i = 0; i < 4; ++i) {
            nearest = latest(head(s, at), port_names[i]);
            distance = nearest ? (int)(at - nearest) : 1000;
            nearest = earliest(tail(s, q + 1), port_names[i]);
            if (nearest && (int)(nearest - at) < distance) distance = (int)(nearest - at);
            if (distance == best && distance < 35) same = 1;
            if (distance < best) { best = distance; field = R_PPI + i; same = 0; }
        }
        if (field >= 0 && best < 35 && !same)
            record(p, field, *q - '0', TASK_FOUND, at, q + 1);
    }
}

static void routes(Parser *p, Span s) {
    static const char *const names[] = {"MIR", "IRQ", "IR", NULL};
    static const char *const srcs[] = {"OUT0", "PIT", "EOC", "8254", "KK1", "KK2", NULL};
    const char *q, *at, *scan = s.first, *source;
    int i, pit_route, irq, kind = p->spec->v[R_KIND];
    int adc_irq = (kind == TASK_ADC_DISPLAY || kind == TASK_ADC_LED) && p->spec->v[R_ADC_WAIT] == TASK_ADC_IRQ;
    int dac_irq = kind == TASK_DAC &&
        (p->spec->v[R_TRIGGER] == TASK_KK1 || p->spec->v[R_TRIGGER] == TASK_KK2);
    while ((at = earliest(make_span(scan, s.last), names)) != NULL) {
        i = starts(at, s.last, "IR") && !starts(at, s.last, "IRQ") ? 2 : 3;
        scan = at + i;
        if (at > s.first && word(at[-1])) continue;
        q = spaces(scan, s.last);
        if (q == s.last || !digit(*q) || (q + 1 < s.last && word(q[1]))) continue;
        if (*q != '6' && *q != '7') {
            review(p, R_IRQ, at, q + 1);
            continue;
        }
        irq = *q - '0';
        if (adc_irq || dac_irq) {
            source = latest(head(s, at), srcs);
            if (!source) source = earliest(tail(s, q + 1), srcs);
            pit_route = source && (starts(source, s.last, "OUT0") ||
                        starts(source, s.last, "PIT") || starts(source, s.last, "8254"));
            if (pit_route && p->spec->v[R_MS] > 0) irq = 13 - irq;
            else if (pit_route) { review(p, R_IRQ, at, q + 1); continue; }
        }
        record(p, R_IRQ, irq, TASK_FOUND, at, q + 1);
    }
}

static int key_token(Span span, const char *at) {
    static const char *const marks[] = {"按下", "按", "键为", "用", "键是", NULL};
    const char *after, *prior;
    if (at >= span.last || hexdigit(*at) < 0 || !boundary(span, at, 1)) return 0;
    after = spaces(at + 1, span.last);
    while (after < span.last && (*after == '"' || *after == '\'')) after = spaces(after + 1, span.last);
    if (digit(*at) && !starts(after, span.last, "键")) {
        prior = latest(head(span, at), marks);
        if (!close_to(at, prior, 10)) return 0;
    }
    return !starts(after, span.last, "卷") && !starts(after, span.last, "题");
}

static void keys(Parser *p, Span s) {
    static const char *const start[] = {"启动", "开始", "开跑", "重开", "重新计时", NULL};
    static const char *const pause[] = {"暂停", "继续", "恢复计时", "停走", NULL};
    static const char *const reset[] = {"复位", "清屏", "清零", "归零", "重置", "归初", NULL};
    static const char *const dac[] = {"换波", "切换波形", "切换", "波形选择", NULL};
    const char *at, *to, *q, *found, *prev = s.first, *before;
    Span action;
    int kind = p->spec->v[R_KIND], field, key;
    if (!is_timer(kind) && kind != TASK_LED && kind != TASK_SCROLL && kind != TASK_DAC) return;
    for (at = s.first; at < s.last; ++at) {
        if (!key_token(s, at)) continue;
        to = at + 1;
        while (to < s.last && !key_token(s, to)) ++to;
        q = spaces(at + 1, to);
        while (q < to && (*q == '"' || *q == '\'')) q = spaces(q + 1, to);
        action = make_span(q, to);
        found = NULL; field = -1; key = hexdigit(*at);
        if (is_timer(kind)) {
            const char *a = earliest(action, start), *b = earliest(action, pause), *c = earliest(action, reset);
            if (a && (!b || a < b) && (!c || a < c)) { field = R_START_KEY; found = a; }
            else if (b && (!c || b < c)) { field = R_PAUSE_KEY; found = b; }
            else if (c) { field = R_RESET_KEY; found = c; }
        } else if (kind == TASK_DAC) {
            if (earliest(action, dac)) field = R_WAVE_KEY;
        } else if (has(action, "移") || has(action, "移动") || has(action, "变换") ||
                   has(action, "下一") || has(action, "步进") || has(action, "切换"))
            field = R_START_KEY;
        /* Also accept “启动键为 A” when the action precedes the key. */
        if (field < 0) {
            action = make_span(prev, at);
            before = latest(action, start);
            if (is_timer(kind) && close_to(at, before, 24) &&
                (has(tail(action, before), "键") || has(tail(action, before), "按"))) field = R_START_KEY;
            before = latest(action, pause);
            if (is_timer(kind) && close_to(at, before, 24) &&
                (has(tail(action, before), "键") || has(tail(action, before), "按"))) field = R_PAUSE_KEY;
            before = latest(action, reset);
            if (is_timer(kind) && close_to(at, before, 24) &&
                (has(tail(action, before), "键") || has(tail(action, before), "按"))) field = R_RESET_KEY;
        }
        if (field >= 0) {
            record(p, field, key, TASK_FOUND, at, found ? to : at + 1);
            if (kind == TASK_LED || kind == TASK_SCROLL || kind == TASK_DAC)
                record(p, R_TRIGGER, TASK_KEY, TASK_FOUND, at, to);
            if (field == R_START_KEY && is_timer(kind) &&
                (has(make_span(prev, to), "重开") || has(make_span(prev, to), "重新开始") ||
                 has(make_span(prev, to), "重新计时") || has(make_span(prev, to), "再按")))
                record(p, R_RESTART, 1, TASK_FOUND, at, to);
        }
        prev = at + 1;
    }
}

static void timer_actions(Parser *p, Span s, int flash) {
    static const char *const endings[] = {
        "到零", "到0", "到时", "计时结束", "时间结束", "归零后", "达到终点", "达到设定", "到达", "结束后", NULL
    };
    const char *reset, *end, *clear, *initial, *zero, *keep, *q;
    static const char *const auto_start[] = {"上电开始", "上电立即计时", "自动开始", "自动启动", "通电开始", NULL};
    reset = first_of(s, "复位", "重置");
    end = earliest(s, endings);
    clear = first_of(s, "清屏", "熄灭");
    initial = first_of(s, "初值", "起始值");
    zero = first_of(s, "清零", "归零");
    keep = first_of(s, "保持", "保留");
    q = earliest(s, auto_start);
    if (q && !negated(s, q)) record(p, R_START_KEY, -1, TASK_FOUND, q, s.last);
    if (end && clear && end < clear && !negated(s, clear))
        record(p, R_FINISH, 1, TASK_FOUND, end, s.last);
    if (end && keep && end < keep && !negated(s, keep))
        record(p, R_FINISH, 0, TASK_FOUND, end, s.last);
    if (!end || (reset && reset < end)) {
        if (clear && (!end || clear < end) && !negated(s, clear) && !has(s, "闪烁"))
            record(p, R_RESET, 2, TASK_FOUND, reset ? reset : clear, s.last);
        if (zero && (!end || zero < end) && !negated(s, zero))
            record(p, R_RESET, 1, TASK_FOUND, reset ? reset : zero, s.last);
        if (reset && initial && reset < initial)
            record(p, R_RESET, 0, TASK_FOUND, reset, s.last);
        else if (reset && !clear && !zero) review(p, R_RESET, reset, s.last);
    }
    note_choices(p, R_RESTART, s, "忽略启动键", 0, "启动键重开", 1);
    note_choices(p, R_KEEP_PHASE, s, "保留余拍", 1, "重新等满", 0);
    note_choices(p, R_KEEP_PHASE, s, "保留半秒", 1, "舍弃余拍", 0);
    note_choices(p, R_SECONDS, s, "MM:SS", 0, "显示秒数", 1);
    note_choices(p, R_SECONDS, s, "分秒显示", 0, "显示总秒数", 1);
    if (flash && (q = first_of(s, "整屏", "全屏")) != NULL)
        record(p, R_FLASH_MASK, 63, TASK_FOUND, q, s.last);
    if (flash && (has(s, "闪") || has(s, "位"))) {
        int mask = 0;
        const char *lo = NULL, *hi = NULL, *at = s.first;
        while ((at = seek(make_span(at, s.last), "X")) != NULL) {
            if (at + 1 < s.last && at[1] >= '1' && at[1] <= '6' && boundary(s, at, 2)) {
                mask |= 1 << (at[1] - '1');
                if (!lo) lo = at;
                hi = at + 2;
            }
            ++at;
        }
        if (lo) {
            if (mask && (has(s, "~") || has(s, "～") || has(s, "至") || has(s, "-"))) {
                int high = 5, low = 0;
                while (!(mask & (1 << low))) ++low;
                while (!(mask & (1 << high))) --high;
                mask = ((1 << (high - low + 1)) - 1) << low;
            }
            record(p, R_FLASH_MASK, mask, TASK_FOUND, lo, hi);
        }
    }
}

static void time_fields(Parser *p, Span s, int flash) {
    static const char *const intervals[] = {
        "每隔", "每", "间隔", "周期", "以", "步长", "定时节拍", "更新频率", NULL
    };
    static const char *const begin[] = {"从", "初值", "起始值", "起点", "开始值", NULL};
    static const char *const end[] = {"到", "至", "终点", "达到", "停止在", NULL};
    static const char *const threshold[] = {"倒数最后", "最后", "还剩", "剩余", "剩下", "剩", "距终点", NULL};
    const char *at, *q, *k, *time_ref, *first_ref, *end_ref, *flash_ref;
    int ms, num, field, unitless, sign, kind = p->spec->v[R_KIND], timer = is_timer(kind);
    int clause_has_flash = has(s, "闪烁") || has(s, "闪动") || has(s, "亮灭");
    if (!timer && kind != TASK_LED && kind != TASK_SCROLL && kind != TASK_ADC_LED &&
        kind != TASK_ADC_DISPLAY && kind != TASK_DAC) return;
    q = s.first;
    while (q < s.last) {
        at = q++;
        if ((unsigned char)*at >= 0x80u && ((unsigned char)*at & 0xC0u) != 0xC0u) continue;
        if (at > s.first && (word(at[-1]) || at[-1] == '.') && digit(*at)) continue;
        unitless = 0;
        k = duration(at, s.last, &ms);
        if (!k && timer) {
            sign = *at == '-' || starts(at, s.last, "负") ? -1 : 1;
            k = integer(at + (sign == 1 ? 0 : *at == '-' ? 1 : sizeof("负") - 1), s.last, &num, NULL);
            if (k && num <= INT_MAX / 1000 && (k == s.last || !word(*k))) {
                ms = sign * num * 1000;
                unitless = 1;
            } else k = NULL;
        }
        if (!k) continue;
        q = k;
        time_ref = latest(head(s, at), intervals);
        first_ref = timer ? latest(head(s, at), begin) : NULL;
        end_ref = timer ? latest(head(s, at), end) : NULL;
        flash_ref = timer && flash ? latest(head(s, at), threshold) : NULL;
        if (!close_to(at, time_ref, 18)) time_ref = NULL;
        if (!close_to(at, first_ref, 18)) first_ref = NULL;
        if (!close_to(at, end_ref, 18)) end_ref = NULL;
        if (!close_to(at, flash_ref, 18)) flash_ref = NULL;
        field = -1;
        if (!unitless && time_ref && (!flash_ref || time_ref > flash_ref) &&
            (!first_ref || time_ref > first_ref) && (!end_ref || time_ref > end_ref)) {
            if (timer && clause_has_flash && !has(make_span(time_ref, at), "计秒")) {
                field = R_FLASH_MS;
                if (has(head(s, at), "闪烁周期") || has(head(s, at), "亮灭周期") ||
                    has(tail(s, k), "为周期")) {
                    if (ms % 2) { review(p, field, time_ref, k); continue; }
                    ms /= 2;
                }
            } else field = R_MS;
            if (ms > 0) record(p, field, ms, TASK_FOUND, time_ref, k);
            else review(p, field, time_ref, k);
            continue;
        }
        if (!timer) {
            if (!unitless && has(tail(s, k), "周期"))
                record(p, R_MS, ms, TASK_FOUND, at, k);
            continue;
        }
        if (flash_ref && (!first_ref || flash_ref > first_ref) && (!end_ref || flash_ref > end_ref))
            field = R_FLASH_AT;
        else if (end_ref && (!first_ref || end_ref > first_ref)) field = R_LAST;
        else if (first_ref) field = R_FIRST;
        else if (!unitless && !clause_has_flash &&
                 (has(s, "正计时") || has(s, "倒计时") || has(s, "倒数") ||
                  has(s, "总时长") || has(s, "时长") || has(s, "秒表")))
            field = kind == TASK_DOWN ? R_FIRST : R_LAST;
        if (field == -1) continue;
        if (ms % 1000) review(p, field, at, k);
        else record(p, field, ms / 1000, TASK_FOUND, at, k);
    }
}

static void digital_fields(Parser *p, Span s) {
    static const char *const actions[] = {"向左移", "向右移", "左移", "右移", "移动", "步进", "移", NULL};
    static const char *const starts_led[] = {"从", "初始", "起点", "开始", "先亮", "首先", NULL};
    static const char *const ends_led[] = {"到", "至", "最后", "停在", "终点", NULL};
    static const char *const content[] = {"显示", "内容", "学号", "数字", NULL};
    const char *q, *z, *target, *begin, *end;
    int value, width, kind = p->spec->v[R_KIND];
    if (kind != TASK_LED && kind != TASK_SCROLL) return;
    note_choices(p, R_RIGHT, s, "向左", 0, "向右", 1);
    note_choices(p, R_RIGHT, s, "左移", 0, "右移", 1);
    note_choices(p, R_WRAP, s, "不循环", 0, "循环", 1);
    note_choices(p, R_WRAP, s, "停在", 0, "回到起点", 1);
    note_choices(p, R_WRAP, s, "停止", 0, "往复循环", 1);
    q = earliest(s, actions);
    while (q) {
        target = NULL;
        if (starts(q, s.last, "步进")) target = q + sizeof("步进") - 1;
        else {
            target = seek(tail(s, q), "移");
            target += starts(target, s.last, "移动") ? sizeof("移动") - 1 : sizeof("移") - 1;
        }
        target = spaces(target, s.last);
        z = integer(target, s.last, &value, NULL);
        if (z && (starts(spaces(z, s.last), s.last, "位") ||
                  starts(spaces(z, s.last), s.last, "格") ||
                  starts(q, s.last, "步进"))) record(p, R_STEP, value, TASK_FOUND, q, z);
        q = earliest(tail(s, q + 1), actions);
    }
    if ((q = word_at(s, "KK1")) != NULL)
        record(p, R_TRIGGER, TASK_KK1, TASK_FOUND, q, q + 3);
    if ((q = word_at(s, "KK2")) != NULL)
        record(p, R_TRIGGER, TASK_KK2, TASK_FOUND, q, q + 3);
    if (p->ev[R_TRIGGER].status == TASK_SUGGESTED &&
        (has(s, "任意键") || has(s, "按键触发") || has(s, "每按一次键"))) {
        record(p, R_TRIGGER, TASK_KEY, TASK_FOUND, s.first, s.last);
        record(p, R_START_KEY, -1, TASK_FOUND, s.first, s.last);
    }
    if (kind == TASK_SCROLL) {
        for (q = s.first; q < s.last; ++q) {
            for (width = 0; content[width]; ++width) {
                if (starts(q, s.last, content[width])) {
                    target = after_phrase(s, q, content[width]);
                    if (starts(target, s.last, "数字")) target = after_phrase(s, target, "数字");
                    z = integer(target, s.last, &value, &width);
                    if (z && width && (z == s.last || !word(*z))) {
                        record(p, R_DIGITS, value, TASK_FOUND, target, z);
                        record(p, R_DIGIT_LEN, width, TASK_FOUND, target, z);
                        q = z - 1;
                    }
                    break;
                }
            }
        }
        if (has(s, "固定显示") || has(s, "静态显示") || has(s, "显示固定"))
            record(p, R_MS, 0, TASK_FOUND, s.first, s.last);
        return;
    }
    q = s.first;
    while ((q = seek(tail(s, q), "D")) != NULL) {
        z = q + 1;
        if (z == s.last || !digit(*z) || !boundary(s, q, 2)) { ++q; continue; }
        value = *z - '0';
        begin = latest(head(s, q), starts_led);
        end = latest(head(s, q), ends_led);
        if (close_to(q, end, 15) && (!begin || end > begin))
            record(p, R_LAST, value, TASK_FOUND, end, z + 1);
        else if (close_to(q, begin, 15) || starts(spaces(z + 1, s.last), s.last, "开始") ||
                 starts(spaces(z + 1, s.last), s.last, "到") ||
                 starts(spaces(z + 1, s.last), s.last, "至"))
            record(p, R_FIRST, value, TASK_FOUND, q, z + 1);
        else if (starts(spaces(z + 1, s.last), s.last, "停止"))
            record(p, R_LAST, value, TASK_FOUND, q, z + 1);
        q = z + 1;
    }
}

static void adc_fields(Parser *p, Span s) {
    static const char *const delay[] = {"延时采样", "延时法", "固定延时", "软件延时", "延时读取", "延时等待", NULL};
    static const char *const poll[] = {"查询", "轮询", "PA7", "查询EOC", NULL};
    static const char *const irq[] = {"EOC中断", "EOC 中断", "采样中断", "完成中断", "中断采样", "转换完成中断", NULL};
    static const char *const level[] = {"阈值", "低于", "小于", "高于", "大于", "不低于", "达到", "超过", "≤", "≥", NULL};
    const char *at, *z, *n, *scan = s.first;
    int value, action, cmp;
    if ((at = earliest(s, delay)) != NULL && !negated(s, at))
        record(p, R_ADC_WAIT, TASK_ADC_DELAY, TASK_FOUND, at, s.last);
    if ((at = earliest(s, poll)) != NULL && !negated(s, at))
        record(p, R_ADC_WAIT, TASK_ADC_POLL, TASK_FOUND, at, s.last);
    at = earliest(s, irq);
    if (!at && has(s, "EOC") &&
        (has(s, "MIR") || has(s, "IRQ") || has(s, "中断") || has(s, "IR6") || has(s, "IR7")))
        at = seek(s, "EOC");
    if (at && !negated(s, at))
        record(p, R_ADC_WAIT, TASK_ADC_IRQ, TASK_FOUND, at, s.last);
    while (scan < s.last) {
        at = earliest(tail(s, scan), level);
        if (!at) break;
        for (cmp = 0; level[cmp] && !starts(at, s.last, level[cmp]); ++cmp) {}
        scan = at + strlen(level[cmp]);
        n = after_phrase(s, at, level[cmp]);
        z = parse_number(n, s.last, &value);
        if (!z || negated(s, at)) continue;
        action = -1;
        if (has(s, "饱和") || has(s, "限幅") || has(s, "钳位")) action = 2;
        else if (has(s, "清屏") || has(s, "熄灭") || has(s, "消隐") || has(s, "灭灯")) {
            if (cmp == 1 || cmp == 2 || cmp == 8) action = 0;
            else if (cmp > 2) action = 1;
        }
        if (cmp == 8 || (cmp == 3 || cmp == 4 || cmp == 7)) {
            /* The generator supports < and >=; <= and > need an
               adjusted transition value or explicit confirmation. */
            if (action >= 0 && action < 2) {
                if (value >= 255) { review(p, R_ADC_ACTION, at, s.last); action = -1; }
                else ++value;
            }
        }
        record(p, R_THRESHOLD, value, TASK_FOUND, at, z);
        if (action >= 0) record(p, R_ADC_ACTION, action, TASK_FOUND, at, s.last);
        else review(p, R_ADC_ACTION, at, s.last);
    }
}

static void wave_fields(Parser *p, Span s) {
    const char *at, *best = NULL;
    int wave = 0, count = 0;
    int i;
    static const char *const names[][4] = {
        {"锯齿", NULL}, {"方波", "矩形波", NULL}, {"三角波", "三角", NULL},
        {"阶梯波", "阶梯", NULL}
    };
    if (p->spec->v[R_KIND] == TASK_DAC) {
        if ((at = word_at(s, "KK1")) != NULL)
            record(p, R_TRIGGER, TASK_KK1, TASK_FOUND, at, at + 3);
        if ((at = word_at(s, "KK2")) != NULL)
            record(p, R_TRIGGER, TASK_KK2, TASK_FOUND, at, at + 3);
    }
    for (i = 0; i < 4; ++i) {
        at = earliest(s, names[i]);
        if (at && !negated(s, at)) {
            ++count;
            if (!best || at < best) { wave = i; best = at; }
        }
    }
    if (!best) return;
    if (count > 1 && !has(s, "初始") && !has(s, "先输出"))
        record(p, R_WAVE, wave, TASK_REVIEW, best, s.last);
    else record(p, R_WAVE, wave, TASK_FOUND, best, s.last);
}

static void memory_fields(Parser *p, Span s) {
    const char *q, *r, *z;
    int value, seg;
    for (q = s.first; q < s.last; ++q) {
        if (!digit(*q) || (q > s.first && word(q[-1]))) continue;
        /* A segment:offset pair uses little assembly-style hex words. */
        r = q;
        while (r < s.last && hexdigit(*r) >= 0) ++r;
        if (r - q != 4 || r == s.last || *r != ':') continue;
        z = hex_number(q, r, &seg, 1);
        r = hex_number(r + 1, s.last, &value, 1);
        if (!z || !r) continue;
        if (seg == 0x8000) record(p, R_MEM_ADDR, value, TASK_FOUND, q, r);
        else review(p, R_MEM_ADDR, q, r);
        q = r - 1;
    }
    if ((q = first_of(s, "偏移", "偏移量")) != NULL) {
        r = after_phrase(s, q, starts(q, s.last, "偏移量") ? "偏移量" : "偏移");
        z = parse_number(r, s.last, &value);
        if (z) record(p, R_MEM_ADDR, value, TASK_FOUND, q, z);
    }
    for (q = s.first; q < s.last; ++q) {
        if (q > s.first && word(q[-1])) continue;
        r = integer(q, s.last, &value, NULL);
        if (!r) continue;
        z = spaces(r, s.last);
        if (starts(z, s.last, "个")) z = spaces(z + sizeof("个") - 1, s.last);
        if (starts(z, s.last, "字节")) {
            if (value % 2) review(p, R_MEM_COUNT, q, z + sizeof("字节") - 1);
            else record(p, R_MEM_COUNT, value / 2, TASK_FOUND, q, z + sizeof("字节") - 1);
        } else if (starts(z, s.last, "字")) record(p, R_MEM_COUNT, value, TASK_FOUND, q, z + sizeof("字") - 1);
        q = r - 1;
    }
    if ((q = seek(s, "递增")) != NULL)
        record(p, R_PATTERN, 0, TASK_FOUND, q, q + sizeof("递增") - 1);
    if ((q = first_of(s, "55AA", "AA55")) != NULL)
        record(p, R_PATTERN, 1, TASK_FOUND, q, s.last);
    if ((q = seek(s, "FFFF")) != NULL)
        record(p, R_PATTERN, 2, TASK_FOUND, q, s.last);
}

static int separator(char c) {
    return c == ',' || c == ';' || c == '!' || c == '?' || c == '\r' || c == '\n';
}

static int next_clause(Span text, const char **cursor, Span *clause) {
    const char *start = *cursor, *q;
    while (start < text.last && (separator(*start) || gap(*start))) ++start;
    if (start == text.last) return 0;
    q = start;
    while (q < text.last && !separator(*q)) ++q;
    *cursor = q;
    while (q > start && gap(q[-1])) --q;
    *clause = make_span(start, q);
    return 1;
}

static const char *unsupported(Span s) {
    static const char *const buzz[] = {
        "蜂鸣器报警", "蜂鸣器响", "蜂鸣器发声", "驱动蜂鸣器", "控制蜂鸣器", "蜂鸣器鸣叫", NULL
    };
    static const char *const serial[] = {
        "串口发送", "串口接收", "串口通信", "通过串口", "串行口发送", "串行口接收", NULL
    };
    const char *at = earliest(s, buzz);
    if (at && !negated(s, at)) return "题目要求蜂鸣器输出。当前规则表覆盖 LED 与数码管，可另行编写蜂鸣器部分。";
    at = earliest(s, serial);
    if (at && !negated(s, at)) return "题目要求串口收发。当前题目生成器按课程范围跳过串口实验。";
    return NULL;
}

const char *task_parse(const char *text, int kind_hint, TaskSpec *out, TaskEvidence ev[R_COUNT]) {
    Parser p;
    Span full, clause;
    const char *where, *cursor, *flash_word, *dac, *hint, *phrase_end, *error;
    int status, inferred, kind, i;
    if (!out || !ev || kind_hint < -1 || kind_hint >= TASK_KIND_COUNT)
        return "选择的题型无效。";
    if (!normalize(text, &p.normalized)) return "题面超过长度限制或含无效的 UTF-8。";
    full = make_span(p.normalized.text, p.normalized.text + strlen(p.normalized.text));
    error = unsupported(full);
    if (error) return error;
    inferred = infer_family(full, &where, &status);
    kind = kind_hint < 0 ? inferred : kind_hint;
    task_defaults(out, kind);
    p.spec = out;
    p.ev = ev;
    memset(ev, 0, sizeof(*ev) * R_COUNT);
    for (i = 0; i < R_COUNT; ++i) ev[i].status = TASK_SUGGESTED;
    if (kind_hint >= 0) ev[R_KIND].status = TASK_EDITED;
    else if (where) {
        phrase_end = where;
        while (phrase_end < full.last && !separator(*phrase_end)) ++phrase_end;
        out->v[R_KIND] = kind;
        record(&p, R_KIND, kind, status,
               status == TASK_CONFLICT ? full.first : where, status == TASK_CONFLICT ? full.last : phrase_end);
    } else ev[R_KIND].status = TASK_UNSET;
    flash_word = first_of(full, "闪烁", "闪动");
    if (flash_word && negated(full, flash_word)) flash_word = NULL;
    if (is_timer(kind) && (dac = mention_of_dac(full)) != NULL) {
        if (has(full, "同时") || has(full, "并输出") || has(full, "同时输出"))
            record(&p, R_AUX_DAC, 1, TASK_FOUND, dac, full.last);
        else review(&p, R_AUX_DAC, dac, full.last);
    }
    cursor = full.first;
    while (next_clause(full, &cursor, &clause)) {
        ports(&p, clause);
        keys(&p, clause);
        time_fields(&p, clause, flash_word != NULL);
        if (is_timer(kind)) {
            timer_actions(&p, clause, flash_word != NULL);
            if (out->v[R_AUX_DAC]) wave_fields(&p, clause);
        } else if (kind == TASK_LED || kind == TASK_SCROLL) digital_fields(&p, clause);
        else if (kind == TASK_ADC_LED || kind == TASK_ADC_DISPLAY) adc_fields(&p, clause);
        else if (kind == TASK_DAC) wave_fields(&p, clause);
        else if (kind == TASK_SRAM) memory_fields(&p, clause);
    }
    cursor = full.first;
    while (next_clause(full, &cursor, &clause)) routes(&p, clause);
    if (kind == TASK_LED || kind == TASK_SCROLL) {
        if (ev[R_MS].status == TASK_FOUND && out->v[R_MS] > 0) {
            if (ev[R_TRIGGER].status == TASK_FOUND && out->v[R_TRIGGER] != TASK_CLOCK)
                ev[R_TRIGGER].status = TASK_CONFLICT;
            else { out->v[R_TRIGGER] = TASK_CLOCK; ev[R_TRIGGER] = ev[R_MS]; }
        }
        if (kind == TASK_LED && out->v[R_RIGHT]) {
            if (ev[R_FIRST].status == TASK_SUGGESTED) out->v[R_FIRST] = 7;
            if (ev[R_LAST].status == TASK_SUGGESTED) out->v[R_LAST] = 0;
        }
    }
    if (is_timer(kind) && flash_word && ev[R_FLASH_AT].status == TASK_SUGGESTED) {
        out->v[R_FLASH_AT] = 5;
        review(&p, R_FLASH_AT, flash_word, flash_word + strlen(starts(flash_word, full.last, "闪烁") ? "闪烁" : "闪动"));
    }
    if (is_timer(kind) && (hint = first_of(full, "1MHZ", "1 MHZ")) != NULL)
        review(&p, R_MS, hint, full.last);
    return NULL;
}

static const char *heading_end(Span s, const char *at) {
    const char *p = spaces(at + 1, s.last);
    if (starts(p, s.last, "卷")) p += sizeof("卷") - 1;
    else if (starts(p, s.last, "题")) p += sizeof("题") - 1;
    else return NULL;
    p = spaces(p, s.last);
    if (p == s.last || *p == ':' || *p == '\n' || *p == '\r' || *p == ')' || *p == '.' ||
        starts(p, s.last, "、") ||
        starts(p, s.last, "】") || starts(p, s.last, "〕"))
        return p;
    return NULL;
}

static const char *heading_start(Span s, const char *at) {
    const char *p = at;
    while (p > s.first && gap(p[-1])) --p;
    if (p > s.first && p[-1] == '(') return p - 1;
    if ((size_t)(p - s.first) >= sizeof("【") - 1 &&
        !memcmp(p - (sizeof("【") - 1), "【", sizeof("【") - 1))
        return p - (sizeof("【") - 1);
    if ((size_t)(p - s.first) >= sizeof("〔") - 1 &&
        !memcmp(p - (sizeof("〔") - 1), "〔", sizeof("〔") - 1))
        return p - (sizeof("〔") - 1);
    return at;
}

static int ab_pair(const Normalized *n, unsigned ranges[4]) {
    Span s;
    const char *at, *a = NULL, *b = NULL, *end;
    s = make_span(n->text, n->text + strlen(n->text));
    for (at = s.first; at < s.last; ++at) {
        if ((*at != 'A' && *at != 'B') || !boundary(s, at, 1)) continue;
        end = heading_end(s, at);
        if (!end) continue;
        if (*at == 'A') { if (a) return 0; a = heading_start(s, at); }
        else { if (b) return 0; b = heading_start(s, at); }
    }
    if (!a || !b) return 0;
    ranges[0] = n->source[a - n->text];
    ranges[2] = n->source[b - n->text];
    ranges[1] = (a < b ? ranges[2] : n->source[s.last - n->text]) - ranges[0];
    ranges[3] = (b < a ? ranges[0] : n->source[s.last - n->text]) - ranges[2];
    return 1;
}

static int part_number(const char *at, const char *end) {
    int value;
    if (at == end || *at != '(') return 0;
    at = spaces(at + 1, end);
    if (at == end || *at < '1' || *at > '9') return 0;
    value = *at - '0';
    at = spaces(at + 1, end);
    return at < end && *at == ')' ? value : 0;
}

static int numbered_pair(const Normalized *n, unsigned ranges[4]) {
    const char *end = n->text + strlen(n->text);
    const char *line = n->text, *a = NULL, *b = NULL, *stop = end, *at;
    int number;
    while (line < end) {
        at = spaces(line, end);
        number = part_number(at, end);
        if (number == 1) {
            if (a) return 0;
            a = at;
        } else if (number == 2 && a) {
            if (b) return 0;
            b = at;
        } else if (number > 2 && b) {
            stop = at;
            break;
        }
        while (line < end && *line != '\r' && *line != '\n') ++line;
        while (line < end && (*line == '\r' || *line == '\n')) ++line;
    }
    if (!a || !b) return 0;
    ranges[0] = n->source[a - n->text];
    ranges[2] = n->source[b - n->text];
    ranges[1] = ranges[2] - ranges[0];
    ranges[3] = n->source[stop - n->text] - ranges[2];
    return 1;
}

int task_split(const char *text, unsigned ranges[4]) {
    Normalized n;
    if (!ranges) return 0;
    memset(ranges, 0, 4 * sizeof(ranges[0]));
    if (!normalize(text, &n) || !ab_pair(&n, ranges)) return 0;
    return 2;
}

int task_split_kind(const char *text, unsigned ranges[4]) {
    Normalized n;
    if (!ranges) return 0;
    memset(ranges, 0, 4 * sizeof(ranges[0]));
    if (!normalize(text, &n)) return 0;
    if (ab_pair(&n, ranges)) return 1;
    return numbered_pair(&n, ranges) ? 2 : 0;
}
