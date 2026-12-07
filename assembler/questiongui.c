#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include "questiongui.h"
#include "taskbuild.h"
#include "taskparse.h"
#include "taskmodel.h"
#include "taskmerge.h"
#include "taskloc.h"
#include "projectcompare.h"
#include "offlineasm.h"
#include "theme.h"
#include "wireview.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#define CP_UTF8 65001
#define REPORT_CAP (EDIT_CAP * 8 + ASM_TEACHING_ALLOWANCE)
#define K(k) (1u << (k))
#define TIMER (K(TASK_UP) | K(TASK_DOWN))
#define ADC (K(TASK_ADC_LED) | K(TASK_ADC_DISPLAY))
#define ALL ((1u << TASK_KIND_COUNT) - 1u)

static const WCHAR class_name[] = L"MicroASMQuestion";
static const DWORD combo_style = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL;

typedef struct {
    const char *name, *help, *anchor;
    unsigned kinds;
} Field;

static const Field fields[R_COUNT] = {
    {"题型", "", NULL, 0},
    {"起始值", "计时填写秒数，移灯填写灯号 0～7。", "QTM_BEGIN EQU", TIMER | K(TASK_LED)},
    {"终点", "计时填写秒数，移灯填写灯号 0～7。", "QTM_END EQU", TIMER | K(TASK_LED)},
    {"更新间隔 ms", "计时一般为 1000。固定显示、连续采样或连续输出可填 0。", "QTM_VALUE_EVERY EQU", TIMER | ADC | K(TASK_LED) | K(TASK_SCROLL) | K(TASK_DAC)},
    {"启动或触发键", "键码 0～9、A～F。-1 表示计时自动启动或任意键触发。", "QTM_CHECK_START:", TIMER | K(TASK_LED) | K(TASK_SCROLL)},
    {"暂停继续键", "键码 0～9、A～F，-1 关闭此键。", "QTM_CHECK_PAUSE:", TIMER},
    {"复位键", "键码 0～9、A～F，-1 关闭此键。", "QTM_KEYS:", TIMER},
    {"复位显示", "0 回初值，1 回零，2 清屏，随后等待。", "QTM_RESET:", TIMER},
    {"到时显示", "0 保持终值，1 清屏。", "QTM_FINISH:", TIMER},
    {"运行中启动键", "0 忽略，1 从起始值重新开始。", "QTM_START:", TIMER},
    {"暂停保留余拍", "0 继续时丢弃未凑满的余拍，1 延续余拍进度。", "QTM_PAUSE:", TIMER},
    {"闪烁距终点秒数", "-1 关闭。其余填写距离终点多少秒进入闪烁。", "QTM_FLASH_DISTANCE EQU", TIMER},
    {"闪烁半周期 ms", "填写一次亮或灭保持的毫秒数。", "QTM_FLASH_EVERY EQU", TIMER},
    {"闪烁位掩码", "1～63，最低位是 X1。例如 63 整屏，1 只闪 X1。", "QTM_DRAW:", TIMER},
    {"计时显示单位", "0 分秒，1 四位秒数。", "QTM_DRAW:", TIMER},
    {"触发来源", "0 板载时钟，1 KK1+，2 KK2+，3 键盘。", NULL, K(TASK_LED) | K(TASK_SCROLL) | K(TASK_DAC)},
    {"系统中断 MIR", "填 6 或 7。涉及两个来源时另一路由硬件配置分配。", "QTM_EVENTS:", TIMER | ADC | K(TASK_LED) | K(TASK_SCROLL) | K(TASK_DAC)},
    {"向右移动", "0 向左，1 向右。移灯向右朝向 D0，滚动向右朝向 X6。", NULL, K(TASK_LED) | K(TASK_SCROLL)},
    {"每次移动位数", "移灯 1～7，滚动 1～5。", NULL, K(TASK_LED) | K(TASK_SCROLL)},
    {"到边界循环", "0 到边界保持，1 继续循环。", NULL, K(TASK_LED) | K(TASK_SCROLL)},
    {"数码管内容", "十进制数字，开头的 0 通过下一个长度字段保留。", NULL, K(TASK_SCROLL)},
    {"内容位数", "1～6。填 4、内容填 12，可显示 0012。", NULL, K(TASK_SCROLL)},
    {"ADC 等待方式", "0 软件延时，1 PA7 查询，2 EOC 中断。", NULL, ADC},
    {"ADC 阈值", "-1 关闭，0～255 为采样码。", NULL, ADC},
    {"ADC 阈值动作", "0 低于阈值消隐，1 达到阈值消隐，2 上限钳位。", NULL, ADC},
    {"DAC 波形", "0 锯齿，1 方波，2 三角，3 阶梯。", NULL, K(TASK_DAC) | TIMER},
    {"DAC 切换键", "键码 0～9、A～F。-1 表示无需键盘。", NULL, K(TASK_DAC)},
    {"SRAM 起始偏移", "基址 8000:0000；输入字节偏移，可用 0x10 或 10H。", NULL, K(TASK_SRAM)},
    {"SRAM 字数", "以 16 位字为单位，整段读写需落在 16KB 窗口。", NULL, K(TASK_SRAM)},
    {"SRAM 写入模式", "0 递增，1 交替 55AA/AA55，2 全 FFFF。", NULL, K(TASK_SRAM)},
    {"8255 片选 IOY", "填 0～3，与实验箱 CS 连线核对。", NULL, ALL & ~K(TASK_SRAM)},
    {"8254 片选 IOY", "填 0～3。用定时节拍时占用这组片选。", NULL, TIMER | ADC | K(TASK_LED) | K(TASK_SCROLL) | K(TASK_DAC)},
    {"ADC 片选 IOY", "填 0～3。", NULL, ADC},
    {"DAC 片选 IOY", "填 0～3。", NULL, K(TASK_DAC) | TIMER},
    {"计时同时输出 DAC", "0 关，1 在运行时按基础节拍输出选定 DAC 波形。", "QTM_TICK:", TIMER}
};

