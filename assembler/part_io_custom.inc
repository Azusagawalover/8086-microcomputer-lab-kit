static const char *io_space(const char *text)
{
    while (isspace((unsigned char)*text)) ++text;
    return text;
}

static int io_number(const char **cursor, unsigned limit, unsigned *result)
{
    char token[12], *end;
    const char *start = *cursor;
    size_t length = 0;
    unsigned long value;
    int base = 10;
    while (isalnum((unsigned char)start[length])) ++length;
    if (!length || length >= sizeof(token)) return 0;
    memcpy(token, start, length);
    token[length] = '\0';
    if (token[length - 1] == 'H' || token[length - 1] == 'h') {
        token[length - 1] = '\0';
        base = 16;
    } else if (length >= 3 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
        base = 16;
    }
    value = strtoul(token, &end, base);
    if (*end || end == token || value > limit) return 0;
    *result = (unsigned)value;
    *cursor = start + length;
    return 1;
}

static void ppi_bsr_writer(PartOutput *out, const char *name, int mask)
{
    parts_put(out, PART_PROC,
        "\n%s: ; AL 为目标输出，仅更新掩码对应的 PC 位\n"
        "    ; PUSHF 和 POPF 保存并恢复原标志，逐位更新 PC 时暂时关中断。\n"
        "    PUSHF\n"
        "    CLI\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "    ; BH 保存目标灯码，AH 保存掩码，BL 从 0 起每次加 2，形成位号对应的 BSR 控制值。\n"
        "    MOV BH,AL\n"
        "    XOR BL,BL\n"
        "    MOV AH,0%02XH\n"
        "    MOV DX,PPI_CTRL\n"
        "    MOV CX,8\n"
        "%s_NEXT:\n"
        "    ; 每次取出掩码最低位到 CF。掩码位为 1 时，按 BH 最低位决定清零或置位。\n"
        "    SHR AH,1\n"
        "    JNC %s_ADVANCE\n"
        "    MOV AL,BL\n"
        "    TEST BH,1\n"
        "    JZ %s_OUT\n"
        "    INC AL\n"
        "%s_OUT:\n"
        "    OUT DX,AL\n"
        "%s_ADVANCE:\n"
        "    SHR BH,1\n"
        "    ADD BL,2\n"
        "    LOOP %s_NEXT\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n", name, mask, name, name, name, name, name, name);
}

static void ppi_custom_bsr(PartOutput *out, int mask)
{
    if (mask & 0x0F) parts_direction(out, PART_PCL, PART_OUTPUT);
    if (mask & 0xF0) parts_direction(out, PART_PCH, PART_OUTPUT);
    ppi_bsr_writer(out, "PART_PPI_BSR_APPLY", mask);
    parts_put(out, PART_WIRE,
        "8255 PC 掩码 %02XH。CALL PART_PPI_BSR_APPLY 用 AL 逐位置位或清零；其他位保留。\n", mask);
}

static int ppi_initial_values(const char *cursor, int *values)
{
    int port;
    for (port = 0; port < 3; ++port) {
        unsigned value;
        cursor = io_space(cursor);
        if (*cursor == '-') {
            values[port] = -1;
            ++cursor;
        } else {
            if (!io_number(&cursor, 255u, &value)) return 0;
            values[port] = (int)value;
        }
        cursor = io_space(cursor);
        if (port != 2) {
            if (*cursor != ',') return 0;
            ++cursor;
        }
    }
    return *cursor == '\0';
}

