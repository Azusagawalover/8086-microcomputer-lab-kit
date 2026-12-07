/* The polling player owns one independent one-shot timer and advances at most
 * one sample per MAIN pass. It has no PIC route or blocking delay. */

enum { DAC_SEQUENCE_BASE_WAVES = 4 };

static const struct {
    const char *name, *short_name, *english;
    unsigned samples;
} dac_sequence_waves[] = {
    {"锯齿波", NULL, "saw", 256u},
    {"方波", NULL, "square", 2u},
    {"三角波", NULL, "triangle", 512u},
    {"阶梯波", NULL, "stairs", 6u},
    {"半波整流（正弦）", "半波", "half-wave", 64u},
    {"25% 占空比方波", "25%方波", "duty25", 100u},
    {"梯形波", NULL, "trapezoid", 100u},
    {"不对称三角波", "不对称三角", "asym-triangle", 300u},
};

const char *parts_dac_wave_name(unsigned wave)
{
    return wave < sizeof(dac_sequence_waves) / sizeof(dac_sequence_waves[0]) ?
        dac_sequence_waves[wave].name : "";
}

const char *parts_dac_wave_token(unsigned wave)
{
    if (wave < sizeof(dac_sequence_waves) / sizeof(dac_sequence_waves[0]) &&
        dac_sequence_waves[wave].short_name)
        return dac_sequence_waves[wave].short_name;
    return parts_dac_wave_name(wave);
}

static unsigned long dac_background_sample_count(unsigned ms, unsigned wave)
{
    unsigned samples = dac_sequence_waves[wave].samples;
    return (parts_counts_ms(ms) + samples / 2u) / samples;
}

static int dac_sequence_token(const char *start, const char *end, const char *name)
{
    size_t len = strlen(name), i;
    if ((size_t)(end - start) != len) return 0;
    for (i = 0; i < len; ++i)
        if (tolower((unsigned char)start[i]) != tolower((unsigned char)name[i])) return 0;
    return 1;
}

static int dac_sequence_wave(const char *start, const char *end)
{
    unsigned i;
    while (start < end && isspace((unsigned char)end[-1])) --end;
    for (i = 0; i < sizeof(dac_sequence_waves) / sizeof(dac_sequence_waves[0]); ++i)
        if ((end - start == 1 && *start == '0' + (int)i) ||
            dac_sequence_token(start, end, dac_sequence_waves[i].name) ||
            (dac_sequence_waves[i].short_name &&
             dac_sequence_token(start, end, dac_sequence_waves[i].short_name)) ||
            dac_sequence_token(start, end, dac_sequence_waves[i].english)) return (int)i;
    return -1;
}

static int dac_sequence_decimal(const char *start, const char *end, unsigned limit, unsigned *value)
{
    unsigned number = 0;
    while (start < end && isspace((unsigned char)*start)) ++start;
    while (start < end && isspace((unsigned char)end[-1])) --end;
    if (start == end) return 0;
    while (start < end) {
        if (*start < '0' || *start > '9') return 0;
        number = number * 10u + (unsigned)(*start++ - '0');
        if (number > limit) return 0;
    }
    *value = number;
    return 1;
}

int parts_dac_parse_playlist(const char *text, DacSequenceRound *rounds, const char **problem)
{
    static char error[190];
    static const char wide_comma[] = "，";
    const char *line, *end, *comma;
    unsigned width, ms, number = 0;
    int count = 0, wave;
    unsigned long reload;

    *problem = NULL;
    while (*text) {
        ++number;
        line = text;
        while (*text && *text != '\r' && *text != '\n') ++text;
        end = text;
        if (*text == '\r') ++text;
        if (*text == '\n') ++text;
        while (line < end && isspace((unsigned char)*line)) ++line;
        if (line == end) continue;
        if (count == PART_DAC_PLAYLIST_LIMIT) {
            *problem = "DAC 播放清单最多 64 轮。每行写一轮。";
            return 0;
        }
        for (comma = line; comma < end; ++comma) {
            if (*comma == ',') break;
            if ((size_t)(end - comma) >= sizeof(wide_comma) - 1 &&
                !memcmp(comma, wide_comma, sizeof(wide_comma) - 1)) break;
        }
        width = comma == end ? 0u : *comma == ',' ? 1u : (unsigned)sizeof(wide_comma) - 1;
        wave = dac_sequence_wave(line, comma);
        if (!width || wave < 0 || !dac_sequence_decimal(comma + width, end, 600000u, &ms) || !ms) {
            sprintf(error, "DAC 播放清单第 %u 行请填写「波形,整轮毫秒」，例如「方波,1000」。", number);
            *problem = error;
            return 0;
        }
        reload = dac_background_sample_count(ms, (unsigned)wave);
        if (reload < 1 || reload > 65536UL) {
            sprintf(error, "DAC 播放清单第 %u 行的单点初值超出 8254 范围，请调整整轮毫秒数。", number);
            *problem = error;
            return 0;
        }
        rounds[count].wave = (unsigned)wave;
        rounds[count].ms = ms;
        rounds[count++].reload = (unsigned)(reload & 65535UL);
    }
    if (!count) *problem = "DAC 播放清单至少填写一轮，例如「方波,1000」。";
    return count;
}

