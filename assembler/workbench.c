#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include "workbench.h"
#include "benchcheck.h"
#include "labguide.h"
#include "legacy.h"
#include "peer_presets.h"
#include "projectcompare.h"
#include "theme.h"
#include "timeline.h"
#include "wireview.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#define CP_UTF8 65001
#define CP_GBK 936
#define MB_STRICT 0x00000008
#define WC_STRICT 0x00000080
#define REPORT_CAP (LEGACY_MAX_BYTES + 65536u)

enum { SEARCH, IMPORT, WIRES, COUNTER, CHECK, TRACE, ACCEPTANCE, COMPARE };
enum {
    ID_TOOL = 300, ID_VALUE1, ID_VALUE2, ID_SELECT1, ID_SELECT2, ID_SELECT3,
    ID_REPORT = 310, ID_FEEDBACK, ID_DIAGRAM,
    ID_PRIMARY = 320, ID_SECONDARY, ID_TERTIARY, ID_FOURTH, ID_FIFTH, ID_COPY, ID_APPLY
};

static const WCHAR bench_class[] = L"MicroASMWorkbench";
static const WCHAR diagram_class[] = L"MicroASMConnections";
static const WCHAR asm_filter[] = L"Assembly (*.ASM)\0*.ASM\0All files (*.*)\0*.*\0";
static const WCHAR project_filter[] = L"MicroASM (*.MASMSET)\0*.MASMSET\0All files (*.*)\0*.*\0";
static const DWORD combo_style = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS |
                                 WS_TABSTOP | WS_VSCROLL;

typedef struct {
    HWND window, hint, report, feedback, apply, close, diagram;
    HWND form[18];
    HWND input[2], list[3], action[5];
    int controls, tool, result, changed, report_top, show_changes, trace_ready;
    int matches[13 + PEER_PRESET_COUNT], found;
    HFONT font, mono;
    WorkbenchFileDialog choose_file;
    Project draft, reading;
    LabTrace trace;
    char *legacy;
    LegacyScan scan;
    char report_text[REPORT_CAP];
} Workbench;

static Workbench bench;
static Project reference;
static WCHAR reference_path[MAX_PATH];
static int has_reference;
static HINSTANCE module_instance;

static void bench_layout(void);

static void convert(const char *text, WCHAR *wide, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, cap)) wide[0] = 0;
}

static void label(HWND control, const char *text) {
    WCHAR wide[512];
    convert(text, wide, 512);
    SetWindowTextW(control, wide);
}

static void feedback(const char *text, int error) {
    theme_role(bench.feedback, error ? THEME_ROLE_ERROR : THEME_ROLE_ACCENT);
    label(bench.feedback, text);
}

static void show_report(const char *text) {
    size_t i, pos = 0, length = strlen(text);
    char *normalized = (char *)malloc(length * 2 + 1);
    WCHAR *wide = (WCHAR *)malloc((length * 2 + 1) * sizeof(WCHAR));
    if (!normalized || !wide) {
        free(normalized);
        free(wide);
        label(bench.report, "可用内存不足。");
        return;
    }
    for (i = 0; i < length; i++) {
        if (text[i] == '\r' || text[i] == '\n') {
            normalized[pos++] = '\r';
            normalized[pos++] = '\n';
            if (text[i] == '\r' && i + 1 < length && text[i + 1] == '\n') i++;
        } else normalized[pos++] = text[i];
    }
    normalized[pos] = 0;
    convert(normalized, wide, (int)(length * 2 + 1));
    SetWindowTextW(bench.report, wide);
    free(wide);
    free(normalized);
}

static HWND ctrl(LPCWSTR cls, const char *text, DWORD style, DWORD ex, int id,
                 int x, int y, int width, int height) {
    WCHAR wide[512];
    HWND h;
    convert(text, wide, 512);
    h = CreateWindowExW(ex, cls, wide, WS_CHILD | WS_VISIBLE | style, x, y, width, height,
                        bench.window, (HMENU)(INT_PTR)id, module_instance, NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)bench.font, TRUE);
    theme_control(h);
    return h;
}

static HWND field(LPCWSTR cls, const char *text, DWORD style, DWORD ex, int id,
                  int x, int y, int width, int height) {
    HWND h = ctrl(cls, text, style, ex, id, x, y, width, height);
    bench.form[bench.controls++] = h;
    return h;
}

static void form_label(const char *text, int x, int y, int width) {
    field(L"STATIC", text, 0, 0, 0, x, y + 4, width, 24);
}

static void input_box(int index, const char *text, int x, int y, int width) {
    bench.input[index] = field(L"EDIT", text, ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                              ID_VALUE1 + index, x, y, width, 27);
    SendMessageW(bench.input[index], EM_LIMITTEXT, 450, 0);
}

static void list_box(int index, int x, int y, int width) {
    bench.list[index] = field(L"COMBOBOX", "", combo_style, 0, ID_SELECT1 + index,
                             x, y + 1, width, 270);
}

static void action(int index, const char *text, int x, int y, int width) {
    bench.action[index] = field(L"BUTTON", text, WS_TABSTOP, 0, ID_PRIMARY + index,
                               x, y, width, 29);
    if (!index) theme_role(bench.action[index], THEME_ROLE_PRIMARY);
}

