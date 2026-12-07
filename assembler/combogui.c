#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include "combogui.h"
#include "combodacedit.h"
#include "combo.h"
#include "combogestures.h"
#include "comboperiodic.h"
#include "comboadcband.h"
#include "comboadctime.h"
#include "comboblocks.h"
#include "combomodes.h"
#include "comboruntimestate.h"
#include "comboclocks.h"
#include "combo_examples.h"
#include "combovars.h"
#include "comboroutes.h"
#include "comboplay.h"
#include "comboplaydraft.h"
#include "comboparse.h"
#include "combomodel.h"
#include "comboreview.h"
#include "comboreuse.h"
#include "comboworkflow.h"
#include "offlineasm.h"
#include "projectcompare.h"
#include "taskmerge.h"
#include "theme.h"
#include "wireview.h"

#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#define CP_UTF8 65001
#define LARGE (EDIT_CAP * 7 + ASM_TEACHING_ALLOWANCE)
#define BLOCK_FIELDS_PER_ROW 5
#define BLOCK_FIELD_ROW_HEIGHT 55
#define ADC_TIMEOUT_FIELD 13
#define RULE_SEARCH_CAP 96
#define REPLAY_DRAFT_REPORT_CAP (32u * 1024u)

enum { RULES, HARDWARE, TEST, CLAUSES, BLOCKS, VALUES, ROUTES, PLAYBACK, RULE_SEARCH, REUSE, MODES, ADC_WINDOW };
enum {
    ID_FIND_RULE = 594, ID_FIND_ORIGIN = 595,
    ID_CANCEL_EXTRACTION = 596, ID_KEEP_EXTRACTION_WIRING = 597,
    ID_SEARCH_TEXT = 650, ID_SEARCH_RESULTS, ID_JUMP_RULE, ID_JUMP_GROUP, ID_SEARCH_CLEAR,
    ID_REUSE_SOURCE = 670, ID_REUSE_GROUP, ID_REUSE_BINDING, ID_REUSE_TARGET,
    ID_REUSE_PREVIEW, ID_REUSE_IMPORT, ID_REUSE_PATH,
    ID_REUSE_TOGGLE_GROUP, ID_REUSE_CLEAR_GROUPS, ID_REUSE_DEPENDENCIES,
    ID_REPLAY_DRAFT = 680, ID_REPLAY_ASSERTIONS, ID_REPLAY_ADOPT, ID_REPLAY_COPY, ID_REPLAY_PREVIEW,
    ID_REUSE_SRAM_OFFSET = 685, ID_REUSE_SRAM_HINT,
    ID_MODE_EVENT = 690, ID_MODE_ARG, ID_MODE_OUTPUT, ID_MODE_RESET, ID_MODE_WRAP,
    ID_MODE_VALUES, ID_MODE_ADD, ID_MODE_PAGE, ID_MODE_CONDITION, ID_MODE_COMPARE,
    ID_MODE_ADC_SESSION, ID_MODE_STAGE, ID_MODE_ACTION_KIND, ID_MODE_ACTION_SESSION,
    ID_MODE_ACTION_ADD, ID_MODE_ACTION_LIST, ID_MODE_ACTION_UP, ID_MODE_ACTION_DOWN, ID_MODE_ACTION_REMOVE,
    ID_ADC_WINDOW_PAGE = 710, ID_ADC_WINDOW_START, ID_ADC_WINDOW_SESSION, ID_ADC_WINDOW_MODE,
    ID_ADC_WINDOW_PERIOD, ID_ADC_WINDOW_DEADLINE, ID_ADC_WINDOW_THRESHOLD, ID_ADC_WINDOW_COUNT,
    ID_ADC_WINDOW_INITIAL, ID_ADC_WINDOW_SUCCESS, ID_ADC_WINDOW_TIMEOUT, ID_ADC_WINDOW_CANCEL,
    ID_ADC_WINDOW_ABORT, ID_ADC_WINDOW_PREVIEW
};
typedef struct {
    ComboSpec proposal;
    ComboRouteRetention wiring;
    ComboParseTrace trace;
    char question[COMBO_TEXT_CAP], staged_question[COMBO_TEXT_CAP], notes[16000];
    int pending, ready, complete, retained, forced, parsed, keep_wiring;
} ComboExtraction;
static const WCHAR class_name[] = L"MicroASMCombo";
static const DWORD combo_style = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS |
                                 WS_TABSTOP | WS_VSCROLL;

typedef struct {
    HWND w, view, note, footer, apply, close, report, list, prompt, profile;
    HWND fields[12], hw, hw_value, model_input, model_value, clause_rules;
    HWND block_values[COMBO_BLOCK_FIELDS], var_pick, var_text, clock_pick, clock_from, clock_to;
    HWND route_policy, route_pick, route_apply, playback_edit;
    HWND replay_preview, replay_script_label, replay_draft_label;
    HWND search_text, search_results;
    HWND reuse_group, reuse_binding, reuse_target, reuse_path_label, reuse_selection_label;
    HWND reuse_sram_label, reuse_sram_offset, reuse_sram_hint;
    HWND mode_event, mode_arg, mode_output, mode_reset, mode_wrap, mode_values, mode_condition, mode_compare;
    HWND mode_session, mode_stage, mode_action_kind, mode_action_session, mode_action_list;
    ComboModeStep mode_steps[COMBO_MODE_STEP_LIMIT];
    HWND nodes[45];
    int nodes_count, page, selected, profile_index, ready, model_ready, pending, result;
    unsigned merge_conflicts;
    int review_edits, imported;
    int block_index, var_index, clock_index;
    unsigned locked_io, locked_mir;
    int adc_policy, route_reference, routes_ready;
    int replay_skip_assertions;
    HFONT font, mono;
    WorkbenchFileDialog dialog;
    WCHAR assembler[MAX_PATH];
    WCHAR search_query[RULE_SEARCH_CAP];
    WCHAR reuse_path[MAX_PATH];
    Project *reuse_source;
    int reuse_row, reuse_ready, reuse_count, reuse_dependencies;
    int reuse_offset_visible, reuse_offset_sync;
    unsigned char reuse_selection[COMBO_LIMIT];
    ComboReuseBindings reuse_bindings;
    unsigned reuse_offset_invalid, reuse_source_base[COMBO_SRAM_RECORDS];
    char reuse_offset_text[COMBO_SRAM_RECORDS][100];
    ComboRuleSource reuse_origin[COMBO_LIMIT];
    Project original, draft;
    ComboSpec spec;
    ComboExtraction extraction;
    ComboModel model;
    ComboParseTrace trace;
    ComboRouteSet routing;
    int traced, clause_all, changed_row[COMBO_LIMIT];
    char question[COMBO_TEXT_CAP];
    char traced_question[COMBO_TEXT_CAP];
    char dac_table_question[COMBO_TEXT_CAP];
    char report_text[LARGE], source[LARGE];
    char parser_notes[16000];
    char playback[COMBO_PLAYBACK_SCRIPT_CAP];
    char replay_draft[COMBO_PLAYBACK_SCRIPT_CAP];
    char replay_coverage[REPLAY_DRAFT_REPORT_CAP];
} ComboGui;

static ComboGui ui;
static HINSTANCE module;

static const char *hardware_names[] = {
    "8255 IOY", "8254 IOY", "ADC IOY", "DAC IOY",
    "8254 OUT0", "ADC EOC", "KK1+", "KK2+",
    "ADC 等待方式", "计时起点（秒）", "计时终点（秒）", "SRAM 偏移（字节）", "SRAM 字数",
    "ADC 超时（毫秒）"
};

static void change_page(int page);
static void layout(void);
static void write_resource_issue(TaskWriter *w, const ComboPlanIssue *issue);
static void report_plan_failure(const char *error, const ComboPlanIssue *issue);
static void search_routes(int strict);
static HWND check_box(const char *name, int id, int x, int y, int width, int checked);

static void utf8(const char *text, WCHAR *wide, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, cap)) wide[0] = 0;
}

static int read_text(HWND h, char *out, int cap) {
    const int n = GetWindowTextLengthW(h);
    WCHAR *wide = (WCHAR *)malloc(((size_t)n+1)*sizeof(WCHAR));
    int ok;
    if (!wide) return 0;
    GetWindowTextW(h, wide, n+1);
    ok = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, cap, NULL, NULL) != 0;
    free(wide);
    return ok;
}

static void put(HWND h, const char *text) {
    size_t i, n = strlen(text), count = 0;
    WCHAR *wide = (WCHAR *)malloc((2*n+1)*sizeof(WCHAR));
    char *norm = (char *)malloc(2*n+1);
    if (!wide || !norm) { free(wide); free(norm); return; }
    for (i = 0; i < n; i++) {
        if (text[i] == '\n' && (!i || text[i-1] != '\r')) norm[count++] = '\r';
        norm[count++] = text[i];
    }
    norm[count] = 0;
    utf8(norm, wide, (int)(2*n+1));
    SetWindowTextW(h, wide);
    free(norm);
    free(wide);
}

static void notice(const char *text, int error) {
    theme_role(ui.footer, error ? THEME_ROLE_ERROR : THEME_ROLE_ACCENT);
    put(ui.footer, text);
}

static HWND control(LPCWSTR cls, const char *text, DWORD style, DWORD ex, int id,
                    int x, int y, int w, int h, int page_node) {
    HWND ctrl;
    WCHAR wide[250];
    utf8(text, wide, 250);
    ctrl = CreateWindowExW(ex, cls, wide, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                           ui.w, (HMENU)(INT_PTR)id, module, NULL);
    SendMessageW(ctrl, WM_SETFONT, (WPARAM)ui.font, TRUE);
    theme_control(ctrl);
    if (page_node) ui.nodes[ui.nodes_count++] = ctrl;
    return ctrl;
}

static HWND button(const char *text, int id, int x, int y, int w, int primary) {
    HWND h = control(L"BUTTON", text, WS_TABSTOP, 0, id, x, y, w, 28, 1);
    if (primary) theme_role(h, THEME_ROLE_PRIMARY);
    return h;
}

static void label(const char *text, int x, int y, int w) {
    control(L"STATIC", text, 0, 0, 0, x, y, w, 27, 1);
}

static HWND pick(int id, int x, int y, int w) {
    return control(L"COMBOBOX", "", combo_style, 0, id, x, y, w, 310, 1);
}

static HWND value(int id, int x, int y, int w) {
    HWND h = control(L"EDIT", "0", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                     id, x, y, w, 26, 1);
    SendMessageW(h, EM_LIMITTEXT, 29, 0);
    return h;
}

static void option(HWND h, const char *text, UINT msg) {
    WCHAR wide[400];
    utf8(text, wide, 400);
    SendMessageW(h, msg, 0, (LPARAM)wide);
}

static int pick_value(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }
static void set_pick(HWND h, int i) { SendMessageW(h, CB_SETCURSEL, i, 0); }

#include "combopickerorder.inc"

static int parse_number(const char *start, int key, int *out) {
    char *end;
    size_t length;
    int base = 10, letter;
    long n;
    while (*start == ' ' || *start == '\t') start++;
    length = strlen(start);
    while (length && (start[length-1] == ' ' || start[length-1] == '\t')) length--;
    letter = toupper((unsigned char)*start);
    if (key && length == 1 && letter >= 'A' && letter <= 'F') {
        *out = letter - 'A' + 10;
        return 1;
    }
    if ((length && toupper((unsigned char)start[length-1]) == 'H') ||
        (start[0] == '0' && toupper((unsigned char)start[1]) == 'X')) base = 16;
    n = strtol(start, &end, base);
    if (end == start || n < -100000000L || n > 100000000L) return 0;
    if (base == 16 && toupper((unsigned char)*end) == 'H') end++;
    while (*end == ' ' || *end == '\t') end++;
    if (*end) return 0;
    *out = (int)n;
    return 1;
}

static int number(HWND h, int key, int *out) {
    char buf[100];
    return read_text(h, buf, sizeof(buf)) && parse_number(buf, key, out);
}

static void adc_mean_target_text(char text[16], int slot) {
    if (slot) sprintf(text, "V%d", slot);
    else strcpy(text, "DAC");
}

static int action_variable(const char *text, int minimum, int *slot) {
    while (*text == ' ' || *text == '\t') ++text;
    if (*text == 'V' || *text == 'v') {
        ++text;
        minimum = 1;
    }
    return parse_number(text, 0, slot) && *slot >= minimum && *slot <= COMBO_VAR_LIMIT;
}

static int adc_mean_target_number(HWND field, int *slot) {
    char input[32];
    const char *text;
    size_t length;
    if (!read_text(field, input, sizeof(input))) return 0;
    text = input;
    while (*text == ' ' || *text == '\t') ++text;
    length = strlen(text);
    while (length && (text[length - 1] == ' ' || text[length - 1] == '\t')) --length;
    if (length == 3 && toupper((unsigned char)text[0]) == 'D' &&
        toupper((unsigned char)text[1]) == 'A' && toupper((unsigned char)text[2]) == 'C') {
        *slot = 0;
        return 1;
    }
    return action_variable(text, 0, slot);
}

static char *split_event_parameter(char *text) {
    char *slash = strchr(text, '/');
    char *full = strstr(text, "／");
    if (full && (!slash || full < slash)) {
        *full = '\0';
        return full + strlen("／");
    }
    if (!slash) return NULL;
    *slash = '\0';
    return slash + 1;
}

static int adc_band_number(HWND h, int *out) {
    char text[100], *field, *next;
    int values[7] = {0, 0, 0, 1, 1, 0, 0};
    unsigned count = 0;
    if (!read_text(h, text, sizeof(text))) return 0;
    for (field = text; field; field = next) {
        if (count == sizeof(values) / sizeof(values[0])) return 0;
        next = split_event_parameter(field);
        if (!parse_number(field, 0, &values[count]) || values[count] < 0) return 0;
        ++count;
    }
    if (count != 3u && count != 5u && count != 6u && count != 7u) return 0;
    *out = combo_adc_band_confirm_arg((unsigned)values[0], (unsigned)values[1], (unsigned)values[2],
                                      (unsigned)values[3], (unsigned)values[4], (unsigned)values[5]);
    if (values[6]) *out = combo_adc_band_session_arg(*out, (unsigned)values[6]);
    return *out != 0;
}

static int event_number(HWND h, int event, int *out) {
    const unsigned kind = combo_gesture_event_kind(event);
    char text[100], *hold, *gap;
    int key, hold_ms, gap_ms = 0;
    if (event == CE_ADC_BAND) return adc_band_number(h, out);
    if (event == CE_PERIODIC_SLOT)
        return number(h, 0, out) && *out >= 1 && *out <= (int)COMBO_PERIODIC_SLOTS;
    if (!kind) return number(h, event == CE_KEY, out);
    if (!read_text(h, text, sizeof(text)) || !(hold = split_event_parameter(text))) return 0;
    gap = split_event_parameter(hold);
    if ((kind == COMBO_GESTURE_REPEAT) != (gap != NULL)) return 0;
    if (!parse_number(text, 1, &key) || !parse_number(hold, 0, &hold_ms) ||
        (gap && !parse_number(gap, 0, &gap_ms)) || key < 0 || hold_ms < 1 || (gap && gap_ms < 1)) return 0;
    return combo_gesture_pack(kind, (unsigned)key, (unsigned)hold_ms, (unsigned)gap_ms, out);
}

static void event_text(char text[32], int event, int value) {
    const unsigned kind = combo_gesture_event_kind(event);
    ComboAdcBand band;
    unsigned key, hold, gap, edges;
    if (event == CE_ADC_BAND && combo_adc_band_decode_confirm(value, &band, &edges)) {
        if (band.session)
            sprintf(text, "%d/%d/%u/%d/%d/%d/%d", band.low, band.high, edges,
                    band.rise_samples, band.fall_samples, band.initial_edges, band.session);
        else if (band.rise_samples == 1 && band.fall_samples == 1 && !band.initial_edges)
            sprintf(text, "%d/%d/%u", band.low, band.high, edges);
        else sprintf(text, "%d/%d/%u/%d/%d/%d", band.low, band.high, edges,
                     band.rise_samples, band.fall_samples, band.initial_edges);
    } else if (kind && combo_gesture_unpack(kind, value, &key, &hold, &gap)) {
        if (kind == COMBO_GESTURE_REPEAT) sprintf(text, "%X/%u/%u", key, hold, gap);
        else sprintf(text, "%X/%u", key, hold);
    } else sprintf(text, "%d", value);
}

static const char *event_hint(int event) {
    const unsigned kind = combo_gesture_event_kind(event);
    if (event == CE_ADC_BAND)
        return "填下限/上限/方向，可加上穿次数/下穿次数/首次方向/会话号，如 127/128/1/3/1/1/2。会话号 0 持续监视，1～4 由动作开始。";
    if (kind == COMBO_GESTURE_REPEAT) return "事件参数填键码/长按毫秒/连发间隔毫秒，例如 A/500/200。";
    return kind ? "事件参数填键码/长按阈值毫秒，例如 A/500。" : NULL;
}

static int periodic_action(int action) {
    return action == CA_PERIODIC_ARM || action == CA_PERIODIC_PAUSE || action == CA_PERIODIC_CANCEL;
}

static int periodic_interval(HWND h, int *out) {
    char text[100];
    const char *value = text;
    int n;
    if (!read_text(h, text, sizeof(text))) return 0;
    while (*value == ' ' || *value == '\t') ++value;
    if (*value == 'V' || *value == 'v') {
        if (!parse_number(value + 1, 0, &n) || n < 1 || n > COMBO_VAR_LIMIT) return 0;
        *out = -n;
        return 1;
    }
    return parse_number(value, 0, out) && *out >= 1 && *out <= (int)COMBO_PERIODIC_MAX_MS;
}

static void periodic_interval_text(char text[16], int interval) {
    if (interval < 0 && interval >= -COMBO_VAR_LIMIT) sprintf(text, "V%d", -interval);
    else sprintf(text, "%d", interval);
}

static int named_condition(int kind) {
    return kind >= CC_VAR_EQ && kind <= CC_VAR_LT;
}

static const char *state_condition_hint(void) {
    return "状态条件填槽/状态，如周期槽 1/暂停、延时槽 2/等待。状态前加“非”可取反。";
}

static int state_condition_in_use(int logic) {
    return combo_is_runtime_state(theme_combo_order_value(ui.fields[2])) ||
           (logic > CL_SINGLE && combo_is_runtime_state(theme_combo_order_value(ui.fields[8]))) ||
           (logic >= CL_AND3 && combo_is_runtime_state(theme_combo_order_value(ui.fields[10])));
}

static int state_condition_number(HWND h, int kind, int *result) {
    char text[100], *state_text, *end;
    int slot, state, negate = 0, packed;
    if (!read_text(h, text, sizeof(text)) || !(state_text = split_event_parameter(text)) ||
        !parse_number(text, 0, &slot) || slot < 1) return 0;
    while (*state_text == ' ' || *state_text == '\t') ++state_text;
    if (*state_text == '!') { ++state_text; negate = 1; }
    else if (!strncmp(state_text, "非", strlen("非"))) { state_text += strlen("非"); negate = 1; }
    while (*state_text == ' ' || *state_text == '\t') ++state_text;
    end = state_text + strlen(state_text);
    while (end > state_text && (end[-1] == ' ' || end[-1] == '\t')) *--end = '\0';
    for (state = 0; state <= COMBO_RUNTIME_PERIOD_PHASE; ++state) {
        const char *name = combo_runtime_state_name(kind, (unsigned)state);
        packed = combo_runtime_state_pack(kind, (unsigned)slot, (unsigned)state, negate);
        if (packed >= 0 && name && !strcmp(state_text, name)) {
            *result = packed;
            return 1;
        }
    }
    return 0;
}

