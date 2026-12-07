#include "comboblocks.h"
#include "combo.h"
#include "comboadcband.h"
#include "comboadcbatch.h"
#include "comboexternal.h"
#include "combodelays.h"
#include "combodisplayforms.h"
#include "combokeysequence.h"
#include "combosequence.h"

#include <stdio.h>
#include <string.h>

#define NUMBER(name, initial, minimum, maximum) {name, COMBO_BLOCK_NUMBER, initial, minimum, maximum}
#define KEY(name, initial) {name, COMBO_BLOCK_KEY, initial, 0, 15}

static const ComboBlock blocks[COMBO_BLOCK_COUNT] = {
    {
        "键控计时",
        "三个按键分别启动、暂停或继续、复位。仅在运行态按设定间隔推进一秒。"
        "起点和终点在硬件页设置，显示可另加分区显示秒数。",
        4, 4, {
            KEY("启动键", 10), KEY("暂停键", 11), KEY("复位键", 12),
            NUMBER("步进毫秒", 1000, 1, 65535)
        }
    }, {
        "分区显示秒数",
        "启动时、刷新周期和到时都将当前秒数写入选定数码位，显示带前导零。"
        "复位和暂停时也刷新同一区，可与另一侧 ADC 数值并排。",
        3, 3, {
            NUMBER("起始位 X", 1, 1, 6), NUMBER("显示位数", 3, 1, 6),
            NUMBER("刷新毫秒", 100, 1, 65535)
        }
    }, {
        "周期 ADC 采样",
        "按独立周期启动 ADC 转换，暂停计时期间也继续。等待方式使用硬件页设置。",
        1, 1, { NUMBER("采样毫秒", 250, 1, 65535) }
    }, {
        "分区显示 ADC",
        "采样完成并有效时刷新指定数码位。格式 0 为三位十进制，格式 1 为两位十六进制。",
        2, 1, { NUMBER("起始位 X", 4, 1, 5), NUMBER("显示格式", 0, 0, 1) }
    }, {
        "有效采样按键存 SRAM",
        "按指定键时，将最近一次有效 ADC 码复制到通用值，再写入指定 SRAM 字。"
        "这两条规则占用通用值。字索引从 0 开始，SRAM 校验期间也会跳过写入。",
        2, 2, { KEY("保存键", 13), NUMBER("SRAM 字索引", 0, 0, 8191) }
    }, {
        "距终点分区闪烁",
        "运行中距离终点不超过设定秒数时，仅目标数码位闪烁，正计时和倒计时共用。"
        "X1 对应掩码 1，X6 对应 32。暂停或复位后在下一闪烁相位恢复显示。"
        "终点处理 0 为常亮，1 为继续闪烁。",
        4, 4, {
            NUMBER("距离秒数", 5, 0, 5999), NUMBER("相位毫秒", 500, 1, 65535),
            NUMBER("数码位掩码", 7, 1, 63), NUMBER("终点处理", 0, 0, 1)
        }
    }, {
        "流水灯",
        "启动时写入起始灯型，再按周期或脉冲移动。触发 0 为周期，1 为 KK1，2 为 KK2。"
        "正步长向 D7，负步长向 D0。填充 0 为补零，1 为循环。",
        5, 2, {
            NUMBER("触发方式", 0, 0, 2), NUMBER("移位毫秒", 250, 1, 65535),
            NUMBER("初始位掩码", 1, 0, 255), NUMBER("有符号步长", 1, -7, 7),
            NUMBER("填充方式", 1, 0, 1)
        }
    }, {
        "采样转送 DAC",
        "在 ADC 转换完成后将有效的 8 位采样码送给 DAC。可叠加周期或手动采样。",
        0, 1, {{0}}
    }, {
        "定时 DAC 波形",
        "以固定间隔输出波形样点，指定按键可以切换波形。"
        "波形 0 锯齿、1 方波、2 三角、3 阶梯。切换键值 -1 表示关闭。",
        4, 3, {
            NUMBER("样点毫秒", 50, 1, 65535), NUMBER("起始波形", 0, 0, 3),
            {"切换键或 -1", COMBO_BLOCK_KEY, 10, -1, 15},
            NUMBER("切换波形", 2, 0, 3)
        }
    }, {
        "SRAM 写入回读",
        "指定键启动硬件页 SRAM 范围的写入回读。"
        "模式 0 为递增，1 为 55AAH/AA55H 交替，2 为全 FFFFH。",
        2, 1, { KEY("校验键", 10), NUMBER("写入模式", 1, 0, 2) }
    }, {
        "SRAM 结果显示",
        "校验完成后按通过或失败显示固定数字。两种结果占用相同位宽，左对齐，并清空其余位。",
        3, 2, {
            NUMBER("通过数字", 1111, 0, 999999), NUMBER("失败数字", 9999, 0, 999999),
            NUMBER("显示位数", 4, 1, 6)
        }
    }, {
        "按键控制显示分区",
        "只改变掩码覆盖的数码位。控制方式 0 为亮灭，1 为冻结，2 为保持画面。"
        "保持画面期间内容继续更新，恢复后的第一帧显示最新内容。"
        "开始保持时已熄灭的位记录为空白。"
        "操作 0 为恢复，1 为熄灭、冻结或保持，2 为切换。",
        4, 1, {
            KEY("控制键", 14), NUMBER("数码位掩码", 7, 1, 63),
            NUMBER("控制方式", 0, 0, 2), NUMBER("操作", 2, 0, 2)
        }
    }, {
        "副计时器键控",
        "用独立按键启动、暂停或继续、复位计时器 2 或 3。运行时每秒推进。"
        "起点和终点在硬件页设置。",
        4, 3, {
            NUMBER("计时器编号", 2, 2, 3),
            KEY("启动键", 4), KEY("暂停键", 5), KEY("复位键", 6)
        }
    }, {
        "副计时器分区显示",
        "启动时、按周期和对应计时器到时将秒数写入指定数码位。"
        "掩码须连续，例如 7 为 X1～X3，56 为 X4～X6。",
        3, 3, {
            NUMBER("计时器编号", 2, 2, 3), NUMBER("数码位掩码", 56, 1, 63),
            NUMBER("刷新毫秒", 100, 1, 65535)
        }
    }, {
        "有效 ADC 统计",
        "每个有效样本按顺序写入最新值、更新最大值、累加样本次数。"
        "指定按键清空这三个独立变量。采样周期或采样键可另设。",
        4, 6, {
            NUMBER("最新值槽", 1, 1, COMBO_VAR_LIMIT), NUMBER("最大值槽", 2, 1, COMBO_VAR_LIMIT),
            NUMBER("次数槽", 3, 1, COMBO_VAR_LIMIT), KEY("清零键", 14)
        }
    }, {
        "按键切换阶段",
        "按指定键时检查阶段变量 V1～V8。当前值等于原阶段才写入下一阶段。"
        "阶段编号可按题目自行定义，变量上电从 0 开始。",
        4, 1, {
            KEY("触发键", 10), NUMBER("阶段变量", 1, 1, COMBO_VAR_LIMIT),
            NUMBER("原阶段", 0, 0, 65535), NUMBER("下一阶段", 1, 0, 65535)
        }
    }, {
        "计时到点切换阶段",
        "计时器 1～3 到点时检查阶段变量 V1～V8。当前值等于原阶段才写入下一阶段。"
        "计时的启动、暂停和起止秒数由相应计时功能设置。",
        4, 1, {
            NUMBER("计时器编号", 1, 1, COMBO_AUX_CLOCKS + 1),
            NUMBER("阶段变量", 1, 1, COMBO_VAR_LIMIT),
            NUMBER("原阶段", 1, 0, 65535), NUMBER("下一阶段", 2, 0, 65535)
        }
    }, {
        "ADC 分批均值",
        "第一组在有效采样后累加总和和次数。第二组在次数达到每批样本数时复制总和、"
        "整数除法求均值，再清零总和和次数。三个变量槽须专用且互异，采样触发可另设。"
        "如需显示、送 DAC 或保存，选第二组的主规则，填写对应动作后点「接续动作」。"
        "每批结束都执行这些动作，即使均值与上一批相同。",
        4, 6, {
            NUMBER("每批样本数", 3, 2, 255), NUMBER("总和变量", 1, 1, COMBO_VAR_LIMIT),
            NUMBER("次数变量", 2, 1, COMBO_VAR_LIMIT), NUMBER("均值变量", 3, 1, COMBO_VAR_LIMIT)
        }
    }, {
        "8254 分档方波",
        "用 18.432 kHz 驱动计数器 0，从 OUT0 输出方式 3 方波。"
        "启动后按前三个脉冲依次换档，随后保持末档。脉冲来源填 1 为 KK1+、2 为 KK2+。"
        "功能自动选择空闲变量保存档位。可在规则页修改各档周期。",
        5, 6, {
            NUMBER("脉冲来源", 1, 1, 2),
            NUMBER("初始毫秒", 2000, 1, COMBO_WAVE_PERIOD_MAX_MS),
            NUMBER("第1次后毫秒", 1000, 1, COMBO_WAVE_PERIOD_MAX_MS),
            NUMBER("第2次后毫秒", 500, 1, COMBO_WAVE_PERIOD_MAX_MS),
            NUMBER("第3次后毫秒", 250, 1, COMBO_WAVE_PERIOD_MAX_MS)
        }
    }, {
        "有界脉冲计次",
        "用指定变量累计 KK 脉冲。脉冲来源 1 为 KK1+、2 为 KK2+。"
        "末值处理 0 为保留上限，1 为到上限后下一次回到 0。可另选复位键将计数清零。"
        "用该变量变化作事件，再按计数值添加各档动作。",
        5, 2, {
            NUMBER("脉冲来源", 1, 1, 2), NUMBER("计数变量", 1, 1, COMBO_VAR_LIMIT),
            NUMBER("最大计数", 3, 1, 65535), NUMBER("末值处理", 0, 0, 1),
            {"复位键或 -1", COMBO_BLOCK_KEY, 12, -1, 15}
        }
    }, {
        "按键控制单次延时",
        "按启动键后开始等待，再按会重新等待完整时长。按取消键可终止等待，填 -1 可省略取消键。"
        "到时点亮掩码指定的 LED 位，填 0 可在规则页自行选择到时动作。",
        5, 3, {
            NUMBER("延时编号", 1, 1, COMBO_DELAY_SLOTS), KEY("启动键", 10),
            {"取消键或 -1", COMBO_BLOCK_KEY, 11, -1, 15},
            NUMBER("延时毫秒", 1000, 1, COMBO_DELAY_MAX_MS),
            NUMBER("到时点亮掩码", 1, 0, 255)
        }
    }, {
        "分区数字滚动",
        "开机将指定数字显示在起点，每隔设定时长移动一位，只刷新所选数码管。"
        "方向 1 向右、-1 向左。到边界时可停住、循环或往返。指定内容位数可保留前导零。"
        "复位键可将数字移回初始位置。",
        8, 14, {
            NUMBER("显示数字", 123, 0, 999999), NUMBER("内容位数", 3, 1, 6),
            NUMBER("起始位 X", 1, 1, 6), NUMBER("分区位数", 6, 1, 6),
            NUMBER("移动间隔（毫秒）", 1000, 1, 65535),
            NUMBER("方向（-1 或 1）", 1, -1, 1),
            NUMBER("保持0 循环1 往返2", 1, 0, 2),
            {"复位键或 -1", COMBO_BLOCK_KEY, -1, -1, 15}
        }
    }, {
        "键盘输入数字",
        "用 0～9 输入十进制数字，编辑区以设定位数补零。超出位数或数值上限的输入跳过。"
        "确认键将编辑值写入结果变量。清除键清空编辑区，保留上一次确认值。"
        "确认方式 0 为输入至少一位，1 为必须填满。结果变量填 0 时自动选空闲槽。",
        7, 6, {
            NUMBER("起始位 X", 1, 1, 6), NUMBER("输入位数", 3, 1, 6),
            NUMBER("数字上限", 999, 0, 65535),
            {"确认键", COMBO_BLOCK_KEY, 10, 10, 15},
            {"清除键", COMBO_BLOCK_KEY, 11, 10, 15},
            NUMBER("确认方式", 1, 0, 1),
            NUMBER("结果变量", 0, 0, COMBO_VAR_LIMIT)
        }
    }, {
        "8254 外部脉冲计数",
        "脉冲来源 1 为 KK1+、2 为 KK2+，接到 8254 CLK0。首个脉冲装载，之后递减，计满时触发一次。"
        "启动键填 -1 可上电启动。重装键填 -1 可省略，再按启动键也会重计。"
        "计满 DAC 码填 -1 时，可在规则页为外部计数完成事件自选动作。",
        5, 3, {
            NUMBER("脉冲来源", 1, 1, 2),
            NUMBER("实际脉冲数", 6, COMBO_EXT_MIN_PULSES, COMBO_EXT_MAX_PULSES),
            {"启动键或 -1", COMBO_BLOCK_KEY, 10, -1, 15},
            {"重装键或 -1", COMBO_BLOCK_KEY, 11, -1, 15},
            NUMBER("计满 DAC 码", 64, -1, 255)
        }
    }, {
        "定义 SRAM 记录",
        "定义 R1～R4 中的一个记录区。起始位置是 8000 段内的字节偏移，条数从首条开始计。"
        "每条可以占一个字节或一个字。不同记录可以交错，实际写入的字节不能重叠。",
        5, 1, {
            NUMBER("记录编号 R", 1, 1, COMBO_SRAM_RECORDS), NUMBER("起始字节偏移", 256, 0, 16383),
            NUMBER("条数", 4, 1, 16384), NUMBER("步长字节", 2, 1, 16384),
            NUMBER("每条字节", 1, 1, 2)
        }
    }, {
        "键控 SRAM 记录读写",
        "顺序读写使用各自的索引，末条后回到首条。指定索引模式使用同一固定索引，首条为 0。"
        "写入源和读取目标填 0 通用值或 1～8 变量编号，写入源还可选 9 有效 ADC 值。按键填 -1 可省略。",
        8, 3, {
            NUMBER("记录编号 R", 1, 1, COMBO_SRAM_RECORDS), NUMBER("顺序0 指定索引1", 0, 0, 1),
            NUMBER("指定索引", 0, 0, 16383), {"写入键或 -1", COMBO_BLOCK_KEY, 10, -1, 15},
            {"读取键或 -1", COMBO_BLOCK_KEY, 11, -1, 15},
            NUMBER("写入源", 1, 0, COMBO_SRAM_VALUE_ADC), NUMBER("读取目标", 2, 0, COMBO_VAR_LIMIT),
            {"回首键或 -1", COMBO_BLOCK_KEY, 12, -1, 15}
        }
    }, {
        "ADC 批量采样",
        "按设定周期发起转换，收满一批才触发完成。模式 0 完成一批后停止，模式 1 连续收集。"
        "启动键 -1 表示开机开始，取消键 -1 表示省略。取消只停止收集，已启动的转换仍可完成。"
        "保留上一批结果。"
        "如需把统计结果写入变量，再添加“ADC 批量统计绑定”。",
        5, 3, {
            NUMBER("采样毫秒", 250, 1, 65535), NUMBER("每批样本数", 4, 1, COMBO_ADC_BATCH_MAX),
            NUMBER("单次0 连续1", 0, 0, 1),
            {"启动键或 -1", COMBO_BLOCK_KEY, -1, -1, 15},
            {"取消键或 -1", COMBO_BLOCK_KEY, -1, -1, 15}
        }
    }, {
        "ADC 批量统计绑定",
        "在每一批完成时，将统计项写入选定变量。填 1～8 选变量，填 0 跳过该项，至少选一项。"
        "各项使用不同变量。均值保留整数商，可接续动作把结果送往显示、DAC 或 SRAM。",
        5, 5, {
            NUMBER("均值变量", 1, 0, COMBO_VAR_LIMIT), NUMBER("最小值变量", 2, 0, COMBO_VAR_LIMIT),
            NUMBER("最大值变量", 3, 0, COMBO_VAR_LIMIT), NUMBER("总和变量", 4, 0, COMBO_VAR_LIMIT),
            NUMBER("样本数变量", 5, 0, COMBO_VAR_LIMIT)
        }
    }, {
        "定周期 DAC 样点表",
        "先在硬件页填写 DAC 样点。每轮时长为样点数乘以推进间隔。"
        "启动键填 -1 可上电启动。停止键填 -1 可省略。结束码和停止码填 -1 均表示保持末值。",
        6, 3, {
            NUMBER("样点间隔毫秒", 125, 1, 65535),
            NUMBER("播放轮数", 3, 1, 65535),
            NUMBER("结束码", 0, -1, 255),
            {"启动键或 -1", COMBO_BLOCK_KEY, -1, -1, 15},
            {"停止键或 -1", COMBO_BLOCK_KEY, 11, -1, 15},
            NUMBER("停止码", 255, -1, 255)
        }
    }, {
        "同一索引写多字段 SRAM",
        "按指定键，使用同一变量索引把选定字段写到 2～4 个已定义的 SRAM 记录区。"
        "来源填 -1 省略、0 通用值、1～8 变量、9 有效 ADC。索引越界或 ADC 无效时整组跳过，成功后可加 1。",
        7, 1, {
            KEY("采集键", 10), NUMBER("共同索引变量", 2, 1, COMBO_VAR_LIMIT),
            NUMBER("R1 来源或 -1", 9, -1, COMBO_SRAM_VALUE_ADC), NUMBER("R2 来源或 -1", 3, -1, COMBO_SRAM_VALUE_ADC),
            NUMBER("R3 来源或 -1", -1, -1, COMBO_SRAM_VALUE_ADC), NUMBER("R4 来源或 -1", -1, -1, COMBO_SRAM_VALUE_ADC),
            NUMBER("成功后索引加 1", 0, 0, 1)
        }
    }, {
        "同一索引读多字段 SRAM",
        "用共同索引读取 2～4 个记录区，一起更新不同目标变量。目标填 -1 省略，0 通用值，1～8 变量。"
        "开启有效检查时，所选字段须在本次运行中都已写入。任一未写或索引越界时保留原值及索引。",
        8, 1, {
            KEY("读取键", 11), NUMBER("共同索引变量", 2, 1, COMBO_VAR_LIMIT),
            NUMBER("R1 目标或 -1", 1, -1, COMBO_VAR_LIMIT), NUMBER("R2 目标或 -1", 3, -1, COMBO_VAR_LIMIT),
            NUMBER("R3 目标或 -1", -1, -1, COMBO_VAR_LIMIT), NUMBER("R4 目标或 -1", -1, -1, COMBO_VAR_LIMIT),
            NUMBER("仅当全部字段有效", 1, 0, 1), NUMBER("成功后索引加 1", 0, 0, 1)
        }
    }, {
        "ADC 滞回切换输出",
        "连续达到上限或下限的有效样本分别确认上穿和下穿，限内保持状态。"
        "确认数按上穿/下穿填写，各为 1～16。首次方向 0 只建立状态，1 高侧、2 低侧、3 两侧也执行对应动作。"
        "采样间隔填 0 可沿用现有触发。"
        "输出设备填 0 DAC、1 LED。码填 -1 可省略该方向，至少保留一个方向。",
        8, 3, {
            NUMBER("下限", 64, 0, 254), NUMBER("上限", 128, 1, 255), NUMBER("采样间隔毫秒", 250, 0, 65535),
            NUMBER("DAC 0 / LED 1", 0, 0, 1), NUMBER("上穿输出码或 -1", 160, -1, 255),
            NUMBER("下穿输出码或 -1", 0, -1, 255),
            {"确认数 上穿/下穿", COMBO_BLOCK_BAND_COUNTS, 0, 1, COMBO_ADC_BAND_SAMPLE_LIMIT},
            NUMBER("首次输出方向", 0, 0, COMBO_ADC_BAND_EITHER)
        }
    }, {
        "限时按键序列",
        "按设定顺序依次按键。从第一个正确按键起计总时限，允许相邻键相同。"
        "错键填 0 忽略、1 取消本轮；取消后由下一次首键开启新一轮。"
        "完成和超时可分别输出，码填 -1 可省略该输出。输出设备填 0 DAC、1 LED。",
        6, COMBO_KEY_SEQUENCE_LIMIT + 9, {
            {"按键顺序", COMBO_BLOCK_KEYS, 0, 2, COMBO_KEY_SEQUENCE_LIMIT},
            NUMBER("总时限毫秒", 1000, 1, COMBO_DELAY_MAX_MS), NUMBER("错键忽略0取消1", 1, 0, 1),
            NUMBER("DAC 0 / LED 1", 0, 0, 1), NUMBER("完成输出码或 -1", 64, -1, 255),
            NUMBER("超时输出码或 -1", 224, -1, 255)
        }
    }
};

