enum { MODE_OUTPUT_ACTION = -1 };
enum { MODE_ADC_ARM, MODE_ADC_CLOSE, MODE_ADC_SAMPLE, MODE_ADC_MEAN };

static int mode_event(void) {
    return theme_combo_order_value(ui.mode_event);
}

static int mode_needs_event_arg(int event) {
    return event != CE_KK1 && event != CE_KK2 && event != CE_ADC_DONE && event != CE_TIMER_DONE;
}

static int mode_mean_available(void) {
    /* The initial step also executes on boot and reset. */
    return mode_event() == CE_ADC_BAND && pick_value(ui.mode_stage) > 0;
}

static const char *mode_parameter_hint(int event) {
    const char *hint = event_hint(event);
    if (event == CE_ADC_BAND) return "ADC 参数填低阈值/高阈值/方向，可附确认数、首次触发和会话号。会话号也可下拉选择。";
    if (hint) return hint;
    if (event == CE_KEY) return "事件参数填矩阵键 0～F。";
    if (event == CE_SWITCH_CHANGED) return "事件参数填需要观察的 PA 位掩码，例如 01H。";
    if (event == CE_PERIODIC_SLOT || event == CE_DELAY_DONE) return "事件参数填任务槽号 1～4。";
    if (event == CE_CLOCK_DONE) return "事件参数填附加计时器编号 2 或 3。";
    return "所选事件的参数由工程自动填写。";
}

static void mode_help(void) {
    const int condition = theme_combo_order_value(ui.mode_condition);
    EnableWindow(ui.mode_compare, condition != CC_ALWAYS);
    if (pick_value(ui.mode_action_kind) == MODE_ADC_MEAN)
        put(ui.note, mode_mean_available() ? action_help(CA_ADC_BAND_MEAN) :
            "确认均值用于 ADC 阈值事件切换到的第 2～8 档。首档也会在上电和复位时执行。");
    else if (combo_is_runtime_state(condition)) put(ui.note, state_condition_hint());
    else if (condition == CC_COMPARE_OPERANDS) put(ui.note, "变量比较可填 ADC>=V2 或 V1!=V8。");
    else if (named_condition(condition)) put(ui.note, "变量比较填变量号和比较值，例如 V2,128。");
    else put(ui.note, mode_parameter_hint(mode_event()));
}

static void mode_select_event(void) {
    const int event = mode_event();
    const char *value = "0";
    if (event == CE_KEY) value = "A";
    else if (event == CE_ADC_BAND) value = "64/128/1";
    else if (event == CE_SWITCH_CHANGED) value = "01H";
    else if (event == CE_PERIODIC_SLOT || event == CE_DELAY_DONE) value = "1";
    else if (event == CE_CLOCK_DONE) value = "2";
    put(ui.mode_arg, value);
    EnableWindow(ui.mode_arg, mode_needs_event_arg(event));
    EnableWindow(ui.mode_session, event == CE_ADC_BAND);
    mode_help();
}

static void mode_select_condition(void) {
    const int kind = theme_combo_order_value(ui.mode_condition);
    char text[32];
    if (combo_is_runtime_state(kind)) sprintf(text, "1/%s", combo_runtime_state_name(kind, 1));
    else if (kind == CC_COMPARE_OPERANDS) strcpy(text, "V1>=V2");
    else if (named_condition(kind)) strcpy(text, "V1,0");
    else strcpy(text, "0");
    put(ui.mode_compare, text);
    mode_help();
}

static size_t mode_stage_separator(const char *text) {
    if (*text == ',') return 1u;
    if (!strncmp(text, "，", strlen("，"))) return strlen("，");
    if (!strncmp(text, "、", strlen("、"))) return strlen("、");
    return 0u;
}