static void ppi_custom_directions(PartOutput *out, const PartChoice *c)
{
    static const int bits[] = {0x10, 0x02, 0x01, 0x08};
    static const char *const ports[] = {"PA", "PB", "PC"};
    int pc_mask = (c->value[7] ? 0 : 0x0F) | (c->value[8] ? 0 : 0xF0);
    int initial[3], control = 0x80, index;
    for (index = 0; index < 4; ++index) {
        if (c->value[5 + index]) control |= bits[index];
        parts_direction(out, index, c->value[5 + index] ? PART_INPUT : PART_OUTPUT);
    }
    out->cfg.ppi = control;
    parts_put(out, PART_WIRE,
        "8255 自定义方式 0：控制字 %02XH。PA %s，PB %s，PC0～PC3 %s，PC4～PC7 %s。\n",
        control, c->value[5] ? "输入" : "输出", c->value[6] ? "输入" : "输出",
        c->value[7] ? "输入" : "输出", c->value[8] ? "输入" : "输出");
    if (!*io_space(c->text[0])) return;
    if (!ppi_initial_values(c->text[0], initial)) {
        out->error = "8255 初值依次填写 PA、PB、PC，范围 00H～FFH。用 - 跳过某口，例如 AAH,-,50H。";
        return;
    }
    for (index = 0; index < 3; ++index) {
        if (initial[index] < 0) continue;
        if ((index < 2 && c->value[5 + index]) || (index == 2 && !pc_mask)) {
            out->error = "8255 输入端口不能填写上电输出值。用 - 跳过。";
            return;
        }
        if (index == 2 && pc_mask != 0xFF) {
            ppi_bsr_writer(out, "PART_PPI_INIT_PC", pc_mask);
            parts_put(out, PART_INIT, "    MOV AL,0%02XH\n    CALL PART_PPI_INIT_PC\n", initial[index]);
        } else {
            parts_put(out, PART_INIT, "    MOV DX,PPI_%s\n    MOV AL,0%02XH\n    OUT DX,AL\n",
                      ports[index], initial[index]);
        }
        parts_put(out, PART_WIRE, "8255 %s 上电写 0%02XH%s。\n", ports[index], initial[index],
                  index == 2 && pc_mask != 0xFF ? "，只更新输出半口" : "");
    }
}

static void switch_masked_mode(PartOutput *out, const PartChoice *c, int key_selected, int pa7_reserved)
{
    int pc = c->value[0], mask = c->value[3], filter = c->value[6], target = c->value[7], bit;
    const char *port = pc ? "PC" : "PA";
    if ((filter && (target & ~mask)) || (pc && key_selected && (mask & 0x0F)) ||
        (!pc && pa7_reserved && (mask & 0x80))) {
        if (filter && (target & ~mask)) out->error = "拨码目标值包含掩码以外的位。";
        else if (pc) out->error = "拨码掩码与键盘行 PC0～PC3 冲突，请只选 PC 高四位。";
        else out->error = "拨码掩码占用了已分配的 PA7，请从掩码中去掉 PA7。";
        return;
    }
    if (!pc) parts_direction(out, PART_PA, PART_INPUT);
    else {
        if (mask & 0x0F) parts_direction(out, PART_PCL, PART_INPUT);
        if (mask & 0xF0) parts_direction(out, PART_PCH, PART_INPUT);
    }
    parts_put(out, PART_DATA,
        "PART_SWITCH_VALUE DB 0 ; 选中位保留其原位号，逻辑高有效\n"
        "PART_SWITCH_CHANGED DB 0\n"
        "PART_SWITCH_CANDIDATE DB 0\n"
        "PART_SWITCH_STABLE DB 0\n");
    parts_put(out, PART_INIT,
        "    CALL PART_SWITCH_READ\n"
        "    MOV PART_SWITCH_VALUE,AL\n"
        "    MOV PART_SWITCH_CANDIDATE,AL\n");
    parts_put(out, PART_MAIN, "    CALL PART_SWITCH_POLL\n");
    parts_put(out, PART_PROC,
        "; 从选定端口读取拨码，AL 只保留掩码选中的位，原位号不变。\n"
        "PART_SWITCH_READ:\n"
        "    PUSH DX\n"
        "    MOV DX,PPI_%s\n"
        "    IN AL,DX\n"
        "    AND AL,0%02XH\n", port, mask);
    if (c->value[4]) parts_put(out, PART_PROC, "; 低有效时仅反转掩码选中的位，把有效输入统一表示为逻辑 1。\n" "    XOR AL,0%02XH\n", mask);
    parts_put(out, PART_PROC,
        "    POP DX\n"
        "    RET\n"
        "; 读数连续稳定到设定轮数才更新 PART_SWITCH_VALUE，并按条件报告变化。\n"
        "PART_SWITCH_POLL:\n"
        "    PUSH AX\n"
        "    MOV PART_SWITCH_CHANGED,0\n"
        "    CALL PART_SWITCH_READ\n"
        "    CMP AL,PART_SWITCH_CANDIDATE\n"
        "    JE PART_SWITCH_COUNT_STABLE\n"
        "    ; 每次读到新的候选值，就重新累计其连续稳定轮数。\n"
        "    MOV PART_SWITCH_CANDIDATE,AL\n"
        "    MOV PART_SWITCH_STABLE,0\n"
        "PART_SWITCH_COUNT_STABLE:\n"
        "    CMP AL,PART_SWITCH_VALUE\n"
        "    JE PART_SWITCH_MASK_DONE\n"
        "    INC PART_SWITCH_STABLE\n"
        "    CMP PART_SWITCH_STABLE,%d\n"
        "    JB PART_SWITCH_MASK_DONE\n"
        "    ; AH 留下旧值，AL 保留新值，供进入或离开目标值的条件判断。\n"
        "    MOV AH,PART_SWITCH_VALUE\n"
        "    MOV PART_SWITCH_VALUE,AL\n", c->value[5]);
    if (filter)
        parts_put(out, PART_PROC, "    CMP %s,0%02XH\n    JNE PART_SWITCH_MASK_DONE\n",
                  filter == 1 ? "AL" : "AH", target);
    parts_put(out, PART_PROC,
        "    MOV PART_SWITCH_CHANGED,1\n"
        "PART_SWITCH_MASK_DONE:\n"
        "    POP AX\n"
        "    RET\n");
    parts_put(out, PART_WIRE, "拨码掩码 0%02XH（%s，连续 %d 轮确认）：", mask,
              c->value[4] ? "低有效" : "高有效", c->value[5]);
    for (bit = 0; bit < 8; ++bit)
        if (mask & (1u << bit)) parts_put(out, PART_WIRE, " K%d → %s%d", bit, port, bit);
    parts_put(out, PART_WIRE, "。按原位号比较。%s", filter ? "目标值：" : "任意稳定变化均可触发。\n");
    if (filter)
        parts_put(out, PART_WIRE, "%s 0%02XH 时触发。\n", filter == 1 ? "进入" : "离开", target);
}

