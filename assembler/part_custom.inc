static char custom_error[640];

const char *parts_action_choices(void)
{
    return "不执行|PB 输出固定灯码|PB 输出 ADC 值|DAC 输出固定码|DAC 输出 ADC 值"
           "|请求 ADC 转换|数据灯前进一步|DAC 输出下一样点|执行 SRAM 读写|把 ADC 写入 SRAM"
           "|运行 TDX|重新启动 8254|数码管显示 ADC 十进制|设置数据灯灯码|数据灯序列回起点"
           "|反转数据灯序列方向|暂停／继续数据灯序列|数码管清屏|数码管显示固定内容"
           "|数码管移动一步|数码管回起点|暂停／继续数码管|键盘变量加|键盘变量减"
           "|键盘变量清零|翻转键盘变量最低位|8255 PC 位控制|TDX 打印字符"
           "|INT 3 断点|INT 21H 正常退出|调用自定义过程|执行自定义汇编"
           "|8254 切换下一档|8254 回到首档|DAC 切换下一组波形|DAC 波形重播"
           "|暂停 DAC|继续 DAC|选择 DAC 波形编号|8259 设置 IR6／IR7 屏蔽"
           "|数码管显示字节（十进制）|数码管显示字节（十六进制）"
           "|数码管显示字（十进制）|数码管显示字（十六进制）|重载指定 8254 通道"
           "|启动 DAC 整轮播放|停止 DAC 整轮播放|启动 DAC 播放清单|DAC 输出键盘确认数值（0～255）";
}

const char *parts_event_choices(void)
{
    return "不添加／默认事件|8254 到时／计满|ADC 新样本|ADC 新样本 ≥ 比较值"
           "|ADC 新样本 < 比较值|KK1+|KK2+|指定键码|拨码变化|拨码变化后等于比较值"
           "|上电执行一次|每轮 MAIN|SRAM 校验失败|任意键|SRAM 完成|DAC 整轮播放完成|键盘确认数字";
}

const char *parts_condition_choices(void)
{
    return "无追加条件|变量等于|变量不等于|无符号变量大于等于|无符号变量小于";
}

int parts_keys_active(const PartsProfile *profile)
{
    int key;
    if (!profile) return 0;
    for (key = 0; key < PART_KEY_COUNT; ++key) {
        if (profile->key[key].behavior || profile->key[key].trigger ||
            profile->key[key].action[0].kind || profile->key[key].action[1].kind) return 1;
    }
    return 0;
}

static int action_pair_active(const PartAction action[2])
{
    return action[0].kind || action[1].kind;
}

unsigned parts_pulse_action_mask(const PartsProfile *profile)
{
    unsigned mask = 0;
    int i;
    if (!profile) return 0;
    for (i = 0; i < PART_PULSE_COUNT; ++i)
        if (action_pair_active(profile->pulse_action[i])) mask |= 1u << i;
    return mask;
}

unsigned parts_switch_action_mask(const PartsProfile *profile)
{
    unsigned mask = 0;
    int i;
    if (!profile) return 0;
    for (i = 0; i < PART_SWITCH_COUNT; ++i)
        if (action_pair_active(profile->switch_action[i][0]) ||
            action_pair_active(profile->switch_action[i][1])) mask |= 1u << i;
    return mask;
}

int parts_extensions_active(const PartsProfile *profile)
{
    int part, slot;
    if (!profile) return 0;
    if (parts_keys_active(profile) || parts_pulse_action_mask(profile) ||
        parts_switch_action_mask(profile)) return 1;
    for (part = 0; part < PART_RULE_COUNT; ++part)
        if (profile->rule[part].event) return 1;
    for (part = 0; part < PART_COUNT; ++part)
        for (slot = 0; slot < PART_HOOK_COUNT; ++slot)
            if (profile->hook[part].slot[slot].kind) return 1;
    return profile->countdown_key[0] || profile->countdown_key[1] || profile->countdown_key[2];
}

static int custom_action_valid(const PartAction *action)
{
    return action->kind >= PAK_NONE && action->kind < PAK_COUNT &&
           action->value >= 0 && action->value <= 65535 &&
           memchr(action->text, 0, sizeof(action->text)) != NULL;
}

static int custom_event_valid(int event, int argument)
{
    return event >= PEV_NONE && event < PEV_COUNT &&
           argument >= 0 && argument <= (event == PEV_KEY ? 15 : 255);
}