static int mode_read_stages(ComboModeSequence *sequence, int action) {
    char input[256], token[32];
    const char *start, *end, *text;
    size_t length, delimiter;
    int value, i;
    if (!read_text(ui.mode_values, input, sizeof(input))) return 0;
    text = input;
    while (*text == ' ' || *text == '\t') ++text;
    while (*text) {
        ComboModeStep *step;
        start = text;
        while (*text && *text != ' ' && *text != '\t' && !mode_stage_separator(text)) ++text;
        length = (size_t)(text - start);
        if (!length || length >= sizeof(token) || sequence->count == COMBO_MODE_STEP_LIMIT) return 0;
        memcpy(token, start, length);
        token[length] = '\0';
        if (!parse_number(token, 0, &value) || value < 0 || value > 255) return 0;
        step = &sequence->step[sequence->count];
        *step = ui.mode_steps[sequence->count++];
        for (i = 0; i < step->actions; ++i) {
            if (step->action[i].action != MODE_OUTPUT_ACTION) continue;
            step->action[i].action = action;
            step->action[i].arg = value;
        }
        end = text;
        while (*end == ' ' || *end == '\t') ++end;
        delimiter = mode_stage_separator(end);
        if (delimiter) {
            end += delimiter;
            while (*end == ' ' || *end == '\t') ++end;
            if (!*end) return 0;
        }
        text = end;
    }
    return sequence->count >= 2;
}

static void mode_action_text(char text[120], const ComboModeAction *action) {
    if (action->action == MODE_OUTPUT_ACTION) strcpy(text, "输出档位码");
    else if (action->action == CA_ADC_BAND_SESSION) {
        sprintf(text, "%s ADC 确认会话 %d",
                action->extra == COMBO_ADC_BAND_SESSION_ARM ? "开始或重启" : "关闭", action->arg);
    } else if (action->action == CA_ADC_BAND_MEAN) {
        char target[16];
        adc_mean_target_text(target, action->arg);
        sprintf(text, "本次 ADC 确认均值 → %s", target);
    } else if (action->action == CA_ADC_START) strcpy(text, "启动 ADC 采样");
    else sprintf(text, "%s 输出 %02XH", action->action == CA_LED_SET ? "LED" : "DAC",
                 (unsigned)action->arg);
}

static const char *mode_trigger(ComboModeSequence *sequence) {
    ComboAdcBand band;
    const int event = mode_event();
    const int session = pick_value(ui.mode_session);
    sequence->event = event;
    if (!combo_mode_event_supported(event) || (mode_needs_event_arg(event) &&
        !event_number(ui.mode_arg, event, &sequence->event_arg))) return mode_parameter_hint(event);
    if (event != CE_ADC_BAND || session < 1) return NULL;
    if (!combo_adc_band_decode_confirm(sequence->event_arg, &band, NULL)) return mode_parameter_hint(event);
    if (band.session && band.session != (unsigned)session)
        return "事件参数末尾的会话号须与下拉选择一致。";
    sequence->event_arg = combo_adc_band_session_arg(sequence->event_arg, (unsigned)session);
    return sequence->event_arg ? NULL : mode_parameter_hint(event);
}

static void mode_show_actions(void) {
    ComboModeSequence sequence;
    TaskWriter writer;
    const char *error;
    char text[120];
    int i, j, count;
    memset(&sequence, 0, sizeof(sequence));
    count = mode_read_stages(&sequence, pick_value(ui.mode_output) ? CA_LED_SET : CA_DAC_SET)
        ? sequence.count : 0;
    task_writer_init(&writer, ui.report_text, sizeof(ui.report_text));
    task_write(&writer, "按顺序填写 2～8 个输出码。第 1 档用于上电和复位，复位键填 -1 可省略。\n"
                        "会话控制和启动采样是独立动作，采样沿用工程的 ADC 设置。\n\n");
    if (mode_event() == CE_ADC_BAND) {
        error = mode_trigger(&sequence);
        if (error) task_write(&writer, "%s\n\n", error);
        else {
            event_text(text, CE_ADC_BAND, sequence.event_arg);
            task_write(&writer, "ADC 切换事件参数 %s\n\n", text);
        }
    }
    for (i = 0; i < COMBO_MODE_STEP_LIMIT; ++i) {
        const ComboModeStep *step = i < count ? &sequence.step[i] : &ui.mode_steps[i];
        if (i >= count && step->actions == 1) continue;
        task_write(&writer, "第 %d 档%s   ", i + 1, i >= count ? "（待填输出码）" : "");
        for (j = 0; j < step->actions; ++j) {
            mode_action_text(text, &step->action[j]);
            task_write(&writer, "%s%s", j ? " → " : "", text);
        }
        task_write(&writer, "\n");
    }
    put(ui.report, ui.report_text);
}

static ComboModeStep *mode_current_step(void) {
    int stage = pick_value(ui.mode_stage);
    return stage >= 0 && stage < COMBO_MODE_STEP_LIMIT ? &ui.mode_steps[stage] : NULL;
}

