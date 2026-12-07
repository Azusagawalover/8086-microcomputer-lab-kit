/* Keep a starter's editable sections while sharing its hardware at generation time. */
enum {
    OVERLAY_SWITCH_LED, OVERLAY_IRQ_LED, OVERLAY_PIT_LED, OVERLAY_DISPLAY,
    OVERLAY_KEY_DISPLAY, OVERLAY_COUNTDOWN, OVERLAY_COUNTUP,
    OVERLAY_ADC_DELAY_LED, OVERLAY_ADC_POLL_LED, OVERLAY_ADC_IRQ_LED,
    OVERLAY_DAC_WAVES, OVERLAY_SRAM_WORD, OVERLAY_ADC_DISPLAY
};

static int preset_overlay_index(const AsmConfig *cfg)
{
    int i;
    if (!cfg->name) return -1;
    for (i = 0; i < (int)(sizeof(asm_presets) / sizeof(asm_presets[0])); ++i)
        if (!strcmp(cfg->name, asm_presets[i].id)) return i;
    return -1;
}

static const char *preset_overlay_match(const char *text, const char *original, const char *end)
{
    if (!text) text = "";
    while (original < end) {
        if (text[0] == '\r' && text[1] == '\n') ++text;
        if (original[0] == '\r' && original[1] == '\n') ++original;
        if (*text++ != *original++) return NULL;
    }
    return text;
}

static int preset_overlay_stock(const char *text, const char *original)
{
    const char *remainder;
    if (!original) original = "";
    remainder = preset_overlay_match(text, original, original + strlen(original));
    return remainder && !*remainder;
}

static int preset_overlay_timer(int id)
{
    return id == OVERLAY_PIT_LED || id == OVERLAY_COUNTDOWN || id == OVERLAY_COUNTUP;
}

static int preset_overlay_adc(int id)
{
    return id == OVERLAY_ADC_DELAY_LED || id == OVERLAY_ADC_POLL_LED ||
           id == OVERLAY_ADC_IRQ_LED || id == OVERLAY_ADC_DISPLAY;
}

static int preset_overlay_redirect(PartOutput *out, const char *target, const char *replacement);

static void preset_overlay_pit_poll(PartOutput *out)
{
    out->preset_pit_events = 1;
    parts_put(out, PART_DATA, "PART_PIT_EVENTS DB 0\nPART_PIT_TOTAL DW 0\n");
    parts_put(out, PART_MAIN, "    CALL PART_PIT_POLL\n");
    parts_put(out, PART_PROC,
        "\n; 起始例程与新增部件共用本轮 OUT0 事件。\n"
        "; PIC_TAKE6 读取并清空待处理计数。本轮的部件统一读取 PART_PIT_EVENTS。\n"
        "PART_PIT_POLL:\n    PUSH AX\n    CALL PIC_TAKE6\n"
        "    MOV PART_PIT_EVENTS,AL\n    XOR AH,AH\n"
        "    ; AH 清零后，AX 就是本轮事件的无符号字数值，加入累计总数。\n"
        "    ADD PART_PIT_TOTAL,AX\n    POP AX\n    RET\n");
}