static const char *validate_custom_parts(const PartsProfile *profile)
{
    int i, j;
    for (i = 0; i < PART_KEY_COUNT; ++i) {
        const PartKeyRule *key = &profile->key[i];
        if (key->behavior < 0 || key->behavior >= PKB_COUNT ||
            key->trigger < 0 || key->trigger >= PKT_COUNT ||
            key->hold_ms < 0 || key->hold_ms > 60000 ||
            key->repeat_ms < 0 || key->repeat_ms > 60000 ||
            !custom_action_valid(&key->action[0]) || !custom_action_valid(&key->action[1])) {
            sprintf(custom_error, "%X 键的动作、触发方式或时间超出范围。", i);
            return custom_error;
        }
        if (key->behavior == PKB_INHERIT && (key->action[0].kind || key->action[1].kind)) {
            sprintf(custom_error, "%X 键已填写动作，请选择替换原动作或和原动作一起执行。", i);
            return custom_error;
        }
    }
    for (i = 0; i < PART_RULE_COUNT; ++i) {
        const PartRule *rule = &profile->rule[i];
        if (!rule->event) continue;
        if (!custom_event_valid(rule->event, rule->argument) ||
            rule->repeat < 0 || rule->repeat > 1 ||
            rule->condition < 0 || rule->condition >= PCO_COUNT ||
            rule->compare < 0 || rule->compare > 65535 ||
            !memchr(rule->variable, 0, sizeof(rule->variable)) ||
            (rule->condition && !parts_name_ok(rule->variable)) ||
            !custom_action_valid(&rule->action[0]) || !custom_action_valid(&rule->action[1]) ||
            (!rule->action[0].kind && !rule->action[1].kind)) {
            sprintf(custom_error, "第 %d 条联动的事件、条件或动作无效。", i + 1);
            return custom_error;
        }
    }
    for (i = 0; i < PART_COUNT; ++i) {
        const PartHook *hook = &profile->hook[i];
        for (j = 0; j < PART_HOOK_COUNT; ++j) {
            const PartAction *action = &hook->slot[j];
            if (!custom_action_valid(action) ||
                (action->kind && action->kind != PAK_CALL && action->kind != PAK_INLINE) ||
                (j == PH_EVENT && action->kind && !custom_event_valid(hook->event, hook->argument))) {
                sprintf(custom_error, "%s 的自定义汇编配置无效。", parts_spec(i)->name);
                return custom_error;
            }
        }
    }
    for (i = 0; i < PART_PULSE_COUNT; ++i) {
        if (!custom_action_valid(&profile->pulse_action[i][0]) ||
            !custom_action_valid(&profile->pulse_action[i][1])) {
            sprintf(custom_error, "KK%d 的动作参数无效。", i + 1);
            return custom_error;
        }
    }
    for (i = 0; i < PART_SWITCH_COUNT; ++i) {
        for (j = 0; j < 2; ++j) {
            if (!custom_action_valid(&profile->switch_action[i][j][0]) ||
                !custom_action_valid(&profile->switch_action[i][j][1])) {
                sprintf(custom_error, "拨码 K%d %s时的动作参数无效。", i, j ? "变低" : "变高");
                return custom_error;
            }
        }
    }
    return NULL;
}

static int action_code_ok(const char *body)
{
    static const char *const forbidden[] = {
        "END", ".MODEL", ".CODE", ".DATA", ".STACK", ".8086", "SEGMENT", "ENDS",
        "INCLUDE", "INCLUDELIB", "ORG", "PROC", "ENDP", "MACRO", "ENDM", "RET",
        "RETN", "RETF", "IRET", "IRETD", "PUSHA", "POPA"
    };
    const unsigned char *p = (const unsigned char *)body;
    int meaningful = 0;
    while (*p) {
        char token[32];
        unsigned i, n;
        int tokens = 0;
        while (*p == ' ' || *p == '\t') ++p;
        while (*p && *p != ';' && *p != '\n' && *p != '\r') {
            if (tokens == 2 || (!(isalnum(*p) || *p == '.' || *p == '_'))) break;
            n = 0;
            while (isalnum(*p) || *p == '.' || *p == '_') {
                if (n + 1 < sizeof(token)) token[n++] = (char)toupper(*p);
                ++p;
            }
            token[n] = 0;
            while (*p == ' ' || *p == '\t' || *p == ':') ++p;
            for (i = 0; i < sizeof(forbidden) / sizeof(forbidden[0]); ++i)
                if (!strcmp(token, forbidden[i])) return 0;
            meaningful = 1;
            ++tokens;
        }
        while (*p && *p != '\n') ++p;
        if (*p) ++p;
    }
    return meaningful;
}