static void mode_action_buttons(void) {
    const ComboModeStep *step = mode_current_step();
    const int index = pick_value(ui.mode_action_list);
    const int selected = step && index >= 0 && index < step->actions;
    const int can_add = pick_value(ui.mode_action_kind) != MODE_ADC_MEAN || mode_mean_available();
    EnableWindow(GetDlgItem(ui.w, ID_MODE_ACTION_ADD),
                 can_add && step && step->actions < COMBO_MODE_ACTION_LIMIT);
    EnableWindow(GetDlgItem(ui.w, ID_MODE_ACTION_UP), selected && index > 0);
    EnableWindow(GetDlgItem(ui.w, ID_MODE_ACTION_DOWN), selected && index + 1 < step->actions);
    EnableWindow(GetDlgItem(ui.w, ID_MODE_ACTION_REMOVE),
                 selected && step->action[index].action != MODE_OUTPUT_ACTION);
}

static void mode_action_parameters(void) {
    const int kind = pick_value(ui.mode_action_kind);
    const int mean = kind == MODE_ADC_MEAN;
    const int count = mean ? COMBO_VAR_LIMIT + 1 : (int)COMBO_ADC_BAND_SESSION_LIMIT;
    char label[32];
    int i;
    if (SendMessageW(ui.mode_action_session, CB_GETCOUNT, 0, 0) != count) {
        SendMessageW(ui.mode_action_session, CB_RESETCONTENT, 0, 0);
        for (i = 0; i < count; ++i) {
            if (mean) adc_mean_target_text(label, i);
            else sprintf(label, "会话 %d", i + 1);
            option(ui.mode_action_session, label, CB_ADDSTRING);
        }
        set_pick(ui.mode_action_session, 0);
    }
    EnableWindow(ui.mode_action_session, kind != MODE_ADC_SAMPLE);
    mode_action_buttons();
}

static void mode_refresh_action_list(int selected) {
    const ComboModeStep *step = mode_current_step();
    char text[120];
    int i;
    SendMessageW(ui.mode_action_list, CB_RESETCONTENT, 0, 0);
    if (step) {
        for (i = 0; i < step->actions; ++i) {
            mode_action_text(text, &step->action[i]);
            option(ui.mode_action_list, text, CB_ADDSTRING);
        }
        set_pick(ui.mode_action_list, selected < step->actions ? selected : step->actions - 1);
    }
    mode_action_buttons();
    mode_show_actions();
}

static void mode_add_action(void) {
    ComboModeStep *step = mode_current_step();
    ComboModeAction action = {0};
    const int kind = pick_value(ui.mode_action_kind);
    if (!step || kind < MODE_ADC_ARM || kind > MODE_ADC_MEAN) return;
    if (step->actions >= COMBO_MODE_ACTION_LIMIT) {
        notice("每档最多 4 项动作，含输出档位码。", 1);
        return;
    }
    if (kind == MODE_ADC_SAMPLE) action.action = CA_ADC_START;
    else if (kind == MODE_ADC_MEAN) {
        if (!mode_mean_available()) {
            notice("请在 ADC 阈值事件切换到的第 2～8 档使用确认均值。", 1);
            return;
        }
        action.action = CA_ADC_BAND_MEAN;
        action.arg = pick_value(ui.mode_action_session);
        if (action.arg < 0 || action.arg > COMBO_VAR_LIMIT) return;
    } else {
        action.action = CA_ADC_BAND_SESSION;
        action.arg = pick_value(ui.mode_action_session) + 1;
        if (action.arg < 1 || action.arg > (int)COMBO_ADC_BAND_SESSION_LIMIT) return;
        action.extra = kind == MODE_ADC_ARM ? COMBO_ADC_BAND_SESSION_ARM : COMBO_ADC_BAND_SESSION_CLOSE;
    }
    step->action[step->actions++] = action;
    mode_refresh_action_list(step->actions - 1);
}

static void mode_edit_action(int id) {
    ComboModeStep *step = mode_current_step();
    const int index = pick_value(ui.mode_action_list);
    int target;
    ComboModeAction action;
    if (!step || index < 0 || index >= step->actions) return;
    action = step->action[index];
    if (id == ID_MODE_ACTION_REMOVE) {
        if (action.action == MODE_OUTPUT_ACTION) return;
        --step->actions;
        memmove(&step->action[index], &step->action[index + 1],
                (size_t)(step->actions - index) * sizeof(action));
        target = index;
    } else {
        target = index + (id == ID_MODE_ACTION_UP ? -1 : 1);
        if (target < 0 || target >= step->actions) return;
        step->action[index] = step->action[target];
        step->action[target] = action;
    }
    mode_refresh_action_list(target);
}

