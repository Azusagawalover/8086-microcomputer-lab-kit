/* Shared settings window for input mappings, event rules and user procedures. */

enum { PCUSTOM_KEYS, PCUSTOM_RULES, PCUSTOM_TIMER, PCUSTOM_CODE, PCUSTOM_PULSE, PCUSTOM_SWITCH };
enum {
    PCUSTOM_ID_PAGE = 410, PCUSTOM_ID_LIST,
    PCUSTOM_ID_SELECT = 420, PCUSTOM_ID_NUMBER = 430,
    PCUSTOM_ID_VARIABLE = 440, PCUSTOM_ID_ACTION = 450,
    PCUSTOM_ID_VALUE = 460, PCUSTOM_ID_TEXT = 470,
    PCUSTOM_ID_RESET = 480, PCUSTOM_ID_UP, PCUSTOM_ID_DOWN,
    PCUSTOM_ID_WAVE = 490
};

typedef struct {
    PartDialog *owner;
    PartsProfile *draft;
    HWND window, page_box, page_label, list, title, summary, status;
    HWND select[3], select_label[3], number[2], number_label[2];
    HWND variable, variable_label;
    HWND action[2], action_label[2], value[2], value_label[2], wave[2], text[2], text_label[2];
    HWND apply, cancel, reset, up, down;
    int pages[2], page_count, page, row, accepted;
} PartCustomDialog;

static const WCHAR part_custom_class[] = L"MicroASMPartCustomDialog";

static const signed char custom_action_order[] = {
    PAK_NONE, PART_GROUP_BREAK,
    PAK_PB_FIXED, PAK_PB_ADC, PAK_BSR, PAK_LED_SET, PAK_LED_STEP, PAK_LED_RESET,
    PAK_LED_REVERSE, PAK_LED_PAUSE, PART_GROUP_BREAK,
    PAK_PIT_RELOAD, PAK_PIT_RELOAD_CHANNEL, PAK_PIT_NEXT, PAK_PIT_FIRST,
    PAK_IRQ_MASK, PART_GROUP_BREAK,
    PAK_ADC_REQUEST, PART_GROUP_BREAK,
    PAK_DAC_FIXED, PAK_DAC_ADC, PAK_DAC_KEY_NUMBER, PAK_DAC_STEP, PAK_DAC_SELECT, PAK_DAC_NEXT_WAVE,
    PAK_DAC_RESTART, PAK_DAC_PAUSE, PAK_DAC_RESUME, PAK_DAC_START_WAVE,
    PAK_DAC_START_SEQUENCE, PAK_DAC_STOP, PART_GROUP_BREAK,
    PAK_SRAM_RUN, PAK_SRAM_ADC, PART_GROUP_BREAK,
    PAK_SEG_FIXED, PAK_SEG_ADC, PAK_SEG_U8_DEC, PAK_SEG_U16_DEC, PAK_SEG_U8_HEX,
    PAK_SEG_U16_HEX, PAK_SEG_CLEAR, PAK_SEG_STEP, PAK_SEG_RESET, PAK_SEG_PAUSE, PART_GROUP_BREAK,
    PAK_KEY_ADD, PAK_KEY_SUB, PAK_KEY_ZERO, PAK_KEY_TOGGLE, PART_GROUP_BREAK,
    PAK_TDX_RUN, PAK_TDX_CHAR, PAK_BREAK, PAK_EXIT, PART_GROUP_BREAK,
    PAK_CALL, PAK_INLINE, PART_GROUP_END
};

static const signed char custom_event_order[] = {
    PEV_NONE, PART_GROUP_BREAK,
    PEV_INIT, PEV_MAIN, PART_GROUP_BREAK,
    PEV_PIT, PEV_KK1, PEV_KK2, PART_GROUP_BREAK,
    PEV_KEY_ANY, PEV_KEY, PEV_KEY_NUMBER_CONFIRMED, PEV_SWITCH, PEV_SWITCH_EQ, PART_GROUP_BREAK,
    PEV_ADC, PEV_ADC_GE, PEV_ADC_LT, PART_GROUP_BREAK,
    PEV_DAC_DONE, PEV_SRAM_DONE, PEV_SRAM_FAIL, PART_GROUP_END
};

static HWND custom_control(PartCustomDialog *dialog, const WCHAR *class_name,
                           const WCHAR *title, DWORD style, int id, HFONT font)
{
    HWND control = CreateWindowExW(wcscmp(class_name, L"EDIT") ? 0 : WS_EX_CLIENTEDGE,
                                  class_name, title, WS_CHILD | style, 0, 0, 1, 1,
                                  dialog->window, (HMENU)(INT_PTR)id,
                                  GetModuleHandleW(NULL), NULL);
    if (control) {
        SendMessageW(control, WM_SETFONT, (WPARAM)font, FALSE);
        theme_control(control);
    }
    return control;
}

static int custom_selected(HWND control)
{
    return (int)SendMessageW(control, CB_GETCURSEL, 0, 0);
}

static void custom_set_int(HWND control, int value)
{
    char text[20];
    sprintf(text, "%d", value);
    tell(control, text);
}

static int custom_get_int(PartCustomDialog *dialog, HWND control, const char *label,
                          int minimum, int maximum, int *value)
{
    PartField field;
    char status[192];
    memset(&field, 0, sizeof(field));
    field.min = minimum;
    field.max = maximum;
    if (number_value(control, &field, value)) return 1;
    sprintf(status, "「%.100s」请输入 %d～%d 之间的整数。", label, minimum, maximum);
    tell(dialog->status, status);
    SetFocus(control);
    return 0;
}

static int custom_get_text(PartCustomDialog *dialog, HWND control,
                           char *text, int capacity)
{
    if (get_text_capacity(control, text, capacity)) return 1;
    tell(dialog->status, "内容超出容量，请缩短后再应用。");
    SetFocus(control);
    return 0;
}

