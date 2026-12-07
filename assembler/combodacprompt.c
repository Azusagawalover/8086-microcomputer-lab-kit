#include "combodacprompt.h"
#include "combodacinput.h"
#include "task_rules.h"

#include <limits.h>
#include <string.h>

#define DAC_INTERVAL_MAX_MS 65535u
#define DAC_CYCLE_MAX_MS (DAC_INTERVAL_MAX_MS * COMBO_DAC_PLAY_MAX_SAMPLES)

typedef struct {
    const char *at, *end;
} Cursor;

static int space(char ch) {
    return ch == ' ' || ch == '\t';
}

static int digit(char ch) {
    return ch >= '0' && ch <= '9';
}

static void trim(Cursor *q) {
    while (q->at < q->end && space(*q->at)) ++q->at;
}

static int take(Cursor *q, const char *word) {
    size_t length = strlen(word);
    if ((size_t)(q->end - q->at) < length || memcmp(q->at, word, length)) return 0;
    q->at += length;
    trim(q);
    return 1;
}

static int any(Cursor *q, const char *const *words) {
    while (*words) if (take(q, *words++)) return 1;
    return 0;
}

static int comma(Cursor *q) {
    return take(q, ",") || take(q, "、") || take(q, "，");
}

static int number(Cursor *q, unsigned limit, unsigned *value) {
    static const char *const chinese[] = {"零", "一", "二", "三", "四", "五",
                                         "六", "七", "八", "九"};
    const char *p = q->at;
    unsigned result = 0, n;
    if (p < q->end && digit(*p)) {
        do {
            n = (unsigned)(*p++ - '0');
            if (n > limit || result > (limit - n) / 10u) return 0;
            result = result * 10u + n;
        } while (p < q->end && digit(*p));
        q->at = p;
        trim(q);
        *value = result;
        return 1;
    }
    for (n = 0; n < sizeof(chinese) / sizeof(chinese[0]); ++n) {
        if (n <= limit && take(q, chinese[n])) {
            *value = n;
            return 1;
        }
    }
    if (limit >= 2 && take(q, "两")) {
        *value = 2;
        return 1;
    }
    return 0;
}

static int duration(Cursor *q, unsigned *ms) {
    static const char *const milliseconds[] = {"毫秒", "MS", "ms", NULL};
    static const char *const seconds[] = {"秒钟", "秒", "S", "s", NULL};
    unsigned whole, fraction = 0, scale = 100, step;
    int decimal;
    if (!number(q, DAC_CYCLE_MAX_MS, &whole)) return 0;
    decimal = take(q, ".");
    if (decimal) {
        if (q->at == q->end || !digit(*q->at)) return 0;
        do {
            step = (unsigned)(*q->at++ - '0');
            if (!scale && step) return 0;
            fraction += scale * step;
            scale /= 10u;
        } while (q->at < q->end && digit(*q->at));
        trim(q);
    }
    if (!decimal && any(q, milliseconds)) {
        *ms = whole;
        return whole != 0;
    }
    if (!any(q, seconds) || whole > DAC_CYCLE_MAX_MS / 1000u) return 0;
    *ms = whole * 1000u + fraction;
    return *ms > 0 && *ms <= DAC_CYCLE_MAX_MS;
}

static int hard_boundary(char ch) {
    return ch == ';' || ch == '!' || ch == '?' || ch == '\r' || ch == '\n';
}

static int keypad_digit(char ch) {
    if (digit(ch)) return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -2;
}

/* Unsupported key names stay attached to the DAC sentence for review. */
static void trigger(Cursor *q, ComboDacPrompt *draft) {
    static const char *const startup[] = {"上电后", "启动后", "开机后", "上电时", "程序启动后", NULL};
    Cursor key = *q, scan;
    int value = -2;
    const char *name, *tail;
    if (any(q, startup)) {
        draft->start.end = q->at;
        draft->trigger_explicit = 1;
        comma(q);
    } else if (take(&key, "按")) {
        take(&key, "下");
        name = key.at;
        for (scan = key; scan.at < scan.end && !hard_boundary(*scan.at) && *scan.at != ','; ++scan.at) {
            key = scan;
            if (take(&key, "键")) {
                if (name < scan.at) {
                    tail = name + 1;
                    while (tail < scan.at && space(*tail)) ++tail;
                    if (tail == scan.at) value = keypad_digit(*name);
                }
                take(&key, "后");
                draft->start.end = key.at;
                comma(&key);
                *q = key;
                draft->key = value;
                draft->trigger_explicit = 1;
                return;
            }
        }
    }
}

