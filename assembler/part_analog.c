#include "parts.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define ADC_PC4 (1u << PART_ADC_QUERY_PC4)
#define ADC_MODES (14u | ADC_PC4)
#define DAC_WAVES 124u
#define DAC_SHAPES 60u
#define DAC_SWITCH 128u
#define DAC_DWELL 256u
#define DAC_ONCE (1u << PART_DAC_SINGLE_CYCLE)
#define DAC_ONCE_PIT (1u << PART_DAC_SINGLE_CYCLE_PIT)
#define DAC_WAVE_CALLS (1u << PART_DAC_WAVE_CALLS)
#define DAC_BACKGROUND (1u << PART_DAC_BACKGROUND)
#define DAC_PLAYLIST (1u << PART_DAC_PLAYLIST)
#define DAC_SWITCH_MAP (1u << PART_DAC_SWITCH_MAP)
#define DAC_HALF_RECTIFIED (1u << PART_DAC_HALF_RECTIFIED)
#define DAC_TRAPEZOID (1u << PART_DAC_TRAPEZOID)
#define DAC_DUTY (1u << PART_DAC_DUTY)
#define DAC_ASYM_TRIANGLE (1u << PART_DAC_ASYM_TRIANGLE)
#define DAC_EXTRA_SHAPES (DAC_HALF_RECTIFIED | DAC_TRAPEZOID | DAC_DUTY | DAC_ASYM_TRIANGLE)
#define SRAM_MODES 30u
#define SRAM_CUSTOM 512u
#define TDX_NUMBER 32u
#define TDX_MODES (30u | TDX_NUMBER)

const PartSpec part_specs_analog[4] = {
    {
        "ADC 采样", "原模板|软件延时|PA7 查询|EOC 中断|PC4 查询", M_ADC,
        {
            {"输入通道 IN", NULL, 0, 7, 0, ADC_MODES},
            {"采样触发", "上电一次|连续|周期|手动 CALL", 0, 3, 0, ADC_MODES},
            {"采样周期（ms，周期触发时）", NULL, 1, 600000, 250, ADC_MODES},
            {"EOC 中断线", "MIR6|MIR7", 0, 1, 1, 8u},
            {"软件等待循环次数", NULL, 1, 65535, 65535, 2u},
            {"查询上限（每个阶段的循环次数）", NULL, 1, 65535, 65535, 4u | ADC_PC4},
            {"启动端口写入", "直接写基址|先写基址+02H", 0, 1, 0, ADC_MODES},
            {"结果符号导出", "保持当前变量|PUBLIC ADC_VALUE", 0, 1, 0, ADC_MODES},
            {"采样结果动作", "保存到变量|保存并写 PB 数据灯", 0, 1, 0, ADC_MODES},
            {"每组采样数（0／1 为单次）", NULL, 0, 256, 0, ADC_MODES}
        },
        {"结果变量名（字节）", "EOC 等待上限（主循环轮数，留空或 0 表示不限制）"},
        {ADC_MODES, 8u}, {"PART_ADC_VALUE", NULL}
    },
    {
        "DAC 输出", "原模板|固定码|锯齿波|方波|三角波|阶梯波|自定义样点表|单脉冲切换波形|自定义多组样点与停留|拨码选波形／KK 单周期|拨码选波形／KK 单周期（8254）|四种整周期 CALL（8254）|四种整周期后台播放（8254）|整周期播放清单（8254）"
        "|半波整流（正弦）|梯形波|指定占空比方波|不对称三角波|拨码映射选波／KK1 播放一周期（8254）", M_DAC,
        {
            {"固定码／最低样点", NULL, 0, 255, 0, 62u | DAC_BACKGROUND | DAC_PLAYLIST | DAC_EXTRA_SHAPES},
            {"最高样点", NULL, 0, 255, 255, DAC_SHAPES | DAC_EXTRA_SHAPES},
            {"阶梯级数", NULL, 2, 256, 6, 32u},
            {"输出时基", "软件循环|8254 节拍|手动 CALL", 0, 2, 0, DAC_WAVES | DAC_DWELL | DAC_EXTRA_SHAPES},
            {"8254 时间含义", "基本停留间隔|整个波形周期", 0, 1, 0, DAC_WAVES | DAC_DWELL | DAC_EXTRA_SHAPES},
            {"8254 目标时间（ms）", NULL, 1, 600000, 250, DAC_WAVES | DAC_DWELL | DAC_EXTRA_SHAPES},
            {"软件延时循环次数／单位", NULL, 1, 65535, 8192, DAC_WAVES | DAC_DWELL | DAC_EXTRA_SHAPES},
            {"切换／触发波形的脉冲", "KK1+|KK2+", 0, 1, 0, DAC_SWITCH | DAC_ONCE | DAC_ONCE_PIT | DAC_WAVE_CALLS},
            {"起始波形", "锯齿波|方波|三角波|阶梯波", 0, 3, 0, DAC_SWITCH | DAC_BACKGROUND | DAC_PLAYLIST},
            {"样点播放", "单组循环|播完保持末值", 0, 1, 0, DAC_DWELL}
        },
        {"样点（组内用逗号，组间用分号）", "各波形循环次数／各样点停留倍数（留空为 1）"},
        {64u | DAC_DWELL | DAC_PLAYLIST | DAC_SWITCH_MAP, DAC_SWITCH | DAC_DWELL | DAC_ONCE | DAC_ONCE_PIT | DAC_WAVE_CALLS | DAC_BACKGROUND | DAC_PLAYLIST | DAC_TRAPEZOID | DAC_DUTY | DAC_ASYM_TRIANGLE}, {"0, 64, 128, 255, 128, 64", NULL}
    },
    {
        "SRAM 读写", "原模板|单字读写|批量搬运|写后校验|循环记录"
        "|奇地址字写入|逐字节写入与补零|拨码选择写入方式|偶地址连续写字|自定义读写序列", M_SRAM,
        {
            {"起始字节偏移", NULL, 0, 16383, 0, SRAM_MODES | 448u | SRAM_CUSTOM},
            {"字数／项数", NULL, 1, 8192, 16, 28u | 448u | SRAM_CUSTOM},
            {"待写值／缓冲初值", NULL, 0, 65535, 4660, 14u | SRAM_CUSTOM},
            {"启动方式", "上电一次|ADC 采样结果|手动 CALL", 0, 2, 2, SRAM_MODES | SRAM_CUSTOM},
            {"批量动作", "写入|读回缓冲区|写入后读回", 0, 2, 2, 4u | SRAM_CUSTOM},
            {"记录满后的动作", "停止写入|覆盖最早的记录", 0, 1, 1, 16u},
            {"起始字节偏移（奇数）", NULL, 1, 16381, 1, 32u},
            {"奇地址写入字数", NULL, 1, 8191, 15, 32u},
            {"序列初值", NULL, 0, 65535, 0, 352u},
            {"奇地址字步进", NULL, 0, 65535, 256, 32u}
        },
        {"拨码模式初值／自定义数据表或变量名", "位宽,地址步长,数据步长,来源（递增／表／ADC／变量）"},
        {128u | SRAM_CUSTOM, SRAM_CUSTOM}, {"10H,0,20H", "16,2,1,递增"}
    },
    {
        "TDX 输出与断点", "不启用|显示字符|显示字符串|断点停下|正常退出|显示数值变量", -1,
        {
            {"触发", "手动 CALL|上电一次|ADC 采样结果|KK1+ 脉冲|KK2+ 脉冲|8254 计满或周期事件",
             0, 5, 0, TDX_MODES},
            {"退出返回码", NULL, 0, 255, 0, 16u},
            {"显示进制", "无符号十进制|十六进制", 0, 1, 0, TDX_NUMBER},
            {"数据宽度", "8 位字节|16 位字", 0, 1, 0, TDX_NUMBER},
            {"行结束", "不换行|换行", 0, 1, 0, TDX_NUMBER}
        },
        {"字符／字符串", "数值变量名（留空时优先用 ADC 字节结果）"},
        {6u, TDX_NUMBER}, {"M", NULL}
    }
};

