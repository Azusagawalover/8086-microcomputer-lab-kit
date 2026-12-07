#include "combo_examples.h"
#include "comboarith.h"
#include "combocompare.h"
#include "comboperiodic.h"
#include "task_rules.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static const char *const event_names[CE_COUNT] = {
    "启动时", "按下矩阵键", "周期到达", "KK1+ 脉冲",
    "KK2+ 脉冲", "ADC 采样完成", "计时到达终点", "SRAM 回读完成",
    "运行态周期到达", "指定开关位变化", "ADC 等待超时",
    "通用值变化", "任意矩阵键", "指定变量变化", "指定附加计时器到时", "接续上一动作",
    "指定单次延时完成", "8254 外部脉冲计满", "DAC 样点表播完", "ADC 样本凑满一批", "否则执行",
    "短按后松开", "长按到达时长", "按住连发", "周期任务到期", "ADC 穿越阈值", "否则若"
};

static const char *const condition_names[CC_COUNT] = {
    "总是执行", "计时运行中", "计时已暂停",
    "ADC 值不低于", "ADC 值低于", "计时值不低于", "计时值不高于",
    "通用值不低于", "通用值低于", "标志为 1", "标志为 0",
    "指定的 PA 开关位全为 1", "SRAM 回读通过", "SRAM 回读失败",
    "ADC 已有有效样本", "ADC 采样中", "ADC 上次等待超时",
    "计时待机", "计时已结束", "指定的 PA 开关位全为 0",
    "最近按键等于", "指定的 LED 位全亮", "通用值等于", "通用值不等于",
    "显示已冻结", "SRAM 校验中", "DAC 波形号等于", "距计时终点不超过", "距计时终点至少",
    "指定变量等于", "指定变量不等于", "指定变量不低于", "指定变量低于",
    "附加计时器运行中", "附加计时器已暂停", "附加计时器已到时", "正在收集 ADC 批次",
    "比较 ADC 或变量", "周期任务状态", "单次延时状态"
};

const char *combo_compare_symbol(unsigned operation)
{
    static const char *const symbols[COMBO_COMPARE_COUNT] = {">=", "<", ">", "<=", "=", "!="};
    return operation < COMBO_COMPARE_COUNT ? symbols[operation] : "?";
}

