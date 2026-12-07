/* Included by parts_dialog.c. Keep the draft private until the editor is accepted. */

enum {
    DAC_LIST_ID = 500, DAC_LIST_WAVE, DAC_LIST_MS, DAC_LIST_ADD,
    DAC_LIST_UPDATE, DAC_LIST_DELETE, DAC_LIST_STATUS, DAC_LIST_COUNT, DAC_LIST_SWITCH,
    DAC_SWITCH_LIMIT = 8
};

typedef struct {
    HWND window, list, wave, ms, bit, add, update, remove, status, count_label;
    HWND wave_label, ms_label, bit_label, ok, cancel;
    HFONT font;
    DacSwitchRound rounds[PART_DAC_PLAYLIST_LIMIT];
    int switch_map, count, changed, accepted;
    char result[PART_TEXT_CAP];
} DacPlaylistDialog;

static const WCHAR dac_playlist_class[] = L"MicroASMDacPlaylistDialog";

static HWND dac_playlist_control(DacPlaylistDialog *dialog, const WCHAR *class_name,
                                 const WCHAR *text, DWORD style, DWORD extended, int id)
{
    HWND control = CreateWindowExW(extended, class_name, text, WS_CHILD | style,
                                   0, 0, 1, 1, dialog->window, (HMENU)(INT_PTR)id,
                                   GetModuleHandleW(NULL), NULL);
    if (control) {
        SendMessageW(control, WM_SETFONT, (WPARAM)dialog->font, FALSE);
        theme_control(control);
    }
    return control;
}

static void dac_playlist_layout(DacPlaylistDialog *dialog)
{
    RECT area;
    int width, bottom, input_y, inner, input_width, bit_width, wave_x, ms_x, button_width;
    GetClientRect(dialog->window, &area);
    width = area.right - 32;
    inner = 16;
    bit_width = dialog->switch_map ? 76 : 0;
    wave_x = dialog->switch_map ? inner + bit_width + 12 : inner;
    input_width = (area.right - inner - wave_x - 12) / 2;
    ms_x = wave_x + input_width + 12;
    button_width = (width - 16) / 3;
    bottom = area.bottom - 46;
    input_y = bottom - 139;
    position(dialog->count_label, inner, 14, width, 22, 1);
    position(dialog->list, inner, 40, width, input_y - 50, 1);
    if (dialog->switch_map) {
        position(dialog->bit_label, inner, input_y, bit_width, 20, 1);
        position(dialog->bit, inner, input_y + 21, bit_width, 190, 1);
    }
    position(dialog->wave_label, wave_x, input_y, input_width, 20, 1);
    position(dialog->ms_label, ms_x, input_y, input_width, 20, 1);
    position(dialog->wave, wave_x, input_y + 21, input_width, 190, 1);
    position(dialog->ms, ms_x, input_y + 22, input_width, 24, 1);
    position(dialog->add, inner, input_y + 57, button_width, 30, 1);
    position(dialog->update, inner + button_width + 8, input_y + 57, button_width, 30, 1);
    position(dialog->remove, inner + 2 * (button_width + 8), input_y + 57, button_width, 30, 1);
    position(dialog->status, inner, bottom - 45, width, 42, 1);
    position(dialog->ok, area.right - 222, bottom, 100, 30, 1);
    position(dialog->cancel, area.right - 114, bottom, 98, 30, 1);
}

static int dac_playlist_selection(DacPlaylistDialog *dialog)
{
    return (int)SendMessageW(dialog->list, LB_GETCURSEL, 0, 0);
}

static void dac_playlist_select(DacPlaylistDialog *dialog)
{
    int index = dac_playlist_selection(dialog);
    int selected = index >= 0 && index < dialog->count;
    char ms[16];
    EnableWindow(dialog->update, selected);
    EnableWindow(dialog->remove, selected);
    if (selected) {
        if (dialog->switch_map)
            SendMessageW(dialog->bit, CB_SETCURSEL, dialog->rounds[index].bit, 0);
        SendMessageW(dialog->wave, CB_SETCURSEL, dialog->rounds[index].round.wave, 0);
        sprintf(ms, "%u", dialog->rounds[index].round.ms);
        tell(dialog->ms, ms);
    }
    tell(dialog->status, "");
}