typedef struct {
    TaskSpec spec;
    TaskEvidence evidence[R_COUNT];
    int valid;
} Branch;

typedef struct {
    HWND w, prompt, kind, variant, field, value, explanation, report, feedback;
    HWND apply, close, run_input, run_value, keep[3];
    HFONT font, mono;
    WorkbenchFileDialog dialog;
    WCHAR assembler[MAX_PATH];
    char question[TASK_TEXT_CAP];
    char slice[TASK_TEXT_CAP];
    char report_text[REPORT_CAP], asm_text[REPORT_CAP];
    Project current, draft;
    Branch branches[3];
    TaskModel model;
    int active, split, ready, needs_analysis, seen_conflict;
    int result, filling, model_ready;
    unsigned ranges[4];
} Question;

static Question q;
static HINSTANCE module;

static void wide_text(const char *src, WCHAR *out, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, src, -1, out, cap)) out[0] = 0;
}

static int read_utf8(HWND h, char *out, int cap) {
    const int length = GetWindowTextLengthW(h);
    int ok;
    WCHAR *wide = (WCHAR *)malloc(((size_t)length + 1) * sizeof(WCHAR));
    if (!wide) return 0;
    GetWindowTextW(h, wide, length + 1);
    ok = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, cap, NULL, NULL) != 0;
    free(wide);
    return ok;
}

static void text(HWND h, const char *src) {
    const size_t n = strlen(src);
    WCHAR *wide = (WCHAR *)malloc((n * 2 + 1) * sizeof(WCHAR));
    char *normalized = (char *)malloc(n * 2 + 1);
    size_t i, p = 0;
    if (!wide || !normalized) { free(wide); free(normalized); return; }
    for (i = 0; i < n; i++) {
        if (src[i] == '\n' && (!i || src[i-1] != '\r')) normalized[p++] = '\r';
        normalized[p++] = src[i];
    }
    normalized[p] = 0;
    wide_text(normalized, wide, (int)(2*n + 1));
    SetWindowTextW(h, wide);
    free(wide);
    free(normalized);
}

static void status(const char *message, int error) {
    theme_role(q.feedback, error ? THEME_ROLE_ERROR : THEME_ROLE_ACCENT);
    text(q.feedback, message);
}

static HWND add(LPCWSTR cls, const char *caption, DWORD styles, DWORD ex, int id,
                int x, int y, int w, int h) {
    WCHAR wide[240];
    HWND ctrl;
    wide_text(caption, wide, 240);
    ctrl = CreateWindowExW(ex, cls, wide, WS_CHILD | WS_VISIBLE | styles, x, y, w, h,
                           q.w, (HMENU)(INT_PTR)id, module, NULL);
    SendMessageW(ctrl, WM_SETFONT, (WPARAM)q.font, TRUE);
    theme_control(ctrl);
    return ctrl;
}

static HWND button(const char *caption, int id, int x, int y, int width) {
    return add(L"BUTTON", caption, WS_TABSTOP, 0, id, x, y, width, 29);
}

static int choice_add(HWND h, const char *s) {
    WCHAR wide[300];
    wide_text(s, wide, 300);
    return (int)SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)wide);
}

static void ordered_choice(HWND h, const char *s, int value, int group) {
    int row = choice_add(h, s);
    if (row >= 0) theme_combo_order_item(h, row, value, group);
}

static int kind_hint(void) {
    const int value = theme_combo_order_value(q.kind);
    return value > 0 ? value - 1 : -1;
}

static int selected(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }
static void select_option(HWND h, int item) { SendMessageW(h, CB_SETCURSEL, item, 0); }

