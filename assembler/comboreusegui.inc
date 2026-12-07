static void reuse_write_span(TaskWriter *writer, const char *label, const char *question,
                             size_t length, ComboSourceSpan span) {
    if (span.begin >= span.end || span.end > length) return;
    task_write(writer, "    %s「%.*s」\n", label, (int)(span.end - span.begin), question + span.begin);
}

static void reuse_read_provenance(void) {
    ComboSpec parsed;
    ComboParseTrace trace;
    char notes[16000];
    const ComboSpec *source = &ui.reuse_source->combo;
    memset(ui.reuse_origin, 0, sizeof(ui.reuse_origin));
    if (!source->question[0] || combo_parse_traced(source->question, &parsed, notes, sizeof(notes), NULL, &trace))
        return;
    if (parsed.rows == source->rows &&
        !memcmp(parsed.rule, source->rule, (size_t)source->rows * sizeof(ComboRule)))
        memcpy(ui.reuse_origin, trace.rule, (size_t)source->rows * sizeof(ComboRuleSource));
}

static void reuse_describe_group(TaskWriter *writer, int leader, unsigned char status) {
    const ComboSpec *source = &ui.reuse_source->combo;
    const size_t length = strlen(source->question);
    char value[32], guard[400];
    int i, first, end;
    if (!combo_reuse_group(source, leader, &first, &end)) return;
    task_write(writer, "\n源第 %d～%d 条%s\n\n", first + 1, end,
               status == COMBO_REUSE_GROUP_DEPENDENCY ? "（自动补入）" :
               ui.reuse_count ? "（手动选中）" : "");
    for (i = first; i < end; ++i) {
        const ComboRule *rule = &source->rule[i];
        const ComboRuleSource *origin = &ui.reuse_origin[i];
        if (rule->event == CE_ELSE) task_write(writer, "%02d  否则 → ", i + 1);
        else if (rule->event == CE_ELSE_IF) {
            guard_text(guard, rule);
            task_write(writer, "%02d  否则若 %s → ", i + 1, guard);
        }
        else if (rule->event == CE_CHAIN) task_write(writer, "%02d  接续动作 → ", i + 1);
        else {
            event_text(value, rule->event, rule->event_arg);
            guard_text(guard, rule);
            task_write(writer, "%02d  %s(%s) · %s → ", i + 1, combo_event_name(rule->event), value, guard);
        }
        task_write(writer, "%s(%d,%d)\n", combo_action_name(rule->action), rule->arg, rule->extra);
        reuse_write_span(writer, "事件 ", source->question, length, origin->event);
        reuse_write_span(writer, "条件 ", source->question, length, origin->condition);
        reuse_write_span(writer, "动作 ", source->question, length, origin->action);
    }
}

static void reuse_report(const ComboReuseSetReview *review, const char *report, const char *error) {
    TaskWriter writer;
    char path[MAX_PATH * 3];
    int i;
    task_writer_init(&writer, ui.report_text, sizeof(ui.report_text));
    if (WideCharToMultiByte(CP_UTF8, 0, ui.reuse_path, -1, path, sizeof(path), NULL, NULL))
        task_write(&writer, "源工程 %s\n", path);
    task_write(&writer, "当前草稿已有 %d 条规则。所选 %d 组，共 %d 条。\n",
               ui.spec.rows, review->group_count, review->row_count);
    if (*report) task_write(&writer, "\n%s\n", report);
    if (error) task_write(&writer, "\n%s\n", error);
    for (i = 0; i < ui.reuse_source->combo.rows; ++i)
        if (review->groups[i] != COMBO_REUSE_GROUP_NONE)
            reuse_describe_group(&writer, i, review->groups[i]);
    put(ui.report, ui.report_text);
}

static int reuse_pick_item(HWND box) {
    const int selected = pick_value(box);
    return selected < 0 ? -1 : (int)SendMessageW(box, CB_GETITEMDATA, (WPARAM)selected, 0);
}

