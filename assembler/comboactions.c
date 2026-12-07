#include "combo.h"
#include "comboarith.h"
#include "comboclocks.h"
#include "combodelays.h"
#include "comboperiodicasm.h"
#include "combodisplayforms.h"
#include "combovars.h"

/* Reuse the matrix scanner which leaves the LED port untouched. */
void task_write_led_key_data(TaskWriter *data);
void task_write_led_key(TaskWriter *code, int key, int raw);

static void write_display_guard(TaskWriter *code, int index, int uses_adc)
{
    task_write(code, "    CMP C_FROZEN,0\n    JNE C_ACT_END_%d\n", index);
    if (uses_adc)
        task_write(code, "    CMP C_ADC_VALID,0\n    JE C_ACT_END_%d\n", index);
}

static void write_display_text(TaskWriter *data, const ComboRule *rule, int index)
{
    int i, digit[6], value = rule->arg;
    for (i = rule->extra; i > 0; i--) {
        digit[i - 1] = value % 10;
        value /= 10;
    }
    task_write(data, "C_TEXT_%d DB ", index);
    for (i = 0; i < 6; i++) {
        if (i) task_write(data, ",");
        if (i < rule->extra) task_write(data, "%d", digit[i]);
        else task_write(data, "0FFH");
    }
    task_write(data, "\n");
}

static void write_display(TaskWriter *code, const ComboRule *rule, int index)
{
    int start, width, radix = 10;
    write_display_guard(code, index,
        rule->action == CA_DISPLAY_ADC || rule->action == CA_DISPLAY_ADC_AT ||
        rule->action == CA_DISPLAY_ADC_HEX_AT);
    switch (rule->action) {
    case CA_DISPLAY_TIME:
        task_write(code, "    MOV AX,C_TVAL\n    CALL SEG_SHOW_MMSS\n");
        break;
    case CA_DISPLAY_ADC:
        task_write(code, "    MOV AL,C_ADC_VALUE\n    CALL SEG_SHOW_U8\n");
        break;
    case CA_DISPLAY_VALUE:
        task_write(code, "    MOV AX,C_VALUE\n    CALL C_SHOW_DECIMAL\n");
        break;
    case CA_DISPLAY_CLEAR:
        task_write(code, "    CALL SEG_CLEAR\n");
        break;
    case CA_DISPLAY_TIME_AT:
        task_write(code, "    MOV AX,C_TVAL\n    LEA SI,DIGITS+%d\n    CALL C_SHOW_TIME_AT\n",
                   rule->arg - 1);
        break;
    case CA_DISPLAY_ADC_AT:
    case CA_DISPLAY_VALUE_AT:
    case CA_DISPLAY_SECONDS_AT:
        if (rule->action == CA_DISPLAY_ADC_AT)
            task_write(code, "    XOR AH,AH\n    MOV AL,C_ADC_VALUE\n");
        else task_write(code, "    MOV AX,%s\n", rule->action == CA_DISPLAY_VALUE_AT ? "C_VALUE" : "C_TVAL");
        task_write(code, "    LEA SI,DIGITS+%d\n    MOV CX,%d\n    CALL C_SHOW_DECIMAL_AT\n",
                   rule->arg + rule->extra - 2, rule->extra);
        break;
    case CA_DISPLAY_ADC_HEX_AT:
        task_write(code, "    MOV AL,C_ADC_VALUE\n    LEA SI,DIGITS+%d\n    CALL C_SHOW_HEX_AT\n",
                   rule->arg - 1);
        break;
    case CA_VAR_SHOW:
    case CA_CLOCK_SHOW:
        if (rule->action == CA_VAR_SHOW)
            combo_var_display_range(rule->extra, &start, &width, &radix);
        else
            combo_display_range(rule->extra, &start, &width);
        task_write(code, rule->action == CA_VAR_SHOW ? "    MOV AX,C_VAR_%d\n" : "    MOV AX,C_T%d_VALUE\n",
                   rule->arg);
        task_write(code, "    LEA SI,DIGITS+%d\n    MOV CX,%d\n    CALL %s\n",
                   start + width - 1, width, radix == 16 ? "C_SHOW_VAR_HEX_AT" : "C_SHOW_DECIMAL_AT");
        break;
    }
    task_write(code, "C_ACT_END_%d:\n", index);
}

