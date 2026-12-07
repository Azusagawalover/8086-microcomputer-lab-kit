static const char *dac_switch_comma(const char *start, const char *end, unsigned *width)
{
    static const char wide_comma[] = "，";
    while (start < end) {
        if (*start == ',') {
            *width = 1;
            return start;
        }
        if ((size_t)(end - start) >= sizeof(wide_comma) - 1 &&
            !memcmp(start, wide_comma, sizeof(wide_comma) - 1)) {
            *width = sizeof(wide_comma) - 1;
            return start;
        }
        ++start;
    }
    *width = 0;
    return end;
}

int parts_dac_parse_switch_map(const char *text, DacSwitchRound *rounds, const char **problem)
{
    static char error[190];
    const char *line, *end, *key_end, *wave_start, *wave_end, *time_start;
    unsigned row = 0, count = 0, used = 0, width, bit, ms;
    int wave;
    unsigned long reload;

    *problem = NULL;
    while (*text) {
        ++row;
        line = text;
        while (*text && *text != '\r' && *text != '\n') ++text;
        end = text;
        if (*text == '\r') ++text;
        if (*text == '\n') ++text;
        while (line < end && isspace((unsigned char)*line)) ++line;
        if (line == end) continue;

        key_end = dac_switch_comma(line, end, &width);
        wave_start = key_end + width;
        while (key_end > line && isspace((unsigned char)key_end[-1])) --key_end;
        while (wave_start < end && isspace((unsigned char)*wave_start)) ++wave_start;
        wave_end = dac_switch_comma(wave_start, end, &width);
        time_start = wave_end + width;
        wave = dac_sequence_wave(wave_start, wave_end);
        if (!width || key_end - line != 2 || (line[0] != 'K' && line[0] != 'k') ||
            line[1] < '0' || line[1] > '7' || wave < 0 ||
            !dac_sequence_decimal(time_start, end, 600000u, &ms) || !ms) {
            sprintf(error, "DAC 拨码映射第 %u 行请填「K0～K7,波形,整轮毫秒」，例如「K0,方波,1000」。", row);
            *problem = error;
            return 0;
        }
        bit = (unsigned)(line[1] - '0');
        if (used & (1u << bit)) {
            sprintf(error, "DAC 拨码映射第 %u 行重复使用了 K%u，每个拨码只能选一种波形。", row, bit);
            *problem = error;
            return 0;
        }
        reload = dac_background_sample_count(ms, (unsigned)wave);
        if (reload < 1 || reload > 65536UL) {
            sprintf(error, "DAC 拨码映射第 %u 行的单点初值超出 8254 范围，请调整整轮毫秒数。", row);
            *problem = error;
            return 0;
        }
        used |= 1u << bit;
        rounds[count].bit = bit;
        rounds[count].round.wave = (unsigned)wave;
        rounds[count].round.ms = ms;
        rounds[count++].round.reload = (unsigned)(reload & 65535UL);
    }
    if (!count) *problem = "DAC 拨码映射至少添加一项，例如「K0,方波,1000」。";
    return (int)count;
}

static int dac_switch_route(PartOutput *out, const PartsProfile *profile, unsigned mask)
{
    const PartChoice *item = &profile->item[PART_DAC];
    const PartChoice *adc = &profile->item[PART_ADC];
    int use_pc = item->value[6], mir = item->value[7] ? 6 : 7;
    unsigned modules = asm_expand(out->cfg.mask);

    if (use_pc) {
        if ((mask & 0x0Fu) && (modules & (1u << M_KEY))) {
            out->error = "DAC 拨码与矩阵键盘不能共用 PC0～PC3。请选 K4～K7 或调整部件接线。";
            return 0;
        }
        if ((mask & 0x10u) && adc->mode == PART_ADC_QUERY_PC4) {
            out->error = "DAC 拨码 K4 与 ADC EOC 同占 PC4，请改用其他拨码位或输入口。";
            return 0;
        }
        if (mask & 0x0Fu) parts_direction(out, PART_PCL, PART_INPUT);
        if (mask & 0xF0u) parts_direction(out, PART_PCH, PART_INPUT);
    } else {
        if ((mask & 0x80u) && (adc->mode == 2 || (modules & (1u << M_ADC_POLL)))) {
            out->error = "DAC 拨码 K7 与 ADC EOC 同占 PA7，请改用其他拨码位或输入口。";
            return 0;
        }
        parts_direction(out, PART_PA, PART_INPUT);
    }
    parts_route(out, PART_ROUTE_KK1, mir);
    out->dac_once_irq = mir;
    return !out->error;
}

