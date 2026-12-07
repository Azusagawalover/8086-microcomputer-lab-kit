#include "combo.h"
#include "comboruntimestate.h"
#include "comboarith.h"
#include "combocompare.h"
#include "combodelays.h"
#include "combodisplayforms.h"
#include "comboexternal.h"
#include "comboadcbatch.h"
#include "comboadctime.h"
#include "combodacplay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODULE(x) (1u << (x))
#define COMBO_BOARD_HZ 18432UL
#define COMBO_MAX_TICK_MS 3555u
#define COMBO_MAX_PERIOD_MS 65535
#define COMBO_RUNNING_RESOLUTION_MS 50u

enum {
    NEED_TIMER = 1u << 0, NEED_LED = 1u << 1, NEED_DISPLAY = 1u << 2,
    NEED_SWITCHES = 1u << 3, NEED_KEY = 1u << 4, NEED_ADC = 1u << 5,
    NEED_DAC = 1u << 6, NEED_SRAM = 1u << 7, NEED_SRAM_RECORD = 1u << 8
};

static const unsigned event_needs[CE_COUNT] = {
    0, NEED_KEY, 0, 0, 0, NEED_ADC, NEED_TIMER, NEED_SRAM,
    NEED_TIMER, NEED_SWITCHES, NEED_ADC, 0, NEED_KEY, 0, 0, 0,
    0, 0, NEED_DAC, NEED_ADC, 0, NEED_KEY, NEED_KEY, NEED_KEY, 0, NEED_ADC, 0
};
static const unsigned condition_needs[CC_COUNT] = {
    0, NEED_TIMER, NEED_TIMER, NEED_ADC, NEED_ADC, NEED_TIMER, NEED_TIMER,
    0, 0, 0, 0, NEED_SWITCHES, NEED_SRAM, NEED_SRAM,
    NEED_ADC, NEED_ADC, NEED_ADC, NEED_TIMER, NEED_TIMER, NEED_SWITCHES,
    NEED_KEY, NEED_LED, 0, 0, NEED_DISPLAY, NEED_SRAM, NEED_DAC,
    NEED_TIMER, NEED_TIMER, 0, 0, 0, 0, 0, 0, 0
};
static const unsigned action_needs[CA_COUNT] = {
    NEED_TIMER, NEED_TIMER, NEED_TIMER, NEED_TIMER,
    NEED_ADC, NEED_DISPLAY | NEED_TIMER, NEED_DISPLAY | NEED_ADC, NEED_DISPLAY,
    NEED_DISPLAY, NEED_DISPLAY, NEED_DISPLAY, NEED_DISPLAY,
    NEED_LED, NEED_LED | NEED_ADC, NEED_LED, NEED_LED | NEED_SWITCHES,
    NEED_DAC, NEED_DAC | NEED_ADC, NEED_DAC, NEED_SRAM, NEED_SRAM | NEED_ADC,
    0, 0, 0, 0,
    NEED_TIMER, NEED_ADC, NEED_DISPLAY | NEED_TIMER, NEED_DISPLAY | NEED_ADC,
    NEED_DISPLAY, NEED_DISPLAY, NEED_LED, NEED_LED, NEED_DAC, NEED_DAC,
    NEED_SRAM, NEED_SRAM, NEED_ADC, NEED_SWITCHES,
    NEED_DISPLAY | NEED_TIMER, NEED_DISPLAY | NEED_ADC, 0,
    NEED_DISPLAY, NEED_DISPLAY, 0, 0, NEED_ADC, NEED_ADC, 0, NEED_DISPLAY,
    0, 0, 0, NEED_DISPLAY,
    NEED_ADC, 0, 0, NEED_DAC, 0, 0,
    0, 0, NEED_DISPLAY, NEED_KEY, 0,
    NEED_DAC, NEED_DAC, NEED_DAC, NEED_ADC, NEED_ADC, NEED_ADC,
    0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0,
    NEED_DAC, NEED_DAC, 0, NEED_DISPLAY
};

static char combo_error[512];

static int in_range(int value, int lower, int upper)
{
    return value >= lower && value <= upper;
}

int combo_display_range(int mask, int *first, int *width)
{
    int offset = 0, count = 0;
    if (!in_range(mask, 1, 63)) return 0;
    while (!(mask & 1)) { ++offset; mask >>= 1; }
    while (mask & 1) { ++count; mask >>= 1; }
    if (mask) return 0;
    if (first) *first = offset;
    if (width) *width = count;
    return 1;
}

static const char *row_error(int i, const char *message)
{
    sprintf(combo_error, "第 %d 条规则：%s", i + 1, message);
    return combo_error;
}

int combo_group_member(int event)
{
    return event == CE_CHAIN || event == CE_ELSE || event == CE_ELSE_IF;
}

int combo_group_end(const ComboSpec *spec, int leader, int *else_row)
{
    int end = leader + 1;
    if (else_row) *else_row = -1;
    while (end < spec->rows && combo_group_member(spec->rule[end].event)) {
        if (else_row && spec->rule[end].event == CE_ELSE) *else_row = end;
        ++end;
    }
    return end;
}

int combo_branch_start(const ComboSpec *spec, int row)
{
    if (!spec || spec->rows > COMBO_LIMIT || row < 0 || row >= spec->rows) return -1;
    while (row > 0 && spec->rule[row].event == CE_CHAIN) --row;
    return row;
}

int combo_branch_end(const ComboSpec *spec, int start)
{
    int end;
    if (!spec || spec->rows > COMBO_LIMIT || start < 0 || start >= spec->rows) return -1;
    end = start + 1;
    while (end < spec->rows && spec->rule[end].event == CE_CHAIN) ++end;
    return end;
}

int combo_group_has_else_if(const ComboSpec *spec, int leader)
{
    int branch;
    if (!spec || spec->rows > COMBO_LIMIT || leader < 0 || leader >= spec->rows) return 0;
    for (branch = combo_branch_end(spec, leader);
         branch < spec->rows && combo_group_member(spec->rule[branch].event);
         branch = combo_branch_end(spec, branch)) {
        if (spec->rule[branch].event == CE_ELSE_IF) return 1;
    }
    return 0;
}

const char *combo_validate_groups(const ComboSpec *spec)
{
    const ComboRule *leader = NULL;
    int i, arms = 0, has_else = 0;
    if (!spec || !in_range(spec->rows, 0, COMBO_LIMIT)) return "组合规则数量无效。";
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *rule = &spec->rule[i];
        int member = combo_group_member(rule->event);
        if (!member) leader = rule;
        if (rule->action == CA_ADC_BAND_MEAN && (!leader || leader->event != CE_ADC_BAND))
            return row_error(i, "本次确认样本的均值只能在 ADC 穿越确认触发的规则组内使用。");
        if (!member) {
            arms = 1;
            has_else = 0;
            continue;
        }
        if (!leader) return row_error(i, "首行须指定实际触发事件。");
        if (rule->event == CE_ELSE_IF) {
            if (has_else) return row_error(i, "否则之后不能再添加条件分支。");
            if (leader->condition == CC_ALWAYS && leader->logic == CL_SINGLE)
                return row_error(i, "否则若分支之前须有带条件的主规则。");
            if (rule->event_arg || (rule->condition == CC_ALWAYS && rule->logic == CL_SINGLE))
                return row_error(i, "否则若沿用组首事件，请将事件值填 0 并填写条件。");
            if (++arms > COMBO_BRANCH_LIMIT) return row_error(i, "同一组最多四个分支。");
            continue;
        }
        if (rule->event == CE_CHAIN) {
            if (rule->logic != CL_SINGLE || rule->condition != CC_ALWAYS)
                return row_error(i, "接续动作使用所在分支的条件，请将本行设为总是执行。");
            continue;
        }
        if (has_else) return row_error(i, "每组条件只能添加一个否则分支。");
        if (leader->condition == CC_ALWAYS && leader->logic == CL_SINGLE)
            return row_error(i, "否则分支之前须有带条件的主规则。");
        if (rule->event_arg || rule->logic != CL_SINGLE || rule->condition != CC_ALWAYS ||
            rule->condition_arg || rule->condition2 || rule->condition_arg2 ||
            rule->condition3 || rule->condition_arg3)
            return row_error(i, "否则行沿用主规则的触发事件，事件值和条件参数均填 0。");
        if (++arms > COMBO_BRANCH_LIMIT) return row_error(i, "同一组最多四个分支。");
        has_else = 1;
    }
    return NULL;
}

static unsigned condition_switch_bits(int condition, int arg)
{
    return condition == CC_SW_MASK || condition == CC_SW_CLEAR ? (unsigned)arg : 0u;
}

static unsigned condition_requirements(int condition, int arg)
{
    unsigned needs = condition_needs[condition];
    if (condition == CC_COMPARE_OPERANDS && combo_compare_uses_adc(arg)) needs |= NEED_ADC;
    return needs;
}

