enum {
    ADC_WINDOW_START, ADC_WINDOW_PERIOD, ADC_WINDOW_DEADLINE, ADC_WINDOW_THRESHOLD,
    ADC_WINDOW_COUNT, ADC_WINDOW_SUCCESS, ADC_WINDOW_TIMEOUT, ADC_WINDOW_CANCEL, ADC_WINDOW_VALUES
};

static const struct {
    int id, x, y, width, key, low, high;
    const char *label, *initial, *error;
} adc_window_values[ADC_WINDOW_VALUES] = {
    {ID_ADC_WINDOW_START, 18, 53, 132, 1, 0, 15, "启动键", "A", "启动键填 0～F。"},
    {ID_ADC_WINDOW_PERIOD, 496, 53, 119, 0, 1, COMBO_PERIODIC_MAX_MS,
        "采样间隔（ms）", "100", "采样间隔填 1～65535 毫秒。"},
    {ID_ADC_WINDOW_DEADLINE, 627, 53, 117, 0, 1, COMBO_DELAY_MAX_MS,
        "最长等待（ms）", "500", "最长等待填 1～65535 毫秒。"},
    {ID_ADC_WINDOW_THRESHOLD, 18, 115, 132, 0, 1, 255,
        "上穿门限", "128", "上穿门限填 1～255。"},
    {ID_ADC_WINDOW_COUNT, 165, 115, 129, 0, 1, COMBO_ADC_BAND_SAMPLE_LIMIT,
        "连续确认数", "3", "连续确认数填 1～16。"},
    {ID_ADC_WINDOW_SUCCESS, 496, 115, 119, 0, -1, 255,
        "成功 DAC", "A1H", "成功 DAC 填 0～255 或 -1。"},
    {ID_ADC_WINDOW_TIMEOUT, 627, 115, 117, 0, -1, 255,
        "超时 DAC", "E0H", "超时 DAC 填 0～255 或 -1。"},
    {ID_ADC_WINDOW_CANCEL, 18, 175, 132, 1, -1, 15,
        "取消键或 -1", "-1", "取消键填 0～F 或 -1。"}
};

static const char *const adc_window_modes[] = {"软件延时", "PA7查询", "EOC中断"};
static const char *const adc_window_first[] = {"首次只建立状态", "首个高侧也触发"};

static void adc_window_page(void) {
    HWND box;
    unsigned i;
    for (i = 0; i < ADC_WINDOW_VALUES; ++i) {
        const int x = adc_window_values[i].x, y = adc_window_values[i].y;
        const int width = adc_window_values[i].width;
        label(adc_window_values[i].label, x, y, width);
        put(value(adc_window_values[i].id, x, y + 25, width), adc_window_values[i].initial);
    }
    label("ADC 确认会话", 165, 53, 130);
    box = pick(ID_ADC_WINDOW_SESSION, 165, 78, 129);
    for (i = 1; i <= COMBO_ADC_BAND_SESSION_LIMIT; ++i) {
        char name[32];
        sprintf(name, "会话 %u", i);
        option(box, name, CB_ADDSTRING);
    }
    set_pick(box, 0);

    label("ADC 完成方式", 309, 53, 174);
    box = pick(ID_ADC_WINDOW_MODE, 309, 78, 171);
    for (i = 0; i < sizeof(adc_window_modes) / sizeof(adc_window_modes[0]); ++i)
        option(box, adc_window_modes[i], CB_ADDSTRING);
    set_pick(box, ui.spec.adc_mode >= TASK_ADC_DELAY && ui.spec.adc_mode <= TASK_ADC_IRQ
                  ? ui.spec.adc_mode : TASK_ADC_IRQ);

    label("首次确认", 309, 115, 174);
    box = pick(ID_ADC_WINDOW_INITIAL, 309, 140, 171);
    for (i = 0; i < sizeof(adc_window_first) / sizeof(adc_window_first[0]); ++i)
        option(box, adc_window_first[i], CB_ADDSTRING);
    set_pick(box, 1);
    control(L"BUTTON", "取消等待时中止当前 ADC 转换", BS_AUTOCHECKBOX | WS_TABSTOP,
            0, ID_ADC_WINDOW_ABORT, 165, 200, 324, 26, 1);
    button("预览题面提取", ID_ADC_WINDOW_PREVIEW, 570, 198, 174, 1);
    new_report();
    put(ui.note, "成功和超时代码可填十进制或十六进制。-1 表示仅结束等待。");
    put(ui.report, "等待开始后按间隔启动 ADC 采样。确认上穿或到期时结束等待。\n"
                   "预览会在原题面后加入等待要求，并对比提取出的规则与配线。\n"
                   "请核对差异，再决定是否用新提取替换当前草稿。");
}