static void byte_table(PartOutput *out, const char *name, const unsigned char *samples, int count)
{
    int i;
    parts_put(out, PART_DATA, "%s LABEL BYTE\n", name);
    for (i = 0; i < count; ++i) {
        if ((i & 15) == 0) parts_put(out, PART_DATA, "    DB ");
        parts_put(out, PART_DATA, "%u", (unsigned)samples[i]);
        if ((i & 15) == 15 || i + 1 == count) parts_put(out, PART_DATA, "\n");
        else parts_put(out, PART_DATA, ",");
    }
}

static int ascii_equal(const char *a, const char *b)
{
    while (*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)*b)) {
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

static int safe_adc_name(const char *name)
{
    if (!parts_name_ok(name)) return 0;
    if (ascii_equal(name, "PART_ADC_VALUE")) return 1;
    if (strlen(name) >= 5 &&
        toupper((unsigned char)name[0]) == 'P' && toupper((unsigned char)name[1]) == 'A' &&
        toupper((unsigned char)name[2]) == 'R' && toupper((unsigned char)name[3]) == 'T' &&
        name[4] == '_') return 0;
    return 1;
}

static int parse_values(const char *text, unsigned *out, int capacity, unsigned limit);

static void adc_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_ADC];
    const char *result = item->text[0][0] ? item->text[0] : "PART_ADC_VALUE";
    const int channel = item->value[0], trigger = item->value[1];
    const int mode = item->mode, mir = 6 + item->value[3];
    const int query_pc4 = mode == PART_ADC_QUERY_PC4;
    const char *poll_pin = query_pc4 ? "PC4" : "PA7";
    const char *poll_port = query_pc4 ? "PC" : "PA";
    const char *poll_mask = query_pc4 ? "10H" : "80H";
    const int public_result = item->value[7], output_lamps = item->value[8];
    const int samples = item->value[9];
    const PartChoice *led = &profile->item[PART_LED];
    const int key_mode = profile->item[PART_KEY].mode;
    const int key_blanks_pb = (key_mode || (out->cfg.mask & (1u << M_KEY))) && !parts_keys_active(profile);
    unsigned irq_timeout = 0;
    int own_result;
    if (!safe_adc_name(result)) {
        out->error = "ADC 结果名须为有效的汇编标识符。PART_ 前缀留给拼接器。";
        return;
    }
    own_result = !ascii_equal(result, "PART_ADC_VALUE") &&
                 !(public_result && ascii_equal(result, "ADC_VALUE"));
    if (output_lamps && (key_blanks_pb || (out->cfg.mask & (1u << M_SEG)) ||
        key_mode == 5 || key_mode == 6 || profile->item[PART_SEG].mode ||
        (led->mode && led->value[0] == 0))) {
        out->error = "ADC 写 PB 数据灯需要独占 PB，请关闭重复的数据灯输出或数码管／矩阵键盘部件。";
        return;
    }
    if (mode == 3 && item->text[1][0] &&
        parse_values(item->text[1], &irq_timeout, 1, 65535u) != 1) {
        out->error = "ADC EOC 等待上限须为 0～65535 的整数。";
        return;
    }
    if (output_lamps) {
        parts_use(out, M_PPI);
        parts_direction(out, PART_PB, PART_OUTPUT);
    }
    out->init_adc = mode;
    parts_use(out, M_ADC);
    if (mode != 2) out->cfg.mask &= ~(1u << M_ADC_POLL);
    if (mode == 2) {
        parts_use(out, M_ADC_POLL);
        parts_use(out, M_PPI);
        parts_direction(out, PART_PA, PART_INPUT);
        out->wire.adc_irq = 0;
    } else if (query_pc4) {
        parts_direction(out, PART_PCH, PART_INPUT);
        if (out->claimed_routes & (1u << PART_ROUTE_ADC)) {
            out->error = "ADC 选用了 PC4 查询，请从 8259 的 MIR 来源中移除 ADC EOC。";
            return;
        }
        parts_route(out, PART_ROUTE_ADC, 0);
    } else if (mode == 3) {
        parts_route(out, PART_ROUTE_ADC, mir);
    } else {
        out->wire.adc_irq = 0;
    }

    if (public_result)
        parts_put(out, PART_DATA, "PUBLIC ADC_VALUE\nADC_VALUE LABEL BYTE\n");
    parts_put(out, PART_DATA, "PART_ADC_VALUE DB 0\n"
              "PART_ADC_NEW DB 0 ; 本轮主循环得到新样本\n"
              "PART_ADC_PENDING DB %d\n"
              "PART_ADC_STATE DB 0\n"
              "PART_ADC_ERROR DB 0 ; %s 查询超时为 1\n", trigger == 0, poll_pin);
    if (own_result) parts_put(out, PART_DATA, "%s DB 0\n", result);
    if (samples > 1)
        parts_put(out, PART_DATA, "PART_ADC_BATCH_LEFT DW 0\n"
                  "PART_ADC_BATCH_SUM DW 0\n"
                  "PART_ADC_RAW DB 0 ; 最近一次未平均的样本\n");
    if (irq_timeout) parts_put(out, PART_DATA, "PART_ADC_IRQ_LEFT DW 0\n");
    parts_put(out, PART_PROC, "\n; 登记一次采样请求，由 MAIN 中的 PART_ADC_PUMP 实际启动转换。\n"
              "PART_ADC_REQUEST:\n"
              "    MOV PART_ADC_PENDING,1\n"
              "    RET\n"
              "; MAIN 每轮调用，推进采样流程。PART_ADC_NEW 只标记本轮发布的新结果。\n"
              "PART_ADC_PUMP:\n"
              "    PUSH AX\n"
              "    PUSH CX\n"
              "    PUSH DX\n"
              "    MOV PART_ADC_NEW,0\n");
    if (mode == 3) {
        parts_put(out, PART_PROC, "    ; STATE 为 1 时转换已启动。取对应 MIR 事件，收到 EOC 再读结果。\n"
                  "    CMP PART_ADC_STATE,0\n"
                  "    JE PART_ADC_CHECK_REQUEST\n"
                  "    CALL PIC_TAKE%d\n"
                  "    OR AL,AL\n", mir);
        if (irq_timeout)
            parts_put(out, PART_PROC, "    JNZ PART_ADC_READ_NEW\n"
                      "    DEC PART_ADC_IRQ_LEFT\n"
                      "    JNZ PART_ADC_EXIT\n"
                      "    MOV PART_ADC_ERROR,1\n"
                      "    MOV PART_ADC_STATE,0\n");
        if (!irq_timeout)
            parts_put(out, PART_PROC, "    JZ PART_ADC_EXIT\n    JMP PART_ADC_READ_NEW\n");
        else {
            if (samples > 1) parts_put(out, PART_PROC, "    MOV PART_ADC_BATCH_LEFT,0\n");
            parts_put(out, PART_PROC, "    JMP PART_ADC_EXIT\n");
        }
    }
    parts_put(out, PART_PROC, "PART_ADC_CHECK_REQUEST:\n");
    if (samples > 1)
        parts_put(out, PART_PROC, "    CMP PART_ADC_BATCH_LEFT,0\n"
                  "    JNE PART_ADC_START_NEXT\n");
    parts_put(out, PART_PROC, "    CMP PART_ADC_PENDING,0\n"
              "    JE PART_ADC_EXIT\n"
              "    MOV PART_ADC_PENDING,0\n");
    if (samples > 1)
        parts_put(out, PART_PROC, "    MOV PART_ADC_BATCH_LEFT,%d\n"
                  "    MOV PART_ADC_BATCH_SUM,0\n"
                  "PART_ADC_START_NEXT:\n", samples);
    if (mode == 3) parts_put(out, PART_PROC, "    CALL PIC_TAKE%d ; 清除启动前残留事件\n", mir);
    if (item->value[6])
        parts_put(out, PART_PROC, "    MOV DX,ADC_IO_PORT+02H\n"
                  "    MOV AL,01H\n"
                  "    OUT DX,AL\n");
    parts_put(out, PART_PROC, "    ; 向 ADC0809 写启动信号。本次转换结束后再读取数据端口。\n"
              "    CALL ADC_START\n");
    if (mode == 1) {
        parts_put(out, PART_PROC, "    MOV CX,%d\n"
                  "; CX 是软件延时次数，LOOP 将其减到 0。\n"
                  "PART_ADC_DELAY_WAIT:\n"
                  "    LOOP PART_ADC_DELAY_WAIT\n", item->value[4]);
    } else if (mode == 2 || query_pc4) {
        /*
         * Sample the low phase immediately after START. Sampling only when MAIN
         * returns could miss the entire low pulse after a display scan.
         */
        parts_put(out, PART_PROC, "    MOV DX,PPI_%s\n"
                  "    MOV CX,%d\n"
                  "; %s 接 EOC。先等%s变低，确认本次转换已经开始。\n"
                  "PART_ADC_POLL_LOW:\n"
                  "    IN AL,DX\n"
                  "    TEST AL,%s\n"
                  "    JZ PART_ADC_POLL_SEEN_BUSY\n"
                  "    LOOP PART_ADC_POLL_LOW\n"
                  "    JMP PART_ADC_POLL_TIMEOUT\n"
                  "PART_ADC_POLL_SEEN_BUSY:\n"
                  "    MOV CX,%d\n"
                  "; 见过低电平后再等高电平，高电平表示本次转换完成。\n"
                  "PART_ADC_POLL_HIGH:\n"
                  "    IN AL,DX\n"
                  "    TEST AL,%s\n"
                  "    JNZ PART_ADC_READ_NEW\n"
                  "    LOOP PART_ADC_POLL_HIGH\n"
                  "; 达到查询上限，记录超时。这轮保留上一次的采样结果。\n"
                  "PART_ADC_POLL_TIMEOUT:\n"
                  "    MOV PART_ADC_ERROR,1\n", poll_port, item->value[5],
                  poll_pin, query_pc4 ? "第 4 位" : "第七位", poll_mask, item->value[5], poll_mask);
        if (samples > 1) parts_put(out, PART_PROC, "    MOV PART_ADC_BATCH_LEFT,0\n");
        parts_put(out, PART_PROC, "    JMP PART_ADC_EXIT\n");
    } else {
        if (irq_timeout) parts_put(out, PART_PROC, "    MOV PART_ADC_IRQ_LEFT,%u\n", irq_timeout);
        parts_put(out, PART_PROC, "    MOV PART_ADC_STATE,1\n"
                  "    JMP PART_ADC_EXIT\n");
    }
    parts_put(out, PART_PROC, "; ADC_READ 返回 8 位采样码到 AL。\n"
              "PART_ADC_READ_NEW:\n"
              "    MOV PART_ADC_ERROR,0\n"
              "    CALL ADC_READ\n");
    if (samples > 1)
        parts_put(out, PART_PROC, "    ; 多点采样逐次累加，整组完成后才用平均值更新结果。\n"
                  "    MOV PART_ADC_RAW,AL\n"
                  "    MOV PART_ADC_STATE,0\n"
                  "    XOR AH,AH\n"
                  "    ADD PART_ADC_BATCH_SUM,AX\n"
                  "    DEC PART_ADC_BATCH_LEFT\n"
                  "    JNZ PART_ADC_EXIT\n"
                  "    MOV AX,PART_ADC_BATCH_SUM\n"
                  "    XOR DX,DX\n"
                  "    MOV CX,%d\n"
                  "    DIV CX ; 无符号平均值，舍掉余数\n", samples);
    parts_put(out, PART_PROC, "    MOV PART_ADC_VALUE,AL\n");
    if (own_result) parts_put(out, PART_PROC, "    MOV %s,AL\n", result);
    if (output_lamps) parts_put(out, PART_PROC, "    CALL PPI_WRITE_PB\n");
    parts_put(out, PART_PROC, "    MOV PART_ADC_STATE,0\n"
              "    MOV PART_ADC_NEW,1\n"
              "PART_ADC_EXIT:\n"
              "    POP DX\n"
              "    POP CX\n"
              "    POP AX\n"
              "    RET\n");
    if (trigger == 1) parts_put(out, PART_MAIN, "    CALL PART_ADC_REQUEST\n");
    if (trigger == 2) parts_schedule(out, parts_counts_ms(item->value[2]), "PART_ADC_REQUEST");
    parts_put(out, PART_MAIN, "    CALL PART_ADC_PUMP\n");
    parts_put(out, PART_WIRE,
              "ADC0809 的 ADJ 接 IN%d。A/B/C 地址位依次为 %d/%d/%d。0 接 GND，1 接实验箱高电平。CLK 接 1 MHz。\n",
              channel, channel & 1, (channel >> 1) & 1, (channel >> 2) & 1);
    if (mode == 1) parts_put(out, PART_WIRE, "ADC 软件等待 %d 次循环，EOC 可留空。\n", item->value[4]);
    else if (mode == 2) parts_put(out, PART_WIRE, "ADC EOC 接 8255 PA7，PA 配为输入。启动后立即查询低→高，查询超时置 PART_ADC_ERROR。\n");
    else if (query_pc4) parts_put(out, PART_WIRE, "ADC EOC → 8255 PC4，PC 高四位配为输入。PC4 不接拨码。启动后立即查询低→高，查询超时置 PART_ADC_ERROR。\n");
    else parts_put(out, PART_WIRE, "ADC EOC 接 MIR%d，主循环接收完成事件后读入结果。\n", mir);
    if (irq_timeout)
        parts_put(out, PART_WIRE, "EOC 在 %u 轮主循环内未到时取消当前采样，PART_ADC_ERROR 置 1。\n", irq_timeout);
    if (samples > 1)
        parts_put(out, PART_WIRE, "每次请求采 %d 点，组完整时发布一次平均值。PART_ADC_RAW 保存最近单点值。\n", samples);
    if (item->value[6])
        parts_put(out, PART_WIRE, "沿用旧实验程序的启动顺序，先向 ADC 基址+02H 写 01H，再写基址。\n");
    if (public_result)
        parts_put(out, PART_WIRE, "ADC_VALUE 与 PART_ADC_VALUE 共用同一地址，ADC_VALUE 已导出给 TDX。\n");
    if (output_lamps)
        parts_put(out, PART_WIRE, "8255 PB0～PB7 对接 LED D0～D7，每次采样完成后刷新灯码。\n");
    parts_put(out, PART_WIRE,
              "执行 CALL PART_ADC_REQUEST 可请求%s。%s 保存结果，PART_ADC_NEW=1 表示本轮有新结果。\n",
              samples > 1 ? "一组 ADC 转换" : "单次 ADC 转换", result);
}