static int declared_count(Cursor *q, unsigned *declared) {
    static const char *const kinds[] = {"个样点", "个样本", "样点", "样本", "个点", "点", NULL};
    Cursor n = *q;
    if (!number(&n, UINT_MAX, declared) || !any(&n, kinds)) return 0;
    *q = n;
    return 1;
}

static int heading(Cursor *q, unsigned *declared, int *count_given) {
    static const char *const table[] = {
        "按样点表输出", "按样本表输出", "按样点表播放", "按样本表播放",
        "依次输出以下样点", "依次输出以下样本", "输出以下样点", "输出以下样本",
        "播放样点表", "播放样本表", "输出样点表", "输出样本表", "样点表", "样本表", NULL
    };
    take(q, "用");
    if (!take(q, "DAC0832") && !take(q, "DAC")) return 0;
    if (any(q, table)) {
        *count_given = declared_count(q, declared);
    } else {
        if (!take(q, "依次输出") && !take(q, "输出")) return 0;
        take(q, "以下");
        if (!declared_count(q, declared)) return 0;
        *count_given = 1;
    }
    take(q, "为");
    if (!take(q, ":")) take(q, "：");
    return 1;
}

static const char *find_boundary(Cursor q) {
    const char *p;
    /* A bracketed list may include line breaks. Semicolons still end a block. */
    if (q.at < q.end && (*q.at == '[' || *q.at == '(')) {
        char closing = *q.at == '[' ? ']' : ')';
        for (p = q.at + 1; p < q.end && *p != ';' && *p != '!' && *p != '?'; ++p) {
            if (*p != closing) continue;
            q.at = p + 1;
            break;
        }
    }
    for (p = q.at; p < q.end && !hard_boundary(*p); ++p) {}
    return p;
}

static ComboDacPromptSpan span(const char *begin, const char *end) {
    ComboDacPromptSpan result;
    result.begin = begin;
    while (end > begin && space(end[-1])) --end;
    result.end = end;
    return result;
}

static ComboDacInputStatus read_list(Cursor *q, ComboDacPrompt *draft) {
    Cursor list = *q;
    unsigned i = 0;
    char input[TASK_TEXT_CAP];
    const char *begin, *list_end;
    char closing = 0;
    if (list.at < list.end && (*list.at == '[' || *list.at == '(')) {
        closing = *list.at == '[' ? ']' : ')';
        ++list.at;
    }
    begin = list.at;
    while (list.at < list.end && i + 1 < sizeof(input)) {
        char c = *list.at;
        if (closing && c == closing) break;
        if (comma(&list)) input[i++] = ',';
        else if ((unsigned char)c < 0x80u) {
            input[i++] = c;
            ++list.at;
        } else break;
    }
    list_end = list.at;
    if (closing) {
        if (list.at == list.end || *list.at != closing) return COMBO_DAC_INPUT_SYNTAX;
        ++list.at;
        trim(&list);
        comma(&list);
    } else {
        while (i && space(input[i - 1])) --i;
        if (i && input[i - 1] == ',' && list.at < list.end) {
            --i;
            while (list_end > begin && space(list_end[-1])) --list_end;
            if (list_end > begin && list_end[-1] == ',') --list_end;
            else if (list_end - begin >= 3) list_end -= 3;
        }
    }
    input[i] = '\0';
    draft->sample_list = span(begin, list_end);
    *q = list;
    return combo_dac_input_parse(input, draft->samples, &draft->sample_count, NULL);
}

static int read_cycle(Cursor *q, ComboDacPrompt *draft) {
    static const char *const cycles[] = {"整轮周期", "单轮周期", "每轮时长", "每轮用时",
                                        "每轮耗时", "每轮", "每圈", NULL};
    const char *begin = q->at;
    if (!any(q, cycles)) return 0;
    take(q, "为");
    if (!duration(q, &draft->cycle_ms)) return 0;
    draft->cycle = span(begin, q->at);
    return 1;
}

static int read_repeats(Cursor *q, ComboDacPrompt *draft) {
    static const char *const repeat[] = {"连续播放", "连续输出", "共播放", "共输出",
                                         "重复", "循环", "播放", "共", NULL};
    static const char *const counters[] = {"个周期", "轮", "圈", "次", NULL};
    const char *begin;
    if (!comma(q)) return 0;
    begin = q->at;
    if (!any(q, repeat) || !number(q, COMBO_DAC_PLAY_MAX_CYCLES, &draft->cycles) ||
        !draft->cycles || !any(q, counters)) return 0;
    draft->repeats = span(begin, q->at);
    return 1;
}