static void emit_action_registers(PartOutput *out, int begin)
{
    parts_put(out, PART_PROC, "%s", begin ?
        "    PUSHF\n    PUSH AX\n    PUSH BX\n    PUSH CX\n    PUSH DX\n"
        "    PUSH SI\n    PUSH DI\n    PUSH BP\n    PUSH DS\n    PUSH ES\n" :
        "    POP ES\n    POP DS\n    POP BP\n    POP DI\n    POP SI\n"
        "    POP DX\n    POP CX\n    POP BX\n    POP AX\n    POPF\n");
}

static void emit_user_action(PartOutput *out, const PartAction *action)
{
    const char *body = action->text;
    char name[PART_RULE_NAME_CAP];
    unsigned serial = ++out->custom_serial;
    if (action->kind == PAK_CALL) {
        const char *tail = strchr(body, '\n');
        size_t n = tail ? (size_t)(tail - body) : strlen(body);
        if (n && body[n - 1] == '\r') --n;
        if (n >= sizeof(name)) {
            out->error = "自定义过程名太长。";
            return;
        }
        memcpy(name, body, n);
        name[n] = 0;
        if (!parts_name_ok(name)) {
            out->error = "请在自定义过程第一行填写有效汇编名称。";
            return;
        }
        body = tail ? tail + 1 : NULL;
        if (body && !*body) body = NULL;
        if (body && !action_code_ok(body)) {
            out->error = "自定义过程正文填写指令和注释，由生成器添加返回指令。";
            return;
        }
    } else if (!action_code_ok(body)) {
        out->error = "自定义汇编框填写指令和注释，由生成器处理段定义和返回。";
        return;
    }
    emit_action_registers(out, 1);
    if (action->kind == PAK_CALL) {
        parts_put(out, PART_PROC, "    CALL %s\n", name);
        if (body) {
            parts_put(out, PART_PROC, "    JMP PART_CUSTOM_SKIP_%u\n%s:\n%s\n    RET\n"
                "PART_CUSTOM_SKIP_%u:\n", serial, name, body, serial);
        }
    } else {
        parts_put(out, PART_PROC, "%s\n", body);
    }
    emit_action_registers(out, 0);
}

static int claim_custom_display(PartOutput *out, const PartsProfile *profile)
{
    int key_mode = profile->item[PART_KEY].mode;
    const PartChoice *led = &profile->item[PART_LED], *adc = &profile->item[PART_ADC];
    if (out->custom_pb || profile->item[PART_SEG].mode || key_mode == 5 || key_mode == 6 ||
        profile->item[PART_PIT].mode == 5 ||
        (led->mode && led->value[0] < 2) || (adc->mode && adc->value[8]) ||
        (profile->item[PART_PIC].mode >= 4 && profile->item[PART_PIC].mode <= 5)) {
        out->error = "联动写显示缓冲时请把数码管设为原模板，并将 PA/PB 留给显示。";
        return 0;
    }
    parts_use(out, M_SEG);
    parts_direction(out, PART_PA, PART_OUTPUT);
    parts_direction(out, PART_PB, PART_OUTPUT);
    out->custom_display = 1;
    return !out->error;
}

static void fixed_display_action(PartOutput *out, const PartsProfile *profile, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    unsigned char digits[6];
    int n = 0, glyph;
    while (*p) {
        if (*p == '.' && n) {
            digits[n - 1] |= 0x80u;
            ++p;
            continue;
        }
        glyph = parts_seg_glyph(*p++);
        if (glyph < 0 || n == 6) {
            out->error = "固定显示可填 1～6 个 0～F、横线或空格，小数点附在前一位。";
            return;
        }
        digits[n++] = (unsigned char)glyph;
    }
    if (!n) {
        out->error = "请为固定显示填写内容。";
        return;
    }
    if (!claim_custom_display(out, profile)) return;
    parts_put(out, PART_PROC, "    CALL SEG_CLEAR\n");
    for (glyph = 0; glyph < n; ++glyph)
        parts_put(out, PART_PROC, "    MOV BYTE PTR DIGITS+%d,%u\n", glyph,
                  (unsigned)digits[glyph]);
}

static int custom_has_proc(const PartOutput *out, const char *name)
{
    char label[64];
    sprintf(label, "%s:", name);
    return link_exported(out, PART_PROC, label);
}

static void variable_display_action(PartOutput *out, const PartsProfile *profile,
                                    const PartAction *action)
{
    static const int widths[] = {3, 2, 5, 4};
    int format = action->kind - PAK_SEG_U8_DEC;
    int width;
    if (!parts_name_ok(action->text)) {
        out->error = "数码管显示变量需要 DATA 中的变量名。";
        return;
    }
    if (!claim_custom_display(out, profile)) return;
    out->custom_numeric_display = 1;
    width = widths[format];
    parts_put(out, PART_PROC, "    CALL SEG_CLEAR\n");
    if (format < 2)
        parts_put(out, PART_PROC, "    XOR AX,AX\n    MOV AL,%s\n", action->text);
    else
        parts_put(out, PART_PROC, "    MOV AX,%s\n", action->text);
    parts_put(out, PART_PROC, "    LEA DI,DIGITS+%d\n    MOV BX,%d\n"
        "    MOV CX,%d\n    MOV BP,1\n    CALL PART_SEG_WRITE_NUMBER\n",
        width - 1, (format & 1) ? 16 : 10, width);
}