static void write_led(TaskWriter *code, const ComboRule *rule, int index)
{
    static const char *const bit_ops[] = {"AND", "OR", "XOR"};
    switch (rule->action) {
    case CA_LED_SET:
        task_write(code, "    MOV AL,0%02XH\n", (unsigned)rule->arg);
        break;
    case CA_LED_ADC:
        task_write(code,
            "    CMP C_ADC_VALID,0\n"
            "    JE C_ACT_END_%d\n"
            "    MOV AL,C_ADC_VALUE\n", index);
        break;
    case CA_LED_SHIFT:
    case CA_LED_SHIFT_ZERO:
        task_write(code,
            "    MOV AL,C_LED\n"
            "    MOV CL,%d\n"
            "    %s AL,CL\n",
            rule->arg < 0 ? -rule->arg : rule->arg,
            rule->action == CA_LED_SHIFT_ZERO ? (rule->arg < 0 ? "SHR" : "SHL") :
                                               (rule->arg < 0 ? "ROR" : "ROL"));
        break;
    case CA_LED_SWITCH:
        task_write(code, "    MOV AL,C_SW\n");
        break;
    case CA_LED_BITS:
        task_write(code, "    MOV AL,C_LED\n    %s AL,0%02XH\n", bit_ops[rule->extra],
                   (unsigned)(rule->extra == 0 ? rule->arg ^ 255 : rule->arg));
        break;
    }
    task_write(code, "    MOV C_LED,AL\n    CALL PPI_WRITE_PB\n");
    if (rule->action == CA_LED_ADC) task_write(code, "C_ACT_END_%d:\n", index);
}

static void write_toggle(TaskWriter *code, const char *name, int operation)
{
    if (operation == 2) task_write(code, "    XOR %s,1\n", name);
    else task_write(code, "    MOV %s,%d\n", name, operation);
}

static void write_zone_toggle(TaskWriter *code, const char *name, int mask, int operation)
{
    const char *instruction = operation == 0 ? "AND" : operation == 1 ? "OR" : "XOR";
    unsigned bits = (unsigned)(operation == 0 ? mask ^ 255 : mask);
    task_write(code, "    %s %s,0%02XH\n", instruction, name, bits);
}

static int writes_digits(int action)
{
    switch (action) {
    case CA_DISPLAY_TIME: case CA_DISPLAY_ADC: case CA_DISPLAY_VALUE:
    case CA_DISPLAY_TEXT: case CA_DISPLAY_CLEAR:
    case CA_DISPLAY_TIME_AT: case CA_DISPLAY_ADC_AT: case CA_DISPLAY_VALUE_AT:
    case CA_DISPLAY_SECONDS_AT: case CA_DISPLAY_ADC_HEX_AT: case CA_DISPLAY_SHIFT:
    case CA_VAR_SHOW: case CA_CLOCK_SHOW: case CA_DISPLAY_WINDOW:
        return 1;
    }
    return 0;
}

static void write_user_call(TaskWriter *code, int id)
{
    task_write(code,
        "    PUSHF\n"
        "    PUSH AX\n    PUSH BX\n    PUSH CX\n    PUSH DX\n"
        "    PUSH SI\n    PUSH DI\n    PUSH BP\n    PUSH DS\n    PUSH ES\n"
        "    CALL C_USER_%d\n"
        "    POP ES\n    POP DS\n    POP BP\n    POP DI\n    POP SI\n"
        "    POP DX\n    POP CX\n    POP BX\n    POP AX\n"
        "    POPF\n", id);
}

