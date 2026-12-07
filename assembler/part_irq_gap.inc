static void emit_pic_split_lights(PartOutput *out)
{
    parts_put(out, PART_DATA, "PART_IRQ7_ACTIVE DB 0 ; IR7 正在显示高四位时为 1\n");
    parts_put(out, PART_INIT, "    MOV AL,0FFH\n    CALL PPI_WRITE_PB\n");
    strcpy(out->irq_code[0],
        "    ; · IR6 点亮低四位。若打断了 IR7，退出前恢复高四位。\n"
        "    MOV AL,0FH\n"
        "    CALL PART_IRQ_LAMP_HOLD\n"
        "    MOV AL,0FFH\n"
        "    CMP PART_IRQ7_ACTIVE,0\n"
        "    JE PART_IRQ6_RESUME_LAMPS\n"
        "    MOV AL,0F0H           ; 抢占结束后恢复 IR7 的高四位\n"
        "PART_IRQ6_RESUME_LAMPS:\n"
        "    CALL PPI_WRITE_PB\n");
    strcpy(out->irq_code[1],
        "    ; · IR7 标记高四位正在显示，供抢占它的 IR6 查询。\n"
        "    MOV PART_IRQ7_ACTIVE,1\n"
        "    MOV AL,0F0H\n"
        "    CALL PART_IRQ_LAMP_HOLD\n"
        "    CLI                   ; 标志与输出一起恢复\n"
        "    MOV PART_IRQ7_ACTIVE,0\n"
        "    MOV AL,0FFH\n"
        "    CALL PPI_WRITE_PB\n");
    parts_put(out, PART_PROC,
        "\n; AL 是要维持的灯型，显示 16 段延时。\n"
        "PART_IRQ_LAMP_HOLD:\n"
        "    ; · 每段延时前重写灯型，CX 由中断入口负责保护。\n"
        "    MOV CX,16\n"
        "PART_IRQ_LAMP_HOLD_NEXT:\n"
        "    CALL PPI_WRITE_PB\n"
        "    CALL PART_IRQ_LAMP_DELAY\n"
        "    LOOP PART_IRQ_LAMP_HOLD_NEXT\n"
        "    RET\n");
    parts_put(out, PART_WIRE,
        "实验三分区灯：空闲全亮。按 KK1 亮低四位，按 KK2 亮高四位。\n"
        "高四位点亮期间按 KK1，应看到低四位插入，随后恢复高四位，再回到全亮。\n");
}

static void emit_pic_chase_lights(PartOutput *out)
{
    parts_direction(out, PART_PA, PART_INPUT);
    parts_put(out, PART_DATA, "PART_IRQ_LED_STATE DB 80H ; 当前亮灯位，初始为 D7\n");
    parts_put(out, PART_INIT, "    MOV AL,PART_IRQ_LED_STATE\n    CALL PPI_WRITE_PB\n");
    parts_put(out, PART_MAIN, "    CALL PART_IRQ_LIGHT_RESET\n");
    strcpy(out->irq_code[0],
        "    MOV CX,16\n"
        "PART_IRQ6_LIGHT_RIGHT:\n"
        "    ; · ROR 向低位移，移出 D0 的位回到 D7。\n"
        "    ROR PART_IRQ_LED_STATE,1\n"
        "    MOV AL,PART_IRQ_LED_STATE\n"
        "    CALL PPI_WRITE_PB\n"
        "    CALL PART_IRQ_LAMP_DELAY\n"
        "    LOOP PART_IRQ6_LIGHT_RIGHT\n");
    strcpy(out->irq_code[1],
        "    MOV CX,16\n"
        "PART_IRQ7_LIGHT_LEFT:\n"
        "    CLI                   ; 灯型移位和端口输出需要一起完成\n"
        "    ; · ROL 向高位移，移出 D7 的位回到 D0。\n"
        "    ROL PART_IRQ_LED_STATE,1\n"
        "    MOV AL,PART_IRQ_LED_STATE\n"
        "    CALL PPI_WRITE_PB\n"
        "    STI                   ; 等待时允许 IR6 抢占\n"
        "    CALL PART_IRQ_LAMP_DELAY\n"
        "    LOOP PART_IRQ7_LIGHT_LEFT\n");
    parts_put(out, PART_PROC,
        "\n; MAIN 查询 K7。PA7 为高时，把灯型和 PB 输出一起复位。\n"
        "PART_IRQ_LIGHT_RESET:\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CALL PPI_READ_PA\n"
        "    ; · 只用 PA7 对应的 K7 判断是否复位。\n"
        "    TEST AL,80H\n"
        "    JZ PART_IRQ_LIGHT_RESET_DONE\n"
        "    CLI\n"
        "    ; · 更新内存和 PB 的这段时间关中断，避免被流水灯中断插入。\n"
        "    MOV AL,80H\n"
        "    MOV PART_IRQ_LED_STATE,AL\n"
        "    CALL PPI_WRITE_PB\n"
        "PART_IRQ_LIGHT_RESET_DONE:\n"
        "    POPF\n"
        "    POP DX\n"
        "    POP AX\n"
        "    RET\n");
    parts_put(out, PART_WIRE,
        "实验三双向流水灯：K7 -> 8255 PA7，K7 高电平时主循环复位到 D7。\n"
        "K7 置低，按 KK1 向低位循环移动，按 KK2 向高位循环移动，每次 16 步。\n");
}

static void emit_pic_lab3(PartOutput *out, const PartChoice *p)
{
    parts_direction(out, PART_PB, PART_OUTPUT);
    parts_route(out, PART_ROUTE_KK1, 6);
    parts_route(out, PART_ROUTE_KK2, 7);
    if (out->error) return;
    out->cfg.pic_eoi = ASM_EOI_MANUAL;
    out->irq_custom = 1;
    out->irq_sti = 2u;

    if (p->mode == 4) emit_pic_split_lights(out);
    else emit_pic_chase_lights(out);

    parts_put(out, PART_PROC, "\n; 每步软件延时，保留 AX 和 CX。\nPART_IRQ_LAMP_DELAY:\n");
    if (p->value[4]) {
        parts_put(out, PART_PROC,
            "    PUSH CX\n"
            "    MOV CX,%d\n"
            "PART_IRQ_LAMP_DELAY_NEXT:\n"
            "    ; · PUSH/POP 增加每次循环的耗时，实际延时随运行速度变化。\n"
            "    PUSH AX\n"
            "    POP AX\n"
            "    LOOP PART_IRQ_LAMP_DELAY_NEXT\n"
            "    POP CX\n", p->value[4]);
    }
    parts_put(out, PART_PROC, "    RET\n");
    parts_put(out, PART_WIRE,
        "实验三共用接线：KK1+ -> 系统 MIR6，KK2+ -> 系统 MIR7，8255 PB0～PB7 -> 数据灯 D0～D7。\n"
        "使用手动 EOI。IR7 保存现场后开中断，IR6 可抢占 IR7。\n");
}