static unsigned action_requirements(const ComboRule *row)
{
    unsigned needs = action_needs[row->action];
    if (row->action == CA_VAR_ARITHMETIC && combo_arith_uses_adc(row->extra)) needs |= NEED_ADC;
    if (row->action == CA_ADC_BAND_SESSION) needs |= NEED_ADC;
    if (row->action == CA_ADC_BAND_MEAN) needs |= row->arg ? NEED_ADC : NEED_ADC | NEED_DAC;
    return needs;
}

static const char *validate_condition(int condition, int arg)
{
    if (!in_range(condition, 0, CC_COUNT - 1)) return "请选择有效的条件。";
    switch (condition) {
    case CC_PERIODIC_STATE: case CC_DELAY_STATE:
        if (!combo_runtime_state_unpack(condition, arg, NULL, NULL, NULL))
            return "时序状态条件需要编号 1～4 和有效的状态。";
        break;
    case CC_ADC_GE:
    case CC_ADC_LT:
        if (!in_range(arg, 0, 255)) return "ADC 阈值应为 0～255。";
        break;
    case CC_TIME_GE:
    case CC_TIME_LE:
    case CC_TIME_LEFT_LE:
    case CC_TIME_LEFT_GE:
        if (!in_range(arg, 0, 5999)) return "计时阈值应为 0～5999 秒。";
        break;
    case CC_VAR_EQ: case CC_VAR_NE: case CC_VAR_GE: case CC_VAR_LT:
        if (arg < 0 || !in_range(arg >> 16, 1, COMBO_VAR_LIMIT)) return "变量条件须填写变量编号 1～8 和比较值 0～65535。";
        break;
    case CC_CLOCK_RUNNING: case CC_CLOCK_PAUSED: case CC_CLOCK_DONE:
        if (!in_range(arg, 2, 3)) return "附加计时器编号应为 2 或 3。";
        break;
    case CC_VALUE_GE:
    case CC_VALUE_LT:
    case CC_VALUE_EQ:
    case CC_VALUE_NE:
        if (!in_range(arg, 0, 65535)) return "变量比较值应为 0～65535。";
        break;
    case CC_SW_MASK:
    case CC_SW_CLEAR:
        if (!in_range(arg, 1, 255)) return "开关位掩码应为 01H～FFH。";
        break;
    case CC_KEY_IS:
        if (!in_range(arg, 0, 15)) return "最近按键的比较值应为 0～F。";
        break;
    case CC_LED_MASK:
        if (!in_range(arg, 1, 255)) return "LED 位掩码应为 01H～FFH。";
        break;
    case CC_DAC_WAVE:
        if (!in_range(arg, 0, 3)) return "波形应为 0 锯齿、1 方波、2 三角或 3 阶梯。";
        break;
    case CC_ADC_BATCH_ACTIVE:
        if (arg) return "ADC 批次收集状态的条件值填 0。";
        break;
    case CC_COMPARE_OPERANDS:
        if (!combo_compare_unpack(arg, NULL)) return "动态比较使用 ADC 或 V1～V8，并选择六种比较符之一。";
        break;
    }
    return NULL;
}

static const char *runtime_dependency(int kind, int argument, unsigned armed_periodic,
                                      unsigned armed_delays, unsigned full_delays)
{
    unsigned number, state, bit;
    if (!combo_runtime_state_unpack(kind, argument, &number, &state, NULL)) return NULL;
    bit = 1u << (number - 1u);
    if (kind == CC_PERIODIC_STATE && !(armed_periodic & bit))
        return "周期任务状态条件所用的编号须有启动周期任务的规则。";
    if (kind == CC_DELAY_STATE && !(armed_delays & bit))
        return "单次延时状态条件所用的编号须有启动延时的规则。";
    if (kind == CC_DELAY_STATE && state == COMBO_RUNTIME_DELAY_PHASE && !(full_delays & bit))
        return "等待新边沿条件须对应完整时长的启动延时规则。";
    return NULL;
}

static const char *runtime_row_dependency(const ComboRule *row, unsigned periodic, unsigned delays, unsigned full)
{
    const char *error = runtime_dependency(row->condition, row->condition_arg, periodic, delays, full);
    if (error) return error;
    if (row->logic != CL_SINGLE)
        error = runtime_dependency(row->condition2, row->condition_arg2, periodic, delays, full);
    if (!error && row->logic >= CL_AND3)
        error = runtime_dependency(row->condition3, row->condition_arg3, periodic, delays, full);
    return error;
}