static void write_limited_step(TaskWriter *code, const ComboRule *rule, int index)
{
    const int slot = rule->arg;
    const unsigned limit = (unsigned)(rule->extra < 0 ? -rule->extra : rule->extra);
    const unsigned reset = rule->extra < 0 ? 0u : limit;
    task_write(code,
        "    CMP C_VAR_%d,%u\n"
        "    JB C_LIMIT_INC_%d\n"
        "    MOV C_VAR_%d,%u\n"
        "    JMP SHORT C_LIMIT_END_%d\n"
        "C_LIMIT_INC_%d:\n"
        "    INC C_VAR_%d\n"
        "C_LIMIT_END_%d:\n", slot, limit, index, slot, reset, index, index, slot, index);
}

void combo_action(const ComboRule *rule, int index, const ComboPlan *plan, ComboAsm *assembly)
{
    TaskWriter *code = &assembly->main;
    int keep_frozen = plan->zone_freeze && writes_digits(rule->action);
    if (keep_frozen) task_write(code, "    CALL C_ZONE_SAVE\n");
    switch (rule->action) {
    case CA_TIMER_START:
    case CA_TIMER_RESET:
        task_write(code,
            "    MOV C_TVAL,C_TFIRST\n"
            "    MOV C_TSTATE,%d\n"
            "    MOV C_TDONE,0\n"
            "    INC C_TIMER_EPOCH\n", rule->action == CA_TIMER_START ? 1 : 0);
        break;
    case CA_TIMER_PAUSE:
        task_write(code, "    CALL C_TOGGLE_PAUSE\n");
        break;
    case CA_TIMER_STEP:
        task_write(code, "    CALL C_STEP_TIMER\n");
        break;
    case CA_TIMER_STOP:
        task_write(code, "    MOV AL,%d\n    CALL C_STOP_TIMER\n", rule->arg);
        break;
    case CA_DISPLAY_TIME:
    case CA_DISPLAY_ADC:
    case CA_DISPLAY_VALUE:
    case CA_DISPLAY_CLEAR:
    case CA_DISPLAY_TIME_AT:
    case CA_DISPLAY_ADC_AT:
    case CA_DISPLAY_VALUE_AT:
    case CA_DISPLAY_SECONDS_AT:
    case CA_DISPLAY_ADC_HEX_AT:
    case CA_VAR_SHOW:
    case CA_CLOCK_SHOW:
        write_display(code, rule, index);
        break;
    case CA_DISPLAY_TEXT:
        task_write(code, "    MOV SI,OFFSET C_TEXT_%d\n    CALL C_SHOW_FIXED\n", index);
        break;
    case CA_DISPLAY_FREEZE:
        write_toggle(code, "C_FROZEN", rule->arg);
        break;
    case CA_DISPLAY_BLINK:
        write_toggle(code, "C_BLINK", rule->arg);
        break;
    case CA_ZONE_BLINK:
        write_zone_toggle(code, "C_ZONE_HIDDEN", rule->arg, rule->extra);
        break;
    case CA_ZONE_FREEZE:
        write_zone_toggle(code, "C_ZONE_FROZEN", rule->arg, rule->extra);
        break;
    case CA_ZONE_HOLD_VISIBLE:
        combo_display_hold_action(rule, code);
        break;
    case CA_DISPLAY_SHIFT:
        task_write(code, "    MOV AX,0%04XH\n    CALL C_SHIFT_DISPLAY\n",
                   (unsigned)rule->extra * 256u + ((unsigned)rule->arg & 255u));
        break;
    case CA_LED_SET:
    case CA_LED_ADC:
    case CA_LED_SHIFT:
    case CA_LED_SWITCH:
    case CA_LED_SHIFT_ZERO:
    case CA_LED_BITS:
        write_led(code, rule, index);
        break;
    case CA_VALUE_SET:
        task_write(code, "    MOV C_VALUE,%u\n", (unsigned)rule->arg);
        break;
    case CA_VALUE_ADD:
        if (rule->arg < 0)
            task_write(code, "    SUB C_VALUE,%u\n    JNC C_ACT_END_%d\n    MOV C_VALUE,0\n",
                (unsigned)-rule->arg, index);
        else task_write(code, "    ADD C_VALUE,%u\n    JNC C_ACT_END_%d\n    MOV C_VALUE,0FFFFH\n",
            (unsigned)rule->arg, index);
        task_write(code, "C_ACT_END_%d:\n", index);
        break;
    case CA_VALUE_ADC:
        task_write(code, "    CMP C_ADC_VALID,0\n    JE C_ACT_END_%d\n"
                         "    XOR AH,AH\n    MOV AL,C_ADC_VALUE\n    MOV C_VALUE,AX\n"
                         "C_ACT_END_%d:\n", index, index);
        break;
    case CA_VALUE_SWITCH:
        task_write(code, "    XOR AH,AH\n    MOV AL,C_SW\n    MOV C_VALUE,AX\n");
        break;
    case CA_FLAG_SET:
        task_write(code, "    MOV C_FLAG,%d\n", rule->arg);
        break;
    case CA_FLAG_TOGGLE:
        task_write(code, "    XOR C_FLAG,1\n");
        break;
    case CA_USER_CALL:
        write_user_call(code, rule->arg);
        break;
    case CA_PIT_WAVE:
        task_write(code, "    MOV AX,0%04XH\n    CALL PIT_MODE3\n",
                   combo_pit_reload((unsigned)rule->arg));
        break;
    case CA_VAR_STEP_LIMIT:
        write_limited_step(code, rule, index);
        break;
    case CA_VAR_ARITHMETIC:
        combo_arith_emit(code, rule->arg, rule->extra, index);
        break;
    case CA_DELAY_ARM:
        combo_delay_emit_arm((unsigned)rule->arg, (unsigned)rule->extra, plan->tick_ms, code);
        break;
    case CA_DELAY_ARM_FULL:
        combo_delay_emit_arm_full((unsigned)rule->arg, (unsigned)rule->extra, plan->reload, code);
        break;
    case CA_DELAY_CANCEL:
        combo_delay_emit_cancel((unsigned)rule->arg, code);
        break;
    case CA_PERIODIC_ARM:
        combo_periodic_emit_arm((unsigned)rule->arg, rule->extra, plan->reload, code);
        break;
    case CA_PERIODIC_PAUSE:
        combo_periodic_emit_control((unsigned)rule->arg, rule->extra, code);
        break;
    case CA_PERIODIC_CANCEL:
        combo_periodic_emit_cancel((unsigned)rule->arg, code);
        break;
    case CA_DISPLAY_WINDOW:
        combo_display_window_emit(index, code);
        break;
    case CA_DIGIT_INPUT:
        combo_digit_input_emit(rule, index, code);
        break;
    case CA_VAR_SET: case CA_VAR_ADD: case CA_VAR_ADC: case CA_VAR_MAX_ADC: case CA_VAR_COPY:
    case CA_VAR_ACC_ADC: case CA_VAR_DIV: case CA_VAR_EXPORT: case CA_VAR_TO_DAC:
        combo_var_action(rule, index, code);
        break;
    case CA_CLOCK_START: case CA_CLOCK_PAUSE: case CA_CLOCK_RESET:
        combo_clock_action(rule, code);
        break;
    default:
        code->ok = 0;
        break;
    }
    if (keep_frozen) task_write(code, "    CALL C_ZONE_KEEP_FROZEN\n");
}