static void reuse_add_item(HWND box, const char *text, int data) {
    WCHAR wide[400];
    LRESULT position;
    utf8(text, wide, 400);
    position = SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)wide);
    if (position >= 0) SendMessageW(box, CB_SETITEMDATA, (WPARAM)position, (LPARAM)data);
}

enum {
    REUSE_VARIABLE, REUSE_CLOCK, REUSE_DELAY, REUSE_PERIODIC, REUSE_ADC_SESSION, REUSE_SRAM_RECORD,
    REUSE_BINDING_SHIFT = 8, REUSE_BINDING_MASK = 0xff
};

static const struct {
    const char *label;
    int first, count;
} reuse_slot_type[] = {
    {"V", 1, COMBO_VAR_LIMIT},
    {"T", 2, COMBO_AUX_CLOCKS},
    {"延时槽 ", 1, COMBO_DELAY_SLOTS},
    {"周期槽 ", 1, COMBO_PERIODIC_SLOTS},
    {"ADC 确认会话 ", 1, COMBO_ADC_BAND_SESSION_LIMIT},
    {"SRAM 记录 R", 1, COMBO_SRAM_RECORDS}
};

static int *reuse_binding_slot(int key) {
    const int kind = key >> REUSE_BINDING_SHIFT, slot = key & REUSE_BINDING_MASK;
    if (kind < REUSE_VARIABLE || kind > REUSE_SRAM_RECORD || slot >= reuse_slot_type[kind].count) return NULL;
    switch (kind) {
    case REUSE_VARIABLE: return &ui.reuse_bindings.var[slot];
    case REUSE_CLOCK: return &ui.reuse_bindings.clock[slot];
    case REUSE_DELAY: return &ui.reuse_bindings.delay[slot];
    case REUSE_PERIODIC: return &ui.reuse_bindings.periodic[slot];
    case REUSE_ADC_SESSION: return &ui.reuse_bindings.adc_session[slot];
    case REUSE_SRAM_RECORD: return &ui.reuse_bindings.sram_record[slot];
    }
    return NULL;
}

static void reuse_slot_text(char *text, const ComboSpec *spec, int kind, int index) {
    const char *name = kind == REUSE_VARIABLE ? spec->var_name[index] : "";
    sprintf(text, "%s%d%s%s", reuse_slot_type[kind].label, reuse_slot_type[kind].first + index,
            *name ? "  " : "", name);
}

static int reuse_sram_slot(int key) {
    const int slot = key & REUSE_BINDING_MASK;
    return (key >> REUSE_BINDING_SHIFT) == REUSE_SRAM_RECORD && slot < (int)COMBO_SRAM_RECORDS ? slot : -1;
}

static void reuse_sram_options(int key) {
    const int slot = reuse_sram_slot(key);
    const int visible = slot >= 0, changed = visible != ui.reuse_offset_visible;
    char text[100], hint[112];
    ui.reuse_offset_visible = visible;
    ShowWindow(ui.reuse_sram_label, visible ? SW_SHOW : SW_HIDE);
    ShowWindow(ui.reuse_sram_offset, visible ? SW_SHOW : SW_HIDE);
    ShowWindow(ui.reuse_sram_hint, visible ? SW_SHOW : SW_HIDE);
    if (visible) {
        if (!read_text(ui.reuse_sram_offset, text, sizeof(text)) || strcmp(text, ui.reuse_offset_text[slot])) {
            ui.reuse_offset_sync = 1;
            put(ui.reuse_sram_offset, ui.reuse_offset_text[slot]);
            ui.reuse_offset_sync = 0;
        }
        sprintf(hint, "源地址 8000:%04XH（留空沿用）", ui.reuse_source_base[slot]);
        put(ui.reuse_sram_hint, hint);
    }
    if (changed) layout();
}

