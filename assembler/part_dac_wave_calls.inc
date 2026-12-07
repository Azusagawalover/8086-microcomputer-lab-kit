/* Callable waves reuse the ordinary DAC step, PIT setup, and PIC event blocks. */
static int dac_has_manual_main(const char *source)
{
    if (!source) return 0;
    while (*(source += strspn(source, " \t\r\n")) == ';')
        source += strcspn(source, "\r\n");
    return *source != '\0';
}

static void dac_wave_calls_emit(PartOutput *out, const unsigned reloads[4], int timer_mir, int channel)
{
    parts_put(out, PART_DATA,
              "; 两层计数：RELOADS 是每点给 8254 的时钟数，COUNTS 是整轮的样点数。两表均按锯齿、方波、三角、阶梯排列。\n"
              "; 默认锯齿波每点 72 / 18432 秒，约 3.906 ms。256 点合计 18432 拍，名义周期为 1 秒。\n"
              "PART_DAC_ONCE_RELOADS DW %u,%u,%u,%u\n"
              "PART_DAC_ONCE_COUNTS  DW 256,2,512,DAC_STAIR_LEVELS\n",
              reloads[0], reloads[1], reloads[2], reloads[3]);
    if (timer_mir)
        parts_put(out, PART_DATA,
                  "PART_DAC_WAVE_CALLS DW OFFSET PLAY_SAW,OFFSET PLAY_SQUARE,OFFSET PLAY_TRIANGLE,OFFSET PLAY_STAIRS\n");
    parts_put(out, PART_DATA,
              "PART_DAC_POINT_CALLS DW OFFSET DAC_SAW_STEP,OFFSET DAC_SQUARE_STEP,OFFSET PLAY_TRIANGLE_POINT,OFFSET DAC_STAIR_STEP\n");
    if (timer_mir && !dac_has_manual_main(out->cfg.main))
        parts_put(out, PART_MAIN, "    CALL PART_DAC_ONCE_PUMP ; 接收 KK 播放请求\n");
    if (timer_mir)
        parts_put(out, PART_PROC,
              "\n; ===== 实验五-2：拨码选波与整周期输出 =====\n"
              "; KK 的 MIR%d 负责开始一轮。只拨高 K0 时，ISR 读取 PA 低四位 01H，锁存波形编号 0。\n"
              "; MAIN 发现待播请求，从 DW 地址表取 PLAY_SAW 的偏移并执行 CALL。OUT0 接 MIR%d，负责每点计满。\n"
              "PART_DAC_ONCE_PUMP:\n"
              "    CMP PART_DAC_ONCE_BUSY,1\n"
              "    JNE PART_DAC_NO_REQUEST\n"
              "    PUSH BX\n"
              "    XOR BX,BX\n"
              "    MOV BL,PART_DAC_KIND\n"
              "    SHL BX,1\n"
              "    CALL WORD PTR PART_DAC_WAVE_CALLS[BX]\n"
              "    POP BX\n"
              "PART_DAC_NO_REQUEST:\n"
              "    RET\n\n"
              "; 从开中断的主程序 CALL，整轮播放完并回到 00H 后返回。\n",
              timer_mir == 6 ? 7 : 6, timer_mir);
    else
        parts_put(out, PART_PROC,
                  "\n; ===== DAC 整周期播放 =====\n"
                  "; 从 MAIN 调用，下方四个入口各播一轮，默认约 1 秒，播完回到 00H。\n"
                  "; 8254 通道 %d 通过 OUT 状态读回为样点定时。\n", channel);
    parts_put(out, PART_PROC,
              "; 四个入口保持通用寄存器。可在 MAIN 顺序调用多个入口。\n"
              "; ===== PLAY_SAW 分轮调时示例 =====\n"
              "; 每次 CALL 都重读名字为 PART_DAC_ONCE_RELOADS 的表。锯齿波用第一项。\n"
              "; 一轮有 256 点，8254 时钟为 18432 Hz。每点初值约为整轮秒数乘 72，取整数。\n"
              "; 36、72、144 分别对应约 0.5 秒、1 秒、2 秒。实测还含装数和等待处理时间。\n"
              "; 两例任选其一，去掉示例每行开头的分号后填入对应的编辑区。\n"
              ";\n"
              "; 例一 在 MAIN 主循环逐轮设置\n"
              ";     MOV WORD PTR PART_DAC_ONCE_RELOADS,36\n"
              ";     CALL PLAY_SAW\n"
              ";     MOV WORD PTR PART_DAC_ONCE_RELOADS,72\n"
              ";     CALL PLAY_SAW\n"
              ";     MOV WORD PTR PART_DAC_ONCE_RELOADS,144\n"
              ";     CALL PLAY_SAW\n"
              "; SAW_STOP:\n"
              ";     JMP SAW_STOP\n"
              ";\n"
              "; 例二 在 DATA 区填时间表\n"
              "; SAW_TIMES DW 36,72,144\n"
              "; 在 MAIN 主循环逐项读取\n"
              ";     MOV SI,OFFSET SAW_TIMES\n"
              ";     MOV CX,3\n"
              "; SAW_NEXT:\n"
              ";     MOV AX,[SI]\n"
              ";     MOV PART_DAC_ONCE_RELOADS,AX\n"
              ";     CALL PLAY_SAW\n"
              ";     ADD SI,2\n"
              ";     LOOP SAW_NEXT\n"
              "; SAW_STOP:\n"
              ";     JMP SAW_STOP\n"
              "; PLAY_SAW 会恢复 SI 和 CX。DW 每项占两个字节，ADD SI,2 移到下一项。\n"
              "; SAW_STOP 让三轮播完后停住。想让这组三轮一直重复，就去掉最后的停留两行。\n"
              "; 直接改 ASM 时，把示例的 MAIN 代码放到 MAIN 下，替换默认的拨码播放调用。\n"
              "; ===== 分轮调时示例结束 =====\n"
              "; 四个入口保存原 AX，给 AL 设置不同编号。PLAY_SAW 设 AL=0，最后由共用过程 RET 回到原 CALL 的下一条。\n"
              "PLAY_SAW:\n"
              "    PUSH AX\n"
              "    MOV AL,0\n"
              "    JMP PLAY_WAVE\n"
              "PLAY_SQUARE:\n"
              "    PUSH AX\n"
              "    MOV AL,1\n"
              "    JMP PLAY_WAVE\n"
              "PLAY_TRIANGLE:\n"
              "    PUSH AX\n"
              "    MOV AL,2\n"
              "    JMP PLAY_WAVE\n"
              "PLAY_STAIRS:\n"
              "    PUSH AX\n"
              "    MOV AL,3\n"
              "PLAY_WAVE:\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    PUSH SI\n"
              "    PUSH DI\n");
    if (timer_mir) parts_put(out, PART_PROC, "    MOV PART_DAC_ONCE_BUSY,2\n");
    parts_put(out, PART_PROC,
              "    XOR AH,AH ; 清掉 AH，使整个 AX 只包含 AL 中的波形编号。\n"
              "    MOV DI,AX\n"
              "    SHL DI,1 ; DW 表每项占两个字节\n"
              "    ; 默认锯齿波读两张表的第一项，BX=72 为单点初值，CX=256 为剩余点数，SI 从 0 记点号。\n"
              "    MOV BX,PART_DAC_ONCE_RELOADS[DI]\n"
              "    MOV CX,PART_DAC_ONCE_COUNTS[DI]\n"
              "    XOR SI,SI\n"
              "    ; 每轮都重置波形状态，保证从对应波形的初始样点开始。\n"
              "    MOV DAC_SAW_VALUE,0\n"
              "    MOV DAC_SQUARE_VALUE,0FFH\n"
              "    MOV DAC_TRI_VALUE,0\n"
              "    MOV DAC_TRI_DOWN,0\n"
              "    MOV DAC_STAIR_INDEX,0\n"
              "; 先写当前点，再等待这一点的时长，最后才让 LOOP 减 CX。锯齿波从 00H 逐次递增到 FFH。\n"
              "; 在锯齿波最后一次循环中，DAC_SAW_VALUE 回卷为 00H，DAC 仍保持已写的 FFH，直到这次等待结束。\n"
              "PLAY_POINT:\n"
              "    CALL WORD PTR PART_DAC_POINT_CALLS[DI]\n"
              "    CALL %s\n"
              "    INC SI\n"
              "    LOOP PLAY_POINT\n"
              "    ; CX=0 时退出循环。这里写 00H 恢复空闲基线，接着恢复寄存器并返回。\n"
              "    XOR AL,AL\n"
              "    CALL DAC_WRITE\n",
              timer_mir ? "WAIT_SAMPLE" : "DAC_PLAY_WAIT_SAMPLE");
    if (timer_mir) parts_put(out, PART_PROC, "    MOV PART_DAC_ONCE_BUSY,0\n");
    parts_put(out, PART_PROC,
              "    POP DI\n"
              "    POP SI\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    RET\n\n"
              "; 三角波上下端点各多保持一拍，512 个点可均分 18432 拍。\n"
              "PLAY_TRIANGLE_POINT:\n"
              "    CMP SI,256\n"
              "    JE PLAY_TRIANGLE_TOP\n"
              "    CMP SI,511\n"
              "    JE PLAY_TRIANGLE_BOTTOM\n"
              "    JMP DAC_TRIANGLE_STEP\n"
              "PLAY_TRIANGLE_TOP:\n"
              "    MOV AL,0FFH\n"
              "    JMP DAC_WRITE\n"
              "PLAY_TRIANGLE_BOTTOM:\n"
              "    XOR AL,AL\n"
              "    JMP DAC_WRITE\n\n");
    if (timer_mir)
        parts_put(out, PART_PROC,
              "; 清已经登记的旧事件，然后以方式 0 装数。锯齿波默认装 0048H，控制字 30H，先写 48H 再写 00H。\n"
              "; OUT0 由低变高时触发 MIR%d，ISR 把事件记入 PIC_PENDING%d。PIC_TAKE%d 读取并清零。\n"
              "WAIT_SAMPLE:\n"
              "    CALL PIC_TAKE%d\n"
              "    MOV AX,BX\n"
              "    CALL PIT_MODE0\n"
              "WAIT_TIMER:\n"
              "    CALL PIC_TAKE%d\n"
              "    OR AL,AL\n"
              "    JZ WAIT_TIMER\n"
              "    ; 再从 8254 状态字读位 7 确认 OUT0 已经变高。读回需要连接 IOR# 到 RD。\n"
              "    CALL PIT_OUT0\n"
              "    TEST AL,80H\n"
              "    JZ WAIT_TIMER\n"
              "    RET\n",
              timer_mir, timer_mir, timer_mir, timer_mir, timer_mir);
    else if (channel == 0)
        parts_put(out, PART_PROC,
                  "; BX 为单点初值。默认锯齿波装 0048H，方式 0 控制字 30H，先低字节再高字节。\n"
                  "; 通过 IOR# 到 RD 读回状态字位 7。OUT0 变高时，本样点的停留时间结束。\n"
                  "DAC_PLAY_WAIT_SAMPLE:\n"
                  "    MOV AX,BX\n"
                  "    CALL PIT_MODE0\n"
                  "DAC_PLAY_WAIT_TIMER:\n"
                  "    CALL PIT_OUT0\n"
                  "    TEST AL,80H\n"
                  "    JZ DAC_PLAY_WAIT_TIMER\n"
                  "    RET\n");
    else
        parts_put(out, PART_PROC,
                  "; BX 为单点初值。方式 0 装入通道 %d 后，通过 IOR# 到 RD 读回 OUT%d 状态。\n"
                  "DAC_PLAY_WAIT_SAMPLE:\n"
                  "    PUSH DX\n"
                  "    MOV DX,PIT_CTRL\n"
                  "    MOV AL,0%02XH\n"
                  "    OUT DX,AL\n"
                  "    MOV DX,PIT_BASE+%d\n"
                  "    MOV AL,BL\n"
                  "    OUT DX,AL\n"
                  "    MOV AL,BH\n"
                  "    OUT DX,AL\n"
                  "DAC_PLAY_WAIT_TIMER:\n"
                  "    MOV DX,PIT_CTRL\n"
                  "    MOV AL,0%02XH\n"
                  "    OUT DX,AL\n"
                  "    MOV DX,PIT_BASE+%d\n"
                  "    IN AL,DX\n"
                  "    TEST AL,80H\n"
                  "    JZ DAC_PLAY_WAIT_TIMER\n"
                  "    POP DX\n"
                  "    RET\n",
                  channel, channel, 0x30 + 64 * channel, 2 * channel,
                  0xE0 | (2 << channel), 2 * channel);
}

