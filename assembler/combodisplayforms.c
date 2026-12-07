#include "combodisplayforms.h"

#include <stdio.h>
#include <string.h>

static const unsigned long limits[] = { 0, 9, 99, 999, 9999, 99999, 999999 };
static const char hex_glyphs[] = "0123456789ABCDEF";
static char capacity_error[128];

static int in_range(int value, int min, int max)
{
    return value >= min && value <= max;
}

int combo_display_window_layout(int first, int width, int offset, int digits)
{
    if (!in_range(first, 1, 6) || !in_range(width, 1, 7-first) ||
        !in_range(digits, 0, width) || !in_range(offset, 0, digits ? width-digits : 0)) return -1;
    return (first-1) | (width << 3) | (offset << 6) | (digits << 9);
}

int combo_var_display_range(int format, int *first, int *width, int *radix)
{
    if (!in_range(format, 1, COMBO_DISPLAY_DIGIT_MASK | COMBO_VAR_DISPLAY_HEX) ||
        !combo_display_range(format & COMBO_DISPLAY_DIGIT_MASK, first, width)) return 0;
    if (radix) *radix = (format & COMBO_VAR_DISPLAY_HEX) ? 16 : 10;
    return 1;
}

static const char *display_window(const ComboRule *rule, int *first, int *width, char frame[6])
{
    int offset, digits, i, radix = (rule->extra & COMBO_WINDOW_HEX) ? 16 : 10;
    unsigned value, max_value;
    if (!in_range(rule->extra, 0, COMBO_WINDOW_HEX | 0xFFF)) return "分区显示参数无效。";
    *first = rule->extra & 7;
    *width = (rule->extra >> 3) & 7;
    offset = (rule->extra >> 6) & 7;
    digits = (rule->extra >> 9) & 7;
    if (combo_display_window_layout(*first+1, *width, offset, digits) < 0)
        return "分区显示须位于 X1～X6，且内容应完整放在分区内。";
    if (radix == 16 && !digits) return "十六进制分区显示需要 1～6 位内容。";
    max_value = radix == 16 ? (1u << (4 * digits)) - 1u : (unsigned)limits[digits];
    if (rule->arg < 0 || (unsigned)rule->arg > max_value)
        return "分区显示数字超出指定内容位数。";
    if (!frame) return NULL;
    memset(frame, ' ', (size_t)*width);
    value = (unsigned)rule->arg;
    for (i = offset + digits - 1; i >= offset; --i) {
        frame[i] = hex_glyphs[value % (unsigned)radix];
        value /= (unsigned)radix;
    }
    return NULL;
}

const char *combo_display_window_validate(const ComboRule *rule)
{
    int first, width;
    return display_window(rule, &first, &width, NULL);
}

void combo_display_window_data(const ComboRule *rule, int index, TaskWriter *data)
{
    int first, width, i;
    char frame[6];
    if (display_window(rule, &first, &width, frame)) {
        data->ok = 0;
        return;
    }
    task_write(data, "C_WINDOW_%d DB %d,%d", index, first, width);
    for (i = 0; i < width; ++i) {
        if (frame[i] == ' ') task_write(data, ",0FFH");
        else task_write(data, ",%d", (int)(strchr(hex_glyphs, frame[i]) - hex_glyphs));
    }
    task_write(data, "\n");
}

void combo_display_window_emit(int index, TaskWriter *code)
{
    task_write(code, "    PUSH SI\n    LEA SI,C_WINDOW_%d\n    CALL C_WINDOW_SHOW\n    POP SI\n", index);
}

void combo_display_window_helper(TaskWriter *code)
{
    task_write(code,
        "\n; 数字帧按起始位、位数、各位数字存放，FFH 写为空白\n"
        "C_WINDOW_SHOW:\n"
        "    CMP C_FROZEN,0\n"
        "    JNE C_WINDOW_RETURN\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    XOR BX,BX\n"
        "    MOV BL,[SI]\n"
        "    LEA BX,DIGITS[BX]\n"
        "    XOR CX,CX\n"
        "    MOV CL,[SI+1]\n"
        "    ADD SI,2\n"
        "C_WINDOW_DIGIT:\n"
        "    CMP BYTE PTR [SI],0FFH\n"
        "    JNE C_WINDOW_NUMBER\n"
        "    MOV BYTE PTR [BX],0\n"
        "    JMP SHORT C_WINDOW_NEXT\n"
        "C_WINDOW_NUMBER:\n"
        "    MOV AL,[SI]\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [BX],AL\n"
        "C_WINDOW_NEXT:\n"
        "    INC SI\n"
        "    INC BX\n"
        "    LOOP C_WINDOW_DIGIT\n"
        "    POP CX\n"
        "    POP BX\n"
        "C_WINDOW_RETURN:\n"
        "    RET\n");
}