static int is_key(int field) {
    return field == R_START_KEY || field == R_PAUSE_KEY || field == R_RESET_KEY || field == R_WAVE_KEY;
}

static Branch *active_branch(void) { return &q.branches[q.active]; }

static const char *variant_name(int index) {
    if (!index) return "整题";
    if (q.split == 2) return index == 1 ? "第 1 小题" : "第 2 小题";
    return index == 1 ? "A 卷" : "B 卷";
}

static void invalidate_generation(void) {
    int i;
    q.ready = q.model_ready = q.seen_conflict = 0;
    EnableWindow(q.apply, FALSE);
    for (i = 0; i < 3; i++) {
        SendMessageW(q.keep[i], BM_SETCHECK, BST_UNCHECKED, 0);
        ShowWindow(q.keep[i], SW_HIDE);
    }
}

static int visible(const TaskSpec *s, int i) {
    const int kind = s->v[R_KIND];
    if (kind < 0 || kind >= TASK_KIND_COUNT || !(fields[i].kinds & K(kind))) return 0;
    if ((i == R_DAC || i == R_WAVE) && (K(kind) & TIMER) && !s->v[R_AUX_DAC]) return 0;
    return 1;
}

static int active_field(void) {
    return theme_combo_order_value(q.field);
}

static const char *evidence_name(int state) {
    switch (state) {
    case TASK_FOUND: return "识别";
    case TASK_REVIEW: return "待确认";
    case TASK_CONFLICT: return "冲突";
    case TASK_EDITED: return "已确认";
    case TASK_UNSET: return "待填";
    }
    return "建议";
}

static void format_value(char *buf, int field, int v) {
    if (is_key(field) && v >= 0 && v <= 15) sprintf(buf, "%X", v);
    else sprintf(buf, "%d", v);
}

static void show_field(void) {
    const Branch *b = active_branch();
    const int id = active_field();
    char number[36], help[980];
    const char *anchor = NULL;
    unsigned start, n;
    int line;
    if (id < 0 || !b->valid) {
        text(q.value, "");
        text(q.explanation, "先识别题目，或选定题型后手填。");
        return;
    }
    format_value(number, id, b->spec.v[id]);
    text(q.value, number);
    start = b->evidence[id].start;
    n = b->evidence[id].length;
    if (start > strlen(q.question) || n > strlen(q.question) - start || n > 500) n = 0;
    if (n) sprintf(help, "%s  原文：%.*s", fields[id].help, (int)n, q.question + start);
    else lstrcpyA(help, fields[id].help);
    if (q.ready && (line = task_line(&b->spec, q.asm_text, id, &anchor)) > 0)
        sprintf(help + strlen(help), "  源码第 %d 行", line);
    text(q.explanation, help);
}

static void locate_code(void) {
    const int id = active_field();
    const char *anchor = NULL, *p, *start, *end;
    int line, extra = 0, wide_start, wide_line;
    char detail[130];
    if (!q.ready || id < 0) {
        status("生成草稿后可定位当前规则的源码。", 1);
        return;
    }
    line = task_line(&q.draft.task.spec, q.asm_text, id, &anchor);
    if (line <= 0) {
        status("该规则当前没有单独的源码位置。", 0);
        return;
    }
    start = q.asm_text;
    while (line > 1 && (p = strchr(start, '\n')) != NULL) { start = p + 1; line--; }
    for (p = q.asm_text; p < start; p++)
        if (*p == '\n' && (p == q.asm_text || p[-1] != '\r')) extra++;
    wide_start = start == q.asm_text ? 0 :
        MultiByteToWideChar(CP_UTF8, 0, q.asm_text, (int)(start-q.asm_text), NULL, 0);
    end = strchr(start, '\n');
    if (!end) end = start + strlen(start);
    if (end > start && end[-1] == '\r') end--;
    wide_line = end == start ? 0 : MultiByteToWideChar(CP_UTF8, 0, start, (int)(end-start), NULL, 0);
    text(q.report, q.asm_text);
    SetFocus(q.report);
    SendMessageW(q.report, EM_SETSEL, wide_start + extra, wide_start + extra + wide_line);
    SendMessageW(q.report, EM_SCROLLCARET, 0, 0);
    sprintf(detail, "已定位 %s。", anchor ? anchor : "相关源码");
    status(detail, 0);
}