static void mode_append(void) {
    ComboModeSequence sequence;
    ComboSpec candidate = ui.spec;
    ComboPlan plan;
    const char *error;
    const int first = candidate.rows;
    int index, slot;
    char status[160];
    memset(&sequence, 0, sizeof(sequence));
    error = mode_trigger(&sequence);
    if (error) { notice(error, 1); return; }
    sequence.guard.condition = theme_combo_order_value(ui.mode_condition);
    if (sequence.guard.condition != CC_ALWAYS &&
        !condition_number(ui.mode_compare, sequence.guard.condition, &sequence.guard.condition_arg)) {
        notice(combo_is_runtime_state(sequence.guard.condition) ? state_condition_hint() : "请填写有效的条件值。", 1);
        return;
    }
    if (!number(ui.mode_reset, 1, &sequence.reset_key)) { notice("复位键填 -1 或 0～F。", 1); return; }
    sequence.wrap = pick_value(ui.mode_wrap);
    if (!mode_read_stages(&sequence, pick_value(ui.mode_output) ? CA_LED_SET : CA_DAC_SET)) {
        notice("请按顺序填写 2～8 个输出码，每个值为 0～255，以空格或逗号分开。", 1);
        return;
    }
    for (index = sequence.count; index < COMBO_MODE_STEP_LIMIT; ++index) {
        if (ui.mode_steps[index].actions == 1) continue;
        sprintf(status, "第 %d 档已编排额外动作，请补齐输出码或删掉这些动作。", index + 1);
        notice(status, 1);
        return;
    }
    error = combo_mode_expand(&candidate, &sequence, &slot);
    if (!error) error = combo_plan(&candidate, &plan);
    if (error) { notice(error, 1); return; }
    ui.spec = candidate;
    for (index = first; index < ui.spec.rows; ++index) {
        memset(&ui.trace.rule[index], 0, sizeof(ui.trace.rule[index]));
        ui.changed_row[index] = 0;
    }
    mark_dirty();
    ui.selected = first;
    set_pick(ui.view, RULES);
    change_page(RULES);
    SetFocus(ui.list);
    sprintf(status, "已添加 %d 档模式，档位保存在 V%d。可在规则页继续编辑。", sequence.count, slot);
    notice(status, 0);
}