/* Only parameters used by the chosen event, conditions and action are read. */
const char *combo_validate_row(const ComboRule *row, int adc_mode)
{
    static const int decimal_max[] = {0, 9, 99, 999, 9999, 99999, 999999};
    const char *error;
    if (!in_range(row->event, 0, CE_COUNT - 1) ||
        !in_range(row->action, 0, CA_COUNT - 1))
        return "请选择有效的事件和动作。";
    if (!in_range(row->logic, 0, CL_COUNT - 1))
        return "请选择有效的条件组合。";
    error = validate_condition(row->condition, row->condition_arg);
    if (error) return error;
    if (row->logic != CL_SINGLE) {
        error = validate_condition(row->condition2, row->condition_arg2);
        if (error) return error;
    }
    if (row->logic >= CL_AND3) {
        error = validate_condition(row->condition3, row->condition_arg3);
        if (error) return error;
    }
    if (row->event == CE_KEY && !in_range(row->event_arg, 0, 15))
        return "矩阵键盘键码应为 0～F。";
    if ((row->event == CE_PERIOD || row->event == CE_RUN_PERIOD) &&
        !in_range(row->event_arg, 1, COMBO_MAX_PERIOD_MS))
        return "周期事件的间隔应为 1～65535 毫秒。";
    if (row->event == CE_SWITCH_CHANGED && !in_range(row->event_arg, 1, 255))
        return "开关变化事件应填写 01H～FFH 的位掩码。";
    if (row->event == CE_ADC_TIMEOUT && adc_mode == TASK_ADC_DELAY)
        return "ADC 超时事件适用于 PA7 查询或 EOC 中断。";
    if (row->event == CE_ADC_BAND && !combo_adc_band_decode(row->event_arg, NULL, NULL, NULL))
        return "ADC 阈值事件应选择穿越方向，并填写 0～255 内低阈值小于高阈值。";
    if (row->event == CE_VAR_CHANGED && !in_range(row->event_arg, 1, COMBO_VAR_LIMIT))
        return "变量变化事件须填写变量编号 1～8。";
    if (row->event == CE_CLOCK_DONE && !in_range(row->event_arg, 2, 3))
        return "附加计时器编号应为 2 或 3。";
    if (row->event == CE_DELAY_DONE && !in_range(row->event_arg, 1, COMBO_DELAY_SLOTS))
        return "延时完成事件须填写槽号 1～4。";
    if (row->event == CE_PERIODIC_SLOT && !in_range(row->event_arg, 1, COMBO_PERIODIC_SLOTS))
        return "周期任务到期事件须填写任务编号 1～4。";
    if (row->event == CE_EXT_DONE && row->event_arg != 0)
        return "外部脉冲计满事件的事件值填 0。";
    if ((row->event == CE_DAC_TABLE_DONE || row->event == CE_ADC_BATCH_DONE) && row->event_arg != 0)
        return "播放完成和批次完成事件的事件值填 0。";
    switch (row->action) {
    case CA_DISPLAY_TEXT:
        if (!in_range(row->extra, 1, 6) || !in_range(row->arg, 0, decimal_max[row->extra]))
            return "固定显示使用 1～6 位十进制数字，位数决定前导零。";
        break;
    case CA_DISPLAY_TIME_AT:
        if (!in_range(row->arg, 1, 3)) return "分秒显示占用四位，起始位置应为 X1～X3。";
        break;
    case CA_DISPLAY_ADC_HEX_AT:
        if (!in_range(row->arg, 1, 5)) return "ADC 十六进制显示占用两位，起始位置应为 X1～X5。";
        break;
    case CA_DISPLAY_ADC_AT:
    case CA_DISPLAY_VALUE_AT:
    case CA_DISPLAY_SECONDS_AT:
        if (!in_range(row->arg, 1, 6) || !in_range(row->extra, 1, 7 - row->arg))
            return "分区显示的起始位置和位数应落在 X1～X6。";
        break;
    case CA_DISPLAY_SHIFT:
        if (row->arg == 0 || !in_range(row->arg, -5, 5) || !in_range(row->extra, 0, 1))
            return "数码管移位填 -5～-1 或 1～5，附加值填 0 补空或 1 循环。";
        break;
    case CA_DISPLAY_FREEZE:
        if (!in_range(row->arg, 0, 2)) return "显示冻结动作填 0 恢复、1 冻结或 2 切换。";
        break;
    case CA_DISPLAY_BLINK:
        if (!in_range(row->arg, 0, 2)) return "亮灭动作填 0 显示、1 熄灭或 2 切换。";
        break;
    case CA_LED_SET:
    case CA_DAC_SET:
        if (!in_range(row->arg, 0, 255)) return "输出值应为 0～255。";
        break;
    case CA_LED_SHIFT:
    case CA_LED_SHIFT_ZERO:
        if (row->arg == 0 || !in_range(row->arg, -7, 7))
            return "流水灯每次移动 1～7 位。正数向 D7，负数向 D0。";
        break;
    case CA_LED_BITS:
        if (!in_range(row->arg, 1, 255) || !in_range(row->extra, 0, 2))
            return "LED 位操作填 01H～FFH 掩码，附加值填 0 熄灭、1 点亮或 2 翻转。";
        break;
    case CA_DAC_STEP:
    case CA_DAC_SELECT:
        if (!in_range(row->arg, 0, 3)) return "波形应为 0 锯齿、1 方波、2 三角或 3 阶梯。";
        break;
    case CA_TIMER_STOP:
        if (!in_range(row->arg, 0, 1)) return "停止动作填 0 保留当前值或 1 保留并触发到时事件。";
        break;
    case CA_SRAM_VERIFY:
        if (!in_range(row->arg, 0, 2)) return "SRAM 写入模式应为 0 递增、1 交替或 2 全 FFFFH。";
        break;
    case CA_SRAM_RECORD_DEFINE:
        if (row->event != CE_BOOT || row->logic != CL_SINGLE || row->condition != CC_ALWAYS)
            return "SRAM 记录定义使用上电触发，条件设为始终。";
        break;
    case CA_VALUE_SET:
        if (!in_range(row->arg, 0, 65535)) return "变量应为 0～65535。";
        break;
    case CA_VALUE_ADD:
        if (!in_range(row->arg, -65535, 65535)) return "变量加量应为 -65535～65535。";
        break;
    case CA_FLAG_SET:
        if (!in_range(row->arg, 0, 1)) return "标志值应为 0 或 1。";
        break;
    case CA_USER_CALL:
        if (!in_range(row->arg, 1, COMBO_HOOK_LIMIT)) return "手写子程序编号应为 1～99。";
        break;
    case CA_ZONE_BLINK: case CA_ZONE_FREEZE: case CA_ZONE_HOLD_VISIBLE:
        if (!in_range(row->arg, 1, 63) || !in_range(row->extra, 0, 2))
            return "数码位掩码应为 01H～3FH，操作填 0 恢复、1 停止或 2 切换。";
        break;
    case CA_VAR_SET: case CA_VAR_ADD: case CA_VAR_ADC: case CA_VAR_MAX_ADC:
    case CA_VAR_COPY: case CA_VAR_SHOW:
    case CA_VAR_ACC_ADC: case CA_VAR_DIV: case CA_VAR_EXPORT: case CA_VAR_TO_DAC:
        if (!in_range(row->arg, 1, COMBO_VAR_LIMIT)) return "变量编号应为 1～8。";
        if (row->action == CA_VAR_SET && !in_range(row->extra, 0, 65535)) return "变量设定值应为 0～65535。";
        if (row->action == CA_VAR_ADD && !in_range(row->extra, -65535, 65535)) return "变量加量应为 -65535～65535。";
        if (row->action == CA_VAR_COPY && !in_range(row->extra, 1, COMBO_VAR_LIMIT)) return "来源变量编号应为 1～8。";
        if (row->action == CA_VAR_DIV && !in_range(row->extra, 1, 65535)) return "变量除数应为 1～65535。";
        if (row->action == CA_VAR_SHOW && !combo_var_display_range(row->extra, NULL, NULL, NULL))
            return "变量分区显示需要连续数码位掩码，例如 07H 为 X1～X3。";
        break;
    case CA_CLOCK_START: case CA_CLOCK_PAUSE: case CA_CLOCK_RESET: case CA_CLOCK_SHOW:
        if (!in_range(row->arg, 2, 3)) return "附加计时器编号应为 2 或 3。";
        if (row->action == CA_CLOCK_SHOW && !combo_display_range(row->extra, NULL, NULL))
            return "计时分区显示需要连续数码位掩码，例如 38H 为 X4～X6。";
        break;
    case CA_PIT_WAVE:
        if (!in_range(row->arg, 1, (int)COMBO_MAX_TICK_MS) || row->extra != 0)
            return "计数器 0 方波周期应为 1～3555 毫秒，附加值填 0。";
        break;
    case CA_VAR_STEP_LIMIT:
        if (!in_range(row->arg, 1, COMBO_VAR_LIMIT) ||
            row->extra == 0 || !in_range(row->extra, -65535, 65535))
            return "限幅计数填变量编号 1～8 和非零上限，正数在末档保持，负数在末档回零。";
        break;
    case CA_VAR_ARITHMETIC:
        if (!in_range(row->arg, 1, COMBO_VAR_LIMIT) || !combo_arith_unpack(row->extra, NULL))
            return "变量运算须选目标 V1～V8、两个 ADC/变量操作数及有效运算符。";
        break;
    case CA_DELAY_ARM:
    case CA_DELAY_ARM_FULL:
    case CA_DELAY_CANCEL:
        if (!in_range(row->arg, 1, COMBO_DELAY_SLOTS))
            return "延时动作须填写槽号 1～4。";
        if (row->action != CA_DELAY_CANCEL && !in_range(row->extra, 1, COMBO_DELAY_MAX_MS))
            return "单次延时应为 1～65535 毫秒。";
        if (row->action == CA_DELAY_CANCEL && row->extra != 0)
            return "取消延时的附加值填 0。";
        break;
    case CA_PERIODIC_ARM: case CA_PERIODIC_PAUSE: case CA_PERIODIC_CANCEL:
        if (!in_range(row->arg, 1, COMBO_PERIODIC_SLOTS)) return "周期任务动作须填写任务编号 1～4。";
        if (row->action == CA_PERIODIC_ARM && (!row->extra ||
            !in_range(row->extra, -COMBO_VAR_LIMIT, COMBO_PERIODIC_MAX_MS)))
            return "周期任务间隔应为 1～65535 毫秒，也可填写 V1～V8。";
        if (row->action == CA_PERIODIC_PAUSE && !in_range(row->extra, 0, COMBO_PERIODIC_TOGGLE))
            return "周期任务控制的附加值填 0 暂停、1 继续或 2 切换。";
        if (row->action == CA_PERIODIC_CANCEL && row->extra)
            return "取消周期任务的附加值填 0。";
        break;
    case CA_ADC_BAND_SESSION:
        if (!in_range(row->arg, 1, COMBO_ADC_BAND_SESSION_LIMIT) ||
            !in_range(row->extra, COMBO_ADC_BAND_SESSION_ARM, COMBO_ADC_BAND_SESSION_CLOSE))
            return "ADC 确认会话须填写编号 1～4，附加值填 0 开始或重新开始、1 结束。";
        break;
    case CA_ADC_BAND_MEAN:
        if (!in_range(row->arg, 0, COMBO_VAR_LIMIT) || row->extra)
            return "确认样本均值的动作值填 0 输出 DAC 或 1～8 写入变量，附加值填 0。";
        break;
    case CA_DISPLAY_WINDOW:
        return combo_display_window_validate(row);
    case CA_DIGIT_INPUT:
        return combo_digit_input_validate(row);
    case CA_EXT_ARM:
        if (!combo_ext_preload((unsigned)row->arg) || !in_range(row->extra, 1, 2))
            return "8254 外部计数填写物理脉冲数 2～65536，附加值 1 为 KK1+、2 为 KK2+。";
        break;
    case CA_DAC_TABLE_START:
    case CA_DAC_TABLE_START_REVERSE:
        return combo_dac_play_validate_start((unsigned)row->arg, row->extra);
    case CA_DAC_TABLE_STEP:
        if (row->arg || row->extra) return "推进 DAC 样点的动作值与附加值均填 0。";
        break;
    case CA_DAC_TABLE_STOP:
        if (row->extra) return "停止 DAC 样点表的附加值填 0。";
        return combo_dac_play_validate_stop(row->arg);
    case CA_DAC_TABLE_PAUSE:
        if (!in_range(row->arg, 0, 2) || row->extra)
            return "DAC 样点表控制填 0 暂停、1 继续或 2 切换，附加值填 0。";
        break;
    case CA_ADC_BATCH_START:
        if (!in_range(row->arg, 1, COMBO_ADC_BATCH_MAX) || !combo_adc_batch_decode_options(row->extra, NULL, NULL))
            return "ADC 批次应有 1～255 个样本，附加值为会话号乘 2 加收集方式（0 一次、1 连续）。";
        break;
    case CA_ADC_BATCH_CANCEL:
        if (row->arg || row->extra) return "取消 ADC 批次的动作值与附加值均填 0。";
        break;
    case CA_ADC_BATCH_STORE:
        if (!in_range(row->arg, 1, COMBO_VAR_LIMIT) ||
            !in_range(row->extra, 0, COMBO_ADC_BATCH_STAT_COUNT - 1))
            return "批次统计写入 V1～V8，统计值填 0 均值、1 最小、2 最大、3 总和、4 计数。";
        break;
    }
    return NULL;
}

static unsigned variable_slot(int slot)
{
    return in_range(slot, 1, COMBO_VAR_LIMIT) ? 1u << (slot - 1) : 0u;
}

static unsigned condition_variables(int condition, int arg)
{
    if (condition == CC_COMPARE_OPERANDS) return combo_compare_variables(arg);
    return condition >= CC_VAR_EQ && condition <= CC_VAR_LT && arg >= 0
        ? variable_slot(arg >> 16) : 0u;
}