static void dac_key_number_action(PartOutput *out, const PartsProfile *profile)
{
    const char *target;
    unsigned serial;
    if (!link_exported(out, PART_DATA, "PART_KEY_INPUT_VALUE DW")) {
        out->error = "在矩阵键盘中选择「数字录入／退格与确认」以启用确认值。";
        return;
    }
    target = link_action(out, profile, PAK_DAC_FIXED - 1);
    if (!target) return;
    serial = ++out->custom_serial;
    parts_put(out, PART_PROC,
        "    ; 已确认且数值在 0～255 时才更新 DAC；超范围时保持原输出。\n"
        "    CMP PART_KEY_INPUT_DIGITS,0\n"
        "    JE PART_DAC_KEY_NUMBER_DONE_%u\n"
        "    MOV AX,PART_KEY_INPUT_VALUE\n"
        "    CMP AX,255\n"
        "    JA PART_DAC_KEY_NUMBER_DONE_%u\n"
        "    CALL %s\nPART_DAC_KEY_NUMBER_DONE_%u:\n",
        serial, serial, target, serial);
}

static void emit_custom_action(PartOutput *out, const PartsProfile *profile, const PartAction *action)
{
    static const char *const extra[] = {
        "PART_PIT_NEXT", "PART_PIT_FIRST", "PART_DAC_NEXT_WAVE", "PART_DAC_RESTART",
        "PART_DAC_PAUSE", "PART_DAC_RESUME", "PART_DAC_SELECT", "PART_IRQ_SET_MASK"
    };
    int kind = action->kind, value = action->value;
    const char *target = NULL;
    char channel_label[32];
    if (!kind || out->error) return;
    if (kind < PAK_SEG_ADC) {
        target = link_action(out, profile, kind - 1);
        if (!target || out->error) return;
        if (kind == PAK_PB_FIXED || kind == PAK_DAC_FIXED) {
            if (value > 255) { out->error = "固定输出码须为 0～255。"; return; }
            parts_put(out, PART_PROC, "    MOV AL,%d\n", value);
        }
        if (kind == PAK_PB_ADC || kind == PAK_DAC_ADC || kind == PAK_SRAM_ADC)
            parts_put(out, PART_PROC, "    MOV AL,PART_ADC_VALUE\n");
        if (kind == PAK_SRAM_ADC) parts_put(out, PART_PROC, "    XOR AH,AH\n");
        parts_put(out, PART_PROC, "    CALL %s\n", target);
        return;
    }
    switch (kind) {
    case PAK_SEG_ADC:
        if (!link_exported(out, PART_DATA, "PART_ADC_VALUE DB")) {
            out->error = action_mode_requirement(kind);
            return;
        }
        if (claim_custom_display(out, profile))
            parts_put(out, PART_PROC, "    MOV AL,PART_ADC_VALUE\n    CALL SEG_SHOW_U8\n");
        return;
    case PAK_SEG_FIXED:
        fixed_display_action(out, profile, action->text);
        return;
    case PAK_SEG_U8_DEC: case PAK_SEG_U8_HEX: case PAK_SEG_U16_DEC: case PAK_SEG_U16_HEX:
        variable_display_action(out, profile, action);
        return;
    case PAK_SEG_CLEAR:
        if (out->cfg.mask & (1u << M_SEG))
            parts_put(out, PART_PROC, "    CALL SEG_CLEAR\n    CALL SEG_BLANK\n");
        else if (claim_custom_display(out, profile))
            parts_put(out, PART_PROC, "    CALL SEG_CLEAR\n    CALL SEG_BLANK\n");
        return;
    case PAK_LED_SET:
        if (value > 255) {
            out->error = "灯码须为 0～255。";
            return;
        }
        if (!custom_has_proc(out, "PART_LED_WRITE")) {
            out->error = action_mode_requirement(kind);
            return;
        }
        parts_put(out, PART_PROC, "    MOV PART_LED_VALUE,%d\n    CALL PART_LED_WRITE\n", value);
        return;
    case PAK_LED_RESET: target = "PART_LED_RESET"; break;
    case PAK_LED_REVERSE: target = "PART_LED_REVERSE"; break;
    case PAK_LED_PAUSE: target = "PART_LED_PAUSE"; break;
    case PAK_SEG_STEP: target = "PART_SEG_MOVE_TICK"; break;
    case PAK_SEG_RESET: target = "PART_SEG_RESET"; break;
    case PAK_SEG_PAUSE: target = "PART_SEG_PAUSE"; break;
    case PAK_BSR: target = "PART_PPI_BSR_APPLY"; break;
    case PAK_KEY_ADD: case PAK_KEY_SUB: case PAK_KEY_ZERO: case PAK_KEY_TOGGLE:
        if (value > 255) {
            out->error = "键盘变量操作数须为 0～255。";
            return;
        }
        if (!link_exported(out, PART_DATA, "PART_KEY_VALUE DB")) {
            out->error = action_mode_requirement(kind);
            return;
        }
        if (kind == PAK_KEY_ZERO || kind == PAK_KEY_TOGGLE)
            parts_put(out, PART_PROC, kind == PAK_KEY_ZERO ?
                "    MOV PART_KEY_VALUE,0\n" : "    XOR PART_KEY_VALUE,1\n");
        else
            parts_put(out, PART_PROC, "    %s PART_KEY_VALUE,%d\n",
                      kind == PAK_KEY_ADD ? "ADD" : "SUB", value);
        return;
    case PAK_TDX_CHAR:
        if (action->text[0]) {
            if (action->text[1]) { out->error = "请输入一个 ASCII 字符。"; return; }
            value = (unsigned char)action->text[0];
        }
        if (value < 32 || value > 126) { out->error = "TDX 字符须在可打印 ASCII 范围。"; return; }
        parts_put(out, PART_PROC, "    MOV AX,%d\n    INT 10H\n", 0x100 + value);
        return;
    case PAK_BREAK:
        parts_put(out, PART_PROC, "    INT 3\n");
        return;
    case PAK_EXIT:
        if (value > 255) { out->error = "退出码须为 0～255。"; return; }
        parts_put(out, PART_PROC, "    MOV AX,%d\n    INT 21H\n", 0x4C00 + value);
        return;
    case PAK_CALL: case PAK_INLINE:
        emit_user_action(out, action);
        return;
    case PAK_DAC_KEY_NUMBER:
        dac_key_number_action(out, profile);
        return;
    case PAK_DAC_START_WAVE:
    case PAK_DAC_STOP:
        if (profile->item[PART_DAC].mode != PART_DAC_BACKGROUND &&
            profile->item[PART_DAC].mode != PART_DAC_PLAYLIST) {
            out->error = action_mode_requirement(kind);
            return;
        }
        if (kind == PAK_DAC_START_WAVE && value > 3) {
            out->error = "整轮播放波形须为 0 锯齿、1 方波、2 三角或 3 阶梯。";
            return;
        }
        target = kind == PAK_DAC_START_WAVE ? "DAC_START_WAVE" : "DAC_STOP";
        break;
    case PAK_DAC_START_SEQUENCE:
        if (profile->item[PART_DAC].mode != PART_DAC_PLAYLIST) {
            out->error = action_mode_requirement(kind);
            return;
        }
        target = "DAC_START_SEQUENCE";
        break;
    case PAK_PIT_RELOAD_CHANNEL:
        if (value > 2) { out->error = "8254 通道号须为 0～2。"; return; }
        sprintf(channel_label, "PART_PIT_RELOAD%d", value);
        target = channel_label;
        break;
    default:
        if (kind >= PAK_PIT_NEXT && kind <= PAK_IRQ_MASK) target = extra[kind - PAK_PIT_NEXT];
        break;
    }
    if (!target || !custom_has_proc(out, target)) {
        out->error = action_mode_requirement(kind);
        return;
    }
    if (kind == PAK_DAC_START_WAVE) parts_put(out, PART_PROC, "    MOV AL,%d\n", value);
    if (kind == PAK_BSR || kind == PAK_DAC_SELECT || kind == PAK_IRQ_MASK) {
        if (value > 255) { out->error = "位控制掩码或波形编号须为 0～255。"; return; }
        if (kind == PAK_IRQ_MASK && (value & ~0xC0)) {
            out->error = "IR6／IR7 屏蔽掩码可填 00H、40H、80H 或 C0H。";
            return;
        }
        parts_put(out, PART_PROC, "    MOV AL,%d\n", value);
    }
    parts_put(out, PART_PROC, "    CALL %s\n", target);
}