static void fields_show(int preserve) {
    static const int order[] = {
        R_FIRST, R_LAST, R_DIGITS, R_DIGIT_LEN, R_SECONDS,
        -1, R_TRIGGER, R_MS,
        -1, R_START_KEY, R_RESTART, R_PAUSE_KEY, R_KEEP_PHASE, R_RESET_KEY,
        -1, R_RIGHT, R_STEP, R_WRAP, R_RESET, R_FINISH, R_FLASH_AT, R_FLASH_MS, R_FLASH_MASK,
        -1, R_ADC_WAIT, R_THRESHOLD, R_ADC_ACTION,
        -1, R_AUX_DAC, R_WAVE, R_WAVE_KEY,
        -1, R_MEM_ADDR, R_MEM_COUNT, R_PATTERN,
        -1, R_PPI, R_PIT, R_ADC, R_DAC, R_IRQ
    };
    const Branch *b = active_branch();
    int row, id, count = 0, group = 0, keep = 0;
    char value[36], line[150];
    SendMessageW(q.field, CB_RESETCONTENT, 0, 0);
    if (b->valid) for (row = 0; row < (int)(sizeof(order) / sizeof(order[0])); row++) {
        id = order[row];
        if (id < 0) { group = 1; continue; }
        if (!visible(&b->spec, id)) continue;
        format_value(value, id, b->spec.v[id]);
        sprintf(line, "%s = %s  [%s]", fields[id].name, value, evidence_name(b->evidence[id].status));
        if (id == preserve) keep = 1;
        ordered_choice(q.field, line, id, group && count > 0);
        count++;
        group = 0;
    }
    if (keep) theme_combo_order_select(q.field, preserve);
    else if (count) select_option(q.field, 0);
    show_field();
}

static void rules_report(void) {
    const Branch *b = active_branch();
    int id;
    unsigned at = 0;
    size_t original = strlen(q.question);
    const char *name;
    char value[36];
    if (!b->valid) return;
    name = task_name(b->spec.v[R_KIND]);
    at += (unsigned)sprintf(q.report_text + at, "%s  %s\n\n", name, variant_name(q.active));
    for (id = 1; id < R_COUNT; id++) {
        const TaskEvidence *ev = &b->evidence[id];
        if (!visible(&b->spec, id)) continue;
        format_value(value, id, b->spec.v[id]);
        at += (unsigned)sprintf(q.report_text + at, "%s：%s  [%s]", fields[id].name, value, evidence_name(ev->status));
        if (ev->length && ev->length <= 500 && ev->start <= original && ev->length <= original - ev->start)
            at += (unsigned)sprintf(q.report_text + at, "  <- %.*s", (int)ev->length, q.question + ev->start);
        q.report_text[at++] = '\n';
        q.report_text[at] = 0;
    }
    text(q.report, q.report_text);
}

static void variant_options(void) {
    SendMessageW(q.variant, CB_RESETCONTENT, 0, 0);
    choice_add(q.variant, variant_name(0));
    if (q.split) {
        choice_add(q.variant, variant_name(1));
        choice_add(q.variant, variant_name(2));
    }
    select_option(q.variant, q.active);
}

static int parse_branch(int hint) {
    Branch *b = active_branch();
    const char *input = q.question, *error;
    unsigned begin = 0, prefix = 0, i;
    if (q.split && q.active) {
        const unsigned at = 2 * (q.active - 1);
        const unsigned n = q.ranges[at + 1];
        prefix = q.ranges[0] < q.ranges[2] ? q.ranges[0] : q.ranges[2];
        begin = q.ranges[at];
        memcpy(q.slice, q.question, prefix);
        memcpy(q.slice + prefix, q.question + begin, n);
        q.slice[prefix + n] = 0;
        input = q.slice;
    }
    if (!*input && hint >= 0) {
        task_defaults(&b->spec, hint);
        memset(b->evidence, 0, sizeof(b->evidence));
        for (i = 0; i < R_COUNT; i++) b->evidence[i].status = TASK_SUGGESTED;
        error = NULL;
    } else error = task_parse(input, hint, &b->spec, b->evidence);
    b->valid = error == NULL;
    if (!error && q.active && begin > prefix) for (i = 0; i < R_COUNT; i++)
        if (b->evidence[i].length && b->evidence[i].start >= prefix)
            b->evidence[i].start += begin - prefix;
    fields_show(-1);
    if (error) {
        text(q.report, error);
        status(error, 1);
        return 0;
    }
    rules_report();
    status("核对识别结果。选择一项可查看原文，确认或修改后再生成。", 0);
    return 1;
}

static void analyze(void) {
    const int hint = kind_hint();
    invalidate_generation();
    if (!read_utf8(q.prompt, q.question, sizeof(q.question))) {
        status("题目内容超出容量，请先截取本题。", 1);
        return;
    }
    memset(q.branches, 0, sizeof(q.branches));
    q.split = task_split_kind(q.question, q.ranges);
    if (!q.split) q.active = 0;
    else if (!q.active) q.active = 1;
    variant_options();
    q.needs_analysis = 0;
    parse_branch(hint);
}

