#define WIN32_LEAN_AND_MEAN
#include "combodacedit.h"
#include "theme.h"

#include <stdio.h>
#include <string.h>

extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#ifndef CP_UTF8
#define CP_UTF8 65001
#endif

#define DAC_EDIT_LIMIT 4096
#define DAC_MAX_INTERVAL_MS 65535u
#define DAC_MAX_CYCLE_MS (DAC_MAX_INTERVAL_MS * COMBO_DAC_PLAY_MAX_SAMPLES)

enum { SAMPLES = 1610, TARGET, FORMAT, REMOVE, STATUS, CURRENT, ESTIMATE };

static const WCHAR class_name[] = L"MicroASMDacTable";

typedef struct {
    HINSTANCE instance;
    HFONT font, mono;
    HWND window, edit, target, status, timing, estimate;
    ComboDacEditorRate rate;
    unsigned char samples[COMBO_DAC_PLAY_MAX_SAMPLES];
    unsigned count;
    int applied;
} DacEditor;

static void to_wide(const char *text, WCHAR *wide, int capacity)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, capacity)) wide[0] = 0;
}

static void put(HWND window, const char *text)
{
    WCHAR wide[512];
    to_wide(text, wide, sizeof(wide) / sizeof(wide[0]));
    SetWindowTextW(window, wide);
}

static HWND control(DacEditor *editor, LPCWSTR cls, const char *text,
                    DWORD style, DWORD extended, int id,
                    int x, int y, int width, int height, HFONT font)
{
    WCHAR wide[220];
    HWND control;
    to_wide(text, wide, sizeof(wide) / sizeof(wide[0]));
    control = CreateWindowExW(extended, cls, wide, WS_CHILD | WS_VISIBLE | style,
                             x, y, width, height, editor->window, (HMENU)(INT_PTR)id,
                             editor->instance, NULL);
    if (control) {
        SendMessageW(control, WM_SETFONT, (WPARAM)font, FALSE);
        theme_control(control);
    }
    return control;
}

/* Preserve one position per UTF-16 code unit for the Win32 edit selection.
 * Recognize the separators typically pasted from Chinese text. */
static ComboDacInputStatus read_samples(HWND edit, unsigned char *samples,
                                        unsigned *count, ComboDacInputLocation *where)
{
    WCHAR wide[DAC_EDIT_LIMIT + 1];
    char text[DAC_EDIT_LIMIT + 1];
    int i, length = GetWindowTextLengthW(edit);
    if (length > DAC_EDIT_LIMIT ||
        GetWindowTextW(edit, wide, DAC_EDIT_LIMIT + 1) != length)
        return COMBO_DAC_INPUT_ARGUMENT;
    for (i = 0; i < length; ++i) {
        WCHAR c = wide[i];
        if (c == 0xff0c || c == 0x3001) c = ',';
        if (c == 0x3000) c = ' ';
        text[i] = c < 128u ? (char)c : '?';
    }
    text[length] = 0;
    return combo_dac_input_parse(text, samples, count, where);
}

static void sample_status(DacEditor *editor, ComboDacInputStatus status,
                          unsigned count, const ComboDacInputLocation *where)
{
    char line[180];
    switch (status) {
    case COMBO_DAC_INPUT_OK: sprintf(line, "%u 个样点", count); break;
    case COMBO_DAC_INPUT_EMPTY: strcpy(line, "请填写 1～32 个样点。"); break;
    case COMBO_DAC_INPUT_SYNTAX:
        sprintf(line, "第 %u 个样点或其分隔符格式有误。", where->sample);
        break;
    case COMBO_DAC_INPUT_RANGE:
        sprintf(line, "第 %u 个样点超出 0～255。", where->sample);
        break;
    case COMBO_DAC_INPUT_TOO_MANY: strcpy(line, "第 33 个样点超过表容量。"); break;
    default: strcpy(line, "文本太长或无法读取，请保留要写入的样点。"); break;
    }
    theme_role(editor->status, status == COMBO_DAC_INPUT_OK ?
               THEME_ROLE_ACCENT : status == COMBO_DAC_INPUT_EMPTY ?
               THEME_ROLE_MUTED : THEME_ROLE_ERROR);
    put(editor->status, line);
}

static void current_timing(DacEditor *editor, unsigned count)
{
    char line[380], actual[96];
    const ComboDacEditorRate *rate = &editor->rate;
    if (!rate->period_ms) {
        put(editor->timing, "当前规则没有唯一的无条件周期推进。显示的换算值可用于新增或修改推进规则。");
        return;
    }
    if (!count) {
        sprintf(line, "当前推进间隔 %u ms。填完样点即可查看每轮周期。", rate->period_ms);
        put(editor->timing, line);
        return;
    }
    actual[0] = 0;
    if (rate->tick_ms && rate->reload && rate->period_ms % rate->tick_ms == 0) {
        double cycle = (double)rate->reload * (rate->period_ms / rate->tick_ms) *
                       count * 1000.0 / 18432.0;
        sprintf(actual, "，8254 理论值 %.3f ms", cycle);
    }
    sprintf(line, "当前 %u ms/点，%lu ms/轮%s。\r\n%s",
            rate->period_ms, (unsigned long)rate->period_ms * count, actual,
            rate->running_only ? "运行态计时暂停时会暂停推进，首点在下一次推进时输出。" :
                                 "启动后的首点在下一次推进时输出，等待时间随节拍相位变化。");
    put(editor->timing, line);
}