unsigned combo_rule_used_vars(const ComboRule *row)
{
    unsigned used = condition_variables(row->condition, row->condition_arg);
    if (row->logic != CL_SINGLE) used |= condition_variables(row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3) used |= condition_variables(row->condition3, row->condition_arg3);
    if (row->event == CE_VAR_CHANGED) used |= variable_slot(row->event_arg);
    if ((row->action >= CA_VAR_SET && row->action <= CA_VAR_SHOW) ||
        (row->action >= CA_VAR_ACC_ADC && row->action <= CA_VAR_TO_DAC) || row->action == CA_VAR_STEP_LIMIT)
        used |= variable_slot(row->arg);
    if (row->action == CA_VAR_COPY) used |= variable_slot(row->extra);
    if (row->action == CA_PERIODIC_ARM && in_range(row->extra, -COMBO_VAR_LIMIT, -1))
        used |= variable_slot(-row->extra);
    if (row->action == CA_VAR_ARITHMETIC) used |= variable_slot(row->arg) | combo_arith_variables(row->extra);
    if (row->action >= CA_SRAM_RECORD_LOAD && row->action <= CA_SRAM_RECORD_NEXT)
        used |= variable_slot(row->extra);
    if (row->action == CA_SRAM_RECORD_LOAD_VAR || row->action == CA_SRAM_RECORD_STORE_VAR)
        used |= variable_slot(row->arg & 0xFFFF);
    if (row->action >= CA_SRAM_RECORD_LOAD_VAR && row->action <= CA_SRAM_RECORD_VALID_COUNT)
        used |= variable_slot(row->extra);
    if (row->action == CA_SRAM_CAPTURE_FIELDS || row->action == CA_SRAM_READ_FIELDS)
        used |= combo_sram_capture_slots(row->arg, row->extra);
    if (row->action == CA_DIGIT_INPUT) used |= combo_digit_input_slots(row);
    if (row->action == CA_ADC_BATCH_STORE || row->action == CA_ADC_BAND_MEAN)
        used |= variable_slot(row->arg);
    return used;
}

unsigned combo_used_vars(const ComboSpec *spec)
{
    unsigned used = 0;
    int i;
    if (!spec) return 0;
    for (i = 0; i < spec->rows && i < COMBO_LIMIT; i++) used |= combo_rule_used_vars(&spec->rule[i]);
    return used;
}

static void track_condition(ComboPlan *plan, int condition, int arg)
{
    if (condition >= CC_CLOCK_RUNNING && condition <= CC_CLOCK_DONE) plan->clocks |= 1u << (arg - 2);
    if (condition == CC_ADC_BATCH_ACTIVE) plan->adc_batch = 1;
}

static void track_extensions(ComboPlan *plan, const ComboRule *row)
{
    plan->vars |= combo_rule_used_vars(row);
    if (row->event == CE_CLOCK_DONE) plan->clocks |= 1u << (row->event_arg - 2);
    if (row->action >= CA_CLOCK_START && row->action <= CA_CLOCK_SHOW) plan->clocks |= 1u << (row->arg - 2);
    if (row->action == CA_ZONE_BLINK) plan->zone_blink = 1;
    if (row->action == CA_ZONE_FREEZE) plan->zone_freeze = 1;
    if (row->action == CA_ZONE_HOLD_VISIBLE) plan->zone_hold = 1;
    if (row->action == CA_PIT_WAVE) plan->pit_wave = 1;
    if (row->event == CE_DAC_TABLE_DONE ||
        (row->action >= CA_DAC_TABLE_START && row->action <= CA_DAC_TABLE_STOP) ||
        row->action == CA_DAC_TABLE_START_REVERSE || row->action == CA_DAC_TABLE_PAUSE)
        plan->dac_table = 1;
    if (row->event == CE_ADC_BATCH_DONE ||
        (row->action >= CA_ADC_BATCH_START && row->action <= CA_ADC_BATCH_STORE)) plan->adc_batch = 1;
    track_condition(plan, row->condition, row->condition_arg);
    if (row->logic != CL_SINGLE) track_condition(plan, row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3) track_condition(plan, row->condition3, row->condition_arg3);
}

static unsigned gcd(unsigned a, unsigned b)
{
    while (b != 0u) {
        unsigned rest = a % b;
        a = b;
        b = rest;
    }
    return a;
}

unsigned combo_gesture_event_kind(int event)
{
    if (event < CE_KEY_SHORT || event > CE_KEY_REPEAT) return 0u;
    return 1u << (event - CE_KEY_SHORT);
}

static const char *plan_gesture(ComboPlan *plan, const ComboRule *row, unsigned kind, unsigned *interval)
{
    ComboGestureConfig *config = &plan->gesture;
    unsigned key, hold, gap;
    if (!combo_gesture_unpack(kind, row->event_arg, &key, &hold, &gap))
        return "手势应填写键码和 1～16383 毫秒的判定时长。连发还需 1～8191 毫秒间隔。";
    if (config->hold[key] && config->hold[key] != hold)
        return "同一个键的短按、长按和连发需要相同的判定时长。";
    if (gap && config->gap[key] && config->gap[key] != gap)
        return "同一个键应只设置一个连发间隔。";
    config->event[key] |= (unsigned char)kind;
    config->hold[key] = (unsigned short)hold;
    if (gap) config->gap[key] = (unsigned short)gap;
    plan->gestures |= kind;
    *interval = gcd(gcd(*interval, hold), gap);
    return NULL;
}

unsigned combo_pit_reload(unsigned milliseconds)
{
    return (unsigned)((COMBO_BOARD_HZ * milliseconds + 500UL) / 1000UL);
}

static void choose_tick(ComboPlan *plan, unsigned interval)
{
    unsigned ms = interval;
    if (ms > COMBO_MAX_TICK_MS) {
        ms = COMBO_MAX_TICK_MS;
        while (interval % ms != 0u) ms--;
    }
    plan->tick_ms = ms;
    if (ms) {
        plan->reload = combo_pit_reload(ms);
        plan->mask |= MODULE(M_PIT);
    }
}

const char *combo_claim_use_name(int use)
{
    static const char *const names[COMBO_USE_COUNT] = {
        "LED 输出", "数码管段选或位选", "逻辑开关输入", "矩阵键盘列扫描",
        "ADC EOC 的 PA7 查询", "8255 并行接口", "ADC 转换", "DAC 输出",
        "周期规则的固定节拍", "单次延时的固定节拍", "附加计时器的固定节拍",
        "ADC 毫秒超时的固定节拍", "ADC 延时采样的固定节拍", "8254 可变方波",
        "KK1+ 接 CLK0 计数", "KK2+ 接 CLK0 计数", "KK1+ 直接触发中断", "KK2+ 直接触发中断",
        "按键手势的固定节拍", "8254 固定节拍", "可调周期任务的固定节拍"
    };
    return use >= 0 && use < COMBO_USE_COUNT ? names[use] : "";
}

const char *combo_setting_name(int setting)
{
    static const char *const names[COMBO_SETTING_COUNT] = {
        "", "8255 IOY", "8254 IOY", "ADC IOY", "DAC IOY",
        "8254 OUT0 中断路由", "ADC EOC 中断路由", "KK1+ 中断路由", "KK2+ 中断路由",
        "ADC 等待方式", "ADC 超时（毫秒）", "8254 CLK0 脉冲来源"
    };
    return setting >= 0 && setting < COMBO_SETTING_COUNT ? names[setting] : "";
}

static ComboResourceClaim claim(int use, int row, int part)
{
    ComboResourceClaim result = {0};
    result.use = use;
    result.row = row;
    result.part = part;
    return result;
}

static ComboResourceClaim claim_setting(ComboResourceClaim result, int kind, int value)
{
    int slot = result.setting[0].kind == COMBO_SETTING_NONE ? 0 : 1;
    result.setting[slot].kind = kind;
    result.setting[slot].value = value;
    return result;
}

static int rule_need_part(const ComboRule *row, unsigned bits)
{
    if ((action_requirements(row) & bits) ||
        ((bits & NEED_ADC) && row->extra == COMBO_SRAM_VALUE_ADC &&
         (row->action == CA_SRAM_RECORD_STORE || row->action == CA_SRAM_RECORD_APPEND ||
          row->action == CA_SRAM_RECORD_STORE_VAR)))
        return COMBO_CLAIM_ACTION;
    if ((bits & NEED_ADC) && row->action == CA_SRAM_CAPTURE_FIELDS &&
        combo_sram_capture_adc(row->arg, row->extra)) return COMBO_CLAIM_ACTION;
    if (event_needs[row->event] & bits) return COMBO_CLAIM_EVENT;
    if ((condition_requirements(row->condition, row->condition_arg) & bits) ||
        (row->logic != CL_SINGLE && (condition_requirements(row->condition2, row->condition_arg2) & bits)) ||
        (row->logic >= CL_AND3 && (condition_requirements(row->condition3, row->condition_arg3) & bits)))
        return COMBO_CLAIM_CONDITION;
    return COMBO_CLAIM_NONE;
}