static void emit_custom_action_pair(PartOutput *out, const PartsProfile *profile,
                                    const PartAction action[2])
{
    static char error[512];
    int i;
    for (i = 0; i < 2 && !out->error; ++i) {
        emit_custom_action(out, profile, &action[i]);
        if (out->error) {
            char name[128];
            part_choice_name(parts_action_choices(), action[i].kind, name);
            snprintf(error, sizeof(error), "%s「%s」。%s",
                     i ? "第二个动作" : "第一个动作", name, out->error);
            out->error = error;
        }
    }
}

static const char *custom_event_source(PartOutput *out, int event)
{
    switch (event) {
    case PEV_KEY_ANY: return link_event(out, PEV_KEY - 1);
    case PEV_SRAM_FAIL:
        return link_exported(out, PART_DATA, "PART_SRAM_FAILED_NEW DB") ? "PART_SRAM_FAILED_NEW" : NULL;
    case PEV_SRAM_DONE:
        return link_exported(out, PART_DATA, "PART_SRAM_DONE_NEW DB") ? "PART_SRAM_DONE_NEW" : NULL;
    case PEV_DAC_DONE:
        return link_exported(out, PART_DATA, "DAC_DONE_NEW DB") ? "DAC_DONE_NEW" : NULL;
    case PEV_KEY_NUMBER_CONFIRMED:
        return link_exported(out, PART_DATA, "PART_KEY_INPUT_NEW DB") ? "PART_KEY_INPUT_NEW" : NULL;
    default:
        if (event >= PEV_PIT && event <= PEV_SWITCH_EQ) return link_event(out, event - 1);
        return NULL;
    }
}