static const char *skip_space(const char *text)
{
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

static unsigned read_operand(const char **cursor)
{
    const char *p = skip_space(*cursor);
    if (toupper((unsigned char)p[0]) == 'V' && p[1] >= '1' && p[1] <= '0' + COMBO_VAR_LIMIT) {
        *cursor = p + 2;
        return (unsigned)(p[1] - '0');
    }
    if (toupper((unsigned char)p[0]) == 'A' && toupper((unsigned char)p[1]) == 'D' &&
        toupper((unsigned char)p[2]) == 'C') {
        *cursor = p + 3;
        return COMBO_OPERAND_ADC;
    }
    return 0;
}

typedef struct {
    const char *symbol;
    unsigned operation;
} TextOperator;

static int read_binary_expression(const char *p, const TextOperator *operators, size_t count,
                                  unsigned *left, unsigned *right, unsigned *operation)
{
    size_t i, length;
    if (!p || !(*left = read_operand(&p))) return 0;
    p = skip_space(p);
    for (i = 0; i < count; ++i) {
        length = strlen(operators[i].symbol);
        if (!strncmp(p, operators[i].symbol, length)) {
            p += length;
            *operation = operators[i].operation;
            return (*right = read_operand(&p)) && !*skip_space(p);
        }
    }
    return 0;
}

int combo_compare_parse_text(const char *text, int *argument)
{
    static const TextOperator operators[] = {
        {">=", COMBO_COMPARE_GE}, {"<=", COMBO_COMPARE_LE}, {"!=", COMBO_COMPARE_NE},
        {"<>", COMBO_COMPARE_NE}, {"==", COMBO_COMPARE_EQ},
        {"≥", COMBO_COMPARE_GE}, {"≤", COMBO_COMPARE_LE}, {"≠", COMBO_COMPARE_NE},
        {"<", COMBO_COMPARE_LT}, {">", COMBO_COMPARE_GT}, {"=", COMBO_COMPARE_EQ}
    };
    unsigned left, right, operation;
    int encoded;
    if (!argument || !read_binary_expression(text, operators, sizeof(operators) / sizeof(operators[0]),
                                             &left, &right, &operation)) return 0;
    encoded = combo_compare_pack(left, right, operation);
    if (encoded < 0) return 0;
    *argument = encoded;
    return 1;
}

static void write_operand(char text[4], unsigned operand)
{
    if (operand == COMBO_OPERAND_ADC) strcpy(text, "ADC");
    else sprintf(text, "V%u", operand);
}

static void write_binary_expression(char text[16], unsigned lhs, const char *symbol, unsigned rhs)
{
    char left[4], right[4];
    write_operand(left, lhs);
    write_operand(right, rhs);
    sprintf(text, "%s%s%s", left, symbol, right);
}

int combo_compare_format(char text[16], int argument)
{
    ComboComparison comparison;
    if (!text || !combo_compare_unpack(argument, &comparison)) return 0;
    write_binary_expression(text, comparison.left, combo_compare_symbol(comparison.operation), comparison.right);
    return 1;
}

const char *combo_arith_symbol(unsigned operation)
{
    static const char *const symbols[] = {"+", "-", "*", "/", "%"};
    return operation < sizeof(symbols) / sizeof(symbols[0]) ? symbols[operation] : "?";
}

int combo_arith_parse_text(const char *text, int *argument)
{
    static const TextOperator operators[] = {
        {"+", COMBO_ARITH_ADD}, {"-", COMBO_ARITH_SUB}, {"*", COMBO_ARITH_MUL},
        {"/", COMBO_ARITH_DIV}, {"%", COMBO_ARITH_MOD}, {"×", COMBO_ARITH_MUL},
        {"÷", COMBO_ARITH_DIV}, {"−", COMBO_ARITH_SUB}
    };
    unsigned left, right, operation;
    int encoded;
    if (!argument || !read_binary_expression(text, operators, sizeof(operators) / sizeof(operators[0]),
                                             &left, &right, &operation)) return 0;
    encoded = combo_arith_pack(left, right, operation);
    if (encoded < 0) return 0;
    *argument = encoded;
    return 1;
}

int combo_arith_format(char text[16], int argument)
{
    ComboArithmetic arithmetic;
    if (!text || !combo_arith_unpack(argument, &arithmetic)) return 0;
    write_binary_expression(text, arithmetic.left, combo_arith_symbol(arithmetic.operation), arithmetic.right);
    return 1;
}

static const char *const action_names[CA_COUNT] = {
    "启动计时", "暂停或继续计时", "计时回初值", "计时推进一步",
    "启动 ADC 采样", "显示计时值", "显示 ADC 值", "显示通用值",
    "显示固定数字", "清除数码管", "控制显示冻结", "控制显示亮灭",
    "设置 LED 位图", "LED 显示 ADC 值", "循环移动 LED", "LED 跟随 PA 开关",
    "输出 DAC 波形一步", "DAC 输出 ADC 值", "设置 DAC 码",
    "启动 SRAM 写入与回读", "在 SRAM 记录 ADC 值",
    "设置通用值", "通用值加减", "设置标志", "翻转标志",
    "停止计时", "取消 ADC 采样", "分区显示分秒", "分区显示 ADC 十进制",
    "分区显示通用值", "移动数码管内容", "补零移动 LED", "操作 LED 掩码",
    "选择 DAC 波形", "选定 DAC 波形输出一步", "从 SRAM 读通用值",
    "向 SRAM 写通用值", "采样码写入通用值", "PA 开关值写入通用值",
    "分区显示秒数", "分区显示 ADC 十六进制", "调用手写子程序",
    "控制分区亮灭", "控制分区冻结", "设置指定变量", "加减指定变量",
    "采样码写入指定变量", "记录采样最大值", "复制指定变量", "分区显示指定变量",
    "启动附加计时器", "暂停或继续附加计时器", "复位附加计时器", "分区显示附加计时器",
    "累加有效采样码", "指定变量整数除法", "指定变量写入通用值", "DAC 输出指定变量",
    "设置 8254 方波周期", "变量限幅或循环计数", "启动单次延时", "取消单次延时",
    "显示窗口内的数字", "接收十进制数字键", "启动 8254 外部计数",
    "开始播放 DAC 样点表", "推进一个 DAC 样点", "停止 DAC 样点表",
    "开始收集 ADC 样本", "取消当前 ADC 批次", "统计结果写入变量",
    "定义 SRAM 记录", "从 SRAM 记录读取指定条", "向 SRAM 记录写入指定条",
    "向 SRAM 记录顺序写入", "从 SRAM 记录顺序读取", "SRAM 记录索引回到首条",
    "启动完整时长的单次延时",
    "按变量索引读 SRAM", "按变量索引写 SRAM", "逐条读取有效 SRAM 记录",
    "读取有效 SRAM 条数", "清空 SRAM 有效标记",
    "倒序播放 DAC 样点表", "暂停或继续 DAC 样点表", "按同一索引写入多字段 SRAM",
    "分区保持当前画面", "按同一索引读取多字段 SRAM", "变量运算赋值",
    "启动或重启周期任务", "暂停或继续周期任务", "取消周期任务", "控制 ADC 确认会话",
    "读取本次确认样本的均值"
};

static const char *const logic_names[CL_COUNT] = {
    "单条件", "且", "或", "1 且 2 且 3", "1 或 2 或 3",
    "1 且（2 或 3）", "1 或（2 且 3）", "（1 或 2）且 3", "（1 且 2）或 3"
};

const char *combo_event_name(int event)
{
    return event >= 0 && event < CE_COUNT ? event_names[event] : "未知事件";
}

const char *combo_condition_name(int condition)
{
    return condition >= 0 && condition < CC_COUNT ? condition_names[condition] : "未知条件";
}

const char *combo_action_name(int action)
{
    if (action == CA_VAR_ARITHMETIC) return "变量运算赋值";
    return action >= 0 && action < CA_COUNT && action_names[action] ? action_names[action] : "未知动作";
}

const char *combo_logic_name(int logic)
{
    return logic >= 0 && logic < CL_COUNT ? logic_names[logic] : "未知关系";
}

#define ON(event, parameter, action, argument) \
    {event, parameter, CC_ALWAYS, 0, action, argument, 0, CL_SINGLE, CC_ALWAYS, 0}
#define WHEN(event, parameter, condition, threshold, action, argument) \
    {event, parameter, condition, threshold, action, argument, 0, CL_SINGLE, CC_ALWAYS, 0}
#define DIGITS(event, parameter, condition, value, width) \
    {event, parameter, condition, 0, CA_DISPLAY_TEXT, value, width, CL_SINGLE, CC_ALWAYS, 0}
#define EXT(event, parameter, condition, threshold, action, argument, extra) \
    {event, parameter, condition, threshold, action, argument, extra, CL_SINGLE, CC_ALWAYS, 0}
#define BOTH(event, parameter, condition, threshold, second, other, action, argument, extra) \
    {event, parameter, condition, threshold, action, argument, extra, CL_AND, second, other}
#define EITHER(event, parameter, condition, threshold, second, other, action, argument, extra) \
    {event, parameter, condition, threshold, action, argument, extra, CL_OR, second, other}

static const ComboRule adc_display[] = {
    ON(CE_PERIOD, 250, CA_ADC_START, 0),
    ON(CE_ADC_DONE, 0, CA_DISPLAY_ADC, 0),
    ON(CE_KEY, 0xA, CA_DISPLAY_FREEZE, 2),
    WHEN(CE_PERIOD, 500, CC_ADC_GE, 160, CA_DISPLAY_BLINK, 2),
    WHEN(CE_PERIOD, 500, CC_ADC_LT, 160, CA_DISPLAY_BLINK, 0)
};

static const ComboRule countdown_dac[] = {
    ON(CE_BOOT, 0, CA_DISPLAY_TIME, 0),
    ON(CE_KEY, 0xA, CA_TIMER_START, 0),
    ON(CE_KEY, 0xA, CA_DISPLAY_TIME, 0),
    ON(CE_KEY, 0xB, CA_TIMER_PAUSE, 0),
    ON(CE_KEY, 0xC, CA_TIMER_RESET, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_TIME, 0),
    ON(CE_KEY, 0xC, CA_DAC_SET, 0),
    WHEN(CE_PERIOD, 1000, CC_RUNNING, 0, CA_TIMER_STEP, 0),
    ON(CE_PERIOD, 1000, CA_DISPLAY_TIME, 0),
    WHEN(CE_PERIOD, 50, CC_RUNNING, 0, CA_DAC_STEP, 2),
    ON(CE_TIMER_DONE, 0, CA_DAC_SET, 0)
};

static const ComboRule running_led_adc[] = {
    ON(CE_BOOT, 0, CA_LED_SET, 1),
    ON(CE_KEY, 0xA, CA_FLAG_TOGGLE, 0),
    WHEN(CE_KEY, 0xA, CC_FLAG_CLEAR, 0, CA_LED_SET, 1),
    WHEN(CE_KEY, 0xA, CC_FLAG_SET, 0, CA_LED_SET, 0),
    WHEN(CE_KK1, 0, CC_FLAG_CLEAR, 0, CA_LED_SHIFT, 1),
    WHEN(CE_PERIOD, 500, CC_FLAG_SET, 0, CA_ADC_START, 0),
    WHEN(CE_ADC_DONE, 0, CC_FLAG_SET, 0, CA_LED_ADC, 0)
};

static const ComboRule adc_dac_sram[] = {
    ON(CE_PERIOD, 200, CA_ADC_START, 0),
    ON(CE_ADC_DONE, 0, CA_DAC_ADC, 0),
    ON(CE_ADC_DONE, 0, CA_SRAM_LOG_ADC, 0)
};

static const ComboRule sram_display[] = {
    DIGITS(CE_BOOT, 0, CC_ALWAYS, 0, 4),
    ON(CE_KEY, 0xA, CA_SRAM_VERIFY, 0),
    DIGITS(CE_KEY, 0xA, CC_ALWAYS, 8888, 4),
    DIGITS(CE_SRAM_DONE, 0, CC_SRAM_OK, 1111, 4),
    DIGITS(CE_SRAM_DONE, 0, CC_SRAM_BAD, 9999, 4)
};

static const ComboRule double_pulse_led[] = {
    ON(CE_BOOT, 0, CA_LED_SET, 1),
    ON(CE_KK2, 0, CA_FLAG_TOGGLE, 0),
    WHEN(CE_KK1, 0, CC_FLAG_CLEAR, 0, CA_LED_SHIFT, 1),
    WHEN(CE_KK1, 0, CC_FLAG_SET, 0, CA_LED_SHIFT, -1),
    ON(CE_KEY, 0xC, CA_FLAG_SET, 0),
    ON(CE_KEY, 0xC, CA_LED_SET, 1)
};

static const ComboRule switches_dac[] = {
    ON(CE_BOOT, 0, CA_DAC_SET, 0),
    ON(CE_PERIOD, 100, CA_LED_SWITCH, 0),
    WHEN(CE_PERIOD, 100, CC_SW_MASK, 1, CA_DAC_STEP, 0)
};

static const ComboRule pulse_counter[] = {
    ON(CE_BOOT, 0, CA_DISPLAY_VALUE, 0),
    ON(CE_KK1, 0, CA_VALUE_ADD, 1),
    ON(CE_KK1, 0, CA_DISPLAY_VALUE, 0),
    ON(CE_KEY, 0xC, CA_VALUE_SET, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_VALUE, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_BLINK, 0),
    WHEN(CE_PERIOD, 500, CC_VALUE_GE, 16, CA_DISPLAY_BLINK, 2),
    WHEN(CE_PERIOD, 500, CC_VALUE_LT, 16, CA_DISPLAY_BLINK, 0)
};

static const ComboRule manual_adc[] = {
    ON(CE_KK1, 0, CA_ADC_START, 0),
    ON(CE_KEY, 0xD, CA_ADC_START, 0),
    ON(CE_ADC_DONE, 0, CA_DISPLAY_ADC, 0),
    ON(CE_KEY, 0xA, CA_DISPLAY_FREEZE, 2),
    ON(CE_KEY, 0xC, CA_DISPLAY_FREEZE, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_CLEAR, 0)
};

static const ComboRule sram_dac_led[] = {
    ON(CE_BOOT, 0, CA_LED_SET, 0),
    ON(CE_BOOT, 0, CA_DAC_SET, 0),
    ON(CE_KEY, 0xA, CA_SRAM_VERIFY, 0),
    ON(CE_KEY, 0xA, CA_LED_SET, 0x18),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_OK, 0, CA_LED_SET, 0x01),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_OK, 0, CA_DAC_SET, 0x00),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_BAD, 0, CA_LED_SET, 0x80),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_BAD, 0, CA_DAC_SET, 0xFF)
};