static void reuse_target_options(void) {
    const int key = reuse_pick_item(ui.reuse_binding);
    const int *binding = reuse_binding_slot(key);
    int kind, number, first, i;
    char name[112];
    SendMessageW(ui.reuse_target, CB_RESETCONTENT, 0, 0);
    EnableWindow(ui.reuse_target, binding != NULL);
    reuse_sram_options(key);
    if (!binding) return;
    kind = key >> REUSE_BINDING_SHIFT;
    number = *binding;
    first = reuse_slot_type[kind].first;
    reuse_add_item(ui.reuse_target, "自动", 0);
    for (i = 0; i < reuse_slot_type[kind].count; ++i) {
        reuse_slot_text(name, &ui.spec, kind, i);
        reuse_add_item(ui.reuse_target, name, first + i);
    }
    set_pick(ui.reuse_target, number ? number - first + 1 : 0);
}

static void reuse_add_bindings(int kind, unsigned mask, int active_key) {
    char name[112];
    int i;
    for (i = 0; i < reuse_slot_type[kind].count; ++i) {
        const int key = (kind << REUSE_BINDING_SHIFT) | i;
        if (!(mask & (1u << i))) {
            *reuse_binding_slot(key) = 0;
            if (kind == REUSE_SRAM_RECORD) {
                ui.reuse_bindings.sram_offset[i] = 0;
                ui.reuse_bindings.sram_explicit_offsets &= ~(1u << i);
                ui.reuse_offset_invalid &= ~(1u << i);
                ui.reuse_offset_text[i][0] = '\0';
            }
            continue;
        }
        reuse_slot_text(name, &ui.reuse_source->combo, kind, i);
        reuse_add_item(ui.reuse_binding, name, key);
        if (key == active_key)
            set_pick(ui.reuse_binding, (int)SendMessageW(ui.reuse_binding, CB_GETCOUNT, 0, 0) - 1);
    }
}

static void reuse_set_ready(int ready) {
    ui.reuse_ready = ready;
    EnableWindow(GetDlgItem(ui.w, ID_REUSE_IMPORT), ready);
}

static unsigned reuse_collect_rows(int *rows) {
    int i;
    unsigned count = 0;
    if (!ui.reuse_count) {
        rows[0] = ui.reuse_row;
        return 1;
    }
    for (i = 0; i < ui.reuse_source->combo.rows; ++i)
        if (ui.reuse_selection[i]) rows[count++] = i;
    return count;
}

static void reuse_update_group_buttons(void) {
    HWND toggle = GetDlgItem(ui.w, ID_REUSE_TOGGLE_GROUP);
    const int has_group = ui.reuse_row >= 0;
    char status[80];
    EnableWindow(toggle, has_group);
    EnableWindow(GetDlgItem(ui.w, ID_REUSE_CLEAR_GROUPS), ui.reuse_count != 0);
    EnableWindow(GetDlgItem(ui.w, ID_REUSE_DEPENDENCIES), has_group);
    put(toggle, has_group && ui.reuse_selection[ui.reuse_row] ? "移出当前组" : "加入当前组");
    if (ui.reuse_count) {
        sprintf(status, "手动选择了 %d 组", ui.reuse_count);
        put(ui.reuse_selection_label, status);
    } else put(ui.reuse_selection_label, has_group ? "预览当前下拉组" : "");
}