static int dac_background_reserve_timer(PartOutput *out, int selection)
{
    static const int preference[] = {1, 2, 0};
    static const int modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    unsigned mask = asm_expand(out->cfg.mask);
    unsigned io_used = 0;
    int channel = selection - 1, i, preferred;
    const char *init = out->cfg.init;
    const char *main = out->cfg.main;

    if (!out->timer_profile && (mask & (1u << M_PIT)) &&
        ((out->claimed_channels & 1u) || out->wire.pit_irq ||
         (init && (strstr(init, "PIT_MODE") || strstr(init, "PIT_CNT0"))) ||
         (main && (strstr(main, "PIT_MODE") || strstr(main, "PIT_CNT0") || strstr(main, "PIT_OUT0"))))) {
        /* A starter or hand-written raw CNT0 remains on its original wiring. */
        out->claimed_channels |= 1u;
        out->raw_pit_wiring = 1;
    }
    if (selection == 0) {
        for (i = 0; i < 3; ++i) {
            if (out->claimed_channels & (1u << preference[i])) continue;
            channel = preference[i];
            break;
        }
    }
    if (channel < 0 || (out->claimed_channels & (1u << channel))) {
        out->error = "DAC 后台播放需要一个独立的 8254 通道。请选「自动」或改用空闲通道。";
        return -1;
    }
    if (!(mask & (1u << M_PIT))) {
        /* Any prior CNT0 route applied to a disabled device. This mode only polls. */
        out->wire.pit_irq = 0;
        out->wire.pit_clock = 0;
        for (i = 0; i < 4; ++i)
            if ((mask & (1u << modules[i])) && out->cfg.io[i] >= 0 && out->cfg.io[i] < 4)
                io_used |= 1u << out->cfg.io[i];
        preferred = out->cfg.io[1];
        if (preferred < 0 || preferred > 3 || (io_used & (1u << preferred))) {
            for (preferred = 0; preferred < 4 && (io_used & (1u << preferred)); ++preferred) {}
            if (preferred == 4) {
                out->error = "DAC 后台播放需要一个空闲的 IOY 给 8254。";
                return -1;
            }
            out->cfg.io[1] = preferred;
        }
    }
    parts_claim_channel(out, channel);
    out->timer_profile = 1;
    return channel;
}