void combo_display_window_apply(ComboModel *model, const ComboRule *rule)
{
    int first, width, i;
    char frame[6];
    if (model->freeze || display_window(rule, &first, &width, frame)) return;
    for (i = 0; i < width; ++i)
        if (!(model->zone_frozen & (1u << (first + i))))
            model->digits[first + i] = frame[i];
}

void combo_display_window_describe(const ComboRule *rule, TaskWriter *report)
{
    int first, width;
    char frame[6];
    if (display_window(rule, &first, &width, frame)) return;
    if ((rule->extra >> 9) & 7)
        task_write(report, "X%d～X%d 显示%s [%.*s]", first+1, first+width,
                   (rule->extra & COMBO_WINDOW_HEX) ? "十六进制码" : "", width, frame);
    else
        task_write(report, "清空 X%d～X%d 的显示内容", first+1, first+width);
}

void combo_display_hold_action(const ComboRule *rule, TaskWriter *code)
{
    if (rule->extra == 0) {
        task_write(code, "    AND C_ZONE_HELD,0%02XH\n", (unsigned)rule->arg ^ 255u);
        return;
    }
    task_write(code, "    MOV AL,C_ZONE_HELD\n    %s AL,0%02XH\n    CALL C_ZONE_SET_HELD\n",
               rule->extra == 1 ? "OR" : "XOR", (unsigned)rule->arg);
}

void combo_display_hold_data(ComboAsm *assembly)
{
    task_write(&assembly->data, "C_ZONE_HELD DB 0\nC_ZONE_LATCH DB 6 DUP(0)\n");
    task_write(&assembly->init, "    MOV C_ZONE_HELD,0\n");
}

void combo_display_hold_helpers(const ComboPlan *plan, TaskWriter *code)
{
    task_write(code,
        "\n; 仅首次保持时记录这些位的当前段码，已熄灭的位记录空白\n"
        "C_ZONE_SET_HELD:\n"
        "    MOV AH,AL\n"
        "    XOR AL,C_ZONE_HELD\n"
        "    AND AL,AH\n"
        "    MOV C_ZONE_HELD,AH\n"
        "    JZ C_ZONE_CAP_DONE\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "%s"
        "    CMP C_BLINK,0\n"
        "    JE C_ZONE_CAP_START\n"
        "    MOV DL,3FH\n"
        "C_ZONE_CAP_START:\n"
        "    XOR BX,BX\n"
        "    MOV CX,6\n"
        "C_ZONE_CAP_LOOP:\n"
        "    SHR AL,1\n"
        "    JNC C_ZONE_CAP_NEXT\n"
        "    XOR AH,AH\n"
        "    TEST DL,1\n"
        "    JNZ C_ZONE_CAP_STORE\n"
        "    MOV AH,DIGITS[BX]\n"
        "C_ZONE_CAP_STORE:\n"
        "    MOV C_ZONE_LATCH[BX],AH\n"
        "C_ZONE_CAP_NEXT:\n"
        "    SHR DL,1\n"
        "    INC BX\n"
        "    LOOP C_ZONE_CAP_LOOP\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "C_ZONE_CAP_DONE:\n"
        "    RET\n",
        plan->zone_blink ? "    MOV DL,C_ZONE_HIDDEN\n" : "    XOR DL,DL\n");
    task_write(code,
        "\n; 扫描优先级为熄灭、保持画面、实时段码。DIGITS 始终保留实时内容\n"
        "C_ZONE_HOLD_REFRESH:\n"
        "    PUSH AX\n"
        "    MOV AL,C_ZONE_HELD\n"
        "%s"
        "    JNZ C_ZONE_HOLD_SCAN\n"
        "    POP AX\n"
        "    JMP SEG_REFRESH\n"
        "C_ZONE_HOLD_SCAN:\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "    PUSH SI\n"
        "    XOR SI,SI\n"
        "    MOV BX,01FEH\n"
        "    MOV CX,6\n"
        "C_ZONE_HOLD_SLOT:\n"
        "    MOV AL,0FFH\n"
        "    CALL PPI_WRITE_PA\n"
        "%s"
        "    MOV AL,DIGITS[SI]\n"
        "    TEST C_ZONE_HELD,BH\n"
        "    JZ C_ZONE_HOLD_OUTPUT\n"
        "    MOV AL,C_ZONE_LATCH[SI]\n"
        "C_ZONE_HOLD_OUTPUT:\n"
        "    CALL PPI_WRITE_PB\n"
        "    MOV AL,BL\n"
        "    CALL PPI_WRITE_PA\n"
        "    PUSH CX\n"
        "    MOV CX,SEG_DELAY_COUNT\n"
        "C_ZONE_HOLD_WAIT:\n"
        "    LOOP C_ZONE_HOLD_WAIT\n"
        "    POP CX\n"
        "    INC SI\n"
        "    SHL BH,1\n"
        "    ROL BL,1\n"
        "    LOOP C_ZONE_HOLD_SLOT\n"
        "    CALL SEG_BLANK\n"
        "    POP SI\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n",
        plan->zone_blink ? "    OR AL,C_ZONE_HIDDEN\n" : "    OR AL,AL\n",
        plan->zone_blink ? "    XOR AL,AL\n    TEST C_ZONE_HIDDEN,BH\n    JNZ C_ZONE_HOLD_OUTPUT\n" : "");
}

