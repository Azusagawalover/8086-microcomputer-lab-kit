#define WIN32_LEAN_AND_MEAN
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include "theme.h"

#include <stdlib.h>
#include <string.h>

enum { TK_STATIC = 1, TK_EDIT, TK_BUTTON, TK_COMBO, TK_LIST };

typedef LONG (WINAPI *SetThemeProc)(HWND, LPCWSTR, LPCWSTR);

typedef struct ThemeControl {
    HWND window;
    WNDPROC original;
    int kind;
    int role;
    int hover;
    struct ThemeControl *next;
} ThemeControl;

typedef struct {
    COLORREF background;
    COLORREF surface;
    COLORREF editor;
    COLORREF readonly_surface;
    COLORREF text;
    COLORREF muted;
    COLORREF disabled;
    COLORREF border;
    COLORREF hover;
    COLORREF pressed;
    COLORREF accent;
    COLORREF primary;
    COLORREF primary_hover;
    COLORREF primary_pressed;
    COLORREF error;
    COLORREF scroll_thumb;
} ThemePalette;

static const WCHAR state_name[] = L"MicroASM.NativeTheme.State";
static ThemePalette palette;
static HBRUSH background_brush;
static HBRUSH surface_brush;
static HBRUSH editor_brush;
static HBRUSH readonly_brush;
static ThemeControl *controls;
static HMODULE theme_library;
static SetThemeProc set_window_theme;
static int initialized;

static LRESULT CALLBACK theme_proc(HWND, UINT, WPARAM, LPARAM);

static ThemePalette make_palette(int dark)
{
    ThemePalette colors;
    if (dark) {
        colors.background = RGB(15, 20, 28);
        colors.surface = RGB(24, 33, 45);
        colors.editor = RGB(18, 25, 35);
        colors.readonly_surface = RGB(20, 28, 39);
        colors.text = RGB(230, 237, 247);
        colors.muted = RGB(164, 180, 200);
        colors.disabled = RGB(112, 127, 148);
        colors.border = RGB(63, 80, 102);
        colors.hover = RGB(34, 47, 65);
        colors.pressed = RGB(40, 58, 81);
        colors.accent = RGB(94, 165, 255);
        colors.primary = RGB(43, 105, 209);
        colors.primary_hover = RGB(59, 126, 237);
        colors.primary_pressed = RGB(28, 80, 168);
        colors.error = RGB(255, 143, 143);
        colors.scroll_thumb = RGB(78, 98, 123);
    } else {
        colors.background = RGB(238, 242, 247);
        colors.surface = RGB(255, 255, 255);
        colors.editor = RGB(255, 255, 255);
        colors.readonly_surface = RGB(246, 248, 251);
        colors.text = RGB(23, 43, 77);
        colors.muted = RGB(67, 87, 116);
        colors.disabled = RGB(122, 135, 153);
        colors.border = RGB(173, 186, 202);
        colors.hover = RGB(229, 237, 249);
        colors.pressed = RGB(213, 226, 244);
        colors.accent = RGB(34, 92, 187);
        colors.primary = RGB(34, 92, 187);
        colors.primary_hover = RGB(47, 106, 203);
        colors.primary_pressed = RGB(25, 73, 145);
        colors.error = RGB(180, 35, 24);
        colors.scroll_thumb = RGB(166, 181, 201);
    }
    return colors;
}

COLORREF theme_background(void)
{
    return palette.background;
}

COLORREF theme_foreground(int role)
{
    if (role == THEME_ROLE_MUTED) return palette.muted;
    if (role == THEME_ROLE_ACCENT) return palette.accent;
    if (role == THEME_ROLE_ERROR) return palette.error;
    if (role == THEME_ROLE_PRIMARY) return RGB(255, 255, 255);
    return palette.text;
}

static ThemeControl *control_state(HWND window)
{
    return (ThemeControl *)GetPropW(window, state_name);
}

static void fill_color(HDC dc, const RECT *rectangle, COLORREF color)
{
    HBRUSH brush;
    brush = CreateSolidBrush(color);
    if (brush == NULL) return;
    FillRect(dc, rectangle, brush);
    DeleteObject(brush);
}

static void outline(HDC dc, const RECT *rectangle, COLORREF color)
{
    HBRUSH brush;
    brush = CreateSolidBrush(color);
    if (brush == NULL) return;
    FrameRect(dc, rectangle, brush);
    DeleteObject(brush);
}