static void reuse_inspect_group(int reset_bindings, const char *message) {
    ComboReuseSetReview review;
    const char *error, *guidance = message;
    int rows[COMBO_LIMIT];
    const int active_key = reset_bindings ? -1 : reuse_pick_item(ui.reuse_binding);
    int has_bindings;
    if (reset_bindings) {
        memset(&ui.reuse_bindings, 0, sizeof(ui.reuse_bindings));
        memset(ui.reuse_offset_text, 0, sizeof(ui.reuse_offset_text));
        ui.reuse_offset_invalid = 0;
    }
    reuse_set_ready(0);
    reuse_update_group_buttons();
    memset(&review, 0, sizeof(review));
    SendMessageW(ui.reuse_binding, CB_RESETCONTENT, 0, 0);
    if (!ui.reuse_source || ui.reuse_row < 0) {
        error = "选择包含组合规则的 MASMSET 工程。";
        put(ui.report, error);
    } else {
        const unsigned count = reuse_collect_rows(rows);
        error = combo_reuse_set_inspect(ui.reuse_source, rows, count, ui.reuse_dependencies,
                                        &ui.spec, &ui.reuse_bindings, &review);
        memcpy(ui.reuse_source_base, review.bindings.sram_source_base, sizeof(ui.reuse_source_base));
        reuse_add_bindings(REUSE_VARIABLE, review.bindings.vars, active_key);
        reuse_add_bindings(REUSE_CLOCK, review.bindings.clocks, active_key);
        reuse_add_bindings(REUSE_DELAY, review.bindings.delays, active_key);
        reuse_add_bindings(REUSE_PERIODIC, review.bindings.periodic, active_key);
        reuse_add_bindings(REUSE_ADC_SESSION, review.bindings.adc_sessions, active_key);
        reuse_add_bindings(REUSE_SRAM_RECORD, review.bindings.sram_records, active_key);
        if (ui.reuse_offset_invalid) error = "SRAM 目标偏移须在 0000H～3FFFH。留空沿用源地址。";
        if (error) guidance = "";
        else if (!guidance) {
            if (review.bindings.sram_records)
                guidance = "自动绑定沿用源记录号。目标偏移留空时沿用源地址，填 0000H 可显式使用零偏移。";
            else if (review.bindings.adc_sessions)
                guidance = "选择目标绑定后预览导入。ADC 确认会话选择“自动”时沿用源会话号。";
            else if (review.bindings.delays || review.bindings.periodic)
                guidance = "选择目标绑定后预览导入。延时槽和周期槽选择“自动”时沿用源槽号。";
            else guidance = "选择目标绑定后预览导入，核对依赖和追加位置。";
        }
        reuse_report(&review, guidance, error);
    }
    EnableWindow(GetDlgItem(ui.w, ID_REUSE_PREVIEW), !error);
    has_bindings = SendMessageW(ui.reuse_binding, CB_GETCOUNT, 0, 0) > 0;
    EnableWindow(ui.reuse_binding, has_bindings);
    if (has_bindings && pick_value(ui.reuse_binding) < 0) set_pick(ui.reuse_binding, 0);
    reuse_target_options();
}

static void reuse_update_sram_offset(void) {
    const int slot = reuse_sram_slot(reuse_pick_item(ui.reuse_binding));
    unsigned bit;
    char *text;
    int offset;
    if (ui.reuse_offset_sync || !ui.reuse_offset_visible || slot < 0) return;
    bit = 1u << slot;
    text = ui.reuse_offset_text[slot];
    reuse_set_ready(0);
    if (!read_text(ui.reuse_sram_offset, text, sizeof(ui.reuse_offset_text[slot]))) {
        ui.reuse_offset_invalid |= bit;
        EnableWindow(GetDlgItem(ui.w, ID_REUSE_PREVIEW), FALSE);
        notice("无法读取 SRAM 目标偏移。", 1);
        return;
    }
    ui.reuse_offset_invalid &= ~bit;
    ui.reuse_bindings.sram_explicit_offsets &= ~bit;
    ui.reuse_bindings.sram_offset[slot] = 0;
    if (text[strspn(text, " \t")]) {
        if (parse_number(text, 0, &offset) && offset >= 0 && offset <= 0x3FFF) {
            ui.reuse_bindings.sram_explicit_offsets |= bit;
            ui.reuse_bindings.sram_offset[slot] = offset;
        } else ui.reuse_offset_invalid |= bit;
    }
    reuse_inspect_group(0, "SRAM 目标偏移已修改。请重新预览。");
    notice(ui.reuse_offset_invalid ? "请将 SRAM 目标偏移填为 0000H～3FFFH 或留空。"
                                   : "已更改 SRAM 目标偏移。请重新预览。",
           ui.reuse_offset_invalid != 0u);
}

