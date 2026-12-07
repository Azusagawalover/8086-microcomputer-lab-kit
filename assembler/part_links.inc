#define LINK_ONE (1u << 1)
#define LINK_TWO (1u << 2)
#define LINK_EVENT "8254 到时／计满|ADC 新采样|ADC 新采样 ≥ 比较值|ADC 新采样 < 比较值|KK1+|KK2+|指定键码|拨码变化|拨码变化后等于比较值"
#define LINK_ACTION "PB 输出固定灯码|PB 输出 ADC 值|DAC 输出固定码|DAC 输出 ADC 值|请求 ADC 转换|数据灯前进一步|DAC 输出下一样点|执行 SRAM 读写|把 ADC 结果写入 SRAM|运行 TDX 输出或退出|重新启动 8254|数码管显示 ADC 十进制值"
#define LINK_REPEAT "每个事件执行|本轮最多执行一次"
#define LINK_FIELDS(number, mask, action) \
    {number " 触发事件", LINK_EVENT, 0, 8, 0, mask}, \
    {number " 比较值／键码（0～FH）", NULL, 0, 255, 0, mask}, \
    {number " 动作", LINK_ACTION, 0, 11, action, mask}, \
    {number " 固定输出码", NULL, 0, 255, 1, mask}, \
    {number " 同轮多个事件", LINK_REPEAT, 0, 1, 0, mask}

static const PartSpec part_spec_link = {
    "部件联动", "不添加|一条事件 → 动作|两条事件 → 动作", -1,
    { LINK_FIELDS("①", LINK_ONE | LINK_TWO, 0), LINK_FIELDS("②", LINK_TWO, 9) },
    {NULL, NULL}, {0u, 0u}, {NULL, NULL}
};

static const char adc_mode_requirement[] =
    "在「ADC 采样」中选择「软件延时」「PA7 查询」「PC4 查询」或「EOC 中断」。";

static void part_choice_name(const char *items, int index, char name[128])
{
    size_t length;
    while (index-- > 0) {
        items = strchr(items, '|');
        if (!items) { name[0] = 0; return; }
        ++items;
    }
    length = strcspn(items, "|");
    if (length >= 128) length = 127;
    memcpy(name, items, length);
    name[length] = 0;
}

static const char *action_mode_requirement(int kind)
{
    switch (kind) {
    case PAK_DAC_FIXED:
    case PAK_DAC_ADC:
        return "请启用「DAC 输出」部件。";
    case PAK_ADC_REQUEST:
    case PAK_SEG_ADC:
        return adc_mode_requirement;
    case PAK_LED_STEP:
        return "在「八位数据灯输出」中选择「二进制计数」「循环移灯」或其他支持步进的模式。";
    case PAK_DAC_STEP:
        return "在「DAC 输出」中选择波形模式，例如「方波」或「自定义样点表」。";
    case PAK_SRAM_RUN:
        return "在「SRAM 读写」中选择可独立执行的模式，例如「单字读写」或「自定义读写序列」。";
    case PAK_SRAM_ADC:
        return "在「SRAM 读写」中选择「单字读写」或「循环记录」。";
    case PAK_TDX_RUN:
        return "在「TDX 输出与断点」中选择要执行的输出、断点或退出模式。";
    case PAK_PIT_RELOAD:
        return "在「8254 定时与计数」中选择一个单通道模式，例如「方式 3 连续方波」。";
    case PAK_LED_SET:
        return "在「八位数据灯输出」中启用一个灯码模式，例如「固定灯码」。";
    case PAK_LED_RESET:
    case PAK_LED_REVERSE:
    case PAK_LED_PAUSE:
        return "在「八位数据灯输出」中选择「自定义灯型序列」。";
    case PAK_SEG_STEP:
        return "在「六位数码管」中选择「0～9 逐位左移（实验八）」或一种整串右移、多帧播放模式。";
    case PAK_SEG_RESET:
    case PAK_SEG_PAUSE:
        return "在「六位数码管」中选择一种「多帧播放」模式。";
    case PAK_KEY_ADD:
    case PAK_KEY_SUB:
    case PAK_KEY_ZERO:
    case PAK_KEY_TOGGLE:
        return "在「矩阵键盘」中选择一个具体的扫描模式，例如「单次按下」。";
    case PAK_BSR:
        return "在「8255 并行口」中选择「PC 按掩码写入 BSR」。";
    case PAK_PIT_NEXT:
    case PAK_PIT_FIRST:
        return "在「8254 定时与计数」中选择「方式 3 多档周期切换」。";
    case PAK_DAC_START_WAVE:
    case PAK_DAC_STOP:
        return "在「DAC 输出」中选择「四种整周期后台播放（8254）」或「整周期播放清单（8254）」。";
    case PAK_DAC_START_SEQUENCE:
        return "在「DAC 输出」中选择「整周期播放清单（8254）」，并至少填写一行播放清单。";
    case PAK_DAC_NEXT_WAVE:
    case PAK_DAC_RESTART:
    case PAK_DAC_PAUSE:
    case PAK_DAC_RESUME:
    case PAK_DAC_SELECT:
        return "在「DAC 输出」中选择「自定义多组样点与停留」。";
    case PAK_IRQ_MASK:
        return "在「8259 中断服务」中选择「独立屏蔽与中断统计」。";
    case PAK_PIT_RELOAD_CHANNEL:
        return "在「8254 定时与计数」中选择「多通道独立输出」，并在通道表中配置该通道。";
    default:
        return "请在「部件模式」中启用支持该动作的工作方式。";
    }
}