static void dac_background_assembly(PartOutput *out, int channel, int sequence, unsigned repeats,
                                    int mapped)
{
    int per_round_reload = sequence || mapped;
    const char *start_round = per_round_reload ?
        "    PUSH AX\n"
        "    MOV AX,DAC_BACKGROUND_COUNTS_INIT[BX]\n"
        "    MOV DAC_BACKGROUND_RELOAD,AX\n"
        "    POP AX\n"
        "    CALL DAC_BACKGROUND_START_ROUND\n"
        "    JMP SHORT DAC_START_RETURN\n"
        "; BX 为波形编号乘 2。每轮都重置点号和样点发生器。\n"
        "DAC_BACKGROUND_START_ROUND:\n" : "";
    const char *advance_sequence = sequence ?
        "    CMP DAC_SEQUENCE_ACTIVE,0\n"
        "    JE DAC_BACKGROUND_DONE\n"
        "    ; DW 波形表偏移,单点初值。每行 4 字节，末点计满后直接换轮。\n"
        "    ADD DAC_SEQUENCE_OFFSET,4\n"
        "    CMP DAC_SEQUENCE_OFFSET,DAC_SEQUENCE_BYTES\n" : "";
    const char *wrap_sequence = "";
    const char *next_round = sequence ?
        "    CALL DAC_SEQUENCE_START_ROUND\n"
        "    JMP SHORT DAC_BACKGROUND_RESTORE\n"
        "DAC_BACKGROUND_DONE:\n" : "";
    if (sequence) {
        if (repeats == 1) {
            wrap_sequence = "    JAE DAC_BACKGROUND_DONE\n";
        } else if (repeats > 1) {
            wrap_sequence =
                "    JB DAC_SEQUENCE_NEXT\n"
                "    DEC DAC_SEQUENCE_REMAIN ; 清单末行播完才扣减整表次数\n"
                "    JZ DAC_BACKGROUND_DONE\n"
                "    MOV DAC_SEQUENCE_OFFSET,0\n"
                "DAC_SEQUENCE_NEXT:\n";
        } else {
            wrap_sequence =
                "    JB DAC_SEQUENCE_NEXT\n"
                "    MOV DAC_SEQUENCE_OFFSET,0 ; 连续循环，直接返回清单首行\n"
                "DAC_SEQUENCE_NEXT:\n";
        }
    }
    parts_put(out, PART_PROC,
        "\n; ===== %s =====\n"
        "; 从 MAIN 启动，送出第一个点后立即返回。四个入口保持寄存器与标志。\n"
        "DAC_START_SAW:\n"
        "    PUSH AX\n"
        "    MOV AL,0\n"
        "    JMP DAC_START_NUMBER\n"
        "DAC_START_SQUARE:\n"
        "    PUSH AX\n"
        "    MOV AL,1\n"
        "    JMP DAC_START_NUMBER\n"
        "DAC_START_TRIANGLE:\n"
        "    PUSH AX\n"
        "    MOV AL,2\n"
        "    JMP DAC_START_NUMBER\n"
        "DAC_START_STAIRS:\n"
        "    PUSH AX\n"
        "    MOV AL,3\n"
        "DAC_START_NUMBER:\n"
        "    CALL DAC_START_WAVE\n"
        "    POP AX\n"
        "    RET\n\n"
        "; AL 是波形号，0 锯齿、1 方波、2 三角、3 阶梯。忙时忽略新请求。\n"
        "DAC_START_WAVE:\n"
        "    PUSHF\n"
        "    PUSH BX\n"
        "%s"
        "    CMP AL,3\n"
        "    JA DAC_START_RETURN\n"
        "    CMP DAC_BUSY,0\n"
        "    JNE DAC_START_RETURN\n"
        "    XOR BX,BX\n"
        "    MOV BL,AL\n"
        "    SHL BX,1 ; DW 表的字节偏移\n"
        "%s"
        "    MOV DAC_BACKGROUND_SLOT,BX\n"
        "    MOV DAC_BACKGROUND_INDEX,0\n"
        "    MOV DAC_SAW_VALUE,0\n"
        "    MOV DAC_SQUARE_VALUE,0FFH\n"
        "    MOV DAC_TRI_VALUE,0\n"
        "    MOV DAC_TRI_DOWN,0\n"
        "    MOV DAC_STAIR_INDEX,0\n"
        "    MOV DAC_BUSY,1\n"
        "    %s DAC_BACKGROUND_POINT\n"
        "DAC_START_RETURN:\n"
        "    POP BX\n"
        "    POPF\n"
        "    RET\n\n"
        "; 手动停止时回到空闲输出码。随后仍可启动新一轮。\n"
        "DAC_STOP:\n"
        "    PUSHF\n"
        "    CMP DAC_BUSY,0\n"
        "    JE DAC_STOP_RETURN\n"
        "    PUSH AX\n"
        "    MOV AL,DAC_BACKGROUND_IDLE\n"
        "    CALL DAC_WRITE\n"
        "    MOV DAC_BUSY,0\n"
        "%s%s"
        "    POP AX\n"
        "DAC_STOP_RETURN:\n"
        "    POPF\n"
        "    RET\n\n"
        "; MAIN 每轮查询一次，OUT 已高且初值已装入时才前进。\n"
        "; 自然播完时 DAC_DONE_NEW 在当前 MAIN 轮为 1，下一轮清零。\n"
        "DAC_BACKGROUND_PUMP:\n"
        "    MOV DAC_DONE_NEW,0\n"
        "    PUSHF\n"
        "    CMP DAC_BUSY,0\n"
        "    JE DAC_BACKGROUND_RETURN\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    CALL DAC_BACKGROUND_READ\n"
        "    AND AL,0C0H ; D7 是 OUT，D6 表示初值尚未装入\n"
        "    CMP AL,80H\n"
        "    JNE DAC_BACKGROUND_RESTORE\n"
        "    MOV BX,DAC_BACKGROUND_SLOT\n"
        "    INC DAC_BACKGROUND_INDEX\n"
        "    MOV AX,DAC_BACKGROUND_COUNTS[BX]\n"
        "    CMP DAC_BACKGROUND_INDEX,AX\n"
        "    JB DAC_BACKGROUND_NEXT\n"
        "%s%s%s"
        "    ; 末点计满后才回空闲电平并发布完成事件。\n"
        "    CALL DAC_STOP\n"
        "    MOV DAC_DONE_NEW,1\n"
        "    JMP SHORT DAC_BACKGROUND_RESTORE\n"
        "DAC_BACKGROUND_NEXT:\n"
        "    CALL DAC_BACKGROUND_POINT\n"
        "DAC_BACKGROUND_RESTORE:\n"
        "    POP BX\n"
        "    POP AX\n"
        "DAC_BACKGROUND_RETURN:\n"
        "    POPF\n"
        "    RET\n\n"
        "; BX 选择样点过程与计数表项。先输出样点，然后装入一次停留时间。\n"
        "DAC_BACKGROUND_POINT:\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    CALL WORD PTR DAC_BACKGROUND_POINTS[BX]\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+%d\n"
        "    MOV AX,%s\n"
        "    OUT DX,AL ; 8254 规定先写低字节\n"
        "    MOV AL,AH\n"
        "    OUT DX,AL\n"
        "    POPF\n"
        "    POP DX\n"
        "    POP AX\n"
        "    RET\n\n"
        "; 状态读回命令只锁存所选通道状态，读其计数器端口取出 AL。\n"
        "DAC_BACKGROUND_READ:\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+%d\n"
        "    IN AL,DX\n"
        "    POPF\n"
        "    POP DX\n"
        "    RET\n\n"
        "; 三角波共 512 点，两端各多停一个样点，与整周期 CALL 的波形一致。\n"
        "DAC_BACKGROUND_TRIANGLE:\n"
        "    CMP DAC_BACKGROUND_INDEX,256\n"
        "    JE DAC_BACKGROUND_TOP\n"
        "    CMP DAC_BACKGROUND_INDEX,511\n"
        "    JE DAC_BACKGROUND_BOTTOM\n"
        "    JMP DAC_TRIANGLE_STEP\n"
        "DAC_BACKGROUND_TOP:\n"
        "    MOV AL,0FFH\n"
        "    JMP DAC_WRITE\n"
        "DAC_BACKGROUND_BOTTOM:\n"
        "    XOR AL,AL\n"
        "    JMP DAC_WRITE\n",
        mapped ? "DAC 拨码选波／KK1 单周期播放" : "四种 DAC 整周期后台播放",
        mapped ? "    CLI ; 保持锁存的 KK1 请求优先于手动启动\n"
                 "    CMP DAC_SWITCH_PENDING,0FFFFH\n"
                 "    JNE DAC_START_RETURN\n" : "",
        start_round, per_round_reload ? "JMP" : "CALL",
        sequence ? "    MOV DAC_SEQUENCE_ACTIVE,0\n" : "",
        sequence && repeats > 1 ? "    MOV DAC_SEQUENCE_REMAIN,0\n" : "",
        advance_sequence, wrap_sequence, next_round,
        0x30 | (channel << 6), 2 * channel,
        per_round_reload ? "DAC_BACKGROUND_RELOAD" : "DAC_BACKGROUND_COUNTS_INIT[BX]",
        0xE0 | (2 << channel), 2 * channel);
}

