#define PIT_PERIOD_LIMIT 16

enum PeriodTrigger { PERIOD_BAD = -1, PERIOD_CALL, PERIOD_KK1, PERIOD_KK2, PERIOD_OUT };

static int period_hex_digit(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    ch = (unsigned char)toupper(ch);
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static unsigned long parse_period(const char *start, const char *end,
                                  double frequency, int micros, int minimum)
{
    double value = 0.0, place = 0.1, factor = micros ? 0.000001 : 0.001;
    unsigned long hex = 0;
    int digit, digits = 0;
    if (end == start) return 0;
    if (toupper((unsigned char)end[-1]) == 'H') {
        if (--end == start) return 0;
        while (start < end) {
            digit = period_hex_digit((unsigned char)*start++);
            if (digit < 0 || hex > 4095UL) return 0;
            hex = hex * 16UL + (unsigned long)digit;
        }
        return hex == 0 ? 65536UL : hex;
    }
    while (start < end && isdigit((unsigned char)*start)) {
        value = value * 10.0 + (*start++ - '0');
        if (value > 10000000.0) return 0;
        digits = 1;
    }
    if (start < end && *start == '.') {
        ++start;
        while (start < end && isdigit((unsigned char)*start)) {
            value += (*start++ - '0') * place;
            place *= 0.1;
            digits = 1;
        }
    }
    if (!digits) return 0;
    if (start != end) {
        if (token_equals(start, end, "S")) factor = 1.0;
        else if (token_equals(start, end, "MS")) factor = 0.001;
        else if (token_equals(start, end, "US")) factor = 0.000001;
        else return 0;
    }
    value *= frequency * factor;
    if (value < minimum - 0.5 || value >= 65536.5) return 0;
    return (unsigned long)(value + 0.5);
}

static int collect_periods(const char *text, int frequency, int micros,
                           unsigned long table[PIT_PERIOD_LIMIT])
{
    const char *first;
    int count = 0;
    unsigned long ticks;
    while (isspace((unsigned char)*text)) ++text;
    while (*text) {
        first = text;
        while (*text && *text != ',' && !isspace((unsigned char)*text)) ++text;
        ticks = parse_period(first, text, frequency, micros, 2);
        if (ticks < 2UL || count == PIT_PERIOD_LIMIT) return 0;
        table[count++] = ticks;
        while (isspace((unsigned char)*text)) ++text;
        if (*text == ',') {
            ++text;
            while (isspace((unsigned char)*text)) ++text;
            if (!*text) return 0;
        }
    }
    return count;
}

static enum PeriodTrigger period_trigger(const char *start)
{
    const char *end = start + strlen(start);
    while (start < end && isspace((unsigned char)*start)) ++start;
    while (end > start && isspace((unsigned char)end[-1])) --end;
    if (start == end || token_equals(start, end, "KK1") || token_equals(start, end, "KK1+"))
        return PERIOD_KK1;
    if (token_equals(start, end, "KK2") || token_equals(start, end, "KK2+"))
        return PERIOD_KK2;
    if (token_equals(start, end, "OUT")) return PERIOD_OUT;
    if (token_equals(start, end, "CALL")) return PERIOD_CALL;
    return PERIOD_BAD;
}

static void emit_period_reload(PartOutput *out, int channel, int count, int cycle)
{
    parts_put(out, PART_PROC,
        "\n; 完整初始化方式 3，从当前周期档重新开始。\n"
        "PART_PIT_RELOAD:\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    ; · 方式 3 的初始 OUT 为高，查询时从此电平开始比较。\n"
        "    MOV PART_PIT_LAST,80H\n"
        "    MOV PART_PIT_RUNNING,1\n"
        "    CALL PART_PIT_WRITE_COUNT\n"
        "    POPF\n"
        "    POP DX\n"
        "    POP AX\n"
        "    RET\n"
        "\n; 换档只写初值的低字节和高字节。方式 3 在下一计数边界采用新值。\n"
        "PART_PIT_WRITE_COUNT:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CLI\n"
        "    XOR BX,BX\n"
        "    MOV BL,PART_PIT_INDEX\n"
        "    ; · 周期表用 DW，每档占两个字节，档号乘 2 才是字节偏移。\n"
        "    SHL BX,1\n"
        "    MOV AX,PART_PIT_PERIODS[BX]\n"
        "    MOV DX,PIT_BASE+0%02XH\n"
        "    ; · 低字节在 AL，高字节在 AH，依次写同一个通道端口。\n"
        "    OUT DX,AL\n"
        "    MOV AL,AH\n"
        "    OUT DX,AL\n"
        "    POPF\n"
        "    POP DX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n"
        "\n; PART_PIT_NEXT 进一档；PART_PIT_FIRST 选回第一档。\n"
        "PART_PIT_FIRST:\n"
        "    MOV PART_PIT_INDEX,0\n"
        "    JMP PART_PIT_WRITE_COUNT\n"
        "PART_PIT_NEXT:\n"
        "    PUSHF\n"
        "    ; · 末档以前递增索引，末档按配置保持或回到第一档。\n"
        "    CMP PART_PIT_INDEX,%d\n"
        "    JB PART_PIT_NEXT_INC\n",
        0x36u + (unsigned)channel * 0x40u, channel * 2, count - 1);
    if (cycle) parts_put(out, PART_PROC,
        "    CALL PART_PIT_FIRST\n"
        "    JMP PART_PIT_NEXT_DONE\n");
    else parts_put(out, PART_PROC, "    JMP PART_PIT_NEXT_DONE\n");
    parts_put(out, PART_PROC,
        "PART_PIT_NEXT_INC:\n"
        "    INC PART_PIT_INDEX\n"
        "    CALL PART_PIT_WRITE_COUNT\n"
        "PART_PIT_NEXT_DONE:\n"
        "    POPF\n"
        "    RET\n");
}

static void emit_pit_periods(PartOutput *out, const PartChoice *p)
{
    unsigned long table[PIT_PERIOD_LIMIT], encoded;
    int channel = p->value[0], clock = p->value[1];
    int frequency = clock == 0 ? 18432 : p->value[2];
    int latch = p->value[5] == PART_PIT_OUT_LATCH;
    int observe = latch ? 0 : p->value[5], route = observe >= 2 ? observe + 4 : 0;
    int count, i;
    enum PeriodTrigger trigger = period_trigger(p->text[1]);
    const char *input = p->text[0][0] ? p->text[0] : "2s,1s,500ms,250ms";
    if (clock > 1) {
        out->error = "8254 周期表需要频率已知的 CLK。请选系统时钟或外部 CLK。";
        return;
    }
    if (trigger == PERIOD_BAD) {
        out->error = "8254 周期表的切换来源可填 KK1、KK2、OUT 或 CALL。";
        return;
    }
    if (trigger == PERIOD_OUT && !observe) {
        out->error = "如由 8254 OUT 事件切换周期，请启用 OUT 查询或接 MIR。";
        return;
    }
    count = collect_periods(input, frequency, p->value[7], table);
    if (count < 2) {
        out->error = "8254 周期表需要 2～16 档，且每档初值为 2～65536。可填 2s,1s,500ms,250ms 或 9000H,4800H,2400H,1200H。";
        return;
    }
    parts_claim_channel(out, channel);
    parts_route(out, PART_ROUTE_PIT, route);
    if (out->error) return;
    out->timer_profile = 1;
    parts_put(out, PART_DATA,
        "PART_PIT_RUNNING DB 0\n"
        "PART_PIT_LAST DB 0\n"
        "PART_PIT_EVENTS DB 0\n"
        "PART_PIT_TOTAL DW 0\n"
        "PART_PIT_INDEX DB 0  ; 当前选中的周期档，从零开始\n"
        "PART_PIT_PERIODS DW ");
    for (i = 0; i < count; ++i)
        parts_put(out, PART_DATA, "%s0%04lXH", i ? "," : "", table[i] & 0xFFFFUL);
    parts_put(out, PART_DATA, "\n");
    parts_put(out, PART_INIT, "    CALL PART_PIT_RELOAD\n");
    emit_period_reload(out, channel, count, p->value[6]);
    emit_status(out, channel, channel * 2);
    if (observe) emit_pit_poll(out, route, 1, 0);
    if (latch) emit_pit_latched_count(out, (unsigned)channel, table[0], 3u, 0);

    parts_put(out, PART_WIRE,
        "8254 周期切换：%s（%d Hz）→ CLK%d，GATE%d 保持高。方式 3，控制字 %02XH。\n"
        "从第一档开始，换档在下一计数边界生效。到末档后%s。\n",
        clock == 0 ? "系统 18.432 kHz" : "外部 CLK", frequency, channel, channel,
        0x36u + (unsigned)channel * 0x40u, p->value[6] ? "循环回到第一档" : "保持末档");
    for (i = 0; i < count; ++i) {
        encoded = table[i] & 0xFFFFUL;
        parts_put(out, PART_WIRE, "第 %d 档：%.4f ms，初值 %lu（低 %02lXH，高 %02lXH）。\n",
                  i + 1, (double)table[i] * 1000.0 / frequency,
                  table[i], encoded & 0xFFUL, encoded >> 8);
    }
    if (route)
        parts_put(out, PART_WIRE, "OUT%d → 系统 MIR%d。主循环每轮事件数保存在 PART_PIT_EVENTS。\n",
                  channel, route);
    else if (observe)
        parts_put(out, PART_WIRE, "通过 RD 查询 OUT%d。主循环检测到上升沿时产生事件。\n", channel);
    else
        parts_put(out, PART_WIRE, "在 OUT%d 接示波器观察方波。\n", channel);
}

static void emit_period_switch(PartOutput *out, const PartChoice *p)
{
    enum PeriodTrigger trigger = period_trigger(p->text[1]);
    const char *event, *description;
    if (trigger == PERIOD_CALL) {
        parts_put(out, PART_WIRE,
            "主动调用 PART_PIT_NEXT 切换，PART_PIT_FIRST 选回第一档。可绑定按键或部件联动。\n");
        return;
    }
    if (trigger == PERIOD_KK1) {
        if (!out->wire.kk1_irq || !strstr(out->zone[PART_PROC], "MOV PART_KK1_EVENTS,AL")) {
            out->error = "周期表由 KK1 切换时，请在部件模式中添加 KK1 单脉冲输入并选 MIR。";
            return;
        }
        event = "PART_KK1_EVENTS";
        description = "每个 KK1 事件";
    } else if (trigger == PERIOD_KK2) {
        if (!out->wire.kk2_irq || !strstr(out->zone[PART_PROC], "MOV PART_KK2_EVENTS,AL")) {
            out->error = "周期表由 KK2 切换时，请在部件模式中添加 KK2 单脉冲输入并选 MIR。";
            return;
        }
        event = "PART_KK2_EVENTS";
        description = "每个 KK2 事件";
    } else {
        event = "PART_PIT_EVENTS";
        description = "每个 OUT 上升沿事件";
    }
    parts_put(out, PART_MAIN, "    CALL PART_PIT_SWITCH\n");
    parts_put(out, PART_PROC,
        "\n; 主循环按本轮触发次数切换档位，0 次时直接返回。\nPART_PIT_SWITCH:\n"
        "    PUSH CX\n"
        "    XOR CH,CH\n"
        "    MOV CL,%s\n"
        "    JCXZ PART_PIT_SWITCH_DONE\n"
        "PART_PIT_SWITCH_NEXT:\n"
        "    CALL PART_PIT_NEXT\n"
        "    LOOP PART_PIT_SWITCH_NEXT\n"
        "PART_PIT_SWITCH_DONE:\n"
        "    POP CX\n"
        "    RET\n", event);
    parts_put(out, PART_WIRE, "%s进一档。同一轮收到多个事件，逐个处理。\n", description);
}