static void reuse_fill_groups(int reset) {
    int row = 0, first, end, position = 0, selected = 0;
    char text[240];
    SendMessageW(ui.reuse_group, CB_RESETCONTENT, 0, 0);
    EnableWindow(ui.reuse_group, ui.reuse_source != NULL);
    if (ui.reuse_source) {
        const ComboSpec *source = &ui.reuse_source->combo;
        SetWindowTextW(ui.reuse_path_label, ui.reuse_path);
        while (row < source->rows && combo_reuse_group(source, row, &first, &end)) {
            const ComboRule *rule = &source->rule[first];
            if (first != row || end <= first || end > source->rows) break;
            sprintf(text, "%02d–%02d  %s → %s", first + 1, end,
                    combo_event_name(rule->event), combo_action_name(rule->action));
            reuse_add_item(ui.reuse_group, text, first);
            if (!reset && ui.reuse_row == first) selected = position;
            ++position;
            row = end;
        }
    }
    if (position) set_pick(ui.reuse_group, selected);
    ui.reuse_row = reuse_pick_item(ui.reuse_group);
    reuse_inspect_group(reset, NULL);
}

static void reuse_open_source(void) {
    static const WCHAR filter[] = L"MicroASM (*.MASMSET)\0*.MASMSET\0All files (*.*)\0*.*\0";
    WCHAR path[MAX_PATH] = {0}, caption[48];
    Project *source;
    const char *error;
    utf8("选择源组合工程", caption, 48);
    if (!ui.dialog(ui.w, path, filter, L"MASMSET", caption, 1)) return;
    source = (Project *)malloc(sizeof(*source));
    if (!source) { notice("内存不足，无法读取源工程。", 1); return; }
    error = project_load(path, source);
    if (!error && (!source->combo.active || source->combo.rows < 1)) error = "源工程须包含组合规则。";
    if (error) { free(source); notice(error, 1); return; }
    free(ui.reuse_source);
    ui.reuse_source = source;
    ui.reuse_count = 0;
    memset(ui.reuse_selection, 0, sizeof(ui.reuse_selection));
    lstrcpynW(ui.reuse_path, path, MAX_PATH);
    reuse_read_provenance();
    reuse_fill_groups(1);
    notice("已读取源工程。可预览当前组，也可选择多组后一起导入。", 0);
}

static void reuse_update_binding(void) {
    const int source = reuse_pick_item(ui.reuse_binding);
    const int target = reuse_pick_item(ui.reuse_target);
    int *binding = reuse_binding_slot(source);
    if (!binding || target < 0) return;
    *binding = target;
    reuse_inspect_group(0, "目标绑定已修改。请重新预览依赖和追加位置。");
    notice("已更改目标绑定。请重新预览。", 0);
}

static void reuse_preview(int apply_changes) {
    ComboSpec candidate;
    ComboReuseSetReview review;
    const char *error;
    char report[20000], status[160];
    int rows[COMBO_LIMIT], before, appended;
    unsigned count;
    if (!ui.reuse_source || ui.reuse_row < 0 || (apply_changes && !ui.reuse_ready)) return;
    if (ui.reuse_offset_invalid) return;
    count = reuse_collect_rows(rows);
    report[0] = 0;
    memset(&review, 0, sizeof(review));
    error = combo_reuse_set_preview(ui.reuse_source, rows, count, ui.reuse_dependencies, &ui.spec,
                                    &ui.reuse_bindings, &candidate, &review, report, sizeof(report));
    reuse_report(&review, report, error);
    reuse_set_ready(!error);
    if (error) { notice(error, 1); return; }
    if (!apply_changes) {
        notice("预览已通过。核对绑定和依赖后可追加到草稿。", 0);
        return;
    }
    before = ui.spec.rows;
    appended = candidate.rows - before;
    ui.spec = candidate;
    memset(ui.trace.rule + before, 0, (size_t)appended * sizeof(ui.trace.rule[0]));
    memset(ui.changed_row + before, 0, (size_t)appended * sizeof(ui.changed_row[0]));
    mark_dirty();
    ui.selected = review.bindings.target_first;
    set_pick(ui.view, RULES);
    change_page(RULES);
    SetFocus(ui.list);
    sprintf(status, "已追加第 %d～%d 条规则到当前草稿。",
            review.bindings.target_first + 1, review.bindings.target_end);
    notice(status, 0);
}