void combo_action_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly)
{
    TaskWriter *data = &assembly->data;
    int i;
    task_write(data, "C_VALUE DW 0\nC_FLAG DB 0\n");
    if (plan->timer) {
        task_write(data,
            "C_TFIRST EQU %d\nC_TLAST EQU %d\n"
            "C_TVAL DW C_TFIRST\nC_TSTATE DB 0\nC_TDONE DB 0\n"
            "C_TIMER_EPOCH DW 0\nC_TIMER_PHASE DW 0\n",
            spec->timer_first, spec->timer_last);
        task_write(&assembly->init, "    MOV C_TIMER_EPOCH,0\n    MOV C_TIMER_PHASE,0\n");
    }
    if (plan->display)
        task_write(data, "C_BLINK DB 0\nC_FROZEN DB 0\n");
    if (plan->zone_blink) {
        task_write(data, "C_ZONE_HIDDEN DB 0\n");
        task_write(&assembly->init, "    MOV C_ZONE_HIDDEN,0\n");
    }
    if (plan->zone_freeze) {
        task_write(data, "C_ZONE_FROZEN DB 0\n");
        task_write(&assembly->init, "    MOV C_ZONE_FROZEN,0\n");
    }
    if ((plan->zone_blink && !plan->zone_hold) || plan->zone_freeze)
        task_write(data, "C_ZONE_SAVED DB 6 DUP(0)\n");
    if (plan->zone_hold) combo_display_hold_data(assembly);
    if (plan->led) {
        task_write(data, "C_LED DB 0\n");
        if (plan->key) task_write_led_key_data(data);
    }
    for (i = 0; i < spec->rows; i++) {
        if (spec->rule[i].action == CA_DISPLAY_TEXT) write_display_text(data, &spec->rule[i], i);
        else if (spec->rule[i].action == CA_DISPLAY_WINDOW)
            combo_display_window_data(&spec->rule[i], i, data);
    }
}