static ComboResourceClaim claim_need(const ComboSpec *spec, unsigned bits, int use)
{
    int i, part;
    for (i = 0; i < spec->rows; ++i) {
        part = rule_need_part(&spec->rule[i], bits);
        if (part) return claim(use, i, part);
    }
    return claim(use, -1, COMBO_CLAIM_NONE);
}

static ComboResourceClaim claim_adc(const ComboSpec *spec, int use)
{
    int i;
    for (i = 0; i < spec->rows; ++i)
        if (spec->rule[i].action == CA_ADC_START) return claim(use, i, COMBO_CLAIM_ACTION);
    return claim_need(spec, NEED_ADC, use);
}

static ComboResourceClaim claim_switch(const ComboSpec *spec, unsigned mask)
{
    int i;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->action == CA_LED_SWITCH || row->action == CA_VALUE_SWITCH)
            return claim(COMBO_USE_SWITCH, i, COMBO_CLAIM_ACTION);
        if (row->event == CE_SWITCH_CHANGED && ((unsigned)row->event_arg & mask))
            return claim(COMBO_USE_SWITCH, i, COMBO_CLAIM_EVENT);
        if ((condition_switch_bits(row->condition, row->condition_arg) & mask) ||
            (row->logic != CL_SINGLE &&
             (condition_switch_bits(row->condition2, row->condition_arg2) & mask)) ||
            (row->logic >= CL_AND3 &&
             (condition_switch_bits(row->condition3, row->condition_arg3) & mask)))
            return claim(COMBO_USE_SWITCH, i, COMBO_CLAIM_CONDITION);
    }
    return claim(COMBO_USE_SWITCH, -1, COMBO_CLAIM_NONE);
}

static int aux_condition(int condition)
{
    return condition >= CC_CLOCK_RUNNING && condition <= CC_CLOCK_DONE;
}

static ComboResourceClaim claim_fixed_tick(const ComboSpec *spec)
{
    ComboResourceClaim adc;
    int i;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->action == CA_PERIODIC_ARM) return claim(COMBO_USE_PERIODIC_SLOT, i, COMBO_CLAIM_ACTION);
        if (combo_gesture_event_kind(row->event)) return claim(COMBO_USE_GESTURE, i, COMBO_CLAIM_EVENT);
        if (row->event == CE_PERIOD || row->event == CE_RUN_PERIOD)
            return claim(COMBO_USE_PERIOD, i, COMBO_CLAIM_EVENT);
        if (row->action == CA_DELAY_ARM || row->action == CA_DELAY_ARM_FULL)
            return claim(COMBO_USE_DELAY, i, COMBO_CLAIM_ACTION);
        if (row->event == CE_CLOCK_DONE) return claim(COMBO_USE_AUX_CLOCK, i, COMBO_CLAIM_EVENT);
        if (row->action >= CA_CLOCK_START && row->action <= CA_CLOCK_SHOW)
            return claim(COMBO_USE_AUX_CLOCK, i, COMBO_CLAIM_ACTION);
        if (aux_condition(row->condition) ||
            (row->logic != CL_SINGLE && aux_condition(row->condition2)) ||
            (row->logic >= CL_AND3 && aux_condition(row->condition3)))
            return claim(COMBO_USE_AUX_CLOCK, i, COMBO_CLAIM_CONDITION);
    }
    if (spec->adc_timeout_ms)
        return claim_setting(claim_adc(spec, COMBO_USE_ADC_TIMEOUT),
                             COMBO_SETTING_ADC_TIMEOUT, spec->adc_timeout_ms);
    adc = claim_adc(spec, COMBO_USE_ADC_DELAY);
    if (spec->adc_mode == TASK_ADC_DELAY && adc.row >= 0)
        return claim_setting(adc, COMBO_SETTING_ADC_MODE, spec->adc_mode);
    return claim(COMBO_USE_BASE_TICK, -1, COMBO_CLAIM_NONE);
}

static ComboResourceClaim claim_wave(const ComboSpec *spec)
{
    int i;
    for (i = 0; i < spec->rows; ++i)
        if (spec->rule[i].action == CA_PIT_WAVE) return claim(COMBO_USE_PIT_WAVE, i, COMBO_CLAIM_ACTION);
    return claim(COMBO_USE_PIT_WAVE, -1, COMBO_CLAIM_NONE);
}

static ComboResourceClaim claim_external(const ComboSpec *spec, int source)
{
    int i, row = -1, use = source == 1 ? COMBO_USE_CLK_KK1 : COMBO_USE_CLK_KK2;
    for (i = 0; i < spec->rows; ++i) {
        if (spec->rule[i].action == CA_EXT_ARM && spec->rule[i].extra == source) {
            row = i;
            break;
        }
    }
    return claim_setting(claim(use, row, COMBO_CLAIM_ACTION), COMBO_SETTING_CLK0_SOURCE, source);
}

static ComboResourceClaim claim_kk(const ComboSpec *spec, int source)
{
    int i, use = source == 1 ? COMBO_USE_MIR_KK1 : COMBO_USE_MIR_KK2;
    int event = source == 1 ? CE_KK1 : CE_KK2;
    for (i = 0; i < spec->rows; ++i)
        if (spec->rule[i].event == event) return claim(use, i, COMBO_CLAIM_EVENT);
    return claim(use, -1, COMBO_CLAIM_NONE);
}

static ComboResourceClaim claim_pit(const ComboSpec *spec, const ComboPlan *plan)
{
    if (plan->ext_clock) return claim_external(spec, plan->ext_clock);
    return plan->pit_wave ? claim_wave(spec) : claim_fixed_tick(spec);
}

static ComboResourceClaim claim_gesture(const ComboSpec *spec)
{
    int i;
    for (i = 0; i < spec->rows; ++i)
        if (combo_gesture_event_kind(spec->rule[i].event))
            return claim(COMBO_USE_GESTURE, i, COMBO_CLAIM_EVENT);
    return claim(COMBO_USE_GESTURE, -1, COMBO_CLAIM_NONE);
}

static ComboResourceClaim claim_irq(const ComboSpec *spec, const ComboPlan *plan, int index)
{
    ComboResourceClaim result;
    if (index == 0) result = claim_pit(spec, plan);
    else if (index == 1) result = claim_setting(claim_adc(spec, COMBO_USE_ADC),
                                               COMBO_SETTING_ADC_MODE, spec->adc_mode);
    else result = claim_kk(spec, index - 1);
    return claim_setting(result, COMBO_SETTING_OUT0_MIR + index, spec->route[index]);
}

static ComboResourceClaim claim_io(const ComboSpec *spec, const ComboPlan *plan, int index)
{
    ComboResourceClaim result;
    if (index == 1) result = claim_pit(spec, plan);
    else if (index == 2) result = claim_adc(spec, COMBO_USE_ADC);
    else if (index == 3) result = claim_need(spec, NEED_DAC, COMBO_USE_DAC);
    else {
        result = claim_need(spec, NEED_LED | NEED_DISPLAY | NEED_KEY | NEED_SWITCHES, COMBO_USE_PPI);
        if (result.row < 0)
            result = claim_setting(claim_adc(spec, COMBO_USE_ADC_QUERY),
                                   COMBO_SETTING_ADC_MODE, spec->adc_mode);
    }
    return claim_setting(result, COMBO_SETTING_PPI_IOY + index, spec->io[index]);
}

static void resource_pair(ComboPlanIssue *issue, int resource, int index,
                          ComboResourceClaim first, ComboResourceClaim second)
{
    issue->resource = resource;
    issue->index = index;
    issue->count = 2;
    issue->claim[0] = first;
    issue->claim[1] = second;
}

static const char *assign_irqs(const ComboSpec *spec, ComboPlan *plan, int kk1, int kk2,
                               ComboPlanIssue *issue)
{
    int preferred[4] = {6, 6, 7, 7};
    static const char *source[4] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    int active[4], reservation[2] = {-1, -1}, result[4] = {0, 0, 0, 0};
    int i, irq, slot, other;
    active[0] = plan->tick_ms != 0u || plan->ext_clock;
    if (plan->ext_clock) preferred[0] = 7;
    active[1] = plan->adc && spec->adc_mode == TASK_ADC_IRQ;
    active[2] = kk1;
    active[3] = kk2;
    for (i = 0; i < 4; i++) {
        irq = spec->route[i];
        if (irq != 0 && irq != 6 && irq != 7) return "中断路由请选择自动、MIR6 或 MIR7。";
        if (!active[i] || irq == 0) continue;
        slot = irq - 6;
        if (reservation[slot] >= 0) {
            if (issue) resource_pair(issue, COMBO_RES_MIR, irq,
                claim_irq(spec, plan, reservation[slot]), claim_irq(spec, plan, i));
            sprintf(combo_error, "%s 与 %s 都指定 MIR%d。请为每个事件源分别接入一个 MIR。",
                    source[reservation[slot]], source[i], irq);
            return combo_error;
        }
        reservation[slot] = i;
        result[i] = irq;
    }
    for (i = 0; i < 4; i++) {
        if (!active[i] || result[i]) continue;
        slot = preferred[i] - 6;
        other = 1 - slot;
        if (reservation[slot] >= 0) slot = other;
        if (reservation[slot] >= 0) {
            if (issue) {
                resource_pair(issue, COMBO_RES_MIR, 0,
                    claim_irq(spec, plan, reservation[0]), claim_irq(spec, plan, reservation[1]));
                issue->claim[issue->count++] = claim_irq(spec, plan, i);
            }
            sprintf(combo_error, "%s、%s、%s 需要三路物理中断。实验箱只有 MIR6 和 MIR7 可分配。",
                    source[reservation[0]], source[reservation[1]], source[i]);
            return combo_error;
        }
        reservation[slot] = i;
        result[i] = slot + 6;
    }
    plan->wire.pit_irq = result[0];
    plan->wire.adc_irq = result[1];
    plan->wire.kk1_irq = result[2];
    plan->wire.kk2_irq = result[3];
    if (reservation[0] >= 0) plan->irq |= 1u;
    if (reservation[1] >= 0) plan->irq |= 2u;
    if (plan->irq) plan->mask |= MODULE(M_PIC);
    return NULL;
}