/* 0 means no request, -1 a malformed duration, and 1 a positive integer. */
static int target_duration(HWND target, unsigned *duration)
{
    WCHAR wide[36], *p;
    unsigned value = 0, digit;
    int length = GetWindowTextLengthW(target);
    if (!length) return 0;
    if (length >= (int)(sizeof(wide) / sizeof(wide[0])) ||
        GetWindowTextW(target, wide, sizeof(wide) / sizeof(wide[0])) != length)
        return -1;
    for (p = wide; *p; ++p) {
        if (*p < '0' || *p > '9') return -1;
        digit = (unsigned)(*p - '0');
        if (value > (DAC_MAX_CYCLE_MS - digit) / 10u) return -1;
        value = value * 10u + digit;
    }
    if (!value) return -1;
    *duration = value;
    return 1;
}

static void calculate(DacEditor *editor, unsigned count)
{
    char line[320];
    unsigned duration, low, high;
    int target = target_duration(editor->target, &duration);
    if (!target) {
        put(editor->estimate, "可填每轮的目标毫秒数，换算成推进规则所需的间隔。");
        return;
    }
    if (target < 0) {
        put(editor->estimate, "请输入 1～2097120 的整数毫秒数。");
        return;
    }
    if (!count) {
        put(editor->estimate, "确认样点格式和数量后即可换算。");
        return;
    }
    low = duration / count;
    high = low + (duration % count != 0);
    if (high > DAC_MAX_INTERVAL_MS) {
        sprintf(line, "期望周期超出规则范围。%u 个样点最长 %lu ms/轮。",
                count, (unsigned long)DAC_MAX_INTERVAL_MS * count);
    } else if (!low || high == low) {
        sprintf(line, "可用 %u ms/点 → %lu ms/轮。请将选定间隔填入推进规则。",
                high, (unsigned long)high * count);
    } else {
        sprintf(line, "可选 %u ms/点 → %lu ms/轮，或 %u ms/点 → %lu ms/轮。\r\n"
                      "按题意选定后填写推进规则。",
                low, (unsigned long)low * count, high, (unsigned long)high * count);
    }
    put(editor->estimate, line);
}

static void refresh(DacEditor *editor)
{
    unsigned char samples[COMBO_DAC_PLAY_MAX_SAMPLES];
    unsigned count = 0;
    ComboDacInputLocation where = {0, 0};
    ComboDacInputStatus status = read_samples(editor->edit, samples, &count, &where);
    sample_status(editor, status, count, &where);
    current_timing(editor, count);
    calculate(editor, count);
}

static void save_table(DacEditor *editor, int format)
{
    char text[COMBO_DAC_INPUT_TEXT_CAPACITY];
    unsigned char samples[COMBO_DAC_PLAY_MAX_SAMPLES];
    unsigned count = 0;
    ComboDacInputLocation where = {0, 0};
    ComboDacInputStatus status = read_samples(editor->edit, samples, &count, &where);
    if (status != COMBO_DAC_INPUT_OK) {
        sample_status(editor, status, count, &where);
        SetFocus(editor->edit);
        if (where.sample)
            SendMessageW(editor->edit, EM_SETSEL, (WPARAM)where.offset,
                         (LPARAM)(where.offset + 1u));
        return;
    }
    if (format) {
        if (combo_dac_input_format(text, sizeof(text), samples, count))
            put(editor->edit, text);
        refresh(editor);
        SetFocus(editor->edit);
        return;
    }
    memcpy(editor->samples, samples, count);
    editor->count = count;
    editor->applied = 1;
    DestroyWindow(editor->window);
}