void parts_dac_manual_emit(PartOutput *out, const PartsProfile *profile, unsigned selected)
{
    static const unsigned reloads[] = {72, 9216, 36, 3072};
    static const int io_module[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *const symbols[] = {
        "PART_DAC_ONCE_RELOADS", "PART_DAC_ONCE_COUNTS", "PART_DAC_POINT_CALLS",
        "PLAY_SAW", "PLAY_SQUARE", "PLAY_TRIANGLE", "PLAY_STAIRS", "PLAY_WAVE",
        "PLAY_POINT", "PLAY_TRIANGLE_POINT", "PLAY_TRIANGLE_TOP", "PLAY_TRIANGLE_BOTTOM",
        "DAC_PLAY_WAIT_SAMPLE", "DAC_PLAY_WAIT_TIMER"
    };
    unsigned channels = out->claimed_channels, used_io = 0;
    int already_pit = !!(out->cfg.mask & (1u << M_PIT));
    int channel, i;
    size_t symbol;

    for (symbol = 0; symbol < sizeof(symbols) / sizeof(symbols[0]); ++symbol)
        if (user_defines_symbol(&out->cfg, symbols[symbol])) return;

    /* An explicitly selected, unconfigured PIT exposes the raw CNT0 interface. */
    if ((selected & (1u << M_PIT)) && !profile->item[PART_PIT].mode)
        channels |= 1u;
    if (out->wire.pit_irq && !out->timer_profile) channels |= 1u;
    for (channel = 0; channel < 3; ++channel)
        if (!(channels & (1u << channel))) break;
    if (channel == 3) {
        const char *note = "8254 三个通道均已占用。释放一个通道后可生成 DAC 的 PLAY 整周期入口。";
        parts_put(out, PART_PROC, "\n; %s\n", note);
        parts_put(out, PART_WIRE, "DAC 整周期：%s\n", note);
        return;
    }

    if (!already_pit) {
        for (i = 0; i < 4; ++i)
            if ((out->cfg.mask & (1u << io_module[i])) && out->cfg.io[i] >= 0 && out->cfg.io[i] < 4)
                used_io |= 1u << out->cfg.io[i];
        i = out->cfg.io[1];
        if (i < 0 || i > 3 || (used_io & (1u << i))) {
            for (i = 0; i < 4; ++i)
                if (!(used_io & (1u << i))) break;
            if (i == 4) {
                out->error = "DAC 整周期需要一个空闲片选给 8254。";
                return;
            }
            out->cfg.io[1] = i;
        }
        out->timer_profile = 1;
        out->wire.pit_clock = 0;
    }
    parts_claim_channel(out, channel);
    parts_put(out, PART_WIRE,
              "DAC 整周期：系统 18.432 kHz -> CLK%d，GATE%d 保持高，IOY%d -> 8254 CS。\n"
              "8254 通过 IOR# -> RD 读回 OUT%d，按此用途无需连接 OUT%d 到 MIR。\n"
              "在 MAIN 手动 CALL PLAY_SAW、PLAY_SQUARE、PLAY_TRIANGLE 或 PLAY_STAIRS。默认每次约 1 秒。\n",
              channel, channel, out->cfg.io[1], channel, channel);
    dac_wave_calls_emit(out, reloads, 0, channel);
}