static const char *validate_io(const ComboSpec *spec, const ComboPlan *plan, ComboPlanIssue *issue)
{
    static const int module[4] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *name[4] = {"8255", "8254", "ADC", "DAC"};
    int occupied[4] = {-1, -1, -1, -1};
    int i, io;
    for (i = 0; i < 4; i++) {
        io = spec->io[i];
        if (!in_range(io, 0, 3)) {
            sprintf(combo_error, "%s 的片选应为 IOY0～IOY3。", name[i]);
            return combo_error;
        }
        if (!(plan->mask & MODULE(module[i]))) continue;
        if (occupied[io] >= 0) {
            if (issue) resource_pair(issue, COMBO_RES_IOY, io,
                claim_io(spec, plan, occupied[io]), claim_io(spec, plan, i));
            sprintf(combo_error, "%s 和 %s 共用 IOY%d。请分别选择片选。",
                    name[occupied[io]], name[i], io);
            return combo_error;
        }
        occupied[io] = i;
    }
    return NULL;
}

static int select_preset(const ComboSpec *spec, const ComboPlan *plan)
{
    if (plan->led) {
        if (plan->adc) return 7 + spec->adc_mode;
        if (plan->switches) return 0;
        return plan->tick_ms ? 2 : 1;
    }
    if (plan->display) {
        if (plan->timer) return spec->timer_first > spec->timer_last ? 5 : 6;
        if (plan->adc) return 12;
        return plan->key ? 4 : 3;
    }
    if (plan->dac) return 10;
    if (plan->sram) return 11;
    return 13;
}

