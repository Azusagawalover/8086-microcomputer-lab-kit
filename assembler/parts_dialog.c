#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include "parts.h"
#include "theme.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#endif
#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x00000080
#endif

#define PART_ID_LIST 330
#define PART_ID_MODE 331
#define PART_ID_NUMBER 340
#define PART_ID_CHOICE 360
#define PART_ID_TEXT 380
#define PART_ID_RESET 390
#define PART_ID_STATUS 391
#define PART_ID_CUSTOM 392
#define PART_ID_PLAYLIST 393
#define PART_COMBO_STYLE (CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP)

typedef struct {
    HWND window, list, mode, intro, heading, mode_label, status, reset, custom, playlist, apply, cancel;
    HWND field_label[PART_FIELDS], number[PART_FIELDS], choice[PART_FIELDS];
    HWND text_label[2], text[2];
    HFONT font, code_font;
    unsigned module_mask;
    PartsProfile draft;
    PartChoice dac_switch_draft;
    int shown, applied, has_dac_switch_draft;
} PartDialog;

static const WCHAR part_dialog_class[] = L"MicroASMPartsDialog";

static int part_has_custom(const PartsProfile *profile, int part);
static void part_clear_custom(PartsProfile *profile, int part);

static void wide_text(const char *source, WCHAR *wide, int capacity)
{
    if (!source || !MultiByteToWideChar(CP_UTF8, 0, source, -1, wide, capacity))
        wide[0] = L'\0';
}

static void tell(HWND control, const char *text)
{
    WCHAR wide[384];
    wide_text(text, wide, sizeof(wide) / sizeof(wide[0]));
    SetWindowTextW(control, wide);
}

static HWND part_control(PartDialog *dialog, const WCHAR *class_name, const WCHAR *title,
                         DWORD style, DWORD extended, int id, HFONT font)
{
    HWND child = CreateWindowExW(extended, class_name, title, WS_CHILD | style,
                                 0, 0, 1, 1, dialog->window, (HMENU)(INT_PTR)id,
                                 GetModuleHandleW(NULL), NULL);
    if (child) {
        SendMessageW(child, WM_SETFONT, (WPARAM)font, FALSE);
        theme_control(child);
    }
    return child;
}

static void position(HWND control, int x, int y, int width, int height, int visible)
{
    if (visible)
        MoveWindow(control, x, y, width, height, TRUE);
    ShowWindow(control, visible ? SW_SHOWNA : SW_HIDE);
}

static int field_used(unsigned modes, int mode)
{
    return mode > 0 && mode < 32 && (modes & (1u << mode)) != 0;
}

static int add_combo_item(HWND combo, const char *text, size_t size)
{
    WCHAR wide[384];
    int length;
    length = MultiByteToWideChar(CP_UTF8, 0, text, (int)size,
                                 wide, sizeof(wide) / sizeof(wide[0]) - 1);
    wide[length] = L'\0';
    return (int)SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)wide);
}

static void set_items(HWND combo, const char *items, int value)
{
    const char *end;
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    if (!items || !*items) return;
    do {
        end = strchr(items, '|');
        if (!end) end = items + strlen(items);
        add_combo_item(combo, items, (size_t)(end - items));
        items = *end ? end + 1 : end;
    } while (*items);
    if (SendMessageW(combo, CB_SETCURSEL, value, 0) == CB_ERR)
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
}

/* The order only changes the display. Values are still the IDs stored in projects. */
enum { PART_GROUP_BREAK = -1, PART_GROUP_END = -2 };

static void set_ordered_items(HWND combo, const char *items, int value, const signed char *order)
{
    enum { OPTION_LIMIT = PAK_COUNT };
    const char *labels[OPTION_LIMIT], *end;
    size_t lengths[OPTION_LIMIT];
    int shown[OPTION_LIMIT] = {0};
    const char *source = items;
    int count = 0, index, row, group = 0;
    if (!order) {
        set_items(combo, items, value);
        return;
    }
    while (*items && count < OPTION_LIMIT) {
        end = strchr(items, '|');
        if (!end) end = items + strlen(items);
        labels[count] = items;
        lengths[count++] = (size_t)(end - items);
        items = *end ? end + 1 : end;
    }
    if (*items) {
        set_items(combo, source, value);
        return;
    }
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (; *order != PART_GROUP_END; ++order) {
        index = *order;
        if (index == PART_GROUP_BREAK) {
            group = 1;
            continue;
        }
        if (index < 0 || index >= count || shown[index]) continue;
        row = add_combo_item(combo, labels[index], lengths[index]);
        if (row >= 0) theme_combo_order_item(combo, row, index, group);
        shown[index] = 1;
        group = 0;
    }
    /* Newly added values stay usable until an appropriate group is assigned. */
    for (index = 0, group = 1; index < count; ++index) {
        if (shown[index]) continue;
        row = add_combo_item(combo, labels[index], lengths[index]);
        if (row >= 0) theme_combo_order_item(combo, row, index, group);
        group = 0;
    }
    theme_combo_order_select(combo, value);
    if (theme_combo_order_value(combo) == CB_ERR)
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
}