static int option(HWND list, const char *text) {
    WCHAR wide[512];
    convert(text, wide, 512);
    return (int)SendMessageW(list, CB_ADDSTRING, 0, (LPARAM)wide);
}

static void ordered_option(HWND list, const char *text, int value, int group) {
    int row = option(list, text);
    if (row >= 0) theme_combo_order_item(list, row, value, group);
}

static int selected(HWND list) { return (int)SendMessageW(list, CB_GETCURSEL, 0, 0); }
static void select_item(HWND list, int i) { SendMessageW(list, CB_SETCURSEL, i, 0); }

static void read_input(int index, char *utf, int cap) {
    WCHAR wide[451];
    GetWindowTextW(bench.input[index], wide, 451);
    if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf, cap, NULL, NULL)) utf[0] = 0;
}

static void edited(void) {
    bench.changed = 1;
    EnableWindow(bench.apply, TRUE);
    label(bench.close, "放弃草稿");
}

static int choose_dialog(WCHAR *path, const WCHAR *filter, const WCHAR *ext, const char *caption, int open) {
    WCHAR wide[80];
    convert(caption, wide, 80);
    return bench.choose_file(bench.window, path, filter, ext, wide, open);
}

const char *workbench_read_asm(const WCHAR *path, char **result) {
    const DWORD source_limit = LEGACY_MAX_BYTES + ASM_TEACHING_ALLOWANCE;
    HANDLE file;
    DWORD bytes, high = 0, got = 0, offset = 0, i;
    unsigned char *raw = NULL;
    WCHAR *wide = NULL;
    char *utf = NULL;
    int count, utf_bytes, swapped = 0;
    const char *error = "无法读入此 ASM。支持 GBK、UTF-8 和带 BOM 的 UTF-16 文本。";
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return "无法打开这个 ASM 文件。";
    bytes = GetFileSize(file, &high);
    if (high || bytes > source_limit || !bytes) {
        CloseHandle(file);
        return "文件为空或超过 576 KB。";
    }
    raw = (unsigned char *)malloc(bytes);
    if (!raw || !ReadFile(file, raw, bytes, &got, NULL) || got != bytes) {
        CloseHandle(file);
        free(raw);
        return error;
    }
    CloseHandle(file);
    if (bytes >= 2 && ((raw[0] == 0xFF && raw[1] == 0xFE) || (raw[0] == 0xFE && raw[1] == 0xFF))) {
        swapped = raw[0] == 0xFE;
        if (bytes < 4 || bytes % 2) goto done;
        count = (int)(bytes - 2) / 2;
        wide = (WCHAR *)malloc(((size_t)count + 1) * sizeof(WCHAR));
        if (!wide) goto done;
        for (i = 0; i < (DWORD)count; i++) {
            DWORD at = 2 + 2 * i;
            wide[i] = (WCHAR)(swapped ? (raw[at] << 8) | raw[at + 1] : raw[at] | (raw[at + 1] << 8));
            if (!wide[i]) goto done;
        }
    } else {
        UINT page = CP_UTF8;
        if (bytes >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) offset = 3;
        if (offset == bytes || memchr(raw + offset, 0, bytes - offset)) goto done;
        count = MultiByteToWideChar(page, MB_STRICT, (LPCSTR)raw + offset, bytes - offset, NULL, 0);
        if (!count && !offset) {
            page = CP_GBK;
            count = MultiByteToWideChar(page, MB_STRICT, (LPCSTR)raw, bytes, NULL, 0);
        }
        if (!count) goto done;
        wide = (WCHAR *)malloc(((size_t)count + 1) * sizeof(WCHAR));
        if (!wide || !MultiByteToWideChar(page, MB_STRICT, (LPCSTR)raw + offset, bytes - offset, wide, count))
            goto done;
    }
    wide[count] = 0;
    utf_bytes = WideCharToMultiByte(CP_UTF8, WC_STRICT, wide, -1, NULL, 0, NULL, NULL);
    if (utf_bytes < 2) goto done;
    if (utf_bytes > (int)source_limit + 1) {
        error = "转成 UTF-8 后超过 576 KB，请先截取所需部分。";
        goto done;
    }
    utf = (char *)malloc(utf_bytes);
    if (!utf || !WideCharToMultiByte(CP_UTF8, WC_STRICT, wide, -1, utf, utf_bytes, NULL, NULL)) goto done;
    *result = utf;
    utf = NULL;
    error = NULL;
done:
    free(utf);
    free(wide);
    free(raw);
    return error;
}