static void dac_playlist_fill(DacPlaylistDialog *dialog, int selected)
{
    char line[80];
    WCHAR wide[80];
    int limit = dialog->switch_map ? DAC_SWITCH_LIMIT : PART_DAC_PLAYLIST_LIMIT;
    int i;
    SendMessageW(dialog->list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(dialog->list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < dialog->count; ++i) {
        const DacSwitchRound *row = &dialog->rounds[i];
        const char *name = parts_dac_wave_name(row->round.wave);
        if (dialog->switch_map)
            sprintf(line, "K%u    %s    %u ms", row->bit, name, row->round.ms);
        else
            sprintf(line, "%d. %s    %u ms", i + 1, name, row->round.ms);
        wide_text(line, wide, sizeof(wide) / sizeof(wide[0]));
        SendMessageW(dialog->list, LB_ADDSTRING, 0, (LPARAM)wide);
    }
    SendMessageW(dialog->list, LB_SETCURSEL, selected, 0);
    SendMessageW(dialog->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(dialog->list, NULL, TRUE);
    sprintf(line, dialog->switch_map ? "已配置 %d 个拨码（最多 %d 个）" : "共 %d 轮（最多 %d 轮）",
        dialog->count, limit);
    tell(dialog->count_label, line);
    EnableWindow(dialog->add, dialog->count < limit);
    dac_playlist_select(dialog);
}

static int dac_playlist_collect_round(DacPlaylistDialog *dialog, int ignore, DacSwitchRound *round)
{
    char ms[32], row[48];
    const char *error = NULL;
    int wave = (int)SendMessageW(dialog->wave, CB_GETCURSEL, 0, 0);
    int bit, i;
    round->bit = 0;
    if (dialog->switch_map) {
        bit = (int)SendMessageW(dialog->bit, CB_GETCURSEL, 0, 0);
        if (bit < 0 || bit >= DAC_SWITCH_LIMIT) {
            tell(dialog->status, "请选择 K0～K7 中的一位。");
            SetFocus(dialog->bit);
            return 0;
        }
        for (i = 0; i < dialog->count; ++i) {
            if (i != ignore && dialog->rounds[i].bit == (unsigned)bit) {
                tell(dialog->status, "这位拨码已有配置，请改选拨码位或更新已有行。");
                SetFocus(dialog->bit);
                return 0;
            }
        }
        round->bit = (unsigned)bit;
    }
    if (wave < 0 || !*parts_dac_wave_name((unsigned)wave)) {
        tell(dialog->status, "请选择波形。");
        SetFocus(dialog->wave);
        return 0;
    }
    if (!get_text_capacity(dialog->ms, ms, sizeof(ms)) ||
        strspn(ms, "0123456789") != strlen(ms) || strspn(ms, "0") == strlen(ms)) {
        tell(dialog->status, "整轮时间请输入大于 0 的整数毫秒。");
        SetFocus(dialog->ms);
        return 0;
    }
    sprintf(row, "%d,%s", wave, ms);
    if (parts_dac_parse_playlist(row, &round->round, &error) != 1) {
        tell(dialog->status, error);
        SetFocus(dialog->ms);
        return 0;
    }
    return 1;
}

static void dac_playlist_change(DacPlaylistDialog *dialog, int operation)
{
    int index = dac_playlist_selection(dialog);
    int limit = dialog->switch_map ? DAC_SWITCH_LIMIT : PART_DAC_PLAYLIST_LIMIT;
    DacSwitchRound round;
    if (operation == DAC_LIST_ADD) {
        if (dialog->count == limit || !dac_playlist_collect_round(dialog, -1, &round)) return;
        index = dialog->count++;
        dialog->rounds[index] = round;
    } else if (index < 0 || index >= dialog->count) {
        return;
    } else if (operation == DAC_LIST_UPDATE) {
        if (!dac_playlist_collect_round(dialog, index, &round)) return;
        dialog->rounds[index] = round;
    } else {
        --dialog->count;
        if (index < dialog->count)
            memmove(&dialog->rounds[index], &dialog->rounds[index + 1],
                    (dialog->count - index) * sizeof(dialog->rounds[0]));
        if (index == dialog->count) --index;
    }
    dialog->changed = 1;
    dac_playlist_fill(dialog, index);
    if (index < 0) SetFocus(dialog->switch_map ? dialog->bit : dialog->wave);
}

static int dac_playlist_serialize(DacPlaylistDialog *dialog)
{
    size_t used = 0, length;
    char row[64];
    int i;
    dialog->result[0] = '\0';
    for (i = 0; i < dialog->count; ++i) {
        const DacSwitchRound *entry = &dialog->rounds[i];
        const char *line_break = i ? "\r\n" : "";
        const char *wave = parts_dac_wave_token(entry->round.wave);
        if (dialog->switch_map)
            sprintf(row, "%sK%u,%s,%u", line_break, entry->bit, wave, entry->round.ms);
        else
            sprintf(row, "%s%s,%u", line_break, wave, entry->round.ms);
        length = strlen(row);
        if (length >= sizeof(dialog->result) - used) {
            tell(dialog->status, dialog->switch_map ? "拨码映射超出文本容量。" : "播放清单超出容量，请减少轮数。");
            return 0;
        }
        memcpy(dialog->result + used, row, length + 1);
        used += length;
    }
    return 1;
}

static int dac_playlist_create(DacPlaylistDialog *dialog)
{
    WCHAR bit_name[] = L"K0";
    WCHAR wave_name[40];
    unsigned wave, bit;
    dialog->count_label = dac_playlist_control(dialog, L"STATIC", L"", 0, 0, DAC_LIST_COUNT);
    dialog->list = dac_playlist_control(dialog, L"LISTBOX", L"",
                                        LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP,
                                        WS_EX_CLIENTEDGE, DAC_LIST_ID);
    if (dialog->switch_map) {
        dialog->bit_label = dac_playlist_control(dialog, L"STATIC", L"拨码位", 0, 0, 0);
        dialog->bit = dac_playlist_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE, 0, DAC_LIST_SWITCH);
        if (!dialog->bit_label || !dialog->bit) return 0;
        for (bit = 0; bit < DAC_SWITCH_LIMIT; ++bit) {
            bit_name[1] = (WCHAR)(L'0' + bit);
            if (SendMessageW(dialog->bit, CB_ADDSTRING, 0, (LPARAM)bit_name) < 0) return 0;
        }
        SendMessageW(dialog->bit, CB_SETCURSEL, 0, 0);
    }
    dialog->wave_label = dac_playlist_control(dialog, L"STATIC", L"波形", 0, 0, 0);
    dialog->ms_label = dac_playlist_control(dialog, L"STATIC", L"整轮时间（毫秒）", 0, 0, 0);
    dialog->wave = dac_playlist_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE, 0, DAC_LIST_WAVE);
    dialog->ms = dac_playlist_control(dialog, L"EDIT", L"1000", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
                                      WS_EX_CLIENTEDGE, DAC_LIST_MS);
    dialog->add = dac_playlist_control(dialog, L"BUTTON", dialog->switch_map ? L"添加拨码" : L"添加一轮",
                                       WS_TABSTOP, 0, DAC_LIST_ADD);
    dialog->update = dac_playlist_control(dialog, L"BUTTON", dialog->switch_map ? L"更新选中行" : L"更新选中轮",
                                          WS_TABSTOP, 0, DAC_LIST_UPDATE);
    dialog->remove = dac_playlist_control(dialog, L"BUTTON", dialog->switch_map ? L"删除选中行" : L"删除选中轮",
                                          WS_TABSTOP, 0, DAC_LIST_DELETE);
    dialog->status = dac_playlist_control(dialog, L"STATIC", L"", 0, 0, DAC_LIST_STATUS);
    dialog->ok = dac_playlist_control(dialog, L"BUTTON", L"确定", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK);
    dialog->cancel = dac_playlist_control(dialog, L"BUTTON", L"取消", WS_TABSTOP, 0, IDCANCEL);
    if (!dialog->count_label || !dialog->list || !dialog->wave_label || !dialog->ms_label ||
        !dialog->wave || !dialog->ms || !dialog->add || !dialog->update || !dialog->remove ||
        !dialog->status || !dialog->ok || !dialog->cancel) return 0;
    for (wave = 0; *parts_dac_wave_name(wave); ++wave) {
        wide_text(parts_dac_wave_name(wave), wave_name, sizeof(wave_name) / sizeof(wave_name[0]));
        if (SendMessageW(dialog->wave, CB_ADDSTRING, 0, (LPARAM)wave_name) < 0) return 0;
    }
    SendMessageW(dialog->wave, CB_SETCURSEL, 0, 0);
    SendMessageW(dialog->ms, EM_LIMITTEXT, 10, 0);
    theme_role(dialog->status, THEME_ROLE_ERROR);
    theme_role(dialog->ok, THEME_ROLE_PRIMARY);
    dac_playlist_layout(dialog);
    dac_playlist_fill(dialog, dialog->count ? 0 : -1);
    return 1;
}