static void emit_rule_test(PartOutput *out, const char *jump_on_match, unsigned serial, int step)
{
    parts_put(out, PART_PROC, "    %s PART_RULE_OK_%u_%d\n"
        "    JMP PART_RULE_END_%u\nPART_RULE_OK_%u_%d:\n",
        jump_on_match, serial, step, serial, serial, step);
}

static void emit_conditioned_rule(PartOutput *out, const PartsProfile *profile,
                                  const PartRule *rule, const char *input, unsigned input_bit)
{
    static const char *const condition_jumps[] = {"", "JE", "JNE", "JAE", "JB"};
    const int event = rule->event;
    const char *source = input ? input : custom_event_source(out, event);
    unsigned serial = ++out->custom_serial;
    int batch = source && event != PEV_KEY && event != PEV_KEY_ANY && !rule->repeat;
    if (!source && event != PEV_INIT && event != PEV_MAIN) {
        if (event == PEV_DAC_DONE) out->error = action_mode_requirement(PAK_DAC_START_WAVE);
        else if (event == PEV_KEY_NUMBER_CONFIRMED)
            out->error = "在矩阵键盘中选择「数字录入／退格与确认」以启用确认事件。";
        else out->error = "找不到该事件源。请先启用对应部件的细分模式。";
        return;
    }
    parts_put(out, event == PEV_INIT ? PART_INIT : PART_MAIN,
              "    CALL PART_RULE_%u\n", serial);
    parts_put(out, PART_PROC,
              "\n; 自定义动作。先判断本轮事件和执行条件，符合时再执行动作。\n"
              "PART_RULE_%u:\n", serial);
    emit_action_registers(out, 1);
    if (source) {
        parts_put(out, PART_PROC, "    MOV AL,%s\n", source);
        if (event == PEV_KEY || event == PEV_KEY_ANY) {
            parts_put(out, PART_PROC, "    CMP AL,%d\n", event == PEV_KEY ? rule->argument : 255);
            emit_rule_test(out, event == PEV_KEY ? "JE" : "JNE", serial, 0);
        } else {
            if (input_bit) parts_put(out, PART_PROC, "    TEST AL,%u\n", input_bit);
            else parts_put(out, PART_PROC, "    OR AL,AL\n");
            emit_rule_test(out, "JNZ", serial, 0);
        }
        if (event == PEV_ADC_GE || event == PEV_ADC_LT || event == PEV_SWITCH_EQ) {
            parts_put(out, PART_PROC, "    CMP %s,%d\n",
                event == PEV_SWITCH_EQ ? "PART_SWITCH_VALUE" : "PART_ADC_VALUE", rule->argument);
            emit_rule_test(out, event == PEV_SWITCH_EQ ? "JE" : event == PEV_ADC_GE ? "JAE" : "JB", serial, 1);
        }
    }
    if (batch)
        parts_put(out, PART_PROC,
                  "    ; 本轮累计的事件数放入 CX，逐次执行下面的动作。\n"
                  "    MOV CL,AL\n    XOR CH,CH\n");
    parts_put(out, PART_PROC, "PART_RULE_RUN_%u:\n", serial);
    if (rule->condition) {
        parts_put(out, PART_PROC, "    CMP %s,%d\n", rule->variable, rule->compare);
        emit_rule_test(out, condition_jumps[rule->condition], serial, 2);
    }
    if (batch) parts_put(out, PART_PROC, "    PUSH CX\n");
    emit_custom_action_pair(out, profile, rule->action);
    if (batch)
        parts_put(out, PART_PROC, "    POP CX\n    DEC CX\n    JZ PART_RULE_END_%u\n"
                  "    JMP PART_RULE_RUN_%u\n", serial, serial);
    parts_put(out, PART_PROC, "PART_RULE_END_%u:\n", serial);
    emit_action_registers(out, 0);
    parts_put(out, PART_PROC, "    RET\n");
}