static void custom_label_combo(PartCustomDialog *dialog, int index, const char *label,
                               const char *items, int selected)
{
    tell(dialog->select_label[index], label);
    set_items(dialog->select[index], items, selected);
}

static void custom_events(PartCustomDialog *dialog, const char *items, int selected)
{
    tell(dialog->select_label[0], "触发事件");
    set_ordered_items(dialog->select[0], items, selected, custom_event_order);
}

static void custom_label_number(PartCustomDialog *dialog, int index, const char *label,
                                int value)
{
    tell(dialog->number_label[index], label);
    custom_set_int(dialog->number[index], value);
}

static int custom_page_kind(const PartCustomDialog *dialog)
{
    return dialog->pages[dialog->page];
}

static int custom_make_controls(PartCustomDialog *dialog)
{
    static const WCHAR *const action_titles[] = {L"第一个动作", L"第二个动作"};
    HFONT font = dialog->owner->font, code_font = dialog->owner->code_font;
    int i;
    dialog->title = custom_control(dialog, L"STATIC", L"", 0, 0, font);
    dialog->page_label = custom_control(dialog, L"STATIC", L"设置类别", 0, 0, font);
    dialog->page_box = custom_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE, PCUSTOM_ID_PAGE, font);
    dialog->list = custom_control(dialog, L"LISTBOX", L"", WS_TABSTOP | LBS_NOTIFY |
                                  LBS_NOINTEGRALHEIGHT | WS_VSCROLL, PCUSTOM_ID_LIST, font);
    dialog->summary = custom_control(dialog, L"STATIC", L"", 0, 0, font);
    dialog->status = custom_control(dialog, L"STATIC", L"", 0, 0, font);
    dialog->variable_label = custom_control(dialog, L"STATIC", L"比较变量", 0, 0, font);
    dialog->variable = custom_control(dialog, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP,
                                      PCUSTOM_ID_VARIABLE, code_font);
    dialog->apply = custom_control(dialog, L"BUTTON", L"应用", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, font);
    dialog->cancel = custom_control(dialog, L"BUTTON", L"取消", WS_TABSTOP, IDCANCEL, font);
    dialog->reset = custom_control(dialog, L"BUTTON", L"重置本项", WS_TABSTOP, PCUSTOM_ID_RESET, font);
    dialog->up = custom_control(dialog, L"BUTTON", L"上移", WS_TABSTOP, PCUSTOM_ID_UP, font);
    dialog->down = custom_control(dialog, L"BUTTON", L"下移", WS_TABSTOP, PCUSTOM_ID_DOWN, font);
    if (!dialog->title || !dialog->page_label || !dialog->page_box || !dialog->list ||
        !dialog->summary || !dialog->status || !dialog->variable_label || !dialog->variable ||
        !dialog->apply || !dialog->cancel || !dialog->reset || !dialog->up || !dialog->down)
        return 0;
    theme_role(dialog->title, THEME_ROLE_HEADING);
    theme_role(dialog->summary, THEME_ROLE_MUTED);
    theme_role(dialog->status, THEME_ROLE_ERROR);
    theme_role(dialog->apply, THEME_ROLE_PRIMARY);
    SendMessageW(dialog->list, LB_SETITEMHEIGHT, 0, 25);
    for (i = 0; i < 3; ++i) {
        dialog->select_label[i] = custom_control(dialog, L"STATIC", L"", 0, 0, font);
        dialog->select[i] = custom_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE,
                                           PCUSTOM_ID_SELECT + i, font);
        if (!dialog->select_label[i] || !dialog->select[i]) return 0;
    }
    for (i = 0; i < 2; ++i) {
        dialog->number_label[i] = custom_control(dialog, L"STATIC", L"", 0, 0, font);
        dialog->number[i] = custom_control(dialog, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP,
                                           PCUSTOM_ID_NUMBER + i, font);
        dialog->action_label[i] = custom_control(dialog, L"STATIC", action_titles[i], 0, 0, font);
        dialog->action[i] = custom_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE,
                                           PCUSTOM_ID_ACTION + i, font);
        dialog->value_label[i] = custom_control(dialog, L"STATIC", L"", 0, 0, font);
        dialog->value[i] = custom_control(dialog, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP,
                                         PCUSTOM_ID_VALUE + i, code_font);
        dialog->wave[i] = custom_control(dialog, L"COMBOBOX", L"", PART_COMBO_STYLE,
                                        PCUSTOM_ID_WAVE + i, font);
        dialog->text_label[i] = custom_control(dialog, L"STATIC", L"", 0, 0, font);
        dialog->text[i] = custom_control(dialog, L"EDIT", L"", ES_MULTILINE | ES_WANTRETURN |
                                       ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_TABSTOP |
                                       WS_VSCROLL | WS_HSCROLL, PCUSTOM_ID_TEXT + i, code_font);
        if (!dialog->number_label[i] || !dialog->number[i] || !dialog->action_label[i] ||
            !dialog->action[i] || !dialog->value_label[i] || !dialog->value[i] ||
            !dialog->wave[i] || !dialog->text_label[i] || !dialog->text[i]) return 0;
        set_items(dialog->wave[i], "锯齿波|方波|三角波|阶梯波", 0);
        SendMessageW(dialog->number[i], EM_LIMITTEXT, 38, 0);
        SendMessageW(dialog->value[i], EM_LIMITTEXT, 38, 0);
        SendMessageW(dialog->text[i], EM_LIMITTEXT, PART_TEXT_CAP - 1, 0);
    }
    return 1;
}

static const char *const hook_rows[] = {
    "初始化完成后", "每轮主循环", "收到事件时"
};
static const char *const key_legacy_actions[] = {
    "仅报告键码", "数值加一", "数值减一", "数值清零", "状态翻转"
};