#undef NUMBER
#undef KEY

static char block_error[220];

int combo_block_count(void)
{
    return COMBO_BLOCK_COUNT;
}

const ComboBlock *combo_block_info(int index)
{
    return index >= 0 && index < COMBO_BLOCK_COUNT ? &blocks[index] : NULL;
}

static ComboRule *add_rule(ComboSpec *spec, int event, int event_arg,
                           int action, int arg, int extra)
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

static const char *skip_block_spaces(const char *text)
{
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

static int key_sequence_values(const char *text, ComboKeySequence *sequence)
{
    const char *next;
    int key;
    text = skip_block_spaces(text);
    while (*text) {
        if (*text >= '0' && *text <= '9') key = *text - '0';
        else if (*text >= 'A' && *text <= 'F') key = *text - 'A' + 10;
        else if (*text >= 'a' && *text <= 'f') key = *text - 'a' + 10;
        else return 0;
        if (sequence->key_count == COMBO_KEY_SEQUENCE_LIMIT) return 0;
        sequence->key[sequence->key_count++] = (unsigned)key;
        next = skip_block_spaces(++text);
        if (*next == ',' || !strncmp(next, "，", strlen("，")) || !strncmp(next, "、", strlen("、"))) {
            next = skip_block_spaces(next + (*next == ',' ? 1u : strlen("，")));
            if (!*next) return 0;
        } else if (*next && next == text) return 0;
        text = next;
    }
    return sequence->key_count >= 2u;
}

static const char *band_count(const char *text, unsigned *count)
{
    unsigned value = 0;
    text = skip_block_spaces(text);
    while (*text >= '0' && *text <= '9') {
        value = value * 10u + (unsigned)(*text++ - '0');
        if (value > COMBO_ADC_BAND_SAMPLE_LIMIT) return NULL;
    }
    if (!value) return NULL;
    *count = value;
    return skip_block_spaces(text);
}

static int band_counts(const char *text, unsigned *rise, unsigned *fall)
{
    const char *next = band_count(text ? text : COMBO_BLOCK_BAND_COUNTS_DEFAULT, rise);
    if (!next) return 0;
    if (*next == '/') ++next;
    else if (!strncmp(next, "／", strlen("／"))) next += strlen("／");
    else return 0;
    next = band_count(next, fall);
    return next && !*next;
}

static const char *add_key_sequence(ComboSpec *spec, const int *value, const char *keys)
{
    ComboKeySequence sequence;
    const int output = value[3] ? CA_LED_SET : CA_DAC_SET;
    memset(&sequence, 0, sizeof(sequence));
    if (!key_sequence_values(keys ? keys : COMBO_BLOCK_KEYS_DEFAULT, &sequence))
        return "按键顺序请填写 2～8 个 0～F 键，用空格或逗号分开，例如 A B C。";
    sequence.duration_ms = (unsigned)value[1];
    sequence.reset_wrong = value[2];
    if (value[4] >= 0) {
        sequence.success_count = 1;
        sequence.success[0].action = output;
        sequence.success[0].arg = value[4];
    }
    if (value[5] >= 0) {
        sequence.timeout_count = 1;
        sequence.timeout[0].action = output;
        sequence.timeout[0].arg = value[5];
    }
    return combo_key_sequence_expand(spec, &sequence, NULL);
}

static ComboRule *guard(ComboRule *rule, int condition, int arg)
{
    rule->condition = condition;
    rule->condition_arg = arg;
    return rule;
}

static void second_condition(ComboRule *rule, int logic, int condition, int arg)
{
    rule->logic = logic;
    rule->condition2 = condition;
    rule->condition_arg2 = arg;
}

static int has_repeat(int first, int second, int third)
{
    return first == second || first == third || second == third;
}

static void add_phase_change(ComboSpec *spec, int event, int event_arg, const int *value)
{
    const int slot = value[1], current = value[2], next = value[3];
    guard(add_rule(spec, event, event_arg, CA_VAR_SET, slot, next),
          CC_VAR_EQ, (slot << 16) | current);
}

static void add_batch_mean(ComboSpec *spec, const int *value)
{
    const int samples = value[0], sum = value[1], count = value[2], result = value[3];
    ComboRule *rule;
    guard(add_rule(spec, CE_ADC_DONE, 0, CA_VAR_ACC_ADC, sum, 0), CC_ADC_VALID, 0);
    add_rule(spec, CE_CHAIN, 0, CA_VAR_ADD, count, 1);
    rule = guard(add_rule(spec, CE_ADC_DONE, 0, CA_VAR_COPY, result, sum), CC_ADC_VALID, 0);
    second_condition(rule, CL_AND, CC_VAR_GE, (count << 16) | samples);
    add_rule(spec, CE_CHAIN, 0, CA_VAR_DIV, result, samples);
    add_rule(spec, CE_CHAIN, 0, CA_VAR_SET, sum, 0);
    add_rule(spec, CE_CHAIN, 0, CA_VAR_SET, count, 0);
}

static const char *add_pit_wave(ComboSpec *spec, const int *value)
{
    ComboWaveSequence sequence;
    memset(&sequence, 0, sizeof(sequence));
    sequence.source = value[0];
    sequence.reset_key = -1;
    sequence.count = 4;
    memcpy(sequence.period_ms, value+1, 4*sizeof(int));
    return combo_wave_sequence_append(spec, &sequence, NULL);
}

static void add_finish_blink(ComboSpec *spec, const int *value)
{
    ComboRule *rule;
    const int distance = value[0], interval = value[1], mask = value[2];

    rule = guard(add_rule(spec, CE_PERIOD, interval, CA_ZONE_BLINK, mask, 2), CC_RUNNING, 0);
    second_condition(rule, CL_AND, CC_TIME_LEFT_LE, distance);

    if (distance < 5999) {
        rule = guard(add_rule(spec, CE_PERIOD, interval, CA_ZONE_BLINK, mask, 0), CC_RUNNING, 0);
        second_condition(rule, CL_AND, CC_TIME_LEFT_GE, distance + 1);
    }

    rule = guard(add_rule(spec, CE_PERIOD, interval, CA_ZONE_BLINK, mask, 0), CC_PAUSED, 0);
    second_condition(rule, CL_OR, CC_TIMER_IDLE, 0);

    if (value[3]) guard(add_rule(spec, CE_PERIOD, interval, CA_ZONE_BLINK, mask, 2), CC_TIMER_DONE, 0);
    else add_rule(spec, CE_TIMER_DONE, 0, CA_ZONE_BLINK, mask, 0);
}

static const char *append_rules(ComboSpec *spec, int index, const int *value, const char *text)
{
    static const int led_event[] = {CE_PERIOD, CE_KK1, CE_KK2};
    static const int display_action[] = {CA_ZONE_BLINK, CA_ZONE_FREEZE, CA_ZONE_HOLD_VISIBLE};
    int statistic;
    switch (index) {
    case COMBO_BLOCK_TIMER:
        if (has_repeat(value[0], value[1], value[2]))
            return "同一组计时的启动键、暂停键和复位键应分别设置。";
        add_rule(spec, CE_KEY, value[0], CA_TIMER_START, 0, 0);
        add_rule(spec, CE_KEY, value[1], CA_TIMER_PAUSE, 0, 0);
        add_rule(spec, CE_KEY, value[2], CA_TIMER_RESET, 0, 0);
        add_rule(spec, CE_RUN_PERIOD, value[3], CA_TIMER_STEP, 0, 0);
        break;
    case COMBO_BLOCK_SECONDS:
        add_rule(spec, CE_BOOT, 0, CA_DISPLAY_SECONDS_AT, value[0], value[1]);
        add_rule(spec, CE_PERIOD, value[2], CA_DISPLAY_SECONDS_AT, value[0], value[1]);
        add_rule(spec, CE_TIMER_DONE, 0, CA_DISPLAY_SECONDS_AT, value[0], value[1]);
        break;
    case COMBO_BLOCK_ADC_PERIOD:
        add_rule(spec, CE_PERIOD, value[0], CA_ADC_START, 0, 0);
        break;
    case COMBO_BLOCK_ADC_DISPLAY:
        guard(add_rule(spec, CE_ADC_DONE, 0, value[1] ? CA_DISPLAY_ADC_HEX_AT : CA_DISPLAY_ADC_AT,
                       value[0], value[1] ? 0 : 3), CC_ADC_VALID, 0);
        break;
    case COMBO_BLOCK_ADC_STORE:
        guard(add_rule(spec, CE_KEY, value[0], CA_VALUE_ADC, 0, 0), CC_ADC_VALID, 0);
        guard(add_rule(spec, CE_KEY, value[0], CA_SRAM_STORE_VALUE, value[1], 0), CC_ADC_VALID, 0);
        break;
    case COMBO_BLOCK_FINISH_BLINK:
        add_finish_blink(spec, value);
        break;
    case COMBO_BLOCK_LED_FLOW:
        if (!value[3]) return "流水灯步长应为 -7～-1 或 1～7。";
        add_rule(spec, CE_BOOT, 0, CA_LED_SET, value[2], 0);
        add_rule(spec, led_event[value[0]], value[0] ? 0 : value[1],
                 value[4] ? CA_LED_SHIFT : CA_LED_SHIFT_ZERO, value[3], 0);
        break;
    case COMBO_BLOCK_ADC_DAC:
        guard(add_rule(spec, CE_ADC_DONE, 0, CA_DAC_ADC, 0, 0), CC_ADC_VALID, 0);
        break;
    case COMBO_BLOCK_DAC_WAVE:
        add_rule(spec, CE_BOOT, 0, CA_DAC_SELECT, value[1], 0);
        if (value[2] >= 0) add_rule(spec, CE_KEY, value[2], CA_DAC_SELECT, value[3], 0);
        add_rule(spec, CE_PERIOD, value[0], CA_DAC_NEXT, 0, 0);
        break;
    case COMBO_BLOCK_SRAM_VERIFY:
        add_rule(spec, CE_KEY, value[0], CA_SRAM_VERIFY, value[1], 0);
        break;
    case COMBO_BLOCK_SRAM_RESULT:
        guard(add_rule(spec, CE_SRAM_DONE, 0, CA_DISPLAY_TEXT, value[0], value[2]), CC_SRAM_OK, 0);
        guard(add_rule(spec, CE_SRAM_DONE, 0, CA_DISPLAY_TEXT, value[1], value[2]), CC_SRAM_BAD, 0);
        break;
    case COMBO_BLOCK_DISPLAY_KEY:
        add_rule(spec, CE_KEY, value[0], display_action[value[2]], value[1], value[3]);
        break;
    case COMBO_BLOCK_AUX_CLOCK:
        if (has_repeat(value[1], value[2], value[3]))
            return "同一组计时的启动键、暂停键和复位键应分别设置。";
        add_rule(spec, CE_KEY, value[1], CA_CLOCK_START, value[0], 0);
        add_rule(spec, CE_KEY, value[2], CA_CLOCK_PAUSE, value[0], 0);
        add_rule(spec, CE_KEY, value[3], CA_CLOCK_RESET, value[0], 0);
        break;
    case COMBO_BLOCK_AUX_DISPLAY:
        add_rule(spec, CE_BOOT, 0, CA_CLOCK_SHOW, value[0], value[1]);
        add_rule(spec, CE_PERIOD, value[2], CA_CLOCK_SHOW, value[0], value[1]);
        add_rule(spec, CE_CLOCK_DONE, value[0], CA_CLOCK_SHOW, value[0], value[1]);
        break;
    case COMBO_BLOCK_ADC_STATS:
        if (has_repeat(value[0], value[1], value[2]))
            return "最新值、最大值和次数应使用三个不同的变量槽。";
        guard(add_rule(spec, CE_ADC_DONE, 0, CA_VAR_ADC, value[0], 0), CC_ADC_VALID, 0);
        add_rule(spec, CE_CHAIN, 0, CA_VAR_MAX_ADC, value[1], 0);
        add_rule(spec, CE_CHAIN, 0, CA_VAR_ADD, value[2], 1);
        add_rule(spec, CE_KEY, value[3], CA_VAR_SET, value[0], 0);
        add_rule(spec, CE_CHAIN, 0, CA_VAR_SET, value[1], 0);
        add_rule(spec, CE_CHAIN, 0, CA_VAR_SET, value[2], 0);
        break;
    case COMBO_BLOCK_KEY_PHASE:
        add_phase_change(spec, CE_KEY, value[0], value);
        break;
    case COMBO_BLOCK_CLOCK_PHASE:
        if (value[0] == 1) add_phase_change(spec, CE_TIMER_DONE, 0, value);
        else add_phase_change(spec, CE_CLOCK_DONE, value[0], value);
        break;
    case COMBO_BLOCK_ADC_MEAN:
        if (has_repeat(value[1], value[2], value[3]))
            return "总和、次数和均值应各用一个不同的变量槽。";
        add_batch_mean(spec, value);
        break;
    case COMBO_BLOCK_PULSE_COUNT:
        add_rule(spec, value[0] == 1 ? CE_KK1 : CE_KK2, 0, CA_VAR_STEP_LIMIT,
                 value[1], value[3] ? -value[2] : value[2]);
        if (value[4] >= 0) add_rule(spec, CE_KEY, value[4], CA_VAR_SET, value[1], 0);
        break;
    case COMBO_BLOCK_DELAY:
        if (value[1] == value[2]) return "单次延时的启动键和取消键应分别设置。";
        add_rule(spec, CE_KEY, value[1], CA_DELAY_ARM, value[0], value[3]);
        if (value[2] >= 0) add_rule(spec, CE_KEY, value[2], CA_DELAY_CANCEL, value[0], 0);
        if (value[4]) add_rule(spec, CE_DELAY_DONE, value[0], CA_LED_BITS, value[4], 1);
        break;
    case COMBO_BLOCK_EXT_CLOCK:
        add_rule(spec, value[2] < 0 ? CE_BOOT : CE_KEY, value[2] < 0 ? 0 : value[2],
                 CA_EXT_ARM, value[1], value[0]);
        if (value[3] >= 0 && value[3] != value[2])
            add_rule(spec, CE_KEY, value[3], CA_EXT_ARM, value[1], value[0]);
        if (value[4] >= 0) add_rule(spec, CE_EXT_DONE, 0, CA_DAC_SET, value[4], 0);
        break;
    case COMBO_BLOCK_SRAM_RECORD: {
        ComboSramRecord record;
        const char *error;
        int arg, extra;
        record.base = (unsigned)value[1];
        record.count = (unsigned)value[2];
        record.stride = (unsigned)value[3];
        record.width = (unsigned)value[4];
        error = combo_sram_record_pack((unsigned)value[0], &record, &arg, &extra);
        if (error) return error;
        add_rule(spec, CE_BOOT, 0, CA_SRAM_RECORD_DEFINE, arg, extra);
        break;
    }
    case COMBO_BLOCK_SRAM_RECORD_KEYS: {
        int packed = value[0] << 16;
        int indexed = value[1];
        int arg = packed | (indexed ? value[2] : 0);
        if (value[3] < 0 && value[4] < 0 && (value[7] < 0 || indexed))
            return "请为 SRAM 读写或回首至少指定一个按键。";
        if (value[3] >= 0)
            add_rule(spec, CE_KEY, value[3], indexed ? CA_SRAM_RECORD_STORE : CA_SRAM_RECORD_APPEND, arg, value[5]);
        if (value[4] >= 0)
            add_rule(spec, CE_KEY, value[4], indexed ? CA_SRAM_RECORD_LOAD : CA_SRAM_RECORD_NEXT, arg, value[6]);
        if (value[7] >= 0 && !indexed)
            add_rule(spec, CE_KEY, value[7], CA_SRAM_RECORD_REWIND, packed, 0);
        break;
    }
    case COMBO_BLOCK_ADC_BATCH:
        if (value[3] >= 0 && value[3] == value[4]) return "启动键与取消键应分别设置。";
        add_rule(spec, value[3] < 0 ? CE_BOOT : CE_KEY, value[3] < 0 ? 0 : value[3],
                 CA_ADC_BATCH_START, value[1], value[2]);
        guard(add_rule(spec, CE_PERIOD, value[0], CA_ADC_START, 0, 0), CC_ADC_BATCH_ACTIVE, 0);
        if (value[4] >= 0) add_rule(spec, CE_KEY, value[4], CA_ADC_BATCH_CANCEL, 0, 0);
        break;
    case COMBO_BLOCK_ADC_BATCH_BIND:
        for (statistic = 0; statistic < COMBO_ADC_BATCH_STAT_COUNT; ++statistic) {
            if (!value[statistic]) continue;
            add_rule(spec, CE_ADC_BATCH_DONE, 0, CA_ADC_BATCH_STORE, value[statistic], statistic);
        }
        break;
    case COMBO_BLOCK_ADC_BAND: {
        const int output = value[3] ? CA_LED_SET : CA_DAC_SET;
        unsigned rise, fall;
        if (!band_counts(text, &rise, &fall)) return "确认数填上穿/下穿，例如 3/2，各为 1～16。";
        if (value[2]) add_rule(spec, CE_PERIOD, value[2], CA_ADC_START, 0, 0);
        if (value[4] >= 0) add_rule(spec, CE_ADC_BAND,
            combo_adc_band_confirm_arg((unsigned)value[0], (unsigned)value[1], COMBO_ADC_BAND_RISE,
                                       rise, fall, (unsigned)value[7]), output, value[4], 0);
        if (value[5] >= 0) add_rule(spec, CE_ADC_BAND,
            combo_adc_band_confirm_arg((unsigned)value[0], (unsigned)value[1], COMBO_ADC_BAND_FALL,
                                       rise, fall, (unsigned)value[7]), output, value[5], 0);
        break;
    }
    case COMBO_BLOCK_DAC_TABLE:
        add_rule(spec, value[3] < 0 ? CE_BOOT : CE_KEY, value[3] < 0 ? 0 : value[3],
                 CA_DAC_TABLE_START, value[1], value[2]);
        add_rule(spec, CE_PERIOD, value[0], CA_DAC_TABLE_STEP, 0, 0);
        if (value[4] >= 0) add_rule(spec, CE_KEY, value[4], CA_DAC_TABLE_STOP, value[5], 0);
        break;
    case COMBO_BLOCK_SRAM_CAPTURE:
    case COMBO_BLOCK_SRAM_GROUP_READ: {
        int i, mask = 0, sources = 0;
        int reading = index == COMBO_BLOCK_SRAM_GROUP_READ;
        int options = reading ? (value[6] << 9) | (value[7] << 8) : value[6] << 8;
        for (i = 0; i < (int)COMBO_SRAM_RECORDS; ++i) {
            if (value[i + 2] < 0) continue;
            mask |= 1 << i;
            sources |= value[i + 2] << (i * 4);
        }
        add_rule(spec, CE_KEY, value[0], reading ? CA_SRAM_READ_FIELDS : CA_SRAM_CAPTURE_FIELDS,
                 options | (value[1] << 4) | mask, sources);
        break;
    }
    }
    return NULL;
}

const char *combo_block_append_text(ComboSpec *spec, int index,
                                    const int values[COMBO_BLOCK_FIELDS], const char *text)
{
    const ComboBlock *block = combo_block_info(index);
    ComboSpec candidate;
    ComboPlan plan;
    const char *error;
    int i, needed, value[COMBO_BLOCK_FIELDS] = {0};

    if (!spec || !block) return "请选择需要添加的功能。";
    if (spec->rows < 0 || spec->rows > COMBO_LIMIT) return "当前组合题的规则数量无效。";
    for (i = 0; i < block->fields; i++) {
        const ComboBlockField *field = &block->field[i];
        if (field->kind == COMBO_BLOCK_KEYS || field->kind == COMBO_BLOCK_BAND_COUNTS) continue;
        value[i] = values ? values[i] : field->initial;
        if (value[i] < field->minimum || value[i] > field->maximum) {
            if (field->kind == COMBO_BLOCK_KEY)
                sprintf(block_error, "%s应为 %s。", field->name,
                        field->minimum < 0 ? "-1 或 0～F" : field->minimum >= 10 ? "A～F" : "0～F");
            else sprintf(block_error, "%s应为 %d～%d。", field->name, field->minimum, field->maximum);
            return block_error;
        }
    }
    if (index == COMBO_BLOCK_KEY_SEQUENCE) return add_key_sequence(spec, value, text);
    if (index == COMBO_BLOCK_DISPLAY_SCROLL) {
        ComboDisplayScroll scroll;
        scroll.content = value[0];
        scroll.content_width = value[1];
        scroll.first = value[2];
        scroll.width = value[3];
        scroll.period_ms = value[4];
        scroll.direction = value[5];
        scroll.mode = value[6];
        scroll.reset_key = value[7];
        return combo_display_scroll_append(spec, &scroll, NULL);
    }
    if (index == COMBO_BLOCK_DIGIT_FORM) {
        ComboDigitForm form;
        form.first = value[0];
        form.width = value[1];
        form.maximum = value[2];
        form.confirm_key = value[3];
        form.clear_key = value[4];
        form.require_full = value[5];
        form.result_slot = value[6];
        return combo_digit_form_append(spec, &form, NULL, NULL, NULL);
    }
    needed = block->rules;
    if (index == COMBO_BLOCK_ADC_BAND) {
        if (value[0] >= value[1]) return "ADC 滞回下限须小于上限。";
        if (value[4] < 0 && value[5] < 0) return "至少为一个穿越方向选择输出码。";
        needed = (value[2] != 0) + (value[4] >= 0) + (value[5] >= 0);
    }
    if ((index == COMBO_BLOCK_DAC_WAVE && value[2] < 0) ||
        (index == COMBO_BLOCK_FINISH_BLINK && value[0] == 5999) ||
        (index == COMBO_BLOCK_PULSE_COUNT && value[4] < 0)) needed--;
    if (index == COMBO_BLOCK_DELAY) {
        if (value[2] < 0) --needed;
        if (!value[4]) --needed;
    }
    if (index == COMBO_BLOCK_EXT_CLOCK) {
        if (value[3] < 0 || value[3] == value[2]) --needed;
        if (value[4] < 0) --needed;
    }
    if (index == COMBO_BLOCK_SRAM_RECORD_KEYS) {
        if (value[3] < 0) --needed;
        if (value[4] < 0) --needed;
        if (value[7] < 0 || value[1]) --needed;
    }
    if (index == COMBO_BLOCK_ADC_BATCH && value[4] < 0) --needed;
    if (index == COMBO_BLOCK_ADC_BATCH_BIND) {
        unsigned slots = 0;
        needed = 0;
        for (i = 0; i < COMBO_ADC_BATCH_STAT_COUNT; ++i) {
            unsigned bit;
            if (!value[i]) continue;
            bit = 1u << (value[i] - 1);
            if (slots & bit) return "每项 ADC 统计应绑定到不同变量。";
            slots |= bit;
            ++needed;
        }
        if (!needed) return "至少为一项 ADC 统计选择变量。";
    }
    if (index == COMBO_BLOCK_DAC_TABLE) {
        if (!spec->dac_sample_count) return "请先在硬件页编辑 DAC 样点表。";
        if (value[4] >= 0 && value[3] == value[4]) return "DAC 启动键和停止键须不同。";
        for (i = 0; i < spec->rows; i++)
            if (spec->rule[i].action == CA_DAC_TABLE_STEP)
                return "已有推进 DAC 样点的规则，可在规则页调整它的间隔。";
        if (value[4] < 0) --needed;
    }
    if (needed > COMBO_LIMIT - spec->rows) {
        sprintf(block_error, "这组功能需要 %d 条规则，当前还能添加 %d 条。", needed, COMBO_LIMIT - spec->rows);
        return block_error;
    }
    if (index == COMBO_BLOCK_PIT_WAVE) return add_pit_wave(spec, value);
    candidate = *spec;
    error = append_rules(&candidate, index, value, text);
    if (error) return error;
    error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    return NULL;
}

const char *combo_block_append(ComboSpec *spec, int index,
                               const int values[COMBO_BLOCK_FIELDS])
{
    return combo_block_append_text(spec, index, values, NULL);
}