static const ComboRule seconds_adc_split[] = {
    EXT(CE_BOOT, 0, CC_ALWAYS, 0, CA_DISPLAY_SECONDS_AT, 1, 3),
    ON(CE_KEY, 0xA, CA_TIMER_START, 0),
    EXT(CE_KEY, 0xA, CC_ALWAYS, 0, CA_DISPLAY_SECONDS_AT, 1, 3),
    ON(CE_KEY, 0xB, CA_TIMER_PAUSE, 0),
    ON(CE_KEY, 0xC, CA_TIMER_RESET, 0),
    EXT(CE_KEY, 0xC, CC_ALWAYS, 0, CA_DISPLAY_SECONDS_AT, 1, 3),
    ON(CE_RUN_PERIOD, 1000, CA_TIMER_STEP, 0),
    EXT(CE_RUN_PERIOD, 1000, CC_ALWAYS, 0, CA_DISPLAY_SECONDS_AT, 1, 3),
    EXT(CE_TIMER_DONE, 0, CC_ALWAYS, 0, CA_DISPLAY_SECONDS_AT, 1, 3),
    ON(CE_PERIOD, 250, CA_ADC_START, 0),
    EXT(CE_ADC_DONE, 0, CC_ADC_VALID, 0, CA_DISPLAY_ADC_AT, 4, 3)
};