static void pulse_divide(PartOutput *out, int channel, int divider)
{
    if (divider < 2) return;
    parts_put(out, PART_DATA, "PART_KK%d_REMAINDER DW 0\n", channel);
    parts_put(out, PART_PROC,
        "    PUSH BX\n"
        "    PUSH DX\n"
        "    XOR AH,AH\n"
        "    XOR DX,DX\n"
        "    ; 把本轮事件与上次余数相加，DX:AX 保存总数。除法的商是动作次数，余数留到下轮。\n"
        "    ADD AX,PART_KK%d_REMAINDER\n"
        "    ADC DX,0\n"
        "    MOV BX,%d\n"
        "    DIV BX\n"
        "    MOV PART_KK%d_REMAINDER,DX\n"
        "    POP DX\n"
        "    POP BX\n", channel, divider, channel);
    parts_put(out, PART_WIRE, "KK%d 每累计 %d 个脉冲发一个动作事件，余数留到下一轮。\n", channel, divider);
}

#define LED_SEQUENCE_LIMIT 64
static int led_parse_sequence(const char *text, unsigned *codes, unsigned *hold)
{
    int count = 0;
    text = io_space(text);
    while (*text) {
        const char *after;
        if (count == LED_SEQUENCE_LIMIT || !io_number(&text, 255u, &codes[count])) return 0;
        hold[count] = 1;
        after = io_space(text);
        if (*after == ':') {
            text = io_space(after + 1);
            if (!io_number(&text, 65535u, &hold[count]) || !hold[count]) return 0;
            after = io_space(text);
        }
        ++count;
        if (!*after) return count;
        if (*after == ',') {
            text = io_space(after + 1);
            if (!*text) return 0;
        } else {
            if (after == text) return 0;
            text = after;
        }
    }
    return count;
}