static void rounded(HDC dc, const RECT *rectangle, COLORREF fill, COLORREF edge)
{
    HBRUSH brush;
    HBRUSH old_brush;
    HPEN pen;
    HPEN old_pen;
    brush = CreateSolidBrush(fill);
    pen = CreatePen(PS_SOLID, 1, edge);
    if (brush == NULL || pen == NULL) {
        if (brush != NULL) DeleteObject(brush);
        if (pen != NULL) DeleteObject(pen);
        return;
    }
    old_brush = (HBRUSH)SelectObject(dc, brush);
    old_pen = (HPEN)SelectObject(dc, pen);
    RoundRect(dc, rectangle->left, rectangle->top,
              rectangle->right, rectangle->bottom, 7, 7);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
}

static HFONT select_font(HWND window, HDC dc)
{
    HFONT font;
    font = (HFONT)SendMessageW(window, WM_GETFONT, 0, 0);
    if (font == NULL) font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    return (HFONT)SelectObject(dc, font);
}

static WCHAR *window_text(HWND window)
{
    int length;
    WCHAR *text;
    length = GetWindowTextLengthW(window);
    if (length < 0 || length > 32767) length = 0;
    text = (WCHAR *)malloc(((size_t)length + 1u) * sizeof(WCHAR));
    if (text == NULL) return NULL;
    text[0] = 0;
    GetWindowTextW(window, text, length + 1);
    return text;
}