static int sample_digit(int ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    ch = toupper((unsigned char)ch);
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static int parse_values(const char *text, unsigned *out, int capacity, unsigned limit)
{
    const char *p = text, *begin, *end;
    unsigned value;
    int count = 0, base, digit;
    while (*p) {
        while (isspace((unsigned char)*p) || *p == ',') ++p;
        if (!*p) break;
        begin = p;
        while (*p && !isspace((unsigned char)*p) && *p != ',') ++p;
        end = p;
        base = 10;
        if (end > begin && (end[-1] == 'h' || end[-1] == 'H')) {
            --end;
            base = 16;
        } else if (end - begin >= 2 && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X')) {
            begin += 2;
            base = 16;
        }
        if (end == begin || count == capacity) return 0;
        value = 0;
        while (begin < end) {
            digit = sample_digit((unsigned char)*begin++);
            if (digit < 0 || digit >= base) return 0;
            value = value * (unsigned)base + (unsigned)digit;
            if (value > limit) return 0;
        }
        out[count++] = value;
    }
    return count;
}

static int parse_samples(const char *text, unsigned char *samples)
{
    unsigned values[256];
    int i, count = parse_values(text, values, 256, 255u);
    for (i = 0; i < count; ++i) samples[i] = (unsigned char)values[i];
    return count;
}

static void dac_switch_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_DAC];
    const int pulse = item->value[7];
    const char *event = pulse == 0 ? "PART_KK1_EVENTS" : "PART_KK2_EVENTS";
    const char *delays = item->text[1][0] ? item->text[1] : "8192,65535,8192,65535";
    unsigned hold[4];
    int i;
    if (!(profile->item[PART_PULSE].mode & (1 << pulse))) {
        out->error = "DAC 单脉冲切换需要启用对应的 KK1 或 KK2 脉冲部件。";
        return;
    }
    if (parse_values(delays, hold, 4, 65535u) != 4) {
        out->error = "请按锯齿波、方波、三角波、阶梯波顺序填写四个等待次数。";
        return;
    }
    for (i = 0; i < 4; ++i) {
        if (hold[i] == 0) {
            out->error = "每种波形的等待次数须为 1～65535。";
            return;
        }
    }
    parts_use(out, M_DAC);
    parts_put(out, PART_DATA,
              "PART_DAC_KIND DB %d\n"
              "PART_DAC_HOLDS DW %u,%u,%u,%u\n",
              item->value[8], hold[0], hold[1], hold[2], hold[3]);
    parts_put(out, PART_MAIN, "    CALL PART_DAC_PUMP\n");
    parts_put(out, PART_PROC, "\n; MAIN 每轮调用一次，读取本轮 KK 事件、切换波形并送出一个样点。\n"
              "PART_DAC_PUMP:\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    MOV AL,%s\n"
              "    ; 每个脉冲让编号加 1。保留低两位，使编号在 0～3 间循环。\n"
              "    ADD PART_DAC_KIND,AL\n"
              "    AND PART_DAC_KIND,03H\n"
              "    CALL PART_DAC_STEP\n"
              "    XOR BX,BX\n"
              "    MOV BL,PART_DAC_KIND\n"
              "    ; 延时表用 DW 定义，波形编号乘 2 才是表项的字节偏移。\n"
              "    SHL BX,1\n"
              "    MOV CX,PART_DAC_HOLDS[BX]\n"
              "PART_DAC_SWITCH_WAIT:\n"
              "    LOOP PART_DAC_SWITCH_WAIT\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    RET\n"
              "; 按编号转到对应波形的单点输出过程，由该过程返回调用处。\n"
              "PART_DAC_STEP:\n"
              "    CMP PART_DAC_KIND,0\n"
              "    JNE PART_DAC_SWITCH_SQUARE\n"
              "    JMP DAC_SAW_STEP\n"
              "PART_DAC_SWITCH_SQUARE:\n"
              "    CMP PART_DAC_KIND,1\n"
              "    JNE PART_DAC_SWITCH_TRIANGLE\n"
              "    JMP DAC_SQUARE_STEP\n"
              "PART_DAC_SWITCH_TRIANGLE:\n"
              "    CMP PART_DAC_KIND,2\n"
              "    JNE PART_DAC_SWITCH_STAIRS\n"
              "    JMP DAC_TRIANGLE_STEP\n"
              "PART_DAC_SWITCH_STAIRS:\n"
              "    JMP DAC_STAIR_STEP\n", event);
    parts_put(out, PART_WIRE,
              "DAC OUT 接示波器。每个 KK%d+ 脉冲按锯齿波、方波、三角波、阶梯波循环切换。\n"
              "复用 KK%d+ 脉冲部件接收的事件，四种波形的点间延时次数分别为 %u、%u、%u、%u。\n",
              pulse + 1, pulse + 1, hold[0], hold[1], hold[2], hold[3]);
}