static void dac_emit_switch_map(PartOutput *out, const PartChoice *item,
                                const DacSwitchRound *rounds, int count, unsigned mask)
{
    int i, use_pc = item->value[6];
    parts_put(out, PART_DATA,
        "DAC_BACKGROUND_RELOAD DW 0 ; 当前波形的单点计数初值\n"
        "DAC_SWITCH_PENDING DW 0FFFFH ; 当前锁存映射项的字节偏移，FFFFH 表示没有请求\n"
        "DAC_SWITCH_MASK EQU 0%02XH ; 只读取映射中使用的拨码位\n"
        "DAC_SWITCH_BYTES EQU %d\n"
        "; 每项依次为拨码位掩码、波形表字节偏移、单点计数初值。\n"
        "DAC_SWITCH_TABLE LABEL WORD\n", mask, count * 6);
    for (i = 0; i < count; ++i)
        parts_put(out, PART_DATA, "    DW 0%02XH,%u,%u ; K%u → %s，整轮目标 %u ms\n",
            1u << rounds[i].bit, rounds[i].round.wave * 2u, rounds[i].round.reload,
            rounds[i].bit, parts_dac_wave_name(rounds[i].round.wave), rounds[i].round.ms);

    parts_put(out, PART_MAIN, "    CALL DAC_SWITCH_PUMP ; 有 KK1 请求才启动所选波形\n");
    parts_put(out, PART_PROC,
        "\n; KK1 的中断入口仅锁存映射项，不等待、不改变 DAC 输出。\n"
        "PART_DAC_ONCE_IRQ:\n"
        "    CMP DAC_BUSY,0\n"
        "    JNE DAC_SWITCH_IRQ_RETURN\n"
        "    CMP DAC_SWITCH_PENDING,0FFFFH\n"
        "    JNE DAC_SWITCH_IRQ_RETURN ; 已锁存的请求与播放中的按键都不排队\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH DX\n"
        "    MOV DX,%s\n"
        "    IN AL,DX\n"
        "%s"
        "    AND AL,DAC_SWITCH_MASK\n"
        "    XOR AH,AH\n"
        "    XOR BX,BX\n"
        "DAC_SWITCH_MATCH:\n"
        "    CMP AX,DAC_SWITCH_TABLE[BX]\n"
        "    JE DAC_SWITCH_LATCH\n"
        "    ADD BX,6\n"
        "    CMP BX,DAC_SWITCH_BYTES\n"
        "    JB DAC_SWITCH_MATCH\n"
        "    JMP SHORT DAC_SWITCH_IRQ_RESTORE ; 未拨中或同时拨中多个，不触发\n"
        "DAC_SWITCH_LATCH:\n"
        "    MOV DAC_SWITCH_PENDING,BX ; 播放途中改拨码只影响下一次触发\n"
        "DAC_SWITCH_IRQ_RESTORE:\n"
        "    POP DX\n"
        "    POP BX\n"
        "    POP AX\n"
        "DAC_SWITCH_IRQ_RETURN:\n"
        "    RET\n\n"
        "; 读取锁存的周期和波形，送出首点后立即回到 MAIN。\n"
        "DAC_SWITCH_PUMP:\n"
        "    PUSHF\n"
        "    CMP DAC_BUSY,0\n"
        "    JNE DAC_SWITCH_RETURN\n"
        "    CMP DAC_SWITCH_PENDING,0FFFFH\n"
        "    JE DAC_SWITCH_RETURN\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV BX,DAC_SWITCH_PENDING\n"
        "    MOV AX,DAC_SWITCH_TABLE[BX+4]\n"
        "    MOV DAC_BACKGROUND_RELOAD,AX\n"
        "    MOV BX,DAC_SWITCH_TABLE[BX+2]\n"
        "    CALL DAC_BACKGROUND_START_ROUND\n"
        "    MOV DAC_SWITCH_PENDING,0FFFFH ; DAC_BUSY 已置 1，可清掉锁存请求\n"
        "    POP BX\n"
        "    POP AX\n"
        "DAC_SWITCH_RETURN:\n"
        "    POPF\n"
        "    RET\n",
        use_pc ? "PPI_PC" : "PPI_PA",
        item->value[9] ? "    NOT AL ; 拨码低有效，转换为逻辑高有效\n" : "");
    parts_put(out, PART_WIRE,
        "KK1+ -> MIR%d，按下时读取拨码。已配置的拨码只有一路%s才播放，忙时再次按下忽略。\n",
        out->dac_once_irq, item->value[9] ? "为低" : "为高");
    for (i = 0; i < count; ++i)
        parts_put(out, PART_WIRE, "  K%u -> %s%u，%s，整轮目标 %u ms。\n",
            rounds[i].bit, use_pc ? "PC" : "PA", rounds[i].bit,
            parts_dac_wave_name(rounds[i].round.wave), rounds[i].round.ms);
}