static void arrow(HDC dc, int x, int y, int direction, COLORREF color)
{
    HPEN pen;
    HPEN old;
    pen = CreatePen(PS_SOLID, 2, color);
    if (pen == NULL) return;
    old = (HPEN)SelectObject(dc, pen);
    if (direction == 0) {
        MoveToEx(dc, x - 4, y - 2, NULL);
        LineTo(dc, x, y + 2);
        LineTo(dc, x + 4, y - 2);
    } else if (direction == 1) {
        MoveToEx(dc, x - 4, y + 2, NULL);
        LineTo(dc, x, y - 2);
        LineTo(dc, x + 4, y + 2);
    } else if (direction == 2) {
        MoveToEx(dc, x + 2, y - 4, NULL);
        LineTo(dc, x - 2, y);
        LineTo(dc, x + 2, y + 4);
    } else {
        MoveToEx(dc, x - 2, y - 4, NULL);
        LineTo(dc, x + 2, y);
        LineTo(dc, x - 2, y + 4);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

static int is_check_button(HWND window)
{
    LONG_PTR type;
    type = GetWindowLongPtrW(window, GWL_STYLE) & BS_TYPEMASK;
    return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX ||
           type == BS_3STATE || type == BS_AUTO3STATE ||
           type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
}

static void paint_checkbox(ThemeControl *control, HDC dc, RECT area)
{
    RECT box;
    RECT label;
    RECT focus;
    WCHAR *text;
    HFONT old_font;
    HPEN pen;
    HPEN old_pen;
    COLORREF foreground;
    COLORREF box_fill;
    COLORREF edge;
    int enabled;
    int checked;
    int size;
    int center;
    enabled = IsWindowEnabled(control->window);
    checked = (int)SendMessageW(control->window, BM_GETCHECK, 0, 0);
    foreground = enabled ? theme_foreground(control->role) : palette.disabled;
    fill_color(dc, &area, palette.background);
    size = 17;
    if (area.bottom - area.top < size + 2) size = area.bottom - area.top - 2;
    if (size < 10) size = 10;
    center = (area.top + area.bottom) / 2;
    box.left = area.left + 2;
    box.top = center - size / 2;
    box.right = box.left + size;
    box.bottom = box.top + size;
    box_fill = checked != BST_UNCHECKED ? palette.primary : palette.surface;
    if (!enabled) box_fill = palette.readonly_surface;
    else if (control->hover && checked == BST_UNCHECKED) box_fill = palette.hover;
    edge = control->hover || GetFocus() == control->window ? palette.accent : palette.border;
    if (!enabled) edge = palette.border;
    rounded(dc, &box, box_fill, edge);
    if (checked != BST_UNCHECKED) {
        pen = CreatePen(PS_SOLID, 2, enabled ? RGB(255, 255, 255) : palette.disabled);
        if (pen != NULL) {
            old_pen = (HPEN)SelectObject(dc, pen);
            if (checked == BST_INDETERMINATE) {
                MoveToEx(dc, box.left + 4, center, NULL);
                LineTo(dc, box.right - 4, center);
            } else {
                MoveToEx(dc, box.left + 4, center, NULL);
                LineTo(dc, box.left + 7, center + 3);
                LineTo(dc, box.right - 3, center - 4);
            }
            SelectObject(dc, old_pen);
            DeleteObject(pen);
        }
    }
    label = area;
    label.left = box.right + 8;
    label.right -= 2;
    old_font = select_font(control->window, dc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, foreground);
    text = window_text(control->window);
    if (text != NULL) {
        DrawTextW(dc, text, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        free(text);
    }
    if (GetFocus() == control->window && enabled) {
        focus = area;
        focus.left = label.left - 2;
        InflateRect(&focus, -1, -3);
        SetBkColor(dc, palette.background);
        DrawFocusRect(dc, &focus);
    }
    SelectObject(dc, old_font);
}

static void paint_button(ThemeControl *control, HDC dc, RECT area)
{
    RECT face;
    RECT text_area;
    RECT focus;
    WCHAR *text;
    HFONT old_font;
    COLORREF fill;
    COLORREF edge;
    COLORREF foreground;
    int enabled;
    int pressed;
    int primary;
    if (is_check_button(control->window)) {
        paint_checkbox(control, dc, area);
        return;
    }
    enabled = IsWindowEnabled(control->window);
    pressed = ((unsigned)SendMessageW(control->window, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0u;
    primary = control->role == THEME_ROLE_PRIMARY;
    foreground = primary ? RGB(255, 255, 255) : theme_foreground(control->role);
    fill = primary ? palette.primary : palette.surface;
    if (control->hover) fill = primary ? palette.primary_hover : palette.hover;
    if (pressed) fill = primary ? palette.primary_pressed : palette.pressed;
    edge = primary ? fill : palette.border;
    if (GetFocus() == control->window || control->hover) edge = palette.accent;
    if (!enabled) {
        fill = palette.readonly_surface;
        edge = palette.border;
        foreground = palette.disabled;
    }
    fill_color(dc, &area, palette.background);
    face = area;
    InflateRect(&face, -1, -1);
    rounded(dc, &face, fill, edge);
    text_area = face;
    InflateRect(&text_area, -8, -2);
    if (pressed) OffsetRect(&text_area, 0, 1);
    old_font = select_font(control->window, dc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, foreground);
    text = window_text(control->window);
    if (text != NULL) {
        DrawTextW(dc, text, -1, &text_area,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        free(text);
    }
    if (GetFocus() == control->window && enabled) {
        focus = face;
        InflateRect(&focus, -4, -4);
        SetBkColor(dc, fill);
        DrawFocusRect(dc, &focus);
    }
    SelectObject(dc, old_font);
}

static void paint_combo(ThemeControl *control, HDC dc, RECT area)
{
    RECT face;
    RECT label;
    HFONT old_font;
    WCHAR *text;
    int selected;
    int length;
    int enabled;
    int arrow_width;
    COLORREF fill;
    COLORREF edge;
    COLORREF foreground;
    enabled = IsWindowEnabled(control->window);
    fill = enabled ? palette.surface : palette.readonly_surface;
    edge = control->hover || GetFocus() == control->window ||
           SendMessageW(control->window, CB_GETDROPPEDSTATE, 0, 0) ? palette.accent : palette.border;
    if (!enabled) edge = palette.border;
    foreground = enabled ? palette.text : palette.disabled;
    fill_color(dc, &area, palette.background);
    face = area;
    InflateRect(&face, -1, -1);
    rounded(dc, &face, fill, edge);
    arrow_width = 27;
    if (area.right - area.left < 60) arrow_width = 21;
    arrow(dc, area.right - arrow_width / 2 - 2, (area.top + area.bottom) / 2,
          0, enabled ? palette.muted : palette.disabled);
    selected = (int)SendMessageW(control->window, CB_GETCURSEL, 0, 0);
    length = selected == CB_ERR ? 0 : (int)SendMessageW(control->window, CB_GETLBTEXTLEN, selected, 0);
    if (length < 0 || length > 32767) length = 0;
    text = (WCHAR *)malloc(((size_t)length + 1u) * sizeof(WCHAR));
    old_font = select_font(control->window, dc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, foreground);
    if (text != NULL) {
        text[0] = 0;
        if (selected != CB_ERR && length != 0)
            SendMessageW(control->window, CB_GETLBTEXT, selected, (LPARAM)text);
        label = area;
        label.left += 10;
        label.right -= arrow_width;
        DrawTextW(dc, text, -1, &label,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        free(text);
    }
    SelectObject(dc, old_font);
}

static void paint_control(ThemeControl *control, HDC dc)
{
    RECT area;
    GetClientRect(control->window, &area);
    if (control->kind == TK_BUTTON) paint_button(control, dc, area);
    else if (control->kind == TK_COMBO) paint_combo(control, dc, area);
}

static void paint_buffered(ThemeControl *control, HDC dc)
{
    RECT area;
    HDC buffer;
    HBITMAP bitmap;
    HBITMAP old;
    int width;
    int height;
    GetClientRect(control->window, &area);
    width = area.right - area.left;
    height = area.bottom - area.top;
    if (width <= 0 || height <= 0) return;
    buffer = CreateCompatibleDC(dc);
    bitmap = CreateCompatibleBitmap(dc, width, height);
    if (buffer == NULL || bitmap == NULL) {
        if (bitmap != NULL) DeleteObject(bitmap);
        if (buffer != NULL) DeleteDC(buffer);
        paint_control(control, dc);
        return;
    }
    old = (HBITMAP)SelectObject(buffer, bitmap);
    paint_control(control, buffer);
    BitBlt(dc, 0, 0, width, height, buffer, 0, 0, SRCCOPY);
    SelectObject(buffer, old);
    DeleteObject(bitmap);
    DeleteDC(buffer);
}

static void paint_scrollbar(HWND window, HDC dc, RECT track, int vertical)
{
    SCROLLINFO info;
    RECT thumb;
    int arrow_size;
    int length;
    int range;
    int thumb_size;
    int position;
    COLORREF glyph;
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.fMask = SIF_ALL;
    if (!GetScrollInfo(window, vertical ? SB_VERT : SB_HORZ, &info)) return;
    fill_color(dc, &track, palette.readonly_surface);
    arrow_size = vertical ? track.right - track.left : track.bottom - track.top;
    length = (vertical ? track.bottom - track.top : track.right - track.left) - 2 * arrow_size;
    range = info.nMax - info.nMin + 1;
    glyph = IsWindowEnabled(window) && range > (int)info.nPage ? palette.muted : palette.disabled;
    if (vertical) {
        arrow(dc, (track.left + track.right) / 2, track.top + arrow_size / 2, 1, glyph);
        arrow(dc, (track.left + track.right) / 2, track.bottom - arrow_size / 2, 0, glyph);
    } else {
        arrow(dc, track.left + arrow_size / 2, (track.top + track.bottom) / 2, 2, glyph);
        arrow(dc, track.right - arrow_size / 2, (track.top + track.bottom) / 2, 3, glyph);
    }
    if (length <= 0 || range <= 0 || (int)info.nPage >= range) return;
    thumb_size = info.nPage != 0u ? (int)((double)length * info.nPage / range) : arrow_size;
    if (thumb_size < 16) thumb_size = 16;
    if (thumb_size > length) thumb_size = length;
    range -= info.nPage != 0u ? (int)info.nPage : 1;
    position = range > 0 ? (int)((double)(info.nPos - info.nMin) * (length - thumb_size) / range) : 0;
    if (position < 0) position = 0;
    if (position > length - thumb_size) position = length - thumb_size;
    thumb = track;
    if (vertical) {
        thumb.left += 4;
        thumb.right -= 4;
        thumb.top += arrow_size + position;
        thumb.bottom = thumb.top + thumb_size;
    } else {
        thumb.top += 4;
        thumb.bottom -= 4;
        thumb.left += arrow_size + position;
        thumb.right = thumb.left + thumb_size;
    }
    rounded(dc, &thumb, palette.scroll_thumb, palette.scroll_thumb);
}

static void paint_nonclient(ThemeControl *control)
{
    HDC dc;
    RECT window_rect;
    RECT client_rect;
    RECT track;
    POINT origin;
    LONG_PTR style;
    COLORREF edge;
    int width;
    int height;
    if (control->kind != TK_EDIT && control->kind != TK_LIST && control->kind != TK_COMBO) return;
    dc = GetWindowDC(control->window);
    if (dc == NULL) return;
    GetWindowRect(control->window, &window_rect);
    width = window_rect.right - window_rect.left;
    height = window_rect.bottom - window_rect.top;
    window_rect.left = window_rect.top = 0;
    window_rect.right = width;
    window_rect.bottom = height;
    edge = GetFocus() == control->window ? palette.accent : palette.border;
    if (!IsWindowEnabled(control->window)) edge = palette.border;
    outline(dc, &window_rect, edge);
    if (control->kind == TK_EDIT || control->kind == TK_LIST) {
        GetClientRect(control->window, &client_rect);
        origin.x = origin.y = 0;
        ClientToScreen(control->window, &origin);
        {
            RECT screen;
            GetWindowRect(control->window, &screen);
            origin.x -= screen.left;
            origin.y -= screen.top;
        }
        style = GetWindowLongPtrW(control->window, GWL_STYLE);
        if ((style & WS_VSCROLL) != 0) {
            track.left = origin.x + client_rect.right;
            track.right = width - 1;
            track.top = origin.y;
            track.bottom = origin.y + client_rect.bottom;
            if (track.right > track.left) paint_scrollbar(control->window, dc, track, 1);
        }
        if ((style & WS_HSCROLL) != 0) {
            track.left = origin.x;
            track.right = origin.x + client_rect.right;
            track.top = origin.y + client_rect.bottom;
            track.bottom = height - 1;
            if (track.bottom > track.top) paint_scrollbar(control->window, dc, track, 0);
        }
        if ((style & WS_VSCROLL) != 0 && (style & WS_HSCROLL) != 0) {
            track.left = origin.x + client_rect.right;
            track.top = origin.y + client_rect.bottom;
            track.right = width - 1;
            track.bottom = height - 1;
            fill_color(dc, &track, palette.readonly_surface);
        }
    }
    ReleaseDC(control->window, dc);
}

static void detach_control(ThemeControl *control)
{
    ThemeControl **cursor;
    cursor = &controls;
    while (*cursor != NULL && *cursor != control) cursor = &(*cursor)->next;
    if (*cursor == control) *cursor = control->next;
    RemovePropW(control->window, state_name);
    free(control);
}

static void color_control(ThemeControl *control, HDC dc)
{
    COLORREF foreground;
    foreground = IsWindowEnabled(control->window) ? theme_foreground(control->role) : palette.disabled;
    SetTextColor(dc, foreground);
    if (control->kind == TK_STATIC || control->kind == TK_BUTTON) {
        SetBkMode(dc, TRANSPARENT);
        SetBkColor(dc, palette.background);
    } else {
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, control->kind == TK_EDIT &&
                   (GetWindowLongPtrW(control->window, GWL_STYLE) & ES_READONLY) != 0 ?
                   palette.readonly_surface : palette.editor);
    }
}

static LRESULT CALLBACK theme_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    ThemeControl *control;
    WNDPROC original;
    LRESULT result;
    PAINTSTRUCT paint;
    HDC dc;
    TRACKMOUSEEVENT tracking;
    control = control_state(window);
    if (control == NULL) return DefWindowProcW(window, message, wparam, lparam);
    original = control->original;
    if (message == WM_NCDESTROY) {
        result = CallWindowProcW(original, window, message, wparam, lparam);
        control = control_state(window);
        if (control != NULL) detach_control(control);
        return result;
    }
    if ((control->kind == TK_BUTTON || control->kind == TK_COMBO) && initialized) {
        if (message == WM_PAINT) {
            dc = BeginPaint(window, &paint);
            paint_buffered(control, dc);
            EndPaint(window, &paint);
            return 0;
        }
        if (message == WM_PRINTCLIENT || message == WM_PRINT) {
            paint_buffered(control, (HDC)wparam);
            return 0;
        }
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_MOUSEMOVE && !control->hover && IsWindowEnabled(window)) {
            control->hover = 1;
            memset(&tracking, 0, sizeof(tracking));
            tracking.cbSize = sizeof(tracking);
            tracking.dwFlags = TME_LEAVE;
            tracking.hwndTrack = window;
            TrackMouseEvent(&tracking);
            InvalidateRect(window, NULL, FALSE);
        } else if (message == WM_MOUSELEAVE) {
            control->hover = 0;
            InvalidateRect(window, NULL, FALSE);
        }
    }
    if (message == WM_CTLCOLORLISTBOX && initialized) {
        SetTextColor((HDC)wparam, palette.text);
        SetBkColor((HDC)wparam, palette.surface);
        return (LRESULT)surface_brush;
    }
    result = CallWindowProcW(original, window, message, wparam, lparam);
    /* BUTTON notifications are synchronous. The host may destroy a modal
     * window (and this state) while the native procedure handles a click.
     */
    control = control_state(window);
    if (!initialized || control == NULL) return result;
    if (message == WM_PAINT || message == WM_NCPAINT ||
        message == WM_VSCROLL || message == WM_HSCROLL || message == WM_SIZE)
        paint_nonclient(control);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_ENABLE ||
        message == WM_SETTEXT || message == WM_SETFONT || message == BM_SETCHECK ||
        message == BM_SETSTATE || message == BM_CLICK || message == CB_SETCURSEL ||
        message == CB_SHOWDROPDOWN || message == WM_KEYDOWN || message == WM_KEYUP ||
        message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_THEMECHANGED) {
        InvalidateRect(window, NULL, FALSE);
        paint_nonclient(control);
    }
    return result;
}

static void register_control(HWND window, int kind)
{
    ThemeControl *control;
    LONG_PTR style;
    LONG_PTR extended;
    control = control_state(window);
    if (control != NULL) return;
    control = (ThemeControl *)calloc(1u, sizeof(*control));
    if (control == NULL) return;
    control->window = window;
    control->kind = kind;
    control->role = THEME_ROLE_DEFAULT;
    if (!SetPropW(window, state_name, (HANDLE)control)) {
        free(control);
        return;
    }
    control->original = (WNDPROC)SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)theme_proc);
    if (control->original == NULL) {
        RemovePropW(window, state_name);
        free(control);
        return;
    }
    control->next = controls;
    controls = control;
    if (set_window_theme != NULL) set_window_theme(window, L"", L"");
    if (kind == TK_EDIT || kind == TK_LIST) {
        style = GetWindowLongPtrW(window, GWL_STYLE);
        extended = GetWindowLongPtrW(window, GWL_EXSTYLE);
        SetWindowLongPtrW(window, GWL_STYLE, style | WS_BORDER);
        SetWindowLongPtrW(window, GWL_EXSTYLE, extended & ~WS_EX_CLIENTEDGE);
        SetWindowPos(window, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void theme_control(HWND window)
{
    WCHAR class_name[64];
    COMBOBOXINFO combo;
    HDC dc;
    HFONT old_font;
    TEXTMETRICW metrics;
    int kind;
    int selected_height;
    if (window == NULL || !IsWindow(window)) return;
    class_name[0] = 0;
    GetClassNameW(window, class_name, 64);
    kind = 0;
    if (lstrcmpiW(class_name, L"STATIC") == 0) kind = TK_STATIC;
    else if (lstrcmpiW(class_name, L"EDIT") == 0) kind = TK_EDIT;
    else if (lstrcmpiW(class_name, L"BUTTON") == 0) kind = TK_BUTTON;
    else if (lstrcmpiW(class_name, L"COMBOBOX") == 0) kind = TK_COMBO;
    else if (lstrcmpiW(class_name, L"COMBOLBOX") == 0 ||
             lstrcmpiW(class_name, L"LISTBOX") == 0) kind = TK_LIST;
    if (kind == 0) return;
    register_control(window, kind);
    if (kind == TK_COMBO) {
        dc = GetDC(window);
        if (dc != NULL) {
            old_font = select_font(window, dc);
            if (GetTextMetricsW(dc, &metrics)) {
                /* Classic Win7 adds six pixels outside the selection item.
                 * Keep the closed control within 24px compact rows. Our own
                 * painter centers text in that full closed client area.
                 */
                selected_height = metrics.tmHeight + 1;
                if (selected_height > 18) selected_height = 18;
                SendMessageW(window, CB_SETITEMHEIGHT, (WPARAM)-1, selected_height);
                SendMessageW(window, CB_SETITEMHEIGHT, 0, metrics.tmHeight + 8);
            }
            SelectObject(dc, old_font);
            ReleaseDC(window, dc);
        }
        memset(&combo, 0, sizeof(combo));
        combo.cbSize = sizeof(combo);
        if (GetComboBoxInfo(window, &combo) && combo.hwndList != NULL)
            register_control(combo.hwndList, TK_LIST);
    }
    InvalidateRect(window, NULL, FALSE);
}

void theme_role(HWND window, int role)
{
    ThemeControl *control;
    if (window == NULL) return;
    control = control_state(window);
    if (control == NULL) {
        theme_control(window);
        control = control_state(window);
    }
    if (control == NULL) return;
    if (role < THEME_ROLE_DEFAULT || role > THEME_ROLE_PRIMARY) role = THEME_ROLE_DEFAULT;
    control->role = role;
    InvalidateRect(window, NULL, FALSE);
}

#define ORDERED_COMBO_TAG 0x4D410000u
#define ORDERED_COMBO_GROUP 0x8000u
#define ORDERED_COMBO_VALUE 0x7FFFu

static int combo_ordered(ULONG_PTR data)
{
    return (data >> 16) == (ORDERED_COMBO_TAG >> 16);
}

void theme_combo_order_item(HWND combo, int row, int value, int new_group)
{
    ULONG_PTR data;
    if (row < 0 || value < 0 || (unsigned)value > ORDERED_COMBO_VALUE) return;
    data = ORDERED_COMBO_TAG | (unsigned)value;
    if (new_group && row) data |= ORDERED_COMBO_GROUP;
    SendMessageW(combo, CB_SETITEMDATA, row, (LPARAM)data);
}

static int combo_order_value_at(HWND combo, int row)
{
    ULONG_PTR data = (ULONG_PTR)SendMessageW(combo, CB_GETITEMDATA, row, 0);
    return combo_ordered(data) ? (int)(data & ORDERED_COMBO_VALUE) : row;
}

int theme_combo_order_value(HWND combo)
{
    int row = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return row >= 0 ? combo_order_value_at(combo, row) : row;
}

void theme_combo_order_select(HWND combo, int value)
{
    int count = (int)SendMessageW(combo, CB_GETCOUNT, 0, 0);
    int row;
    for (row = 0; row < count; ++row) {
        if (combo_order_value_at(combo, row) == value) {
            SendMessageW(combo, CB_SETCURSEL, row, 0);
            return;
        }
    }
    SendMessageW(combo, CB_SETCURSEL, (WPARAM)-1, 0);
}

static int draw_combo_item(DRAWITEMSTRUCT *item)
{
    ThemeControl *control;
    HFONT old_font;
    COLORREF fill;
    COLORREF foreground;
    RECT label;
    WCHAR *text;
    int length;
    int selected;
    int enabled;
    control = control_state(item->hwndItem);
    if (control == NULL || control->kind != TK_COMBO) return 0;
    selected = (item->itemState & ODS_SELECTED) != 0u;
    enabled = IsWindowEnabled(item->hwndItem) && (item->itemState & ODS_DISABLED) == 0u;
    fill = selected && enabled ? palette.primary : palette.surface;
    foreground = selected && enabled ? RGB(255, 255, 255) : palette.text;
    if (!enabled) foreground = palette.disabled;
    fill_color(item->hDC, &item->rcItem, fill);
    if (!(item->itemState & ODS_COMBOBOXEDIT) && combo_ordered(item->itemData) &&
        (item->itemData & ORDERED_COMBO_GROUP)) {
        RECT line = item->rcItem;
        line.left += 7;
        line.right -= 7;
        line.bottom = line.top + 1;
        fill_color(item->hDC, &line, selected ? palette.muted : palette.border);
    }
    if (item->itemID != (UINT)-1) {
        length = (int)SendMessageW(item->hwndItem, CB_GETLBTEXTLEN, item->itemID, 0);
        if (length < 0 || length > 32767) length = 0;
        text = (WCHAR *)malloc(((size_t)length + 1u) * sizeof(WCHAR));
        if (text != NULL) {
            text[0] = 0;
            if (length != 0) SendMessageW(item->hwndItem, CB_GETLBTEXT, item->itemID, (LPARAM)text);
            old_font = select_font(item->hwndItem, item->hDC);
            SetBkMode(item->hDC, TRANSPARENT);
            SetTextColor(item->hDC, foreground);
            label = item->rcItem;
            label.left += 9;
            label.right -= 7;
            DrawTextW(item->hDC, text, -1, &label,
                      DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(item->hDC, old_font);
            free(text);
        }
    }
    return 1;
}

int theme_handle(HWND host, UINT message, WPARAM wparam, LPARAM lparam, LRESULT *result)
{
    ThemeControl *control;
    RECT area;
    HDC dc;
    DRAWITEMSTRUCT *item;
    MEASUREITEMSTRUCT *measure;
    HWND child;
    HFONT old_font;
    TEXTMETRICW metrics;
    HBRUSH brush;
    if (!initialized || result == NULL) return 0;
    if (message == WM_ERASEBKGND) {
        GetClientRect(host, &area);
        FillRect((HDC)wparam, &area, background_brush);
        *result = 1;
        return 1;
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT ||
        message == WM_CTLCOLORBTN || message == WM_CTLCOLORLISTBOX ||
        message == WM_CTLCOLORDLG) {
        control = control_state((HWND)lparam);
        dc = (HDC)wparam;
        brush = background_brush;
        if (control != NULL) {
            color_control(control, dc);
            if (control->kind == TK_EDIT) {
                if ((GetWindowLongPtrW(control->window, GWL_STYLE) & ES_READONLY) != 0)
                    brush = readonly_brush;
                else brush = editor_brush;
            } else if (control->kind == TK_LIST || control->kind == TK_COMBO) {
                SetBkColor(dc, palette.surface);
                brush = surface_brush;
            }
        } else {
            SetTextColor(dc, palette.text);
            SetBkColor(dc, palette.background);
            SetBkMode(dc, TRANSPARENT);
        }
        *result = (LRESULT)brush;
        return 1;
    }
    if (message == WM_DRAWITEM) {
        item = (DRAWITEMSTRUCT *)lparam;
        if (item != NULL && item->CtlType == ODT_COMBOBOX && draw_combo_item(item)) {
            *result = TRUE;
            return 1;
        }
    }
    if (message == WM_MEASUREITEM) {
        measure = (MEASUREITEMSTRUCT *)lparam;
        if (measure != NULL && measure->CtlType == ODT_COMBOBOX) {
            child = GetDlgItem(host, (int)measure->CtlID);
            dc = GetDC(child != NULL ? child : host);
            if (dc != NULL) {
                old_font = select_font(child != NULL ? child : host, dc);
                if (GetTextMetricsW(dc, &metrics)) measure->itemHeight = metrics.tmHeight + 8;
                SelectObject(dc, old_font);
                ReleaseDC(child != NULL ? child : host, dc);
            }
            if (measure->itemHeight < 20u) measure->itemHeight = 24u;
            *result = TRUE;
            return 1;
        }
    }
    return 0;
}

void theme_set(int dark)
{
    ThemePalette colors;
    HBRUSH new_background;
    HBRUSH new_surface;
    HBRUSH new_editor;
    HBRUSH new_readonly;
    ThemeControl *control;
    HWND parent;
    colors = make_palette(dark != 0);
    new_background = CreateSolidBrush(colors.background);
    new_surface = CreateSolidBrush(colors.surface);
    new_editor = CreateSolidBrush(colors.editor);
    new_readonly = CreateSolidBrush(colors.readonly_surface);
    if (new_background == NULL || new_surface == NULL || new_editor == NULL || new_readonly == NULL) {
        if (new_background != NULL) DeleteObject(new_background);
        if (new_surface != NULL) DeleteObject(new_surface);
        if (new_editor != NULL) DeleteObject(new_editor);
        if (new_readonly != NULL) DeleteObject(new_readonly);
        return;
    }
    if (background_brush != NULL) DeleteObject(background_brush);
    if (surface_brush != NULL) DeleteObject(surface_brush);
    if (editor_brush != NULL) DeleteObject(editor_brush);
    if (readonly_brush != NULL) DeleteObject(readonly_brush);
    palette = colors;
    background_brush = new_background;
    surface_brush = new_surface;
    editor_brush = new_editor;
    readonly_brush = new_readonly;
    initialized = 1;
    control = controls;
    while (control != NULL) {
        if (IsWindow(control->window)) {
            InvalidateRect(control->window, NULL, TRUE);
            RedrawWindow(control->window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
            parent = GetParent(control->window);
            if (parent != NULL) InvalidateRect(parent, NULL, TRUE);
        }
        control = control->next;
    }
}

int theme_init(int dark)
{
    WCHAR system_path[MAX_PATH];
    UINT length;
    if (theme_library == NULL) {
        length = GetSystemDirectoryW(system_path, MAX_PATH);
        if (length != 0u && length < MAX_PATH - 14u) {
            lstrcatW(system_path, L"\\uxtheme.dll");
            theme_library = LoadLibraryW(system_path);
            if (theme_library != NULL)
                set_window_theme = (SetThemeProc)GetProcAddress(theme_library, "SetWindowTheme");
        }
    }
    theme_set(dark);
    return initialized;
}

void theme_free(void)
{
    ThemeControl *control;
    ThemeControl *next;
    initialized = 0;
    control = controls;
    while (control != NULL) {
        next = control->next;
        if (IsWindow(control->window)) {
            SetWindowLongPtrW(control->window, GWLP_WNDPROC, (LONG_PTR)control->original);
            RemovePropW(control->window, state_name);
        }
        free(control);
        control = next;
    }
    controls = NULL;
    if (background_brush != NULL) DeleteObject(background_brush);
    if (surface_brush != NULL) DeleteObject(surface_brush);
    if (editor_brush != NULL) DeleteObject(editor_brush);
    if (readonly_brush != NULL) DeleteObject(readonly_brush);
    background_brush = surface_brush = editor_brush = readonly_brush = NULL;
    if (theme_library != NULL) FreeLibrary(theme_library);
    theme_library = NULL;
    set_window_theme = NULL;
}