static void emit_extended_rule(PartOutput *out, const PartsProfile *profile, const PartRule *rule)
{
    emit_conditioned_rule(out, profile, rule, NULL, 0);
}

static void identify_custom_error(PartOutput *out, const char *context)
{
    if (!out->error || out->error == custom_error) return;
    snprintf(custom_error, sizeof(custom_error), "%s · %s", context, out->error);
    out->error = custom_error;
}

static void describe_custom_actions(PartOutput *out, const PartAction action[2])
{
    char label[128];
    int i, emitted = 0;
    for (i = 0; i < 2; ++i) {
        if (!action[i].kind) continue;
        part_choice_name(parts_action_choices(), action[i].kind, label);
        parts_put(out, PART_WIRE, "%s%s", emitted ? " → " : "", label);
        emitted = 1;
    }
    parts_put(out, PART_WIRE, "。\n");
}

static void emit_mapped_inputs(PartOutput *out, const PartsProfile *profile)
{
    static const char *const switch_sources[] = {
        "PART_SWITCH_ACTION_RISE", "PART_SWITCH_ACTION_FALL"
    };
    const PartAction *actions;
    PartRule rule;
    char context[80], symbol[50];
    int i, edge;
    for (i = 0; i < PART_PULSE_COUNT && !out->error; ++i) {
        actions = profile->pulse_action[i];
        if (!action_pair_active(actions)) continue;
        memset(&rule, 0, sizeof(rule));
        rule.event = PEV_KK1 + i;
        rule.action[0] = actions[0];
        rule.action[1] = actions[1];
        emit_extended_rule(out, profile, &rule);
        sprintf(context, "KK%d 单脉冲映射", i + 1);
        identify_custom_error(out, context);
        parts_put(out, PART_WIRE, "KK%d 脉冲 → ", i + 1);
        describe_custom_actions(out, actions);
    }
    for (i = 0; i < PART_SWITCH_COUNT && !out->error; ++i) {
        for (edge = 0; edge < 2 && !out->error; ++edge) {
            actions = profile->switch_action[i][edge];
            if (!action_pair_active(actions)) continue;
            sprintf(context, "K%d %s映射", i, edge ? "变低" : "变高");
            sprintf(symbol, "%s DB", switch_sources[edge]);
            if (!link_exported(out, PART_DATA, symbol)) {
                out->error = "找不到拨码位变化事件，请配置拨码输入。";
                identify_custom_error(out, context);
                return;
            }
            memset(&rule, 0, sizeof(rule));
            rule.event = PEV_SWITCH;
            rule.repeat = 1;
            rule.action[0] = actions[0];
            rule.action[1] = actions[1];
            emit_conditioned_rule(out, profile, &rule, switch_sources[edge], 1u << i);
            identify_custom_error(out, context);
            parts_put(out, PART_WIRE, "K%d %s（逻辑电平） → ", i, edge ? "变低" : "变高");
            describe_custom_actions(out, actions);
        }
    }
}