static int stop_boundary(Cursor q) {
    static const char *const qualifiers[] = {"仅", "但", "只有", "除非", "否则", "前提",
                                              "条件", "并且", "且", "或者", "改为", NULL};
    if (q.at == q.end) return 1;
    return take(&q, ",") && q.at < q.end && !any(&q, qualifiers);
}

static int read_stop(Cursor *q, ComboDacPrompt *draft) {
    static const char *const endings[] = {"播放完成后", "播放完毕后", "播完后", "结束后",
                                          "完成后", "最后", "后", NULL};
    static const char *const hold[] = {"保持最后一个样点", "保持最后一个值", "保持末值",
                                       "保持最后值", NULL};
    char input[TASK_TEXT_CAP];
    unsigned char sample[COMBO_DAC_PLAY_MAX_SAMPLES];
    unsigned count = 0;
    const char *begin, *value;
    size_t length;
    comma(q);
    begin = q->at;
    if (!any(q, endings)) return 0;
    take(q, "DAC");
    take(q, "停止并");
    if (any(q, hold)) {
        draft->stop_value = -1;
    } else if (take(q, "归零") || take(q, "置零")) {
        draft->stop_value = 0;
    } else {
        if (!take(q, "输出")) return 0;
        value = q->at;
        while (q->at < q->end && !space(*q->at) && *q->at != ',' &&
               (unsigned char)*q->at < 0x80u) ++q->at;
        length = (size_t)(q->at - value);
        if (length >= sizeof(input)) return 0;
        memcpy(input, value, length);
        input[length] = '\0';
        if (combo_dac_input_parse(input, sample, &count, NULL) != COMBO_DAC_INPUT_OK || count != 1)
            return 0;
        draft->stop_value = sample[0];
        trim(q);
    }
    if (!stop_boundary(*q)) return 0;
    draft->stop = span(begin, q->at);
    return 1;
}

ComboDacPromptStatus combo_dac_prompt_read(const char *text, const char *end,
                                           ComboDacPrompt *out, const char **next,
                                           const char **issue) {
    static const char sample_issue[] = "请在 DAC 样点表中列出 1～32 个 0～255 的字节。";
    ComboDacPrompt draft;
    Cursor q;
    const char *problem = NULL;
    unsigned declared = 0;
    int count_given = 0;
    if (next) *next = text;
    if (issue) *issue = NULL;
    if (!text || !end || text >= end || !out) return COMBO_DAC_PROMPT_UNRELATED;
    memset(&draft, 0, sizeof(draft));
    draft.key = -1;
    q.at = text;
    q.end = end;
    trim(&q);
    draft.start.begin = q.at;
    trigger(&q, &draft);
    if (!heading(&q, &declared, &count_given)) return COMBO_DAC_PROMPT_UNRELATED;
    if (!draft.start.end) draft.start.end = q.at;
    draft.start = span(draft.start.begin, draft.start.end);
    q.end = find_boundary(q);
    if (next) *next = q.end;

    if (draft.key < -1) problem = "请写明 0～9 或 A～F 的启动按键。";
    else if (read_list(&q, &draft) != COMBO_DAC_INPUT_OK) problem = sample_issue;
    else if (count_given && draft.sample_count != declared)
        problem = "DAC 样点的声明数量与已列出的字节数量不一致。";
    else if (!read_cycle(&q, &draft)) problem = "请给出 DAC 样点表每整轮的时长，例如每轮 1 秒。";
    else if (draft.cycle_ms % draft.sample_count != 0 ||
             draft.cycle_ms / draft.sample_count > DAC_INTERVAL_MAX_MS)
        problem = "整轮周期无法精确换算为规则支持的整数毫秒间隔，请确认每个样点的间隔。";
    else if (!read_repeats(&q, &draft)) problem = "请明确 DAC 样点表要播放的总轮数（1～65535）。";
    else if (!read_stop(&q, &draft)) problem = "请明确结束后输出的字节，或明确保持最后一个样点。";

    if (problem) {
        if (issue) *issue = problem;
        return COMBO_DAC_PROMPT_NEEDS_REVIEW;
    }
    draft.interval_ms = draft.cycle_ms / draft.sample_count;
    *out = draft;
    if (next) *next = q.at;
    return COMBO_DAC_PROMPT_COMPLETE;
}