static int action_used(const ComboSpec *spec, int action)
{
    int i;
    for (i = 0; i < spec->rows; i++)
        if (spec->rule[i].action == action) return 1;
    return 0;
}

static void write_timer_step(TaskWriter *code)
{
    task_write(code,
        "\n; 每次走一步，到达终点时仅登记一次事件\n"
        "C_STEP_TIMER:\n"
        "    CMP C_TSTATE,1\n"
        "    JNE C_STEP_RETURN\n"
        "    MOV AX,C_TVAL\n"
        "    CMP AX,C_TLAST\n"
        "    JE C_STEP_DONE\n"
        "    JB C_STEP_UP\n"
        "    DEC AX\n"
        "    JMP SHORT C_STEP_SAVE\n"
        "C_STEP_UP:\n"
        "    INC AX\n"
        "C_STEP_SAVE:\n"
        "    MOV C_TVAL,AX\n"
        "    CMP AX,C_TLAST\n"
        "    JNE C_STEP_RETURN\n"
        "C_STEP_DONE:\n"
        "    MOV C_TSTATE,3\n"
        "    MOV C_TDONE,1\n"
        "C_STEP_RETURN:\n"
        "    RET\n");
}

static void write_pause(TaskWriter *code)
{
    task_write(code,
        "\nC_TOGGLE_PAUSE:\n"
        "    CMP C_TSTATE,1\n"
        "    JNE C_PAUSE_CHECK\n"
        "    MOV C_TSTATE,2\n"
        "    RET\n"
        "C_PAUSE_CHECK:\n"
        "    CMP C_TSTATE,2\n"
        "    JNE C_PAUSE_RETURN\n"
        "    MOV C_TSTATE,1\n"
        "    INC C_TIMER_PHASE\n"
        "C_PAUSE_RETURN:\n"
        "    RET\n");
}

static void write_stop(TaskWriter *code)
{
    task_write(code,
        "\nC_STOP_TIMER:\n"
        "    CMP C_TSTATE,1\n"
        "    JE C_STOP_ACTIVE\n"
        "    CMP C_TSTATE,2\n"
        "    JNE C_STOP_RETURN\n"
        "C_STOP_ACTIVE:\n"
        "    MOV C_TSTATE,3\n"
        "    MOV C_TDONE,AL\n"
        "C_STOP_RETURN:\n"
        "    RET\n");
}