static void emit_mapped_keys(PartOutput *out, const PartsProfile *profile)
{
    int key, has_actions = 0;
    char context[48];
    for (key = 0; key < PART_KEY_COUNT; ++key) {
        const PartKeyRule *mapping = &profile->key[key];
        if ((mapping->behavior == PKB_REPLACE || mapping->behavior == PKB_ALONGSIDE) &&
            (mapping->action[0].kind || mapping->action[1].kind)) {
            if (!has_actions) {
                if (!link_event(out, PEV_KEY - 1)) {
                    out->error = "按键功能需要矩阵键盘的事件服务。";
                    return;
                }
                parts_put(out, PART_MAIN, "    CALL PART_KEY_BIND_DISPATCH\n");
                parts_put(out, PART_PROC, "\nPART_KEY_BIND_DISPATCH:\n    PUSH AX\n    MOV AL,PART_KEY_EVENT\n");
                has_actions = 1;
            }
            parts_put(out, PART_PROC, "    CMP AL,%d\n    JNE PART_KEY_BIND_OTHER_%X\n"
                      "    CALL PART_KEY_BIND_%X\n    JMP PART_KEY_BIND_DONE\nPART_KEY_BIND_OTHER_%X:\n",
                      key, key, key, key);
        }
    }
    if (!has_actions) return;
    parts_put(out, PART_PROC, "PART_KEY_BIND_DONE:\n    POP AX\n    RET\n");
    for (key = 0; key < PART_KEY_COUNT && !out->error; ++key) {
        const PartKeyRule *mapping = &profile->key[key];
        if ((mapping->behavior == PKB_REPLACE || mapping->behavior == PKB_ALONGSIDE) &&
            (mapping->action[0].kind || mapping->action[1].kind)) {
            parts_put(out, PART_PROC, "\n; 键 %X 的动作，按配置顺序执行。\nPART_KEY_BIND_%X:\n", key, key);
            emit_action_registers(out, 1);
            emit_custom_action_pair(out, profile, mapping->action);
            emit_action_registers(out, 0);
            parts_put(out, PART_PROC, "    RET\n");
            if (out->error) {
                sprintf(context, "%X 键的自定义动作", key);
                identify_custom_error(out, context);
            } else {
                parts_put(out, PART_WIRE, "键 %X → ", key);
                describe_custom_actions(out, mapping->action);
            }
        }
    }
}

static void emit_custom_hooks(PartOutput *out, const PartsProfile *profile)
{
    static const int defaults[] = {
        PEV_NONE, PEV_PIT, PEV_NONE, PEV_PIT, PEV_KEY_ANY, PEV_ADC, PEV_NONE,
        PEV_SRAM_DONE, PEV_SWITCH, PEV_NONE, PEV_KK1, PEV_NONE, PEV_NONE, PEV_NONE
    };
    int i, j;
    for (i = 0; i < PART_COUNT && !out->error; ++i) {
        const PartHook *hook = &profile->hook[i];
        const int mode = profile->item[i].mode;
        const int default_event = i == PART_DAC &&
                                  (mode == PART_DAC_BACKGROUND || mode == PART_DAC_PLAYLIST ||
                                   mode == PART_DAC_SWITCH_MAP) ?
                                  PEV_DAC_DONE : i == PART_KEY && mode == PART_KEY_NUMBER ?
                                  PEV_KEY_NUMBER_CONFIRMED : defaults[i];
        for (j = 0; j < PART_HOOK_COUNT && !out->error; ++j) {
            PartRule rule;
            if (!hook->slot[j].kind) continue;
            memset(&rule, 0, sizeof(rule));
            rule.event = j == PH_INIT ? PEV_INIT : j == PH_MAIN ? PEV_MAIN :
                         hook->event ? hook->event : default_event;
            rule.argument = hook->argument;
            rule.repeat = 1;
            rule.action[0] = hook->slot[j];
            emit_extended_rule(out, profile, &rule);
            identify_custom_error(out, parts_spec(i)->name);
        }
    }
}

static void emit_custom_parts(PartOutput *out, const PartsProfile *profile)
{
    int i;
    char context[64], event_name[128];
    if (out->error || !parts_extensions_active(profile)) return;
    emit_mapped_keys(out, profile);
    emit_mapped_inputs(out, profile);
    emit_custom_hooks(out, profile);
    for (i = 0; i < PART_RULE_COUNT && !out->error; ++i) {
        const PartRule *rule = &profile->rule[i];
        if (!rule->event) continue;
        emit_extended_rule(out, profile, rule);
        sprintf(context, "第 %d 条联动", i + 1);
        identify_custom_error(out, context);
        if (!out->error) {
            part_choice_name(parts_event_choices(), rule->event, event_name);
            parts_put(out, PART_WIRE, "联动 %d  %s", i + 1, event_name);
            if (rule->event == PEV_KEY)
                parts_put(out, PART_WIRE, " %X", rule->argument);
            else if (rule->event == PEV_ADC_GE || rule->event == PEV_ADC_LT ||
                     rule->event == PEV_SWITCH_EQ)
                parts_put(out, PART_WIRE, " %d", rule->argument);
            if (rule->condition) {
                static const char *const operators[] = {"", "=", "≠", "≥", "<"};
                parts_put(out, PART_WIRE, "（%s %s %d）", rule->variable,
                          operators[rule->condition], rule->compare);
            }
            parts_put(out, PART_WIRE, " → ");
            describe_custom_actions(out, rule->action);
        }
    }
    if (!out->error && out->custom_display)
        parts_put(out, PART_MAIN, "    CALL SEG_REFRESH\n");
    if (!out->error && out->custom_numeric_display)
        parts_emit_segment_number(out);
}