static const signed char *part_mode_order(int part)
{
    static const signed char ppi[] = {0,-1,1,2,3,4,6,-1,5,7,-2};
    static const signed char pit[] = {0,-1,1,4,-1,2,3,6,7,-1,5,-2};
    static const signed char pic[] = {0,-1,1,2,6,-1,3,4,5,-2};
    static const signed char seg[] = {
        0,-1,1,3,2,PART_SEG_ADC_VOLTAGE,4,15,5,8,16,17,
        -1,6,7,9,10,11,PART_SEG_RING,PART_SEG_BOUNCE,-1,12,13,14,-2
    };
    static const signed char key[] = {0,7,PART_KEY_NUMBER,-1,1,2,3,4,-1,5,6,-2};
    static const signed char adc[] = {0,-1,1,2,PART_ADC_QUERY_PC4,3,-2};
    static const signed char dac[] = {
        0,-1,1,2,3,PART_DAC_DUTY,4,PART_DAC_ASYM_TRIANGLE,5,PART_DAC_HALF_RECTIFIED,PART_DAC_TRAPEZOID,
        -1,6,8,-1,PART_DAC_SWITCH_MAP,7,9,10,-1,11,12,13,-2
    };
    static const signed char sram[] = {0,-1,1,2,3,4,-1,8,5,6,7,-1,9,-2};
    static const signed char led[] = {0,-1,1,2,9,5,13,14,-1,3,4,11,12,-1,6,15,10,7,8,-2};
    static const signed char tdx[] = {0,-1,1,2,5,-1,3,4,-2};
    static const signed char *const orders[PART_COUNT] = {
        ppi, pit, pic, seg, key, adc, dac, sram, NULL, led, NULL, NULL, tdx, NULL
    };
    return orders[part];
}

static const signed char *part_field_order(int part, int field)
{
    static const signed char pa[] = {0,-1,1,3,5,-1,2,4,6,-2};
    static const signed char pc[] = {0,-1,1,2,4,-1,3,5,-2};
    static const signed char led_trigger[] = {0,5,-1,1,2,3,-1,4,-2};
    static const signed char tdx_trigger[] = {0,1,-1,5,-1,2,-1,3,4,-2};
    static const signed char link_event[] = {0,-1,1,2,3,-1,4,5,6,7,8,-2};
    static const signed char link_action[] = {0,1,5,-1,10,4,-1,2,3,6,-1,7,8,-1,11,9,-2};
    if (part == PART_PPI && field == 0) return pa;
    if (part == PART_PPI && field == 2) return pc;
    if (part == PART_LED && field == 4) return led_trigger;
    if (part == PART_TDX && field == 0) return tdx_trigger;
    if (part == PART_LINK && field % 5 == 0) return link_event;
    if (part == PART_LINK && field % 5 == 2) return link_action;
    return NULL;
}

