#ifndef MICROASM_THEME_H
#define MICROASM_THEME_H

#include <windows.h>

enum {
    THEME_ROLE_DEFAULT = 0,
    THEME_ROLE_MUTED,
    THEME_ROLE_HEADING,
    THEME_ROLE_ACCENT,
    THEME_ROLE_ERROR,
    THEME_ROLE_PRIMARY
};

/* UI-thread-only. All APIs used by this implementation are available on Win7.
 * Call theme_control after creating a control and selecting its font.
 * Combo boxes should use CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED |
 * CBS_HASSTRINGS, so their dropdown rows are drawn by theme_handle.
 * Button/checkbox styles and BM_GETCHECK/BM_SETCHECK are preserved.
 */
int theme_init(int dark);
void theme_set(int dark);
void theme_free(void);
void theme_control(HWND control);
void theme_role(HWND control, int role);
int theme_handle(HWND host, UINT message, WPARAM wparam, LPARAM lparam,
                 LRESULT *result);

/* Keep stored option IDs independent of visible dropdown rows. */
void theme_combo_order_item(HWND combo, int row, int value, int new_group);
int theme_combo_order_value(HWND combo);
void theme_combo_order_select(HWND combo, int value);

/* Palette access for any additional host-drawn text or background. */
COLORREF theme_background(void);
COLORREF theme_foreground(int role);

#endif