static void preset_overlay_prepare(PartOutput *out, const PartsProfile *profile)
{
    const int id = preset_overlay_index(&out->cfg);
    const PartChoice *timer = &profile->item[PART_PIT];
    const PartChoice *led = &profile->item[PART_LED];
    const int key_mode = profile->item[PART_KEY].mode;
    const AsmConfig *stock;
    int replace;
    if (out->error || id < 0) return;
    stock = &asm_presets[id].cfg;
    if (preset_overlay_timer(id)) {
        if (timer->mode && timer->mode != 7 && timer->value[0] == 0) {
            out->error = "当前起始例程已使用 8254 通道 0。请为新增定时功能选通道 1 或 2。";
            return;
        }
        out->claimed_channels |= 1u;
        out->reserved_mir |= 1u;
        if (!timer->mode && !out->wire.pit_irq) out->wire.pit_irq = 6;
    }
    replace = ((id == OVERLAY_SWITCH_LED || id == OVERLAY_IRQ_LED || id == OVERLAY_PIT_LED) &&
               led->mode && led->value[0] == 0) ||
              ((id == OVERLAY_DISPLAY || id == OVERLAY_KEY_DISPLAY) &&
               profile->item[PART_SEG].mode) ||
              (id == OVERLAY_KEY_DISPLAY && (key_mode == 5 || key_mode == 6)) ||
              (id == OVERLAY_DAC_WAVES && profile->item[PART_DAC].mode) ||
              (id == OVERLAY_SRAM_WORD && profile->item[PART_SRAM].mode) ||
              (preset_overlay_adc(id) && profile->item[PART_ADC].mode);
    replace = replace && preset_overlay_stock(out->cfg.main, stock->main);
    if (id == OVERLAY_PIT_LED && !timer->mode &&
        (replace || preset_overlay_redirect(out, "PIC_TAKE6", "MOV AL,PART_PIT_EVENTS")))
        preset_overlay_pit_poll(out);
    if (!replace) {
        out->preset_raw_kk1 = id == OVERLAY_IRQ_LED || id == OVERLAY_DAC_WAVES;
        return;
    }

    /* A selected work mode supersedes the matching stock behavior in the
       generated copy. The editor still owns the original text. */
    out->preset_main[0] = 0;
    out->cfg.main = out->preset_main;
    if (id == OVERLAY_PIT_LED) {
        const char *timer_start = strstr(stock->init, "    MOV AX,4800H");
        const char *timer_init = timer_start ?
            preset_overlay_match(out->cfg.init, stock->init, timer_start) : NULL;
        if (timer_init) out->cfg.init = timer_init;
    } else if (preset_overlay_stock(out->cfg.init, stock->init)) {
        out->preset_init[0] = 0;
        out->cfg.init = out->preset_init;
    }
}

static int preset_overlay_token(const char *at, const char *end, const char *word)
{
    while (at < end && *word) {
        if (toupper((unsigned char)*at++) != *word++) return 0;
    }
    return at == end && !*word;
}

static const char *preset_overlay_call_end(const char *at, const char *end, const char *target)
{
    const char *start = at, *operand_end;
    while (at < end && *at != ' ' && *at != '\t') ++at;
    if (!preset_overlay_token(start, at, "CALL")) return NULL;
    while (at < end && (*at == ' ' || *at == '\t')) ++at;
    start = at;
    while (at < end && *at != ' ' && *at != '\t' &&
           *at != ';' && *at != '\r') ++at;
    if (!preset_overlay_token(start, at, target)) return NULL;
    operand_end = at;
    while (at < end && (*at == ' ' || *at == '\t' || *at == '\r')) ++at;
    return at == end || *at == ';' ? operand_end : NULL;
}

/* The stock consumers each have a single input call. Recognize that
   instruction on its own line so comments and similar names stay intact. */
static int preset_overlay_redirect(PartOutput *out, const char *target, const char *replacement)
{
    const char *original = out->cfg.main;
    const char *line, *next, *instruction, *label_end, *operand_end;
    size_t before, after, repl;
    if (!original || original == out->preset_main) return 0;
    for (line = original; *line; line = *next ? next + 1 : next) {
        next = strchr(line, '\n');
        if (!next) next = line + strlen(line);
        instruction = line;
        while (instruction < next && (*instruction == ' ' || *instruction == '\t')) ++instruction;
        label_end = instruction;
        while (label_end < next && (isalnum((unsigned char)*label_end) ||
               *label_end == '_' || *label_end == '@')) ++label_end;
        if (label_end > instruction && label_end < next && *label_end == ':') {
            instruction = label_end + 1;
            while (instruction < next && (*instruction == ' ' || *instruction == '\t')) ++instruction;
        }
        operand_end = preset_overlay_call_end(instruction, next, target);
        if (!operand_end) continue;
        before = (size_t)(instruction - original);
        after = strlen(operand_end);
        repl = strlen(replacement);
        if (before + repl + after >= sizeof(out->preset_main)) {
            out->error = "起始例程的主循环过长，无法合并事件读取。";
            return 0;
        }
        memcpy(out->preset_main, original, before);
        memcpy(out->preset_main + before, replacement, repl);
        memcpy(out->preset_main + before + repl, operand_end, after + 1);
        out->cfg.main = out->preset_main;
        return 1;
    }
    return 0;
}