static int create_controls(DacEditor *editor)
{
    HFONT font = editor->font, mono = editor->mono;
    char initial[COMBO_DAC_INPUT_TEXT_CAPACITY] = "";
    HWND save, close, format, remove, hint, target_label;
    hint = control(editor, L"STATIC", "粘贴 1～32 个字节，支持 255、0FFH、0xFF。用空格、逗号或换行分隔。",
                   SS_NOPREFIX, 0, 0, 18, 16, 548, 42, font);
    editor->edit = control(editor, L"EDIT", "", WS_TABSTOP | WS_VSCROLL |
                           ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                           WS_EX_CLIENTEDGE, SAMPLES, 18, 58, 548, 120, mono);
    editor->status = control(editor, L"STATIC", "", SS_NOPREFIX, 0, STATUS,
                             18, 184, 548, 25, font);
    editor->timing = control(editor, L"STATIC", "", SS_NOPREFIX, 0, CURRENT,
                             18, 214, 548, 47, font);
    target_label = control(editor, L"STATIC", "目标周期（毫秒）", SS_NOPREFIX, 0, 0,
                           18, 268, 140, 26, font);
    editor->target = control(editor, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP,
                             WS_EX_CLIENTEDGE, TARGET, 163, 264, 99, 27, mono);
    editor->estimate = control(editor, L"STATIC", "", SS_NOPREFIX, 0, ESTIMATE,
                               18, 300, 548, 49, font);
    format = control(editor, L"BUTTON", "转为十六进制", BS_PUSHBUTTON | WS_TABSTOP,
                     0, FORMAT, 18, 363, 124, 30, font);
    remove = control(editor, L"BUTTON", "移除现有表", BS_PUSHBUTTON | WS_TABSTOP,
                     0, REMOVE, 151, 363, 105, 30, font);
    save = control(editor, L"BUTTON", "应用样点表", BS_DEFPUSHBUTTON | WS_TABSTOP,
                   0, IDOK, 342, 363, 120, 30, font);
    close = control(editor, L"BUTTON", "取消", BS_PUSHBUTTON | WS_TABSTOP,
                    0, IDCANCEL, 472, 363, 94, 30, font);
    if (!hint || !editor->edit || !editor->status || !editor->timing || !target_label ||
        !editor->target || !editor->estimate || !format || !remove || !save || !close)
        return 0;
    theme_role(save, THEME_ROLE_PRIMARY);
    EnableWindow(remove, editor->count != 0);
    SendMessageW(editor->edit, EM_LIMITTEXT, 32767, 0);
    SendMessageW(editor->target, EM_LIMITTEXT, 35, 0);
    if (editor->count && combo_dac_input_format(initial, sizeof(initial), editor->samples, editor->count))
        put(editor->edit, initial);
    refresh(editor);
    return 1;
}

static LRESULT CALLBACK editor_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    DacEditor *editor = (DacEditor *)GetWindowLongPtrW(window, GWLP_USERDATA);
    LRESULT result;
    if (message == WM_NCCREATE) {
        editor = (DacEditor *)((CREATESTRUCTW *)lparam)->lpCreateParams;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)editor);
        editor->window = window;
    }
    if (theme_handle(window, message, wparam, lparam, &result)) return result;
    if (message == WM_CREATE) return create_controls(editor) ? 0 : -1;
    if (message == WM_COMMAND && editor) {
        switch (LOWORD(wparam)) {
        case SAMPLES: case TARGET:
            if (HIWORD(wparam) == EN_CHANGE && editor->estimate) refresh(editor);
            return 0;
        case FORMAT: save_table(editor, 1); return 0;
        case IDOK: save_table(editor, 0); return 0;
        case REMOVE:
            if (!editor->count) return 0;
            editor->count = 0;
            editor->applied = 1;
            DestroyWindow(window);
            return 0;
        case IDCANCEL: DestroyWindow(window); return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static int register_editor(HINSTANCE instance)
{
    static int registered;
    WNDCLASSW cls;
    if (registered) return 1;
    memset(&cls, 0, sizeof(cls));
    cls.lpfnWndProc = editor_proc;
    cls.hInstance = instance;
    cls.lpszClassName = class_name;
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    registered = RegisterClassW(&cls) != 0;
    return registered;
}

int combo_dac_editor_open(HWND owner, HINSTANCE instance, HFONT font, HFONT mono,
                          unsigned char *samples, unsigned *count,
                          const ComboDacEditorRate *rate)
{
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    const DWORD extended = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    DacEditor editor;
    RECT area, size;
    HWND window;
    MSG message;
    int width, height, next = 1, restore_owner;
    if (!owner || !samples || !count || *count > COMBO_DAC_PLAY_MAX_SAMPLES ||
        !register_editor(instance))
        return -1;
    memset(&editor, 0, sizeof(editor));
    editor.instance = instance;
    editor.font = font;
    editor.mono = mono;
    editor.count = *count;
    memcpy(editor.samples, samples, editor.count);
    if (rate && rate->period_ms <= DAC_MAX_INTERVAL_MS) editor.rate = *rate;
    SetRect(&size, 0, 0, 584, 409);
    AdjustWindowRectEx(&size, style, FALSE, extended);
    width = size.right - size.left;
    height = size.bottom - size.top;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    {
        WCHAR title[32];
        to_wide("DAC 样点表", title, sizeof(title) / sizeof(title[0]));
        window = CreateWindowExW(extended, class_name, title, style,
                                 area.left + (area.right - area.left - width) / 2,
                                 area.top + (area.bottom - area.top - height) / 2,
                                 width, height, owner, NULL, instance, &editor);
    }
    if (!window) return -1;
    restore_owner = IsWindowEnabled(owner);
    if (restore_owner) EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    SetFocus(editor.edit);
    while (IsWindow(window) && (next = GetMessageW(&message, NULL, 0, 0)) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (IsWindow(window)) DestroyWindow(window);
    if (restore_owner && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
    }
    if (!next) PostQuitMessage((int)message.wParam);
    if (next < 0) return -1;
    if (editor.applied) {
        memset(samples, 0, COMBO_DAC_PLAY_MAX_SAMPLES);
        memcpy(samples, editor.samples, editor.count);
        *count = editor.count;
    }
    return editor.applied;
}