static void dac_emit_sequence(PartOutput *out, const DacSequenceRound *rounds, int count,
                              unsigned repeats)
{
    int i;
    if (repeats > 1)
        parts_put(out, PART_DATA,
            "DAC_SEQUENCE_REPEATS EQU %u ; 启动一次清单时完整播放的次数\n"
            "DAC_SEQUENCE_REMAIN DW 0 ; 包括当前播放在内还剩多少次\n", repeats);
    parts_put(out, PART_DATA,
        "DAC_BACKGROUND_RELOAD DW 0 ; 当前轮次的单点计数初值\n"
        "DAC_SEQUENCE_ACTIVE DB 0 ; 1 表示正在依次播放整张清单\n"
        "DAC_SEQUENCE_OFFSET DW 0 ; 当前行在清单中的字节偏移\n"
        "DAC_SEQUENCE_BYTES EQU %d\n"
        "DAC_SEQUENCE_TABLE LABEL WORD\n", count * 4);
    for (i = 0; i < count; ++i)
        parts_put(out, PART_DATA, "    DW %u,%u ; %s，整轮目标 %u ms\n",
            rounds[i].wave * 2u, rounds[i].reload, parts_dac_wave_name(rounds[i].wave), rounds[i].ms);
    parts_put(out, PART_PROC,
        "\n; 在 MAIN 启动清单，空闲时从第 1 轮开始。忙时忽略，保留寄存器及标志。\n"
        "DAC_START_SEQUENCE:\n"
        "    PUSHF\n"
        "    CMP DAC_BUSY,0\n"
        "    JNE DAC_SEQUENCE_RETURN\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV DAC_SEQUENCE_ACTIVE,1\n"
        "    MOV DAC_SEQUENCE_OFFSET,0\n"
        "%s"
        "    CALL DAC_SEQUENCE_START_ROUND\n"
        "    POP BX\n"
        "    POP AX\n"
        "DAC_SEQUENCE_RETURN:\n"
        "    POPF\n"
        "    RET\n\n"
        "; 读取当前行的计数初值与波形字节偏移，送出该轮的第一点。\n"
        "DAC_SEQUENCE_START_ROUND:\n"
        "    MOV BX,DAC_SEQUENCE_OFFSET\n"
        "    MOV AX,DAC_SEQUENCE_TABLE[BX+2]\n"
        "    MOV DAC_BACKGROUND_RELOAD,AX\n"
        "    MOV BX,DAC_SEQUENCE_TABLE[BX]\n"
        "    JMP DAC_BACKGROUND_START_ROUND\n",
        repeats > 1 ? "    MOV DAC_SEQUENCE_REMAIN,DAC_SEQUENCE_REPEATS\n" : "");
    parts_put(out, PART_WIRE,
        "DAC 播放清单共 %d 轮，CALL DAC_START_SEQUENCE 从第 1 轮开始，播放期间 MAIN 继续运行。\n", count);
    if (repeats == 1)
        parts_put(out, PART_WIRE, "组内各轮直接衔接，最后一轮完成才回到空闲码并发布完成事件。\n");
    else if (repeats > 1)
        parts_put(out, PART_WIRE,
            "整张清单共播放 %u 次，之间直接衔接。全部播完后回到空闲码并发布一次完成事件。\n", repeats);
    else
        parts_put(out, PART_WIRE,
            "清单末轮播完直接返回首轮。用 CALL DAC_STOP 停止并恢复空闲码，期间无完成事件。\n");
    for (i = 0; i < count; ++i)
        parts_put(out, PART_WIRE, "  第 %d 轮：%s，目标 %u ms。\n",
            i + 1, parts_dac_wave_name(rounds[i].wave), rounds[i].ms);
}