static void write_fixed_display(TaskWriter *code)
{
    task_write(code,
        "\n; 六字节内容，FFH 对应空白\n"
        "C_SHOW_FIXED:\n"
        "    CMP C_FROZEN,0\n"
        "    JNE C_FIXED_RETURN\n"
        "    LEA BX,DIGITS\n"
        "    MOV CX,6\n"
        "C_FIXED_DIGIT:\n"
        "    MOV AL,[SI]\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [BX],AL\n"
        "    INC SI\n"
        "    INC BX\n"
        "    LOOP C_FIXED_DIGIT\n"
        "C_FIXED_RETURN:\n"
        "    RET\n");
}

static void write_decimal(TaskWriter *code, int show_full, const ComboSpec *spec)
{
    int i;
    if (show_full)
        task_write(code,
            "\n; AX 为 0～65535，显示五位十进制\n"
            "C_SHOW_DECIMAL:\n"
            "    CALL SEG_CLEAR\n"
            "    LEA SI,DIGITS+4\n"
            "    MOV CX,5\n");
    task_write(code,
        "C_SHOW_DECIMAL_AT:\n"
        "    MOV BX,10\n"
        "C_DEC_DIGIT:\n"
        "    XOR DX,DX\n"
        "    DIV BX\n"
        "    PUSH AX\n"
        "    MOV AL,DL\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [SI],AL\n"
        "    POP AX\n"
        "    DEC SI\n"
        "    LOOP C_DEC_DIGIT\n"
        "    RET\n");
    for (i = 0; i < spec->rows; ++i) {
        if (spec->rule[i].action == CA_VAR_SHOW && (spec->rule[i].extra & COMBO_VAR_DISPLAY_HEX)) {
            task_write(code, "\nC_SHOW_VAR_HEX_AT:\n    MOV BX,16\n    JMP SHORT C_DEC_DIGIT\n");
            break;
        }
    }
}

static void write_time_at(TaskWriter *code)
{
    task_write(code,
        "\n; 保留其余灯位，只在指定四位写入分秒\n"
        "C_SHOW_TIME_AT:\n"
        "    XOR DX,DX\n"
        "    MOV BX,60\n"
        "    DIV BX\n"
        "    INC SI\n"
        "    PUSH SI\n"
        "    PUSH DX\n"
        "    MOV CX,2\n"
        "    CALL C_SHOW_DECIMAL_AT\n"
        "    POP AX\n"
        "    POP SI\n"
        "    ADD SI,2\n"
        "    MOV CX,2\n"
        "    JMP C_SHOW_DECIMAL_AT\n");
}

static void write_hex_at(TaskWriter *code)
{
    task_write(code,
        "\nC_SHOW_HEX_AT:\n"
        "    PUSH AX\n"
        "    MOV CL,4\n"
        "    SHR AL,CL\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [SI],AL\n"
        "    POP AX\n"
        "    AND AL,0FH\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [SI+1],AL\n"
        "    RET\n");
}