static void pick_legacy(void) {
    int part = theme_combo_order_value(bench.list[0]);
    const LegacyPart *item;
    size_t length;
    if (part < 0 || (unsigned)part >= bench.scan.count) return;
    item = &bench.scan.parts[part];
    length = item->end - item->start;
    memcpy(bench.report_text, bench.legacy + item->start, length);
    bench.report_text[length] = 0;
    show_report(bench.report_text);
    if (item->target >= 0) select_item(bench.list[1], item->target);
    EnableWindow(bench.action[1], item->target >= 0 && !peer_preset_at(bench.draft.preset));
    feedback(peer_preset_at(bench.draft.preset) ? "可复制片段，返回主窗口后插入完整 ASM 的对应位置。" :
             item->target < 0 ? "完整文件、过程和中断入口可复制；合并时需核对入口、向量或段结构。" :
             "可将此块追加到工程草稿，合并后请检查同名标号和端口定义。", 0);
}

static void legacy_choices(void) {
    unsigned i;
    LegacyKind kind;
    SendMessageW(bench.list[0], CB_RESETCONTENT, 0, 0);
    for (kind = LEGACY_RAW; kind <= LEGACY_LABEL; kind++) {
        int first = kind != LEGACY_RAW;
        for (i = 0; i < bench.scan.count; i++) {
            const LegacyPart *part = &bench.scan.parts[i];
            if (part->kind != kind) continue;
            ordered_option(bench.list[0], part->title, (int)i, first);
            first = 0;
        }
    }
    if (bench.scan.count) {
        theme_combo_order_select(bench.list[0], 0);
        pick_legacy();
    }
}

static void open_legacy(void) {
    WCHAR path[MAX_PATH] = {0};
    char *decoded = NULL;
    LegacyScan *scan;
    const char *error;
    if (!choose_dialog(path, asm_filter, L"ASM", "打开旧 ASM", 1)) return;
    error = workbench_read_asm(path, &decoded);
    if (error) { feedback(error, 1); return; }
    scan = (LegacyScan *)malloc(sizeof(*scan));
    if (!scan) { free(decoded); feedback("可用内存不足。", 1); return; }
    error = legacy_scan(decoded, scan);
    if (!error) {
        free(bench.legacy);
        bench.legacy = decoded;
        bench.scan = *scan;
        legacy_choices();
        if (scan->truncated) feedback("已识别部分块，原文件仍可在第一项查看。", 0);
    } else {
        free(decoded);
        feedback(error, 1);
    }
    free(scan);
}

static void append_legacy(void) {
    int part = theme_combo_order_value(bench.list[0]);
    int area = selected(bench.list[1]), left, right;
    size_t old_length, length, i, added_lines = 0;
    char *dest;
    const char *text;
    const LegacyPart *item;
    if (peer_preset_at(bench.draft.preset) ||
        part < 0 || (unsigned)part >= bench.scan.count || area < 0 || area > 2) return;
    item = &bench.scan.parts[part];
    if (item->target < 0) return;
    if (item->target != area) {
        feedback("请选择与该块相匹配的代码区。", 1);
        return;
    }
    dest = bench.draft.code[area];
    text = bench.legacy + item->start;
    old_length = strlen(dest);
    length = item->end - item->start;
    left = MultiByteToWideChar(CP_UTF8, MB_STRICT, dest, -1, NULL, 0);
    right = MultiByteToWideChar(CP_UTF8, MB_STRICT, text, (int)length, NULL, 0);
    for (i = 0; i < length; i++) {
        if (text[i] == '\r' && (i + 1 == length || text[i + 1] != '\n')) added_lines++;
        if (text[i] == '\n' && (!i || text[i - 1] != '\r')) added_lines++;
    }
    if (!left || !right || old_length + length + added_lines + 3 > EDIT_CAP ||
        (size_t)(left + right) + added_lines + 2 > PROJECT_EDITOR_CAP) {
        feedback("合并后超过编辑区容量，请选短一些的代码块。", 1);
        return;
    }
    if (old_length) { dest[old_length++] = '\r'; dest[old_length++] = '\n'; }
    for (i = 0; i < length; i++) {
        if (text[i] == '\r' || text[i] == '\n') {
            dest[old_length++] = '\r';
            dest[old_length++] = '\n';
            if (text[i] == '\r' && i + 1 < length && text[i + 1] == '\n') i++;
        } else dest[old_length++] = text[i];
    }
    dest[old_length] = 0;
    bench.draft.section = area;
    edited();
    feedback("已追加到草稿。可保存为工程模板，或点“应用并返回”继续编辑。", 0);
}

static void describe_match(void) {
    int n = selected(bench.list[0]), id;
    const PeerPreset *peer;
    if (n < 0 || n >= bench.found) return;
    id = bench.matches[n];
    peer = peer_preset_at(id);
    if (peer)
        sprintf(bench.report_text, "%s\n%s\n\n%s\n\n载入后可编辑完整 ASM，并查看原题接线单。",
                peer->title, peer->category, peer->description);
    else
        sprintf(bench.report_text, "%s  %s\n\n%s\n\n建议检查的修改位置\n%s",
                asm_presets[id].id, asm_presets[id].title, asm_presets[id].description, lab_hint(id));
    show_report(bench.report_text);
}

static int peer_word(const char *text, const char *word, size_t length) {
    const char *p, *q;
    size_t n;
    for (p = text; *p; p++) {
        for (n = 0, q = p; n < length && *q &&
             tolower((unsigned char)*q) == tolower((unsigned char)word[n]); n++, q++) {}
        if (n == length) return 1;
    }
    return 0;
}