static int adc_window_matches_mode(int mode) {
    ComboSpec parsed;
    ComboParseTrace trace;
    char notes[16000];
    const ComboSettingSource *setting;
    if (!ui.question[0]) return 0;
    if (ui.traced && !strcmp(ui.question, ui.traced_question))
        setting = &ui.trace.setting[COMBO_SETTING_ADC_MODE];
    else {
        memset(&trace, 0, sizeof(trace));
        combo_parse_traced(ui.question, &parsed, notes, sizeof(notes), NULL, &trace);
        setting = &trace.setting[COMBO_SETTING_ADC_MODE];
    }
    return setting->source.begin < setting->source.end && setting->value == mode;
}

static void adc_window_preview(void) {
    int form[ADC_WINDOW_VALUES];
    const int session = pick_value(GetDlgItem(ui.w, ID_ADC_WINDOW_SESSION)) + 1;
    const int mode = pick_value(GetDlgItem(ui.w, ID_ADC_WINDOW_MODE));
    const int initial = pick_value(GetDlgItem(ui.w, ID_ADC_WINDOW_INITIAL));
    const int abort = SendMessageW(GetDlgItem(ui.w, ID_ADC_WINDOW_ABORT), BM_GETCHECK, 0, 0) == BST_CHECKED;
    char question[COMBO_TEXT_CAP];
    TaskWriter writer;
    unsigned i;
    for (i = 0; i < ADC_WINDOW_VALUES; ++i) {
        HWND field = GetDlgItem(ui.w, adc_window_values[i].id);
        if (number(field, adc_window_values[i].key, &form[i]) &&
            form[i] >= adc_window_values[i].low && form[i] <= adc_window_values[i].high) continue;
        notice(adc_window_values[i].error, 1);
        SetFocus(field);
        return;
    }
    if (session < 1 || session > (int)COMBO_ADC_BAND_SESSION_LIMIT ||
        mode < TASK_ADC_DELAY || mode > TASK_ADC_IRQ || initial < 0 || initial > 1) {
        notice("请选择会话、ADC 完成方式和首次确认策略。", 1);
        return;
    }
    if (form[ADC_WINDOW_START] == form[ADC_WINDOW_CANCEL] || (abort && form[ADC_WINDOW_CANCEL] < 0)) {
        notice("使用取消动作时须设置与启动键不同的取消键。", 1);
        return;
    }
    task_writer_init(&writer, question, sizeof(question));
    if (ui.question[0]) task_write(&writer, "%s\n", ui.question);
    if (!adc_window_matches_mode(mode)) task_write(&writer, "ADC采用%s。\n", adc_window_modes[mode]);
    task_write(&writer, "按%X键重新开启ADC确认%d号，等待期间每隔%d毫秒启动ADC采样，最长等待%d毫秒；\n",
               (unsigned)form[ADC_WINDOW_START], session, form[ADC_WINDOW_PERIOD], form[ADC_WINDOW_DEADLINE]);
    task_write(&writer, "ADC确认%d号内，ADC采样连续%d次不低于%d，%s，确认上穿时结束",
               session, form[ADC_WINDOW_COUNT], form[ADC_WINDOW_THRESHOLD], adc_window_first[initial]);
    if (form[ADC_WINDOW_SUCCESS] >= 0) task_write(&writer, "并DAC输出%02XH", (unsigned)form[ADC_WINDOW_SUCCESS]);
    task_write(&writer, "；\n等待超时后结束");
    if (form[ADC_WINDOW_TIMEOUT] >= 0) task_write(&writer, "并DAC输出%02XH", (unsigned)form[ADC_WINDOW_TIMEOUT]);
    if (form[ADC_WINDOW_CANCEL] >= 0) {
        task_write(&writer, "；\n按%X键取消等待", (unsigned)form[ADC_WINDOW_CANCEL]);
        if (abort) task_write(&writer, "并取消ADC采样");
    }
    task_write(&writer, "。");
    if (!writer.ok) {
        notice("追加后题面超出容量，请先精简当前题面。", 1);
        return;
    }
    set_pick(ui.view, RULES);
    change_page(RULES);
    put(ui.prompt, question);
    parse_question(1);
}
