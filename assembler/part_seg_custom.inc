/* Included by part_display.c after the shared glyph and numeric emitters. */

#define SEG_CUSTOM_MAX_FRAMES 64

enum { SEG_CLOCK_TIMER, SEG_CLOCK_PIT, SEG_CLOCK_FRAMES, SEG_CLOCK_MANUAL };

typedef struct {
    unsigned char digits[6];
    unsigned hold;
} SegFrame;

static int seg_text_is(const char *begin, const char *end, const char *candidate)
{
    size_t length = strlen(candidate);
    return (size_t)(end - begin) == length && !memcmp(begin, candidate, length);
}

static int seg_custom_clock(const char *text)
{
    const char *end = text + strlen(text);
    while (text < end && isspace((unsigned char)*text)) ++text;
    while (end > text && isspace((unsigned char)end[-1])) --end;
    if (text == end || seg_text_is(text, end, "定时") || seg_text_is(text, end, "timer"))
        return SEG_CLOCK_TIMER;
    if (seg_text_is(text, end, "8254事件") || seg_text_is(text, end, "8254 事件") ||
        seg_text_is(text, end, "event")) return SEG_CLOCK_PIT;
    if (seg_text_is(text, end, "软件帧") || seg_text_is(text, end, "frames"))
        return SEG_CLOCK_FRAMES;
    if (seg_text_is(text, end, "手动") || seg_text_is(text, end, "manual"))
        return SEG_CLOCK_MANUAL;
    return -1;
}