static int link_exported(const PartOutput *out, int zone, const char *symbol)
{
    const char *start = out->zone[zone], *next = start;
    size_t length = strlen(symbol);
    while ((next = strstr(next, symbol)) != NULL) {
        if (next == start || next[-1] == '\n') return 1;
        next += length;
    }
    return 0;
}

static const char *link_event(const PartOutput *out, int event)
{
    switch (event) {
    case 0:
        return link_exported(out, PART_PROC, "PART_PIT_POLL:") ?
            "PART_PIT_EVENTS" : NULL;
    case 1: case 2: case 3:
        return link_exported(out, PART_DATA, "PART_ADC_NEW DB") ?
            "PART_ADC_NEW" : NULL;
    case 4:
        return out->wire.kk1_irq &&
            strstr(out->zone[PART_PROC], "MOV PART_KK1_EVENTS,AL") ?
            "PART_KK1_EVENTS" : NULL;
    case 5:
        return out->wire.kk2_irq && strstr(out->zone[PART_PROC], "MOV PART_KK2_EVENTS,AL") ?
            "PART_KK2_EVENTS" : NULL;
    case 6:
        return link_exported(out, PART_DATA, "PART_KEY_EVENT DB") ?
            "PART_KEY_EVENT" : NULL;
    case 7: case 8:
        return link_exported(out, PART_DATA, "PART_SWITCH_CHANGED DB") ?
            "PART_SWITCH_CHANGED" : NULL;
    }
    return NULL;
}

static const char *link_action(PartOutput *out, const PartsProfile *profile,
                               int action)
{
    static const char *const helpers[] = {
        "PART_ADC_REQUEST", "PART_LED_STEP", "PART_DAC_STEP", "PART_SRAM_RUN",
        "PART_SRAM_STORE", "PART_TDX_RUN", "PART_PIT_RELOAD"
    };
    const PartChoice *led = &profile->item[PART_LED];
    const PartChoice *adc = &profile->item[PART_ADC];
    char symbol[40];
    if ((action == 1 || action == 3 || action == 8 || action == 11) &&
        !link_exported(out, PART_DATA, "PART_ADC_VALUE DB")) {
        out->error = adc_mode_requirement;
        return NULL;
    }
    if (action < 2) {
        int key_blanks_pb = (out->cfg.mask & (1u << M_KEY)) && !parts_keys_active(profile);
        if ((out->cfg.mask & (1u << M_SEG)) || key_blanks_pb ||
            (led->mode && led->value[0] == 0) || (adc->mode && adc->value[8]) ||
            (profile->item[PART_PIC].mode >= 4 && profile->item[PART_PIC].mode <= 5) ||
            (profile->item[PART_PPI].mode && profile->item[PART_PPI].value[1] == 2)) {
            out->error = "部件联动写 PB 时，需要 PB 专供该联动使用。请调整数码管或数据灯的设置。";
            return NULL;
        }
        parts_direction(out, PART_PB, PART_OUTPUT);
        out->custom_pb = 1;
        return "PPI_WRITE_PB";
    }
    if (action < 4) {
        if (out->cfg.mask & (1u << M_DAC)) return "DAC_WRITE";
    } else if (action <= 10) {
        const char *helper = helpers[action - 4];
        sprintf(symbol, "%s:", helper);
        if (link_exported(out, PART_PROC, symbol)) return helper;
    } else {
        if (profile->item[PART_SEG].mode || (out->cfg.mask & (1u << M_KEY)) ||
            (led->mode && led->value[0] < 2) || (adc->mode && adc->value[8]) ||
            (profile->item[PART_PIC].mode >= 4 && profile->item[PART_PIC].mode <= 5)) {
            out->error = "联动显示 ADC 数值时，数码管使用原模板，PA/PB 专供动态扫描。";
            return NULL;
        }
        parts_use(out, M_SEG);
        parts_direction(out, PART_PA, PART_OUTPUT);
        parts_direction(out, PART_PB, PART_OUTPUT);
        return "SEG_SHOW_U8";
    }
    out->error = action_mode_requirement(action + 1);
    return NULL;
}