static void led_sequence_moves(PartOutput *out, int count, int mode)
{
    parts_put(out, PART_PROC,
        "    XOR BH,BH\n"
        "    MOV BL,PART_LED_SEQUENCE_INDEX\n"
        "    ; 方向为 0 时索引递增，反向时递减，端点按所选播放方式处理。\n"
        "    CMP PART_LED_SEQUENCE_DIRECTION,0\n"
        "    JNE PART_LED_SEQUENCE_BACK\n"
        "    INC BL\n"
        "    CMP BL,%d\n"
        "    JB PART_LED_SEQUENCE_STORE\n", count);
    if (mode == 0) parts_put(out, PART_PROC, "    XOR BL,BL\n");
    else if (mode == 1)
        parts_put(out, PART_PROC, "    MOV PART_LED_SEQUENCE_DIRECTION,1\n    MOV BL,%d\n",
                  count > 1 ? count - 2 : 0);
    else parts_put(out, PART_PROC, "    JMP PART_LED_SEQUENCE_FINISH\n");
    parts_put(out, PART_PROC,
        "    JMP PART_LED_SEQUENCE_STORE\n"
        "PART_LED_SEQUENCE_BACK:\n"
        "    OR BL,BL\n"
        "    JZ PART_LED_SEQUENCE_FIRST\n"
        "    DEC BL\n"
        "    JMP PART_LED_SEQUENCE_STORE\n"
        "PART_LED_SEQUENCE_FIRST:\n");
    if (mode == 0) parts_put(out, PART_PROC, "    MOV BL,%d\n", count - 1);
    else if (mode == 1)
        parts_put(out, PART_PROC, "    MOV PART_LED_SEQUENCE_DIRECTION,0\n    MOV BL,%d\n", count > 1);
    else {
        parts_put(out, PART_PROC, "PART_LED_SEQUENCE_FINISH:\n    MOV PART_LED_SEQUENCE_DONE,1\n");
        if (mode == 3)
            parts_put(out, PART_PROC, "    MOV PART_LED_VALUE,0\n    CALL PART_LED_WRITE\n");
        parts_put(out, PART_PROC, "    JMP PART_LED_SEQUENCE_RETURN\n");
    }
}