void combo_model_visible_frame(const ComboModel *model, char frame[7])
{
    unsigned i;
    for (i = 0; i < 6u; ++i) {
        unsigned bit = 1u << i;
        if (model->dark || (model->zone_hidden & bit)) frame[i] = ' ';
        else if (model->zone_held & bit) frame[i] = model->held_digits[i];
        else frame[i] = model->digits[i];
    }
    frame[6] = '\0';
}

void combo_display_hold_apply(ComboModel *model, unsigned mask, int operation)
{
    unsigned old = model->zone_held, next, capture, i;
    char frame[7];
    if (operation == 0) next = old & ~mask;
    else if (operation == 1) next = old | mask;
    else next = old ^ mask;
    capture = next & ~old;
    if (capture) {
        combo_model_visible_frame(model, frame);
        for (i = 0; i < 6u; ++i)
            if (capture & (1u << i)) model->held_digits[i] = frame[i];
    }
    model->zone_held = next;
}

static int digit_input_fields(const ComboRule *rule, int *value, int *length, int *width)
{
    if (!in_range(rule->arg, 0, 0x7FF)) return 0;
    *value = rule->arg & 15;
    *length = (rule->arg >> 4) & 15;
    *width = (rule->arg >> 8) & 7;
    return in_range(*value, 1, COMBO_VAR_LIMIT) &&
           in_range(*length, 1, COMBO_VAR_LIMIT) && *value != *length &&
           in_range(*width, 1, 6);
}

const char *combo_digit_input_validate(const ComboRule *rule)
{
    int value, length, width;
    if (!digit_input_fields(rule, &value, &length, &width))
        return "数字输入须使用两个不同的变量槽，位数为 1～6。";
    if (!in_range(rule->extra, 0, 65535) || (unsigned)rule->extra > limits[width])
        return "数字输入上限应在 0～65535 内，且不超过指定的位数。";
    return NULL;
}

unsigned combo_digit_input_slots(const ComboRule *rule)
{
    int value, length, width;
    if (!digit_input_fields(rule, &value, &length, &width)) return 0;
    return (1u << (value-1)) | (1u << (length-1));
}

void combo_digit_input_emit(const ComboRule *rule, int index, TaskWriter *code)
{
    int value, length, width;
    if (!digit_input_fields(rule, &value, &length, &width)) {
        code->ok = 0;
        return;
    }
    task_write(code,
        "    CMP C_KEY,9\n"
        "    JA C_DIGIT_INPUT_END_%d\n"
        "    CMP C_VAR_%d,%d\n"
        "    JAE C_DIGIT_INPUT_END_%d\n"
        "    MOV AX,C_VAR_%d\n"
        "    MOV BX,10\n"
        "    MUL BX\n"
        "    OR DX,DX\n"
        "    JNZ C_DIGIT_INPUT_END_%d\n"
        "    XOR BX,BX\n"
        "    MOV BL,C_KEY\n"
        "    ADD AX,BX\n"
        "    JC C_DIGIT_INPUT_END_%d\n"
        "    CMP AX,%d\n"
        "    JA C_DIGIT_INPUT_END_%d\n"
        "    MOV C_VAR_%d,AX\n"
        "    INC C_VAR_%d\n"
        "C_DIGIT_INPUT_END_%d:\n",
        index, length, width, index, value, index, index, rule->extra, index,
        value, length, index);
}