static int operand_comparison_in_use(int logic) {
    return theme_combo_order_value(ui.fields[2]) == CC_COMPARE_OPERANDS ||
           (logic > CL_SINGLE && theme_combo_order_value(ui.fields[8]) == CC_COMPARE_OPERANDS) ||
           (logic >= CL_AND3 && theme_combo_order_value(ui.fields[10]) == CC_COMPARE_OPERANDS);
}

static int condition_number(HWND h, int kind, int *result) {
    char text[100], *slot, *split, *value_text;
    int var, threshold;
    if (kind == CC_COMPARE_OPERANDS)
        return read_text(h, text, sizeof(text)) && combo_compare_parse_text(text, result);
    if (combo_is_runtime_state(kind)) return state_condition_number(h, kind, result);
    if (!named_condition(kind)) return number(h, kind == CC_KEY_IS, result);
    if (!read_text(h, text, sizeof(text))) return 0;
    slot = text;
    while (*slot == ' ' || *slot == '\t') ++slot;
    if (*slot == 'v' || *slot == 'V') ++slot;
    split = strchr(slot, ',');
    value_text = split ? split + 1 : NULL;
    if (!split) {
        split = strstr(slot, "，");
        if (split) value_text = split + strlen("，");
    }
    if (!split) return 0;
    *split = 0;
    if (!parse_number(slot, 0, &var) || !parse_number(value_text, 0, &threshold) ||
        var < 1 || var > COMBO_VAR_LIMIT || threshold < 0 || threshold > 65535)
        return 0;
    *result = (int)(((unsigned)var << 16) | (unsigned)threshold);
    return 1;
}

static void put_number(HWND h, int n) {
    char text[32];
    sprintf(text, "%d", n);
    put(h, text);
}

static void condition_text(char text[32], int kind, int n) {
    unsigned slot, state;
    int negate;
    if (kind == CC_COMPARE_OPERANDS) {
        if (!combo_compare_format(text, n)) strcpy(text, "无效比较");
    } else if (combo_is_runtime_state(kind)) {
        if (combo_runtime_state_unpack(kind, n, &slot, &state, &negate))
            sprintf(text, "%u/%s%s", slot, negate ? "非" : "", combo_runtime_state_name(kind, state));
        else strcpy(text, "无效状态");
    } else if (named_condition(kind)) sprintf(text, "V%u,%u", (unsigned)n >> 16, (unsigned)n & 65535u);
    else sprintf(text, "%d", n);
}

static void put_condition(HWND h, int kind, int n) {
    char text[32];
    condition_text(text, kind, n);
    put(h, text);
}
static int offer_extraction_wiring(void) {
    return ui.extraction.pending && ui.extraction.parsed && ui.extraction.complete &&
           (ui.locked_io || ui.locked_mir);
}

static void extraction_buttons(void) {
    HWND confirm = GetDlgItem(ui.w, 522);
    HWND keep = GetDlgItem(ui.w, ID_KEEP_EXTRACTION_WIRING);
    const ComboExtraction *next = &ui.extraction;
    if (confirm) {
        put(confirm, next->keep_wiring ? "采用并保留接线" : next->ready ? "采用新提取" : "确认提取");
        EnableWindow(confirm, !next->pending ||
                     (next->keep_wiring ? !next->wiring.error[0] : next->ready));
        EnableWindow(GetDlgItem(ui.w, ID_CANCEL_EXTRACTION), next->pending);
    }
    if (keep) {
        SendMessageW(keep, BM_SETCHECK, next->keep_wiring ? BST_CHECKED : BST_UNCHECKED, 0);
        ShowWindow(keep, offer_extraction_wiring() ? SW_SHOW : SW_HIDE);
        if (ui.prompt && ui.report) layout();
    }
}

static void discard_extraction(void) {
    if (!ui.extraction.pending) return;
    ui.extraction.pending = ui.extraction.ready = ui.extraction.forced = ui.extraction.keep_wiring = 0;
    if (ui.prompt) {
        put(ui.prompt, ui.question);
        if (ui.report) put(ui.report, ui.parser_notes);
    }
    extraction_buttons();
}

static void mark_dirty(void) {
    discard_extraction();
    ui.ready = ui.model_ready = 0;
    ui.merge_conflicts = 0;
    ui.review_edits = 0;
    ui.routes_ready = 0;
    ui.replay_draft[0] = ui.replay_coverage[0] = '\0';
    EnableWindow(ui.apply, FALSE);
}

static void clear_trace(void) {
    memset(&ui.trace, 0, sizeof(ui.trace));
    memset(ui.changed_row, 0, sizeof(ui.changed_row));
    ui.traced = 0;
    ui.traced_question[0] = 0;
}

static void pending_source(ComboSourceSpan span) {
    unsigned i;
    if (span.begin >= span.end) return;
    for (i = 0; i < ui.trace.pending_count; i++) {
        if (ui.trace.pending[i].begin == span.begin && ui.trace.pending[i].end == span.end) return;
    }
    if (ui.trace.pending_count < COMBO_TRACE_FRAGMENT_LIMIT)
        ui.trace.pending[ui.trace.pending_count++] = span;
    else ui.trace.pending_omitted++;
}

static void restore_trace(void) {
    ComboSpec parsed;
    ComboRuleSource original[COMBO_LIMIT];
    int i, j, match, used[COMBO_LIMIT] = {0};
    const char *error;
    clear_trace();
    ui.parser_notes[0] = 0;
    if (!ui.question[0]) return;
    error = combo_parse_traced(ui.question, &parsed, ui.parser_notes,
                             sizeof(ui.parser_notes), NULL, &ui.trace);
    strcpy(ui.traced_question, ui.question);
    ui.traced = 1;
    if (error) return;
    /* Identical actions can refer to different original clauses in different groups. */
    if (ui.spec.rows == parsed.rows &&
        !memcmp(ui.spec.rule, parsed.rule, parsed.rows * sizeof(parsed.rule[0]))) return;
    memcpy(original, ui.trace.rule, sizeof(original));
    memset(ui.trace.rule, 0, sizeof(ui.trace.rule));
    for (i = 0; i < ui.spec.rows; i++) {
        match = -1;
        for (j = 0; j < parsed.rows; j++) {
            if (used[j] || memcmp(&ui.spec.rule[i], &parsed.rule[j], sizeof(ComboRule))) continue;
            if (match >= 0) { match = -1; break; }
            match = j;
        }
        if (match >= 0) {
            ui.trace.rule[i] = original[match];
            used[match] = 1;
        }
    }
    for (j = 0; j < parsed.rows; j++)
        if (!used[j]) pending_source(original[j].action);
}

static const char *action_help(int item) {
    switch (item) {
    case CA_DISPLAY_TEXT: return "文字值填 0～999999，位数填 1～6，可显示前导零。";
    case CA_DISPLAY_FREEZE: return "冻结内容：0 恢复，1 冻结，2 切换。";
    case CA_DISPLAY_BLINK: return "控制亮灭：0 显示，1 熄灭，2 切换。若需闪烁，在周期事件下选 2。";
    case CA_LED_SET: case CA_DAC_SET: return "值填 0～255，例如 01H 或 FFH。";
    case CA_LED_SHIFT: return "位移填 -7～-1 或 1～7。正值朝 D7，负值朝 D0，循环移位。";
    case CA_LED_SHIFT_ZERO: return "位移填 -7～-1 或 1～7。正值朝 D7，空出的位置补 0。";
    case CA_LED_BITS: return "动作值是位掩码。附加参数为 0 清位、1 置位、2 取反。";
    case CA_DISPLAY_TIME_AT: return "动作值是起始显示位 X1～X3。连续写 4 位分秒，其余位保留。";
    case CA_DISPLAY_ADC_HEX_AT: return "动作值是起始位 X1～X5。连续写两个十六进制位，可完整显示 00～FF。";
    case CA_DISPLAY_ADC_AT: case CA_DISPLAY_VALUE_AT: case CA_DISPLAY_SECONDS_AT:
        return "动作值是起始位 X1～X6。附加参数是位数。写入末几位十进制数，其余位保留。";
    case CA_DISPLAY_SHIFT: return "填 -5～-1 或 1～5。正值朝 X6，附加参数 0 补空、1 循环。";
    case CA_DAC_STEP: return "波形填 0 锯齿、1 方波、2 三角、3 阶梯，每触发一次输出一个样点。";
    case CA_DAC_SELECT: return "选择波形 0～3。后续用“推进所选 DAC 波形”按自己的节拍输出。";
    case CA_DAC_TABLE_START:
        return "动作值填播放轮数 1～65535，附加值填 -1 保持末值或 0～255。样点表在硬件页编辑。";
    case CA_DAC_TABLE_START_REVERSE:
        return "从表尾倒放。动作值填轮数 1～65535，附加值填 -1 保持最后输出或 0～255。";
    case CA_DAC_TABLE_STEP:
        return "两个动作参数均填 0。配合周期事件，每次触发便推进一个样点。";
    case CA_DAC_TABLE_STOP:
        return "动作值填 -1 保持末值或 0～255，附加值填 0。手动停止不会发出播完事件。";
    case CA_DAC_TABLE_PAUSE:
        return "动作值 0 暂停、1 续播、2 切换，附加值填 0。仅设一条推进规则，定时推进须独立。";
    case CA_TIMER_STOP: return "停在当前秒数。动作值 0 只停止，1 另外发出计时完成事件。";
    case CA_SRAM_LOAD_VALUE: case CA_SRAM_STORE_VALUE:
        return "动作值是相对起始偏移的字索引，从 0 开始。校验进行中会跳过读写。";
    case CA_SRAM_VERIFY: return "验证会覆盖硬件页指定区，并在完成后发布通过或失败事件。";
    case CA_SRAM_LOG_ADC: return "记录有效 ADC 样本，每次写一个 16 位字，写满设定范围回绕。";
    case CA_SRAM_RECORD_DEFINE:
        return "用上电事件定义 R1～R4。可识别「定义 SRAM 记录 R1，起点 0100H，共 4 条，步长 2 字节，每条 1 字节」。";
    case CA_SRAM_RECORD_LOAD: case CA_SRAM_RECORD_STORE:
        return "动作值为记录编号 × 65536 加条目索引。附加值填 0 通用值、1～8 指定变量，写入可填 9 最近 ADC 值。";
    case CA_SRAM_RECORD_APPEND: case CA_SRAM_RECORD_NEXT:
        return "动作值为记录编号 × 65536。附加值填 0 通用值、1～8 指定变量，写入可填 9 最近 ADC 值。读写索引独立回绕。";
    case CA_SRAM_RECORD_REWIND:
        return "动作值为记录编号 × 65536，附加值为 0。将读写索引一起回到首条。";
    case CA_SRAM_RECORD_LOAD_VAR: case CA_SRAM_RECORD_STORE_VAR:
        return "动作值为记录编号 × 65536 加索引变量编号。附加值填读写数据的变量编号，0 代表通用值。越界时跳过。";
    case CA_SRAM_RECORD_NEXT_VALID: case CA_SRAM_RECORD_VALID_COUNT:
        return "动作值填记录编号 × 65536。附加值填目标变量编号，0 代表通用值。检查本次上电后写入的条目。";
    case CA_SRAM_RECORD_CLEAR_VALID:
        return "动作值填记录编号 × 65536，附加值为 0。清空有效标记和索引，保留 SRAM 内容。";
    case CA_SRAM_CAPTURE_FIELDS:
        return "在功能组装选「同一索引写多字段 SRAM」。任一索引不合法或 ADC 无效时跳过全部字段。";
    case CA_SRAM_READ_FIELDS:
        return "在功能组装选「同一索引读多字段 SRAM」。目标变量须不同。开启有效检查后，任何缺项都会保留所有目标和索引。";
    case CA_VALUE_SET: return "用户变量设为 0～65535，可用作显示内容或条件。";
    case CA_VALUE_ADD: return "有符号增量，结果保持在 0～65535。";
    case CA_FLAG_SET: return "标志填 0 或 1，可以给后续规则作条件。";
    case CA_TIMER_STEP: return "只在运行态向终点走 1 秒。把动作接在每 1000 ms 的周期事件即可。";
    case CA_USER_CALL: return "动作值填 1～99。填写对应 C_USER 入口的标记区，程序从区末的 RET 返回。";
    case CA_ZONE_BLINK: return "动作值填位掩码，X1=01H、X6=20H。附加值填 0 显示、1 熄灭、2 切换。";
    case CA_ZONE_FREEZE: return "动作值填位掩码，X1=01H、X6=20H。附加值填 0 恢复、1 冻结、2 切换。";
    case CA_ZONE_HOLD_VISIBLE: return "位掩码 X1=01H、X6=20H。附加值 0 恢复实时、1 保持画面、2 切换。解除后下一帧显示最新内容。";
    case CA_VAR_SET: return "动作值填变量编号 1～8，附加值填 0～65535。";
    case CA_VAR_ADD: return "动作值填变量编号 1～8，附加值填有符号增量，结果限制在 0～65535。";
    case CA_VAR_ADC: case CA_VAR_MAX_ADC: return "动作值填变量编号 1～8，只处理有效采样。";
    case CA_VAR_COPY: return "动作值填目标变量编号，附加值填来源变量编号，均为 1～8。";
    case CA_VAR_ACC_ADC: return "动作值填变量编号 1～8，有效采样累加至该变量，上限为 65535。";
    case CA_VAR_DIV: return "动作值填变量编号 1～8，附加值填除数 1～65535，保留整数商。";
    case CA_VAR_ARITHMETIC: return "动作值填 V1～V8。附加值填 V1+V2 或 ADC/V3，支持 + - * / %。";
    case CA_VAR_EXPORT: return "动作值填变量编号 1～8，将结果送给通用值，可接续存入 SRAM。";
    case CA_VAR_TO_DAC: return "动作值填变量编号 1～8，输出时最大为 FFH。";
    case CA_PIT_WAVE: return "动作值填方波周期 1～3555 毫秒，附加值为 0。CLK0 接板载 18.432 kHz。";
    case CA_VAR_STEP_LIMIT: return "动作值填变量编号 1～8，附加值填非零上限。正数到上限保持，负数到上限后回到 0。";
    case CA_DELAY_ARM: return "动作值填延时槽号 1～4，附加值填等待毫秒 1～65535。再次启动会重新计时。";
    case CA_DELAY_ARM_FULL: return "动作值填槽号 1～4，附加值填至少等待的毫秒数。等到首个新边沿后再累积完整的 8254 节拍。";
    case CA_DELAY_CANCEL: return "动作值填要取消的延时槽号 1～4，附加值填 0。";
    case CA_PERIODIC_ARM: return "动作值填槽号 1～4。附加值填 1～65535 毫秒或 V1～V8。启动时变量为 0 则停止。";
    case CA_PERIODIC_PAUSE: return "动作值填槽号 1～4。附加值 0 暂停、1 继续、2 切换。继续时保留余拍。";
    case CA_PERIODIC_CANCEL: return "动作值填要取消的周期任务槽号 1～4，附加值填 0。";
    case CA_ADC_BAND_SESSION: return "动作值填确认会话号 1～4，附加值填 0 开始或重启、1 结束。开始会话后再启动 ADC 采样。";
    case CA_ADC_BAND_MEAN: return "在 ADC 阈值确认的同一动作组内，动作值填 DAC 或 V1～V8，送出本次确认均值。";
    case CA_EXT_ARM: return "动作值填实物脉冲数 2～65536，附加值填 1 为 KK1+ 或 2 为 KK2+。";
    case CA_ADC_BATCH_START: return "动作值填每批样本数 1～255。附加值填会话号×2 加方式（0 单次、1 连续）。会话号 0 收集全局采样。";
    case CA_ADC_BATCH_CANCEL: return "停止收集并保留上批统计；已启动的转换可正常完成。两参数填 0。";
    case CA_ADC_BATCH_STORE: return "动作值填变量 1～8。附加值 0 均值、1 最小、2 最大、3 总和、4 样本数。";
    case CA_DISPLAY_WINDOW: return "题面可写“在左两位显示A1”或“清空左三位”。分区滚动在“功能组装”页设置。";
    case CA_DIGIT_INPUT: return "在“功能组装”页选择“键盘输入数字”设定位数、确认键及清除键。";
    case CA_VAR_SHOW: return "动作值填变量编号 1～8，附加值填连续位掩码。38H 为 X4～X6，加 40H 显示十六进制。";
    case CA_CLOCK_START: case CA_CLOCK_PAUSE: case CA_CLOCK_RESET: return "动作值填计时器编号 2 或 3。起止值在“变量与计时”页设置。";
    case CA_CLOCK_SHOW: return "动作值填计时器编号 2 或 3，附加值填连续位掩码，例如 07H 为 X1～X3。";
    default: return "按键事件填写键码，周期事件填写毫秒。包含阈值的条件填写比较值。";
    }
}

static void update_help(void) {
    const int event = theme_combo_order_value(ui.fields[0]);
    const int logic = pick_value(ui.fields[7]);
    const char *event_parameter = event_hint(event);
    const int action = theme_combo_order_value(ui.fields[4]);
    const int named = named_condition(theme_combo_order_value(ui.fields[2])) ||
        (logic > CL_SINGLE && named_condition(theme_combo_order_value(ui.fields[8]))) ||
        (logic >= CL_AND3 && named_condition(theme_combo_order_value(ui.fields[10])));
    EnableWindow(ui.fields[6], action != CA_ADC_BAND_MEAN);
    if (action == CA_ADC_BAND_MEAN) put(ui.note, action_help(action));
    else if (state_condition_in_use(logic)) put(ui.note, state_condition_hint());
    else if (event == CE_ELSE_IF) {
        if (action == CA_VAR_ARITHMETIC)
            put(ui.note, "继承组首事件。填写本分支条件，变量运算可填 V3 和 V1+V2。前面有分支命中时会跳过本行。");
        else if (operand_comparison_in_use(logic))
            put(ui.note, "继承组首事件。填写本分支条件，例如 ADC>=V2。前面各分支均未命中时才检查本行。");
        else put(ui.note, "继承组首事件。填写本分支条件和动作。点“添加规则”可在最终“否则”前追加分支。");
    } else if (event == CE_PERIODIC_SLOT && periodic_action(action)) {
        char text[280];
        sprintf(text, "事件参数填到期槽号 1～4。%s", action_help(action));
        put(ui.note, text);
    } else if (periodic_action(action)) put(ui.note, action_help(action));
    else if (event == CE_PERIODIC_SLOT) put(ui.note, "事件参数填到期的周期任务槽号 1～4。动作在该任务每次到期时执行。");
    else if (combo_group_member(event)) {
        if (action == CA_VAR_ARITHMETIC) put(ui.note, "此行只填写动作。变量运算可填 V3 和 V1+V2。");
        else put(ui.note, event == CE_ELSE ? "主规则的事件触发且条件为假时执行。此行只填写动作。" :
            "在同一分支内接续动作。此行只填写动作。");
    } else if (event_parameter) {
        if (action == CA_VAR_ARITHMETIC) {
            char text[280];
            sprintf(text, "%s 变量运算示例 V3 和 V1+V2。", event_parameter);
            put(ui.note, text);
        } else put(ui.note, event_parameter);
    } else if (action == CA_VAR_ARITHMETIC) {
        if (operand_comparison_in_use(logic))
            put(ui.note, "动作值可填 V3，附加值可填 V1+V2。比较可填 ADC>=V2。");
        else if (named) put(ui.note, "动作值可填 V3，附加值可填 V1+V2。变量阈值可填 V2,128。");
        else put(ui.note, action_help(action));
    } else if (operand_comparison_in_use(logic)) {
        char text[210];
        const char *hint = named ? "比较可填 ADC>=V2。变量阈值可填 V2,128。" :
            "比较可填 ADC>=V2 或 V1!=V8。ADC 需有有效样本。";
        if (logic >= CL_AND3) sprintf(text, "%s。%s", combo_logic_name(logic), hint);
        else strcpy(text, hint);
        put(ui.note, text);
    } else if (logic >= CL_AND3) {
        char text[190];
        sprintf(text, "%s。%s", combo_logic_name(logic),
                named ? "变量条件可填 V2,128。" : "按条件 A、B、C 的组合结果执行动作。");
        put(ui.note, text);
    } else if (named) put(ui.note, "变量条件格式为 V编号,比较值。例如 V2,128。");
    else put(ui.note, action_help(action));
}