static void emit_link_rule(PartOutput *out, const PartsProfile *profile,
                           const int *value, int rule)
{
    static char error[512];
    int event = value[0], compare = value[1], action = value[2];
    const char *source = link_event(out, event), *target;
    if (!source) {
        out->error = "部件联动未找到事件源。请启用相应细分模式，8254 需查询 OUT 或接入 MIR。";
        return;
    }
    if (event == 6 && compare > 15) {
        out->error = "部件联动的键码应在 0～FH，即十进制 0～15。";
        return;
    }
    target = link_action(out, profile, action);
    if (!target || out->error) {
        if (out->error) {
            char name[128];
            part_choice_name(LINK_ACTION, action, name);
            snprintf(error, sizeof(error), "快捷联动第 %d 条「%s」。%s", rule, name, out->error);
            out->error = error;
        }
        return;
    }
    parts_put(out, PART_MAIN, "    CALL PART_LINK_%d\n", rule);
    parts_put(out, PART_PROC,
        "\n; 联动 %d：在 MAIN 使用这一轮已取得的事件，不再次读取或清除事件源。\n"
        "PART_LINK_%d:\n    PUSH AX\n    PUSH CX\n    PUSH DX\n"
        "    MOV AL,%s\n", rule, rule, source);
    if (event == 6) {
        parts_put(out, PART_PROC, "    CMP AL,%d\n    JNE PART_LINK_DONE_%d\n", compare, rule);
    } else {
        parts_put(out, PART_PROC, "    OR AL,AL\n    JZ PART_LINK_DONE_%d\n", rule);
        if (event == 2 || event == 3 || event == 8)
            parts_put(out, PART_PROC, "    CMP %s,%d\n    %s PART_LINK_DONE_%d\n",
                      event == 8 ? "PART_SWITCH_VALUE" : "PART_ADC_VALUE", compare,
                      event == 2 ? "JB" : event == 3 ? "JAE" : "JNE", rule);
    }
    if (value[4] || event == 6)
        parts_put(out, PART_PROC, "    MOV CX,1\n");
    else
        parts_put(out, PART_PROC, "    XOR AH,AH\n    MOV CX,AX\n");
    parts_put(out, PART_PROC, "PART_LINK_ACT_%d:\n    PUSH CX\n", rule);
    if (action == 0 || action == 2)
        parts_put(out, PART_PROC, "    MOV AL,%d\n", value[3]);
    if (action == 1 || action == 3 || action == 8 || action == 11)
        parts_put(out, PART_PROC, "    MOV AL,PART_ADC_VALUE\n");
    if (action == 8) parts_put(out, PART_PROC, "    XOR AH,AH\n");
    parts_put(out, PART_PROC,
        "    CALL %s\n    POP CX\n    LOOP PART_LINK_ACT_%d\n"
        "PART_LINK_DONE_%d:\n    POP DX\n    POP CX\n    POP AX\n    RET\n",
        target, rule, rule);
    parts_put(out, PART_WIRE, "联动 %d：%s 触发 %s%s。%s\n",
              rule, source, target, value[4] ? "（每轮最多一次）" : "",
              action < 2 ? "8255 PB0～PB7 → 数据灯 D0～D7。" : "");
}

static void emit_part_links(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *link = &profile->item[PART_LINK];
    int rule, refresh = 0, pb = 0;
    for (rule = 0; rule < link->mode && !out->error; ++rule) {
        const int *values = link->value + 5 * rule;
        emit_link_rule(out, profile, values, rule + 1);
        if (values[2] == 11) refresh = 1;
        if (values[2] < 2) pb = 1;
    }
    if (!out->error && refresh && pb) {
        out->error = "两条联动同时把 PB 用于数据灯和数码管，请修改其中一条动作。";
        return;
    }
    if (!out->error && refresh) parts_put(out, PART_MAIN, "    CALL SEG_REFRESH\n");
}