void combo_digit_input_apply(ComboModel *model, const ComboRule *rule)
{
    int value, length, width;
    unsigned long next;
    if (model->last_key > 9u || !digit_input_fields(rule, &value, &length, &width) ||
        model->values[length-1] >= (unsigned)width) return;
    next = 10ul * model->values[value-1] + model->last_key;
    if (next > (unsigned)rule->extra) return;
    model->values[value-1] = (unsigned)next;
    ++model->values[length-1];
}

void combo_digit_input_describe(const ComboRule *rule, TaskWriter *report)
{
    int value, length, width;
    if (digit_input_fields(rule, &value, &length, &width))
        task_write(report, "键入最多 %d 位数字至 V%d，V%d 保存位数，上限 %d",
                   width, value, length, rule->extra);
}

static ComboRule *add_rule(ComboSpec *spec, int event, int event_arg, int action, int arg, int extra)
{
    ComboRule *rule = &spec->rule[spec->rows++];
    memset(rule, 0, sizeof(*rule));
    rule->event = event;
    rule->event_arg = event_arg;
    rule->action = action;
    rule->arg = arg;
    rule->extra = extra;
    return rule;
}

static const char *require_capacity(const ComboSpec *spec, int needed)
{
    if (!in_range(spec->rows, 0, COMBO_LIMIT)) return "当前组合题的规则数量无效。";
    if (needed <= COMBO_LIMIT - spec->rows) return NULL;
    sprintf(capacity_error, "此功能需要 %d 条规则，当前还能添加 %d 条。", needed, COMBO_LIMIT - spec->rows);
    return capacity_error;
}

static unsigned reserve_names(const ComboSpec *spec)
{
    unsigned used = combo_used_vars(spec);
    int i;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if (spec->var_name[i][0]) used |= 1u << i;
    return used;
}

static int reserve_slot(unsigned *used)
{
    int i;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        unsigned bit = 1u << i;
        if (*used & bit) continue;
        *used |= bit;
        return i+1;
    }
    return 0;
}

static int valid_region(int first, int width)
{
    return in_range(first, 1, 6) && in_range(width, 1, 7 - first);
}

static ComboRule *scroll_frame(ComboSpec *spec, const ComboDisplayScroll *scroll,
                               int event, int event_arg, int phase)
{
    int last = scroll->width - scroll->content_width;
    int offset = phase > last ? 2 * last - phase : phase;
    int layout;
    if (scroll->direction < 0) offset = last - offset;
    layout = combo_display_window_layout(scroll->first, scroll->width, offset, scroll->content_width);
    return add_rule(spec, event, event_arg, CA_DISPLAY_WINDOW, scroll->content, layout);
}

const char *combo_display_scroll_expand(ComboSpec *spec, const ComboDisplayScroll *scroll, int *stage_slot)
{
    const char *error;
    ComboRule *rule;
    unsigned used;
    int stage = 0, last, bound, watch_from, i, needed;
    if (!spec || !scroll) return "缺少分区滚动设置。";
    if (!valid_region(scroll->first, scroll->width) ||
        !in_range(scroll->content_width, 1, scroll->width))
        return "滚动数字及其分区须完整位于 X1～X6。";
    if (scroll->content < 0 || (unsigned)scroll->content > limits[scroll->content_width])
        return "滚动数字超出指定内容位数。";
    if (!in_range(scroll->period_ms, 1, 65535)) return "移动间隔应为 1～65535 毫秒。";
    if (scroll->direction != 1 && scroll->direction != -1)
        return "滚动方向填 1 向右或 -1 向左。";
    if (!in_range(scroll->mode, COMBO_SCROLL_HOLD, COMBO_SCROLL_BOUNCE))
        return "滚动方式填 0 保持、1 循环或 2 往返。";
    if (!in_range(scroll->reset_key, -1, 15)) return "复位键填 -1 或 0～F。";

    last = scroll->width - scroll->content_width;
    bound = last && scroll->mode == COMBO_SCROLL_BOUNCE ? 2 * last - 1 : last;
    watch_from = scroll->mode == COMBO_SCROLL_HOLD ? 1 : 0;
    needed = 1;
    if (last) needed += 1 + bound - watch_from + 1;
    if (scroll->reset_key >= 0) needed += last ? 2 : 1;
    error = require_capacity(spec, needed);
    if (error) return error;
    if (last) {
        used = reserve_names(spec);
        stage = reserve_slot(&used);
        if (!stage) return "分区滚动需要一个未占用的变量槽。";
        strcpy(spec->var_name[stage-1], "滚动位置");
    }
    scroll_frame(spec, scroll, CE_BOOT, 0, 0);
    if (last) {
        add_rule(spec, CE_PERIOD, scroll->period_ms, CA_VAR_STEP_LIMIT, stage,
                 scroll->mode == COMBO_SCROLL_HOLD ? bound : -bound);
        for (i = watch_from; i <= bound; ++i) {
            rule = scroll_frame(spec, scroll, CE_VAR_CHANGED, stage, i);
            rule->condition = CC_VAR_EQ;
            rule->condition_arg = (stage << 16) | i;
        }
    }
    if (scroll->reset_key >= 0) {
        if (last) add_rule(spec, CE_KEY, scroll->reset_key, CA_VAR_SET, stage, 0);
        scroll_frame(spec, scroll, last ? CE_CHAIN : CE_KEY, last ? 0 : scroll->reset_key, 0);
    }
    if (stage_slot) *stage_slot = stage;
    return NULL;
}