static void fill_list(PartDialog *dialog)
{
    const PartSpec *spec;
    const char *status;
    char line[192];
    WCHAR wide[192];
    int i;
    SendMessageW(dialog->list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(dialog->list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < PART_COUNT; ++i) {
        spec = parts_spec(i);
        status = " ";
        if (dialog->draft.item[i].mode)
            status = "模式";
        else if (spec->module >= 0 && (dialog->module_mask & (1u << spec->module)))
            status = "已选";
        if (part_has_custom(&dialog->draft, i)) status = "自定义";
        sprintf(line, "%-4s  %.155s", status, spec->name);
        wide_text(line, wide, sizeof(wide) / sizeof(wide[0]));
        SendMessageW(dialog->list, LB_ADDSTRING, 0, (LPARAM)wide);
    }
    SendMessageW(dialog->list, LB_SETCURSEL, dialog->shown, 0);
    SendMessageW(dialog->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(dialog->list, NULL, TRUE);
}

static void set_text(HWND control, const char *source)
{
    WCHAR wide[PART_TEXT_CAP], native[PART_TEXT_CAP * 2];
    size_t i, written = 0;
    wide_text(source, wide, sizeof(wide) / sizeof(wide[0]));
    for (i = 0; wide[i]; ++i) {
        if (wide[i] == L'\n' && (!i || wide[i-1] != L'\r'))
            native[written++] = L'\r';
        native[written++] = wide[i];
    }
    native[written] = L'\0';
    SetWindowTextW(control, native);
}

static int get_text_capacity(HWND control, char *output, int capacity)
{
    WCHAR wide[PART_TEXT_CAP * 2];
    size_t i, written = 0;
    GetWindowTextW(control, wide, sizeof(wide) / sizeof(wide[0]));
    for (i = 0; wide[i]; ++i) {
        if (wide[i] == L'\r') {
            wide[written++] = L'\n';
            if (wide[i+1] == L'\n') ++i;
        } else {
            wide[written++] = wide[i];
        }
    }
    wide[written] = L'\0';
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, output,
                               capacity, NULL, NULL) != 0;
}

static int number_value(HWND control, const PartField *field, int *result)
{
    WCHAR input[40], *start, *cursor, *end;
    size_t length;
    int base = 10;
    long value;
    GetWindowTextW(control, input, sizeof(input) / sizeof(input[0]));
    start = input;
    while (*start == L' ' || *start == L'\t') ++start;
    length = wcslen(start);
    while (length && (start[length-1] == L' ' || start[length-1] == L'\t'))
        start[--length] = L'\0';
    if (!length) return 0;
    if (start[length-1] == L'H' || start[length-1] == L'h') {
        start[--length] = L'\0';
        base = 16;
    } else {
        cursor = start + (*start == L'+' || *start == L'-');
        if (cursor[0] == L'0' && (cursor[1] == L'x' || cursor[1] == L'X'))
            base = 16;
    }
    errno = 0;
    value = wcstol(start, &end, base);
    if (end == start || *end || errno == ERANGE || value < field->min || value > field->max)
        return 0;
    *result = (int)value;
    return 1;
}

static void layout(PartDialog *dialog)
{
    RECT bounds;
    const PartSpec *spec = parts_spec(dialog->shown);
    int mode = dialog->draft.item[dialog->shown].mode;
    int playlist = dialog->shown == PART_DAC && mode == PART_DAC_PLAYLIST;
    int switch_map = dialog->shown == PART_DAC && mode == PART_DAC_SWITCH_MAP;
    int width, height, left_width, right, right_width, cell_width;
    int row_height, fields = 0, text_count = 0, text_index = 0;
    int i, x, y, field_y, text_y, text_height, text_width;
    int bottom;
    GetClientRect(dialog->window, &bounds);
    width = bounds.right;
    height = bounds.bottom;
    left_width = width >= 790 ? 204 : 166;
    right = left_width + 32;
    right_width = width - right - 16;
    cell_width = (right_width - 12) / 2;
    bottom = height - 48;
    row_height = height < 580 ? 43 : 51;

    position(dialog->intro, 16, 12, width - 32, 25, 1);
    position(dialog->list, 16, 51, left_width, bottom - 62, 1);
    position(dialog->heading, right, 49, right_width - 152, 22, 1);
    position(dialog->custom, width - 154, 41, 138, 30, 1);
    position(dialog->mode_label, right, 81, 72, 23, 1);
    position(dialog->mode, right + 76, 77, right_width - 76, 228, 1);
    position(dialog->status, right, bottom - 43, right_width, 39, 1);
    position(dialog->reset, 16, bottom, 104, 31, 1);
    position(dialog->apply, width - 220, bottom, 96, 31, 1);
    position(dialog->cancel, width - 115, bottom, 99, 31, 1);

    field_y = 116;
    for (i = 0; i < PART_FIELDS; ++i) {
        const PartField *field = parts_field(dialog->shown, i, mode);
        int visible = field->label && field_used(field->modes, mode);
        x = right + (fields % 2) * (cell_width + 12);
        y = field_y + (fields / 2) * row_height;
        position(dialog->field_label[i], x, y, cell_width, 20, visible);
        position(dialog->number[i], x, y + 20, cell_width, 22, visible && !field->choices);
        position(dialog->choice[i], x, y + 18, cell_width, 188, visible && field->choices);
        if (visible) ++fields;
    }

    for (i = 0; i < 2; ++i)
        if (spec->text_labels[i] && field_used(spec->text_modes[i], mode)) ++text_count;
    text_y = field_y + (fields + 1) / 2 * row_height + 6;
    text_height = bottom - 44 - text_y - 20;
    if (text_height < 28) text_height = 28;
    if (playlist || switch_map) {
        int side_width = right_width < 450 ? cell_width : 220;
        int side_x = width - 16 - side_width;
        int list_width = side_x - right - 12;
        position(dialog->text_label[0], right, text_y, list_width, 20, 1);
        position(dialog->text[0], right, text_y + 20, list_width, text_height, 1);
        position(dialog->playlist, side_x, text_y, side_width, 27, 1);
        position(dialog->text_label[1], side_x, text_y + 40, side_width, 20, playlist);
        position(dialog->text[1], side_x, text_y + 60, side_width, 24, playlist);
        return;
    }
    position(dialog->playlist, 0, 0, 0, 0, 0);
    text_width = text_count == 2 ? cell_width : right_width;
    for (i = 0; i < 2; ++i) {
        int visible = spec->text_labels[i] && field_used(spec->text_modes[i], mode);
        x = right + text_index * (cell_width + 12);
        position(dialog->text_label[i], x, text_y, text_width, 20, visible);
        position(dialog->text[i], x, text_y + 20, text_width, text_height, visible);
        if (visible) ++text_index;
    }
}

static void populate(PartDialog *dialog)
{
    const PartSpec *spec = parts_spec(dialog->shown);
    PartChoice *config = &dialog->draft.item[dialog->shown];
    char number[16];
    int i;
    tell(dialog->heading, spec->name);
    tell(dialog->playlist, dialog->shown == PART_DAC && config->mode == PART_DAC_SWITCH_MAP ?
        "编辑拨码映射…" : "编辑播放清单…");
    tell(dialog->custom, dialog->shown == PART_KEY ? "按键功能…" :
        dialog->shown == PART_LINK ? "联动规则…" :
        dialog->shown == PART_PULSE ? "单脉冲功能…" :
        dialog->shown == PART_SWITCH ? "拨码功能…" :
        dialog->shown == PART_PIT && config->mode == 5 ? "倒计时换键…" : "自定义…");
    set_ordered_items(dialog->mode, spec->modes, config->mode, part_mode_order(dialog->shown));
    for (i = 0; i < PART_FIELDS; ++i) {
        const PartField *field = parts_field(dialog->shown, i, config->mode);
        const char *label, *choices;
        if (!field->label || !field_used(field->modes, config->mode)) continue;
        label = field->label;
        choices = field->choices;
        if (dialog->shown == PART_DAC &&
            (config->mode == PART_DAC_BACKGROUND || config->mode == PART_DAC_PLAYLIST)) {
            if (i == 0) label = "空闲输出码（0～255）";
            if (i == 8) {
                label = "8254 样点定时通道";
                choices = "自动（优先通道 1）|通道 0|通道 1|通道 2";
            }
        }
        tell(dialog->field_label[i], label);
        if (choices) {
            set_ordered_items(dialog->choice[i], choices, config->value[i],
                              part_field_order(dialog->shown, i));
        } else {
            sprintf(number, "%d", config->value[i]);
            tell(dialog->number[i], number);
        }
    }
    for (i = 0; i < 2; ++i) {
        if (spec->text_labels[i] && field_used(spec->text_modes[i], config->mode)) {
            const char *label = spec->text_labels[i];
            if (dialog->shown == PART_SEG && i == 0 &&
                (config->mode == PART_SEG_RING || config->mode == PART_SEG_BOUNCE))
                label = "初始显示内容（可用 _ 留空）";
            if (dialog->shown == PART_DAC && config->mode == PART_DAC_SINGLE_CYCLE && i == 1)
                label = "软件延时次数（锯齿、方、三角、阶梯；留空用默认值）";
            if (dialog->shown == PART_DAC && config->mode == PART_DAC_SINGLE_CYCLE_PIT && i == 1)
                label = "每点停留毫秒（锯齿、方波、三角、阶梯；留空用默认值）";
            if (dialog->shown == PART_DAC && i == 1 &&
                (config->mode == PART_DAC_WAVE_CALLS || config->mode == PART_DAC_BACKGROUND))
                label = "整波周期毫秒（锯齿、方波、三角、阶梯；留空为 1000）";
            if (dialog->shown == PART_DAC && config->mode == PART_DAC_PLAYLIST)
                label = i == 0 ? "播放清单（每行 波形,整轮毫秒）" : "清单次数（空=1，0=循环）";
            if (dialog->shown == PART_DAC && config->mode == PART_DAC_SWITCH_MAP && i == 0)
                label = "每行：拨码,波形,整轮毫秒";
            if (dialog->shown == PART_DAC && i == 1) {
                if (config->mode == PART_DAC_TRAPEZOID)
                    label = "上升、顶端保持、下降、低位保持（样点数，留空各 25）";
                if (config->mode == PART_DAC_DUTY)
                    label = "高电平占空比（1～99%，留空为 50）";
                if (config->mode == PART_DAC_ASYM_TRIANGLE)
                    label = "上升、下降样点数（各 1～255，留空为 200,100）";
            }
            tell(dialog->text_label[i], label);
            set_text(dialog->text[i], config->text[i]);
        }
    }
    tell(dialog->status, "");
    layout(dialog);
}

static int collect(PartDialog *dialog)
{
    const PartSpec *spec = parts_spec(dialog->shown);
    PartChoice edit = dialog->draft.item[dialog->shown];
    char message[192];
    int i;
    for (i = 0; i < PART_FIELDS; ++i) {
        const PartField *field = parts_field(dialog->shown, i, edit.mode);
        if (!field->label || !field_used(field->modes, edit.mode)) continue;
        if (field->choices) {
            edit.value[i] = part_field_order(dialog->shown, i) ? theme_combo_order_value(dialog->choice[i]) :
                            (int)SendMessageW(dialog->choice[i], CB_GETCURSEL, 0, 0);
            if (edit.value[i] == CB_ERR) {
                sprintf(message, "请选择「%.120s」。", field->label);
                tell(dialog->status, message);
                SetFocus(dialog->choice[i]);
                return 0;
            }
        } else if (!number_value(dialog->number[i], field, &edit.value[i])) {
            sprintf(message, "「%.120s」请输入 %d 到 %d 之间的整数。", field->label, field->min, field->max);
            tell(dialog->status, message);
            SetFocus(dialog->number[i]);
            return 0;
        }
    }
    for (i = 0; i < 2; ++i) {
        if (spec->text_labels[i] && field_used(spec->text_modes[i], edit.mode) &&
            !get_text_capacity(dialog->text[i], edit.text[i], PART_TEXT_CAP)) {
            sprintf(message, "「%.120s」超出文本容量，请缩短。", spec->text_labels[i]);
            tell(dialog->status, message);
            SetFocus(dialog->text[i]);
            return 0;
        }
    }
    dialog->draft.item[dialog->shown] = edit;
    return 1;
}

#include "part_custom_dialog.inc"
#include "part_dac_playlist_dialog.inc"

static void change_part(PartDialog *dialog)
{
    int next = (int)SendMessageW(dialog->list, LB_GETCURSEL, 0, 0);
    if (next < 0 || next >= PART_COUNT || next == dialog->shown) return;
    if (!collect(dialog)) {
        SendMessageW(dialog->list, LB_SETCURSEL, dialog->shown, 0);
        return;
    }
    dialog->shown = next;
    populate(dialog);
}

static void change_mode(PartDialog *dialog)
{
    const PartSpec *spec = parts_spec(dialog->shown);
    PartChoice *choice = &dialog->draft.item[dialog->shown];
    int next = part_mode_order(dialog->shown) ? theme_combo_order_value(dialog->mode) :
               (int)SendMessageW(dialog->mode, CB_GETCURSEL, 0, 0);
    int i, empty;
    if (next < 0 || next > 31 || next == choice->mode) return;
    if (!collect(dialog)) {
        if (part_mode_order(dialog->shown)) theme_combo_order_select(dialog->mode, choice->mode);
        else SendMessageW(dialog->mode, CB_SETCURSEL, choice->mode, 0);
        return;
    }
    if (dialog->shown == PART_DAC) {
        if (choice->mode == PART_DAC_SWITCH_MAP) {
            dialog->dac_switch_draft = *choice;
            dialog->has_dac_switch_draft = 1;
        } else if (next == PART_DAC_SWITCH_MAP && dialog->has_dac_switch_draft) {
            *choice = dialog->dac_switch_draft;
            fill_list(dialog);
            populate(dialog);
            return;
        }
    }
    /* Old projects have no values for recently added fields or parts. */
    empty = !choice->mode && !choice->text[0][0] && !choice->text[1][0];
    for (i = 0; i < PART_FIELDS && empty; ++i)
        if (choice->value[i]) empty = 0;
    for (i = 0; i < PART_FIELDS; ++i) {
        const PartField *field = parts_field(dialog->shown, i, next);
        const PartField *previous = parts_field(dialog->shown, i, choice->mode);
        if (empty || field != previous || (field_used(field->modes, next) &&
                      (choice->value[i] < field->min || choice->value[i] > field->max)))
            choice->value[i] = field->initial;
    }
    if (dialog->shown == PART_DAC &&
        (choice->mode == PART_DAC_PLAYLIST || next == PART_DAC_PLAYLIST ||
         choice->mode == PART_DAC_SWITCH_MAP || next == PART_DAC_SWITCH_MAP))
        choice->text[0][0] = '\0'; /* Sample data, playlists and switch maps use different row formats. */
    for (i = 0; i < 2; ++i)
        if (!choice->text[i][0] && spec->text_default[i] &&
            !(dialog->shown == PART_DAC && (next == PART_DAC_PLAYLIST || next == PART_DAC_SWITCH_MAP) && i == 0) &&
            field_used(spec->text_modes[i], next))
            lstrcpynA(choice->text[i], spec->text_default[i], PART_TEXT_CAP);
    if (dialog->shown == PART_DAC) {
        if (choice->mode == PART_DAC_SINGLE_CYCLE_PIT || next == PART_DAC_SINGLE_CYCLE_PIT ||
            choice->mode == PART_DAC_WAVE_CALLS || next == PART_DAC_WAVE_CALLS ||
            choice->mode == PART_DAC_BACKGROUND || next == PART_DAC_BACKGROUND ||
            choice->mode == PART_DAC_PLAYLIST || next == PART_DAC_PLAYLIST ||
            choice->mode == PART_DAC_SWITCH_MAP || next == PART_DAC_SWITCH_MAP ||
            choice->mode == PART_DAC_TRAPEZOID || next == PART_DAC_TRAPEZOID ||
            choice->mode == PART_DAC_DUTY || next == PART_DAC_DUTY ||
            choice->mode == PART_DAC_ASYM_TRIANGLE || next == PART_DAC_ASYM_TRIANGLE)
            choice->text[1][0] = '\0'; /* Avoid reusing values entered in different timing units. */
        if (choice->mode == PART_DAC_BACKGROUND || next == PART_DAC_BACKGROUND ||
            choice->mode == PART_DAC_PLAYLIST || next == PART_DAC_PLAYLIST)
            choice->value[8] = spec->fields[8].initial; /* Waveform and channel use this field. */
        if (next == PART_DAC_BACKGROUND || next == PART_DAC_PLAYLIST)
            choice->value[0] = spec->fields[0].initial;
        if (next == PART_DAC_SWITCH_MAP)
            lstrcpynA(choice->text[0], "K0,锯齿波,1000\nK1,方波,1000\nK2,三角波,1000\nK3,阶梯波,1000",
                      PART_TEXT_CAP);
    }
    choice->mode = next;
    fill_list(dialog);
    populate(dialog);
}

static void reset_current(PartDialog *dialog)
{
    PartChoice *item = &dialog->draft.item[dialog->shown];
    const PartSpec *spec = parts_spec(dialog->shown);
    int i;
    memset(item, 0, sizeof(*item));
    if (dialog->shown == PART_DAC) dialog->has_dac_switch_draft = 0;
    for (i = 0; i < PART_FIELDS; ++i) item->value[i] = spec->fields[i].initial;
    part_clear_custom(&dialog->draft, dialog->shown);
    fill_list(dialog);
    populate(dialog);
    SetFocus(dialog->mode);
}

static int controls_create(PartDialog *dialog)
{
    HFONT font = dialog->font;
    int i;
    dialog->intro = part_control(dialog, L"STATIC", L"选择部件和工作方式，应用到当前拼装配置。", 0, 0, 0, font);
    dialog->list = part_control(dialog, L"LISTBOX", L"", WS_TABSTOP | LBS_NOTIFY |
                                LBS_NOINTEGRALHEIGHT | WS_VSCROLL, WS_EX_CLIENTEDGE, PART_ID_LIST, font);
    dialog->heading = part_control(dialog, L"STATIC", L"", 0, 0, 0, font);
    dialog->mode_label = part_control(dialog, L"STATIC", L"工作方式", 0, 0, 0, font);
    dialog->mode = part_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE, 0, PART_ID_MODE, font);
    dialog->status = part_control(dialog, L"STATIC", L"", SS_LEFT, 0, PART_ID_STATUS, font);
    dialog->reset = part_control(dialog, L"BUTTON", L"重置本项", WS_TABSTOP, 0, PART_ID_RESET, font);
    dialog->custom = part_control(dialog, L"BUTTON", L"自定义…", WS_TABSTOP, 0, PART_ID_CUSTOM, font);
    dialog->playlist = part_control(dialog, L"BUTTON", L"编辑播放清单…", WS_TABSTOP, 0, PART_ID_PLAYLIST, font);
    dialog->apply = part_control(dialog, L"BUTTON", L"应用", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, IDOK, font);
    dialog->cancel = part_control(dialog, L"BUTTON", L"取消", WS_TABSTOP, 0, IDCANCEL, font);
    if (!dialog->intro || !dialog->list || !dialog->heading || !dialog->mode_label || !dialog->mode ||
        !dialog->status || !dialog->reset || !dialog->custom || !dialog->playlist ||
        !dialog->apply || !dialog->cancel) return 0;
    theme_role(dialog->heading, THEME_ROLE_HEADING);
    theme_role(dialog->status, THEME_ROLE_ERROR);
    theme_role(dialog->apply, THEME_ROLE_PRIMARY);
    SendMessageW(dialog->list, LB_SETITEMHEIGHT, 0, 25);
    for (i = 0; i < PART_FIELDS; ++i) {
        dialog->field_label[i] = part_control(dialog, L"STATIC", L"", 0, 0, 0, font);
        dialog->number[i] = part_control(dialog, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP,
                                         WS_EX_CLIENTEDGE, PART_ID_NUMBER + i, font);
        dialog->choice[i] = part_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE, 0,
                                         PART_ID_CHOICE + i, font);
        if (!dialog->field_label[i] || !dialog->number[i] || !dialog->choice[i]) return 0;
        SendMessageW(dialog->number[i], EM_LIMITTEXT, 38, 0);
    }
    for (i = 0; i < 2; ++i) {
        dialog->text_label[i] = part_control(dialog, L"STATIC", L"", 0, 0, 0, font);
        dialog->text[i] = part_control(dialog, L"EDIT", L"", ES_MULTILINE | ES_WANTRETURN |
                                       ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_TABSTOP | WS_VSCROLL |
                                       WS_HSCROLL, WS_EX_CLIENTEDGE, PART_ID_TEXT + i, dialog->code_font);
        if (!dialog->text_label[i] || !dialog->text[i]) return 0;
        SendMessageW(dialog->text[i], EM_LIMITTEXT, PART_TEXT_CAP * 2 - 1, 0);
    }
    fill_list(dialog);
    populate(dialog);
    return 1;
}