static const ComboRule time_hex_split[] = {
    ON(CE_BOOT, 0, CA_DISPLAY_TIME_AT, 1),
    ON(CE_KEY, 0xA, CA_TIMER_START, 0),
    ON(CE_KEY, 0xA, CA_DISPLAY_TIME_AT, 1),
    ON(CE_KEY, 0xB, CA_TIMER_PAUSE, 0),
    ON(CE_KEY, 0xC, CA_TIMER_RESET, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_TIME_AT, 1),
    ON(CE_RUN_PERIOD, 1000, CA_TIMER_STEP, 0),
    ON(CE_RUN_PERIOD, 1000, CA_DISPLAY_TIME_AT, 1),
    ON(CE_TIMER_DONE, 0, CA_DISPLAY_TIME_AT, 1),
    ON(CE_KEY, 0xD, CA_ADC_START, 0),
    ON(CE_ADC_DONE, 0, CA_DISPLAY_ADC_HEX_AT, 5)
};

static const ComboRule relative_timer_dac[] = {
    ON(CE_BOOT, 0, CA_DISPLAY_TIME, 0),
    ON(CE_BOOT, 0, CA_DAC_SELECT, 2),
    ON(CE_KEY, 0xA, CA_TIMER_START, 0),
    ON(CE_KEY, 0xA, CA_DISPLAY_TIME, 0),
    ON(CE_KEY, 0xB, CA_TIMER_PAUSE, 0),
    ON(CE_KEY, 0xC, CA_TIMER_RESET, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_TIME, 0),
    ON(CE_KEY, 0xD, CA_TIMER_STOP, 1),
    ON(CE_RUN_PERIOD, 1000, CA_TIMER_STEP, 0),
    ON(CE_RUN_PERIOD, 1000, CA_DISPLAY_TIME, 0),
    ON(CE_TIMER_DONE, 0, CA_DISPLAY_TIME, 0),
    ON(CE_PERIOD, 50, CA_DAC_NEXT, 0)
};