const char *combo_display_scroll_append(ComboSpec *spec, const ComboDisplayScroll *scroll, int *stage_slot)
{
    const char *error;
    ComboSpec candidate;
    ComboPlan plan;
    int stage;
    if (!spec) return "缺少组合规则。";
    candidate = *spec;
    error = combo_display_scroll_expand(&candidate, scroll, &stage);
    if (!error) error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    if (stage_slot) *stage_slot = stage;
    return NULL;
}

const char *combo_digit_form_expand(ComboSpec *spec, const ComboDigitForm *form,
                                  int *value_slot, int *length_slot, int *result_slot)
{
    const char *error;
    unsigned used;
    int value, length, result, mask, packed;
    ComboRule *confirm;
    if (!spec || !form) return "缺少数字输入设置。";
    if (!valid_region(form->first, form->width)) return "数字输入分区须位于 X1～X6。";
    if (!in_range(form->maximum, 0, 65535) || (unsigned)form->maximum > limits[form->width])
        return "数字输入上限应在 0～65535 内，且不超过指定的位数。";
    if (!in_range(form->confirm_key, 10, 15) || !in_range(form->clear_key, 10, 15) ||
        form->confirm_key == form->clear_key)
        return "确认键和清除键须分别选用 A～F 中的不同按键。";
    if (!in_range(form->require_full, 0, 1) ||
        !in_range(form->result_slot, 0, COMBO_VAR_LIMIT))
        return "确认方式或结果变量槽无效。";
    error = require_capacity(spec, 6);
    if (error) return error;
    used = reserve_names(spec);
    result = form->result_slot;
    if (result) used |= 1u << (result-1);
    value = reserve_slot(&used);
    length = reserve_slot(&used);
    if (!result) result = reserve_slot(&used);
    if (!value || !length || !result) return "数字输入需要不同的输入值、输入位数和确认值变量槽。";
    strcpy(spec->var_name[value-1], "输入值");
    strcpy(spec->var_name[length-1], "输入位数");
    if (!spec->var_name[result-1][0]) strcpy(spec->var_name[result-1], "确认值");

    mask = ((1 << form->width) - 1) << (form->first-1);
    packed = value | (length << 4) | (form->width << 8);
    add_rule(spec, CE_BOOT, 0, CA_VAR_SHOW, value, mask);
    add_rule(spec, CE_KEY_ANY, 0, CA_DIGIT_INPUT, packed, form->maximum);
    add_rule(spec, CE_VAR_CHANGED, value, CA_VAR_SHOW, value, mask);
    confirm = add_rule(spec, CE_KEY, form->confirm_key, CA_VAR_COPY, result, value);
    confirm->condition = form->require_full ? CC_VAR_EQ : CC_VAR_GE;
    confirm->condition_arg = (length << 16) | (form->require_full ? form->width : 1);
    add_rule(spec, CE_KEY, form->clear_key, CA_VAR_SET, value, 0);
    add_rule(spec, CE_CHAIN, 0, CA_VAR_SET, length, 0);
    if (value_slot) *value_slot = value;
    if (length_slot) *length_slot = length;
    if (result_slot) *result_slot = result;
    return NULL;
}

const char *combo_digit_form_append(ComboSpec *spec, const ComboDigitForm *form,
                                  int *value_slot, int *length_slot, int *result_slot)
{
    const char *error;
    ComboSpec candidate;
    ComboPlan plan;
    int value, length, result;
    if (!spec) return "缺少组合规则。";
    candidate = *spec;
    error = combo_digit_form_expand(&candidate, form, &value, &length, &result);
    if (!error) error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    if (value_slot) *value_slot = value;
    if (length_slot) *length_slot = length;
    if (result_slot) *result_slot = result;
    return NULL;
}