#include "part_dac_dwell.inc"
#include "part_dac_once.inc"
#include "part_dac_shapes.inc"
#include "part_dac_background.inc"

static void dac_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_DAC];
    unsigned char samples[510];
    int count = 0, index, low = item->value[0], high = item->value[1];
    int levels = item->value[2], clock = item->value[3];
    unsigned long counts;
    /* These modes reserve their timer and inputs after the other devices. */
    if (item->mode == PART_DAC_BACKGROUND || item->mode == PART_DAC_PLAYLIST ||
        item->mode == PART_DAC_SWITCH_MAP) return;
    if (item->mode == 7) {
        dac_switch_emit(out, profile);
        return;
    }
    if (item->mode == 8) {
        dac_dwell_emit(out, item);
        return;
    }
    if (item->mode == PART_DAC_SINGLE_CYCLE || item->mode == PART_DAC_SINGLE_CYCLE_PIT ||
        item->mode == PART_DAC_WAVE_CALLS) {
        dac_once_emit(out, profile);
        return;
    }
    parts_use(out, M_DAC);
    if (item->mode == 1) {
        parts_put(out, PART_INIT, "    MOV AL,%d\n    CALL DAC_WRITE\n", low);
        parts_put(out, PART_WIRE, "DAC 上电输出固定数字码 %d，示波器接 DAC OUT。\n", low);
        return;
    }
    if (item->mode != 6 && high < low) {
        out->error = "DAC 的最高样点须大于或等于最低样点。";
        return;
    }
    if (item->mode == 2 || item->mode == 4) {
        for (index = low; index <= high; ++index) samples[count++] = (unsigned char)index;
        if (item->mode == 4) {
            for (index = high - 1; index > low; --index) samples[count++] = (unsigned char)index;
        }
    } else if (item->mode == 3) {
        samples[0] = (unsigned char)low;
        samples[1] = (unsigned char)high;
        count = 2;
    } else if (item->mode == 5) {
        for (index = 0; index < levels; ++index)
            samples[count++] = (unsigned char)(low + (high - low) * index / (levels - 1));
    } else if (item->mode == PART_DAC_HALF_RECTIFIED) {
        count = dac_half_rectified_samples(out, samples, low, high);
    } else if (item->mode == PART_DAC_TRAPEZOID) {
        count = dac_trapezoid_samples(out, item, samples, low, high);
    } else if (item->mode == PART_DAC_DUTY) {
        count = dac_duty_samples(out, item, samples, low, high);
    } else if (item->mode == PART_DAC_ASYM_TRIANGLE) {
        count = dac_asymmetric_triangle_samples(out, item, samples, low, high);
    } else {
        count = parse_samples(item->text[0], samples);
        if (count == 0) {
            out->error = "DAC 样点表须有 1～256 个字节。可用逗号或空格分隔，例如 0,128,0FFH。";
            return;
        }
    }
    if (!count) return;
    parts_put(out, PART_DATA, "PART_DAC_INDEX DW 0\n");
    byte_table(out, "PART_DAC_TABLE", samples, count);
    parts_put(out, PART_PROC, "\n; 取样点表的当前字节送给 DAC，走完最后一项后回到表首。\n"
              "PART_DAC_STEP:\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    MOV BX,PART_DAC_INDEX\n"
              "    MOV AL,PART_DAC_TABLE[BX]\n"
              "    CALL DAC_WRITE\n"
              "    INC BX\n"
              "    CMP BX,%d\n"
              "    JB PART_DAC_SAVE_INDEX\n"
              "    XOR BX,BX\n"
              "PART_DAC_SAVE_INDEX:\n"
              "    MOV PART_DAC_INDEX,BX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    RET\n", count);
    parts_put(out, PART_WIRE, "DAC OUT 接示波器。每轮 %d 个样点。CALL PART_DAC_STEP 输出并前进一个样点。\n", count);
    if (clock == 0) {
        parts_put(out, PART_MAIN, "    CALL PART_DAC_STEP\n"
                  "    PUSH CX\n"
                  "    MOV CX,%d\n"
                  "PART_DAC_SOFT_WAIT:\n"
                  "    LOOP PART_DAC_SOFT_WAIT\n"
                  "    POP CX\n", item->value[6]);
        parts_put(out, PART_WIRE, "每点软件等待 %d 次循环，实际周期可在示波器上测量。\n", item->value[6]);
    } else if (clock == 1) {
        counts = parts_counts_ms(item->value[5]);
        if (item->value[4]) counts = (counts + (unsigned long)count / 2ul) / (unsigned long)count;
        if (counts < 2ul) {
            out->error = "DAC 目标周期过短，无法为每个样点安排一次 8254 节拍。";
            return;
        }
        parts_schedule(out, counts, "PART_DAC_STEP");
        parts_put(out, PART_WIRE, "DAC 以 18.432 kHz 时钟换算为每点 %lu 拍，整轮 %lu 拍（约 %.3f ms）。\n",
                  counts, counts * (unsigned long)count, (double)counts * count / 18.432);
    }
}

