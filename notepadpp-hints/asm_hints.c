#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <string.h>

#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#endif

/* Notepad++ plugin messages and Scintilla's read-only completion queries. */
#define NPPM_GETCURRENTSCINTILLA (WM_USER + 1004)
#define NPPM_GETCURRENTLANGTYPE (WM_USER + 1005)
#define NPPM_ISDARKMODEENABLED (WM_USER + 1107)
#define NPPN_READY 1001
#define NPPN_SHUTDOWN 1009
#define L_ASM 32
#define SCI_AUTOCACTIVE 2102
#define SCI_AUTOCPOSSTART 2103
#define SCI_AUTOCGETCURRENTTEXT 2610
#define SCI_POINTXFROMPOSITION 2164
#define SCI_POINTYFROMPOSITION 2165
#define SCI_TEXTHEIGHT 2279

typedef struct {
    HWND host, main_editor, second_editor;
} NppData;

typedef struct {
    WCHAR name[64];
    void (__cdecl *command)(void);
    int id;
    BYTE checked;
    void *shortcut;
} FuncItem;

static const struct {
    const char *name, *note;
} hints[] = {
#include "hints.inc"
};

static const WCHAR popup_class[] = L"AsmCompletionHint";
static NppData npp;
static HWND popup;
static HFONT font;
static UINT_PTR timer;
static int enabled = 1, dark;
static char last_word[96];

static void hide_hint(void)
{
    if (popup && IsWindowVisible(popup)) ShowWindow(popup, SW_HIDE);
    last_word[0] = 0;
}

static LRESULT CALLBACK popup_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_PAINT) {
        RECT area;
        PAINTSTRUCT paint;
        WCHAR text[192];
        HDC dc = BeginPaint(window, &paint);
        HBRUSH background = CreateSolidBrush(dark ? RGB(34, 42, 54) : RGB(253, 251, 233));
        HBRUSH border = CreateSolidBrush(dark ? RGB(110, 133, 158) : RGB(138, 128, 94));
        HGDIOBJ previous = SelectObject(dc, font);
        GetClientRect(window, &area);
        FillRect(dc, &area, background);
        FrameRect(dc, &area, border);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, dark ? RGB(236, 241, 247) : RGB(34, 37, 40));
        InflateRect(&area, -10, -6);
        GetWindowTextW(window, text, sizeof(text) / sizeof(text[0]));
        DrawTextW(dc, text, -1, &area, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, previous);
        DeleteObject(background);
        DeleteObject(border);
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    return DefWindowProcW(window, message, wparam, lparam);
}