static int parse_int(const char *s, int *out, int key) {
    char *end;
    long n;
    size_t length;
    int base = 10;
    while (*s == ' ' || *s == '\t') s++;
    length = strlen(s);
    while (length && (s[length-1] == ' ' || s[length-1] == '\t')) length--;
    if (key && length == 1 && toupper((unsigned char)s[0]) >= 'A' && toupper((unsigned char)s[0]) <= 'F') {
        *out = toupper((unsigned char)s[0]) - 'A' + 10;
        return 1;
    }
    if (length && (s[length-1] == 'H' || s[length-1] == 'h')) base = 16;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) base = 16;
    n = strtol(s, &end, base);
    if (end == s || n < -100000000L || n > 100000000L) return 0;
    if (base == 16 && (*end == 'H' || *end == 'h')) end++;
    while (*end == ' ' || *end == '\t') end++;
    if (*end) return 0;
    *out = (int)n;
    return 1;
}

static void edit_field(void) {
    const int id = active_field();
    Branch *b = active_branch();
    char raw[100];
    int value;
    if (q.needs_analysis || id < 0) {
        status("请先识别当前题面或选择手填题型。", 1);
        return;
    }
    if (!read_utf8(q.value, raw, sizeof(raw)) || !parse_int(raw, &value, is_key(id))) {
        status("请输入该字段允许的整数或键码。", 1);
        return;
    }
    b->spec.v[id] = value;
    b->evidence[id].status = TASK_EDITED;
    invalidate_generation();
    fields_show(id);
    rules_report();
    status("已确认这一项。", 0);
}

static int unresolved(const Branch *b) {
    int i;
    for (i = 0; i < R_COUNT; i++) {
        const int flag = b->evidence[i].status;
        if (i != R_KIND && !visible(&b->spec, i)) continue;
        if (flag == TASK_REVIEW || flag == TASK_CONFLICT || flag == TASK_UNSET) return i;
    }
    return -1;
}

static void show_conflict_choices(unsigned conflicts) {
    int i;
    for (i = 0; i < 3; i++) ShowWindow(q.keep[i], conflicts & (1u << i) ? SW_SHOW : SW_HIDE);
}

static const char *build_code(void) {
    AsmConfig cfg;
    const char *error;
    task_config(&q.draft, &cfg);
    error = asm_build(&cfg, q.asm_text, sizeof(q.asm_text));
    if (!error) asm_annotate(q.asm_text, sizeof(q.asm_text));
    return error;
}

static void generate(void) {
    Branch *b = active_branch();
    const char *error, *warning;
    unsigned conflicts = 0, keep = 0;
    int i;
    q.ready = q.model_ready = 0;
    EnableWindow(q.apply, FALSE);
    if (q.needs_analysis || !b->valid) {
        status("先从题面识别规则，或选一个题型手填。", 1);
        return;
    }
    i = unresolved(b);
    if (i >= 0) {
        fields_show(i);
        rules_report();
        status(i == R_KIND ? "题型需要确认，请在题型下拉框选择。" :
               "还有待确认或冲突项。选中对应字段、填值后点“确认本项”。", 1);
        return;
    }
    error = task_build(&b->spec, &q.draft);
    if (error) { text(q.report, error); status(error, 1); return; }
    q.draft.task.active = 1;
    q.draft.task.spec = b->spec;
    q.draft.task.variant = q.active;
    strcpy(q.draft.task.question, q.question);
    for (i = 0; i < 3; i++)
        if (SendMessageW(q.keep[i], BM_GETCHECK, 0, 0) == BST_CHECKED) keep |= 1u << i;
    error = task_merge(&q.current, &q.draft, keep, &conflicts);
    if (error) { status(error, 1); return; }
    show_conflict_choices(conflicts);
    if (conflicts && !q.seen_conflict) {
        q.seen_conflict = 1;
        error = project_compare(&q.current, &q.draft, q.report_text, sizeof(q.report_text));
        text(q.report, error ? error : q.report_text);
        status("发现手改内容与新规则重叠。勾选要保留的手改区，核对差异后再次确认生成。", 1);
        return;
    }
    error = build_code();
    if (error) { text(q.report, error); status(error, 1); return; }
    q.ready = 1;
    EnableWindow(q.apply, TRUE);
    warning = task_model_init(&q.model, &b->spec);
    q.model_ready = !warning;
    text(q.report, q.asm_text);
    show_field();
    status(conflicts && keep ? "已生成并保留选中的手改区。请核对手改代码与题目规则的变化。" :
        "已生成草稿。可预检、运行规则模型，或应用到主界面后保存。", 0);
}

static int require_draft(void) {
    if (q.ready) return 1;
    status("请先确认规则并生成当前草稿。", 1);
    return 0;
}

static void acceptance(void) {
    const char *error;
    if (!require_draft()) return;
    error = task_accept(&q.draft.task.spec, &q.draft, q.report_text, sizeof(q.report_text));
    text(q.report, error ? error : q.report_text);
}