static void guard_controls(void) {
    const int event = theme_combo_order_value(ui.fields[0]);
    const int own_event = !combo_group_member(event);
    const int own_guard = own_event || event == CE_ELSE_IF;
    const int logic = pick_value(ui.fields[7]);
    EnableWindow(ui.fields[1], own_event);
    EnableWindow(ui.fields[2], own_guard);
    EnableWindow(ui.fields[3], own_guard);
    EnableWindow(ui.fields[7], own_guard);
    EnableWindow(ui.fields[8], own_guard && logic > CL_SINGLE);
    EnableWindow(ui.fields[9], own_guard && logic > CL_SINGLE);
    EnableWindow(ui.fields[10], own_guard && logic >= CL_AND3);
    EnableWindow(ui.fields[11], own_guard && logic >= CL_AND3);
}

static void put_action_arguments(const ComboRule *r) {
    char expression[16], destination[16];
    if (r->action == CA_VAR_ARITHMETIC) {
        sprintf(destination, "V%d", r->arg);
        put(ui.fields[5], destination);
        put(ui.fields[6], combo_arith_format(expression, r->extra) ? expression : "无效算式");
    } else if (r->action == CA_PERIODIC_ARM) {
        periodic_interval_text(expression, r->extra);
        put_number(ui.fields[5], r->arg);
        put(ui.fields[6], expression);
    } else if (r->action == CA_ADC_BAND_MEAN) {
        adc_mean_target_text(destination, r->arg);
        put(ui.fields[5], destination);
        put_number(ui.fields[6], 0);
    } else {
        put_number(ui.fields[5], r->arg);
        put_number(ui.fields[6], r->extra);
    }
}

static void set_row(int index) {
    ComboRule row;
    char parameter[32];
    memset(&row, 0, sizeof(row));
    row.extra = 1;
    if (index >= 0 && index < ui.spec.rows) row = ui.spec.rule[index];
    theme_combo_order_select(ui.fields[0], row.event);
    event_text(parameter, row.event, row.event_arg);
    put(ui.fields[1], parameter);
    theme_combo_order_select(ui.fields[2], row.condition);
    put_condition(ui.fields[3], row.condition, row.condition_arg);
    theme_combo_order_select(ui.fields[4], row.action);
    put_action_arguments(&row);
    set_pick(ui.fields[7], row.logic);
    theme_combo_order_select(ui.fields[8], row.condition2);
    put_condition(ui.fields[9], row.condition2, row.condition_arg2);
    theme_combo_order_select(ui.fields[10], row.condition3);
    put_condition(ui.fields[11], row.condition3, row.condition_arg3);
    guard_controls();
    update_help();
}

static void guard_text(char text[400], const ComboRule *r) {
    static const char *const formats[CL_COUNT] = {
        "%s", "%s 且 %s", "%s 或 %s", "%s 且 %s 且 %s", "%s 或 %s 或 %s",
        "%s 且 (%s 或 %s)", "%s 或 (%s 且 %s)", "(%s 或 %s) 且 %s", "(%s 且 %s) 或 %s"
    };
    const int kinds[3] = {r->condition, r->condition2, r->condition3};
    const int args[3] = {r->condition_arg, r->condition_arg2, r->condition_arg3};
    const int logic = r->logic >= CL_SINGLE && r->logic < CL_COUNT ? r->logic : CL_SINGLE;
    char terms[3][120], value_text[32];
    int i;
    for (i = 0; i < 3; i++) {
        condition_text(value_text, kinds[i], args[i]);
        if (kinds[i] == CC_COMPARE_OPERANDS) strcpy(terms[i], value_text);
        else sprintf(terms[i], "%s(%s)", combo_condition_name(kinds[i]), value_text);
    }
    sprintf(text, formats[logic], terms[0], terms[1], terms[2]);
}

static void rows(int selection) {
    int i, otherwise;
    char line[560], guard[400], parameter[32], expression[16];
    SendMessageW(ui.list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < ui.spec.rows && i < COMBO_LIMIT; i++) {
        const ComboRule *r = &ui.spec.rule[i];
        TaskWriter writer;
        task_writer_init(&writer, line, sizeof(line));
        if (r->event == CE_ELSE) {
            task_write(&writer, "%02d      否则 → ", i+1);
        } else if (r->event == CE_ELSE_IF) {
            guard_text(guard, r);
            task_write(&writer, "%02d      否则若 %s → ", i+1, guard);
        } else if (r->event == CE_CHAIN) {
            task_write(&writer, "%02d      ↳ ", i+1);
        } else {
            guard_text(guard, r);
            combo_group_end(&ui.spec, i, &otherwise);
            event_text(parameter, r->event, r->event_arg);
            task_write(&writer, "%02d  %s(%s) · %s%s → ", i+1,
                       combo_event_name(r->event), parameter,
                       otherwise >= 0 || combo_group_has_else_if(&ui.spec, i) ? "若 " : "", guard);
        }
        if (r->action == CA_SRAM_CAPTURE_FIELDS) combo_sram_capture_describe(r->arg, r->extra, &writer);
        else if (r->action == CA_SRAM_READ_FIELDS) combo_sram_group_read_describe(r->arg, r->extra, &writer);
        else if (r->action == CA_VAR_ARITHMETIC && combo_arith_format(expression, r->extra))
            task_write(&writer, "V%d=%s", r->arg, expression);
        else if (r->action == CA_ADC_BAND_MEAN) {
            adc_mean_target_text(expression, r->arg);
            task_write(&writer, "%s → %s", combo_action_name(r->action), expression);
        }
        else if (r->action == CA_PERIODIC_ARM) {
            periodic_interval_text(expression, r->extra);
            task_write(&writer, "%s(%d,%s)", combo_action_name(r->action), r->arg, expression);
        }
        else task_write(&writer, "%s(%d,%d)", combo_action_name(r->action), r->arg, r->extra);
        option(ui.list, line, LB_ADDSTRING);
    }
    if (selection >= ui.spec.rows) selection = ui.spec.rows - 1;
    if (selection < 0 && ui.spec.rows) selection = 0;
    ui.selected = selection;
    SendMessageW(ui.list, LB_SETCURSEL, selection, 0);
    set_row(selection);
}

static int read_action(ComboRule *r) {
    char text[100];
    r->action = theme_combo_order_value(ui.fields[4]);
    if (r->action == CA_VAR_ARITHMETIC) {
        if (!read_text(ui.fields[5], text, sizeof(text))) return 0;
        return action_variable(text, 1, &r->arg) &&
               read_text(ui.fields[6], text, sizeof(text)) && combo_arith_parse_text(text, &r->extra);
    }
    if (r->action == CA_ADC_BAND_MEAN) {
        r->extra = 0;
        return adc_mean_target_number(ui.fields[5], &r->arg);
    }
    if (periodic_action(r->action)) {
        if (!number(ui.fields[5], 0, &r->arg) || r->arg < 1 || r->arg > (int)COMBO_PERIODIC_SLOTS)
            return 0;
        if (r->action == CA_PERIODIC_ARM) return periodic_interval(ui.fields[6], &r->extra);
        if (!number(ui.fields[6], 0, &r->extra)) return 0;
        if (r->action == CA_PERIODIC_CANCEL) return r->extra == 0;
        return r->extra >= COMBO_PERIODIC_PAUSE && r->extra <= COMBO_PERIODIC_TOGGLE;
    }
    if (r->action == CA_ADC_BAND_SESSION)
        return number(ui.fields[5], 0, &r->arg) && r->arg >= 1 && r->arg <= (int)COMBO_ADC_BAND_SESSION_LIMIT &&
               number(ui.fields[6], 0, &r->extra) &&
               (r->extra == COMBO_ADC_BAND_SESSION_ARM || r->extra == COMBO_ADC_BAND_SESSION_CLOSE);
    if (r->action == CA_ADC_BATCH_START)
        return number(ui.fields[5], 0, &r->arg) && r->arg >= 1 && r->arg <= (int)COMBO_ADC_BATCH_MAX &&
               number(ui.fields[6], 0, &r->extra) && combo_adc_batch_decode_options(r->extra, NULL, NULL);
    return r->action >= 0 && number(ui.fields[5], 0, &r->arg) &&
           number(ui.fields[6], 0, &r->extra);
}

static int read_guard(ComboRule *r) {
    r->condition = theme_combo_order_value(ui.fields[2]);
    r->logic = pick_value(ui.fields[7]);
    if (r->logic > CL_SINGLE) {
        r->condition2 = theme_combo_order_value(ui.fields[8]);
        if (r->condition2 < 0 || !condition_number(ui.fields[9], r->condition2, &r->condition_arg2)) return 0;
    }
    if (r->logic >= CL_AND3) {
        r->condition3 = theme_combo_order_value(ui.fields[10]);
        if (r->condition3 < 0 || !condition_number(ui.fields[11], r->condition3, &r->condition_arg3)) return 0;
    }
    return r->condition >= 0 && r->logic >= 0 &&
           condition_number(ui.fields[3], r->condition, &r->condition_arg);
}

static int read_row(ComboRule *r) {
    memset(r, 0, sizeof(*r));
    r->event = theme_combo_order_value(ui.fields[0]);
    if (r->event < 0 || !read_action(r)) return 0;
    if (combo_group_member(r->event)) return r->event != CE_ELSE_IF || read_guard(r);
    return read_guard(r) && event_number(ui.fields[1], r->event, &r->event_arg);
}

static int group_leader(int index) {
    while (index > 0 && combo_group_member(ui.spec.rule[index].event)) --index;
    return index;
}

static void insert_space(int at, int count) {
    const size_t remaining = (size_t)(ui.spec.rows - at);
    memmove(ui.spec.rule+at+count, ui.spec.rule+at, remaining*sizeof(ComboRule));
    memmove(ui.trace.rule+at+count, ui.trace.rule+at, remaining*sizeof(ComboRuleSource));
    memmove(ui.changed_row+at+count, ui.changed_row+at, remaining*sizeof(ui.changed_row[0]));
    ui.spec.rows += count;
}

static int check_rule_edit(int at, const ComboRule *rule, int insert) {
    ComboSpec candidate = ui.spec;
    const char *error;
    if (insert) {
        memmove(candidate.rule+at+1, candidate.rule+at,
                (size_t)(candidate.rows-at)*sizeof(ComboRule));
        ++candidate.rows;
    }
    candidate.rule[at] = *rule;
    error = combo_validate_groups(&candidate);
    if (error) notice(error, 1);
    return !error;
}

static void append_action(int event) {
    ComboRule rule;
    int at, otherwise;
    if (ui.selected < 0 || ui.selected >= ui.spec.rows) {
        notice("先选择这组动作的规则。", 1);
        return;
    }
    if (ui.spec.rows >= COMBO_LIMIT) {
        notice("已达到 64 条规则。", 1);
        return;
    }
    memset(&rule, 0, sizeof(rule));
    if (!read_action(&rule)) {
        notice(rule.action == CA_VAR_ARITHMETIC || rule.action == CA_ADC_BAND_MEAN || periodic_action(rule.action) ?
               action_help(rule.action) : "请选择动作并填写动作值。", 1);
        return;
    }
    rule.event = event;
    if (event == CE_ELSE_IF && !read_guard(&rule)) {
        notice("请为“否则若”选择条件并填写比较值。", 1);
        return;
    }
    at = combo_group_end(&ui.spec, group_leader(ui.selected), &otherwise);
    if (event == CE_ELSE && otherwise >= 0) {
        notice("这组已有“否则”。选择该行后可接续动作。", 1);
        return;
    }
    if (event == CE_CHAIN) at = combo_branch_end(&ui.spec, combo_branch_start(&ui.spec, ui.selected));
    else if (event == CE_ELSE_IF && otherwise >= 0) at = otherwise;
    if (!check_rule_edit(at, &rule, 1)) return;
    insert_space(at, 1);
    ui.spec.rule[at] = rule;
    memset(&ui.trace.rule[at], 0, sizeof(ComboRuleSource));
    ui.changed_row[at] = 0;
    rows(at);
    mark_dirty();
    if (event == CE_ELSE) notice("已添加“否则”分支。", 0);
    else if (event == CE_ELSE_IF) notice("已添加“否则若”分支。", 0);
    else notice("已在所选分支末尾接续动作。", 0);
}

static void copy_action(ComboRule *target, const ComboRule *source) {
    target->action = source->action;
    target->arg = source->arg;
    target->extra = source->extra;
}

static void duplicate_selected(void) {
    int index = ui.selected, at, count, j;
    if (index < 0 || index >= ui.spec.rows) {
        notice("先选择要复制的规则。", 1);
        return;
    }
    at = combo_group_member(ui.spec.rule[index].event) ? index+1 :
         combo_group_end(&ui.spec, index, NULL);
    count = at - index;
    if (ui.spec.rows + count > COMBO_LIMIT) {
        notice("剩余规则容量不足以复制这组动作。", 1);
        return;
    }
    insert_space(at, count);
    memcpy(ui.spec.rule+at, ui.spec.rule+index, (size_t)count*sizeof(ComboRule));
    if (ui.spec.rule[at].event == CE_ELSE || ui.spec.rule[at].event == CE_ELSE_IF) {
        const ComboRule action = ui.spec.rule[at];
        memset(&ui.spec.rule[at], 0, sizeof action);
        ui.spec.rule[at].event = CE_CHAIN;
        copy_action(&ui.spec.rule[at], &action);
    }
    memcpy(ui.trace.rule+at, ui.trace.rule+index, (size_t)count*sizeof(ComboRuleSource));
    for (j = at; j < at + count; j++) ui.changed_row[j] = 1;
    rows(at);
    mark_dirty();
    notice("已复制所选动作或整组规则。", 0);
}

static int allow_trigger_edit(int index, int event) {
    int old = ui.spec.rule[index].event, current = -1, previous = -1;
    const int leader = group_leader(index);
    if (event == old) return 1;
    if (event == CE_ELSE || old == CE_ELSE || event == CE_ELSE_IF || old == CE_ELSE_IF) return 0;
    if (combo_group_member(event) == combo_group_member(old)) return 1;
    if (combo_group_has_else_if(&ui.spec, leader)) return 0;
    combo_group_end(&ui.spec, leader, &current);
    if (index > 0 && !combo_group_member(old)) {
        const int previous_leader = group_leader(index-1);
        if (combo_group_has_else_if(&ui.spec, previous_leader)) return 0;
        combo_group_end(&ui.spec, previous_leader, &previous);
    }
    return current < 0 && previous < 0;
}

static void promote_action(int index) {
    ComboRule *next = &ui.spec.rule[index+1];
    const ComboRule action = *next;
    *next = ui.spec.rule[index];
    copy_action(next, &action);
    ui.trace.rule[index+1].event = ui.trace.rule[index].event;
    ui.trace.rule[index+1].condition = ui.trace.rule[index].condition;
    ui.changed_row[index+1] = 1;
}

static void change_row(int mode) {
    int index = ui.selected;
    ComboRule rule;
    if (mode == 0) {
        const int event = theme_combo_order_value(ui.fields[0]);
        if (event == CE_ELSE || event == CE_ELSE_IF ||
            (event == CE_CHAIN && index >= 0 && index < ui.spec.rows &&
             combo_group_has_else_if(&ui.spec, group_leader(index)))) {
            append_action(event);
            return;
        }
        if (ui.spec.rows >= COMBO_LIMIT) { notice("已达到 64 条规则。", 1); return; }
        index = ui.spec.rows;
    }
    if (index < 0 || index > ui.spec.rows || (mode != 0 && index == ui.spec.rows)) return;
    if (mode <= 1 && !read_row(&rule)) {
        int event = theme_combo_order_value(ui.fields[0]), parameter;
        int action = theme_combo_order_value(ui.fields[4]);
        const char *event_parameter = event_hint(event);
        if (event_parameter && !event_number(ui.fields[1], event, &parameter)) notice(event_parameter, 1);
        else if (event == CE_PERIODIC_SLOT && !event_number(ui.fields[1], event, &parameter))
            notice("周期任务到期的事件参数应为槽号 1～4。", 1);
        else if (state_condition_in_use(pick_value(ui.fields[7]))) notice(state_condition_hint(), 1);
        else if (periodic_action(action) || action == CA_ADC_BAND_MEAN) notice(action_help(action), 1);
        else if (action == CA_VAR_ARITHMETIC)
            notice("请检查规则参数。变量运算的动作值可填 V3，附加值可填 V1+V2。", 1);
        else notice(operand_comparison_in_use(pick_value(ui.fields[7])) ?
                    "请检查规则参数。ADC 或变量比较可填 ADC>=V2 或 V1!=V8。" :
                    "请选择事件、条件和动作，并输入有效参数。", 1);
        return;
    }
    if (mode == 1 && !allow_trigger_edit(index, rule.event)) {
        notice("请保留选中行在分支中的位置。可用添加、接续动作或删除来调整分支。", 1);
        return;
    }
    if (mode <= 1 && !check_rule_edit(index, &rule, mode == 0)) return;
    if (mode == 0) {
        ui.spec.rows++;
        ui.spec.rule[index] = rule;
        memset(&ui.trace.rule[index], 0, sizeof(ComboRuleSource));
        ui.changed_row[index] = 0;
    } else if (mode == 1) {
        if (memcmp(&ui.spec.rule[index], &rule, sizeof(rule))) ui.changed_row[index] = 1;
        ui.spec.rule[index] = rule;
    } else {
        ComboSourceSpan removed = ui.trace.rule[index].action;
        ComboSourceSpan removed_guard = ui.trace.rule[index].condition;
        const int event = ui.spec.rule[index].event;
        int i;
        if (!combo_group_member(event) &&
            index+1 < ui.spec.rows && ui.spec.rule[index+1].event == CE_ELSE) {
            notice("保留主规则才能执行“否则”。请先移除“否则”分支中的动作。", 1);
            return;
        }
        if (!combo_group_member(event) &&
            index+1 < ui.spec.rows && ui.spec.rule[index+1].event == CE_ELSE_IF) {
            notice("保留主规则才能检查“否则若”。请先移除后续分支中的动作。", 1);
            return;
        }
        if (event != CE_CHAIN && index+1 < ui.spec.rows &&
            ui.spec.rule[index+1].event == CE_CHAIN) promote_action(index);
        memmove(ui.spec.rule+index, ui.spec.rule+index+1, ((size_t)ui.spec.rows-index-1)*sizeof(rule));
        memmove(ui.trace.rule+index, ui.trace.rule+index+1,
                ((size_t)ui.spec.rows-index-1)*sizeof(ComboRuleSource));
        memmove(ui.changed_row+index, ui.changed_row+index+1,
                ((size_t)ui.spec.rows-index-1)*sizeof(ui.changed_row[0]));
        ui.spec.rows--;
        memset(ui.spec.rule+ui.spec.rows, 0, sizeof(rule));
        for (i = 0; i < ui.spec.rows; i++)
            if (ui.trace.rule[i].action.begin == removed.begin &&
                ui.trace.rule[i].action.end == removed.end) break;
        if (i == ui.spec.rows) pending_source(removed);
        if (event == CE_ELSE_IF) {
            for (i = 0; i < ui.spec.rows; i++)
                if (ui.trace.rule[i].condition.begin == removed_guard.begin &&
                    ui.trace.rule[i].condition.end == removed_guard.end) break;
            if (i == ui.spec.rows) pending_source(removed_guard);
        }
    }
    rows(index);
    mark_dirty();
    notice("规则草稿已修改。规则按列表顺序执行。", 0);
}