static int create_popup(void)
{
    HINSTANCE instance = GetModuleHandleW(L"AsmCompletionHints.dll");
    WNDCLASSW window_class;
    HDC dc;
    int font_height;
    if (!instance) return 0;
    memset(&window_class, 0, sizeof(window_class));
    window_class.hInstance = instance;
    window_class.lpfnWndProc = popup_proc;
    window_class.lpszClassName = popup_class;
    if (!RegisterClassW(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 0;
    dc = GetDC(npp.host);
    font_height = dc ? MulDiv(10, GetDeviceCaps(dc, LOGPIXELSY), 72) : 14;
    if (dc) ReleaseDC(npp.host, dc);
    font = CreateFontW(-font_height, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                       DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    if (!font) return 0;
    popup = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
                            popup_class, L"", WS_POPUP, 0, 0, 1, 1,
                            npp.host, NULL, instance, NULL);
    if (!popup) {
        DeleteObject(font);
        font = NULL;
    }
    return popup != NULL;
}

static void display_hint(HWND editor, const char *word, const char *note)
{
    WCHAR text[192], wide_word[96];
    POINT anchor;
    RECT measure, location;
    MONITORINFO monitor;
    HDC dc;
    HGDIOBJ previous;
    LRESULT start;
    int name_length, width, height, x, y;
    if (!popup && !create_popup()) return;
    name_length = MultiByteToWideChar(CP_UTF8, 0, word, -1, wide_word, 96);
    if (name_length <= 0) return;
    lstrcpyW(text, wide_word);
    lstrcatW(text, L"  \x00b7  ");
    name_length = lstrlenW(text);
    if (!MultiByteToWideChar(CP_UTF8, 0, note, -1, text + name_length, 192 - name_length))
        return;
    start = SendMessageW(editor, SCI_AUTOCPOSSTART, 0, 0);
    anchor.x = (LONG)SendMessageW(editor, SCI_POINTXFROMPOSITION, 0, start);
    anchor.y = (LONG)SendMessageW(editor, SCI_POINTYFROMPOSITION, 0, start);
    ClientToScreen(editor, &anchor);
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    SetRect(&measure, 0, 0, 460, 0);
    dc = GetDC(popup);
    if (!dc) return;
    previous = SelectObject(dc, font);
    DrawTextW(dc, text, -1, &measure, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, previous);
    ReleaseDC(popup, dc);
    width = measure.right + 20;
    height = measure.bottom + 12;
    x = anchor.x;
    y = anchor.y - height - 4;
    if (y < monitor.rcWork.top)
        y = anchor.y + (int)SendMessageW(editor, SCI_TEXTHEIGHT, 0, 0) + 160;
    if (x + width > monitor.rcWork.right) x = monitor.rcWork.right - width;
    if (x < monitor.rcWork.left) x = monitor.rcWork.left;
    if (y + height > monitor.rcWork.bottom) y = monitor.rcWork.bottom - height;
    if (y < monitor.rcWork.top) y = monitor.rcWork.top;
    dark = (int)SendMessageW(npp.host, NPPM_ISDARKMODEENABLED, 0, 0);
    if (strcmp(last_word, word)) {
        strcpy(last_word, word);
        SetWindowTextW(popup, text);
        InvalidateRect(popup, NULL, FALSE);
    }
    GetWindowRect(popup, &location);
    if (!IsWindowVisible(popup) || location.left != x || location.top != y ||
        location.right - location.left != width || location.bottom - location.top != height)
        SetWindowPos(popup, HWND_TOP, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static VOID CALLBACK follow_completion(HWND unused, UINT message, UINT_PTR id, DWORD tick)
{
    HWND editor;
    int lang = -1, view = -1;
    char word[sizeof(last_word)];
    LRESULT length;
    unsigned i;
    (void)unused;
    (void)message;
    (void)id;
    (void)tick;
    if (enabled && IsWindowVisible(npp.host) && !IsIconic(npp.host) &&
        SendMessageW(npp.host, NPPM_GETCURRENTLANGTYPE, 0, (LPARAM)&lang) && lang == L_ASM &&
        SendMessageW(npp.host, NPPM_GETCURRENTSCINTILLA, 0, (LPARAM)&view) &&
        (view == 0 || view == 1)) {
        editor = view == 0 ? npp.main_editor : npp.second_editor;
        if (SendMessageW(editor, SCI_AUTOCACTIVE, 0, 0)) {
            length = SendMessageW(editor, SCI_AUTOCGETCURRENTTEXT, 0, 0);
            if (length > 0 && length < sizeof(word)) {
                SendMessageW(editor, SCI_AUTOCGETCURRENTTEXT, 0, (LPARAM)word);
                word[length] = 0;
                for (i = 0; i < sizeof(hints) / sizeof(hints[0]); ++i) {
                    if (lstrcmpiA(word, hints[i].name)) continue;
                    display_hint(editor, hints[i].name, hints[i].note);
                    return;
                }
            }
        }
    }
    hide_hint();
}

static void toggle_hints(void);
static FuncItem menu[] = {{L"\x663e\x793a\x6c47\x7f16\x8865\x5168\x91ca\x4e49", toggle_hints, 0, 1, NULL}};

static void toggle_hints(void)
{
    enabled = !enabled;
    CheckMenuItem(GetMenu(npp.host), menu[0].id, MF_BYCOMMAND | (enabled ? MF_CHECKED : MF_UNCHECKED));
    if (!enabled) hide_hint();
}

__declspec(dllexport) void setInfo(NppData data) { npp = data; }
__declspec(dllexport) const WCHAR *getName(void) { return L"8086 ASM Hints"; }
__declspec(dllexport) BOOL isUnicode(void) { return TRUE; }
__declspec(dllexport) FuncItem *getFuncsArray(int *count) { *count = 1; return menu; }

__declspec(dllexport) void beNotified(NMHDR *notice)
{
    if (notice->code == NPPN_READY) {
        timer = SetTimer(NULL, 0, 70, follow_completion);
    } else if (notice->code == NPPN_SHUTDOWN) {
        if (timer) KillTimer(NULL, timer);
        if (popup) DestroyWindow(popup);
        if (font) DeleteObject(font);
    }
}

__declspec(dllexport) LRESULT messageProc(UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)message;
    (void)wparam;
    (void)lparam;
    return TRUE;
}