static void move_model(int reset) {
    char raw[100];
    const char *error;
    int value, event = theme_combo_order_value(q.run_input);
    if (!require_draft()) return;
    if (reset) {
        error = task_model_init(&q.model, &q.draft.task.spec);
        q.model_ready = !error;
    } else {
        if (!q.model_ready) { status("请先重置模型。", 1); return; }
        if (!read_utf8(q.run_value, raw, sizeof(raw)) || !parse_int(raw, &value, event == TASK_INPUT_KEY) || value < 0) {
            status("请输入非负拍数、输入值或 0～F 键码。", 1);
            return;
        }
        error = task_model_input(&q.model, event, (unsigned)value);
    }
    if (error) { status(error, 1); return; }
    error = task_model_report(&q.model, q.report_text, sizeof(q.report_text));
    text(q.report, error ? error : q.report_text);
    status(error ? error : "此处显示按规则推演的结果，实机状态由上箱验收确认。", error != NULL);
}

static void preflight(void) {
    static const WCHAR filter[] = L"UASM or JWasm (*.EXE)\0*.EXE\0";
    WCHAR name[MAX_PATH] = {0}, caption[50];
    const char *error;
    if (!require_draft()) return;
    if (!q.assembler[0]) {
        wide_text("选择本地 UASM 或 JWasm", caption, 50);
        if (!q.dialog(q.w, name, filter, L"EXE", caption, 1)) return;
        lstrcpynW(q.assembler, name, MAX_PATH);
    }
    status("正在做 8086 汇编预检。", 0);
    UpdateWindow(q.feedback);
    error = offline_assemble(q.assembler, q.asm_text, q.report_text, sizeof(q.report_text));
    text(q.report, error ? error : q.report_text);
    if (error) {
        q.assembler[0] = 0;
        status(error, 1);
    } else status("预检完成。报告保留汇编器返回的行号和结果。", 0);
}

static void compare_draft(void) {
    static Project other;
    const Project *a, *b;
    const char *error, *wire_error;
    size_t length;
    if (!require_draft()) return;
    a = &q.current;
    b = &q.draft;
    if (q.split && q.active > 0 && q.branches[3-q.active].valid &&
        unresolved(&q.branches[3-q.active]) < 0) {
        const int other_id = 3 - q.active;
        error = task_build(&q.branches[other_id].spec, &other);
        if (!error) {
            other.task.active = 1;
            other.task.variant = other_id;
            other.task.spec = q.branches[other_id].spec;
            a = q.active == 1 ? &q.draft : &other;
            b = q.active == 2 ? &q.draft : &other;
        }
    }
    error = project_compare(a, b, q.report_text, sizeof(q.report_text));
    if (!error) {
        length = strlen(q.report_text);
        if (length + 256 < sizeof(q.report_text)) {
            strcpy(q.report_text + length, "\n改线步骤\n");
            length = strlen(q.report_text);
            wire_error = wire_changes(a, b, q.report_text+length, sizeof(q.report_text)-length);
            if (wire_error) {
                strncpy(q.report_text+length, wire_error, sizeof(q.report_text)-length-1);
                q.report_text[sizeof(q.report_text)-1] = 0;
            }
        }
    }
    text(q.report, error ? error : q.report_text);
    status(a == &q.current ? "显示主界面当前工程与新草稿的差异。" :
           q.split == 2 ? "显示两个已确认的小题差异。" : "显示已确认的 A 卷与 B 卷差异。", 0);
}

static void import_edits(void) {
    static const WCHAR filter[] = L"Assembly (*.ASM)\0*.ASM\0";
    WCHAR path[MAX_PATH] = {0}, caption[50];
    char *source = NULL;
    const char *error;
    if (!q.current.task.active) { status("先应用一份按题生成的工程，再回读它导出的 ASM。", 1); return; }
    wide_text("回读 Notepad++ 修改后的 ASM", caption, 50);
    if (!q.dialog(q.w, path, filter, L"ASM", caption, 1)) return;
    error = workbench_read_asm(path, &source);
    if (!error) error = task_import_edits(source, &q.current);
    free(source);
    if (error) { status(error, 1); return; }
    q.draft = q.current;
    error = build_code();
    if (error) { status(error, 1); return; }
    q.ready = 1;
    q.model_ready = !task_model_init(&q.model, &q.draft.task.spec);
    EnableWindow(q.apply, TRUE);
    text(q.report, q.asm_text);
    status("已回读三个编辑区。可应用到主界面，或按当前规则重新生成并核对差异。", 0);
}

static void switch_variant(void) {
    int id = selected(q.variant);
    if (id < 0 || id > 2 || id == q.active) return;
    q.active = id;
    theme_combo_order_select(q.kind, 0);
    invalidate_generation();
    show_conflict_choices(0);
    if (q.needs_analysis) return;
    if (active_branch()->valid) {
        fields_show(-1);
        rules_report();
        status("已切换到本卷已填写的规则。", 0);
    } else parse_branch(-1);
}