static void rank_examples(void) {
    char query[1804], *text, *end;
    const PeerPreset *peer;
    int i, exact = -1;
    size_t length;
    read_input(0, query, sizeof(query));
    text = query + strspn(query, " \t\r\n");
    end = text + strlen(text);
    while (end > text && strchr(" \t\r\n", end[-1])) *--end = 0;
    bench.found = 0;
    length = (size_t)(end - text);
    for (i = PEER_PRESET_FIRST; i < PEER_PRESET_LIMIT && length; i++) {
        peer = peer_preset_at(i);
        if (length != strlen(peer->id) || !peer_word(peer->id, text, length)) continue;
        exact = i;
        bench.matches[bench.found++] = i;
        break;
    }
    bench.found += lab_search(text, bench.matches + bench.found);
    for (i = PEER_PRESET_FIRST; i < PEER_PRESET_LIMIT; i++) {
        peer = peer_preset_at(i);
        if (i != exact && peer_preset_matches(peer, text)) bench.matches[bench.found++] = i;
    }

    SendMessageW(bench.list[0], CB_RESETCONTENT, 0, 0);
    for (i = 0; i < bench.found; i++) {
        int id = bench.matches[i];
        peer = peer_preset_at(id);
        option(bench.list[0], peer ? peer->title : asm_presets[id].title);
    }
    EnableWindow(bench.action[1], bench.found > 0);
    if (!bench.found) {
        show_report("没有匹配项。可以试试“按键暂停”“8254 方波”或“PA7 查询”。");
        return;
    }
    select_item(bench.list[0], 0);
    describe_match();
    feedback("精确题号优先。可切换候选查看题目和相关说明。", 0);
}

static void current_config(AsmConfig *cfg) {
    Project *p = &bench.draft;
    cfg->mask = parts_active(&p->parts) ? p->mask : asm_expand(p->mask);
    memcpy(cfg->io, p->io, sizeof(cfg->io));
    cfg->ppi = p->ppi;
    cfg->irq = p->irq;
    cfg->pic_eoi = p->pic_eoi;
    cfg->name = p->preset < 13 ? asm_presets[p->preset].id : "CUSTOM";
    cfg->main = p->code[0];
    cfg->data = p->code[1];
    cfg->init = p->code[2];
}

static void draw_report(void) {
    AsmConfig cfg;
    const PeerPreset *peer = peer_preset_at(bench.draft.preset);
    int can_compare = has_reference && !peer && !peer_preset_at(reference.preset);
    const char *error;
    ShowWindow(bench.diagram, peer ? SW_HIDE : SW_SHOW);
    bench.report_top = peer ? 118 : 315;
    bench_layout();
    if (peer) {
        show_report(peer->wiring);
        EnableWindow(bench.action[1], FALSE);
        return;
    }
    if (bench.show_changes && can_compare)
        error = wire_changes(&reference, &bench.draft, bench.report_text, sizeof(bench.report_text));
    else {
        bench.show_changes = 0;
        current_config(&cfg);
        if (parts_active(&bench.draft.parts) ||
            (bench.draft.preset == 13 && !bench.draft.task.active && !bench.draft.combo.active))
            error = parts_wiring(&bench.draft.parts, &cfg, &bench.draft.wire,
                                 bench.report_text, sizeof(bench.report_text));
        else
            error = wire_build(&cfg, &bench.draft.wire, bench.report_text, sizeof(bench.report_text));
    }
    show_report(error ? error : bench.report_text);
    EnableWindow(bench.action[1], can_compare);
    label(bench.action[1], bench.show_changes ? "显示当前接线" : "显示改线步骤");
    InvalidateRect(bench.diagram, NULL, TRUE);
}

static int read_number(int i, double *value) {
    char text[1804], *end;
    read_input(i, text, sizeof(text));
    *value = strtod(text, &end);
    if (end == text) return 0;
    while (*end == ' ' || *end == '\t') end++;
    return *end == 0;
}

static void calculate(void) {
    double hz, ms;
    const char *error;
    if (!read_number(0, &hz) || !read_number(1, &ms)) {
        feedback("请输入时钟 Hz 与所需时间 ms，例如 18432 和 500。", 1);
        return;
    }
    error = bench_pit(hz, ms, selected(bench.list[0]), selected(bench.list[1]),
                      selected(bench.list[2]), bench.report_text, sizeof(bench.report_text));
    show_report(error ? error : bench.report_text);
    feedback(error ? "检查时钟、时间和计数范围。" : "可复制整段结果。说明以分号开头，可作为 ASM 注释。", error != NULL);
}

static void check_project(void) {
    const char *error = peer_preset_at(bench.draft.preset)
        ? bench_check_text(bench.draft.code[0], bench.report_text, sizeof(bench.report_text))
        : bench_check(&bench.draft, bench.report_text, sizeof(bench.report_text));
    show_report(error ? error : bench.report_text);
}

static void trace_report(const char *error) {
    if (error) feedback(error, 1);
    if (bench.trace_ready) {
        error = trace_render(&bench.trace, bench.report_text, sizeof(bench.report_text));
        show_report(error ? error : bench.report_text);
    }
}