static void preset_overlay_finish_timer(PartOutput *out, const PartChoice *timer)
{
    int adc_on_six = (out->cfg.mask & (1u << M_ADC)) && out->wire.adc_irq == 6;
    if (out->wire.kk1_irq == 6 || out->wire.kk2_irq == 6 || adc_on_six ||
        (timer->mode && out->wire.pit_irq == 6)) {
        out->error = "起始例程的 OUT0 接 MIR6，请为新增信号改用 MIR7 或状态查询。";
        return;
    }
    if (!timer->mode && out->wire.pit_irq == 7) {
        out->error = "当前起始例程在主循环读取 MIR6，请将 OUT0 接回 MIR6。";
        return;
    }
    if (out->wire.pit_irq == 7 && out->job_count) {
        out->error = "起始例程占用 MIR6，新增定时器占用 MIR7。公共节拍需要一条空闲中断线。";
        return;
    }
    /* Preserve the stock route for allocation and the generic wiring when the
       new timer does not use an interrupt. Its extra wiring is emitted separately. */
    if (!out->wire.pit_irq) out->wire.pit_irq = 6;
    out->cfg.irq |= 1u;
    if (timer->mode || out->job_count)
        parts_put(out, PART_WIRE, "起始例程保留 8254 通道 0。系统 18.432 kHz → CLK0，GATE0 保持高，OUT0 → MIR6。\n");
}

static void preset_overlay_adc_sink(PartOutput *out, const PartsProfile *profile, int id)
{
    const PartChoice *adc = &profile->item[PART_ADC];
    const PartChoice *led = &profile->item[PART_LED];
    const int key_mode = profile->item[PART_KEY].mode;
    if (adc->value[8] || profile->item[PART_SEG].mode || key_mode == 5 || key_mode == 6)
        return;
    if (id == OVERLAY_ADC_DISPLAY) {
        parts_put(out, PART_MAIN,
            "    CMP PART_ADC_NEW,0\n    JE PRESET_ADC_REFRESH\n"
            "    MOV AL,PART_ADC_VALUE\n    CALL SEG_SHOW_U8\n"
            "PRESET_ADC_REFRESH:\n    CALL SEG_REFRESH\n");
    } else if (!(out->cfg.mask & (1u << M_SEG)) &&
               (!(out->cfg.mask & (1u << M_KEY)) || parts_keys_active(profile)) &&
               !(led->mode && led->value[0] == 0)) {
        parts_direction(out, PART_PB, PART_OUTPUT);
        parts_put(out, PART_MAIN,
            "    CMP PART_ADC_NEW,0\n    JE PRESET_ADC_LAMP_DONE\n"
            "    MOV AL,PART_ADC_VALUE\n    CALL PPI_WRITE_PB\n"
            "PRESET_ADC_LAMP_DONE:\n");
        parts_put(out, PART_WIRE,
            "沿用起始例程的显示目的地，8255 PB0～PB7 → 数据灯 D0～D7。\n");
    }
}

static void preset_overlay_finish(PartOutput *out, const PartsProfile *profile)
{
    const int id = preset_overlay_index(&out->cfg);
    if (out->error || id < 0) return;
    if (preset_overlay_timer(id) && (out->claimed_channels & 1u)) {
        preset_overlay_finish_timer(out, &profile->item[PART_PIT]);
        if (out->error) return;
    }
    if (preset_overlay_adc(id) && out->cfg.main == out->preset_main && out->init_adc) {
        preset_overlay_adc_sink(out, profile, id);
        return;
    }
    if (out->preset_raw_kk1 && strstr(out->zone[PART_PROC], "MOV PART_KK1_RAW_EVENTS,AL"))
        preset_overlay_redirect(out, "PIC_TAKE7", "MOV AL,PART_KK1_RAW_EVENTS");

    if ((id == OVERLAY_KEY_DISPLAY || id == OVERLAY_COUNTDOWN || id == OVERLAY_COUNTUP) &&
        strstr(out->zone[PART_DATA], "PART_KEY_EVENT DB")) {
        if (parts_keys_active(profile)) {
            if (preset_overlay_redirect(out, "KEY_READ", "CALL PRESET_KEY_EVENT"))
                parts_put(out, PART_PROC,
                    "; 给起始例程提供本轮键值。事件已由按键动作接管时，返回 FFH，原例程按无新键处理。\n"
                    "\nPRESET_KEY_EVENT:\n    MOV AL,0FFH\n"
                    "    CMP PART_KEY_SKIP_DEFAULT,0\n    JNE PRESET_KEY_EVENT_DONE\n"
                    "    MOV AL,PART_KEY_EVENT\nPRESET_KEY_EVENT_DONE:\n    RET\n");
        } else {
            preset_overlay_redirect(out, "KEY_READ", "MOV AL,PART_KEY_EVENT");
        }
    }
}