static void reuse_page(void) {
    HWND dependencies;
    button("选择源工程", ID_REUSE_SOURCE, 18, 51, 113, 1);
    ui.reuse_group = pick(ID_REUSE_GROUP, 143, 53, 320);
    SendMessageW(ui.reuse_group, CB_SETDROPPEDWIDTH, 455, 0);
    button("预览导入", ID_REUSE_PREVIEW, 475, 51, 107, 0);
    button("追加到草稿", ID_REUSE_IMPORT, 594, 51, 150, 0);
    ui.reuse_path_label = control(L"STATIC", "尚未选择源工程", SS_PATHELLIPSIS, 0, ID_REUSE_PATH,
                                  18, 84, 726, 24, 1);
    label("源资源", 18, 113, 112);
    ui.reuse_binding = pick(ID_REUSE_BINDING, 138, 110, 219);
    label("目标绑定", 373, 113, 75);
    ui.reuse_target = pick(ID_REUSE_TARGET, 451, 110, 293);
    button("加入当前组", ID_REUSE_TOGGLE_GROUP, 18, 143, 125, 0);
    button("清空已选组", ID_REUSE_CLEAR_GROUPS, 156, 143, 125, 0);
    dependencies = control(L"BUTTON", "同时导入唯一依赖", BS_AUTOCHECKBOX | WS_TABSTOP,
                           0, ID_REUSE_DEPENDENCIES, 295, 144, 185, 26, 1);
    SendMessageW(dependencies, BM_SETCHECK, ui.reuse_dependencies ? BST_CHECKED : BST_UNCHECKED, 0);
    ui.reuse_selection_label = control(L"STATIC", "", 0, 0, 0, 495, 146, 249, 24, 1);
    ui.reuse_offset_visible = 0;
    ui.reuse_offset_sync = 1;
    ui.reuse_sram_label = control(L"STATIC", "目标地址 8000:", 0, 0, 0, 18, 180, 119, 25, 1);
    ui.reuse_sram_offset = value(ID_REUSE_SRAM_OFFSET, 138, 177, 116);
    ui.reuse_sram_hint = control(L"STATIC", "", 0, 0, ID_REUSE_SRAM_HINT, 269, 180, 475, 25, 1);
    ui.reuse_offset_sync = 0;
    put(ui.note, "预览后确认所选组、依赖和目标绑定，再一起追加到草稿。");
    new_report();
    reuse_fill_groups(0);
}

static void reuse_command(int id, int notification) {
    if (id == ID_REUSE_SOURCE) reuse_open_source();
    else if (id == ID_REUSE_GROUP && notification == CBN_SELCHANGE) {
        ui.reuse_row = reuse_pick_item(ui.reuse_group);
        if (ui.reuse_count) reuse_update_group_buttons();
        else reuse_inspect_group(1, NULL);
    } else if (id == ID_REUSE_TOGGLE_GROUP && ui.reuse_row >= 0) {
        unsigned char *selected = &ui.reuse_selection[ui.reuse_row];
        *selected = !*selected;
        ui.reuse_count += *selected ? 1 : -1;
        reuse_inspect_group(0, NULL);
    } else if (id == ID_REUSE_CLEAR_GROUPS) {
        ui.reuse_count = 0;
        memset(ui.reuse_selection, 0, sizeof(ui.reuse_selection));
        reuse_inspect_group(1, NULL);
    } else if (id == ID_REUSE_DEPENDENCIES) {
        ui.reuse_dependencies = SendMessageW(GetDlgItem(ui.w, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
        reuse_inspect_group(0, NULL);
    } else if (id == ID_REUSE_BINDING && notification == CBN_SELCHANGE) reuse_target_options();
    else if (id == ID_REUSE_TARGET && notification == CBN_SELCHANGE) reuse_update_binding();
    else if (id == ID_REUSE_PREVIEW || id == ID_REUSE_IMPORT) reuse_preview(id == ID_REUSE_IMPORT);
}