static void reset_trace(void) {
    const char *error = trace_init(&bench.trace, &bench.draft);
    bench.trace_ready = !error;
    EnableWindow(bench.action[0], !error);
    EnableWindow(bench.action[1], !error);
    if (error) show_report(error);
    else {
        feedback("用按键或输入拍数推进模型。每一步都记录在哪个信号环节发生变化。", 0);
        trace_report(NULL);
    }
}

static void advance_trace(int send_key) {
    const char *error;
    double n;
    if (!bench.trace_ready) return;
    if (send_key) error = trace_key(&bench.trace, selected(bench.list[0]));
    else {
        if (!read_number(0, &n) || !(n >= 1 && n <= 1000) || (double)(unsigned)n != n) {
            feedback("拍数请输入 1～1000 的整数。", 1);
            return;
        }
        error = trace_tick(&bench.trace, (unsigned)n);
    }
    if (!error) feedback("已推进模型。输出可用来核对正常顺序和中断路由。", 0);
    trace_report(error);
}

static void accept_report(void) {
    const char *error = lab_acceptance(&bench.draft, bench.report_text, sizeof(bench.report_text));
    show_report(error ? error : bench.report_text);
}

static void compare_report(void) {
    const char *error;
    size_t used;
    const char *heading = "\n接线差异\n";
    int has_peer = peer_preset_at(bench.draft.preset) || peer_preset_at(reference.preset);
    EnableWindow(bench.action[4], has_reference);
    if (!has_reference) {
        show_report("选择一个 .MASMSET 作为 A，或先把当前草稿存为 A。\n工作区的工程作为 B，可切换正倒计时后另存。");
        return;
    }
    error = project_compare(&reference, &bench.draft, bench.report_text, sizeof(bench.report_text));
    if (!error) {
        used = strlen(bench.report_text);
        if (sizeof(bench.report_text) - used > strlen(heading) + 256) {
            memcpy(bench.report_text + used, heading, strlen(heading) + 1);
            used += strlen(heading);
            if (has_peer) error = "题库例程请分别查看原题接线单，逐项核对片选、时钟与中断。";
            else error = wire_changes(&reference, &bench.draft, bench.report_text + used,
                                      sizeof(bench.report_text) - used);
            if (error) {
                const size_t remaining = sizeof(bench.report_text) - used - 1;
                strncpy(bench.report_text + used, error, remaining);
                bench.report_text[used + remaining] = 0;
                error = NULL;
            }
        }
    }
    show_report(error ? error : bench.report_text);
}

static void reference_feedback(void) {
    theme_role(bench.feedback, THEME_ROLE_ACCENT);
    SetWindowTextW(bench.feedback, reference_path);
}

static void after_reference(void) {
    if (bench.tool == WIRES) {
        bench.show_changes = 1;
        draw_report();
    } else compare_report();
    reference_feedback();
}

static void open_reference(void) {
    WCHAR path[MAX_PATH] = {0};
    const char *error;
    if (!choose_dialog(path, project_filter, L"MASMSET", "选择对照工程 A", 1)) return;
    error = project_load(path, &bench.reading);
    if (error) { feedback(error, 1); return; }
    reference = bench.reading;
    lstrcpynW(reference_path, path, MAX_PATH);
    has_reference = 1;
    after_reference();
}

static void save_draft(int as_reference) {
    WCHAR path[MAX_PATH];
    const char *error;
    lstrcpyW(path, as_reference ? L"A.MASMSET" : L"B.MASMSET");
    if (!choose_dialog(path, project_filter, L"MASMSET",
                       as_reference ? "保存工程快照 A" : "另存工程 B", 0)) return;
    error = project_save(path, &bench.draft);
    if (error) { feedback(error, 1); return; }
    if (as_reference) {
        reference = bench.draft;
        lstrcpynW(reference_path, path, MAX_PATH);
        has_reference = 1;
        after_reference();
    } else feedback("草稿已另存为 B 工程。", 0);
}

static void flip_timer(void) {
    const char *error = project_flip_timer(&bench.draft);
    if (error) { feedback(error, 1); return; }
    edited();
    compare_report();
    feedback("已切换草稿的计时方向。可另存为 B，或应用到主界面。", 0);
}

