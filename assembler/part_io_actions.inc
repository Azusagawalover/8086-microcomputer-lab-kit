/* Each mapped switch has its own stability counter so another switch
 * changing in the same interval cannot delay its event. */
static void switch_action_poll_bit(PartOutput *out, int bit, int stable_count)
{
    unsigned flag = 1u << bit;
    parts_put(out, PART_DATA, "PART_SWITCH_ACTION_COUNT%d DB 0\n", bit);
    parts_put(out, PART_INIT, "    MOV PART_SWITCH_ACTION_COUNT%d,0\n", bit);
    parts_put(out, PART_PROC,
        "    TEST AL,0%02XH\n"
        "    JZ PART_SWITCH_ACTION_RESET_%d\n"
        "    INC PART_SWITCH_ACTION_COUNT%d\n"
        "    CMP PART_SWITCH_ACTION_COUNT%d,%d\n"
        "    JB PART_SWITCH_ACTION_NEXT_%d\n"
        "    XOR PART_SWITCH_ACTION_VALUE,0%02XH\n"
        "    TEST AH,0%02XH\n"
        "    JZ PART_SWITCH_ACTION_LOW_%d\n"
        "    OR PART_SWITCH_ACTION_RISE,0%02XH\n"
        "    JMP PART_SWITCH_ACTION_RESET_%d\n"
        "PART_SWITCH_ACTION_LOW_%d:\n"
        "    OR PART_SWITCH_ACTION_FALL,0%02XH\n"
        "PART_SWITCH_ACTION_RESET_%d:\n"
        "    MOV PART_SWITCH_ACTION_COUNT%d,0\n"
        "PART_SWITCH_ACTION_NEXT_%d:\n",
        flag, bit, bit, bit, stable_count, bit, flag, flag, bit,
        flag, bit, bit, flag, bit, bit, bit);
}

static void switch_action_mode(PartOutput *out, const PartChoice *c, int switch_kind,
                               unsigned mask, int key_selected, int pa7_reserved)
{
    int pc = c->value[0];
    int low_active = switch_kind == SW_MASKED && c->value[4];
    int stable_count = switch_kind == SW_MASKED ? c->value[5] : 1;
    const char *port = pc ? "PC" : "PA";
    unsigned configured = 0xFFu;
    int bit;
    if (c->mode == 2 || c->mode == 3) configured = 1u << c->value[1];
    else if (c->mode == SW_MASKED) configured = (unsigned)c->value[3];
    if (mask & ~configured) {
        out->error = "已设置动作的拨码位不在当前读取范围内，请选多位掩码输入并包含这些位。";
        return;
    }
    if (pc && key_selected && (mask & 0x0Fu)) {
        out->error = "拨码动作与键盘行 PC0～PC3 冲突，请选 PC 高四位。";
        return;
    }
    if (!pc && pa7_reserved && (mask & 0x80u)) {
        out->error = "PA7 已分配给其他信号，请移除该位的拨码动作或改接 PC。";
        return;
    }
    if (!pc) parts_direction(out, PART_PA, PART_INPUT);
    else {
        if (mask & 0x0Fu) parts_direction(out, PART_PCL, PART_INPUT);
        if (mask & 0xF0u) parts_direction(out, PART_PCH, PART_INPUT);
    }
    parts_put(out, PART_DATA,
        "PART_SWITCH_ACTION_VALUE DB 0 ; 映射位的稳定逻辑值\n"
        "PART_SWITCH_ACTION_RISE DB 0  ; 本轮由低转高的位\n"
        "PART_SWITCH_ACTION_FALL DB 0  ; 本轮由高转低的位\n");
    parts_put(out, PART_INIT,
        "    CALL PART_SWITCH_ACTION_READ\n"
        "    MOV PART_SWITCH_ACTION_VALUE,AL\n");
    parts_put(out, PART_MAIN, "    CALL PART_SWITCH_ACTION_POLL\n");
    parts_put(out, PART_PROC,
        "; 读取绑定了动作的拨码位，AL 返回按原位号排列的有效电平。\n"
        "PART_SWITCH_ACTION_READ:\n"
        "    PUSH DX\n"
        "    MOV DX,PPI_%s\n"
        "    IN AL,DX\n"
        "    AND AL,0%02XH\n", port, mask);
    if (low_active) parts_put(out, PART_PROC, "    XOR AL,0%02XH\n", mask);
    parts_put(out, PART_PROC,
        "    POP DX\n"
        "    RET\n"
        "; 每轮识别拨码的上升和下降变化，分别写入 RISE、FALL 位图供动作处理使用。\n"
        "PART_SWITCH_ACTION_POLL:\n"
        "    PUSH AX\n"
        "    CALL PART_SWITCH_ACTION_READ\n"
        "    MOV AH,AL\n"
        "    ; AL 与旧值异或后，只在发生变化的位上为 1。AH 保留本轮新读数。\n"
        "    XOR AL,PART_SWITCH_ACTION_VALUE\n");
    if (stable_count == 1)
        parts_put(out, PART_PROC,
            "    MOV PART_SWITCH_ACTION_VALUE,AH\n"
            "    ; 变化位中新值为 1 的是上升沿，剩下的是下降沿。\n"
            "    AND AH,AL\n"
            "    MOV PART_SWITCH_ACTION_RISE,AH\n"
            "    XOR AL,AH\n"
            "    MOV PART_SWITCH_ACTION_FALL,AL\n");
    else {
        parts_put(out, PART_PROC,
            "    ; 各位独立累计稳定轮数，每轮先清空上次发布的变化。\n"
            "    MOV PART_SWITCH_ACTION_RISE,0\n"
            "    MOV PART_SWITCH_ACTION_FALL,0\n");
        for (bit = 0; bit < 8; ++bit)
            if (mask & (1u << bit)) switch_action_poll_bit(out, bit, stable_count);
    }
    parts_put(out, PART_PROC, "    POP AX\n    RET\n");
    parts_put(out, PART_WIRE, "拨码动作使用 8255 %s，共 %d 轮确认变化（%s），上电读取初始值。",
              port, stable_count, low_active ? "低有效，逻辑高对应引脚低" : "高有效");
    for (bit = 0; bit < 8; ++bit)
        if (mask & (1u << bit)) parts_put(out, PART_WIRE, " K%d → %s%d", bit, port, bit);
    parts_put(out, PART_WIRE, "。\n");
}