static LRESULT CALLBACK dac_playlist_event(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    DacPlaylistDialog *dialog = (DacPlaylistDialog *)GetWindowLongPtrW(window, GWLP_USERDATA);
    int id = LOWORD(wparam), event = HIWORD(wparam);
    LRESULT themed;
    if (theme_handle(window, message, wparam, lparam, &themed)) return themed;
    switch (message) {
    case WM_NCCREATE:
        dialog = (DacPlaylistDialog *)((CREATESTRUCTW *)lparam)->lpCreateParams;
        dialog->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)dialog);
        return TRUE;
    case WM_CREATE:
        return dac_playlist_create(dialog) ? 0 : -1;
    case WM_COMMAND:
        if (id == DAC_LIST_ID && event == LBN_SELCHANGE) {
            dac_playlist_select(dialog);
        } else if ((id == DAC_LIST_ADD || id == DAC_LIST_UPDATE || id == DAC_LIST_DELETE) &&
                   event == BN_CLICKED) {
            dac_playlist_change(dialog, id);
        } else if (id == IDCANCEL) {
            DestroyWindow(window);
        } else if (id == IDOK && (!dialog->changed || dac_playlist_serialize(dialog))) {
            dialog->accepted = 1;
            DestroyWindow(window);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static int part_edit_dac_playlist(PartDialog *owner)
{
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD extended = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    HINSTANCE instance = GetModuleHandleW(NULL);
    DacPlaylistDialog dialog;
    DacSequenceRound playlist_rounds[PART_DAC_PLAYLIST_LIMIT];
    WNDCLASSW klass;
    HWND window, previous_focus;
    const char *error = NULL;
    char *text = owner->draft.item[PART_DAC].text[0];
    RECT area, bounds;
    MSG message;
    int width, height, x, y, i, status = 1;

    memset(&dialog, 0, sizeof(dialog));
    dialog.font = owner->font;
    dialog.switch_map = owner->draft.item[PART_DAC].mode == PART_DAC_SWITCH_MAP;
    if (text[strspn(text, " \t\r\n\v\f")]) {
        if (dialog.switch_map) {
            dialog.count = parts_dac_parse_switch_map(text, dialog.rounds, &error);
        } else {
            dialog.count = parts_dac_parse_playlist(text, playlist_rounds, &error);
            for (i = 0; i < dialog.count; ++i) dialog.rounds[i].round = playlist_rounds[i];
        }
        if (!dialog.count) {
            tell(owner->status, error);
            return 0;
        }
    }
    memset(&klass, 0, sizeof(klass));
    klass.lpfnWndProc = dac_playlist_event;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    klass.lpszClassName = dac_playlist_class;
    if (!RegisterClassW(&klass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        tell(owner->status, "无法打开播放清单编辑器。");
        return 0;
    }

    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SetRect(&bounds, 0, 0, 540, 420);
    AdjustWindowRectEx(&bounds, style, FALSE, extended);
    width = bounds.right - bounds.left;
    height = bounds.bottom - bounds.top;
    GetWindowRect(owner->window, &bounds);
    x = bounds.left + (bounds.right - bounds.left - width) / 2;
    y = bounds.top + (bounds.bottom - bounds.top - height) / 2;
    if (x + width > area.right) x = area.right - width;
    if (y + height > area.bottom) y = area.bottom - height;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;
    window = CreateWindowExW(extended, dac_playlist_class, dialog.switch_map ? L"DAC 拨码映射" : L"DAC 播放清单", style, x, y,
                             width, height, owner->window, NULL, instance, &dialog);
    if (!window) {
        tell(owner->status, "无法打开播放清单编辑器。");
        return 0;
    }

    previous_focus = GetFocus();
    EnableWindow(owner->window, FALSE);
    ShowWindow(window, SW_SHOW);
    SetFocus(dialog.count ? dialog.list : dialog.switch_map ? dialog.bit : dialog.wave);
    while (IsWindow(window) && (status = GetMessageW(&message, NULL, 0, 0)) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (IsWindow(window)) DestroyWindow(window);
    EnableWindow(owner->window, TRUE);
    SetActiveWindow(owner->window);
    if (previous_focus) SetFocus(previous_focus);
    if (status == 0) PostQuitMessage((int)message.wParam);
    if (dialog.accepted && dialog.changed) strcpy(text, dialog.result);
    return dialog.accepted;
}