static void sram_single(PartOutput *out, int offset, int initial)
{
    parts_put(out, PART_PROC, "\n; AX 输入要写的 16 位数据，SI 临时装入配置的 SRAM 偏移。\n"
              "PART_SRAM_STORE:\n"
              "    PUSH SI\n"
              "    MOV SI,%d\n"
              "    CALL SRAM_WRITE_WORD\n"
              "    POP SI\n"
              "    RET\n"
              "; 从同一地址读回一个字到 AX。\n"
              "PART_SRAM_LOAD:\n"
              "    PUSH SI\n"
              "    MOV SI,%d\n"
              "    CALL SRAM_READ_WORD\n"
              "    POP SI\n"
              "    RET\n"
              "; 写入配置的初值，再把读回值存到 PART_SRAM_VALUE。\n"
              "PART_SRAM_RUN:\n"
              "    PUSH AX\n"
              "    MOV AX,%d\n"
              "    CALL PART_SRAM_STORE\n"
              "    CALL PART_SRAM_LOAD\n"
              "    MOV PART_SRAM_VALUE,AX\n"
              "    POP AX\n"
              "    RET\n", offset, offset, initial);
}

static void sram_batch(PartOutput *out, int offset, int words, int initial, int operation)
{
    parts_put(out, PART_DATA, "PART_SRAM_BUFFER DW %d DUP(%d)\n", words, initial);
    parts_put(out, PART_PROC, "\n; 批量写入。BX 指向 DATA 中的缓冲，SI 是 SRAM 偏移，CX 是字数。\n"
              "PART_SRAM_WRITE_BLOCK:\n"
              "    PUSH AX\n"
              "    PUSH CX\n"
              "    PUSH SI\n"
              "    PUSH BX\n"
              "    LEA BX,PART_SRAM_BUFFER\n"
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "PART_SRAM_BATCH_WRITE:\n"
              "    MOV AX,[BX]\n"
              "    CALL SRAM_WRITE_WORD\n"
              "    ; 每项是一个 16 位字，两个地址都加 2 字节。\n"
              "    ADD SI,2\n"
              "    ADD BX,2\n"
              "    LOOP PART_SRAM_BATCH_WRITE\n"
              "    POP BX\n"
              "    POP SI\n"
              "    POP CX\n"
              "    POP AX\n"
              "    RET\n"
              "; 按相同顺序读 SRAM，每个字存回 DATA 缓冲。\n"
              "PART_SRAM_READ_BLOCK:\n"
              "    PUSH AX\n"
              "    PUSH CX\n"
              "    PUSH SI\n"
              "    PUSH BX\n"
              "    LEA BX,PART_SRAM_BUFFER\n"
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "PART_SRAM_BATCH_READ:\n"
              "    CALL SRAM_READ_WORD\n"
              "    MOV [BX],AX\n"
              "    ADD SI,2\n"
              "    ADD BX,2\n"
              "    LOOP PART_SRAM_BATCH_READ\n"
              "    POP BX\n"
              "    POP SI\n"
              "    POP CX\n"
              "    POP AX\n"
              "    RET\n"
              "PART_SRAM_RUN:\n", offset, words, offset, words);
    if (operation != 1) parts_put(out, PART_PROC, "    CALL PART_SRAM_WRITE_BLOCK\n");
    if (operation != 0) parts_put(out, PART_PROC, "    CALL PART_SRAM_READ_BLOCK\n");
    parts_put(out, PART_PROC, "    RET\n");
}