static const ComboRule adc_timeout_retry[] = {
    ON(CE_KEY, 0xA, CA_VALUE_SET, 0),
    WHEN(CE_KEY, 0xA, CC_ADC_BUSY, 0, CA_ADC_CANCEL, 0),
    ON(CE_KEY, 0xA, CA_ADC_START, 0),
    ON(CE_KEY, 0xC, CA_ADC_CANCEL, 0),
    ON(CE_KEY, 0xC, CA_LED_SET, 0),
    EXT(CE_ADC_TIMEOUT, 0, CC_ALWAYS, 0, CA_LED_BITS, 0x80, 1),
    BOTH(CE_ADC_TIMEOUT, 0, CC_ADC_FAILED, 0, CC_VALUE_EQ, 0, CA_ADC_START, 0, 0),
    ON(CE_ADC_TIMEOUT, 0, CA_VALUE_ADD, 1),
    WHEN(CE_ADC_DONE, 0, CC_ADC_VALID, 0, CA_LED_ADC, 0),
    WHEN(CE_ADC_DONE, 0, CC_VALUE_NE, 0, CA_VALUE_SET, 0)
};

static const ComboRule switch_pulse_lamps[] = {
    EXT(CE_BOOT, 0, CC_SW_MASK, 1, CA_LED_BITS, 1, 1),
    WHEN(CE_SWITCH_CHANGED, 1, CC_SW_MASK, 1, CA_LED_SET, 0x18),
    EXT(CE_SWITCH_CHANGED, 1, CC_SW_CLEAR, 1, CA_LED_BITS, 0xFF, 0),
    BOTH(CE_KK1, 0, CC_SW_MASK, 1, CC_SW_CLEAR, 2, CA_LED_SHIFT_ZERO, 1, 0),
    WHEN(CE_KK1, 0, CC_SW_MASK, 3, CA_LED_SHIFT_ZERO, -1),
    EXT(CE_KK2, 0, CC_SW_MASK, 1, CA_LED_BITS, 0x81, 2)
};

static const ComboRule wave_selection[] = {
    ON(CE_BOOT, 0, CA_DISPLAY_VALUE, 0),
    ON(CE_BOOT, 0, CA_FLAG_SET, 1),
    ON(CE_KEY, 0xA, CA_DAC_SELECT, 0),
    ON(CE_KEY, 0xA, CA_VALUE_SET, 0),
    ON(CE_KEY, 0xB, CA_DAC_SELECT, 1),
    ON(CE_KEY, 0xB, CA_VALUE_SET, 1),
    ON(CE_KEY, 0xC, CA_DAC_SELECT, 2),
    ON(CE_KEY, 0xC, CA_VALUE_SET, 2),
    ON(CE_KEY, 0xD, CA_DAC_SELECT, 3),
    ON(CE_KEY, 0xD, CA_VALUE_SET, 3),
    ON(CE_KEY_ANY, 0, CA_DISPLAY_VALUE, 0),
    ON(CE_KEY, 0xF, CA_FLAG_TOGGLE, 0),
    BOTH(CE_PERIOD, 100, CC_FLAG_SET, 0, CC_DAC_WAVE, 0, CA_DAC_NEXT, 0, 0),
    BOTH(CE_PERIOD, 250, CC_FLAG_SET, 0, CC_DAC_WAVE, 1, CA_DAC_NEXT, 0, 0),
    BOTH(CE_PERIOD, 100, CC_FLAG_SET, 0, CC_DAC_WAVE, 2, CA_DAC_NEXT, 0, 0),
    BOTH(CE_PERIOD, 500, CC_FLAG_SET, 0, CC_DAC_WAVE, 3, CA_DAC_NEXT, 0, 0)
};