static void restore_reference(void) {
    WCHAR body[128], title[32];
    if (!has_reference) return;
    convert("用 A 工程替换工具窗口中的当前草稿？可先另存 B 再恢复。", body, 128);
    convert("恢复 A", title, 32);
    if (MessageBoxW(bench.window, body, title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    bench.draft = reference;
    edited();
    compare_report();
    feedback("草稿已恢复为 A。点“应用并返回”载入主界面。", 0);
}

static void copy_report(void) {
    int count = GetWindowTextLengthW(bench.report);
    HGLOBAL mem;
    WCHAR *text;
    if (!count) return;
    mem = GlobalAlloc(GMEM_MOVEABLE, ((size_t)count + 1) * sizeof(WCHAR));
    if (!mem) { feedback("无法分配剪贴板内容。", 1); return; }
    text = (WCHAR *)GlobalLock(mem);
    if (!text) { GlobalFree(mem); return; }
    GetWindowTextW(bench.report, text, count + 1);
    GlobalUnlock(mem);
    if (!OpenClipboard(bench.window)) {
        GlobalFree(mem);
        feedback("剪贴板被占用，请重试。", 1);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
        feedback("复制失败。", 1);
    } else feedback("已复制结果。", 0);
    CloseClipboard();
}

static void search_controls(void) {
    form_label("题目关键词", 18, 80, 99);
    input_box(0, "", 117, 80, 410);
    action(0, "找例程", 543, 79, 100);
    form_label("匹配结果", 18, 116, 99);
    list_box(0, 117, 116, 409);
    action(1, "载入此例程", 543, 115, 121);
    EnableWindow(bench.action[1], FALSE);
    bench.report_top = 156;
    show_report("例如输入题号 F12、D01，或关键词“每秒更新”“六位显示”。");
}

static void legacy_controls(void) {
    action(0, "打开旧 ASM", 18, 78, 120);
    list_box(0, 152, 80, 512);
    form_label("追加到", 18, 115, 76);
    list_box(1, 91, 115, 195);
    option(bench.list[1], "MAIN 主循环");
    option(bench.list[1], "DATA 变量");
    option(bench.list[1], "INIT 初始化");
    select_item(bench.list[1], 0);
    action(1, "追加代码块", 306, 114, 121);
    action(2, "检查原文件", 442, 114, 121);
    EnableWindow(bench.action[1], FALSE);
    EnableWindow(bench.action[2], bench.legacy != NULL);
    bench.report_top = 155;
    if (bench.legacy) legacy_choices();
    else show_report(peer_preset_at(bench.draft.preset)
        ? "打开一个 ASM 后可选片段并复制。回到主窗口可编辑题库例程的完整源码。"
        : "打开一个 ASM，选择数据、初始化或主循环。可先预览或复制，再决定是否加入草稿。");
}

static void counter_controls(void) {
    int i;
    char text[32];
    form_label("时钟 Hz", 18, 80, 85);
    input_box(0, "18432", 103, 80, 131);
    form_label("时间 ms", 253, 80, 85);
    input_box(1, "500", 337, 80, 131);
    action(0, "计算并生成", 489, 79, 125);
    form_label("计数器", 18, 115, 84);
    list_box(0, 103, 115, 96);
    for (i = 0; i < 3; i++) { sprintf(text, "通道 %d", i); option(bench.list[0], text); }
    select_item(bench.list[0], 0);
    form_label("方式", 224, 115, 53);
    list_box(1, 281, 115, 111);
    for (i = 0; i < 6; i++) { sprintf(text, "方式 %d", i); option(bench.list[1], text); }
    select_item(bench.list[1], 3);
    form_label("片选", 416, 115, 54);
    list_box(2, 471, 115, 104);
    for (i = 0; i < 4; i++) { sprintf(text, "IOY%d", i); option(bench.list[2], text); }
    select_item(bench.list[2], bench.draft.io[1]);
    bench.report_top = 154;
    calculate();
}

static void trace_controls(void) {
    int i;
    char key[2] = {0, 0};
    form_label("键值", 18, 80, 53);
    list_box(0, 72, 80, 64);
    for (i = 0; i < 16; i++) { key[0] = "0123456789ABCDEF"[i]; option(bench.list[0], key); }
    select_item(bench.list[0], 10);
    action(0, "发送按键", 151, 79, 103);
    form_label("拍数", 280, 80, 52);
    input_box(0, "1", 335, 80, 72);
    action(1, "推进输入", 424, 79, 108);
    action(2, "重置模型", 546, 79, 108);
    reset_trace();
}

static void bench_layout(void) {
    RECT r;
    int w, h;
    GetClientRect(bench.window, &r);
    w = r.right;
    h = r.bottom;
    MoveWindow(bench.hint, 18, 43, w - 36, 36, TRUE);
    MoveWindow(bench.report, 18, bench.report_top, w - 36, h - bench.report_top - 85, TRUE);
    MoveWindow(bench.feedback, 18, h - 77, w - 36, 35, TRUE);
    MoveWindow(GetDlgItem(bench.window, ID_COPY), 18, h - 40, 115, 30, TRUE);
    MoveWindow(bench.apply, w - 271, h - 40, 145, 30, TRUE);
    MoveWindow(bench.close, w - 112, h - 40, 94, 30, TRUE);
    if (bench.diagram) MoveWindow(bench.diagram, 18, 118, w - 36, 187, TRUE);
}

static void change_tool(int tool) {
    static const char *hints[] = {
        "输入题目里的操作或元件。载入例程会替换主界面当前配置和源码。",
        "识别旧 ASM 的片选定义、数据、初始化、主循环和中断入口。操作对象是本窗口的工程草稿。",
        "查看当前工程的逻辑接线图。读取 A 后可列出 A 到当前工程的改线步骤。",
        "按二进制计数计算 8254 的控制字和初值；端口地址随片选、通道变化。",
        "检查中断向量写入、返回指令、寄存器保存及所选端口。提示需要结合真实程序核对。",
        "用可复现的输入观察定时例程的 OUT0、中断和显示。这里运行例程模型。",
        "按草稿的接线和程序生成上箱步骤、观察目标以及排错入口。",
        "A 是已保存的参考或快照，B 是当前草稿。可以比较、另存、切换计时方向和恢复。"
    };
    int i;
    if (tool < SEARCH || tool > COMPARE) return;
    for (i = 0; i < bench.controls; i++) DestroyWindow(bench.form[i]);
    bench.controls = 0;
    bench.diagram = NULL;
    memset(bench.input, 0, sizeof(bench.input));
    memset(bench.list, 0, sizeof(bench.list));
    memset(bench.action, 0, sizeof(bench.action));
    bench.tool = tool;
    bench.report_top = 120;
    label(bench.hint, hints[tool]);
    feedback("", 0);
    switch (tool) {
    case SEARCH: search_controls(); break;
    case IMPORT: legacy_controls(); break;
    case WIRES:
        action(0, "读取 A 工程", 18, 79, 123);
        action(1, "显示改线步骤", 155, 79, 141);
        bench.diagram = field(diagram_class, "", 0, 0, ID_DIAGRAM, 18, 118, 700, 187);
        bench.report_top = 315;
        draw_report();
        if (has_reference) reference_feedback();
        break;
    case COUNTER: counter_controls(); break;
    case CHECK:
        action(0, "检查工程草稿", 18, 79, 144);
        check_project();
        break;
    case TRACE: trace_controls(); break;
    case ACCEPTANCE:
        action(0, "重新生成步骤", 18, 79, 144);
        accept_report();
        break;
    case COMPARE:
        action(0, "读取 A 工程", 18, 79, 111);
        action(1, "保存快照 A", 140, 79, 111);
        action(2, "另存 B 工程", 262, 79, 111);
        action(3, "互换正倒计时", 384, 79, 131);
        action(4, "恢复 A", 526, 79, 102);
        compare_report();
        if (has_reference) reference_feedback();
        break;
    }
    bench_layout();
}

static void command(int id, int notify) {
    int item;
    if (id == ID_TOOL && notify == CBN_SELCHANGE) {
        change_tool(theme_combo_order_value(GetDlgItem(bench.window, ID_TOOL)));
        return;
    }
    if (id == ID_SELECT1 && notify == CBN_SELCHANGE) {
        if (bench.tool == SEARCH) describe_match();
        else if (bench.tool == IMPORT) pick_legacy();
        return;
    }
    if (id == ID_COPY) { copy_report(); return; }
    if (id == IDCANCEL) { DestroyWindow(bench.window); return; }
    if (id == ID_APPLY && bench.changed) {
        bench.result = -1;
        DestroyWindow(bench.window);
        return;
    }
    if (id < ID_PRIMARY || id > ID_FIFTH) return;
    switch (bench.tool) {
    case SEARCH:
        if (id == ID_PRIMARY) rank_examples();
        else if (id == ID_SECONDARY) {
            item = selected(bench.list[0]);
            if (item >= 0 && item < bench.found) {
                bench.result = bench.matches[item] + 1;
                DestroyWindow(bench.window);
            }
        }
        break;
    case IMPORT:
        if (id == ID_PRIMARY) {
            open_legacy();
            EnableWindow(bench.action[2], bench.legacy != NULL);
        } else if (id == ID_SECONDARY) append_legacy();
        else if (id == ID_TERTIARY && bench.legacy) {
            const char *error = bench_check_text(bench.legacy, bench.report_text, sizeof(bench.report_text));
            show_report(error ? error : bench.report_text);
            feedback("查看原文件的检查结果。重新选取代码块可回到代码预览。", 0);
        }
        break;
    case WIRES:
        if (id == ID_PRIMARY) open_reference();
        else if (id == ID_SECONDARY && has_reference && !peer_preset_at(bench.draft.preset) &&
                 !peer_preset_at(reference.preset)) { bench.show_changes = !bench.show_changes; draw_report(); }
        break;
    case COUNTER: if (id == ID_PRIMARY) calculate(); break;
    case CHECK: if (id == ID_PRIMARY) check_project(); break;
    case TRACE:
        if (id == ID_PRIMARY) advance_trace(1);
        else if (id == ID_SECONDARY) advance_trace(0);
        else if (id == ID_TERTIARY) reset_trace();
        break;
    case ACCEPTANCE: if (id == ID_PRIMARY) accept_report(); break;
    case COMPARE:
        if (id == ID_PRIMARY) open_reference();
        else if (id == ID_SECONDARY) save_draft(1);
        else if (id == ID_TERTIARY) save_draft(0);
        else if (id == ID_FOURTH) flip_timer();
        else if (id == ID_FIFTH) restore_reference();
        break;
    }
}

static LRESULT CALLBACK diagram_event(HWND h, UINT msg, WPARAM w, LPARAM l) {
    PAINTSTRUCT ps;
    RECT r;
    HDC dc;
    LRESULT themed;
    if (theme_handle(h, msg, w, l, &themed)) return themed;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
        dc = msg == WM_PAINT ? BeginPaint(h, &ps) : (HDC)w;
        GetClientRect(h, &r);
        if (bench.show_changes && has_reference) wire_draw(dc, &r, &reference, &bench.draft);
        else wire_draw(dc, &r, &bench.draft, NULL);
        if (msg == WM_PAINT) EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

static void build_window(HWND h) {
    static const char *items[] = {
        "题目关键词找例程", "导入旧 ASM", "接线图与改线对照", "8254 计算器",
        "硬件代码检查", "调试时间线", "上箱验收步骤", "A/B 工程对照与回退"
    };
    static const int order[] = {
        SEARCH, IMPORT, COMPARE,  /* Example and project workflow. */
        WIRES, COUNTER,           /* Board setup. */
        CHECK, TRACE, ACCEPTANCE  /* Validation. */
    };
    HWND text, tools;
    int i, tool;
    bench.window = h;
    text = ctrl(L"STATIC", "实验工具", 0, 0, 0, 18, 14, 98, 25);
    theme_role(text, THEME_ROLE_HEADING);
    tools = ctrl(L"COMBOBOX", "", combo_style, 0, ID_TOOL, 117, 10, 280, 278);
    for (i = 0; i < (int)(sizeof(order) / sizeof(order[0])); i++) {
        tool = order[i];
        ordered_option(tools, items[tool], tool, tool == WIRES || tool == CHECK);
    }
    theme_combo_order_select(tools, SEARCH);
    bench.hint = ctrl(L"STATIC", "", 0, 0, 0, 0, 0, 1, 1);
    theme_role(bench.hint, THEME_ROLE_MUTED);
    bench.report = ctrl(L"EDIT", "", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                        WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_REPORT, 0, 0, 1, 1);
    SendMessageW(bench.report, WM_SETFONT, (WPARAM)bench.mono, TRUE);
    SendMessageW(bench.report, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(7,7));
    SendMessageW(bench.report, EM_LIMITTEXT, REPORT_CAP, 0);
    bench.feedback = ctrl(L"STATIC", "", 0, 0, ID_FEEDBACK, 0, 0, 1, 1);
    ctrl(L"BUTTON", "复制内容", WS_TABSTOP, 0, ID_COPY, 0, 0, 1, 1);
    bench.apply = ctrl(L"BUTTON", "应用并返回", WS_TABSTOP, 0, ID_APPLY, 0, 0, 1, 1);
    theme_role(bench.apply, THEME_ROLE_PRIMARY);
    EnableWindow(bench.apply, FALSE);
    bench.close = ctrl(L"BUTTON", "关闭", WS_TABSTOP, 0, IDCANCEL, 0, 0, 1, 1);
    change_tool(SEARCH);
}

static LRESULT CALLBACK bench_event(HWND h, UINT msg, WPARAM w, LPARAM l) {
    LRESULT themed;
    if (theme_handle(h, msg, w, l, &themed)) return themed;
    switch (msg) {
    case WM_CREATE: build_window(h); return 0;
    case WM_SIZE:
        if (bench.report) bench_layout();
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 720;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 490;
        return 0;
    case WM_COMMAND: command(LOWORD(w), HIWORD(w)); return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int workbench_register(HINSTANCE instance) {
    WNDCLASSEXW cls;
    module_instance = instance;
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    cls.lpfnWndProc = bench_event;
    cls.lpszClassName = bench_class;
    if (!RegisterClassExW(&cls)) return 0;
    cls.lpfnWndProc = diagram_event;
    cls.lpszClassName = diagram_class;
    return RegisterClassExW(&cls) != 0;
}

int workbench_open(HWND owner, HFONT ui, HFONT mono, WorkbenchFileDialog choose_file,
                   Project *project) {
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    RECT area, parent;
    WCHAR caption[48];
    int w, h, x, y, ret = 1, result;
    MSG msg;
    HWND window;
    memset(&bench, 0, sizeof(bench));
    bench.draft = *project;
    bench.font = ui;
    bench.mono = mono;
    bench.choose_file = choose_file;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    GetWindowRect(owner, &parent);
    w = area.right - area.left - 20;
    h = area.bottom - area.top - 20;
    if (w > 1070) w = 1070;
    if (h > 735) h = 735;
    if (w < 720) w = 720;
    if (h < 490) h = 490;
    x = parent.left + (parent.right - parent.left - w) / 2;
    y = parent.top + (parent.bottom - parent.top - h) / 2;
    if (x > area.right - w) x = area.right - w;
    if (y > area.bottom - h) y = area.bottom - h;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;
    convert("ASM_GUI 实验工具", caption, 48);
    window = CreateWindowExW(WS_EX_DLGMODALFRAME, bench_class, caption, style, x, y, w, h,
                             owner, NULL, module_instance, NULL);
    if (!window) return 0;
    EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    SetFocus(bench.input[0]);
    while (IsWindow(window) && (ret = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(window)) DestroyWindow(window);
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    result = bench.result;
    if (result == -1) *project = bench.draft;
    free(bench.legacy);
    if (ret == 0) PostQuitMessage((int)msg.wParam);
    return result;
}