const char *combo_plan_ex(const ComboSpec *spec, ComboPlan *plan, ComboPlanIssue *issue)
{
    ComboPlan draft;
    unsigned needs = 0, interval = 0, switch_bits = 0, armed_delays = 0;
    unsigned armed_periodic = 0, periodic_bit, armed_sessions = 0;
    unsigned gesture_kind, key;
    const ComboRule *row;
    const char *error;
    int kk1 = 0, kk2 = 0, pa_input, pa_output, i;
    int trigger = CE_BOOT, trigger_arg = 0, ext_done = 0;
    int dac_start = 0, dac_steps = 0, dac_pause = 0, grouped_dac_step = -1;
    int adc_batch_start = 0, adc_start = 0;
    if (issue) memset(issue, 0, sizeof(*issue));
    if (!spec || !plan) return "缺少组合规则或生成目标。";
    if (!in_range(spec->rows, 1, COMBO_LIMIT)) return "组合工程须包含 1～64 条规则。";
    error = combo_validate_groups(spec);
    if (error) return error;
    memset(&draft, 0, sizeof(draft));
    for (i = 0; i < spec->rows; i++) {
        row = &spec->rule[i];
        error = combo_validate_row(row, spec->adc_mode);
        if (error) return row_error(i, error);
        if (!combo_group_member(row->event)) {
            trigger = row->event;
            trigger_arg = row->event_arg;
        }
        gesture_kind = combo_gesture_event_kind(row->event);
        if (gesture_kind) {
            error = plan_gesture(&draft, row, gesture_kind, &interval);
            if (error) return row_error(i, error);
        }
        if (row->action == CA_DIGIT_INPUT && trigger != CE_KEY && trigger != CE_KEY_ANY &&
            !combo_gesture_event_kind(trigger))
            return row_error(i, "十进制数字输入需要由矩阵键事件触发。");
        if (row->event == CE_DELAY_DONE) draft.delays |= 1u << (row->event_arg - 1);
        if (row->action == CA_DELAY_ARM || row->action == CA_DELAY_ARM_FULL || row->action == CA_DELAY_CANCEL)
            draft.delays |= 1u << (row->arg - 1);
        if (row->action == CA_DELAY_ARM || row->action == CA_DELAY_ARM_FULL) {
            armed_delays |= 1u << (row->arg - 1);
            interval = gcd(interval, (unsigned)row->extra);
        }
        if (row->action == CA_DELAY_ARM_FULL) draft.delay_full |= 1u << (row->arg - 1);
        if (row->event == CE_PERIODIC_SLOT) {
            periodic_bit = 1u << (row->event_arg - 1);
            draft.periodic |= periodic_bit;
            draft.periodic_events |= periodic_bit;
        }
        if (row->action >= CA_PERIODIC_ARM && row->action <= CA_PERIODIC_CANCEL) {
            periodic_bit = 1u << (row->arg - 1);
            draft.periodic |= periodic_bit;
            if (row->action == CA_PERIODIC_ARM) {
                armed_periodic |= periodic_bit;
                if (row->extra < 0) draft.periodic_variable |= periodic_bit;
            }
        }
        if (row->event == CE_EXT_DONE) ext_done = 1;
        if (row->event == CE_ADC_BAND) {
            error = combo_adc_band_watch(&draft.adc_bands, row->event_arg);
            if (error) return row_error(i, error);
        }
        if (row->action == CA_ADC_BAND_MEAN) {
            unsigned watch = combo_adc_band_index(&draft.adc_bands, trigger_arg);
            if (watch >= COMBO_ADC_BAND_LIMIT) return row_error(i, "确认均值缺少对应的 ADC 阈值规则。");
            draft.adc_mean_watch[i] = (unsigned char)(watch + 1u);
            draft.adc_bands.mean |= 1u << watch;
            draft.adc_bands.confirmation |= 1u << watch;
        }
        if (row->action == CA_ADC_BAND_SESSION && row->extra == COMBO_ADC_BAND_SESSION_ARM)
            armed_sessions |= 1u << (row->arg - 1);
        if (row->action == CA_DAC_TABLE_START || row->action == CA_DAC_TABLE_START_REVERSE)
            dac_start = 1;
        if (row->action == CA_DAC_TABLE_PAUSE) dac_pause = 1;
        if (row->action == CA_DAC_TABLE_STEP) {
            ++dac_steps;
            if ((trigger == CE_PERIOD || trigger == CE_RUN_PERIOD) &&
                (combo_group_member(row->event) ||
                 (i + 1 < spec->rows && combo_group_member(spec->rule[i + 1].event))))
                grouped_dac_step = i;
        }
        if (row->action == CA_ADC_BATCH_START) adc_batch_start = 1;
        if (row->action == CA_ADC_START) adc_start = 1;
        if (row->action == CA_EXT_ARM) {
            if (draft.ext_clock && draft.ext_clock != row->extra) {
                if (issue) resource_pair(issue, COMBO_RES_CLK0, 0, claim_external(spec, draft.ext_clock),
                    claim_setting(claim(row->extra == 1 ? COMBO_USE_CLK_KK1 : COMBO_USE_CLK_KK2,
                        i, COMBO_CLAIM_ACTION), COMBO_SETTING_CLK0_SOURCE, row->extra));
                return row_error(i, "8254 CLK0 在同一工程中只能选择一个脉冲源。");
            }
            draft.ext_clock = row->extra;
        }
        track_extensions(&draft, row);
        needs |= event_needs[row->event] | condition_requirements(row->condition, row->condition_arg) |
                 action_requirements(row);
        if (row->action == CA_SRAM_RECORD_DEFINE) {
            error = combo_sram_record_define(&draft.records, row->arg, row->extra);
            if (error) return row_error(i, error);
            needs |= NEED_SRAM_RECORD;
        }
        if (row->action >= CA_SRAM_RECORD_LOAD && row->action <= CA_SRAM_RECORD_REWIND)
            needs |= NEED_SRAM_RECORD;
        if (row->action >= CA_SRAM_RECORD_LOAD_VAR && row->action <= CA_SRAM_RECORD_CLEAR_VALID)
            needs |= NEED_SRAM_RECORD;
        if (row->action == CA_SRAM_CAPTURE_FIELDS) {
            needs |= NEED_SRAM_RECORD;
            if (combo_sram_capture_adc(row->arg, row->extra)) needs |= NEED_ADC;
        }
        if (row->action == CA_SRAM_READ_FIELDS) needs |= NEED_SRAM_RECORD;
        if ((row->action == CA_SRAM_RECORD_STORE || row->action == CA_SRAM_RECORD_APPEND ||
             row->action == CA_SRAM_RECORD_STORE_VAR) &&
            row->extra == COMBO_SRAM_VALUE_ADC)
            needs |= NEED_ADC;
        switch_bits |= condition_switch_bits(row->condition, row->condition_arg);
        if (row->logic != CL_SINGLE) {
            needs |= condition_requirements(row->condition2, row->condition_arg2);
            switch_bits |= condition_switch_bits(row->condition2, row->condition_arg2);
        }
        if (row->logic >= CL_AND3) {
            needs |= condition_requirements(row->condition3, row->condition_arg3);
            switch_bits |= condition_switch_bits(row->condition3, row->condition_arg3);
        }
        if (row->event == CE_PERIOD || row->event == CE_RUN_PERIOD)
            interval = gcd(interval, (unsigned)row->event_arg);
        if (row->event == CE_RUN_PERIOD) interval = gcd(interval, COMBO_RUNNING_RESOLUTION_MS);
        if (row->event == CE_KK1) kk1 = 1;
        if (row->event == CE_KK2) kk2 = 1;
        if (row->event == CE_SWITCH_CHANGED) switch_bits |= (unsigned)row->event_arg;
        if (row->action == CA_LED_SWITCH || row->action == CA_VALUE_SWITCH) switch_bits |= 0xFFu;
        if (row->action == CA_SRAM_VERIFY) draft.verify_words = 1;
        if (row->action == CA_SRAM_LOG_ADC) draft.log_adc = 1;
    }
    draft.timer = (needs & NEED_TIMER) != 0;
    draft.led = (needs & NEED_LED) != 0;
    draft.display = (needs & NEED_DISPLAY) != 0;
    draft.switches = switch_bits != 0u;
    draft.key = (needs & NEED_KEY) != 0;
    draft.adc = (needs & NEED_ADC) != 0;
    draft.dac = (needs & NEED_DAC) != 0;
    draft.legacy_sram = (needs & NEED_SRAM) != 0;
    draft.sram = (needs & (NEED_SRAM | NEED_SRAM_RECORD)) != 0;
    for (i = 0; i < spec->rows; ++i) {
        ComboAdcBand band;
        unsigned batch_session;
        row = &spec->rule[i];
        error = runtime_row_dependency(row, armed_periodic, armed_delays, draft.delay_full);
        if (error) return row_error(i, error);
        if (row->action == CA_ADC_BAND_SESSION &&
            combo_adc_band_session_index(&draft.adc_bands, (unsigned)row->arg) == COMBO_ADC_BAND_LIMIT)
            return row_error(i, "ADC 确认会话控制需要同编号的阈值确认事件。");
        if (row->event == CE_ADC_BAND && combo_adc_band_decode_confirm(row->event_arg, &band, NULL) &&
            band.session && !(armed_sessions & (1u << (band.session - 1u))))
            return row_error(i, "ADC 确认会话事件需要同编号的开始会话动作。");
        if (row->action == CA_ADC_BATCH_START &&
            combo_adc_batch_decode_options(row->extra, NULL, &batch_session) && batch_session) {
            if (combo_adc_band_session_index(&draft.adc_bands, batch_session) == COMBO_ADC_BAND_LIMIT)
                return row_error(i, "按会话收集 ADC 批次需要同编号的 ADC 确认会话。");
            draft.adc_batch_sessions |= 1u << (batch_session - 1u);
        }
    }
    if (draft.adc_bands.managed && !adc_start)
        return "ADC 确认会话需要启动 ADC 采样的规则。";
    if (draft.delays & ~armed_delays)
        return "延时完成或取消动作所用的槽须有启动延时规则。";
    if (draft.delays) interval = gcd(interval, COMBO_RUNNING_RESOLUTION_MS);
    if (draft.periodic & ~armed_periodic)
        return "周期任务的到期、控制或取消动作须配有同一编号的启动规则。";
    if (draft.periodic) interval = gcd(interval, COMBO_RUNNING_RESOLUTION_MS);
    if (ext_done && !draft.ext_clock)
        return "外部脉冲计满事件须配有启动 8254 外部计数的规则。";
    if (spec->dac_sample_count > COMBO_DAC_TABLE_LIMIT)
        return "DAC 样点表最多 32 个值。";
    if (draft.dac_table) {
        error = combo_dac_play_validate_table(spec->dac_samples, spec->dac_sample_count);
        if (error) return error;
        if (dac_pause && dac_steps != 1)
            return "使用 DAC 暂停或继续时，工程须有且只有一条推进 DAC 样点的规则。";
        if (!dac_start || !dac_steps) return "DAC 样点表需要开始播放和推进样点的规则。";
        if (dac_pause && grouped_dac_step >= 0)
            return row_error(grouped_dac_step, "使用 DAC 暂停或继续时，定时推进须独立成一条规则，避免改变同组动作的节拍。");
    }
    if (draft.adc_batch && (!adc_batch_start || !adc_start))
        return "ADC 批次需要开始收集和启动 ADC 采样的规则。";
    if (draft.clocks) {
        interval = gcd(interval, COMBO_RUNNING_RESOLUTION_MS);
        for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
            int first = spec->aux_first[i], last = spec->aux_last[i];
            if ((draft.clocks & (1u << i)) && (first || last) &&
                (!in_range(first, 0, 5999) || !in_range(last, 0, 5999) || first == last))
                return "附加计时器起点和终点应为两个不同的 0～5999 秒数。";
        }
    }
    if (draft.adc && !in_range(spec->adc_mode, TASK_ADC_DELAY, TASK_ADC_IRQ))
        return "ADC 请选择延时、PA7 查询或 EOC 中断。";
    draft.adc_guard = spec->adc_mode != TASK_ADC_DELAY &&
        (draft.adc_bands.count || spec->adc_timeout_ms);
    if (spec->adc_timeout_ms) {
        unsigned max_tick;
        if (!in_range(spec->adc_timeout_ms, 1, COMBO_ADC_TIMEOUT_MAX_MS))
            return "ADC 超时可填 0 使用默认等待，或 1～65535 毫秒。";
        if (!draft.adc || spec->adc_mode == TASK_ADC_DELAY)
            return "毫秒超时需要启用 ADC 并选择 PA7 查询或 EOC 中断。";
        max_tick = spec->adc_timeout_ms < 10 ? (unsigned)spec->adc_timeout_ms : 10u;
        interval = gcd(interval, max_tick);
    }
    if (draft.timer && (!in_range(spec->timer_first, 0, 5999) ||
                        !in_range(spec->timer_last, 0, 5999) ||
                        spec->timer_first == spec->timer_last))
        return "计时起点和终点应为两个不同的 0～5999 秒数。";
    if (draft.legacy_sram && (!in_range(spec->sram_offset, 0, 0x3FFE) ||
                             !in_range(spec->sram_words, 1, 0x2000) ||
                             spec->sram_words > (0x4000 - spec->sram_offset) / 2))
        return "SRAM 起点和字数应位于 8000:0000 的 16 KB 范围内，一个字占两字节。";
    if (needs & NEED_SRAM_RECORD) {
        error = combo_sram_record_check(&draft.records, spec->sram_offset, spec->sram_words, draft.legacy_sram);
        if (error) return error;
    }
    if (draft.sram) for (i = 0; i < spec->rows; i++) {
        row = &spec->rule[i];
        if ((row->action == CA_SRAM_LOAD_VALUE || row->action == CA_SRAM_STORE_VALUE) &&
            !in_range(row->arg, 0, spec->sram_words - 1))
            return row_error(i, "SRAM 字索引须位于选定范围，从 0 开始。");
        if (row->action >= CA_SRAM_RECORD_LOAD && row->action <= CA_SRAM_RECORD_REWIND) {
            ComboSramAccess access;
            error = combo_sram_record_access(&draft.records, row->action, row->arg, row->extra, &access);
            if (error) return row_error(i, error);
            combo_sram_record_track(&draft.records, &access);
        }
        if (row->action >= CA_SRAM_RECORD_LOAD_VAR && row->action <= CA_SRAM_RECORD_CLEAR_VALID) {
            ComboSramIndexedAccess access;
            error = combo_sram_indexed_access(&draft.records, row->action - CA_SRAM_RECORD_LOAD_VAR,
                                             row->arg, row->extra, &access);
            if (error) return row_error(i, error);
            combo_sram_indexed_track(&draft.records, &draft.sram_sparse, &access);
        }
        if (row->action == CA_SRAM_CAPTURE_FIELDS) {
            ComboSramCapture access;
            error = combo_sram_capture_access(&draft.records, row->arg, row->extra, &access);
            if (error) return row_error(i, error);
            combo_sram_capture_track(&draft.records, &access);
        }
        if (row->action == CA_SRAM_READ_FIELDS) {
            ComboSramGroupRead access;
            error = combo_sram_group_read_access(&draft.records, row->arg, row->extra, &access);
            if (error) return row_error(i, error);
            combo_sram_group_read_track(&draft.records, &draft.sram_sparse, &access);
        }
    }
    if (draft.led && draft.display) {
        if (issue) resource_pair(issue, COMBO_RES_PB, 0,
            claim_need(spec, NEED_LED, COMBO_USE_LED), claim_need(spec, NEED_DISPLAY, COMBO_USE_DISPLAY));
        return "LED 和数码管段选同时使用 8255 PB。请选择一种输出。";
    }
    pa_output = draft.display || draft.key;
    pa_input = draft.switches || (draft.adc && spec->adc_mode == TASK_ADC_POLL);
    if (pa_input && pa_output) {
        if (issue) {
            ComboResourceClaim input = draft.adc && spec->adc_mode == TASK_ADC_POLL
                ? claim_setting(claim_adc(spec, COMBO_USE_ADC_QUERY), COMBO_SETTING_ADC_MODE, spec->adc_mode)
                : claim_switch(spec, 255u);
            ComboResourceClaim output = draft.display
                ? claim_need(spec, NEED_DISPLAY, COMBO_USE_DISPLAY)
                : claim_need(spec, NEED_KEY, COMBO_USE_KEY);
            resource_pair(issue, COMBO_RES_PA, 0, input, output);
        }
        if (draft.adc && spec->adc_mode == TASK_ADC_POLL)
            return "PA7 查询需要 8255 PA 输入，而位选或键盘需要 PA 输出。请选择延时或 EOC 中断。";
        return "开关读取需要 8255 PA 输入，而位选或键盘需要 PA 输出。请重新分配规则。";
    }
    if (draft.adc && spec->adc_mode == TASK_ADC_POLL && (switch_bits & 0x80u)) {
        if (issue) resource_pair(issue, COMBO_RES_PA7, 7,
            claim_setting(claim_adc(spec, COMBO_USE_ADC_QUERY), COMBO_SETTING_ADC_MODE, spec->adc_mode),
            claim_switch(spec, 0x80u));
        return "PA7 已连接 ADC EOC。开关位掩码请选择 K0～K6；整字节开关跟随需要移动 EOC。";
    }
    if (pa_input || pa_output || draft.led) draft.mask |= MODULE(M_PPI);
    draft.ppi = pa_input ? 0x90 : draft.key ? 0x89 : 0x80;
    if (draft.key) draft.mask |= MODULE(M_KEY);
    if (draft.display) draft.mask |= MODULE(M_SEG);
    if (draft.adc) {
        draft.mask |= MODULE(M_ADC);
        if (spec->adc_mode == TASK_ADC_POLL) draft.mask |= MODULE(M_ADC_POLL);
        if (spec->adc_mode == TASK_ADC_DELAY) interval = 1u;
    }
    if (draft.dac) draft.mask |= MODULE(M_DAC);
    if (draft.sram) draft.mask |= MODULE(M_SRAM);
    if (draft.gestures) {
        if (draft.ext_clock) {
            if (issue) resource_pair(issue, COMBO_RES_CLK0, 0,
                claim_external(spec, draft.ext_clock), claim_gesture(spec));
            return "短按、长按和连发需要 CLK0 接板载时钟；外部计数已占用 CLK0。请选择普通按键事件或调整外部计数。";
        }
        if (draft.pit_wave) {
            if (issue) resource_pair(issue, COMBO_RES_COUNTER0, 0, claim_wave(spec), claim_gesture(spec));
            return "短按、长按和连发需要 8254 计数器 0 提供固定节拍；方波已占用该计数器。请选择普通按键事件或调整方波。";
        }
        interval = gcd(interval, COMBO_RUNNING_RESOLUTION_MS);
    }
    if (draft.pit_wave) {
        if (interval) {
            if (issue) resource_pair(issue, COMBO_RES_COUNTER0, 0, claim_wave(spec), claim_fixed_tick(spec));
            return "8254 计数器 0 同时被要求输出可变方波和提供固定节拍。请调整这两项要求。";
        }
        draft.mask |= MODULE(M_PIT);
    }
    if (draft.ext_clock) {
        if (draft.pit_wave || interval) {
            if (issue) resource_pair(issue, COMBO_RES_COUNTER0, 0, claim_external(spec, draft.ext_clock),
                draft.pit_wave ? claim_wave(spec) : claim_fixed_tick(spec));
            return "8254 计数器 0 已用于外部脉冲计数。方波或板载节拍需要独立的计数器。";
        }
        if ((draft.ext_clock == 1 && kk1) || (draft.ext_clock == 2 && kk2)) {
            if (issue) resource_pair(issue, COMBO_RES_CLK0, 0,
                claim_external(spec, draft.ext_clock), claim_kk(spec, draft.ext_clock));
            return "同一个 KK 脉冲源已接 CLK0。请用另一个 KK 源触发软件中断。";
        }
        draft.mask |= MODULE(M_PIT);
        draft.wire.pit_clock = draft.ext_clock;
    }
    choose_tick(&draft, interval);
    if (draft.gestures) {
        for (key = 0u; key < COMBO_GESTURE_KEYS; ++key) {
            draft.gesture.hold[key] = (unsigned short)combo_gesture_ticks(draft.gesture.hold[key], draft.reload);
            draft.gesture.gap[key] = (unsigned short)combo_gesture_ticks(draft.gesture.gap[key], draft.reload);
        }
    }
    if (spec->adc_timeout_ms)
        draft.adc_timeout_ticks = combo_adc_time_ticks(spec->adc_mode,
            (unsigned)spec->adc_timeout_ms, draft.reload);
    error = assign_irqs(spec, &draft, kk1, kk2, issue);
    if (error) return error;
    draft.mask = asm_expand(draft.mask);
    error = validate_io(spec, &draft, issue);
    if (error) return error;
    draft.preset = select_preset(spec, &draft);
    *plan = draft;
    return NULL;
}