static void sram_verify(PartOutput *out, int offset, int words, int initial)
{
    parts_put(out, PART_DATA, "PART_SRAM_PASS DB 0\n"
              "PART_SRAM_FAILED_OFFSET DW 0FFFFH\n"
              "PART_SRAM_EXPECTED DW 0\n");
    parts_put(out, PART_PROC, "\n; 按配置写入一组递增字，再从起始偏移逐项读回比较。\n"
              "PART_SRAM_RUN:\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    PUSH SI\n"
              "    MOV PART_SRAM_PASS,0\n"
              "    MOV PART_SRAM_FAILED_OFFSET,0FFFFH\n"
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "    MOV AX,%d\n"
              "PART_SRAM_VERIFY_FILL:\n"
              "    CALL SRAM_WRITE_WORD\n"
              "    INC AX\n"
              "    ADD SI,2\n"
              "    LOOP PART_SRAM_VERIFY_FILL\n"
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "    MOV BX,%d\n"
              "; AX 是本次读回值，BX 是当前地址的期望值。\n"
              "PART_SRAM_VERIFY_READ:\n"
              "    CALL SRAM_READ_WORD\n"
              "    CMP AX,BX\n"
              "    JNE PART_SRAM_VERIFY_FAIL\n"
              "    INC BX\n"
              "    ADD SI,2\n"
              "    LOOP PART_SRAM_VERIFY_READ\n"
              "    MOV PART_SRAM_PASS,1\n"
              "    JMP PART_SRAM_VERIFY_EXIT\n"
              "; 保存首个错误地址偏移、实际值和期望值，供调试器查看。\n"
              "PART_SRAM_VERIFY_FAIL:\n"
              "    MOV PART_SRAM_FAILED_OFFSET,SI\n"
              "    MOV PART_SRAM_VALUE,AX\n"
              "    MOV PART_SRAM_EXPECTED,BX\n"
              "PART_SRAM_VERIFY_EXIT:\n"
              "    POP SI\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    RET\n", offset, words, initial, offset, words, initial);
}

static void sram_ring(PartOutput *out, int offset, int words, int overwrite)
{
    parts_put(out, PART_DATA, "PART_SRAM_NEXT DW 0\n"
              "PART_SRAM_COUNT DW 0\n"
              "PART_SRAM_FULL DB 0\n");
    parts_put(out, PART_PROC, "\nPART_SRAM_STORE: ; AX 数据字；CF=1 表示记录区已满并拒绝写入\n"
              "    PUSH SI\n");
    if (!overwrite) {
        parts_put(out, PART_PROC, "    CMP PART_SRAM_COUNT,%d\n"
                  "    JAE PART_SRAM_STORE_REFUSED\n", words);
    }
    parts_put(out, PART_PROC, "    ; 写入索引乘 2 得到字节偏移，走到记录区末尾后索引回到 0。\n"
              "    MOV SI,PART_SRAM_NEXT\n"
              "    SHL SI,1\n"
              "    ADD SI,%d\n"
              "    CALL SRAM_WRITE_WORD\n"
              "    INC PART_SRAM_NEXT\n"
              "    CMP PART_SRAM_NEXT,%d\n"
              "    JB PART_SRAM_RING_COUNT\n"
              "    MOV PART_SRAM_NEXT,0\n"
              "PART_SRAM_RING_COUNT:\n"
              "    CMP PART_SRAM_COUNT,%d\n"
              "    JAE PART_SRAM_STORED\n"
              "    INC PART_SRAM_COUNT\n"
              "    CMP PART_SRAM_COUNT,%d\n"
              "    JB PART_SRAM_STORED\n"
              "    MOV PART_SRAM_FULL,1\n"
              "PART_SRAM_STORED:\n"
              "    CLC\n"
              "    POP SI\n"
              "    RET\n", offset, words, words, words);
    if (!overwrite) {
        parts_put(out, PART_PROC, "PART_SRAM_STORE_REFUSED:\n"
                  "    STC\n"
                  "    POP SI\n"
                  "    RET\n");
    }
    parts_put(out, PART_PROC, "PART_SRAM_READ_RECORD: ; BX 从最早记录起计；返回 AX，CF=1 表示越界\n"
              "    PUSH SI\n"
              "    CMP BX,PART_SRAM_COUNT\n"
              "    JAE PART_SRAM_RECORD_INVALID\n"
              "    MOV SI,BX\n"
              "    CMP PART_SRAM_COUNT,%d\n"
              "    JB PART_SRAM_RECORD_ADDRESS\n"
              "    ; 记录区满时，下一次写入的位置正好是最早一条记录的位置。\n"
              "    ADD SI,PART_SRAM_NEXT\n"
              "    CMP SI,%d\n"
              "    JB PART_SRAM_RECORD_ADDRESS\n"
              "    SUB SI,%d\n"
              "PART_SRAM_RECORD_ADDRESS:\n"
              "    SHL SI,1\n"
              "    ADD SI,%d\n"
              "    CALL SRAM_READ_WORD\n"
              "    CLC\n"
              "    POP SI\n"
              "    RET\n"
              "PART_SRAM_RECORD_INVALID:\n"
              "    STC\n"
              "    POP SI\n"
              "    RET\n", words, words, words, offset);
}