static void custom_choice_name(const char *choices, int index, char *text, int capacity)
{
    const char *end;
    int length;
    while (index > 0 && (end = strchr(choices, '|')) != NULL) {
        choices = end + 1;
        --index;
    }
    if (index != 0) {
        text[0] = '\0';
        return;
    }
    end = strchr(choices, '|');
    length = (int)(end ? end - choices : strlen(choices));
    if (length >= capacity) length = capacity - 1;
    memcpy(text, choices, (size_t)length);
    text[length] = '\0';
}

static int part_has_custom(const PartsProfile *profile, int part)
{
    int i;
    for (i = 0; i < PART_HOOK_COUNT; ++i)
        if (profile->hook[part].slot[i].kind) return 1;
    if (part == PART_KEY) {
        for (i = 0; i < PART_KEY_COUNT; ++i)
            if (profile->key[i].behavior || profile->key[i].trigger ||
                profile->key[i].action[0].kind || profile->key[i].action[1].kind) return 1;
    }
    if (part == PART_LINK) {
        for (i = 0; i < PART_RULE_COUNT; ++i)
            if (profile->rule[i].event) return 1;
    }
    if (part == PART_PULSE && parts_pulse_action_mask(profile)) return 1;
    if (part == PART_SWITCH && parts_switch_action_mask(profile)) return 1;
    if (part == PART_PIT) {
        for (i = 0; i < 3; ++i)
            if (profile->countdown_key[i]) return 1;
    }
    return 0;
}

static void part_clear_custom(PartsProfile *profile, int part)
{
    memset(&profile->hook[part], 0, sizeof(profile->hook[part]));
    if (part == PART_KEY) memset(profile->key, 0, sizeof(profile->key));
    if (part == PART_LINK) memset(profile->rule, 0, sizeof(profile->rule));
    if (part == PART_PULSE) memset(profile->pulse_action, 0, sizeof(profile->pulse_action));
    if (part == PART_SWITCH) memset(profile->switch_action, 0, sizeof(profile->switch_action));
    if (part == PART_PIT) memset(profile->countdown_key, 0, sizeof(profile->countdown_key));
}

static int custom_row_count(int page)
{
    if (page == PCUSTOM_KEYS) return PART_KEY_COUNT;
    if (page == PCUSTOM_RULES) return PART_RULE_COUNT;
    if (page == PCUSTOM_PULSE) return PART_PULSE_COUNT;
    if (page == PCUSTOM_SWITCH) return 2 * PART_SWITCH_COUNT;
    if (page == PCUSTOM_CODE) return PART_HOOK_COUNT;
    return 0;
}

static int custom_input_page(int page)
{
    return page == PCUSTOM_PULSE || page == PCUSTOM_SWITCH;
}

static PartAction *custom_input_actions(PartsProfile *profile, int page, int row)
{
    if (page == PCUSTOM_PULSE) return profile->pulse_action[row];
    return profile->switch_action[row / 2][row % 2];
}

static void custom_input_label(int page, int row, char *label)
{
    if (page == PCUSTOM_PULSE) sprintf(label, "KK%d+", row + 1);
    else sprintf(label, "K%d %s", row / 2, row % 2 ? "变低" : "变高");
}