static void dac_emit_sequence_shapes(PartOutput *out, unsigned enabled)
{
    static const PartChoice defaults = {0};
    static const char *const table_names[] = {
        "DAC_SEQUENCE_HALF_WAVE", "DAC_SEQUENCE_DUTY25",
        "DAC_SEQUENCE_TRAPEZOID", "DAC_SEQUENCE_ASYM_TRIANGLE"
    };
    unsigned char samples[510];
    int count;
    unsigned i;
    parts_put(out, PART_DATA, "DAC_BACKGROUND_SAMPLE_TABLES LABEL WORD\n");
    for (i = 0; i < sizeof(table_names) / sizeof(table_names[0]); ++i) {
        if (enabled & (1u << i))
            parts_put(out, PART_DATA, "    DW OFFSET %s\n", table_names[i]);
        else
            parts_put(out, PART_DATA, "    DW 0 ; 当前配置未用此波形\n");
    }
    for (i = 0; i < sizeof(table_names) / sizeof(table_names[0]); ++i) {
        if (!(enabled & (1u << i))) continue;
        switch (i) {
            case 0: count = dac_half_rectified_samples(out, samples, 0, 255); break;
            case 1: count = dac_fill_duty_samples(out, samples, 0, 255, 25); break;
            case 2: count = dac_trapezoid_samples(out, &defaults, samples, 0, 255); break;
            default: count = dac_asymmetric_triangle_samples(out, &defaults, samples, 0, 255); break;
        }
        if (out->error) return;
        if ((unsigned)count != dac_sequence_waves[DAC_SEQUENCE_BASE_WAVES + i].samples) {
            out->error = "DAC 清单的预设样点数与波形表不一致。";
            return;
        }
        byte_table(out, table_names[i], samples, count);
    }
    parts_put(out, PART_PROC,
        "\n; 新增预设波形使用样点表。BX 为波形编号乘 2，前四种由各自的过程输出。\n"
        "DAC_BACKGROUND_TABLE_POINT:\n"
        "    PUSH BX\n"
        "    MOV BX,DAC_BACKGROUND_SAMPLE_TABLES[BX-8] ; 跳过前四种波形的编号\n"
        "    ADD BX,DAC_BACKGROUND_INDEX ; 表内以字节为单位定位当前样点\n"
        "    MOV AL,[BX]\n"
        "    CALL DAC_WRITE\n"
        "    POP BX\n"
        "    RET\n");
}