static const ComboRule sample_memory[] = {
    ON(CE_KEY, 0xA, CA_ADC_START, 0),
    ON(CE_ADC_DONE, 0, CA_VALUE_ADC, 0),
    ON(CE_ADC_DONE, 0, CA_SRAM_STORE_VALUE, 1),
    ON(CE_ADC_DONE, 0, CA_FLAG_SET, 1),
    EXT(CE_ADC_DONE, 0, CC_ALWAYS, 0, CA_DISPLAY_VALUE_AT, 1, 3),
    WHEN(CE_KEY, 0xB, CC_FLAG_SET, 0, CA_SRAM_LOAD_VALUE, 1),
    EXT(CE_KEY, 0xB, CC_FLAG_SET, 0, CA_DISPLAY_VALUE_AT, 4, 3),
    ON(CE_KEY, 0xC, CA_VALUE_SET, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_CLEAR, 0)
};

static const ComboRule keypad_scroll[] = {
    DIGITS(CE_BOOT, 0, CC_ALWAYS, 123456, 6),
    EITHER(CE_KEY_ANY, 0, CC_KEY_IS, 0, CC_KEY_IS, 0xA, CA_DISPLAY_SHIFT, 1, 1),
    EITHER(CE_KEY_ANY, 0, CC_KEY_IS, 1, CC_KEY_IS, 0xB, CA_DISPLAY_SHIFT, -1, 0),
    DIGITS(CE_KEY, 0xC, CC_ALWAYS, 123456, 6),
    WHEN(CE_KEY, 0xF, CC_DISPLAY_FROZEN, 0, CA_DISPLAY_FREEZE, 0),
    ON(CE_KEY, 0xD, CA_DISPLAY_FREEZE, 2)
};

static const ComboRule switch_value_dac[] = {
    ON(CE_BOOT, 0, CA_LED_SWITCH, 0),
    ON(CE_BOOT, 0, CA_VALUE_SWITCH, 0),
    ON(CE_BOOT, 0, CA_DAC_SET, 0),
    ON(CE_SWITCH_CHANGED, 0xFF, CA_VALUE_SWITCH, 0),
    ON(CE_VALUE_CHANGED, 0, CA_LED_SWITCH, 0),
    WHEN(CE_VALUE_CHANGED, 0, CC_VALUE_GE, 128, CA_DAC_SET, 0xFF),
    WHEN(CE_VALUE_CHANGED, 0, CC_VALUE_LT, 128, CA_DAC_SET, 0)
};

static const ComboRule sram_busy_output[] = {
    DIGITS(CE_BOOT, 0, CC_ALWAYS, 0, 4),
    ON(CE_BOOT, 0, CA_DAC_SET, 0),
    ON(CE_KEY, 0xA, CA_SRAM_VERIFY, 1),
    DIGITS(CE_KEY, 0xA, CC_ALWAYS, 8888, 4),
    WHEN(CE_PERIOD, 100, CC_SRAM_BUSY, 0, CA_DISPLAY_BLINK, 2),
    ON(CE_SRAM_DONE, 0, CA_DISPLAY_BLINK, 0),
    DIGITS(CE_SRAM_DONE, 0, CC_SRAM_OK, 1111, 4),
    DIGITS(CE_SRAM_DONE, 0, CC_SRAM_BAD, 9999, 4),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_OK, 0, CA_DAC_SET, 0x20),
    WHEN(CE_SRAM_DONE, 0, CC_SRAM_BAD, 0, CA_DAC_SET, 0xFF)
};

static const ComboRule armed_adc_output[] = {
    ON(CE_KEY, 0xA, CA_ADC_START, 0),
    DIGITS(CE_KEY, 0xA, CC_ADC_BUSY, 888, 3),
    ON(CE_KEY, 0xB, CA_FLAG_TOGGLE, 0),
    ON(CE_KEY, 0xC, CA_ADC_CANCEL, 0),
    ON(CE_KEY, 0xC, CA_DISPLAY_CLEAR, 0),
    ON(CE_ADC_DONE, 0, CA_DISPLAY_ADC, 0),
    BOTH(CE_ADC_DONE, 0, CC_FLAG_SET, 0, CC_ADC_GE, 160, CA_DAC_ADC, 0, 0),
    EITHER(CE_ADC_DONE, 0, CC_FLAG_CLEAR, 0, CC_ADC_LT, 160, CA_DAC_SET, 0, 0),
    DIGITS(CE_ADC_TIMEOUT, 0, CC_ADC_FAILED, 999, 3)
};