static void custom_fill_list(PartCustomDialog *dialog)
{
    int i, page = custom_page_kind(dialog), count = custom_row_count(page);
    char line[192], name[96];
    WCHAR wide[192];
    SendMessageW(dialog->list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(dialog->list, LB_RESETCONTENT, 0, 0);
    for (i = 0; i < count; ++i) {
        if (page == PCUSTOM_KEYS) {
            const PartKeyRule *key = &dialog->draft->key[i];
            int action = key->action[0].kind ? key->action[0].kind : key->action[1].kind;
            if (key->behavior == PKB_IGNORE) strcpy(name, "忽略");
            else if (action) custom_choice_name(parts_action_choices(), action, name, sizeof(name));
            else if (key->behavior == PKB_INHERIT && i >= 10 && i <= 12 &&
                     dialog->draft->item[PART_KEY].mode) {
                int legacy = dialog->draft->item[PART_KEY].value[3 + i - 10];
                if (legacy < 0 || legacy >= 5) legacy = 0;
                sprintf(name, "沿用 · %s", key_legacy_actions[legacy]);
            } else if (key->behavior == PKB_REPLACE) strcpy(name, "替换原行为");
            else strcpy(name, key->trigger ? "自定义触发" : "沿用");
            sprintf(line, "%X    %s", i, name);
        } else if (page == PCUSTOM_RULES) {
            const PartRule *rule = &dialog->draft->rule[i];
            custom_choice_name(parts_event_choices(), rule->event, name, sizeof(name));
            sprintf(line, "%02d    %s", i + 1, rule->event ? name : "未启用");
        } else if (custom_input_page(page)) {
            const PartAction *actions = custom_input_actions(dialog->draft, page, i);
            char input[32];
            int action = actions[0].kind ? actions[0].kind : actions[1].kind;
            custom_input_label(page, i, input);
            custom_choice_name(parts_action_choices(), action, name, sizeof(name));
            sprintf(line, "%s    %s", input, name);
        } else {
            const PartAction *hook = &dialog->draft->hook[dialog->owner->shown].slot[i];
            sprintf(line, "%s%s", hook_rows[i], hook->kind ? " · 已配置" : "");
        }
        wide_text(line, wide, sizeof(wide) / sizeof(wide[0]));
        SendMessageW(dialog->list, LB_ADDSTRING, 0, (LPARAM)wide);
    }
    SendMessageW(dialog->list, LB_SETCURSEL, dialog->row, 0);
    SendMessageW(dialog->list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(dialog->list, NULL, TRUE);
}

static const char *custom_argument_label(int event)
{
    switch (event) {
    case PEV_KEY: return "键码（0～FH）";
    case PEV_ADC_GE:
    case PEV_ADC_LT: return "ADC 阈值（0～255）";
    case PEV_SWITCH_EQ: return "拨码比较值（0～255）";
    default: return NULL;
    }
}

static const char *custom_value_label(int action)
{
    switch (action) {
    case PAK_PB_FIXED:
    case PAK_LED_SET: return "灯码（0～255，可用 FFH）";
    case PAK_DAC_FIXED: return "DAC 输出码（0～255）";
    case PAK_KEY_ADD:
    case PAK_KEY_SUB: return "加减量（0～255）";
    case PAK_BSR: return "PC 目标值（0～255，按设置的掩码写入）";
    case PAK_EXIT: return "退出码（0～255）";
    case PAK_DAC_SELECT: return "波形编号（从 0 开始）";
    case PAK_IRQ_MASK: return "屏蔽掩码（00H、40H、80H、C0H）";
    case PAK_PIT_RELOAD_CHANNEL: return "通道号（0～2）";
    default: return NULL;
    }
}

static const char *custom_action_text_label(int action)
{
    switch (action) {
    case PAK_SEG_FIXED: return "数码管内容（最多六位）";
    case PAK_SEG_U8_DEC: case PAK_SEG_U8_HEX: return "DATA 中的字节变量名（DB）";
    case PAK_SEG_U16_DEC: case PAK_SEG_U16_HEX: return "DATA 中的字变量名（DW）";
    case PAK_TDX_CHAR: return "打印字符（单个 ASCII）";
    case PAK_CALL: return "首行填过程名，可另起一行写指令";
    case PAK_INLINE: return "8086 指令（可换行）";
    default: return NULL;
    }
}

static int custom_action_kind(PartCustomDialog *dialog, int index)
{
    int code = custom_page_kind(dialog) == PCUSTOM_CODE;
    int selection = code ? custom_selected(dialog->action[index]) :
                    theme_combo_order_value(dialog->action[index]);
    if (selection < 0) return PAK_NONE;
    if (code) {
        if (selection == 1) return PAK_CALL;
        if (selection == 2) return PAK_INLINE;
        return PAK_NONE;
    }
    return selection;
}

static void custom_load_action(PartCustomDialog *dialog, int index, const PartAction *action)
{
    if (custom_page_kind(dialog) == PCUSTOM_CODE)
        set_items(dialog->action[index], "不执行|调用已有过程|直接填写汇编",
                  action->kind == PAK_CALL ? 1 : action->kind == PAK_INLINE ? 2 : 0);
    else
        set_ordered_items(dialog->action[index], parts_action_choices(), action->kind, custom_action_order);
    custom_set_int(dialog->value[index], action->value);
    SendMessageW(dialog->wave[index], CB_SETCURSEL,
                 action->kind == PAK_DAC_START_WAVE && action->value >= 0 && action->value <= 3 ?
                 action->value : 0, 0);
    set_text(dialog->text[index], action->text);
}

static void custom_layout(PartCustomDialog *dialog)
{
    RECT bounds;
    int width, height, bottom, right, area, cell, page, rule, key, timer, code;
    int behavior, trigger, event, conditional, argument;
    int i, x, y, second_column, action_y, right_width, text_y, text_height;
    int compact, list_top, first_row, second_row, compare_row, action_gap, status_height;
    const char *label;
    page = custom_page_kind(dialog);
    rule = page == PCUSTOM_RULES;
    key = page == PCUSTOM_KEYS;
    timer = page == PCUSTOM_TIMER;
    code = page == PCUSTOM_CODE;
    behavior = key ? custom_selected(dialog->select[0]) : PKB_INHERIT;
    trigger = key ? custom_selected(dialog->select[1]) : PKT_INHERIT;
    event = rule || (code && dialog->row == PH_EVENT) ?
            theme_combo_order_value(dialog->select[0]) : PEV_NONE;
    conditional = rule && custom_selected(dialog->select[2]) > PCO_ALWAYS;
    label = custom_argument_label(event);
    argument = label != NULL;
    if (label) tell(dialog->number_label[0], label);
    GetClientRect(dialog->window, &bounds);
    width = bounds.right;
    height = bounds.bottom;
    bottom = height - 49;
    compact = height < 520;
    list_top = compact ? 70 : 84;
    first_row = compact ? 106 : 124;
    second_row = first_row + (compact ? 40 : 49);
    compare_row = second_row + (compact ? 40 : 49);
    action_gap = compact ? 39 : 52;
    status_height = compact ? 33 : 42;
    right = timer ? 18 : width >= 790 ? 209 : 177;
    area = width - right - 16;
    cell = (area - 12) / 2;
    position(dialog->title, 16, 14, width - 32, 24, 1);
    position(dialog->page_label, 16, list_top - 36, 85, 22, dialog->page_count > 1);
    position(dialog->page_box, 108, list_top - 40, 232, 164, dialog->page_count > 1);
    position(dialog->list, 16, list_top, right - 30, bottom - list_top - 9, !timer);
    position(dialog->summary, right, list_top, area, first_row - list_top, 1);
    position(dialog->status, right, bottom - status_height, area, status_height, 1);
    position(dialog->reset, 16, bottom, 94, 30, 1);
    position(dialog->apply, width - 214, bottom, 98, 30, 1);
    position(dialog->cancel, width - 108, bottom, 92, 30, 1);
    position(dialog->up, 117, bottom, 54, 30, rule);
    position(dialog->down, 177, bottom, 54, 30, rule);
    for (i = 0; i < 3; ++i) {
        int visible = timer || (key && i < 2) || rule ||
            (code && dialog->row == PH_EVENT && i == 0);
        if (timer) {
            x = right;
            y = first_row + 50 * i;
        } else {
            second_column = i == 1;
            x = right + second_column * (cell + 12);
            y = i == 2 ? second_row : first_row;
        }
        right_width = timer ? area : cell;
        position(dialog->select_label[i], x, y, right_width, 20, visible);
        position(dialog->select[i], x, y + 20, right_width, 194, visible);
        if (visible) SendMessageW(dialog->select[i], CB_SETDROPPEDWIDTH, area, 0);
    }
    if (key) {
        x = right;
        y = second_row;
        position(dialog->number_label[0], x, y, cell, 20, trigger == PKT_LONG || trigger == PKT_REPEAT);
        position(dialog->number[0], x, y + 19, cell, 25, trigger == PKT_LONG || trigger == PKT_REPEAT);
        x += cell + 12;
        position(dialog->number_label[1], x, y, cell, 20, trigger == PKT_REPEAT);
        position(dialog->number[1], x, y + 19, cell, 25, trigger == PKT_REPEAT);
    } else {
        x = right + cell + 12;
        y = code ? first_row : second_row;
        position(dialog->number_label[0], x, y, cell, 20, argument);
        position(dialog->number[0], x, y + 19, cell, 25, argument);
        position(dialog->number_label[1], x, compare_row, cell, 20, conditional);
        position(dialog->number[1], x, compare_row + 19, cell, 25, conditional);
    }
    position(dialog->variable_label, right, compare_row, cell, 20, conditional);
    position(dialog->variable, right, compare_row + 19, cell, 25, conditional);

    action_y = rule ? (conditional ? compare_row : second_row) + action_gap :
        code && dialog->row != PH_EVENT ? first_row :
        (code || trigger != PKT_LONG && trigger != PKT_REPEAT) ? second_row :
        second_row + action_gap;
    if (custom_input_page(page)) action_y = first_row;
    for (i = 0; i < 2; ++i) {
        const int kind = custom_action_kind(dialog, i);
        const int active = !timer && (!code || i == 0) && (!key || behavior != PKB_IGNORE);
        const int wave = kind == PAK_DAC_START_WAVE;
        const char *value_label = wave ? "输出波形" : custom_value_label(kind);
        const char *text_label = custom_action_text_label(kind);
        const int text_visible = active && text_label != NULL;
        x = right + i * (cell + 12);
        right_width = code ? area : cell;
        position(dialog->action_label[i], x, action_y, right_width, 20, active);
        position(dialog->action[i], x, action_y + 20, right_width, 188, active);
        if (active) SendMessageW(dialog->action[i], CB_SETDROPPEDWIDTH,
                                 right_width < 275 ? 275 : right_width, 0);
        if (value_label) tell(dialog->value_label[i], value_label);
        position(dialog->value_label[i], x, action_y + action_gap, right_width, 20, active && value_label);
        position(dialog->value[i], x, action_y + action_gap + 19, right_width, 25,
                 active && value_label && !wave);
        position(dialog->wave[i], x, action_y + action_gap + 19, right_width, 128, active && wave);
        text_y = action_y + (value_label ? 2 * action_gap : action_gap);
        text_height = bottom - status_height - text_y - 22;
        if (text_height < 30) text_height = 30;
        if (kind != PAK_INLINE && kind != PAK_CALL) text_height = 28;
        if (text_label) tell(dialog->text_label[i], text_label);
        position(dialog->text_label[i], x, text_y, right_width, 20, text_visible);
        position(dialog->text[i], x, text_y + 19, right_width, text_height, text_visible);
    }
}

static void custom_populate_row(PartCustomDialog *dialog)
{
    static const char *const timer_names[] = {"开始／取消键", "暂停／继续键", "清屏键"};
    static const char *const timer_defaults[] = {"默认 A", "默认 B", "默认 C"};
    const int page = custom_page_kind(dialog);
    int i;
    if (page == PCUSTOM_KEYS) {
        const PartKeyRule *key = &dialog->draft->key[dialog->row];
        char summary[144];
        if (dialog->row == 15 && dialog->draft->item[PART_KEY].mode == 6)
            strcpy(summary, "F 目前用于往返显示的退出，可替换或同时保留原动作。");
        else
            sprintf(summary, "正在设置 %X 键。可沿用原行为、替换、同时执行或忽略。", dialog->row);
        tell(dialog->summary, summary);
        custom_label_combo(dialog, 0, "原行为", "沿用原动作|替换原动作|同时保留原动作|忽略此键", key->behavior);
        custom_label_combo(dialog, 1, "触发方式", "沿用键盘模式|单次按下|松手触发|长按触发|按住连发", key->trigger);
        custom_label_number(dialog, 0, "长按／首轮（毫秒，0 沿用）", key->hold_ms);
        custom_label_number(dialog, 1, "连发间隔（毫秒，0 沿用）", key->repeat_ms);
        for (i = 0; i < 2; ++i) custom_load_action(dialog, i, &key->action[i]);
    } else if (page == PCUSTOM_RULES) {
        const PartRule *rule = &dialog->draft->rule[dialog->row];
        tell(dialog->summary, "启用一条规则后，按列表顺序执行，先检查事件和条件，再执行动作。");
        custom_events(dialog, parts_event_choices(), rule->event);
        custom_label_combo(dialog, 1, "同轮多个事件", "每个事件执行|本轮最多执行一次", rule->repeat);
        custom_label_combo(dialog, 2, "附加条件", parts_condition_choices(), rule->condition);
        custom_label_number(dialog, 0, "事件参数", rule->argument);
        custom_label_number(dialog, 1, "比较值（0～65535）", rule->compare);
        tell(dialog->variable, rule->variable);
        for (i = 0; i < 2; ++i) custom_load_action(dialog, i, &rule->action[i]);
    } else if (custom_input_page(page)) {
        const PartAction *actions = custom_input_actions(dialog->draft, page, dialog->row);
        char input[32], summary[192];
        custom_input_label(page, dialog->row, input);
        if (page == PCUSTOM_PULSE) {
            sprintf(summary, "%s 每发布一次事件，就依次执行动作。接线和分频可在外层设置。", input);
        } else {
            const PartChoice *input_mode = &dialog->draft->item[PART_SWITCH];
            const char *note = input_mode->mode == 0 ? "默认从 PA 读已映射的位。" :
                input_mode->mode == 4 && input_mode->value[4] ? "当前为低有效，物理电平与逻辑相反。" :
                "电平稳定后触发一次。";
            sprintf(summary, "%s时依次执行动作。%s", input, note);
        }
        tell(dialog->summary, summary);
        for (i = 0; i < 2; ++i) custom_load_action(dialog, i, &actions[i]);
    } else if (page == PCUSTOM_TIMER) {
        char choices[80];
        tell(dialog->summary, "设定实验十的三个控制键。0～9 仍用于录入分钟。");
        for (i = 0; i < 3; ++i) {
            int key = dialog->draft->countdown_key[i];
            sprintf(choices, "%s|A|B|C|D|E|F", timer_defaults[i]);
            custom_label_combo(dialog, i, timer_names[i], choices, key ? key - 9 : 0);
        }
    } else {
        const PartHook *hook = &dialog->draft->hook[dialog->owner->shown];
        const char *events = strchr(parts_event_choices(), '|');
        char choices[1200];
        tell(dialog->summary, dialog->row == PH_EVENT ?
             "收到指定事件后在主循环执行。可调用过程或填入处理指令。" :
             "填写过程名并可附正文，也可直接填指令。程序自动安排调用和返回。");
        snprintf(choices, sizeof(choices), "沿用部件默认事件%s", events ? events : "");
        custom_events(dialog, choices, hook->event);
        custom_label_number(dialog, 0, "事件参数", hook->argument);
        custom_load_action(dialog, 0, &hook->slot[dialog->row]);
    }
    tell(dialog->status, "");
    custom_layout(dialog);
}

static int custom_read_action(PartCustomDialog *dialog, int index, PartAction *result)
{
    const int kind = custom_action_kind(dialog, index);
    const char *number_label = custom_value_label(kind);
    const char *text_label = custom_action_text_label(kind);
    memset(result, 0, sizeof(*result));
    result->kind = kind;
    if (number_label && !custom_get_int(dialog, dialog->value[index], number_label, 0,
                                        kind == PAK_PIT_RELOAD_CHANNEL ? 2 : 255,
                                        &result->value)) return 0;
    if (kind == PAK_DAC_START_WAVE) result->value = custom_selected(dialog->wave[index]);
    if (kind == PAK_IRQ_MASK && (result->value & ~0xC0)) {
        tell(dialog->status, "请选择 IR6／IR7 屏蔽掩码 00H、40H、80H 或 C0H。");
        SetFocus(dialog->value[index]);
        return 0;
    }
    if (text_label) {
        if (!custom_get_text(dialog, dialog->text[index], result->text,
                              sizeof(result->text))) return 0;
        if (!result->text[0]) {
            tell(dialog->status, "这个动作需要填写内容。");
            SetFocus(dialog->text[index]);
            return 0;
        }
        if (kind == PAK_CALL) {
            char name[PART_RULE_NAME_CAP];
            size_t length = strcspn(result->text, "\n");
            if (length >= sizeof(name)) length = 0;
            memcpy(name, result->text, length);
            name[length] = 0;
            if (!parts_name_ok(name)) {
                tell(dialog->status, "请在首行填写有效过程名，例如 SHOW_RESULT。");
                SetFocus(dialog->text[index]);
                return 0;
            }
        } else if (kind == PAK_TDX_CHAR &&
                   ((unsigned char)result->text[0] < 32 ||
                    (unsigned char)result->text[0] > 126 || result->text[1])) {
            tell(dialog->status, "请填写一个 ASCII 字符，例如 M。");
            SetFocus(dialog->text[index]);
            return 0;
        }
    }
    return 1;
}

static int custom_read_argument(PartCustomDialog *dialog, int event, int *argument)
{
    const char *label = custom_argument_label(event);
    *argument = 0;
    return !label || custom_get_int(dialog, dialog->number[0], label, 0,
                                     event == PEV_KEY ? 15 : 255, argument);
}

static int custom_collect_row(PartCustomDialog *dialog)
{
    const int page = custom_page_kind(dialog);
    int i;
    if (page == PCUSTOM_KEYS) {
        PartKeyRule key;
        memset(&key, 0, sizeof(key));
        key.behavior = custom_selected(dialog->select[0]);
        key.trigger = custom_selected(dialog->select[1]);
        if (key.behavior == PKB_IGNORE) key.trigger = PKT_INHERIT;
        if (key.trigger == PKT_LONG || key.trigger == PKT_REPEAT)
            if (!custom_get_int(dialog, dialog->number[0], "长按／首轮", 0, 60000, &key.hold_ms))
                return 0;
        if (key.trigger == PKT_REPEAT)
            if (!custom_get_int(dialog, dialog->number[1], "连发间隔", 0, 60000, &key.repeat_ms))
                return 0;
        if (key.behavior != PKB_IGNORE) {
            for (i = 0; i < 2; ++i)
                if (!custom_read_action(dialog, i, &key.action[i])) return 0;
        }
        dialog->draft->key[dialog->row] = key;
    } else if (page == PCUSTOM_RULES) {
        PartRule rule;
        memset(&rule, 0, sizeof(rule));
        rule.event = theme_combo_order_value(dialog->select[0]);
        if (rule.event != PEV_NONE) {
            rule.repeat = custom_selected(dialog->select[1]);
            rule.condition = custom_selected(dialog->select[2]);
            if (!custom_read_argument(dialog, rule.event, &rule.argument)) return 0;
            if (rule.condition != PCO_ALWAYS) {
                if (!custom_get_text(dialog, dialog->variable, rule.variable, sizeof(rule.variable)))
                    return 0;
                if (!parts_name_ok(rule.variable)) {
                    tell(dialog->status, "请填写要比较的汇编变量名。");
                    SetFocus(dialog->variable);
                    return 0;
                }
                if (!custom_get_int(dialog, dialog->number[1], "比较值", 0, 65535, &rule.compare))
                    return 0;
            }
            for (i = 0; i < 2; ++i)
                if (!custom_read_action(dialog, i, &rule.action[i])) return 0;
            if (!rule.action[0].kind && !rule.action[1].kind) {
                tell(dialog->status, "请为已启用的规则选择至少一个动作。");
                SetFocus(dialog->action[0]);
                return 0;
            }
        }
        dialog->draft->rule[dialog->row] = rule;
    } else if (custom_input_page(page)) {
        PartAction actions[2];
        for (i = 0; i < 2; ++i)
            if (!custom_read_action(dialog, i, &actions[i])) return 0;
        memcpy(custom_input_actions(dialog->draft, page, dialog->row), actions, sizeof(actions));
    } else if (page == PCUSTOM_TIMER) {
        int key[3], used = 0;
        for (i = 0; i < 3; ++i) {
            int selection = custom_selected(dialog->select[i]);
            int effective;
            key[i] = selection > 0 ? selection + 9 : 0;
            effective = key[i] ? key[i] : i + 10;
            if (used & (1 << effective)) {
                tell(dialog->status, "三个倒计时控制键需要使用不同的键。");
                SetFocus(dialog->select[i]);
                return 0;
            }
            used |= 1 << effective;
        }
        memcpy(dialog->draft->countdown_key, key, sizeof(key));
    } else {
        PartHook hook = dialog->draft->hook[dialog->owner->shown];
        if (!custom_read_action(dialog, 0, &hook.slot[dialog->row])) return 0;
        if (dialog->row == PH_EVENT) {
            hook.event = hook.slot[PH_EVENT].kind ? theme_combo_order_value(dialog->select[0]) : PEV_NONE;
            if (!custom_read_argument(dialog, hook.event, &hook.argument)) return 0;
        }
        dialog->draft->hook[dialog->owner->shown] = hook;
    }
    return 1;
}

static void custom_reset_row(PartCustomDialog *dialog)
{
    const int page = custom_page_kind(dialog);
    const int row = dialog->row;
    if (page == PCUSTOM_KEYS) {
        memset(&dialog->draft->key[row], 0, sizeof(dialog->draft->key[row]));
    } else if (page == PCUSTOM_RULES) {
        memset(&dialog->draft->rule[row], 0, sizeof(dialog->draft->rule[row]));
    } else if (custom_input_page(page)) {
        memset(custom_input_actions(dialog->draft, page, row), 0, 2 * sizeof(PartAction));
    } else if (page == PCUSTOM_TIMER) {
        memset(dialog->draft->countdown_key, 0, sizeof(dialog->draft->countdown_key));
    } else {
        PartHook *hook = &dialog->draft->hook[dialog->owner->shown];
        memset(&hook->slot[row], 0, sizeof(hook->slot[row]));
        if (row == PH_EVENT) hook->event = hook->argument = 0;
    }
    custom_fill_list(dialog);
    custom_populate_row(dialog);
}

static void custom_move_rule(PartCustomDialog *dialog, int step)
{
    int source = dialog->row, target = source + step;
    PartRule saved;
    if (custom_page_kind(dialog) != PCUSTOM_RULES || target < 0 ||
        target >= PART_RULE_COUNT || !custom_collect_row(dialog)) return;
    saved = dialog->draft->rule[target];
    dialog->draft->rule[target] = dialog->draft->rule[source];
    dialog->draft->rule[source] = saved;
    dialog->row = target;
    custom_fill_list(dialog);
    custom_populate_row(dialog);
}

static void custom_page_change(PartCustomDialog *dialog)
{
    int next = custom_selected(dialog->page_box);
    if (next < 0 || next >= dialog->page_count || next == dialog->page) return;
    if (!custom_collect_row(dialog)) {
        SendMessageW(dialog->page_box, CB_SETCURSEL, dialog->page, 0);
        return;
    }
    dialog->page = next;
    dialog->row = 0;
    custom_fill_list(dialog);
    custom_populate_row(dialog);
}

static void custom_row_change(PartCustomDialog *dialog)
{
    int next = (int)SendMessageW(dialog->list, LB_GETCURSEL, 0, 0);
    if (next == dialog->row || next < 0 ||
        next >= custom_row_count(custom_page_kind(dialog))) return;
    if (!custom_collect_row(dialog)) {
        SendMessageW(dialog->list, LB_SETCURSEL, dialog->row, 0);
        return;
    }
    dialog->row = next;
    custom_fill_list(dialog);
    custom_populate_row(dialog);
}

static void custom_select_action(PartCustomDialog *dialog, int index)
{
    if (custom_page_kind(dialog) == PCUSTOM_KEYS &&
        custom_action_kind(dialog, index) != PAK_NONE &&
        custom_selected(dialog->select[0]) == PKB_INHERIT)
        SendMessageW(dialog->select[0], CB_SETCURSEL, PKB_REPLACE, 0);
    custom_layout(dialog);
}

static LRESULT CALLBACK custom_event(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    PartCustomDialog *dialog = (PartCustomDialog *)GetWindowLongPtrW(window, GWLP_USERDATA);
    const int id = LOWORD(wparam), event = HIWORD(wparam);
    LRESULT themed;
    if (theme_handle(window, message, wparam, lparam, &themed)) return themed;
    switch (message) {
    case WM_NCCREATE:
        dialog = (PartCustomDialog *)((CREATESTRUCTW *)lparam)->lpCreateParams;
        dialog->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)dialog);
        return TRUE;
    case WM_CREATE:
        if (!custom_make_controls(dialog)) return -1;
        tell(dialog->title, parts_spec(dialog->owner->shown)->name);
        if (dialog->page_count > 1) {
            const int page = custom_page_kind(dialog);
            const char *choices = page == PCUSTOM_KEYS ? "按键映射|自定义汇编" :
                                  page == PCUSTOM_RULES ? "联动规则|自定义汇编" :
                                  page == PCUSTOM_PULSE ? "单脉冲映射|自定义汇编" :
                                  page == PCUSTOM_SWITCH ? "拨码映射|自定义汇编" :
                                  "倒计时换键|自定义汇编";
            set_items(dialog->page_box, choices, 0);
        }
        custom_fill_list(dialog);
        custom_populate_row(dialog);
        return 0;
    case WM_SIZE:
        if (dialog && dialog->summary) custom_layout(dialog);
        return 0;
    case WM_COMMAND:
        if (id == PCUSTOM_ID_PAGE && event == CBN_SELCHANGE) {
            custom_page_change(dialog);
        } else if (id == PCUSTOM_ID_LIST && event == LBN_SELCHANGE) {
            custom_row_change(dialog);
        } else if (id >= PCUSTOM_ID_ACTION && id < PCUSTOM_ID_ACTION + 2 && event == CBN_SELCHANGE) {
            custom_select_action(dialog, id - PCUSTOM_ID_ACTION);
        } else if (id >= PCUSTOM_ID_SELECT && id < PCUSTOM_ID_SELECT + 3 && event == CBN_SELCHANGE) {
            if (custom_page_kind(dialog) == PCUSTOM_KEYS && id == PCUSTOM_ID_SELECT &&
                custom_selected(dialog->select[0]) == PKB_INHERIT) {
                theme_combo_order_select(dialog->action[0], PAK_NONE);
                theme_combo_order_select(dialog->action[1], PAK_NONE);
            }
            custom_layout(dialog);
        } else if (id == PCUSTOM_ID_RESET && event == BN_CLICKED) {
            custom_reset_row(dialog);
        } else if ((id == PCUSTOM_ID_UP || id == PCUSTOM_ID_DOWN) && event == BN_CLICKED) {
            custom_move_rule(dialog, id == PCUSTOM_ID_UP ? -1 : 1);
        } else if (id == IDCANCEL) {
            DestroyWindow(window);
        } else if (id == IDOK && custom_collect_row(dialog)) {
            dialog->accepted = 1;
            DestroyWindow(window);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static int part_edit_custom(PartDialog *owner)
{
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD extended = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    HINSTANCE instance = GetModuleHandleW(NULL);
    WNDCLASSW klass;
    PartCustomDialog dialog;
    HWND window;
    MSG message;
    RECT area, bounds;
    int width, height, x, y, status = 1;
    memset(&klass, 0, sizeof(klass));
    klass.lpfnWndProc = custom_event;
    klass.hInstance = instance;
    klass.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    klass.lpszClassName = part_custom_class;
    if (!RegisterClassW(&klass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 0;

    memset(&dialog, 0, sizeof(dialog));
    dialog.owner = owner;
    dialog.draft = (PartsProfile *)malloc(sizeof(*dialog.draft));
    if (!dialog.draft) {
        tell(owner->status, "内存不足，无法打开自定义设置。");
        return 0;
    }
    *dialog.draft = owner->draft;
    if (owner->shown == PART_KEY)
        dialog.pages[dialog.page_count++] = PCUSTOM_KEYS;
    else if (owner->shown == PART_LINK)
        dialog.pages[dialog.page_count++] = PCUSTOM_RULES;
    else if (owner->shown == PART_PULSE)
        dialog.pages[dialog.page_count++] = PCUSTOM_PULSE;
    else if (owner->shown == PART_SWITCH)
        dialog.pages[dialog.page_count++] = PCUSTOM_SWITCH;
    else if (owner->shown == PART_PIT && owner->draft.item[PART_PIT].mode == 5)
        dialog.pages[dialog.page_count++] = PCUSTOM_TIMER;
    dialog.pages[dialog.page_count++] = PCUSTOM_CODE;

    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0))
        SetRect(&area, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SetRect(&bounds, 0, 0, 840, 620);
    AdjustWindowRectEx(&bounds, style, FALSE, extended);
    width = bounds.right - bounds.left;
    height = bounds.bottom - bounds.top;
    if (width > area.right - area.left) width = area.right - area.left;
    if (height > area.bottom - area.top) height = area.bottom - area.top;
    GetWindowRect(owner->window, &bounds);
    x = bounds.left + (bounds.right - bounds.left - width) / 2;
    y = bounds.top + (bounds.bottom - bounds.top - height) / 2;
    if (x + width > area.right) x = area.right - width;
    if (y + height > area.bottom) y = area.bottom - height;
    if (x < area.left) x = area.left;
    if (y < area.top) y = area.top;
    window = CreateWindowExW(extended, part_custom_class, L"部件自定义设置", style,
                             x, y, width, height, owner->window, NULL, instance, &dialog);
    if (window) {
        EnableWindow(owner->window, FALSE);
        ShowWindow(window, SW_SHOW);
        SetFocus(custom_page_kind(&dialog) == PCUSTOM_TIMER ? dialog.select[0] : dialog.list);
        while (IsWindow(window) && (status = GetMessageW(&message, NULL, 0, 0)) > 0) {
            if (!IsDialogMessageW(window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (IsWindow(window)) DestroyWindow(window);
        EnableWindow(owner->window, TRUE);
        SetActiveWindow(owner->window);
        SetFocus(owner->custom);
        if (status == 0) PostQuitMessage((int)message.wParam);
    }
    if (dialog.accepted) owner->draft = *dialog.draft;
    free(dialog.draft);
    return dialog.accepted;
}