/* AL is the signed step, AH is the wrap flag. Segment code 0 is blank. */
static void write_shift_display(TaskWriter *code)
{
    task_write(code,
        "\nC_SHIFT_DISPLAY:\n"
        "    CMP C_FROZEN,0\n"
        "    JNE C_SHIFT_RETURN\n"
        "    LEA SI,DIGITS\n"
        "    MOV DH,AH\n"
        "    XOR CH,CH\n"
        "    MOV CL,AL\n"
        "    TEST CL,80H\n"
        "    JNZ C_SHIFT_LEFT_SETUP\n"
        "C_SHIFT_RIGHT:\n"
        "    MOV DL,[SI+5]\n"
        "    MOV BX,5\n"
        "C_SHIFT_RIGHT_COPY:\n"
        "    MOV AL,[BX+SI-1]\n"
        "    MOV [BX+SI],AL\n"
        "    DEC BX\n"
        "    JNZ C_SHIFT_RIGHT_COPY\n"
        "    TEST DH,DH\n"
        "    JNZ C_SHIFT_RIGHT_STORE\n"
        "    XOR DL,DL\n"
        "C_SHIFT_RIGHT_STORE:\n"
        "    MOV [SI],DL\n"
        "    LOOP C_SHIFT_RIGHT\n"
        "    RET\n"
        "C_SHIFT_LEFT_SETUP:\n"
        "    NEG CL\n"
        "C_SHIFT_LEFT:\n"
        "    MOV DL,[SI]\n"
        "    XOR BX,BX\n"
        "C_SHIFT_LEFT_COPY:\n"
        "    MOV AL,[BX+SI+1]\n"
        "    MOV [BX+SI],AL\n"
        "    INC BX\n"
        "    CMP BX,5\n"
        "    JB C_SHIFT_LEFT_COPY\n"
        "    TEST DH,DH\n"
        "    JNZ C_SHIFT_LEFT_STORE\n"
        "    XOR DL,DL\n"
        "C_SHIFT_LEFT_STORE:\n"
        "    MOV [SI+5],DL\n"
        "    LOOP C_SHIFT_LEFT\n"
        "C_SHIFT_RETURN:\n"
        "    RET\n");
}

static void write_user_hooks(const ComboSpec *spec, TaskWriter *code)
{
    int i, used[COMBO_HOOK_LIMIT + 1] = {0};
    for (i = 0; i < spec->rows; i++)
        if (spec->rule[i].action == CA_USER_CALL) used[spec->rule[i].arg] = 1;
    for (i = 1; i <= COMBO_HOOK_LIMIT; i++) {
        if (!used[i]) continue;
        task_write(code,
            "\nC_USER_%d PROC NEAR\n"
            "    ; DS 指向数据段。用 C_VALUE 字和 C_FLAG 字节传值。\n"
            "    ; 调用方恢复寄存器和标志。保持 SS 和栈平衡，执行至末尾 RET。\n"
            "    " COMBO_HOOK_BEGIN " %d\n"
            "    ; 在这里补充手写指令。\n"
            "    " COMBO_HOOK_END " %d\n"
            "    RET\n"
            "C_USER_%d ENDP\n", i, i, i, i);
    }
}