#include "part_dac_switch_map.inc"

void parts_dac_background(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_DAC];
    const char *period = "1000,1000,1000,1000";
    const char *repeat_text;
    DacSequenceRound rounds[PART_DAC_PLAYLIST_LIMIT];
    DacSwitchRound switch_map[PART_SWITCH_COUNT];
    unsigned hold[4], reloads[4], repeats = 1, extra_shapes = 0;
    unsigned switch_mask = 0;
    unsigned long counts;
    int channel, i, sequence = 0, mapped = 0;
    char extra_counts[32] = "";

    if (out->error) return;
    if (item->mode == PART_DAC_SWITCH_MAP) {
        mapped = parts_dac_parse_switch_map(item->text[0], switch_map, &out->error);
        if (!mapped) return;
        for (i = 0; i < mapped; ++i) {
            switch_mask |= 1u << switch_map[i].bit;
            if (switch_map[i].round.wave >= DAC_SEQUENCE_BASE_WAVES)
                extra_shapes |= 1u << (switch_map[i].round.wave - DAC_SEQUENCE_BASE_WAVES);
        }
        if (!dac_switch_route(out, profile, switch_mask)) return;
    } else if (item->mode == PART_DAC_PLAYLIST) {
        sequence = parts_dac_parse_playlist(item->text[0], rounds, &out->error);
        if (!sequence) return;
        for (i = 0; i < sequence; ++i)
            if (rounds[i].wave >= DAC_SEQUENCE_BASE_WAVES)
                extra_shapes |= 1u << (rounds[i].wave - DAC_SEQUENCE_BASE_WAVES);
        repeat_text = item->text[1];
        while (isspace((unsigned char)*repeat_text)) ++repeat_text;
        if (*repeat_text &&
            !dac_sequence_decimal(repeat_text, repeat_text + strlen(repeat_text), 65535u, &repeats)) {
            out->error = "DAC 清单播放次数请填写 0～65535 的整数。留空为 1，0 为连续循环。";
            return;
        }
    } else if (item->mode == PART_DAC_BACKGROUND) {
        if (item->text[1][0]) period = item->text[1];
    } else {
        return;
    }
    if (parse_values(period, hold, 4, 600000u) != 4) {
        out->error = "请按锯齿波、方波、三角波、阶梯波的顺序填写四个整波周期（毫秒）。";
        return;
    }
    for (i = 0; i < 4; ++i) {
        counts = dac_background_sample_count(hold[i], (unsigned)i);
        if (counts < 1 || counts > 65536UL) {
            out->error = "DAC 后台播放的整波周期换算出的单点初值超出 8254 范围，请调整毫秒数。";
            return;
        }
        reloads[i] = (unsigned)(counts & 65535UL);
    }
    parts_use(out, M_DAC);
    channel = dac_background_reserve_timer(out, item->value[8]);
    if (out->error) return;
    if (extra_shapes)
        sprintf(extra_counts, ",%u,%u,%u,%u", dac_sequence_waves[4].samples,
                dac_sequence_waves[5].samples, dac_sequence_waves[6].samples, dac_sequence_waves[7].samples);

    parts_put(out, PART_DATA,
        "DAC_BACKGROUND_IDLE EQU %d\n"
        "DAC_BUSY DB 0 ; 1 表示正在输出一轮\n"
        "DAC_DONE_NEW DB 0 ; 本轮 MAIN 自然播完一次时为 1\n"
        "DAC_BACKGROUND_SLOT DW 0 ; 波形编号乘 2 后的字表偏移\n"
        "DAC_BACKGROUND_INDEX DW 0 ; 当前点号，从 0 开始\n"
        "DAC_BACKGROUND_COUNTS DW 256,2,512,DAC_STAIR_LEVELS%s\n"
        "DAC_BACKGROUND_COUNTS_INIT DW %u,%u,%u,%u ; 各波形的单点计数初值\n"
        "DAC_BACKGROUND_POINTS DW OFFSET DAC_SAW_STEP,OFFSET DAC_SQUARE_STEP,OFFSET DAC_BACKGROUND_TRIANGLE,OFFSET DAC_STAIR_STEP\n%s",
        item->value[0], extra_counts, reloads[0], reloads[1], reloads[2], reloads[3],
        extra_shapes ?
            "    DW OFFSET DAC_BACKGROUND_TABLE_POINT,OFFSET DAC_BACKGROUND_TABLE_POINT\n"
            "    DW OFFSET DAC_BACKGROUND_TABLE_POINT,OFFSET DAC_BACKGROUND_TABLE_POINT\n" : "");
    parts_put(out, PART_INIT, "    MOV AL,DAC_BACKGROUND_IDLE\n    CALL DAC_WRITE\n");
    parts_put(out, PART_MAIN, "    CALL DAC_BACKGROUND_PUMP ; 只查询并推进一次，随后继续其他任务\n");
    dac_background_assembly(out, channel, sequence, repeats, mapped);
    parts_put(out, PART_WIRE,
        "DAC 后台整周期：系统 18.432 kHz -> 8254 CLK%d，GATE%d 保持高，8254 CS 接 IOY%d。\n"
        "通过 IOR# -> 8254 RD 读回 OUT%d 状态。此定时通道的 OUT%d 无需接 MIR。DAC OUT 接示波器。\n"
        "目标按硬件计数换算。每点还要等到下一轮 MAIN 的查询，实际一轮可能更长。\n"
        "忙时忽略新请求，DAC_STOP 可提前停止。停止或播完后输出空闲值 %d，自然播完发布完成事件。\n",
        channel, channel, out->cfg.io[1], channel, channel, item->value[0]);
    if (mapped) {
        dac_emit_switch_map(out, item, switch_map, mapped, switch_mask);
    } else {
        parts_put(out, PART_WIRE,
            "锯齿、方波、三角、阶梯的整波目标为 %u/%u/%u/%u ms，样点数依次为 256/2/512/6。\n"
            "可在 MAIN 调用 DAC_START_SAW、DAC_START_SQUARE、DAC_START_TRIANGLE 或 DAC_START_STAIRS。\n",
            hold[0], hold[1], hold[2], hold[3]);
    }
    if (sequence) dac_emit_sequence(out, rounds, sequence, repeats);
    if (extra_shapes) dac_emit_sequence_shapes(out, extra_shapes);
}