static void mode_page(void) {
    int i;
    char text[48];
    label("切换事件", 18, 43, 136);
    label("事件参数", 191, 43, 123);
    label("输出设备", 335, 43, 146);
    label("ADC 会话", 502, 43, 84);
    ui.mode_event = pick(ID_MODE_EVENT, 18, 66, 159);
    SendMessageW(ui.mode_event, CB_SETDROPPEDWIDTH, 232, 0);
    ordered_options(ui.mode_event, OPTION_ORDER(workbench_events), CE_COUNT,
                    combo_event_name, combo_mode_event_supported);
    theme_combo_order_select(ui.mode_event, CE_KEY);
    ui.mode_arg = value(ID_MODE_ARG, 191, 65, 130);
    ui.mode_output = pick(ID_MODE_OUTPUT, 335, 66, 153);
    option(ui.mode_output, "DAC", CB_ADDSTRING);
    option(ui.mode_output, "LED", CB_ADDSTRING);
    set_pick(ui.mode_output, 0);
    ui.mode_session = pick(ID_MODE_ADC_SESSION, 502, 66, 80);
    option(ui.mode_session, "按参数", CB_ADDSTRING);
    for (i = 1; i <= (int)COMBO_ADC_BAND_SESSION_LIMIT; ++i) {
        sprintf(text, "会话 %d", i);
        option(ui.mode_session, text, CB_ADDSTRING);
    }
    set_pick(ui.mode_session, 0);
    button("添加多档模式", ID_MODE_ADD, 594, 63, 150, 1);

    label("切换条件", 18, 103, 220);
    label("条件值", 267, 103, 143);
    label("复位键或 -1", 426, 103, 114);
    label("到达末档时", 552, 103, 192);
    ui.mode_condition = pick(ID_MODE_CONDITION, 18, 125, 235);
    ordered_options(ui.mode_condition, OPTION_ORDER(workbench_conditions), CC_COUNT,
                    combo_condition_name, NULL);
    SendMessageW(ui.mode_condition, CB_SETDROPPEDWIDTH, 264, 0);
    theme_combo_order_select(ui.mode_condition, CC_ALWAYS);
    ui.mode_compare = value(ID_MODE_COMPARE, 267, 124, 145);
    ui.mode_reset = value(ID_MODE_RESET, 426, 124, 112);
    put(ui.mode_reset, "-1");
    ui.mode_wrap = pick(ID_MODE_WRAP, 552, 125, 192);
    option(ui.mode_wrap, "保持末档", CB_ADDSTRING);
    option(ui.mode_wrap, "回到首档循环", CB_ADDSTRING);
    set_pick(ui.mode_wrap, 0);

    label("各档输出码", 18, 167, 112);
    ui.mode_values = value(ID_MODE_VALUES, 132, 166, 612);
    SendMessageW(ui.mode_values, EM_LIMITTEXT, 110, 0);
    put(ui.mode_values, "10H 30H 50H");

    label("各档动作", 18, 206, 112);
    ui.mode_stage = pick(ID_MODE_STAGE, 132, 202, 116);
    memset(ui.mode_steps, 0, sizeof(ui.mode_steps));
    for (i = 0; i < COMBO_MODE_STEP_LIMIT; ++i) {
        sprintf(text, "第 %d 档", i + 1);
        option(ui.mode_stage, text, CB_ADDSTRING);
        ui.mode_steps[i].actions = 1;
        ui.mode_steps[i].action[0].action = MODE_OUTPUT_ACTION;
    }
    set_pick(ui.mode_stage, 0);
    ui.mode_action_kind = pick(ID_MODE_ACTION_KIND, 260, 202, 212);
    option(ui.mode_action_kind, "开始或重启 ADC 确认会话", CB_ADDSTRING);
    option(ui.mode_action_kind, "关闭 ADC 确认会话", CB_ADDSTRING);
    option(ui.mode_action_kind, "启动 ADC 采样", CB_ADDSTRING);
    option(ui.mode_action_kind, "使用 ADC 确认均值", CB_ADDSTRING);
    set_pick(ui.mode_action_kind, 0);
    ui.mode_action_session = pick(ID_MODE_ACTION_SESSION, 484, 202, 98);
    button("追加动作", ID_MODE_ACTION_ADD, 594, 199, 150, 0);
    label("动作顺序", 18, 244, 112);
    ui.mode_action_list = pick(ID_MODE_ACTION_LIST, 132, 240, 340);
    button("上移", ID_MODE_ACTION_UP, 484, 237, 77, 0);
    button("下移", ID_MODE_ACTION_DOWN, 571, 237, 78, 0);
    button("删除", ID_MODE_ACTION_REMOVE, 659, 237, 85, 0);

    new_report();
    mode_action_parameters();
    mode_refresh_action_list(0);
    mode_select_event();
    mode_select_condition();
}

static void mode_command(int id, int notify) {
    if (id == ID_MODE_ADD) mode_append();
    else if (id == ID_MODE_EVENT && notify == CBN_SELCHANGE) {
        mode_select_event();
        mode_action_buttons();
    }
    else if (id == ID_MODE_CONDITION && notify == CBN_SELCHANGE) mode_select_condition();
    else if (id == ID_MODE_STAGE && notify == CBN_SELCHANGE) {
        mode_refresh_action_list(0);
        mode_help();
    } else if (id == ID_MODE_ACTION_KIND && notify == CBN_SELCHANGE) {
        mode_action_parameters();
        mode_help();
    }
    else if (id == ID_MODE_ACTION_LIST && notify == CBN_SELCHANGE) mode_action_buttons();
    else if (id == ID_MODE_ACTION_ADD) mode_add_action();
    else if (id == ID_MODE_ACTION_UP || id == ID_MODE_ACTION_DOWN || id == ID_MODE_ACTION_REMOVE)
        mode_edit_action(id);
    else if (ui.report && (((id == ID_MODE_VALUES || id == ID_MODE_ARG) && notify == EN_CHANGE) ||
             ((id == ID_MODE_OUTPUT || id == ID_MODE_ADC_SESSION) && notify == CBN_SELCHANGE)))
        mode_show_actions();
}