static void swap_rows(int index, int other) {
    ComboRule swap;
    ComboRuleSource source;
    int moved;
    swap = ui.spec.rule[other];
    ui.spec.rule[other] = ui.spec.rule[index];
    ui.spec.rule[index] = swap;
    source = ui.trace.rule[other];
    ui.trace.rule[other] = ui.trace.rule[index];
    ui.trace.rule[index] = source;
    moved = ui.changed_row[other];
    ui.changed_row[other] = ui.changed_row[index];
    ui.changed_row[index] = moved;
}

static void reverse_rows(int lo, int hi) {
    while (lo < --hi) swap_rows(lo++, hi);
}

static void swap_actions(int index, int other) {
    const ComboRule action = ui.spec.rule[index];
    const ComboSourceSpan source = ui.trace.rule[index].action;
    copy_action(&ui.spec.rule[index], &ui.spec.rule[other]);
    copy_action(&ui.spec.rule[other], &action);
    ui.trace.rule[index].action = ui.trace.rule[other].action;
    ui.trace.rule[other].action = source;
    ui.changed_row[index] = ui.changed_row[other] = 1;
}

static void move_row(int delta) {
    int index = ui.selected, other = index + delta;
    int first, middle, end, event, neighbor, i;
    if (index < 0 || other < 0 || other >= ui.spec.rows) return;
    event = ui.spec.rule[index].event;
    neighbor = ui.spec.rule[other].event;
    if (event == CE_ELSE_IF) {
        other = delta < 0 ? combo_branch_start(&ui.spec, index - 1) : combo_branch_end(&ui.spec, index);
        if (other < 0 || other >= ui.spec.rows || ui.spec.rule[other].event != CE_ELSE_IF) {
            notice("“否则若”可以与相邻的“否则若”分支交换。分支内的动作可单独移动。", 1);
            return;
        }
        first = delta < 0 ? other : index;
        middle = delta < 0 ? index : other;
        end = combo_branch_end(&ui.spec, middle);
        other = delta < 0 ? first : first + end - middle;
        reverse_rows(first, middle);
        reverse_rows(middle, end);
        reverse_rows(first, end);
        for (i = first; i < end; i++) ui.changed_row[i] = 1;
    } else if (combo_group_member(event)) {
        if ((event == CE_ELSE && delta > 0 && neighbor == CE_CHAIN) ||
            (event == CE_CHAIN && delta < 0 && (neighbor == CE_ELSE || neighbor == CE_ELSE_IF))) {
            swap_actions(index, other);
        } else if (event == CE_CHAIN && neighbor == CE_CHAIN) {
            swap_rows(index, other);
        } else {
            notice("接续动作可在同一分支内移动。选择主规则可移动整组。", 1);
            return;
        }
    } else {
        middle = combo_group_end(&ui.spec, index, NULL);
        if (delta < 0) {
            first = group_leader(index-1);
            end = middle;
            middle = index;
            other = first;
        } else {
            if (middle == ui.spec.rows) return;
            first = index;
            end = combo_group_end(&ui.spec, middle, NULL);
            other = index + end - middle;
        }
        reverse_rows(first, middle);
        reverse_rows(middle, end);
        reverse_rows(first, end);
    }
    rows(other);
    mark_dirty();
    notice("已调整规则顺序。", 0);
}

static void load_profile(void) {
    int n = theme_combo_order_value(ui.profile);
    if (n < 0) return;
    ui.profile_index = n;
    if (n == 0) combo_empty(&ui.spec);
    else combo_profile(n - 1, &ui.spec);
    ui.dac_table_question[0] = 0;
    ui.pending = 0;
    clear_trace();
    ui.parser_notes[0] = 0;
    ui.question[0] = 0;
    put(ui.prompt, "");
    put(ui.report, n ? combo_profile_text(n - 1) : "从空白起草。选择事件、条件、动作，点“添加规则”。");
    rows(0);
    mark_dirty();
    notice("已装入规则与对应的硬件建议。", 0);
}

static int uses_dac_table(const ComboSpec *spec) {
    int i;
    for (i = 0; i < spec->rows; i++) {
        if (spec->rule[i].action == CA_DAC_TABLE_START ||
            spec->rule[i].action == CA_DAC_TABLE_START_REVERSE ||
            spec->rule[i].action == CA_DAC_TABLE_STEP)
            return 1;
    }
    return 0;
}

static void adopt_extraction(int confirmed) {
    ComboExtraction *next = &ui.extraction;
    const int complete = next->complete, retained = next->retained;
    const int keep_wiring = next->keep_wiring;
    next->pending = next->ready = next->forced = next->keep_wiring = 0;
    clear_trace();
    ui.trace = next->trace;
    strcpy(ui.question, next->question);
    strcpy(ui.traced_question, next->question);
    strcpy(ui.parser_notes, next->notes);
    ui.traced = 1;
    ui.spec = keep_wiring ? next->wiring.spec : next->proposal;
    if (ui.spec.dac_sample_count) strcpy(ui.dac_table_question, ui.question);
    else ui.dac_table_question[0] = 0;
    ui.profile_index = -1;
    ui.pending = !confirmed || !complete;
    extraction_buttons();
    rows(0);
    mark_dirty();
    put(ui.report, ui.parser_notes);
    notice(!complete ? "题面还有待人工补充的片段。补齐规则后再点“确认提取”。" :
           keep_wiring ? "已采用新提取，并保留锁定接线。" :
           confirmed ? "已采用并确认新提取。" :
           retained ? "同一题面保留了手填的 DAC 样点，请连同规则核对。" :
                      "请核对提取的规则，再点“确认提取”。", !complete);
}

static const char *write_extraction_report(int *changed) {
    const ComboExtraction *next = &ui.extraction;
    const ComboSpec *proposal = next->keep_wiring ? &next->wiring.spec : &next->proposal;
    ComboSpec before = ui.spec;
    ComboPlan plan;
    TaskWriter report;
    const char *compare_error, *plan_error = NULL;
    strcpy(before.question, ui.question);
    task_writer_init(&report, ui.report_text, sizeof(ui.report_text));
    if (!next->parsed) {
        task_write(&report, "%s", next->notes);
        return NULL;
    }
    if (next->forced && next->complete && !next->keep_wiring) plan_error = combo_plan(proposal, &plan);
    task_write(&report, "%s\n- 当前草稿  + %s\n\n",
               next->forced ? "ADC 确认等待预览" : "重新提取预览",
               next->keep_wiring ? "新提取（保留锁定接线）" : "新提取");
    if (strcmp(next->question, next->staged_question))
        task_write(&report, "题面已修改，采用前需要重新提取。\n\n");
    task_write(&report, "%s\n", next->notes);
    if (next->keep_wiring && next->wiring.error[0]) {
        task_write(&report, "\n无法保留锁定接线。%s\n取消勾选可查看新提取原案。\n", next->wiring.error);
        return next->wiring.error;
    }
    if (plan_error) task_write(&report, "%s\n\n", plan_error);
    compare_error = project_compare_combination(&before, proposal,
        ui.report_text + report.length, sizeof(ui.report_text) - report.length, changed);
    return compare_error ? compare_error : plan_error;
}