static void write_display_zones(TaskWriter *code, const ComboPlan *plan)
{
    task_write(code,
        "\n; 暂存六位段码，供局部冻结和扫描使用\n"
        "C_ZONE_SAVE:\n"
        "    PUSH AX\n"
        "    MOV AX,WORD PTR DIGITS\n"
        "    MOV WORD PTR C_ZONE_SAVED,AX\n"
        "    MOV AX,WORD PTR DIGITS+2\n"
        "    MOV WORD PTR C_ZONE_SAVED+2,AX\n"
        "    MOV AX,WORD PTR DIGITS+4\n"
        "    MOV WORD PTR C_ZONE_SAVED+4,AX\n"
        "    POP AX\n"
        "    RET\n");
    if (plan->zone_freeze)
        task_write(code,
            "\n; 更新内容后恢复冻结的位\n"
            "C_ZONE_KEEP_FROZEN:\n"
            "    CMP C_ZONE_FROZEN,0\n"
            "    JE C_ZONE_KEEP_DONE\n"
            "    PUSH AX\n"
            "    PUSH BX\n"
            "    PUSH CX\n"
            "    MOV AL,C_ZONE_FROZEN\n"
            "    XOR BX,BX\n"
            "    MOV CX,6\n"
            "C_ZONE_KEEP_LOOP:\n"
            "    SHR AL,1\n"
            "    JNC C_ZONE_KEEP_NEXT\n"
            "    MOV AH,C_ZONE_SAVED[BX]\n"
            "    MOV DIGITS[BX],AH\n"
            "C_ZONE_KEEP_NEXT:\n"
            "    INC BX\n"
            "    LOOP C_ZONE_KEEP_LOOP\n"
            "    POP CX\n"
            "    POP BX\n"
            "    POP AX\n"
            "C_ZONE_KEEP_DONE:\n"
            "    RET\n");
    if (plan->zone_blink && !plan->zone_hold)
        task_write(code,
            "\n; 扫描时将选中位暂时熄灭，保留原内容\n"
            "C_ZONE_REFRESH:\n"
            "    CMP C_ZONE_HIDDEN,0\n"
            "    JNE C_ZONE_MASK_FRAME\n"
            "    JMP SEG_REFRESH\n"
            "C_ZONE_MASK_FRAME:\n"
            "    CALL C_ZONE_SAVE\n"
            "    PUSH AX\n"
            "    PUSH BX\n"
            "    PUSH CX\n"
            "    MOV AL,C_ZONE_HIDDEN\n"
            "    XOR BX,BX\n"
            "    MOV CX,6\n"
            "C_ZONE_HIDE_LOOP:\n"
            "    SHR AL,1\n"
            "    JNC C_ZONE_HIDE_NEXT\n"
            "    MOV DIGITS[BX],0\n"
            "C_ZONE_HIDE_NEXT:\n"
            "    INC BX\n"
            "    LOOP C_ZONE_HIDE_LOOP\n"
            "    CALL SEG_REFRESH\n"
            "    MOV AX,WORD PTR C_ZONE_SAVED\n"
            "    MOV WORD PTR DIGITS,AX\n"
            "    MOV AX,WORD PTR C_ZONE_SAVED+2\n"
            "    MOV WORD PTR DIGITS+2,AX\n"
            "    MOV AX,WORD PTR C_ZONE_SAVED+4\n"
            "    MOV WORD PTR DIGITS+4,AX\n"
            "    POP CX\n"
            "    POP BX\n"
            "    POP AX\n"
            "    RET\n");
}

void combo_action_helpers(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *assembly)
{
    TaskWriter *code = &assembly->main;
    const int show_full = action_used(spec, CA_DISPLAY_VALUE);
    const int show_time = action_used(spec, CA_DISPLAY_TIME_AT);
    if (action_used(spec, CA_TIMER_STEP)) write_timer_step(code);
    if (action_used(spec, CA_TIMER_PAUSE)) write_pause(code);
    if (action_used(spec, CA_TIMER_STOP)) write_stop(code);
    if (action_used(spec, CA_DISPLAY_TEXT)) write_fixed_display(code);
    if (action_used(spec, CA_DISPLAY_WINDOW)) combo_display_window_helper(code);
    if (show_full || show_time || action_used(spec, CA_DISPLAY_ADC_AT) ||
        action_used(spec, CA_DISPLAY_VALUE_AT) || action_used(spec, CA_DISPLAY_SECONDS_AT) ||
        action_used(spec, CA_VAR_SHOW) || action_used(spec, CA_CLOCK_SHOW))
        write_decimal(code, show_full, spec);
    if (show_time) write_time_at(code);
    if (action_used(spec, CA_DISPLAY_ADC_HEX_AT)) write_hex_at(code);
    if (action_used(spec, CA_DISPLAY_SHIFT)) write_shift_display(code);
    if (plan->led && plan->key) task_write_led_key(code, -1, 1);
    if (action_used(spec, CA_USER_CALL)) write_user_hooks(spec, code);
    if ((plan->zone_blink && !plan->zone_hold) || plan->zone_freeze) write_display_zones(code, plan);
    if (plan->zone_hold) combo_display_hold_helpers(plan, code);
}