static const ComboRule terminal_count_led[] = {
    ON(CE_BOOT, 0, CA_LED_SET, 1),
    WHEN(CE_KEY, 0xA, CC_TIMER_IDLE, 0, CA_TIMER_START, 0),
    WHEN(CE_KEY, 0xA, CC_TIMER_DONE, 0, CA_TIMER_START, 0),
    ON(CE_KEY, 0xB, CA_TIMER_PAUSE, 0),
    ON(CE_KEY, 0xC, CA_TIMER_RESET, 0),
    ON(CE_KEY, 0xC, CA_LED_SET, 1),
    ON(CE_RUN_PERIOD, 1000, CA_TIMER_STEP, 0),
    BOTH(CE_RUN_PERIOD, 1000, CC_RUNNING, 0, CC_LED_MASK, 0x01, CA_LED_BITS, 0x40, 2),
    ON(CE_TIMER_DONE, 0, CA_LED_SET, 0x80)
};

#undef ON
#undef WHEN
#undef DIGITS
#undef EXT
#undef BOTH
#undef EITHER

typedef struct {
    const char *name;
    const char *description;
    const ComboRule *rule;
    int rows;
    int adc_mode;
    int sram_words;
    int timer_first;
    int timer_last;
    const char *const *var_names;
} ComboExample;

#define WITH_TIMER(name, description, rules, adc_mode, words, first, last) \
    {name, description, rules, (int)(sizeof(rules) / sizeof((rules)[0])), adc_mode, words, first, last, NULL}
#define EXAMPLE(name, description, rules, adc_mode, words) \
    WITH_TIMER(name, description, rules, adc_mode, words, 30, 0)