static void create_question(HWND h) {
    static const char *model_events[] = {"按键", "推进节拍", "ADC 输入", "PA 开关值", "KK 脉冲"};
    static const int event_order[] = {
        TASK_INPUT_KEY, TASK_INPUT_TICKS, TASK_INPUT_KK, TASK_INPUT_ADC, TASK_INPUT_SWITCH
    };
    const DWORD edit = ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP | ES_WANTRETURN;
    int i, k, variant;
    q.w = h;
    q.filling = 1;
    add(L"STATIC", "题目原文（也可选题型后手填）", 0, 0, 0, 18, 13, 390, 25);
    q.prompt = add(L"EDIT", "", edit, WS_EX_CLIENTEDGE, 401, 18, 40, 700, 103);
    SendMessageW(q.prompt, EM_LIMITTEXT, TASK_TEXT_CAP-1, 0);
    q.kind = add(L"COMBOBOX", "", combo_style, 0, 402, 18, 153, 204, 300);
    ordered_choice(q.kind, "自动识别题型", 0, 0);
    for (i = 0; i < TASK_KIND_COUNT; i++) {
        int group = i == TASK_UP || i == TASK_SWITCH || i == TASK_ADC_LED || i == TASK_SRAM;
        ordered_choice(q.kind, task_name(i), i + 1, group);
    }
    theme_combo_order_select(q.kind, 0);
    q.variant = add(L"COMBOBOX", "", combo_style, 0, 405, 239, 153, 110, 150);
    variant_options();
    theme_role(button("识别 / 更新题面", 420, 366, 151, 161), THEME_ROLE_PRIMARY);
    button("查看规则", 433, 541, 151, 101);
    q.field = add(L"COMBOBOX", "", combo_style, 0, 403, 18, 190, 279, 320);
    q.value = add(L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 404, 310, 189, 130, 27);
    SendMessageW(q.value, EM_LIMITTEXT, 28, 0);
    button("确认本项", 421, 455, 187, 114);
    button("定位源码", 434, 583, 187, 117);
    q.explanation = add(L"STATIC", "", 0, 0, 412, 18, 224, 705, 38);
    theme_role(q.explanation, THEME_ROLE_MUTED);
    theme_role(button("确认规则并生成", 422, 18, 263, 148), THEME_ROLE_PRIMARY);
    button("上箱验收", 423, 176, 263, 104);
    button("工程差异", 428, 290, 263, 104);
    button("汇编预检", 426, 404, 263, 104);
    button("回读手改 ASM", 427, 518, 263, 137);
    q.run_input = add(L"COMBOBOX", "", combo_style, 0, 406, 18, 303, 122, 175);
    for (i = 0; i < (int)(sizeof(event_order) / sizeof(event_order[0])); i++) {
        int event_id = event_order[i];
        ordered_choice(q.run_input, model_events[event_id], event_id, event_id == TASK_INPUT_ADC);
    }
    theme_combo_order_select(q.run_input, TASK_INPUT_KEY);
    q.run_value = add(L"EDIT", "A", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 407, 154, 302, 90, 26);
    button("模拟一步", 425, 256, 300, 104);
    button("重置模型", 429, 375, 300, 104);
    q.report = add(L"EDIT", "", edit | ES_READONLY, WS_EX_CLIENTEDGE, 410, 18, 338, 700, 240);
    SendMessageW(q.report, WM_SETFONT, (WPARAM)q.mono, TRUE);
    SendMessageW(q.report, EM_LIMITTEXT, REPORT_CAP, 0);
    SendMessageW(q.report, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(7, 7));
    q.keep[0] = add(L"BUTTON", "保留手改 MAIN", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 430, 18, 0, 151, 24);
    q.keep[1] = add(L"BUTTON", "保留手改 DATA", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 431, 183, 0, 151, 24);
    q.keep[2] = add(L"BUTTON", "保留手改 INIT", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 432, 348, 0, 150, 24);
    show_conflict_choices(0);
    q.feedback = add(L"STATIC", "", 0, 0, 411, 18, 0, 705, 34);
    q.apply = button("应用并返回", 424, 0, 0, 137);
    theme_role(q.apply, THEME_ROLE_PRIMARY);
    EnableWindow(q.apply, FALSE);
    q.close = button("关闭", IDCANCEL, 0, 0, 94);
    if (q.current.task.active) {
        k = q.current.task.spec.v[R_KIND];
        if (k >= 0 && k < TASK_KIND_COUNT) {
            variant = q.current.task.variant;
            strcpy(q.question, q.current.task.question);
            text(q.prompt, q.question);
            q.split = task_split_kind(q.question, q.ranges);
            q.active = q.split && variant >= 0 && variant <= 2 ? variant : 0;
            variant_options();
            active_branch()->spec = q.current.task.spec;
            active_branch()->valid = 1;
            for (i = 0; i < R_COUNT; i++) active_branch()->evidence[i].status = TASK_EDITED;
            fields_show(-1);
            rules_report();
        }
    } else {
        text(q.report, "例如：30秒倒计时，A 键开始，B 键暂停或继续，C 键复位至初值，剩余5秒时整屏每隔500毫秒闪烁，到零保持显示。");
        show_field();
    }
    q.filling = 0;
}