#include "part_sram_gap.inc"
#include "part_sram_custom.inc"

static void sram_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_SRAM];
    int offset = item->value[0], words = item->mode == 1 ? 1 : item->value[1];
    int initial = item->value[2], trigger = item->value[3];
    int last = offset + 2 * words;
    if (item->mode == 9) {
        sram_custom_emit(out, profile);
        return;
    }
    if (item->mode >= 5) {
        sram_gap_emit(out, item);
        return;
    }
    if ((offset & 1) || words < 1 || last > 16384) {
        out->error = "SRAM 字读写要求偶数起始偏移，所选区域必须完整落在 0～16383 字节内。";
        return;
    }
    if (trigger == 1 && (profile->item[PART_ADC].mode == 0 || (item->mode != 1 && item->mode != 4))) {
        out->error = "用 ADC 结果触发 SRAM 时，请启用 ADC 细分模式并选择单字或循环记录。";
        return;
    }
    if (trigger == 0 && item->mode == 4) {
        out->error = "循环记录的数据可来自 ADC 新样本，或由 MAIN 通过 AX 传给 PART_SRAM_STORE。";
        return;
    }
    parts_use(out, M_SRAM);
    parts_put(out, PART_DATA, "PART_SRAM_VALUE DW 0 ; 用户读回值或首个失败的实际值\n");
    if (item->mode == 1) sram_single(out, offset, initial);
    else if (item->mode == 2) sram_batch(out, offset, words, initial, item->value[4]);
    else if (item->mode == 3) sram_verify(out, offset, words, initial);
    else sram_ring(out, offset, words, item->value[5]);

    if (trigger == 0) {
        parts_put(out, PART_INIT, "    CALL PART_SRAM_RUN\n");
    } else if (trigger == 1) {
        parts_put(out, PART_MAIN, "    CMP PART_ADC_NEW,0\n"
                  "    JE PART_SRAM_SKIP_NEW\n"
                  "    PUSH AX\n"
                  "    MOV AL,PART_ADC_VALUE\n"
                  "    XOR AH,AH\n"
                  "    CALL PART_SRAM_STORE\n"
                  "    POP AX\n"
                  "PART_SRAM_SKIP_NEW:\n");
    }
    parts_put(out, PART_WIRE, "SRAM %04XH～%04XH（相对 8000:0000），%d 字，MY0 选片。\n",
              (unsigned)offset, (unsigned)(last - 1), words);
    if (item->mode == 3)
        parts_put(out, PART_WIRE, "PART_SRAM_PASS 保存校验结果。首个失败偏移存入 PART_SRAM_FAILED_OFFSET，实际值和期望值分别存入 PART_SRAM_VALUE 和 PART_SRAM_EXPECTED。\n");
    if (item->mode == 2)
        parts_put(out, PART_WIRE, "批量源／目标为 DATA 中的 PART_SRAM_BUFFER。用 PART_SRAM_WRITE_BLOCK 写入，用 PART_SRAM_READ_BLOCK 读回。\n");
    if (item->mode == 4)
        parts_put(out, PART_WIRE, "循环记录时，用 AX 给 PART_SRAM_STORE 传数据。用 BX 给 PART_SRAM_READ_RECORD 传逻辑序号，记录值在 AX 返回。记录满后%s。\n",
                  item->value[5] ? "覆盖最早记录" : "停止写入");
    else parts_put(out, PART_WIRE, "CALL PART_SRAM_RUN 可运行当前 SRAM 动作。\n");
}

static void tdx_number(PartOutput *out, const PartChoice *item, const char *variable)
{
    const int hex = item->value[2], word = item->value[3], newline = item->value[4];
    parts_put(out, PART_DATA, "PART_TDX_DIGITS DB 5 DUP(0),%s0\n", newline ? "13,10," : "");
    if (word) parts_put(out, PART_PROC, "    MOV AX,WORD PTR %s\n", variable);
    else parts_put(out, PART_PROC, "    XOR AX,AX\n    MOV AL,BYTE PTR %s\n", variable);
    parts_put(out, PART_PROC, "    LEA SI,PART_TDX_DIGITS+5\n"
              "    MOV CX,%d\n", hex ? 16 : 10);
    if (hex) parts_put(out, PART_PROC, "    MOV BP,%d\n", word ? 4 : 2);
    parts_put(out, PART_PROC, "; CX 是进制。DX:AX 除 CX 后，DX 是最低一位的余数，AX 继续拆下一位。\n"
              "PART_TDX_NUMBER_NEXT:\n"
              "    XOR DX,DX\n"
              "    DIV CX\n");
    if (hex)
        parts_put(out, PART_PROC, "    CMP DL,9\n"
                  "    JBE PART_TDX_NUMBER_DIGIT\n"
                  "    ADD DL,7\n"
                  "PART_TDX_NUMBER_DIGIT:\n");
    parts_put(out, PART_PROC, "    ; 把数字转成 ASCII，SI 从字符串末尾向前写。BX 最后指向首字符。\n"
              "    ADD DL,48\n"
              "    DEC SI\n"
              "    MOV [SI],DL\n"
              "    %s\n"
              "    JNZ PART_TDX_NUMBER_NEXT\n"
              "    MOV BX,SI\n"
              "    MOV AH,06H\n"
              "    INT 10H\n", hex ? "DEC BP" : "OR AX,AX");
}