static LRESULT CALLBACK part_event(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    PartDialog *dialog = (PartDialog *)GetWindowLongPtrW(window, GWLP_USERDATA);
    const char *error;
    LRESULT themed;
    int id = LOWORD(wparam), event = HIWORD(wparam);
    if (theme_handle(window, message, wparam, lparam, &themed)) return themed;
    switch (message) {
    case WM_NCCREATE:
        dialog = (PartDialog *)((CREATESTRUCTW *)lparam)->lpCreateParams;
        dialog->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)dialog);
        return TRUE;
    case WM_CREATE:
        return controls_create(dialog) ? 0 : -1;
    case WM_SIZE:
        if (dialog && dialog->mode) layout(dialog);
        return 0;
    case WM_COMMAND:
        if (id == PART_ID_LIST && event == LBN_SELCHANGE) {
            change_part(dialog);
        } else if (id == PART_ID_MODE && event == CBN_SELCHANGE) {
            change_mode(dialog);
        } else if (id == PART_ID_RESET && event == BN_CLICKED) {
            reset_current(dialog);
        } else if (id == PART_ID_PLAYLIST && event == BN_CLICKED &&
                   dialog->shown == PART_DAC &&
                   (dialog->draft.item[PART_DAC].mode == PART_DAC_PLAYLIST ||
                    dialog->draft.item[PART_DAC].mode == PART_DAC_SWITCH_MAP)) {
            if (collect(dialog) && part_edit_dac_playlist(dialog)) {
                set_text(dialog->text[0], dialog->draft.item[PART_DAC].text[0]);
                tell(dialog->status, dialog->draft.item[PART_DAC].mode == PART_DAC_SWITCH_MAP ?
                    "拨码映射已更新，点「应用」保存部件设置。" : "播放清单已更新，点「应用」保存部件设置。");
            }
        } else if (id == PART_ID_CUSTOM && event == BN_CLICKED) {
            if (collect(dialog) && part_edit_custom(dialog)) {
                fill_list(dialog);
                populate(dialog);
                tell(dialog->status, "自定义设置已暂存，点「应用」生成预览。");
            }
        } else if (id == IDCANCEL) {
            DestroyWindow(window);
        } else if (id == IDOK && collect(dialog)) {
            PartChoice *dac = &dialog->draft.item[PART_DAC];
            error = parts_validate(&dialog->draft);
            if (!error && dac->mode == PART_DAC_SWITCH_MAP) {
                DacSwitchRound rounds[DAC_SWITCH_LIMIT];
                parts_dac_parse_switch_map(dac->text[0], rounds, &error);
            }
            if (error) {
                tell(dialog->status, error);
            } else {
                dialog->applied = 1;
                DestroyWindow(window);
            }
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

int parts_dialog(void *parent_window, unsigned module_mask, PartsProfile *profile)
{
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD extended = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    HWND parent = (HWND)parent_window, window;
    HINSTANCE instance = GetModuleHandleW(NULL);
    RECT area, bounds;
    WNDCLASSW klass;
    PartDialog dialog;
    MSG message;
    int width, height, x, y, i, status = 1;
    if (!parent || !profile) return 0;
    memset(&klass, 0, sizeof(klass));
    klass.lpfnWndProc = part_event;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    klass.lpszClassName = part_dialog_class;
    if (!RegisterClassW(&klass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 0;

    memset(&dialog, 0, sizeof(dialog));
    dialog.module_mask = module_mask;
    dialog.draft = *profile;
    for (i = 0; i < PART_COUNT; ++i)
        if (dialog.draft.item[i].mode) {
            dialog.shown = i;
            break;
        }
    dialog.font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                              DEFAULT_CHARSET, 0, 0, 0, 0, L"Microsoft YaHei");
    dialog.code_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0,
                                   DEFAULT_CHARSET, 0, 0, 0, 0, L"Consolas");
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SetRect(&bounds, 0, 0, 854, 640);
    AdjustWindowRectEx(&bounds, style, FALSE, extended);
    width = bounds.right - bounds.left;
    height = bounds.bottom - bounds.top;
    if (width > area.right - area.left) width = area.right - area.left;
    if (height > area.bottom - area.top) height = area.bottom - area.top;
    GetWindowRect(parent, &bounds);
    x = bounds.left + (bounds.right - bounds.left - width) / 2;
    y = bounds.top + (bounds.bottom - bounds.top - height) / 2;
    if (x > area.right - width) x = area.right - width;
    if (y > area.bottom - height) y = area.bottom - height;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;

    window = CreateWindowExW(extended, part_dialog_class, L"自定义部件模式", style,
                             x, y, width, height, parent, NULL, instance, &dialog);
    if (window) {
        EnableWindow(parent, FALSE);
        ShowWindow(window, SW_SHOW);
        SetFocus(dialog.list);
        while (IsWindow(window) && (status = GetMessageW(&message, NULL, 0, 0)) > 0) {
            if (!IsDialogMessageW(window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (IsWindow(window)) DestroyWindow(window);
        EnableWindow(parent, TRUE);
        SetActiveWindow(parent);
        if (status == 0) PostQuitMessage((int)message.wParam);
    }
    if (dialog.font) DeleteObject(dialog.font);
    if (dialog.code_font) DeleteObject(dialog.code_font);
    if (dialog.applied) *profile = dialog.draft;
    return dialog.applied;
}