const char *combo_plan(const ComboSpec *spec, ComboPlan *plan)
{
    return combo_plan_ex(spec, plan, NULL);
}

static int editor_text(char *text, char *scratch)
{
    size_t pos = 0;
    unsigned characters = 0;
    const char *cursor = text;
    while (*cursor) {
        const unsigned char byte = (unsigned char)*cursor++;
        if (byte == '\r' || byte == '\n') {
            if (byte == '\r' && *cursor == '\n') cursor++;
            if (pos > EDIT_CAP - 3u) return 0;
            scratch[pos++] = '\r';
            scratch[pos++] = '\n';
            characters += 2;
        } else {
            if (pos >= EDIT_CAP - 1u) return 0;
            scratch[pos++] = (char)byte;
            if ((byte & 0xC0u) != 0x80u) characters += (byte < 0xF0u) ? 1u : 2u;
        }
        if (characters >= PROJECT_EDITOR_CAP) return 0;
    }
    scratch[pos] = 0;
    memcpy(text, scratch, pos + 1u);
    return 1;
}

const char *combo_build_ex(const ComboSpec *spec, Project *project, ComboPlanIssue *issue)
{
    ComboPlan plan;
    ComboAsm writer;
    AsmConfig cfg;
    Project *draft;
    char *scratch;
    const char *error;
    int i;
    if (!project) {
        if (issue) memset(issue, 0, sizeof(*issue));
        return "缺少生成目标。";
    }
    error = combo_plan_ex(spec, &plan, issue);
    if (error) return error;
    draft = (Project *)calloc(1u, sizeof(*draft));
    scratch = (char *)malloc(EDIT_CAP);
    if (!draft || !scratch) {
        free(draft);
        free(scratch);
        return "可用内存不足。";
    }
    draft->preset = plan.preset;
    draft->mask = plan.mask;
    draft->ppi = plan.ppi;
    draft->irq = plan.irq;
    draft->wire = plan.wire;
    memcpy(draft->io, spec->io, sizeof(draft->io));
    draft->combo = *spec;
    draft->combo.active = 1;
    task_writer_init(&writer.main, draft->code[0], EDIT_CAP);
    task_writer_init(&writer.data, draft->code[1], EDIT_CAP);
    task_writer_init(&writer.init, draft->code[2], EDIT_CAP);
    task_write(&writer.main, "%s\n%s\n", TASK_GENERATED_MARKER, COMBO_MARKER);
    if (plan.switches) task_write(&writer.main, "%s\n", COMBO_SWITCH_MARKER);
    combo_action_data(spec, &plan, &writer);
    combo_device_data(spec, &plan, &writer);
    combo_schedule(spec, &plan, &writer);
    combo_action_helpers(spec, &plan, &writer);
    combo_device_helpers(spec, &plan, &writer);
    if (!writer.main.ok || !writer.data.ok || !writer.init.ok) error = "组合规则生成的代码超出容量。";
    for (i = 0; !error && i < 3; i++) {
        if (!editor_text(draft->code[i], scratch)) error = "生成的代码超出编辑区容量。";
    }
    if (!error) {
        task_config(draft, &cfg);
        error = check_calls(&cfg);
        if (!error) error = wire_build(&cfg, &draft->wire, scratch, EDIT_CAP);
        if (!error) *project = *draft;
    }
    free(scratch);
    free(draft);
    return error;
}

const char *combo_build(const ComboSpec *spec, Project *project)
{
    return combo_build_ex(spec, project, NULL);
}