void parts_tdx(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_TDX];
    const unsigned char *p = (const unsigned char *)item->text[0];
    unsigned char tdx_text[PART_TEXT_CAP];
    const char *numeric_variable = item->text[1];
    int trigger = item->value[0];
    int pulse_mode = profile->item[PART_PULSE].mode;
    size_t length = 0;
    if (out->error || !item->mode) return;
    if (trigger == 2 && profile->item[PART_ADC].mode == 0) {
        out->error = "TDX 使用 ADC 事件触发时，请启用 ADC 的细分采样模式。";
        return;
    }
    if ((trigger == 3 && !(pulse_mode & 1)) || (trigger == 4 && !(pulse_mode & 2))) {
        out->error = "TDX 使用 KK 脉冲触发时，请启用对应的 KK1／KK2 脉冲部件。";
        return;
    }
    if (trigger == 5 && !out->preset_pit_events && !parts_pit_events_available(profile)) {
        out->error = "TDX 使用 8254 事件触发时，请选择计数或定时模式，再选择查询 OUT 或接入 MIR。";
        return;
    }
    if (item->mode <= 2) {
        while (p[length] && length + 1 < sizeof(tdx_text)) {
            if (p[length] > 126 || (p[length] < 32 && p[length] != 9 && p[length] != 10 && p[length] != 13)) {
                out->error = "TDX 显示文本请填写可打印的 ASCII 字符。";
                return;
            }
            tdx_text[length] = p[length];
            ++length;
        }
        if (length == 0 || (item->mode == 1 && (length != 1 || tdx_text[0] < 32))) {
            out->error = "TDX 字符模式填一个可打印 ASCII 字符，字符串模式填非空文本。";
            return;
        }
        if (item->mode == 2) {
            tdx_text[length] = 0;
            byte_table(out, "PART_TDX_TEXT", tdx_text, (int)length + 1);
        }
    }
    if (item->mode == 5) {
        if (!*numeric_variable) {
            if (profile->item[PART_ADC].mode && !item->value[3])
                numeric_variable = "PART_ADC_VALUE";
            else {
                numeric_variable = "PART_TDX_VALUE";
                parts_put(out, PART_DATA, "PART_TDX_VALUE %s 0\n", item->value[3] ? "DW" : "DB");
            }
        }
        if (!parts_name_ok(numeric_variable)) {
            out->error = "TDX 数值模式须填写有效的 DATA 变量名，也可留空使用默认变量。";
            return;
        }
        if (ascii_equal(numeric_variable, "PART_ADC_VALUE") &&
            (!profile->item[PART_ADC].mode || item->value[3])) {
            out->error = "TDX 显示 PART_ADC_VALUE 时，请启用 ADC 细分模式并选择 8 位字节。";
            return;
        }
    }
    parts_put(out, PART_PROC, "\n; 按配置调用 TDX 监控程序的显示、断点或退出功能。可返回的路径恢复调用现场。\n"
              "PART_TDX_RUN:\n"
              "    PUSHF\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    PUSH DX\n"
              "    PUSH SI\n"
              "    PUSH DI\n"
              "    PUSH BP\n"
              "    PUSH DS\n"
              "    PUSH ES\n");
    if (item->mode == 1)
        parts_put(out, PART_PROC, "    MOV AH,01H\n    MOV AL,%u\n    INT 10H\n", (unsigned)tdx_text[0]);
    else if (item->mode == 2)
        parts_put(out, PART_PROC, "    MOV AH,06H\n    LEA BX,PART_TDX_TEXT\n    INT 10H\n");
    else if (item->mode == 3)
        parts_put(out, PART_PROC, "    INT 3\n");
    else if (item->mode == 4)
        parts_put(out, PART_PROC, "    MOV AH,4CH\n    MOV AL,%d\n    INT 21H\n", item->value[1]);
    else
        tdx_number(out, item, numeric_variable);
    parts_put(out, PART_PROC, "    POP ES\n"
              "    POP DS\n"
              "    POP BP\n"
              "    POP DI\n"
              "    POP SI\n"
              "    POP DX\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    POPF\n"
              "    RET\n");
    if (trigger == 1) {
        parts_put(out, PART_DATA, "PART_TDX_STARTUP DB 1\n");
        parts_put(out, PART_MAIN, "    CMP PART_TDX_STARTUP,0\n"
                  "    JE PART_TDX_SKIP\n"
                  "    MOV PART_TDX_STARTUP,0\n"
                  "    CALL PART_TDX_RUN\n"
                  "PART_TDX_SKIP:\n");
    } else if (trigger == 2) {
        parts_put(out, PART_MAIN, "    CMP PART_ADC_NEW,0\n"
                  "    JE PART_TDX_SKIP\n"
                  "    CALL PART_TDX_RUN\n"
                  "PART_TDX_SKIP:\n");
    } else if (trigger >= 3) {
        const char *event = trigger == 3 ? "PART_KK1_EVENTS" :
                            trigger == 4 ? "PART_KK2_EVENTS" : "PART_PIT_EVENTS";
        parts_put(out, PART_MAIN, "    PUSH CX\n"
                  "    MOV CL,%s\n"
                  "    XOR CH,CH\n"
                  "    JCXZ PART_TDX_SKIP_BATCH\n"
                  "PART_TDX_REPEAT:\n"
                  "    CALL PART_TDX_RUN\n"
                  "    LOOP PART_TDX_REPEAT\n"
                  "PART_TDX_SKIP_BATCH:\n"
                  "    POP CX\n", event);
    }
    parts_put(out, PART_WIRE, "TDX 入口 PART_TDX_RUN 可供 MAIN 调用。%s。\n",
              item->mode == 1 ? "INT 10H 单字符" :
              item->mode == 2 ? "INT 10H 零结尾字符串" :
              item->mode == 3 ? "INT 3 返回调试器" :
              item->mode == 4 ? "INT 21H 的 4CH 功能正常退出程序" : "INT 10H 数值字符串输出");
    if (item->mode == 5)
        parts_put(out, PART_WIRE, "TDX 读取 %s，按 %s位%s打印。\n",
                  numeric_variable, item->value[3] ? "16" : "8",
                  item->value[2] ? "十六进制" : "无符号十进制");
}

void parts_analog(PartOutput *out, const PartsProfile *profile)
{
    if (profile->item[PART_ADC].mode) adc_emit(out, profile);
    if (!out->error && profile->item[PART_DAC].mode) dac_emit(out, profile);
    if (!out->error && profile->item[PART_SRAM].mode) sram_emit(out, profile);
}