static int seg_unsigned(const char *begin, const char *end, unsigned maximum, unsigned *value)
{
    unsigned base = 10, result = 0;
    while (begin < end && isspace((unsigned char)*begin)) ++begin;
    while (begin < end && isspace((unsigned char)end[-1])) --end;
    if (begin == end) return 0;
    if (end - begin > 2 && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
        begin += 2;
        base = 16;
    } else if (end[-1] == 'h' || end[-1] == 'H') {
        --end;
        base = 16;
    }
    if (begin == end) return 0;
    for (; begin < end; ++begin) {
        unsigned ch = (unsigned char)*begin, digit;
        if (ch >= '0' && ch <= '9') digit = ch - '0';
        else if (ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10;
        else if (ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10;
        else return 0;
        if (digit >= base || digit > maximum || result > (maximum - digit) / base)
            return 0;
        result = result * base + digit;
    }
    *value = result;
    return 1;
}

static int seg_make_frame(SegFrame *frame, const char *begin, const char *end, int width)
{
    int i = 0;
    for (; begin < end; ++begin) {
        int code;
        if (*begin == '.') {
            if (!i || (frame->digits[i - 1] & 0x80u)) return 0;
            frame->digits[i - 1] |= 0x80u;
            continue;
        }
        code = parts_seg_glyph((unsigned char)*begin);
        if (i == width || code < 0) return 0;
        frame->digits[i++] = (unsigned char)code;
    }
    if (!i) return 0;
    while (i < width) frame->digits[i++] = 0;
    return 1;
}

static int seg_read_frames(PartOutput *out, SegFrame *frames, const char *text, int width, int clock)
{
    static const char *const movement[] = { "123", "_123", "__123", "___123" };
    static const char *const short_frames[] = { "1", "2" };
    unsigned default_hold = clock == SEG_CLOCK_TIMER ? 1000u : clock == SEG_CLOCK_FRAMES ? 93u : 1u;
    unsigned maximum = clock == SEG_CLOCK_TIMER ? 60000u : 65535u;
    int count = 0;
    while (*text) {
        const char *begin = text, *end, *separator;
        while (*text && *text != '\r' && *text != '\n') ++text;
        end = text;
        while (*text == '\r' || *text == '\n') ++text;
        separator = begin;
        while (separator < end && (*separator == ' ' || *separator == '\t')) ++separator;
        if (separator == end) continue;
        if (count == SEG_CUSTOM_MAX_FRAMES) {
            out->error = "数码管多帧播放最多 64 帧。";
            return 0;
        }
        separator = begin;
        while (separator < end && *separator != '@') ++separator;
        if (!seg_make_frame(&frames[count], begin, separator, width)) {
            out->error = "数码管帧需放入所选显示区，可用 0～F、横线、空白和附在字符后的一个小数点。";
            return 0;
        }
        frames[count].hold = default_hold;
        if (separator != end &&
            (!seg_unsigned(separator + 1, end, maximum, &frames[count].hold) || !frames[count].hold)) {
            out->error = "每帧停留须为大于 0 的整数，定时时最大为 60000 毫秒，其他时基最大为 65535。";
            return 0;
        }
        ++count;
    }
    if (!count) {
        int index;
        count = width < 4 ? 2 : width - 2;
        for (index = 0; index < count; ++index) {
            const char *sample = width < 4 ? short_frames[index] : movement[index];
            seg_make_frame(&frames[index], sample, sample + strlen(sample), width);
            frames[index].hold = default_hold;
        }
    }
    return count;
}

static unsigned seg_common_tick(SegFrame *frames, int count)
{
    unsigned tick = 0;
    int index;
    for (index = 0; index < count; ++index) {
        unsigned hold = (frames[index].hold + 9u) / 10u * 10u;
        frames[index].hold = hold;
        while (hold) {
            unsigned remainder = tick % hold;
            tick = hold;
            hold = remainder;
        }
    }
    return tick;
}

static void seg_emit_frame_tables(PartOutput *out, const SegFrame *frames, int count, int width,
                                  unsigned quantum)
{
    int index, digit;
    parts_put(out, PART_DATA,
        "PART_SEG_FRAME_INDEX DB 0\n"
        "PART_SEG_CUSTOM_PAUSED DB 0\n"
        "PART_SEG_CUSTOM_DIRECTION DB 0  ; 0 前进，1 后退\n"
        "PART_SEG_CUSTOM_REMAIN DW 0\n"
        "PART_SEG_CUSTOM_FRAMES LABEL BYTE\n");
    for (index = 0; index < count; ++index) {
        for (digit = 0; digit < width; ++digit)
            parts_put(out, PART_DATA, "%s0%02XH", digit ? "," : "    DB ",
                      (unsigned)frames[index].digits[digit]);
        parts_put(out, PART_DATA, "\n");
    }
    parts_put(out, PART_DATA, "PART_SEG_CUSTOM_HOLDS LABEL WORD\n");
    for (index = 0; index < count; ++index)
        parts_put(out, PART_DATA, "    DW %u\n", frames[index].hold / quantum);
}

static void seg_emit_frame_render(PartOutput *out, int start, int width)
{
    parts_put(out, PART_PROC,
        "    MOV AL,PART_SEG_FRAME_INDEX\n"
        "    MOV BL,%d\n"
        "    MUL BL\n"
        "    MOV SI,OFFSET PART_SEG_CUSTOM_FRAMES\n"
        "    ADD SI,AX\n"
        "    LEA DI,DIGITS+%d\n"
        "    MOV CX,%d\n"
        "PART_SEG_COPY_FRAME:\n"
        "    MOV AL,[SI]\n"
        "    MOV [DI],AL\n"
        "    INC SI\n"
        "    INC DI\n"
        "    LOOP PART_SEG_COPY_FRAME\n"
        "    JMP PART_SEG_RENDER_DONE\n", width, start, width);
}

static void seg_emit_frame_controls(PartOutput *out, int play, int count)
{
    parts_put(out, PART_INIT, "    CALL PART_SEG_RESET\n");
    parts_put(out, PART_PROC,
        "\n; PART_SEG_PAUSE 翻转暂停状态，PART_SEG_RESET 回到首帧并重设停留计数。\n"
        "PART_SEG_PAUSE:\n"
        "    XOR PART_SEG_CUSTOM_PAUSED,1\n"
        "    RET\n"
        "PART_SEG_RESET:\n"
        "    MOV PART_SEG_FRAME_INDEX,0\n"
        "    MOV PART_SEG_CUSTOM_DIRECTION,0\n"
        "    JMP PART_SEG_CUSTOM_RELOAD\n"
        "\n; 步进一帧，暂停时保留当前位置。\n"
        "PART_SEG_MOVE_TICK:\n"
        "    CMP PART_SEG_CUSTOM_PAUSED,0\n"
        "    JNE PART_SEG_CUSTOM_STEP_DONE\n");
    if (play == 0) {
        parts_put(out, PART_PROC,
            "    INC PART_SEG_FRAME_INDEX\n"
            "    CMP PART_SEG_FRAME_INDEX,%d\n"
            "    JB PART_SEG_CUSTOM_STEP_RELOAD\n"
            "    MOV PART_SEG_FRAME_INDEX,0\n", count);
    } else if (play == 1 && count > 1) {
        parts_put(out, PART_PROC,
            "    CMP PART_SEG_CUSTOM_DIRECTION,0\n"
            "    JNE PART_SEG_CUSTOM_BACK\n"
            "    INC PART_SEG_FRAME_INDEX\n"
            "    CMP PART_SEG_FRAME_INDEX,%d\n"
            "    JB PART_SEG_CUSTOM_STEP_RELOAD\n"
            "    MOV PART_SEG_CUSTOM_DIRECTION,1\n"
            "    JMP PART_SEG_CUSTOM_STEP_RELOAD\n"
            "PART_SEG_CUSTOM_BACK:\n"
            "    DEC PART_SEG_FRAME_INDEX\n"
            "    JNZ PART_SEG_CUSTOM_STEP_RELOAD\n"
            "    MOV PART_SEG_CUSTOM_DIRECTION,0\n", count - 1);
    } else if (play == 2) {
        parts_put(out, PART_PROC,
            "    CMP PART_SEG_FRAME_INDEX,%d\n"
            "    JAE PART_SEG_CUSTOM_STEP_DONE\n"
            "    INC PART_SEG_FRAME_INDEX\n", count - 1);
    }
    parts_put(out, PART_PROC,
        "PART_SEG_CUSTOM_STEP_RELOAD:\n"
        "    CALL PART_SEG_CUSTOM_RELOAD\n"
        "PART_SEG_CUSTOM_STEP_DONE:\n"
        "    RET\n"
        "PART_SEG_CUSTOM_RELOAD:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    XOR BX,BX\n"
        "    MOV BL,PART_SEG_FRAME_INDEX\n"
        "    SHL BX,1\n"
        "    MOV AX,PART_SEG_CUSTOM_HOLDS[BX]\n"
        "    MOV PART_SEG_CUSTOM_REMAIN,AX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n");
}

static void seg_emit_frame_clock(PartOutput *out, int clock, unsigned quantum)
{
    if (clock == SEG_CLOCK_MANUAL) return;
    if (clock == SEG_CLOCK_TIMER)
        parts_schedule(out, parts_counts_ms((int)quantum), "PART_SEG_CUSTOM_TICK");
    else if (clock == SEG_CLOCK_FRAMES)
        parts_put(out, PART_MAIN, "    CALL PART_SEG_CUSTOM_TICK\n");
    else {
        parts_put(out, PART_MAIN, "    CALL PART_SEG_CUSTOM_EVENTS\n");
        parts_put(out, PART_PROC,
            "PART_SEG_CUSTOM_EVENTS:\n"
            "    PUSH CX\n"
            "    XOR CH,CH\n"
            "    MOV CL,PART_PIT_EVENTS\n"
            "    JCXZ PART_SEG_CUSTOM_EVENTS_END\n"
            "PART_SEG_CUSTOM_EVENTS_NEXT:\n"
            "    CALL PART_SEG_CUSTOM_TICK\n"
            "    LOOP PART_SEG_CUSTOM_EVENTS_NEXT\n"
            "PART_SEG_CUSTOM_EVENTS_END:\n"
            "    POP CX\n"
            "    RET\n");
    }
    parts_put(out, PART_PROC,
        "PART_SEG_CUSTOM_TICK:\n"
        "    CMP PART_SEG_CUSTOM_PAUSED,0\n"
        "    JNE PART_SEG_CUSTOM_TICK_END\n"
        "    CMP PART_SEG_CUSTOM_REMAIN,0\n"
        "    JE PART_SEG_CUSTOM_TICK_END\n"
        "    DEC PART_SEG_CUSTOM_REMAIN\n"
        "    JNZ PART_SEG_CUSTOM_TICK_END\n"
        "    CALL PART_SEG_MOVE_TICK\n"
        "PART_SEG_CUSTOM_TICK_END:\n"
        "    RET\n");
}

static void emit_segment_custom_play(PartOutput *out, const PartsProfile *profile,
                                     int start, int width)
{
    static const char *const clock_title[] = {
        "公共 8254", "复用 8254 事件", "软件刷新帧", "手动调用步进"
    };
    const PartChoice *part = &profile->item[PART_SEG];
    int clock = seg_custom_clock(part->text[1]);
    SegFrame frames[SEG_CUSTOM_MAX_FRAMES];
    unsigned quantum;
    int count;
    if (clock < 0) {
        out->error = "数码管帧表的时基请填写：定时、8254事件、软件帧或手动。";
        return;
    }
    if (clock == SEG_CLOCK_PIT && !out->preset_pit_events && !parts_pit_events_available(profile)) {
        out->error = "数码管帧表复用 8254 事件时，先配置 8254 并选查询 OUT 或接 MIR。";
        return;
    }
    count = seg_read_frames(out, frames, part->text[0], width, clock);
    if (!count) return;
    quantum = clock == SEG_CLOCK_TIMER ? seg_common_tick(frames, count) : 1u;
    seg_emit_frame_tables(out, frames, count, width, quantum);
    seg_emit_frame_render(out, start, width);
    seg_emit_frame_controls(out, part->mode - SEG_CUSTOM_FIRST_MODE, count);
    seg_emit_frame_clock(out, clock, quantum);
    parts_put(out, PART_WIRE, "数码管多帧共 %d 帧，时基：%s。", count, clock_title[clock]);
    if (clock == SEG_CLOCK_TIMER)
        parts_put(out, PART_WIRE, "各帧向上取整到 10 ms，时基目标间隔 %u ms。", quantum);
    parts_put(out, PART_WIRE, "\n");
}

static const char *seg_mmss_source(PartOutput *out, const char *source, const char *own,
                                   int byte_value)
{
    unsigned initial = 0;
    if (source[0] && !seg_unsigned(source, source + strlen(source), 65535u, &initial)) {
        if (!parts_name_ok(source)) {
            out->error = "分秒来源请填写变量名或非负数值。";
            return NULL;
        }
        return source;
    }
    if (byte_value && initial > 255u) {
        out->error = "分秒选择 8 位变量时，来源初值须在 0～255。";
        return NULL;
    }
    parts_put(out, PART_DATA, "%s %s %u\n", own, byte_value ? "DB" : "DW", initial);
    return own;
}

static void seg_emit_mmss_value(PartOutput *out, const char *source, int byte_value,
                                const char *quantity, int maximum, int start, int leading)
{
    emit_load_value(out, source, byte_value);
    parts_put(out, PART_PROC,
        "    CMP AX,%d\n"
        "    JBE PART_SEG_SPLIT_%s_OK\n"
        "    MOV AX,%d\n"
        "PART_SEG_SPLIT_%s_OK:\n", maximum, quantity, maximum, quantity);
    emit_numeric_region(out, start, 2, 10, leading);
}

static void emit_segment_custom_mmss(PartOutput *out, const PartChoice *part, int start)
{
    int byte_value = part->value[6];
    const char *minutes = seg_mmss_source(out, part->text[0], "PART_SEG_MINUTES", byte_value);
    const char *seconds;
    if (out->error) return;
    seconds = seg_mmss_source(out, part->text[1], "PART_SEG_SECONDS", byte_value);
    if (out->error) return;
    seg_emit_mmss_value(out, minutes, byte_value, "MINUTES", 99, start, part->value[2]);
    seg_emit_mmss_value(out, seconds, byte_value, "SECONDS", 59, start + 2, 0);
    parts_put(out, PART_WIRE, "分秒独立显示：分钟读取 %s（0～99），秒读取 %s（0～59）。\n",
              minutes, seconds);
}