static const ComboExample examples[] = {
    EXAMPLE("定时采样、冻结与越限闪烁",
            "每 250 ms 采样并显示。按 A 冻结或恢复数字。采样值达到 160 时每 500 ms 翻转亮灭，低于阈值恢复常亮。",
            adc_display, TASK_ADC_IRQ, 16),
    EXAMPLE("按键倒计时联动 DAC 三角波",
            "A 设为 30 并启动，B 暂停或继续，C 回初值。运行时每次 1 s 周期事件减一，每 50 ms 输出一个三角波样点。到零和复位时 DAC 输出 0。",
            countdown_dac, TASK_ADC_DELAY, 16),
    EXAMPLE("脉冲流水灯与 ADC 显示切换",
            "初始亮 D0。KK1 每次移一位。按 A 切换到 ADC 模式，每 500 ms 采样并用同一组 LED 显示。",
            running_led_adc, TASK_ADC_DELAY, 16),
    EXAMPLE("ADC 转发 DAC 并记录 SRAM",
            "每 200 ms 启动 ADC，用 EOC 中断接收结果。每个采样码同时送 DAC，并循环写入 SRAM 的 64 字记录区。",
            adc_dac_sram, TASK_ADC_IRQ, 64),
    EXAMPLE("按键检查 SRAM 并显示结果",
            "按 A 向 SRAM 写入并回读 16 个字。数码管用 8888 表示进行中，1111 表示通过，9999 表示失败。",
            sram_display, TASK_ADC_DELAY, 16),
    EXAMPLE("双脉冲流水灯与键盘复位",
            "KK1 移动亮灯，KK2 切换方向。按 C 恢复 D0 和默认方向。两路脉冲各占用一路 MIR。",
            double_pulse_led, TASK_ADC_DELAY, 16),
    EXAMPLE("拨码开关联动 LED 与 DAC",
            "每 100 ms 让 LED 跟随 PA 开关。K0 置位时，同一节拍让 DAC 输出一个锯齿波样点。",
            switches_dac, TASK_ADC_DELAY, 16),
    EXAMPLE("脉冲数码管计数与达到阈值闪烁",
            "KK1 每个脉冲加一，按 C 清零。计数达到 16 后，每 500 ms 切换一次数码管亮灭。",
            pulse_counter, TASK_ADC_DELAY, 16),
    EXAMPLE("外部或按键触发采样与保持",
            "KK1 或 D 触发 ADC，完成后显示采样值。A 冻结或恢复数字，C 恢复更新并清屏。",
            manual_adc, TASK_ADC_DELAY, 16),
    EXAMPLE("SRAM 回读联动 LED 与模拟信号",
            "按 A 向 SRAM 写入并回读 16 个字。通过亮 D0 且 DAC 输出 00H，失败亮 D7 且 DAC 输出 FFH。",
            sram_dac_led, TASK_ADC_DELAY, 16),
    EXAMPLE("左三位倒计时与右三位采样",
            "A 开始 30 秒倒计时，B 暂停或继续，C 恢复初值。左三位显示秒数，右三位每 250 ms 更新十进制采样码，暂停期间继续采样。",
            seconds_adc_split, TASK_ADC_IRQ, 16),
    WITH_TIMER("四位正计时与两位十六进制 ADC",
            "A 开始从 0 走到 59 秒，B 暂停，C 清零。D 触发 ADC，结果以两位十六进制显示在 X5、X6，左四位继续显示分秒。",
            time_hex_split, TASK_ADC_IRQ, 16, 0, 59),
    EXAMPLE("独立 DAC 与运行态计时",
            "A 开始 30 秒倒计时，B 暂停并保留未满一秒的进度，C 复位，D 停在当前值。DAC 每 50 ms 输出三角波样点。",
            relative_timer_dac, TASK_ADC_DELAY, 16),
    EXAMPLE("ADC 超时报警并重试",
            "A 启动 EOC 中断采样，C 撤销并清灯。等待超时亮 D7 并自动重试一次，成功后显示完整的 8 位采样码。",
            adc_timeout_retry, TASK_ADC_IRQ, 16),
    EXAMPLE("开关使能的双向补零移灯",
            "K0 开关灯组。K0 为 1 时 KK1 补零移灯，K1 决定方向，KK2 翻转 D0 与 D7。K0 回零时清灯。",
            switch_pulse_lamps, TASK_ADC_DELAY, 16),
    EXAMPLE("按键选 DAC 波形及采样节拍",
            "用 A、B、C、D 依次选择锯齿、方波、三角波和阶梯波。显示当前波形编号，F 暂停或继续输出。每种波形可用不同节拍。",
            wave_selection, TASK_ADC_DELAY, 16),
    EXAMPLE("ADC 定点存储与 SRAM 读回",
            "A 采样，把数字显示在左三位并写入 SRAM 索引 1，即 8000:0002。B 读回到右三位，C 清当前显示，便于验证存储。",
            sample_memory, TASK_ADC_IRQ, 16),
    EXAMPLE("按键控制数码管补位与回卷",
            "初始显示 123456。0 或 A 向右循环，1 或 B 向左移动并补空位。C 恢复原样，D 切换冻结，F 恢复更新。",
            keypad_scroll, TASK_ADC_DELAY, 16),
    EXAMPLE("拨码变化触发数值与 DAC 输出",
            "PA 拨码变化后更新通用值。值变化时 LED 跟随拨码，DAC 输出按 128 阈值切换在 00H 与 FFH 之间。",
            switch_value_dac, TASK_ADC_DELAY, 16),
    EXAMPLE("SRAM 校验进度与故障输出",
            "A 检查 512 字交替模式。校验期间显示 8888 并按节拍闪烁，通过显示 1111，失败显示 9999。DAC 输出对应状态码。",
            sram_busy_output, TASK_ADC_DELAY, 512),
    EXAMPLE("双条件控制 ADC 到 DAC",
            "A 采样，B 切换联动使能，C 撤销采样并清屏。仅在使能且采样值不低于 160 时转发 DAC，其余输出 00H，超时显示 999。",
            armed_adc_output, TASK_ADC_IRQ, 16),
    WITH_TIMER("计时完成切换 LED 灯样",
            "A 启动 5 秒倒计时，B 暂停或继续，C 复位亮 D0。运行中每秒翻转 D6，计时完成后单亮 D7。",
            terminal_count_led, TASK_ADC_DELAY, 16, 5, 0),
};

#undef EXAMPLE
#undef WITH_TIMER

int combo_profile_count(void)
{
    return (int)(sizeof(examples) / sizeof(examples[0]));
}

const char *combo_profile_name(int index)
{
    return index >= 0 && index < combo_profile_count() ? examples[index].name : "空白组合";
}

const char *combo_profile_text(int index)
{
    return index >= 0 && index < combo_profile_count() ? examples[index].description :
        "添加事件、条件和动作。程序依规则顺序执行同一事件的各项动作。";
}

void combo_empty(ComboSpec *spec)
{
    int index;
    memset(spec, 0, sizeof(*spec));
    spec->active = 1;
    for (index = 0; index < 4; index++) spec->io[index] = index;
    spec->timer_first = 30;
    spec->sram_words = 16;
}

void combo_profile(int index, ComboSpec *spec)
{
    const ComboExample *example;
    int slot;
    combo_empty(spec);
    if (index < 0 || index >= combo_profile_count()) return;
    example = &examples[index];
    spec->adc_mode = example->adc_mode;
    spec->sram_words = example->sram_words;
    spec->timer_first = example->timer_first;
    spec->timer_last = example->timer_last;
    spec->rows = example->rows;
    memcpy(spec->rule, example->rule, (size_t)example->rows * sizeof(spec->rule[0]));
    if (example->var_names)
        for (slot = 0; slot < COMBO_VAR_LIMIT && example->var_names[slot]; ++slot)
            strcpy(spec->var_name[slot], example->var_names[slot]);
}