static void led_sequence_mode(PartOutput *out, const PartChoice *c)
{
    static const char *const modes[] = {"循环", "往返", "一次并保持", "一次后清灯"};
    static const struct {
        const char *name;
        unsigned codes[5];
        int count;
    } presets[] = {
        {"两端向中间累计点亮", {0x00, 0x81, 0xC3, 0xE7, 0xFF}, 5},
        {"中间向两端累计点亮", {0x00, 0x18, 0x3C, 0x7E, 0xFF}, 5},
        {"奇偶灯交替", {0xAA, 0x55}, 2},
    };
    unsigned custom_codes[LED_SEQUENCE_LIMIT], hold[LED_SEQUENCE_LIMIT];
    const unsigned *codes = custom_codes;
    const char *name = "自定义数据灯序列";
    int index, count;
    if (c->mode == LED_CUSTOM_SEQUENCE) {
        const char *text = io_space(c->text[1]);
        if (!*text) text = part_specs_io[2].text_default[1];
        count = led_parse_sequence(text, custom_codes, hold);
        if (!count) {
            out->error = "灯型序列请填 1～64 项。每项是 00H～FFH，冒号后可填停留拍数 1～65535，例如 81H:2,42H,24H:3。";
            return;
        }
    } else {
        int preset = c->mode - LED_FIRST_PRESET;
        codes = presets[preset].codes;
        name = presets[preset].name;
        count = presets[preset].count;
        for (index = 0; index < count; ++index) hold[index] = 1;
    }
    parts_put(out, PART_DATA,
        "PART_LED_SEQUENCE_INDEX DB 0\n"
        "PART_LED_SEQUENCE_DIRECTION DB 0\n"
        "PART_LED_SEQUENCE_PAUSED DB 0\n"
        "PART_LED_SEQUENCE_DONE DB 0\n"
        "PART_LED_SEQUENCE_HOLD DW 0\n"
        "PART_LED_SEQUENCE_TABLE LABEL BYTE\n");
    for (index = 0; index < count; ++index)
        parts_put(out, PART_DATA, "    DB 0%02XH\n", codes[index]);
    parts_put(out, PART_DATA, "PART_LED_SEQUENCE_TIMES LABEL WORD\n");
    for (index = 0; index < count; ++index)
        parts_put(out, PART_DATA, "    DW %u\n", hold[index]);
    parts_put(out, PART_PROC,
        "\nPART_LED_RESET: ; 重新显示首帧并恢复播放\n"
        "    MOV PART_LED_SEQUENCE_INDEX,0\n"
        "    MOV PART_LED_SEQUENCE_DIRECTION,0\n"
        "    MOV PART_LED_SEQUENCE_PAUSED,0\n"
        "    MOV PART_LED_SEQUENCE_DONE,0\n"
        "    JMP PART_LED_SEQUENCE_WRITE\n"
        "; 切换下一次换帧的方向，当前灯型继续保持到剩余拍数用完。\n"
        "PART_LED_REVERSE:\n"
        "    XOR PART_LED_SEQUENCE_DIRECTION,1\n"
        "    RET\n"
        "; 切换暂停状态，暂停时保留当前灯型与剩余拍数。\n"
        "PART_LED_PAUSE:\n"
        "    XOR PART_LED_SEQUENCE_PAUSED,1\n"
        "    RET\n"
        "; 每次调用消费一拍。当前帧停留拍数用完后才切换到下一帧。\n"
        "PART_LED_STEP:\n"
        "    PUSH BX\n"
        "    CMP PART_LED_SEQUENCE_PAUSED,0\n"
        "    JNE PART_LED_SEQUENCE_RETURN\n"
        "    CMP PART_LED_SEQUENCE_DONE,0\n"
        "    JNE PART_LED_SEQUENCE_RETURN\n"
        "    DEC PART_LED_SEQUENCE_HOLD\n"
        "    JNZ PART_LED_SEQUENCE_RETURN\n");
    led_sequence_moves(out, count, c->value[8]);
    parts_put(out, PART_PROC,
        "PART_LED_SEQUENCE_STORE:\n"
        "    MOV PART_LED_SEQUENCE_INDEX,BL\n"
        "    CALL PART_LED_SEQUENCE_WRITE\n"
        "PART_LED_SEQUENCE_RETURN:\n"
        "    POP BX\n"
        "    RET\n"
        "; 按当前索引装入灯码和停留拍数，再把灯码写到端口。\n"
        "PART_LED_SEQUENCE_WRITE:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    XOR BH,BH\n"
        "    MOV BL,PART_LED_SEQUENCE_INDEX\n"
        "    MOV AL,PART_LED_SEQUENCE_TABLE[BX]\n"
        "    MOV PART_LED_VALUE,AL\n"
        "    ; 灯码表每项一个字节，拍数表每项两个字节，因此查拍数时索引乘 2。\n"
        "    SHL BX,1\n"
        "    MOV AX,PART_LED_SEQUENCE_TIMES[BX]\n"
        "    MOV PART_LED_SEQUENCE_HOLD,AX\n"
        "    CALL PART_LED_WRITE\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n");
    parts_put(out, PART_WIRE,
        "%s：%d 项，%s。每拍由灯组触发来源提供。\n"
        "CALL PART_LED_STEP 推进一拍；PART_LED_RESET 重播；PART_LED_PAUSE 切换暂停；PART_LED_REVERSE 反向。\n",
        name, count, modes[c->value[8]]);
}

static void delay_preset(PartOutput *out, const char *name, int cycles)
{
    parts_put(out, PART_PROC,
        "\nPART_DELAY_%s:\n"
        "    PUSH CX\n"
        "    ; 用当前入口的固定次数延时，返回时恢复调用前的 CX。\n"
        "    MOV CX,%d\n"
        "PART_DELAY_%s_LOOP:\n"
        "    LOOP PART_DELAY_%s_LOOP\n"
        "    POP CX\n"
        "    RET\n", name, cycles, name, name);
}