static void toggle_extraction_wiring(void) {
    ComboExtraction *next = &ui.extraction;
    const ComboRouteOptions options = {ui.locked_io, ui.locked_mir, 0, NULL};
    HWND keep = GetDlgItem(ui.w, ID_KEEP_EXTRACTION_WIRING);
    const char *error;
    if (!offer_extraction_wiring()) return;
    next->keep_wiring = SendMessageW(keep, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (next->keep_wiring)
        combo_routes_retain_locked(&ui.spec, &next->proposal, &next->trace, &options, &next->wiring);
    error = write_extraction_report(NULL);
    if (error && next->keep_wiring && !next->wiring.error[0]) {
        strcpy(next->wiring.error, error);
        write_extraction_report(NULL);
    }
    extraction_buttons();
    put(ui.report, ui.report_text);
    notice(error ? error : next->keep_wiring ? "核对差异后可采用并保留接线。" :
           "核对差异，再选择“采用新提取”或“取消预览”。", error != NULL);
}

static void parse_question(int force_preview) {
    ComboExtraction *next = &ui.extraction;
    const char *error;
    char question[COMBO_TEXT_CAP];
    int changed = 0;
    if (!read_text(ui.prompt, question, sizeof(question))) {
        notice("题面太长，请截取本题。", 1);
        return;
    }
    strcpy(next->question, question);
    strcpy(next->staged_question, question);
    next->pending = next->ready = next->complete = next->retained = next->parsed = next->keep_wiring = 0;
    next->forced = force_preview;
    error = combo_parse_traced(next->question, &next->proposal, next->notes, sizeof(next->notes),
                              &next->complete, &next->trace);
    if (error) {
        if (!next->notes[0]) strcpy(next->notes, error);
        if (ui.spec.rows || force_preview) {
            next->pending = 1;
            extraction_buttons();
        } else {
            clear_trace();
            ui.trace = next->trace;
            strcpy(ui.question, next->question);
            strcpy(ui.traced_question, next->question);
            strcpy(ui.parser_notes, next->notes);
            ui.traced = ui.pending = 1;
            mark_dirty();
        }
        put(ui.report, next->notes);
        notice(error, 1);
        return;
    }
    next->parsed = 1;
    strcpy(next->proposal.question, next->question);
    if (next->complete && !next->proposal.dac_sample_count && ui.spec.dac_sample_count &&
        !strcmp(ui.dac_table_question, next->question) && uses_dac_table(&next->proposal)) {
        next->proposal.dac_sample_count = ui.spec.dac_sample_count;
        memcpy(next->proposal.dac_samples, ui.spec.dac_samples, next->proposal.dac_sample_count);
        next->retained = 1;
    }
    if (ui.spec.rows || force_preview) {
        error = write_extraction_report(&changed);
        if (changed || error || force_preview) {
            next->pending = 1;
            next->ready = !force_preview || (next->complete && !error);
            extraction_buttons();
            put(ui.report, ui.report_text);
            if (error) notice(error, 1);
            else if (next->ready) notice("核对差异，再选择“采用新提取”或“取消预览”。", 0);
            else notice("预览有未明确的要求。修改题面后可重新提取。", 1);
            return;
        }
    }
    adopt_extraction(0);
}

static void confirm_extraction(void) {
    ComboExtraction *next = &ui.extraction;
    char current[COMBO_TEXT_CAP];
    if (!next->pending) {
        ui.pending = 0;
        notice("已确认当前提取结果。", 0);
        return;
    }
    if (next->keep_wiring ? !offer_extraction_wiring() || next->wiring.error[0] : !next->ready) return;
    if (!read_text(ui.prompt, current, sizeof(current)) || strcmp(current, next->question)) {
        if (next->keep_wiring) notice("题面已修改，请重新提取后核对锁定接线。", 1);
        else parse_question(next->forced);
        return;
    }
    adopt_extraction(1);
}

static int *hardware_field(int i) {
    if (i < 0 || i >= (int)(sizeof(hardware_names)/sizeof(hardware_names[0]))) return NULL;
    if (i < 4) return &ui.spec.io[i];
    if (i < 8) return &ui.spec.route[i-4];
    if (i == 8) return &ui.spec.adc_mode;
    if (i == 9) return &ui.spec.timer_first;
    if (i == 10) return &ui.spec.timer_last;
    if (i == 11) return &ui.spec.sram_offset;
    if (i == 12) return &ui.spec.sram_words;
    if (i == ADC_TIMEOUT_FIELD) return &ui.spec.adc_timeout_ms;
    return NULL;
}

static void show_hardware_text(void) {
    static const char *modes[] = {"节拍延时", "PA7 查询", "EOC 中断"};
    ComboPlan plan;
    ComboPlanIssue issue;
    const char *error;
    int i, at = 0;
    for (i = 0; i < (int)(sizeof(hardware_names)/sizeof(hardware_names[0])); i++)
        at += sprintf(ui.report_text+at, "%s = %d\n", hardware_names[i], *hardware_field(i));
    at += sprintf(ui.report_text+at, "DAC 样点表：%u 个样点。\n", ui.spec.dac_sample_count);
    at += sprintf(ui.report_text+at, "\nADC 方式：%s。中断 0 表示自动分配。\n",
                  ui.spec.adc_mode >= 0 && ui.spec.adc_mode <= 2 ? modes[ui.spec.adc_mode] : "无效");
    if (ui.spec.adc_timeout_ms)
        at += sprintf(ui.report_text+at, "ADC 超时使用内部 8254 基准拍。超时后需丢弃旧转换的完成信号才能重试。\n");
    error = combo_plan_ex(&ui.spec, &plan, &issue);
    if (error) {
        TaskWriter w;
        task_writer_init(&w, ui.report_text+at, sizeof(ui.report_text) - (size_t)at);
        task_write(&w, "%s\n", error);
        write_resource_issue(&w, &issue);
    }
    else {
        if (plan.tick_ms) at += sprintf(ui.report_text+at,
            "基础拍设为 %u ms，初值 %u，按板载时钟约 %.3f ms。\n",
            plan.tick_ms, plan.reload, plan.reload / 18.432);
        if (plan.adc_timeout_ticks)
            at += sprintf(ui.report_text+at, "ADC 超时计数为 %lu 拍，含启动相位保护。\n", plan.adc_timeout_ticks);
        sprintf(ui.report_text+at, "8255 控制字 %02XH。\nOUT0→MIR%d，EOC→MIR%d，KK1+→MIR%d，KK2+→MIR%d。MIR0 表示该路未使用。\n",
                (unsigned)plan.ppi, plan.wire.pit_irq, plan.wire.adc_irq,
                plan.wire.kk1_irq, plan.wire.kk2_irq);
    }
    put(ui.report, ui.report_text);
}

static void dac_editor_rate(ComboDacEditorRate *rate) {
    const ComboRule *rule, *trigger = NULL, *step = NULL;
    ComboSpec candidate;
    ComboPlan plan;
    int i;
    memset(rate, 0, sizeof(*rate));
    for (i = 0; i < ui.spec.rows; i++) {
        rule = &ui.spec.rule[i];
        if (!combo_group_member(rule->event)) trigger = rule;
        if (rule->action != CA_DAC_TABLE_STEP) continue;
        if (step || !trigger || trigger->logic != CL_SINGLE ||
            trigger->condition != CC_ALWAYS ||
            (trigger->event != CE_PERIOD && trigger->event != CE_RUN_PERIOD))
            return;
        step = trigger;
    }
    if (!step || step->event_arg < 1 || step->event_arg > 65535) return;
    rate->period_ms = (unsigned)step->event_arg;
    rate->running_only = step->event == CE_RUN_PERIOD;
    candidate = ui.spec;
    /* A draft with no table yet can still preview the existing PIT cadence. */
    if (!candidate.dac_sample_count) candidate.dac_sample_count = 1;
    if (!combo_plan(&candidate, &plan)) {
        rate->tick_ms = plan.tick_ms;
        rate->reload = plan.reload;
    }
}

static void edit_dac_table(void) {
    ComboDacEditorRate rate;
    unsigned count = ui.spec.dac_sample_count;
    unsigned char samples[COMBO_DAC_TABLE_LIMIT];
    int result;
    memcpy(samples, ui.spec.dac_samples, sizeof(samples));
    dac_editor_rate(&rate);
    result = combo_dac_editor_open(ui.w, module, ui.font, ui.mono, ui.spec.dac_samples,
                                   &ui.spec.dac_sample_count, &rate);
    if (result < 0) notice("无法打开 DAC 样点编辑器。", 1);
    if (result <= 0) return;
    if (ui.spec.dac_sample_count) strcpy(ui.dac_table_question, ui.question);
    else ui.dac_table_question[0] = 0;
    if (count == ui.spec.dac_sample_count && !memcmp(samples, ui.spec.dac_samples, count)) return;
    mark_dirty();
    show_hardware_text();
    notice(ui.spec.dac_sample_count ? "DAC 样点表已写入草稿。" : "已从草稿移除 DAC 样点表。", 0);
}

static void select_hardware(void) {
    const int field = theme_combo_order_value(ui.hw);
    int *v = hardware_field(field);
    if (v) put_number(ui.hw_value, *v);
    put(ui.note, field == ADC_TIMEOUT_FIELD ?
        "ADC 超时填 1～65535 毫秒，仅用于 PA7/EOC。填 0 使用原等待逻辑。" :
        "IOY 填 0～3，MIR 填 0（自动）、6 或 7。ADC 方式 0 延时、1 PA7、2 EOC。");
}

static void change_hardware(void) {
    int *f = hardware_field(theme_combo_order_value(ui.hw)), n;
    if (!f || !number(ui.hw_value, 0, &n)) { notice("请输入一个数值。", 1); return; }
    if (f == &ui.spec.adc_timeout_ms && (n < 0 || n > (int)COMBO_ADC_TIMEOUT_MAX_MS)) {
        notice("ADC 超时应为 0～65535 毫秒。", 1);
        return;
    }
    *f = n;
    mark_dirty();
    show_hardware_text();
    notice("硬件参数已写入草稿。生成前会检查共享端口和 MIR。", 0);
}

static int require_generated(void) {
    if (ui.extraction.pending) {
        notice("请先采用新提取或取消预览。", 1);
        return 0;
    }
    if (ui.ready) return 1;
    notice("先点“生成并检查”。", 1);
    return 0;
}

static const char *render_draft(const char *message) {
    AsmConfig cfg;
    const char *error;
    task_config(&ui.draft, &cfg);
    error = asm_build(&cfg, ui.source, sizeof(ui.source));
    if (error) {
        put(ui.report, error);
        notice(error, 1);
        return error;
    }
    asm_annotate(ui.source, sizeof(ui.source));
    ui.ready = 1;
    ui.model_ready = combo_model_init(&ui.model, &ui.spec) == NULL;
    EnableWindow(ui.apply, TRUE);
    put(ui.report, ui.source);
    notice(message, ui.merge_conflicts != 0 || ui.review_edits);
    return NULL;
}

static void build(void) {
    const char *error;
    ComboPlanIssue issue;
    if (ui.extraction.pending) {
        notice("请先采用新提取或取消预览。", 1);
        return;
    }
    mark_dirty();
    if (ui.pending) {
        notice("请回到规则页，补齐并确认从题面提取的规则。", 1);
        return;
    }
    strcpy(ui.spec.question, ui.question);
    error = combo_build_ex(&ui.spec, &ui.draft, &issue);
    if (!error) error = combo_workflow_merge(&ui.original, &ui.draft,
                                             &ui.merge_conflicts, &ui.review_edits);
    if (error) {
        report_plan_failure(error, &issue);
        notice(error, 1);
        return;
    }
    render_draft(ui.merge_conflicts ? "发现手改重叠。请先看工程差异，再决定是否应用。"
        : ui.review_edits ? "手改已合并。硬件参数有变动，请复查手写代码中的端口和数据范围。"
        : "已生成完整 8086 草稿，可预检或确认应用。");
}

static void open_configuration(void) {
    static const WCHAR filter[] = L"MicroASM (*.MASMSET)\0*.MASMSET\0All files (*.*)\0*.*\0";
    static Project loaded;
    WCHAR path[MAX_PATH] = {0}, caption[45], prompt[105];
    const char *error;
    if (ui.imported) {
        utf8("回读的手改仍在当前工作台草稿中。确定打开另一份配置吗？", prompt, 105);
        if (MessageBoxW(ui.w, prompt, L"ASM_GUI", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
            return;
    }
    utf8("打开实验配置", caption, 45);
    if (!ui.dialog(ui.w, path, filter, L"MASMSET", caption, 1)) return;
    error = project_load(path, &loaded);
    if (error) { notice(error, 1); return; }
    mark_dirty();
    ui.original = loaded;
    ui.draft = loaded;
    if (!loaded.combo.active) {
        ui.result = 1;
        DestroyWindow(ui.w);
        return;
    }
    ui.spec = loaded.combo;
    strcpy(ui.question, loaded.combo.question);
    strcpy(ui.dac_table_question, loaded.combo.dac_sample_count ? ui.question : "");
    restore_trace();
    ui.selected = 0;
    ui.profile_index = -1;
    ui.pending = ui.imported = 0;
    if (ui.prompt) put(ui.prompt, ui.question);
    set_pick(ui.view, TEST);
    change_page(TEST);
    render_draft("已打开组合配置，可查看保存的 ASM 或修改后重新生成。");
}

static void import_edits(void) {
    static const WCHAR filter[] = L"Assembly (*.ASM)\0*.ASM\0";
    WCHAR path[MAX_PATH] = {0}, caption[50];
    char *source = NULL;
    const char *error;
    if (!ui.original.combo.active) {
        notice("请先打开与所导出 ASM 对应的组合配置。", 1);
        return;
    }
    utf8("回读 Notepad++ 修改后的 ASM", caption, 50);
    if (!ui.dialog(ui.w, path, filter, L"ASM", caption, 1)) return;
    error = workbench_read_asm(path, &source);
    if (!error) error = project_import_edits(source, &ui.original);
    free(source);
    if (error) { notice(error, 1); return; }
    ui.imported = 1;
    set_pick(ui.view, TEST);
    change_page(TEST);
    if (ui.page != TEST) return;
    build();
    if (ui.ready && !ui.merge_conflicts && !ui.review_edits)
        notice("手改 ASM 已回读到草稿。可汇编预检，或修改规则后重新生成。", 0);
}

static void wire_report(void) {
    AsmConfig cfg;
    const char *error;
    if (!ui.ready) {
        ComboPlan plan;
        ComboPlanIssue issue;
        if (combo_plan_ex(&ui.spec, &plan, &issue) && issue.count) {
            ui.adc_policy = 0;
            set_pick(ui.view, ROUTES);
            change_page(ROUTES);
            if (ui.page == ROUTES) search_routes(1);
            return;
        }
    }
    if (!require_generated()) return;
    task_config(&ui.draft, &cfg);
    error = wire_build(&cfg, &ui.draft.wire, ui.report_text, sizeof(ui.report_text));
    put(ui.report, error ? error : ui.report_text);
}

static void acceptance_report(void) {
    const char *error;
    if (!require_generated()) return;
    error = combo_accept(&ui.spec, &ui.draft, ui.report_text, sizeof(ui.report_text));
    put(ui.report, error ? error : ui.report_text);
}

static void preflight(void) {
    static const WCHAR filter[] = L"UASM or JWasm (*.EXE)\0*.EXE\0";
    WCHAR path[MAX_PATH] = {0}, title[65];
    const char *error;
    if (!require_generated()) return;
    if (!ui.assembler[0]) {
        utf8("选择本地 UASM 或 JWasm", title, 65);
        if (!ui.dialog(ui.w, path, filter, L"EXE", title, 1)) return;
        lstrcpynW(ui.assembler, path, MAX_PATH);
    }
    notice("正在汇编预检。", 0);
    UpdateWindow(ui.footer);
    error = offline_assemble(ui.assembler, ui.source, ui.report_text, sizeof(ui.report_text));
    put(ui.report, error ? error : ui.report_text);
    if (error) ui.assembler[0] = 0;
    notice(error ? error : "汇编预检结束，详见输出。", error != NULL);
}

static void model(int reset) {
    int action, n;
    const char *error;
    if (!require_generated()) return;
    if (reset) {
        error = combo_model_init(&ui.model, &ui.spec);
        ui.model_ready = error == NULL;
    } else {
        int key_input;
        action = theme_combo_order_value(ui.model_input);
        key_input = action == COMBO_INPUT_KEY || action == COMBO_INPUT_KEY_DOWN || action == COMBO_INPUT_KEY_UP;
        if (!ui.model_ready || !number(ui.model_value, key_input, &n) || n < 0) {
            notice("请输入适用的非负数值，按键支持 A～F。", 1);
            return;
        }
        error = combo_model_input(&ui.model, action, (unsigned)n);
    }
    if (error) { notice(error, 1); return; }
    error = combo_model_report(&ui.model, ui.report_text, sizeof(ui.report_text));
    put(ui.report, error ? error : ui.report_text);
    notice(error ? error : "输出为规则模型推演，端口与节拍以实机验收为准。", error != NULL);
}

static void copy_text(HWND edit, const char *message) {
    int n = GetWindowTextLengthW(edit);
    HGLOBAL buffer = GlobalAlloc(GMEM_MOVEABLE, ((size_t)n + 1)*sizeof(WCHAR));
    WCHAR *text;
    if (!buffer) { notice("剪贴板内容未能分配。", 1); return; }
    text = (WCHAR *)GlobalLock(buffer);
    if (!text) { GlobalFree(buffer); return; }
    GetWindowTextW(edit, text, n + 1);
    GlobalUnlock(buffer);
    if (!OpenClipboard(ui.w)) { GlobalFree(buffer); notice("剪贴板正在使用。", 1); return; }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, buffer)) {
        GlobalFree(buffer);
        notice("复制未完成。", 1);
    } else notice(message, 0);
    CloseClipboard();
}

static void copy_report(void) { copy_text(ui.report, "已复制报告。"); }

static void review_rules(void) {
    const char *error = combo_review(&ui.spec, ui.report_text, sizeof(ui.report_text));
    if (error) {
        ComboPlan plan;
        ComboPlanIssue issue;
        const char *plan_error = combo_plan_ex(&ui.spec, &plan, &issue);
        report_plan_failure(plan_error ? plan_error : error, &issue);
    } else put(ui.report, ui.report_text);
    notice(error ? error : "检查结果展示可触发性及同一事件的覆盖关系。", error != NULL);
}

static void show_changes(void) {
    const char *error;
    if (!require_generated()) return;
    error = project_compare(&ui.original, &ui.draft, ui.report_text, sizeof(ui.report_text));
    put(ui.report, error ? error : ui.report_text);
    if (!error && ui.merge_conflicts)
        notice("有重叠的手改。差异中的新稿采用重新生成的冲突区。", 1);
    else if (!error && ui.review_edits)
        notice("硬件参数已变动，请复查手写代码的端口和数据范围。", 1);
}

static void locate_rule(int hook) {
    const char *p, *at;
    char anchor[40], line_text[80];
    int line = 1, extra = 0, offset;
    if (!require_generated()) return;
    if (ui.selected < 0) { notice("先在规则页选中一条规则。", 1); return; }
    if (hook) {
        if (ui.spec.rule[ui.selected].action != CA_USER_CALL) {
            notice("请先选择调用手写子程序的规则。", 1);
            return;
        }
        sprintf(anchor, "\nC_USER_%d PROC NEAR", ui.spec.rule[ui.selected].arg);
    } else sprintf(anchor, "\nC_RULE_%d:", ui.selected+1);
    at = strstr(ui.source, anchor);
    if (!at) { notice("当前草稿中未找到规则入口。", 1); return; }
    at++;
    for (p = ui.source; p < at; p++) if (*p == '\n') {
        line++;
        if (p == ui.source || p[-1] != '\r') extra++;
    }
    offset = MultiByteToWideChar(CP_UTF8, 0, ui.source, (int)(at-ui.source), NULL, 0) + extra;
    put(ui.report, ui.source);
    SetFocus(ui.report);
    SendMessageW(ui.report, EM_SETSEL, offset, offset + strlen(anchor)-1);
    SendMessageW(ui.report, EM_SCROLLCARET, 0, 0);
    sprintf(line_text, "%s位于 ASM 第 %d 行。", hook ? "手写子程序" : "所选规则", line);
    notice(line_text, 0);
}

static void apply(void) {
    WCHAR body[220];
    char message[500];
    if (!require_generated()) return;
    if (ui.merge_conflicts) {
        sprintf(message, "这些编辑区有手改冲突：%s%s%s。当前预览采用新生成的冲突区。确定应用这份草稿吗？",
                ui.merge_conflicts & 1u ? " MAIN" : "", ui.merge_conflicts & 2u ? " DATA" : "",
                ui.merge_conflicts & 4u ? " INIT" : "");
        utf8(message, body, 220);
        if (MessageBoxW(ui.w, body, L"ASM_GUI", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    }
    if (ui.review_edits) {
        utf8("配线或数据范围已变动，请复查手写段用到的 IOY、MIR、端口和地址。确认应用这份草稿吗？",
             body, 220);
        if (MessageBoxW(ui.w, body, L"ASM_GUI", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    }
    ui.result = 1;
    DestroyWindow(ui.w);
}

static void new_report(void) {
    ui.report = control(L"EDIT", "", ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL | WS_TABSTOP,
                        WS_EX_CLIENTEDGE, 545, 18, 120, 10, 10, 1);
    SendMessageW(ui.report, WM_SETFONT, (WPARAM)ui.mono, TRUE);
    SendMessageW(ui.report, EM_LIMITTEXT, LARGE, 0);
    SendMessageW(ui.report, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(7, 7));
}

static void rule_page(void) {
    int n;
    label("组合示例", 18, 55, 86);
    ui.profile = pick(502, 104, 51, 213);
    ordered_options(ui.profile, OPTION_ORDER(workbench_profiles), combo_profile_count() + 1,
                    workbench_profile_name, NULL);
    SendMessageW(ui.profile, CB_SETDROPPEDWIDTH, 320, 0);
    theme_combo_order_select(ui.profile, ui.profile_index);
    button("载入示例", 520, 328, 49, 98, 1);
    button("提取题面", 521, 434, 49, 103, 0);
    button("确认提取", 522, 545, 49, 103, 0);
    button("取消预览", ID_CANCEL_EXTRACTION, 656, 49, 90, 0);
    ui.prompt = control(L"EDIT", "", ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP | ES_WANTRETURN,
                        WS_EX_CLIENTEDGE, 503, 18, 86, 700, 67, 1);
    SendMessageW(ui.prompt, EM_LIMITTEXT, COMBO_TEXT_CAP-1, 0);
    put(ui.prompt, ui.extraction.pending ? ui.extraction.staged_question : ui.question);
    check_box("保留锁定接线", ID_KEEP_EXTRACTION_WIRING, 598, 86, 132, 0);
    extraction_buttons();
    label("事件", 18, 163, 100);
    label("参数", 180, 163, 95);
    label("条件 A", 288, 163, 100);
    label("比较值", 453, 163, 64);
    label("动作", 529, 163, 95);
    label("动作值", 687, 163, 62);
    ui.fields[0] = pick(504, 18, 185, 150);
    SendMessageW(ui.fields[0], CB_SETDROPPEDWIDTH, 236, 0);
    ui.fields[1] = value(505, 178, 184, 97);
    ui.fields[2] = pick(506, 288, 185, 148);
    ui.fields[3] = value(507, 449, 184, 64);
    ui.fields[4] = pick(508, 528, 185, 144);
    ui.fields[5] = value(509, 687, 184, 57);
    ordered_options(ui.fields[0], OPTION_ORDER(workbench_events), CE_COUNT, combo_event_name, NULL);
    ordered_options(ui.fields[2], OPTION_ORDER(workbench_conditions), CC_COUNT, combo_condition_name, NULL);
    ordered_options(ui.fields[4], OPTION_ORDER(workbench_actions), CA_COUNT, combo_action_name, NULL);
    SendMessageW(ui.fields[4], CB_SETDROPPEDWIDTH, 300, 0);
    control(L"STATIC", "条件关系", 0, 0, 0, 18, 212, 125, 18, 1);
    control(L"STATIC", "条件 B", 0, 0, 0, 158, 212, 148, 18, 1);
    control(L"STATIC", "比较值", 0, 0, 0, 319, 212, 65, 18, 1);
    control(L"STATIC", "条件 C", 0, 0, 0, 395, 212, 148, 18, 1);
    control(L"STATIC", "比较值", 0, 0, 0, 555, 212, 67, 18, 1);
    control(L"STATIC", "附加参数", 0, 0, 0, 635, 212, 104, 18, 1);
    ui.fields[7] = pick(515, 18, 231, 128);
    ui.fields[8] = pick(516, 158, 231, 148);
    ui.fields[9] = value(517, 319, 230, 65);
    ui.fields[10] = pick(567, 395, 231, 148);
    ui.fields[11] = value(568, 555, 230, 67);
    ui.fields[6] = value(510, 635, 230, 104);
    for (n = 0; n < CL_COUNT; n++) option(ui.fields[7], combo_logic_name(n), CB_ADDSTRING);
    ordered_options(ui.fields[8], OPTION_ORDER(workbench_conditions), CC_COUNT, combo_condition_name, NULL);
    ordered_options(ui.fields[10], OPTION_ORDER(workbench_conditions), CC_COUNT, combo_condition_name, NULL);
    SendMessageW(ui.fields[7], CB_SETDROPPEDWIDTH, 210, 0);
    SendMessageW(ui.fields[2], CB_SETDROPPEDWIDTH, 242, 0);
    SendMessageW(ui.fields[8], CB_SETDROPPEDWIDTH, 242, 0);
    SendMessageW(ui.fields[10], CB_SETDROPPEDWIDTH, 242, 0);
    button("添加规则", 524, 18, 261, 90, 1);
    button("替换所选", 525, 118, 261, 90, 0);
    button("删除所选", 526, 218, 261, 90, 0);
    button("复制所选", 527, 318, 261, 90, 0);
    button("上移", 528, 418, 261, 56, 0);
    button("下移", 529, 484, 261, 56, 0);
    button("接续动作", 551, 550, 261, 90, 0);
    button("添加否则", 591, 650, 261, 92, 0);
    ui.list = control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP | WS_VSCROLL |
                      WS_HSCROLL, WS_EX_CLIENTEDGE, 501, 18, 285, 700, 170, 1);
    SendMessageW(ui.list, LB_SETHORIZONTALEXTENT, 2200, 0);
    new_report();
    rows(ui.selected);
    if (ui.extraction.pending) {
        write_extraction_report(NULL);
        put(ui.report, ui.report_text);
    } else put(ui.report, ui.parser_notes[0] ? ui.parser_notes :
        "可载入示例，或粘贴题面后提取并确认规则。\n"
        "要添加有条件的后续分支，请把事件选为“否则若”，填写条件和动作后点“添加规则”。\n"
        "选择带条件的主规则并填写动作，点“添加否则”。选择分支中的任一行可接续动作。\n"
        "普通周期从程序启动起计，运行态周期只累计计时运行中的节拍。");
}

static void hardware_page(void) {
    ui.hw = pick(511, 18, 58, 254);
    ordered_options(ui.hw, OPTION_ORDER(workbench_hardware),
                    sizeof(hardware_names) / sizeof(hardware_names[0]), workbench_hardware_name, NULL);
    theme_combo_order_select(ui.hw, 0);
    ui.hw_value = value(512, 287, 57, 118);
    button("确认硬件字段", 523, 423, 55, 140, 1);
    button("编辑 DAC 样点", 590, 575, 55, 151, 0);
    new_report();
    select_hardware();
    show_hardware_text();
}

static void test_page(void) {
    button("生成并检查", 530, 18, 51, 113, 1);
    button("接线", 531, 143, 51, 68, 0);
    button("验收", 532, 223, 51, 68, 0);
    button("汇编预检", 533, 303, 51, 103, 0);
    button("工程差异", 538, 418, 51, 107, 0);
    button("定位规则", 539, 537, 51, 103, 0);
    button("复制", 536, 652, 51, 74, 0);
    ui.model_input = pick(513, 18, 95, 131);
    ordered_options(ui.model_input, OPTION_ORDER(workbench_inputs), COMBO_INPUT_KEY_UP + 1,
                    workbench_input_name, NULL);
    SendMessageW(ui.model_input, CB_SETDROPPEDWIDTH, 164, 0);
    theme_combo_order_select(ui.model_input, COMBO_INPUT_TICK);
    ui.model_value = value(514, 162, 94, 69);
    put_number(ui.model_value, 1);
    button("推演输入", 534, 244, 92, 104, 0);
    button("重置模型", 535, 361, 92, 104, 0);
    button("巡检规则", 540, 479, 92, 104, 0);
    button("定位冲突来源", ID_FIND_ORIGIN, 595, 92, 149, 0);
    new_report();
    if (ui.ready) put(ui.report, ui.source);
    else put(ui.report, "生成前先检查规则和硬件。成功后可查看实际 ASM、配线和规则模型。");
    put(ui.note, "按住或松开时填键码 0～F。松开全部按键填 FFH。其余输入按相应数值填写。");
}

static void write_span(TaskWriter *w, const char *label_text, ComboSourceSpan span) {
    if (span.begin >= span.end || span.end > strlen(ui.question)) return;
    task_write(w, "  %s「%.*s」\n", label_text, (int)(span.end - span.begin), ui.question + span.begin);
}

static void write_claim_origin(TaskWriter *w, const ComboResourceClaim *claim, int traced) {
    int row = claim->row;
    int i;
    if (row >= 0 && row < ui.spec.rows) {
        const ComboRuleSource *source = &ui.trace.rule[row];
        ComboSourceSpan span = claim->part == COMBO_CLAIM_EVENT ? source->event :
            claim->part == COMBO_CLAIM_CONDITION ? source->condition : source->action;
        task_write(w, "- 第 %d 条规则 · %s\n", row + 1, combo_claim_use_name(claim->use));
        if (traced && span.begin < span.end)
            write_span(w, ui.changed_row[row] ? "原文（规则已调整） " : "规则原文 ", span);
        else if (traced && source->action.begin < source->action.end)
            write_span(w, "关联原文 ", source->action);
    } else task_write(w, "- %s\n", combo_claim_use_name(claim->use));
    for (i = 0; i < 2; i++) {
        const ComboSettingRef *setting = &claim->setting[i];
        const ComboSettingSource *source;
        if (setting->kind <= COMBO_SETTING_NONE || setting->kind >= COMBO_SETTING_COUNT) continue;
        source = &ui.trace.setting[setting->kind];
        task_write(w, "  当前设置 %s = %d\n", combo_setting_name(setting->kind), setting->value);
        if (traced && source->source.begin < source->source.end) {
            if (source->value == setting->value) write_span(w, "设置原文 ", source->source);
            else task_write(w, "  该设置已与题面不同。\n");
        }
    }
}

static void write_resource_issue(TaskWriter *w, const ComboPlanIssue *issue) {
    static const char *const names[] = {
        "", "8255 PA", "8255 PA7", "8255 PB", "8254 计数器 0", "8254 CLK0"
    };
    unsigned i;
    int traced = ui.traced && !strcmp(ui.question, ui.traced_question);
    if (!issue->count) return;
    task_write(w, "\n资源争用 · ");
    if (issue->resource == COMBO_RES_IOY) task_write(w, "IOY%d\n", issue->index);
    else if (issue->resource == COMBO_RES_MIR) {
        if (issue->index) task_write(w, "MIR%d\n", issue->index);
        else task_write(w, "MIR6 与 MIR7\n");
    } else task_write(w, "%s\n", names[issue->resource]);
    for (i = 0; i < issue->count; ++i) write_claim_origin(w, &issue->claim[i], traced);
}

static void report_plan_failure(const char *error, const ComboPlanIssue *issue) {
    TaskWriter w;
    if (!issue->count) {
        put(ui.report, error);
        return;
    }
    task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
    task_write(&w, "%s\n", error);
    write_resource_issue(&w, issue);
    if (ui.page == TEST)
        task_write(&w, "\n点“接线”查看保留原规则与 ADC 方式的候选及受限原因。\n");
    put(ui.report, w.ok ? ui.report_text : error);
}

static int has_manual_body(int hook) {
    char marker[60];
    const char *p, *end;
    if (!ui.ready) return 0;
    sprintf(marker, "\nC_USER_%d PROC NEAR", hook);
    p = strstr(ui.draft.code[0], marker);
    if (!p) return 0;
    sprintf(marker, "\n    %s %d", COMBO_HOOK_BEGIN, hook);
    p = strstr(p, marker);
    if (!p) return 0;
    p = strchr(p+1, '\n');
    if (!p) return 0;
    sprintf(marker, "\n    %s %d", COMBO_HOOK_END, hook);
    end = strstr(p, marker);
    if (!end) return 0;
    while (++p < end) {
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') continue;
        if (*p != ';') return 1;
        p = strchr(p, '\n');
        if (!p) break;
    }
    return 0;
}

static int mapped_clause(int i) {
    return ui.trace.rule[i].action.end > ui.trace.rule[i].action.begin;
}

static void write_clause(TaskWriter *w, int i, int traced) {
    const ComboRule *row = &ui.spec.rule[i];
    const ComboRuleSource *origin = &ui.trace.rule[i];
    task_write(w, "第 %d 条 · %s → %s\n", i + 1, combo_event_name(row->event), combo_action_name(row->action));
    if (row->event == CE_ELSE_IF) {
        char guard[400];
        guard_text(guard, row);
        task_write(w, "继承第 %d 条的事件。当前分支条件 %s。\n", group_leader(i) + 1, guard);
    }
    if (row->action == CA_SRAM_CAPTURE_FIELDS || row->action == CA_SRAM_READ_FIELDS) {
        task_write(w, "  ");
        if (row->action == CA_SRAM_READ_FIELDS) combo_sram_group_read_describe(row->arg, row->extra, w);
        else combo_sram_capture_describe(row->arg, row->extra, w);
        task_write(w, "\n");
    }
    if (traced && mapped_clause(i)) {
        task_write(w, "%s\n", ui.changed_row[i] ? "已调整规则，请复核原句"
            : ui.pending ? "已提取，待确认" : "已对应题面");
        write_span(w, "事件 ", origin->event);
        write_span(w, "条件 ", origin->condition);
        write_span(w, "动作 ", origin->action);
    } else task_write(w, "手工规则，可结合原句核对。\n");
    if (row->action == CA_USER_CALL) {
        task_write(w, "  C_USER_%d · %s\n", row->arg, has_manual_body(row->arg)
            ? "已填手写指令，需测试预期现象" : "待补手写指令");
    }
    if (ui.ready) task_write(w, "  ASM 入口 C_RULE_%d\n", i + 1);
    task_write(w, "\n");
}

static void normalize_search(WCHAR *text) {
    WCHAR *start = text, *end = text;
    while (*start) {
        WCHAR c = *start++;
        if (c >= 0xFF01 && c <= 0xFF5E) c = (WCHAR)(c - 0xFEE0);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0x3000 || c == 0xA0) continue;
        if (c >= 'a' && c <= 'z') c = (WCHAR)(c - 'a' + 'A');
        *end++ = c;
    }
    *end = 0;
}

static int search_row_number(const WCHAR *query, int *row) {
    int number = 0;
    if (*query == '#' || *query == 0x7B2C) ++query;
    if (*query < '0' || *query > '9') return 0;
    while (*query >= '0' && *query <= '9') {
        if (number <= COMBO_LIMIT) number = number * 10 + *query - '0';
        ++query;
    }
    if (*query == 0x6761 || *query == 0x884C) ++query;
    if (*query && wcscmp(query, L"\x89C4\x5219")) return 0;
    *row = number - 1;
    return 1;
}

static int search_text_contains(const char *text, int bytes, const WCHAR *query) {
    WCHAR wide[COMBO_TEXT_CAP];
    const int size = MultiByteToWideChar(CP_UTF8, 0, text, bytes, wide, COMBO_TEXT_CAP-1);
    if (!size) return 0;
    wide[size] = 0;
    normalize_search(wide);
    return wcsstr(wide, query) != NULL;
}

static int search_span_contains(ComboSourceSpan span, size_t length, const WCHAR *query) {
    return span.begin < span.end && span.end <= length &&
           search_text_contains(ui.question + span.begin, (int)(span.end - span.begin), query);
}

static int rule_matches(int index, const WCHAR *query, size_t source_length) {
    const ComboRule *row = &ui.spec.rule[index];
    const ComboRuleSource *source = &ui.trace.rule[index];
    if (search_text_contains(combo_action_name(row->action), -1, query) ||
        search_text_contains(combo_event_name(row->event), -1, query) ||
        (combo_group_member(row->event) &&
         search_text_contains(combo_event_name(ui.spec.rule[group_leader(index)].event), -1, query))) return 1;
    if (row->event == CE_ELSE_IF) {
        char guard[400];
        guard_text(guard, row);
        if (search_text_contains(guard, -1, query)) return 1;
    }
    return search_span_contains(source->event, source_length, query) ||
           search_span_contains(source->condition, source_length, query) ||
           search_span_contains(source->action, source_length, query);
}

static int search_selection(void) {
    LRESULT selected = SendMessageW(ui.search_results, LB_GETCURSEL, 0, 0), row;
    if (selected == LB_ERR) return -1;
    row = SendMessageW(ui.search_results, LB_GETITEMDATA, (WPARAM)selected, 0);
    return row >= 0 && row < ui.spec.rows && row < COMBO_LIMIT ? (int)row : -1;
}

static void show_search_selection(void) {
    int row = search_selection(), leader, end;
    TaskWriter writer;
    EnableWindow(GetDlgItem(ui.w, ID_JUMP_RULE), row >= 0);
    EnableWindow(GetDlgItem(ui.w, ID_JUMP_GROUP), row >= 0);
    if (row < 0) {
        put(ui.report, ui.spec.rows ? "没有匹配的规则。" : "当前规则表为空。");
        return;
    }
    leader = group_leader(row);
    end = combo_group_end(&ui.spec, leader, NULL);
    task_writer_init(&writer, ui.report_text, sizeof(ui.report_text));
    if (end > leader + 1) task_write(&writer, "动作组 · 第 %d～%d 条\n\n", leader + 1, end);
    write_clause(&writer, row, ui.traced && !strcmp(ui.question, ui.traced_question));
    put(ui.report, ui.report_text);
}

static void add_search_result(int index, const char *origin) {
    const ComboRule *row = &ui.spec.rule[index];
    char line[480], arg[32];
    WCHAR wide[480];
    LRESULT entry;
    TaskWriter writer;
    task_writer_init(&writer, line, sizeof(line));
    if (combo_group_member(row->event))
        task_write(&writer, "%02d  %s（组首 %02d）", index + 1, combo_event_name(row->event), group_leader(index) + 1);
    else {
        event_text(arg, row->event, row->event_arg);
        task_write(&writer, "%02d  %s(%s)", index + 1, combo_event_name(row->event), arg);
    }
    task_write(&writer, " → %s", combo_action_name(row->action));
    if (origin) task_write(&writer, " · %s", origin);
    utf8(line, wide, 480);
    entry = SendMessageW(ui.search_results, LB_ADDSTRING, 0, (LPARAM)wide);
    if (entry >= 0) SendMessageW(ui.search_results, LB_SETITEMDATA, (WPARAM)entry, (LPARAM)index);
}

static void select_first_result(void) {
    SendMessageW(ui.search_results, LB_SETCURSEL, 0, 0);
    show_search_selection();
}

static void search_rules(void) {
    WCHAR query[RULE_SEARCH_CAP];
    const size_t source_length = ui.traced && !strcmp(ui.question, ui.traced_question) ? strlen(ui.question) : 0u;
    int i, row = -1, numeric;
    if (!ui.search_results || !ui.report) return;
    GetWindowTextW(ui.search_text, ui.search_query, RULE_SEARCH_CAP);
    lstrcpynW(query, ui.search_query, RULE_SEARCH_CAP);
    normalize_search(query);
    numeric = search_row_number(query, &row);
    SendMessageW(ui.search_results, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < ui.spec.rows && i < COMBO_LIMIT; ++i) {
        if (numeric ? i == row : (!*query || rule_matches(i, query, source_length)))
            add_search_result(i, NULL);
    }
    put(ui.note, "输入原规则编号、事件名、动作名或题面片段。定位整组会选中组首。");
    select_first_result();
}

static void rule_search_page(void) {
    label("搜索", 18, 58, 58);
    ui.search_text = control(L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                             ID_SEARCH_TEXT, 82, 55, 285, 28, 1);
    SendMessageW(ui.search_text, EM_LIMITTEXT, RULE_SEARCH_CAP-1, 0);
    button("定位规则", ID_JUMP_RULE, 382, 55, 107, 1);
    button("定位整组", ID_JUMP_GROUP, 502, 55, 107, 0);
    button("清空", ID_SEARCH_CLEAR, 622, 55, 104, 0);
    ui.search_results = control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP |
        WS_VSCROLL | WS_HSCROLL, WS_EX_CLIENTEDGE, ID_SEARCH_RESULTS, 18, 119, 700, 170, 1);
    SendMessageW(ui.search_results, LB_SETHORIZONTALEXTENT, 1000, 0);
    SetWindowTextW(ui.search_text, ui.search_query);
    new_report();
    search_rules();
}

static void open_rule_search(void) {
    set_pick(ui.view, RULE_SEARCH);
    change_page(RULE_SEARCH);
    if (ui.page == RULE_SEARCH) SetFocus(ui.search_text);
}

static void open_resource_origins(void) {
    ComboPlan plan;
    ComboPlanIssue issue;
    int seen[COMBO_LIMIT] = {0}, rows = 0;
    unsigned i;
    const char *error = combo_plan_ex(&ui.spec, &plan, &issue);
    if (!error) { notice("当前规则没有可定位的资源冲突。", 0); return; }
    for (i = 0; i < issue.count && i < sizeof(issue.claim) / sizeof(issue.claim[0]); ++i) {
        const int row = issue.claim[i].row;
        if (row >= 0 && row < ui.spec.rows && row < COMBO_LIMIT) ++rows;
    }
    if (rows) {
        open_rule_search();
        if (ui.page != RULE_SEARCH) return;
        SendMessageW(ui.search_results, LB_RESETCONTENT, 0, 0);
        for (i = 0; i < issue.count && i < sizeof(issue.claim) / sizeof(issue.claim[0]); ++i) {
            const ComboResourceClaim *claim = &issue.claim[i];
            if (claim->row < 0 || claim->row >= ui.spec.rows || claim->row >= COMBO_LIMIT || seen[claim->row]) continue;
            seen[claim->row] = 1;
            add_search_result(claim->row, combo_claim_use_name(claim->use));
        }
        select_first_result();
        put(ui.note, "已列出当前资源冲突的来源规则。输入新内容可恢复普通搜索。");
        SetFocus(ui.search_results);
    } else notice("冲突详情没有关联的规则行。", 1);
    report_plan_failure(error, &issue);
}

static void jump_to_rule(int whole_group) {
    const int row = search_selection();
    int selected, end;
    char status[128];
    if (row < 0) return;
    selected = whole_group ? group_leader(row) : row;
    end = whole_group ? combo_group_end(&ui.spec, selected, NULL) : selected + 1;
    ui.selected = selected;
    set_pick(ui.view, RULES);
    change_page(RULES);
    SetFocus(ui.list);
    if (whole_group && end > selected + 1)
        sprintf(status, "已定位第 %d～%d 条的组首。移动或复制会操作整组。", selected + 1, end);
    else sprintf(status, "已定位第 %d 条规则。", selected + 1);
    notice(status, 0);
}

#include "comboreusegui.inc"

static void write_bindings(TaskWriter *w) {
    const ComboNames *names = &ui.trace.names;
    unsigned i;
    if (!names->count) return;
    task_write(w, "题面中的名称\n");
    for (i = 0; i < names->count; ++i) {
        const ComboNameBinding *binding = &names->binding[i];
        char target[COMBO_NAME_TARGET_CAP], conflict[COMBO_NAME_TARGET_CAP];
        if (!combo_name_target_text(binding->kind, binding->target, target)) continue;
        task_write(w, "  「%s」 · %s %s",
                   binding->name, combo_name_kind_label(binding->kind), target);
        if (binding->ambiguous &&
            combo_name_target_text(binding->kind, binding->conflicting_target, conflict)) {
            task_write(w, " 与 %s 指向冲突\n", conflict);
            write_span(w, "定义 ", binding->source);
            write_span(w, "冲突定义 ", binding->conflict);
        } else {
            task_write(w, "\n");
            write_span(w, "定义 ", binding->source);
        }
    }
    task_write(w, "\n");
}

static void clause_report(void) {
    TaskWriter w;
    ComboPlan plan;
    ComboPlanIssue issue;
    const char *error;
    int i, mapped = 0, adjusted = 0;
    int traced = ui.traced && !strcmp(ui.question, ui.traced_question);
    unsigned j;
    task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
    task_write(&w, "题面核对\n\n");
    if (!ui.question[0]) task_write(&w, "当前工程从示例或手工规则开始。可在规则页粘贴题面并提取。\n\n");
    else if (!traced) task_write(&w, "题面待重新提取。\n\n%s\n\n", ui.question);
    if (traced) {
        for (i = 0; i < ui.spec.rows; ++i) {
            if (!mapped_clause(i)) continue;
            if (ui.changed_row[i]) adjusted++;
            else mapped++;
        }
        task_write(&w, "对应原文 %d 条，调整过 %d 条，手工规则 %d 条，待核对片段 %u 段。\n\n",
            mapped, adjusted, ui.spec.rows-mapped-adjusted, ui.trace.pending_count+ui.trace.pending_omitted);
    }
    if (traced) write_bindings(&w);
    if (ui.spec.rows && (error = combo_plan_ex(&ui.spec, &plan, &issue)) != NULL) {
        task_write(&w, "规则或硬件待检查\n  %s\n", error);
        write_resource_issue(&w, &issue);
        task_write(&w, "\n");
    }
    if (ui.clause_all) {
        for (i = 0; i < ui.spec.rows; ++i) write_clause(&w, i, traced);
    } else if (ui.selected >= 0 && ui.selected < ui.spec.rows) {
        write_clause(&w, ui.selected, traced);
    }
    if (traced) {
        if (ui.trace.pending_count || ui.trace.pending_omitted) {
            task_write(&w, "待核对的原文\n");
            for (j = 0; j < ui.trace.pending_count; j++) write_span(&w, "", ui.trace.pending[j]);
            if (ui.trace.pending_omitted)
                task_write(&w, "  另有 %u 个片段，可回规则页查看提取提示。\n", ui.trace.pending_omitted);
            task_write(&w, "\n");
        }
        if (ui.trace.hardware_count || ui.trace.hardware_omitted) {
            task_write(&w, "已提取的硬件原文，请核对当前设置\n");
            for (j = 0; j < ui.trace.hardware_count; j++) write_span(&w, "", ui.trace.hardware[j]);
            if (ui.trace.hardware_omitted) task_write(&w, "  另有 %u 个片段。\n", ui.trace.hardware_omitted);
            task_write(&w, "\n");
        }
    }
    put(ui.report, w.ok ? ui.report_text : "核对报告超出容量。");
}

static void clauses_page(void) {
    int i;
    char text[128];
    ui.clause_rules = pick(542, 18, 52, 305);
    for (i = 0; i < ui.spec.rows; i++) {
        sprintf(text, "第 %d 条 · %s", i+1, combo_action_name(ui.spec.rule[i].action));
        option(ui.clause_rules, text, CB_ADDSTRING);
    }
    if (ui.selected >= ui.spec.rows) ui.selected = ui.spec.rows-1;
    set_pick(ui.clause_rules, ui.selected);
    button("定位规则", 539, 335, 51, 98, 0);
    button("定位手写段", 544, 445, 51, 111, 0);
    button("复制", 536, 568, 51, 75, 0);
    button("全部题意", 589, 655, 51, 89, 0);
    put(ui.note, "选规则核对原句。生成后可定位到对应汇编，测试页可查看验收现象。");
    new_report();
    clause_report();
}

static const char *block_text_default(int kind) {
    if (kind == COMBO_BLOCK_KEYS) return COMBO_BLOCK_KEYS_DEFAULT;
    if (kind == COMBO_BLOCK_BAND_COUNTS) return COMBO_BLOCK_BAND_COUNTS_DEFAULT;
    return NULL;
}

static void append_block(void) {
    const ComboBlock *block = combo_block_info(ui.block_index);
    const char *error, *text = NULL;
    int old_rows = ui.spec.rows, i, values[COMBO_BLOCK_FIELDS] = {0};
    char status[180], input_text[100];
    if (!block) return;
    for (i = 0; i < block->fields; i++) {
        if (block_text_default(block->field[i].kind)) {
            if (!read_text(ui.block_values[i], input_text, sizeof(input_text))) {
                sprintf(status, "“%s”的参数过长。", block->field[i].name);
                notice(status, 1);
                return;
            }
            text = input_text;
            continue;
        }
        if (!number(ui.block_values[i], block->field[i].kind == COMBO_BLOCK_KEY, &values[i])) {
            sprintf(status, "请填写“%s”的有效数值。", block->field[i].name);
            notice(status, 1);
            return;
        }
    }
    error = combo_block_append_text(&ui.spec, ui.block_index, values, text);
    if (error) { notice(error, 1); return; }
    for (i = old_rows; i < ui.spec.rows; i++) {
        memset(&ui.trace.rule[i], 0, sizeof(ui.trace.rule[i]));
        ui.changed_row[i] = 0;
    }
    ui.selected = old_rows;
    mark_dirty();
    sprintf(status, "已添加 %d 条规则，当前共 %d 条。可到规则编辑页继续调整。", ui.spec.rows-old_rows, ui.spec.rows);
    notice(status, 0);
}

static void blocks_page(void) {
    const ComboBlock *block = combo_block_info(ui.block_index);
    HWND list = pick(552, 18, 52, 278);
    TaskWriter w;
    int i;
    ordered_options(list, OPTION_ORDER(workbench_blocks), combo_block_count(), workbench_block_name, NULL);
    theme_combo_order_select(list, ui.block_index);
    button("添加功能", 553, 311, 51, 110, 1);
    button("配置多档模式", ID_MODE_PAGE, 434, 51, 147, 0);
    button("ADC 确认等待", ID_ADC_WINDOW_PAGE, 594, 51, 150, 0);
    new_report();
    if (!block) return;
    task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
    task_write(&w, "%s\n\n%s\n最多占用 %d 条规则。\n\n", block->name, block->description, block->rules);
    for (i = 0; i < block->fields; i++) {
        const ComboBlockField *f = &block->field[i];
        const char *initial_text = block_text_default(f->kind);
        const int x = 18 + 147 * (i % BLOCK_FIELDS_PER_ROW);
        const int y = 94 + BLOCK_FIELD_ROW_HEIGHT * (i / BLOCK_FIELDS_PER_ROW);
        label(f->name, x, y, 145);
        ui.block_values[i] = value(554+i, x, y+27, 100);
        if (initial_text) {
            SendMessageW(ui.block_values[i], EM_LIMITTEXT, 79, 0);
            put(ui.block_values[i], initial_text);
            task_write(&w, "  %s  %s\n", f->name, f->kind == COMBO_BLOCK_KEYS ?
                       "以空格或逗号分开 2～8 个键，例如 A B C" : "每项 1～16，例如 3/2");
            continue;
        }
        put_number(ui.block_values[i], f->initial);
        if (f->kind == COMBO_BLOCK_KEY)
            task_write(&w, "  %s  %s\n", f->name,
                       f->minimum < 0 ? "-1 或 0～F" : f->minimum >= 10 ? "A～F" : "0～F");
        else task_write(&w, "  %s  %d～%d\n", f->name, f->minimum, f->maximum);
    }
    put(ui.note, "添加后可调整规则。计时、等待方式及配线可在对应设置页核对。");
    put(ui.report, w.ok ? ui.report_text : "功能说明超出容量。");
}

static void update_values_report(void) {
    TaskWriter w;
    char fallback[8];
    int i, first, last;
    task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
    task_write(&w, "指定变量\n");
    for (i = 1; i <= COMBO_VAR_LIMIT; i++)
        task_write(&w, "  V%d · %s\n", i, combo_var_name(&ui.spec, i, fallback));
    task_write(&w, "\n计时范围\n  T1 · %d → %d 秒（在硬件设置页填写）\n",
        ui.spec.timer_first, ui.spec.timer_last);
    for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
        combo_clock_range(&ui.spec, i+2, &first, &last);
        task_write(&w, "  T%d · %d → %d 秒\n", i+2, first, last);
    }
    put(ui.report, w.ok ? ui.report_text : "变量与计时说明超出容量。");
}

static void change_value_name(void) {
    char text[COMBO_VAR_NAME_CAP];
    const unsigned char *p;
    if (!read_text(ui.var_text, text, sizeof(text))) {
        notice("变量名过长，请使用简短名称。", 1);
        return;
    }
    p = (const unsigned char *)text;
    for (; *p; p++) {
        if (*p < 32u || *p == 127u || (*p == 194u && p[1] >= 128u && p[1] <= 159u)) {
            notice("变量名中含有控制字符。", 1);
            return;
        }
    }
    strcpy(ui.spec.var_name[ui.var_index], text);
    update_values_report();
    mark_dirty();
    notice("变量名称已写入草稿。", 0);
}

static void select_clock(void) {
    int first, last;
    combo_clock_range(&ui.spec, ui.clock_index+2, &first, &last);
    put_number(ui.clock_from, first);
    put_number(ui.clock_to, last);
}

static void change_clock_range(void) {
    int first, last;
    if (!number(ui.clock_from, 0, &first) || !number(ui.clock_to, 0, &last) ||
        first < 0 || first > 5999 || last < 0 || last > 5999 || first == last) {
        notice("请选择两个不同的起止值，单位为秒，范围 0～5999。", 1);
        return;
    }
    ui.spec.aux_first[ui.clock_index] = first;
    ui.spec.aux_last[ui.clock_index] = last;
    update_values_report();
    mark_dirty();
    notice("附加计时器范围已写入草稿。", 0);
}

static void values_page(void) {
    int i;
    char id[12];
    ui.var_pick = pick(560, 18, 52, 111);
    for (i = 1; i <= COMBO_VAR_LIMIT; i++) {
        sprintf(id, "V%d", i);
        option(ui.var_pick, id, CB_ADDSTRING);
    }
    set_pick(ui.var_pick, ui.var_index);
    ui.var_text = control(L"EDIT", ui.spec.var_name[ui.var_index], ES_AUTOHSCROLL | WS_TABSTOP,
                          WS_EX_CLIENTEDGE, 561, 148, 51, 238, 26, 1);
    SendMessageW(ui.var_text, EM_LIMITTEXT, COMBO_VAR_NAME_CAP-1, 0);
    button("设置变量名", 562, 403, 50, 120, 1);
    ui.clock_pick = pick(563, 18, 99, 111);
    option(ui.clock_pick, "T2", CB_ADDSTRING);
    option(ui.clock_pick, "T3", CB_ADDSTRING);
    set_pick(ui.clock_pick, ui.clock_index);
    label("起点（秒）", 148, 101, 90);
    ui.clock_from = value(564, 240, 98, 70);
    label("终点（秒）", 327, 101, 90);
    ui.clock_to = value(565, 420, 98, 70);
    button("设置计时范围", 566, 511, 97, 135, 1);
    select_clock();
    put(ui.note, "变量条件可填 V2,128。T2、T3 独立运行，可在规则或功能组装页添加动作。");
    new_report();
    update_values_report();
}

static const char *const route_adc_names[] = {"延时", "PA7 查询", "EOC 中断"};

static void route_setting_text(int kind, int value, char text[64]) {
    if (kind <= COMBO_SETTING_DAC_IOY) sprintf(text, "IOY%d", value);
    else if (kind == COMBO_SETTING_ADC_MODE) strcpy(text, route_adc_names[value]);
    else if (value) sprintf(text, "MIR%d", value);
    else strcpy(text, "自动");
}

static void write_route_changes(TaskWriter *w, unsigned index) {
    ComboRouteChange changes[COMBO_ROUTE_CHANGE_LIMIT];
    char before[64], after[64];
    unsigned i, count = combo_routes_changes(&ui.spec, &ui.routing, index, changes);
    int traced = ui.traced && !strcmp(ui.question, ui.traced_question);
    task_write(w, "\n采用时写入草稿的设置\n");
    if (!count) task_write(w, "  当前设置已匹配此候选。\n");
    for (i = 0; i < count; ++i) {
        const ComboRouteChange *change = &changes[i];
        const ComboSettingSource *source = &ui.trace.setting[change->kind];
        route_setting_text(change->kind, change->before, before);
        route_setting_text(change->kind, change->after, after);
        task_write(w, "  %s  %s → %s\n", combo_setting_name(change->kind), before, after);
        if (traced && source->value == change->before) write_span(w, "原设置来自 ", source->source);
    }
}

static void route_preview(void) {
    static const char *const ports[] = {"8255", "8254", "ADC", "DAC"};
    static const int modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *const sources[] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    static Project candidate;
    AsmConfig cfg;
    char wires[28000];
    ComboSpec spec;
    TaskWriter w;
    const ComboRouteCandidate *choice;
    const char *error;
    int i, index;
    if (!ui.routes_ready) return;
    index = pick_value(ui.route_pick);
    if (index < 0 || (unsigned)index >= ui.routing.count) return;
    choice = &ui.routing.candidate[index];
    task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
    task_write(&w, "接线方案 %d / %u\n\n", index+1, ui.routing.count);
    if (ui.routing.strict) task_write(&w, "保留原规则与 ADC 等待方式。\n");
    else if (choice->adc_changed) task_write(&w, "请先确认题面允许改用此 ADC 等待方式。\n");
    if (choice->plan.adc) task_write(&w, "ADC 等待方式  %s%s\n", route_adc_names[choice->adc_mode],
        choice->adc_changed ? "（与草稿不同）" : "");
    for (i = 0; i < 4; i++) {
        if (choice->plan.mask & (1u << modules[i]))
            task_write(&w, "  %s CS → IOY%d（%04XH）\n", ports[i], choice->io[i], 0x600u + 64u*(unsigned)choice->io[i]);
        if (choice->route[i])
            task_write(&w, "  %s → MIR%d\n", sources[i], choice->route[i]);
    }
    if (choice->plan.tick_ms)
        task_write(&w, "基准节拍 %u ms，初值 %04XH，按板载时钟约 %.3f ms。\n",
                   choice->plan.tick_ms, choice->plan.reload, choice->plan.reload / 18.432);
    write_route_changes(&w, (unsigned)index);
    write_resource_issue(&w, &ui.routing.origin);
    if (ui.route_reference)
        task_write(&w, "\n按参考工程估计的片选、时钟及中断改线 %u 项。\n\n", choice->route_edits);
    else task_write(&w, "\n目标接线清单，旧线请按实物核对。\n\n");
    spec = ui.spec;
    error = combo_routes_apply(&spec, &ui.routing, (unsigned)index);
    if (!error) error = combo_build(&spec, &candidate);
    if (!error) {
        if (ui.route_reference) error = wire_changes(&ui.original, &candidate, wires, sizeof(wires));
        else {
            task_config(&candidate, &cfg);
            error = wire_build(&cfg, &candidate.wire, wires, sizeof(wires));
        }
    }
    if (error) task_write(&w, "%s\n", error);
    else task_write(&w, "%s", wires);
    put(ui.report, w.ok ? ui.report_text : "配线报告超出容量。");
}

static void clear_routes(void) {
    ui.routes_ready = 0;
    SendMessageW(ui.route_pick, CB_RESETCONTENT, 0, 0);
    EnableWindow(ui.route_apply, FALSE);
}

static void search_routes(int strict) {
    ComboRouteOptions options;
    char title[120];
    const char *error;
    unsigned i;
    clear_routes();
    memset(&options, 0, sizeof(options));
    options.locked_io = ui.locked_io;
    options.locked_mir = ui.locked_mir;
    options.connected = ui.route_reference ? &ui.original : NULL;
    if (ui.adc_policy == 4) options.adc_modes = 7u;
    else if (ui.adc_policy > 0 && ui.adc_policy <= 3) {
        options.adc_modes = 1u << (ui.adc_policy-1);
        if (ui.spec.adc_mode >= 0 && ui.spec.adc_mode <= 2) options.adc_modes |= 1u << ui.spec.adc_mode;
    }
    error = strict ? combo_routes_repair(&ui.spec, &options, &ui.routing) :
                     combo_routes_find(&ui.spec, &options, &ui.routing);
    if (error) {
        TaskWriter w;
        task_writer_init(&w, ui.report_text, sizeof(ui.report_text));
        task_write(&w, "%s\n", error);
        write_resource_issue(&w, &ui.routing.origin);
        if (strict)
            task_write(&w, "\n在当前锁定范围内，保留规则和 ADC 方式时没有可采用的 IOY 或 MIR 调整。\n");
        put(ui.report, w.ok ? ui.report_text : error);
        notice("当前限制下没有可用配线。请核对报告中的冲突。", 1);
        return;
    }
    for (i = 0; i < ui.routing.count; i++) {
        const ComboRouteCandidate *choice = &ui.routing.candidate[i];
        sprintf(title, "方案 %u · %u 项变动%s", i+1, choice->route_edits,
                choice->adc_changed ? " · 调整 ADC 方式" : "");
        option(ui.route_pick, title, CB_ADDSTRING);
    }
    ui.routes_ready = 1;
    set_pick(ui.route_pick, 0);
    EnableWindow(ui.route_apply, TRUE);
    route_preview();
    notice("选择一个候选查看配线。采用后可重新生成。", 0);
}

static void apply_route(void) {
    int index = pick_value(ui.route_pick);
    const char *error;
    if (!ui.routes_ready || index < 0 || (unsigned)index >= ui.routing.count) return;
    error = combo_routes_apply(&ui.spec, &ui.routing, (unsigned)index);
    if (error) { notice(error, 1); return; }
    mark_dirty();
    clear_routes();
    notice("接线方案已写入草稿。到生成与测试页重新生成 ASM。", 0);
}

static HWND check_box(const char *name, int id, int x, int y, int width, int checked) {
    HWND box = control(L"BUTTON", name, BS_AUTOCHECKBOX | WS_TABSTOP, 0, id, x, y, width, 26, 1);
    SendMessageW(box, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    return box;
}

static void routes_page(void) {
    static const char *const io_names[] = {"8255", "8254", "ADC", "DAC"};
    static const char *const mir_names[] = {"OUT0", "EOC", "KK1+", "KK2+"};
    int i;
    ui.route_policy = pick(578, 18, 52, 204);
    option(ui.route_policy, "ADC 保持当前方式", CB_ADDSTRING);
    option(ui.route_policy, "ADC 也可选择延时", CB_ADDSTRING);
    option(ui.route_policy, "ADC 也可选择 PA7 查询", CB_ADDSTRING);
    option(ui.route_policy, "ADC 也可选择 EOC 中断", CB_ADDSTRING);
    option(ui.route_policy, "ADC 允许任一方式", CB_ADDSTRING);
    set_pick(ui.route_policy, ui.adc_policy);
    check_box("参考已打开工程配线", 579, 235, 51, 184, ui.route_reference);
    button("查找接线方案", 580, 434, 50, 128, 1);
    label("固定草稿 IOY", 18, 87, 110);
    label("固定现有 MIR", 18, 116, 110);
    for (i = 0; i < 4; i++) {
        check_box(io_names[i], 570+i, 145+119*i, 84, 106, (ui.locked_io & (1u << i)) != 0);
        check_box(mir_names[i], 574+i, 145+119*i, 113, 106, (ui.locked_mir & (1u << i)) != 0);
    }
    ui.route_pick = pick(581, 18, 149, 294);
    ui.route_apply = button("采用候选", 582, 326, 147, 111, 1);
    button("复制报告", 536, 451, 147, 105, 0);
    new_report();
    clear_routes();
    put(ui.note, "锁定要保留的连接。符合题意时可以允许其他 ADC 等待方式。");
    put(ui.report, "设置锁定项后查找候选。报告列出候选 IOY、MIR 和对应的插拔顺序。");
}

static int capture_playback(void) {
    if (read_text(ui.playback_edit, ui.playback, sizeof(ui.playback))) return 1;
    notice("脚本超过容量，请减少输入步骤。", 1);
    return 0;
}

static void run_playback(void) {
    const char *error;
    if (!capture_playback()) return;
    error = combo_playback(&ui.spec, ui.playback, &ui.model, ui.report_text, sizeof(ui.report_text));
    if (!error) ui.model_ready = 1;
    put(ui.report, ui.report_text[0] ? ui.report_text : error ? error : "回放完成。");
    notice(error ? "回放在报告所列步骤结束。" : "回放完成，检查项均通过。", error != NULL);
}

static void load_playback(void) {
    static const WCHAR filter[] = L"Text (*.TXT)\0*.TXT\0All files (*.*)\0*.*\0";
    WCHAR path[MAX_PATH] = {0}, caption[30];
    char *text = NULL;
    const char *error;
    utf8("打开测试脚本", caption, 30);
    if (!ui.dialog(ui.w, path, filter, L"TXT", caption, 1)) return;
    error = workbench_read_asm(path, &text);
    if (!error && strlen(text) >= sizeof(ui.playback)) error = "测试脚本超过容量。";
    if (!error) {
        strcpy(ui.playback, text);
        put(ui.playback_edit, ui.playback);
    }
    free(text);
    notice(error ? error : "测试脚本已载入。", error != NULL);
}

static void refresh_replay_draft(void) {
    int ready = ui.replay_draft[0] != '\0';
    int show = ready ? SW_SHOW : SW_HIDE;
    EnableWindow(GetDlgItem(ui.w, ID_REPLAY_ADOPT), ready);
    EnableWindow(GetDlgItem(ui.w, ID_REPLAY_COPY), ready);
    ShowWindow(ui.replay_script_label, show);
    ShowWindow(ui.replay_draft_label, show);
    ShowWindow(ui.replay_preview, show);
    if (ready) put(ui.replay_preview, ui.replay_draft);
}

static void draft_playback(void) {
    const char *error;
    ui.replay_draft[0] = ui.replay_coverage[0] = '\0';
    error = combo_replay_draft(&ui.spec, !ui.replay_skip_assertions,
        ui.replay_draft, sizeof(ui.replay_draft) - COMBO_PLAYBACK_LINE_LIMIT,
        ui.replay_coverage, sizeof(ui.replay_coverage));
    if (error) ui.replay_draft[0] = '\0';
    refresh_replay_draft();
    layout();
    put(ui.report, ui.replay_coverage[0] ? ui.replay_coverage :
                   error ? error : "草稿已生成。");
    notice(error ? "草稿生成未完成，见报告。" :
           "可核对草稿和覆盖情况。替换脚本后可按 Ctrl+Z 撤回。", error != NULL);
}

static void use_replay_draft(void) {
    int n;
    WCHAR *text;
    if (!ui.replay_draft[0]) return;
    n = GetWindowTextLengthW(ui.replay_preview);
    text = (WCHAR *)malloc(((size_t)n+1) * sizeof(WCHAR));
    if (!text) { notice("复制草稿时内存不足。", 1); return; }
    GetWindowTextW(ui.replay_preview, text, n+1);
    SendMessageW(ui.playback_edit, EM_SETSEL, 0, -1);
    SendMessageW(ui.playback_edit, EM_REPLACESEL, TRUE, (LPARAM)text);
    free(text);
    SetFocus(ui.playback_edit);
    notice("测试脚本已替换为草稿。可按 Ctrl+Z 撤回，再点击从头回放运行。", 0);
}

static void replay_assertion_option(void) {
    int skip = SendMessageW(GetDlgItem(ui.w, ID_REPLAY_ASSERTIONS), BM_GETCHECK, 0, 0) != BST_CHECKED;
    if (skip == ui.replay_skip_assertions) return;
    ui.replay_skip_assertions = skip;
    if (!ui.replay_draft[0]) return;
    ui.replay_draft[0] = ui.replay_coverage[0] = '\0';
    refresh_replay_draft();
    layout();
    put(ui.report, "断言选项已更改。可重新生成草稿。");
}

static void playback_page(void) {
    button("从头回放", 585, 18, 50, 117, 1);
    button("打开脚本", 586, 149, 50, 111, 0);
    button("清空脚本", 587, 273, 50, 111, 0);
    button("复制脚本", 588, 398, 50, 110, 0);
    button("复制报告", 536, 521, 50, 110, 0);
    button("生成回放草稿", ID_REPLAY_DRAFT, 18, 86, 122, 0);
    check_box("附带模型检查", ID_REPLAY_ASSERTIONS, 150, 86, 123, !ui.replay_skip_assertions);
    button("复制草稿", ID_REPLAY_COPY, 285, 86, 105, 0);
    button("用草稿替换脚本", ID_REPLAY_ADOPT, 402, 86, 145, 0);
    ui.replay_script_label = control(L"STATIC", "当前测试脚本", 0, 0, 0, 18, 119, 170, 23, 1);
    ui.replay_draft_label = control(L"STATIC", "生成草稿（预览）", 0, 0, 0, 393, 119, 170, 23, 1);
    ui.playback_edit = control(L"EDIT", "", ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL |
            WS_TABSTOP | ES_WANTRETURN, WS_EX_CLIENTEDGE, 584, 18, 120, 718, 128, 1);
    SendMessageW(ui.playback_edit, WM_SETFONT, (WPARAM)ui.mono, TRUE);
    SendMessageW(ui.playback_edit, EM_LIMITTEXT, COMBO_PLAYBACK_SCRIPT_CAP-1, 0);
    put(ui.playback_edit, ui.playback);
    ui.replay_preview = control(L"EDIT", "", ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL |
            WS_TABSTOP | ES_READONLY, WS_EX_CLIENTEDGE, ID_REPLAY_PREVIEW, 393, 145, 344, 128, 1);
    SendMessageW(ui.replay_preview, WM_SETFONT, (WPARAM)ui.mono, TRUE);
    put(ui.note, "每行一项，例 按键 A、节拍 20、检查延时 1 20、检查显示 029175。空位填 _。");
    new_report();
    refresh_replay_draft();
    put(ui.report, ui.replay_draft[0] ? ui.replay_coverage :
        "回放从初始状态开始。报告显示检查结果、失败行和规则模型状态。\n\n"
        "生成回放草稿可在保持当前脚本的同时预览输入序列和模型覆盖。\n\n"
        "键盘手势可逐行写 按住 A、节拍 20、松开 A。松开全部按键只写 松开。\n"
        "测试已排队的同轮输入可写 同轮 按键 A 节拍 或 同轮 ADC 33H 节拍。\n\n"
        "周期任务可用 检查周期余拍 1 3 和 检查周期状态 1 暂停，核对槽 1 的余拍及状态。\n"
        "周期任务状态有停止、运行、暂停。\n\n"
        "检查SRAM记录 R1 0 5AH 按布局定位第 0 条和字宽。检查SRAM记录有效 R1 0 1 核对该条的有效标记。\n"
        "检查SRAM 0100H 1 5AH 读取 8000:0100H 的物理字节。\n\n"
        "检查SRAM写入次数 2 核对所有写入次数。检查SRAM写入序列 R2 1 BEEFH 0104H 1 5AH 按顺序核对两笔写入。\n"
        "每笔可用记录编号、索引、值，或物理偏移、宽度、值。序列填“无”检查零次写入，最多比较 64 项。\n\n"
        "例 检查DAC写入序列 40H 40H 00H、检查LED写入次数 3、检查规则次数 2 1。\n"
        "序列填“无”表示没有写入。最多保留前 64 次写入，超出后仍可检查次数。\n"
        "规则次数统计进入动作的次数，包括因缺少有效输入而未写端口的动作。\n\n"
        "ADC 指令示例\n"
        "  ADC 7FH          发起转换后送入采样\n"
        "  检查ADC 7FH      核对最近有效采样\n"
        "  检查ADC统计 均值 127    核对最近完整批次\n\n"
        "PA7/EOC 模式下，ADC 指令表示送入一次完整转换信号。超时后送入的第一份旧信号清除隔离，采样值保持。\n"
        "用“检查ADC状态 超时”和“检查ADC隔离 1”核对；送入旧信号后检查隔离为 0。\n"
        "状态有空闲、忙、超时。统计项有均值、最小值、最大值、总和、样本数。");
}

#include "combomodegui.inc"
#include "comboadcwindowgui.inc"

static void layout(void) {
    RECT r;
    int width, height, list_height;
    GetClientRect(ui.w, &r);
    width = r.right;
    height = r.bottom;
    MoveWindow(ui.footer, 18, height - 72, width - 36, 32, TRUE);
    MoveWindow(ui.apply, width - 257, height - 38, 133, 29, TRUE);
    MoveWindow(ui.close, width - 112, height - 38, 94, 29, TRUE);
    if (ui.page == RULES) {
        MoveWindow(ui.prompt, 18, 86, width - (offer_extraction_wiring() ? 174 : 36), 67, TRUE);
        MoveWindow(GetDlgItem(ui.w, ID_KEEP_EXTRACTION_WIRING), width - 150, 86, 132, 26, TRUE);
        MoveWindow(ui.note, 18, 296, width - 36, 26, TRUE);
        list_height = (height - 421)*3/5;
        MoveWindow(ui.list, 18, 324, width - 36, list_height, TRUE);
        MoveWindow(ui.report, 18, 334 + list_height, width - 36, height - 413 - list_height, TRUE);
    } else if (ui.page == RULE_SEARCH) {
        list_height = (height - 219) * 2 / 3;
        MoveWindow(ui.search_text, 82, 55, width - 479, 28, TRUE);
        MoveWindow(GetDlgItem(ui.w, ID_JUMP_RULE), width - 382, 55, 107, 28, TRUE);
        MoveWindow(GetDlgItem(ui.w, ID_JUMP_GROUP), width - 262, 55, 107, 28, TRUE);
        MoveWindow(GetDlgItem(ui.w, ID_SEARCH_CLEAR), width - 142, 55, 124, 28, TRUE);
        MoveWindow(ui.note, 18, 89, width - 36, 25, TRUE);
        MoveWindow(ui.search_results, 18, 119, width - 36, list_height, TRUE);
        MoveWindow(ui.report, 18, 129 + list_height, width - 36, height - 208 - list_height, TRUE);
    } else if (ui.page == REUSE) {
        const int shift = ui.reuse_offset_visible ? 32 : 0;
        MoveWindow(ui.reuse_path_label, 18, 84, width - 36, 24, TRUE);
        MoveWindow(ui.note, 18, 179 + shift, width - 36, 26, TRUE);
        MoveWindow(ui.report, 18, 209 + shift, width - 36, height - 288 - shift, TRUE);
    } else if (ui.page == MODES) {
        MoveWindow(ui.mode_values, 132, 166, width - 150, 26, TRUE);
        MoveWindow(ui.note, 18, 276, width - 36, 31, TRUE);
        MoveWindow(ui.report, 18, 310, width - 36, height - 389, TRUE);
    } else if (ui.page == ADC_WINDOW) {
        MoveWindow(ui.note, 18, 235, width - 36, 27, TRUE);
        MoveWindow(ui.report, 18, 267, width - 36, height - 346, TRUE);
    } else {
        int top = 131;
        if (ui.page == ROUTES) top = 217;
        else if (ui.page == PLAYBACK) {
            const int preview = ui.replay_draft[0] != '\0';
            const int edit_top = preview ? 145 : 120;
            const int script_height = (height - edit_top - 129) / 2;
            const int script_width = preview ? (width - 48) / 2 : width - 36;
            MoveWindow(ui.playback_edit, 18, edit_top, script_width, script_height, TRUE);
            if (preview) {
                const int preview_left = 30 + script_width;
                MoveWindow(ui.replay_draft_label, preview_left, 119, 170, 23, TRUE);
                MoveWindow(ui.replay_preview, preview_left, edit_top, width - preview_left - 18, script_height, TRUE);
            }
            top = edit_top + script_height + 37;
        } else if (ui.page == BLOCKS) {
            const ComboBlock *block = combo_block_info(ui.block_index);
            top = 184;
            if (block && block->fields > BLOCK_FIELDS_PER_ROW) top += BLOCK_FIELD_ROW_HEIGHT;
        }
        else if (ui.page == VALUES || ui.page == TEST) top = 159;
        MoveWindow(ui.note, 18, top - 35, width - 36, 28, TRUE);
        MoveWindow(ui.report, 18, top, width - 36, height - top - 79, TRUE);
    }
}

static void change_page(int page) {
    char question[COMBO_TEXT_CAP];
    int i;
    if (page < RULES || page > ADC_WINDOW) return;
    if (page != RULES && page != TEST && page != CLAUSES && page != RULE_SEARCH)
        discard_extraction();
    if (ui.page == RULES && ui.prompt) {
        if (!read_text(ui.prompt, question, sizeof(question))) {
            set_pick(ui.view, RULES);
            notice("题面超出容量，请先精简文字。", 1);
            return;
        }
        if (ui.extraction.pending) strcpy(ui.extraction.staged_question, question);
        else if (strcmp(question, ui.question)) {
            strcpy(ui.question, question);
            mark_dirty();
        }
    }
    if (ui.page == PLAYBACK && ui.playback_edit && !capture_playback()) {
        set_pick(ui.view, PLAYBACK);
        return;
    }
    for (i = 0; i < ui.nodes_count; i++) DestroyWindow(ui.nodes[i]);
    ui.nodes_count = 0;
    ui.page = page;
    ui.prompt = NULL;
    ui.report = NULL;
    ui.playback_edit = NULL;
    ui.replay_preview = ui.replay_script_label = ui.replay_draft_label = NULL;
    ui.search_text = ui.search_results = NULL;
    if (page == RULES) rule_page();
    else if (page == HARDWARE) hardware_page();
    else if (page == TEST) test_page();
    else if (page == CLAUSES) clauses_page();
    else if (page == BLOCKS) blocks_page();
    else if (page == VALUES) values_page();
    else if (page == ROUTES) routes_page();
    else if (page == PLAYBACK) playback_page();
    else if (page == RULE_SEARCH) rule_search_page();
    else if (page == REUSE) reuse_page();
    else if (page == MODES) mode_page();
    else adc_window_page();
    layout();
}

static void create_window(HWND h) {
    ui.w = h;
    control(L"STATIC", "做题工作台", 0, 0, 0, 18, 14, 95, 26, 0);
    ui.view = control(L"COMBOBOX", "", combo_style, 0, 500, 115, 10, 199, 210, 0);
    option(ui.view, "1 规则编辑", CB_ADDSTRING);
    option(ui.view, "2 硬件设置", CB_ADDSTRING);
    option(ui.view, "3 生成与测试", CB_ADDSTRING);
    option(ui.view, "4 题面核对", CB_ADDSTRING);
    option(ui.view, "5 功能组装", CB_ADDSTRING);
    option(ui.view, "6 变量与计时", CB_ADDSTRING);
    option(ui.view, "7 接线方案", CB_ADDSTRING);
    option(ui.view, "8 测试回放", CB_ADDSTRING);
    option(ui.view, "9 查找规则", CB_ADDSTRING);
    option(ui.view, "10 复用规则组", CB_ADDSTRING);
    option(ui.view, "11 模式配置", CB_ADDSTRING);
    option(ui.view, "12 ADC 确认等待", CB_ADDSTRING);
    set_pick(ui.view, RULES);
    ui.note = control(L"STATIC", "", 0, 0, 0, 0, 0, 1, 1, 0);
    theme_role(ui.note, THEME_ROLE_MUTED);
    ui.footer = control(L"STATIC", "", 0, 0, 546, 0, 0, 1, 1, 0);
    ui.apply = control(L"BUTTON", "应用并返回", WS_TABSTOP, 0, 537, 0, 0, 1, 1, 0);
    theme_role(ui.apply, THEME_ROLE_PRIMARY);
    EnableWindow(ui.apply, FALSE);
    ui.close = control(L"BUTTON", "取消", WS_TABSTOP, 0, IDCANCEL, 0, 0, 1, 1, 0);
    control(L"BUTTON", "打开配置", WS_TABSTOP, 0, 541, 328, 9, 111, 28, 0);
    control(L"BUTTON", "回读手改 ASM", WS_TABSTOP, 0, 543, 451, 9, 135, 28, 0);
    control(L"BUTTON", "查找规则", WS_TABSTOP, 0, ID_FIND_RULE, 600, 9, 126, 28, 0);
    change_page(RULES);
}

static LRESULT CALLBACK event(HWND h, UINT msg, WPARAM w, LPARAM l) {
    LRESULT themed;
    int id = LOWORD(w), notify = HIWORD(w);
    if (theme_handle(h, msg, w, l, &themed)) return themed;
    switch (msg) {
    case WM_CREATE: create_window(h); return 0;
    case WM_SIZE: if (ui.report) layout(); return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 780;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 555;
        return 0;
    case WM_COMMAND:
        if (id == 500 && notify == CBN_SELCHANGE) change_page(pick_value(ui.view));
        else if (id == 502 && notify == CBN_SELCHANGE) ui.profile_index = theme_combo_order_value(ui.profile);
        else if (id == 501 && notify == LBN_SELCHANGE) {
            ui.selected = (int)SendMessageW(ui.list, LB_GETCURSEL, 0, 0);
            set_row(ui.selected);
        } else if (id == 504 && notify == CBN_SELCHANGE) { guard_controls(); update_help(); }
        else if ((id == 506 || id == 508 || id == 516 || id == 567) &&
                   notify == CBN_SELCHANGE) update_help();
        else if (id == 542 && notify == CBN_SELCHANGE) {
            ui.selected = pick_value(ui.clause_rules);
            ui.clause_all = 0;
            clause_report();
        }
        else if (id == 515 && notify == CBN_SELCHANGE) { guard_controls(); update_help(); }
        else if (id == 511 && notify == CBN_SELCHANGE) select_hardware();
        else if (id == 520) load_profile();
        else if (id == 521) parse_question(ui.extraction.pending && ui.extraction.forced);
        else if (id == 522) confirm_extraction();
        else if (id == ID_CANCEL_EXTRACTION && ui.extraction.pending) {
            discard_extraction();
            notice("已保留当前题面、规则和硬件设置。", 0);
        }
        else if (id == ID_KEEP_EXTRACTION_WIRING && notify == BN_CLICKED) toggle_extraction_wiring();
        else if (id == 523) change_hardware();
        else if (id >= 524 && id <= 526) change_row(id-524);
        else if (id == 527) duplicate_selected();
        else if (id == 528 || id == 529) move_row(id == 528 ? -1 : 1);
        else if (id == 530) build();
        else if (id == 531) wire_report();
        else if (id == 532) acceptance_report();
        else if (id == 533) preflight();
        else if (id == 534 || id == 535) model(id == 535);
        else if (id == 536) copy_report();
        else if (id == 537) apply();
        else if (id == 538) show_changes();
        else if (id == 539 || id == 544) locate_rule(id == 544);
        else if (id == 540) review_rules();
        else if (id == 541) open_configuration();
        else if (id == 543) import_edits();
        else if (id == 551 || id == 591) append_action(id == 591 ? CE_ELSE : CE_CHAIN);
        else if (id == 552 && notify == CBN_SELCHANGE) {
            ui.block_index = theme_combo_order_value(GetDlgItem(ui.w, 552));
            change_page(BLOCKS);
            SetFocus(GetDlgItem(ui.w, 552));
        }
        else if (id == 553) append_block();
        else if (id == 560 && notify == CBN_SELCHANGE) {
            ui.var_index = pick_value(ui.var_pick);
            put(ui.var_text, ui.spec.var_name[ui.var_index]);
        }
        else if (id == 562) change_value_name();
        else if (id == 563 && notify == CBN_SELCHANGE) {
            ui.clock_index = pick_value(ui.clock_pick);
            select_clock();
        }
        else if (id == 566) change_clock_range();
        else if (id >= 570 && id <= 577) {
            unsigned *lock = id < 574 ? &ui.locked_io : &ui.locked_mir;
            unsigned bit = 1u << (id < 574 ? id-570 : id-574);
            if (SendMessageW(GetDlgItem(ui.w, id), BM_GETCHECK, 0, 0) == BST_CHECKED) *lock |= bit;
            else *lock &= ~bit;
            clear_routes();
        }
        else if (id == 578 && notify == CBN_SELCHANGE) { ui.adc_policy = pick_value(ui.route_policy); clear_routes(); }
        else if (id == 579) {
            ui.route_reference = SendMessageW(GetDlgItem(ui.w, 579), BM_GETCHECK, 0, 0) == BST_CHECKED;
            clear_routes();
        }
        else if (id == 580) search_routes(ui.adc_policy == 0);
        else if (id == 581 && notify == CBN_SELCHANGE) route_preview();
        else if (id == 582) apply_route();
        else if (id == 585) run_playback();
        else if (id == 586) load_playback();
        else if (id == 587) put(ui.playback_edit, "");
        else if (id == 588) copy_text(ui.playback_edit, "已复制测试脚本。");
        else if (ui.page == PLAYBACK && id == ID_REPLAY_DRAFT) draft_playback();
        else if (ui.page == PLAYBACK && id == ID_REPLAY_ADOPT) use_replay_draft();
        else if (ui.page == PLAYBACK && id == ID_REPLAY_COPY && ui.replay_draft[0])
            copy_text(ui.replay_preview, "已复制回放草稿。");
        else if (ui.page == PLAYBACK && id == ID_REPLAY_ASSERTIONS) replay_assertion_option();
        else if (id == 589) { ui.clause_all = 1; clause_report(); }
        else if (id == 590) edit_dac_table();
        else if (id == ID_FIND_RULE) open_rule_search();
        else if (id == ID_FIND_ORIGIN && ui.page == TEST) open_resource_origins();
        else if (ui.page == RULE_SEARCH && id == ID_SEARCH_TEXT && notify == EN_CHANGE) search_rules();
        else if (ui.page == RULE_SEARCH && id == ID_SEARCH_RESULTS && notify == LBN_SELCHANGE) show_search_selection();
        else if (ui.page == RULE_SEARCH && (id == ID_JUMP_RULE || id == ID_JUMP_GROUP ||
                 (id == ID_SEARCH_RESULTS && notify == LBN_DBLCLK))) jump_to_rule(id == ID_JUMP_GROUP);
        else if (id == ID_SEARCH_CLEAR && ui.page == RULE_SEARCH) {
            if (GetWindowTextLengthW(ui.search_text)) SetWindowTextW(ui.search_text, L"");
            else search_rules();
            SetFocus(ui.search_text);
        }
        else if (ui.page == REUSE && id >= ID_REUSE_SOURCE && id <= ID_REUSE_DEPENDENCIES)
            reuse_command(id, notify);
        else if (ui.page == REUSE && id == ID_REUSE_SRAM_OFFSET && notify == EN_CHANGE)
            reuse_update_sram_offset();
        else if (id == ID_MODE_PAGE && ui.page == BLOCKS) {
            set_pick(ui.view, MODES);
            change_page(MODES);
        }
        else if (id == ID_ADC_WINDOW_PAGE && ui.page == BLOCKS) {
            set_pick(ui.view, ADC_WINDOW);
            change_page(ADC_WINDOW);
        }
        else if (ui.page == ADC_WINDOW && id == ID_ADC_WINDOW_PREVIEW) adc_window_preview();
        else if (ui.page == MODES && id >= ID_MODE_EVENT && id <= ID_MODE_ACTION_REMOVE)
            mode_command(id, notify);
        else if (id == IDCANCEL) DestroyWindow(h);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}

int combo_gui_register(HINSTANCE instance) {
    WNDCLASSEXW cls;
    module = instance;
    memset(&cls, 0, sizeof(cls));
    cls.cbSize = sizeof(cls);
    cls.hInstance = instance;
    cls.lpfnWndProc = event;
    cls.lpszClassName = class_name;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    return RegisterClassExW(&cls) != 0;
}

int combo_gui_open(HWND owner, HFONT font, HFONT mono, WorkbenchFileDialog dialog,
                   const WCHAR *assembler, Project *project) {
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
    RECT area;
    MSG msg;
    HWND h;
    int width, height, ret = 1;
    WCHAR title[50];
    memset(&ui, 0, sizeof(ui));
    ui.original = *project;
    ui.route_reference = project->combo.active;
    if (project->combo.active) {
        ui.spec = project->combo;
        strcpy(ui.question, project->combo.question);
        if (project->combo.dac_sample_count) strcpy(ui.dac_table_question, ui.question);
    } else combo_empty(&ui.spec);
    restore_trace();
    ui.font = font;
    ui.mono = mono;
    ui.dialog = dialog;
    ui.selected = 0;
    ui.reuse_row = -1;
    ui.profile_index = project->combo.active ? -1 : 1;
    if (assembler && GetFileAttributesW(assembler) != INVALID_FILE_ATTRIBUTES)
        lstrcpynW(ui.assembler, assembler, MAX_PATH);
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    width = area.right - area.left - 16;
    height = area.bottom - area.top - 16;
    if (width > 1100) width = 1100;
    if (height > 770) height = 770;
    if (width < 780) width = 780;
    if (height < 555) height = 555;
    utf8("ASM_GUI 做题工作台", title, 50);
    h = CreateWindowExW(WS_EX_DLGMODALFRAME, class_name, title, style,
                        area.left + (area.right-area.left-width)/2,
                        area.top + (area.bottom-area.top-height)/2,
                        width, height, owner, NULL, module, NULL);
    if (!h) return 0;
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(ui.profile);
    while (IsWindow(h) && (ret = GetMessageW(&msg, NULL, 0, 0)) > 0)
        if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (IsWindow(h)) DestroyWindow(h);
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    if (ui.result) *project = ui.draft;
    free(ui.reuse_source);
    ui.reuse_source = NULL;
    if (!ret) PostQuitMessage((int)msg.wParam);
    return ui.result;
}