static void layout(HWND h) {
    RECT r;
    int i;
    GetClientRect(h, &r);
    MoveWindow(q.prompt, 18, 40, r.right-36, 103, TRUE);
    MoveWindow(q.explanation, 18, 224, r.right-36, 38, TRUE);
    MoveWindow(q.report, 18, 338, r.right-36, r.bottom-436, TRUE);
    for (i = 0; i < 3; i++) MoveWindow(q.keep[i], 18 + i*165, r.bottom-94, 153, 25, TRUE);
    MoveWindow(q.feedback, 18, r.bottom-66, r.right-36, 27, TRUE);
    MoveWindow(q.apply, r.right-262, r.bottom-36, 137, 29, TRUE);
    MoveWindow(q.close, r.right-112, r.bottom-36, 94, 29, TRUE);
}

static LRESULT CALLBACK event(HWND h, UINT msg, WPARAM w, LPARAM l) {
    LRESULT themed;
    const int id = LOWORD(w), notify = HIWORD(w);
    if (theme_handle(h, msg, w, l, &themed)) return themed;
    switch (msg) {
    case WM_CREATE: create_question(h); layout(h); return 0;
    case WM_SIZE: if (q.report) layout(h); return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 750;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 540;
        return 0;
    case WM_COMMAND:
        if (q.filling) return 0;
        if (id == 401 && notify == EN_CHANGE) {
            invalidate_generation();
            q.needs_analysis = 1;
            status("题面已修改。点“识别 / 更新题面”刷新规则。", 0);
        } else if (id == 402 && notify == CBN_SELCHANGE) {
            if (q.needs_analysis || !q.split) analyze();
            else {
                invalidate_generation();
                parse_branch(kind_hint());
            }
        }
        else if (id == 403 && notify == CBN_SELCHANGE) show_field();
        else if (id == 405 && notify == CBN_SELCHANGE) switch_variant();
        else if (id == 420) analyze();
        else if (id == 421) edit_field();
        else if (id == 422) generate();
        else if (id == 423) acceptance();
        else if (id == 425 || id == 429) move_model(id == 429);
        else if (id == 426) preflight();
        else if (id == 427) import_edits();
        else if (id == 428) compare_draft();
        else if (id == 433) rules_report();
        else if (id == 434) locate_code();
        else if (id >= 430 && id <= 432 && notify == BN_CLICKED) {
            q.ready = q.model_ready = 0;
            EnableWindow(q.apply, FALSE);
            status("已选保留方式。再点“确认规则并生成”应用此选择。", 0);
        }
        else if (id == 424 && q.ready) { q.result = 1; DestroyWindow(h); }
        else if (id == IDCANCEL) DestroyWindow(h);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int question_register(HINSTANCE instance) {
    WNDCLASSEXW cls;
    module = instance;
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.hInstance = module;
    cls.lpfnWndProc = event;
    cls.lpszClassName = class_name;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    return RegisterClassExW(&cls) != 0;
}

int question_open(HWND owner, HFONT font, HFONT mono, WorkbenchFileDialog choose_file,
                  const WCHAR *preflight_program, Project *project) {
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    RECT area;
    MSG msg;
    HWND h;
    int height, width, ret = 1;
    WCHAR title[60];
    memset(&q, 0, sizeof(q));
    q.current = *project;
    q.font = font;
    q.mono = mono;
    q.dialog = choose_file;
    if (preflight_program && GetFileAttributesW(preflight_program) != INVALID_FILE_ATTRIBUTES)
        lstrcpynW(q.assembler, preflight_program, MAX_PATH);
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    width = area.right - area.left - 16;
    height = area.bottom - area.top - 16;
    if (width > 1080) width = 1080;
    if (height > 775) height = 775;
    if (width < 750) width = 750;
    if (height < 540) height = 540;
    wide_text("ASM_GUI 按题生成", title, 60);
    h = CreateWindowExW(WS_EX_DLGMODALFRAME, class_name, title, style,
                        area.left + (area.right-area.left-width)/2,
                        area.top + (area.bottom-area.top-height)/2,
                        width, height, owner, NULL, module, NULL);
    if (!h) return 0;
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(q.prompt);
    while (IsWindow(h) && (ret = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    if (IsWindow(h)) DestroyWindow(h);
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    if (q.result) *project = q.draft;
    if (!ret) PostQuitMessage((int)msg.wParam);
    return q.result;
}
