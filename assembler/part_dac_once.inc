#include "part_dac_wave_calls.inc"

/* LAB05 one-hot switch selection and one complete DAC cycle per raw KK IRQ.
 * The shared PIC handler calls PART_DAC_ONCE_IRQ with DS=DATA.  Its regular
 * pending-event counter is retained for every other user of the same source.
 */
static void dac_once_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_DAC];
    const PartChoice *pulse_item = &profile->item[PART_PULSE];
    const int pulse = item->value[7];
    const int callable = item->mode == PART_DAC_WAVE_CALLS;
    const int timed = callable || item->mode == PART_DAC_SINGLE_CYCLE_PIT;
    const char *defaults = callable ? "1000,1000,1000,1000" :
                           timed ? "2,250,2,250" : "8192,65535,8192,65535";
    const char *delays = item->text[1][0] ? item->text[1] : defaults;
    unsigned hold[4], reloads[4];
    int i, mir, timer_mir = 0;
    if (parse_values(delays, hold, 4, callable ? 600000u : timed ? 3555u : 65535u) != 4) {
        if (callable) {
            out->error = "请按锯齿波、方波、三角波、阶梯波顺序填写四个整波周期（毫秒）。";
            return;
        }
        out->error = timed ? "8254 单周期请按锯齿波、方波、三角波、阶梯波顺序填写四个停留毫秒数（1～3555）。" :
                             "DAC 单周期请按锯齿波、方波、三角波、阶梯波顺序填写四个软件延时次数。";
        return;
    }
    for (i = 0; i < 4; ++i) {
        if (callable) {
            static const unsigned samples[4] = {256u, 2u, 512u, 6u};
            unsigned long counts = (parts_counts_ms(hold[i]) + samples[i] / 2u) / samples[i];
            if (counts < 1 || counts > 65536UL) {
                out->error = "整波周期换算后的单点初值超出 8254 范围，请调整毫秒数。";
                return;
            }
            reloads[i] = (unsigned)(counts & 65535UL);
        }
        if (!hold[i]) {
            out->error = timed ? "8254 单周期的四个停留毫秒数须为 1～3555。" :
                                 "DAC 单周期的四个软件延时次数须为 1～65535。";
            return;
        }
    }
    if (pulse_item->mode & (1 << pulse)) mir = 6 + pulse_item->value[pulse];
    else {
        mir = pulse ? out->wire.kk2_irq : out->wire.kk1_irq;
        if (!mir) mir = pulse ? 6 : 7;
    }
    parts_use(out, M_DAC);
    parts_use(out, M_PPI);
    parts_direction(out, PART_PA, PART_INPUT);
    parts_route(out, pulse ? PART_ROUTE_KK2 : PART_ROUTE_KK1, mir);
    if (timed) {
        timer_mir = mir == 7 ? 6 : 7;
        if (main_irq_calls(out->cfg.main) & (1u << (timer_mir - 6))) {
            out->error = "DAC 单周期的 8254 需要独立的计满事件，请移除手写 MAIN 中对同一路 MIR 的取事件调用。";
            return;
        }
        parts_claim_channel(out, 0);
        parts_route(out, PART_ROUTE_PIT, timer_mir);
        out->wire.pit_clock = 0;
        out->timer_profile = 1;
    }
    if (out->error) return;
    out->dac_once_irq = mir;
    parts_put(out, PART_DATA,
              "PART_DAC_ONCE_BUSY DB 0 ; 0 空闲，1 已锁存触发，2 正在播放\n"
              "PART_DAC_KIND DB 0 ; IRQ 锁存的波形：0 锯齿、1 方波、2 三角、3 阶梯\n");
    if (!callable)
        parts_put(out, PART_DATA,
              "%s DW %lu,%lu,%lu,%lu\n"
              "PART_DAC_ONCE_LEFT DW 0 ; 本轮还要输出的样点数\n"
              "PART_DAC_ONCE_COUNTS DW 256,2,510,DAC_STAIR_LEVELS\n",
              timed ? "PART_DAC_ONCE_RELOADS" : "PART_DAC_HOLDS",
              timed ? parts_counts_ms(hold[0]) : (unsigned long)hold[0],
              timed ? parts_counts_ms(hold[1]) : (unsigned long)hold[1],
              timed ? parts_counts_ms(hold[2]) : (unsigned long)hold[2],
              timed ? parts_counts_ms(hold[3]) : (unsigned long)hold[3]);
    if (timed)
        parts_put(out, PART_INIT,
                  "    MOV DX,PIT_CTRL\n"
                  "    MOV AL,30H ; 计数器0方式0，先把 OUT0 置低，等触发后再装计数值\n"
                  "    OUT DX,AL\n");
    parts_put(out, PART_INIT,
              "    XOR AL,AL\n"
              "    CALL DAC_WRITE ; 空闲基线为数字码 0，不自动播放\n");
    parts_put(out, PART_PROC,
              "\n; 触发时读取 PA 低四位并保存选择。播放过程一直使用锁存编号。\n"
              "PART_DAC_ONCE_IRQ: ; 由所选 KK 的 IRQ 调用，DS 已指向 DATA\n"
              "    PUSH AX\n"
              "    PUSH DX\n"
              "    CMP PART_DAC_ONCE_BUSY,0\n"
              "    JNE PART_DAC_ONCE_IRQ_DONE\n"
              "    MOV DX,PPI_PA\n"
              "    IN AL,DX\n"
              "    AND AL,0FH\n"
              "    CMP AL,01H\n"
              "    JE PART_DAC_ONCE_PICK_SAW\n"
              "    CMP AL,02H\n"
              "    JE PART_DAC_ONCE_PICK_SQUARE\n"
              "    CMP AL,04H\n"
              "    JE PART_DAC_ONCE_PICK_TRIANGLE\n"
              "    CMP AL,08H\n"
              "    JNE PART_DAC_ONCE_IRQ_DONE ; 无高电平或多个高电平，本次不触发\n"
              "    MOV AL,3\n"
              "    JMP SHORT PART_DAC_ONCE_LATCH\n"
              "PART_DAC_ONCE_PICK_SAW:\n"
              "    XOR AL,AL\n"
              "    JMP SHORT PART_DAC_ONCE_LATCH\n"
              "PART_DAC_ONCE_PICK_SQUARE:\n"
              "    MOV AL,1\n"
              "    JMP SHORT PART_DAC_ONCE_LATCH\n"
              "PART_DAC_ONCE_PICK_TRIANGLE:\n"
              "    MOV AL,2\n"
              "; 把有效拨码映射为 0～3，并登记一次待播放请求。\n"
              "PART_DAC_ONCE_LATCH:\n"
              "    MOV PART_DAC_KIND,AL\n"
              "    MOV PART_DAC_ONCE_BUSY,1 ; 在 IRQ 内锁定，期间的物理脉冲不排队重播\n"
              "PART_DAC_ONCE_IRQ_DONE:\n"
              "    POP DX\n"
              "    POP AX\n"
              "    RET\n");
    if (callable) {
        parts_put(out, PART_WIRE,
                  "K0～K3 分别接 PA0～PA3，只拨高一个。KK%d+ -> MIR%d，触发一轮。\n"
                  "系统 18.432 kHz -> 8254 CLK0，GATE0 保持高（板上已有上拉），OUT0 -> MIR%d。\n"
                  "8254 通道 0 使用方式 0，软件读回状态需要 IOR# -> RD。\n"
                  "锯齿、方波、三角、阶梯的整轮目标时长为 %u/%u/%u/%u ms。默认均为 1000 ms。\n"
                  "PLAY_SAW、PLAY_SQUARE、PLAY_TRIANGLE、PLAY_STAIRS 各输出一轮，最后回到 00H。\n",
                  pulse + 1, mir, timer_mir, hold[0], hold[1], hold[2], hold[3]);
        dac_wave_calls_emit(out, reloads, timer_mir, 0);
        return;
    }
    parts_put(out, PART_MAIN, "    CALL PART_DAC_ONCE_PUMP\n");
    parts_put(out, PART_PROC,
              "\n; 由 MAIN 推进播放。空闲时立即返回，收到请求后从波形起点开始。\n"
              "PART_DAC_ONCE_PUMP:\n"
              "    CMP PART_DAC_ONCE_BUSY,0\n"
              "    JNE PART_DAC_ONCE_RUN\n"
              "    RET\n"
              "PART_DAC_ONCE_RUN:\n"
              "    PUSHF\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    XOR BX,BX\n"
              "    MOV BL,PART_DAC_KIND\n"
              "    SHL BX,1\n"
              "    CMP PART_DAC_ONCE_BUSY,1\n");
    if (timed)
        parts_put(out, PART_PROC,
                  "    JNE PART_DAC_ONCE_ELAPSED\n"
                  "    CALL PIC_TAKE%d ; 清掉启动前可能残留的计满事件\n", timer_mir);
    else
        parts_put(out, PART_PROC, "    JNE PART_DAC_ONCE_POINT\n");
    parts_put(out, PART_PROC,
              "    MOV DAC_SAW_VALUE,0\n"
              "    MOV DAC_SQUARE_VALUE,0FFH\n"
              "    MOV DAC_TRI_VALUE,0\n"
              "    MOV DAC_TRI_DOWN,0\n"
              "    MOV DAC_STAIR_INDEX,0\n"
              "    MOV CX,PART_DAC_ONCE_COUNTS[BX]\n"
              "    MOV PART_DAC_ONCE_LEFT,CX\n"
              "    MOV PART_DAC_ONCE_BUSY,2\n"
              "; 本次输出一个样点，再按配置的时间停留。\n"
              "PART_DAC_ONCE_POINT:\n"
              "    CALL PART_DAC_STEP\n");
    if (timed)
        parts_put(out, PART_PROC,
                  "    MOV AX,PART_DAC_ONCE_RELOADS[BX]\n"
                  "    CALL PIT_MODE0 ; 装入样点停留时间，OUT0 下次计满才升高\n"
                  "    JMP SHORT PART_DAC_ONCE_RETURN\n"
                  "PART_DAC_ONCE_ELAPSED:\n"
                  "    CALL PIC_TAKE%d\n"
                  "    OR AL,AL\n"
                  "    JZ PART_DAC_ONCE_RETURN\n"
                  "    CALL PIT_OUT0 ; 确认本次计数已经完成\n"
                  "    TEST AL,80H\n"
                  "    JZ PART_DAC_ONCE_RETURN\n"
                  "    DEC PART_DAC_ONCE_LEFT ; 当前样点的硬件停留结束\n"
                  "    JNZ PART_DAC_ONCE_POINT\n", timer_mir);
    else
        parts_put(out, PART_PROC,
                  "    MOV CX,PART_DAC_HOLDS[BX]\n"
                  "PART_DAC_ONCE_WAIT:\n"
                  "    LOOP PART_DAC_ONCE_WAIT\n"
                  "    DEC PART_DAC_ONCE_LEFT ; 每轮推进一个样点并完成停留\n"
                  "    JNZ PART_DAC_ONCE_RETURN\n");
    parts_put(out, PART_PROC,
              "    XOR AL,AL\n"
              "    CALL DAC_WRITE\n"
              "    MOV PART_DAC_ONCE_BUSY,0 ; 回到基线后才重新接收触发\n"
              "PART_DAC_ONCE_RETURN:\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    POPF\n"
              "    RET\n"
              "\n; 按锁存编号调用相应波形的单点输出过程。\n"
              "PART_DAC_STEP:\n"
              "    CMP PART_DAC_KIND,0\n"
              "    JNE PART_DAC_ONCE_STEP_SQUARE\n"
              "    JMP DAC_SAW_STEP\n"
              "PART_DAC_ONCE_STEP_SQUARE:\n"
              "    CMP PART_DAC_KIND,1\n"
              "    JNE PART_DAC_ONCE_STEP_TRIANGLE\n"
              "    JMP DAC_SQUARE_STEP\n"
              "PART_DAC_ONCE_STEP_TRIANGLE:\n"
              "    CMP PART_DAC_KIND,2\n"
              "    JNE PART_DAC_ONCE_STEP_STAIRS\n"
              "    JMP DAC_TRIANGLE_STEP\n"
              "PART_DAC_ONCE_STEP_STAIRS:\n"
              "    JMP DAC_STAIR_STEP\n");
    parts_put(out, PART_WIRE,
              "DAC 单周期：K0/K1/K2/K3 分别接 8255 PA0/PA1/PA2/PA3，高有效。\n"
              "仅 01H/02H/04H/08H 有效，分别选择锯齿／方波／三角／阶梯。\n"
              "KK%d+ → 系统 MIR%d。IRQ 接收时锁存拨码；全低或多位高时不启动，忙时脉冲不为 DAC 排队。\n"
              "DAC 使用原始物理 KK 脉冲，与公共 KK 动作分频相互独立；其他规则仍收到正常事件。\n"
              "上电和空闲输出 0，每次从起点输出一个周期，最后一个样点保持后回 0；输出期间改变拨码不改变本轮波形。\n",
              pulse + 1, mir);
    if (timed)
        parts_put(out, PART_WIRE,
                  "8254 通道 0 用方式 0。系统 18.432 kHz -> CLK0，GATE0 保持高（板上已有上拉），OUT0 -> MIR%d。\n"
                  "每点设定停留 %u/%u/%u/%u ms，对应初值 %lu/%lu/%lu/%lu。实际间隔还含中断与软件响应时间。\n"
                  "周期样点数依次为 256/2/510/6。每个点输出后重新装数，最后一点计满后回零。\n",
                  timer_mir, hold[0], hold[1], hold[2], hold[3], parts_counts_ms(hold[0]),
                  parts_counts_ms(hold[1]), parts_counts_ms(hold[2]), parts_counts_ms(hold[3]));
    else
        parts_put(out, PART_WIRE,
                  "每种波形的点间软件延时为 %u/%u/%u/%u 次；实际时间需在实验箱上用示波器测量。\n"
                  "周期样点数依次为 256/2/510/6。软件逐点保持，其他主循环动作可在样点之间运行。\n",
                  hold[0], hold[1], hold[2], hold[3]);
}
