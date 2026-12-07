#include "parts.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define MODE(n) (1u << (n))
#define MODE_MASK(a,b) (MODE(a) | MODE(b))
#define SELECT(label, choices, max, initial, modes) {label, choices, 0, max, initial, modes}
#define NUMBER(label, min, max, initial, modes) {label, NULL, min, max, initial, modes}
#define LED_CUSTOM_SEQUENCE 12
#define LED_FIRST_PRESET 13
#define LED_SEQUENCE_MODES (MODE(LED_CUSTOM_SEQUENCE) | MODE(13) | MODE(14) | MODE(15))
#define LED_ACTIONS (MODE(2) | MODE(3) | MODE(4) | MODE(5) | MODE(9) | LED_SEQUENCE_MODES)
#define LED_INITIAL (MODE(1) | MODE(2) | MODE(3) | MODE(4) | MODE(5) | MODE(11))
#define LED_TABLE (MODE(7) | MODE(8))
#define LED_MODES (LED_INITIAL | LED_ACTIONS | MODE(6) | LED_TABLE | MODE(10))
#define PPI_MODES (MODE(1) | MODE(2) | MODE(3) | MODE(4) | MODE(5))
#define SW_MASKED 4
#define SW_TWO_BITS 5

const PartSpec part_specs_io[5] = {
    {
        "8255 并行口",
        "原模板|三口输出 80H|PA 输入 90H|PC 全输入 89H|PC 低四位输入 81H|PC 单位控制 BSR"
        "|自定义方式 0 端口方向|PC 按掩码写入 BSR",
        M_PPI,
        {
            SELECT("PA 用途", "沿用原用途|拨码输入|数码管位选|ADC EOC|数据灯输出|通用输入|通用输出", 6, 0, PPI_MODES),
            SELECT("PB 用途", "沿用原用途|数据灯输出|数码管段码|通用输出", 3, 0, PPI_MODES),
            SELECT("PC 用途", "沿用原用途|键盘行输入（低四位）|通用输入（低四位）|通用输出（高四位）|通用输入（全口）|通用输出（全口）", 5, 0, PPI_MODES),
            NUMBER("BSR 位号（PC0～7）", 0, 7, 0, MODE(5)),
            SELECT("BSR 动作", "清零|置位", 1, 1, MODE(5)),
            SELECT("PA 方向", "输出|输入", 1, 0, MODE(6)),
            SELECT("PB 方向", "输出|输入", 1, 0, MODE(6)),
            SELECT("PC0～PC3 方向", "输出|输入", 1, 0, MODE(6)),
            SELECT("PC4～PC7 方向", "输出|输入", 1, 0, MODE(6)),
            NUMBER("PC 输出位掩码", 1, 255, 16, MODE(7)),
        },
        {"上电写入 PA、PB、PC（逗号分隔，- 表示跳过）", NULL}, {MODE(6), 0}, {"-,-,-", NULL}
    },
    {
        "拨码开关输入",
        "不添加|读整字节|读单个位|检测变化|多位掩码输入与变化检测",
        -1,
        {
            SELECT("开关接入端口", "PA|PC", 1, 0, MODE(1) | MODE(2) | MODE(3) | MODE(SW_MASKED)),
            NUMBER("开关位号", 0, 7, 0, MODE_MASK(2,3)),
            SELECT("变化类型", "任意变化|变为高电平|变为低电平", 2, 0, MODE(3)),
            NUMBER("要读取的位掩码", 1, 255, 7, MODE(SW_MASKED)),
            SELECT("开关有效电平", "高有效|低有效", 1, 0, MODE(SW_MASKED)),
            NUMBER("连续稳定轮数", 1, 255, 3, MODE(SW_MASKED)),
            SELECT("变化后触发", "任意变化|变为目标值|离开目标值", 2, 0, MODE(SW_MASKED)),
            NUMBER("变化目标值", 0, 255, 0, MODE(SW_MASKED)),
        },
        {NULL, NULL}, {0, 0}, {NULL, NULL}
    },
    {
        "八位数据灯输出",
        "不添加|固定灯码|二进制计数|循环移灯|补零移灯|闪烁|跟随拨码"
        "|K0 选择左右四灯|K1K0 查灯码表|逐位填满循环|跟随拨码全高时清灯|软件延时循环移灯|自定义灯型序列"
        "|两端向中间累计点亮|中间向两端累计点亮|奇偶灯交替",
        -1,
        {
            SELECT("灯组接入端口", "PB|PA|PC", 2, 0, LED_MODES),
            NUMBER("初始灯码（十进制）", 0, 255, 1, LED_INITIAL),
            NUMBER("输出位掩码（十进制）", 0, 255, 255, LED_MODES),
            SELECT("移位方向", "向高位|向低位", 1, 0, MODE_MASK(3,4) | MODE(11)),
            SELECT("触发来源", "单独定时|KK1 脉冲|KK2 脉冲|拨码变化|代码调用|8254 本轮事件", 5, 0, LED_ACTIONS),
            NUMBER("动作间隔（毫秒，定时用）", 1, 60000, 1000, LED_ACTIONS),
            SELECT("全高后清灯并", "INT 21H / 4CH 退出|INT 3 断点|继续轮询", 2, 0, MODE(10)),
            NUMBER("软件延时循环次数", 1, 65535, 4096, MODE(11)),
            SELECT("播放方式", "循环|往返|播放一次并保持|播放一次后清灯", 3, 0, LED_SEQUENCE_MODES),
            SELECT("灯输出有效电平", "高有效|低有效", 1, 0, LED_SEQUENCE_MODES),
        },
        {"按 K0 的 0、1 顺序填灯码", "K1K0 灯码表／灯型序列（灯码:拍数）"},
        {MODE(7), MODE(8) | MODE(LED_CUSTOM_SEQUENCE)},
        {"0FH,F0H", "00H,0FH,F0H,FFH"}
    },
    {
        "KK1／KK2 单脉冲输入",
        "不添加|KK1 单路|KK2 单路|KK1 与 KK2 双路",
        -1,
        {
            SELECT("KK1+ 接入", "MIR6|MIR7", 1, 0, MODE_MASK(1,3)),
            SELECT("KK2+ 接入", "MIR6|MIR7", 1, 1, MODE_MASK(2,3)),
            NUMBER("KK1 每 N 次发布一次事件（0=每次）", 0, 65535, 0, MODE_MASK(1,3)),
            NUMBER("KK2 每 N 次发布一次事件（0=每次）", 0, 65535, 0, MODE_MASK(2,3)),
        },
        {NULL, NULL}, {0, 0}, {NULL, NULL}
    },
    {
        "软件延时",
        "不添加|固定循环次数|调用时通过 CX 指定次数|短／中／长三组延时",
        -1,
        {
            NUMBER("循环次数（短延时）", 1, 65535, 4096, MODE(1) | MODE(3)),
            NUMBER("中延时循环次数", 1, 65535, 16384, MODE(3)),
            NUMBER("长延时循环次数", 1, 65535, 65535, MODE(3)),
        },
        {NULL, NULL}, {0, 0}, {NULL, NULL}
    },
};

#include "part_io_custom.inc"
#include "part_io_actions.inc"

static void ppi_mode(PartOutput *out, const PartChoice *c)
{
    static const int control[] = { 0, 0x80, 0x90, 0x89, 0x81 };
    static const char *const pa_text[] = {
        "", "拨码输入", "数码管位选", "ADC EOC（PA7）", "数据灯输出", "通用输入", "通用输出"
    };
    static const char *const pb_text[] = {
        "", "数据灯输出", "数码管段码", "通用输出"
    };
    static const char *const pc_text[] = {
        "", "键盘行输入（低四位）", "低四位通用输入", "高四位通用输出", "全口通用输入", "全口通用输出"
    };
    int pa = c->value[0], pb = c->value[1], pc = c->value[2];
    if (!c->mode) return;
    parts_use(out, M_PPI);
    if (c->mode == 6) {
        ppi_custom_directions(out, c);
        return;
    }
    if (c->mode == 7) {
        ppi_custom_bsr(out, c->value[9]);
        return;
    }
    if (c->mode <= 4) {
        out->cfg.ppi = control[c->mode];
        parts_direction(out, PART_PA, (out->cfg.ppi & 0x10) != 0);
        parts_direction(out, PART_PB, PART_OUTPUT);
        parts_direction(out, PART_PCL, (out->cfg.ppi & 0x01) != 0);
        parts_direction(out, PART_PCH, (out->cfg.ppi & 0x08) != 0);
    } else {
        int bit = c->value[3];
        int set = c->value[4];
        parts_direction(out, bit < 4 ? PART_PCL : PART_PCH, PART_OUTPUT);
        parts_put(out, PART_INIT, "    CALL PART_PPI_BSR\n");
        parts_put(out, PART_PROC,
            "; 按配置设置选定的 PC 位。控制字 D7 为 0 时，原来的端口方向保持不变。\n"
            "PART_PPI_BSR:\n"
            "    PUSH AX\n"
            "    PUSH DX\n"
            "    MOV DX,PPI_CTRL\n"
            "    MOV AL,0%02XH ; D7=0，8255 C口单位置位/复位\n"
            "    OUT DX,AL\n"
            "    POP DX\n"
            "    POP AX\n"
            "    RET\n", bit * 2 + set);
        parts_put(out, PART_WIRE, "8255 BSR：初始化后将 PC%d %s。可再调用 PART_PPI_BSR。\n",
                  bit, set ? "置位" : "清零");
    }
    if (pa) {
        parts_direction(out, PART_PA, (pa == 1 || pa == 3 || pa == 5) ? PART_INPUT : PART_OUTPUT);
        parts_put(out, PART_WIRE, "8255 PA 用途：%s。\n", pa_text[pa]);
    }
    if (pb) {
        parts_direction(out, PART_PB, PART_OUTPUT);
        parts_put(out, PART_WIRE, "8255 PB 用途：%s。\n", pb_text[pb]);
    }
    if (pc) {
        if (pc == 1 || pc == 2 || pc == 4 || pc == 5)
            parts_direction(out, PART_PCL, pc == 5 ? PART_OUTPUT : PART_INPUT);
        if (pc == 3 || pc == 4 || pc == 5)
            parts_direction(out, PART_PCH, pc == 4 ? PART_INPUT : PART_OUTPUT);
        parts_put(out, PART_WIRE, "8255 PC 用途：%s。\n", pc_text[pc]);
    }
}

static void switch_mode(PartOutput *out, const PartChoice *c, int mode, int key_selected, int pa7_reserved)
{
    int pc = c->value[0], bit = c->value[1];
    const char *port = pc ? "PC" : "PA";
    if (!mode) return;
    if (pc && out->init_adc == PART_ADC_QUERY_PC4 &&
        (mode == 1 || (mode == SW_MASKED ? (c->value[3] & 0x10) :
                      mode != SW_TWO_BITS && bit == 4))) {
        out->error = "ADC EOC 已接到 PC4，请从拨码输入中去掉 PC4。";
        return;
    }
    parts_use(out, M_PPI);
    if (mode == SW_MASKED) {
        switch_masked_mode(out, c, key_selected, pa7_reserved);
        return;
    }
    if (!pc) {
        if (pa7_reserved && (mode == 1 || (mode != SW_TWO_BITS && bit == 7))) {
            out->error = "ADC 的 EOC 已使用 PA7，拨码可选 PA 其他单个位或改接 PC。";
            return;
        }
        parts_direction(out, PART_PA, PART_INPUT);
    } else {
        if (mode == 1 || mode == SW_TWO_BITS || bit < 4) parts_direction(out, PART_PCL, PART_INPUT);
        if (mode == 1 || (mode != SW_TWO_BITS && bit >= 4)) parts_direction(out, PART_PCH, PART_INPUT);
        if (key_selected && (mode == 1 || mode == SW_TWO_BITS || bit < 4)) {
            out->error = "拨码开关占用了矩阵键盘的 PC0～PC3，请改接 PC 高四位或调整部件。";
            return;
        }
    }
    parts_put(out, PART_DATA,
        "PART_SWITCH_VALUE DB 0    ; 当前拨码值；单位读数为 0 或 1\n"
        "PART_SWITCH_CHANGED DB 0  ; 这一轮发生了指定变化\n"
        "PART_SWITCH_PREV DB 0\n");
    parts_put(out, PART_INIT,
        "    CALL PART_SWITCH_READ\n"
        "    MOV PART_SWITCH_VALUE,AL\n"
        "    MOV PART_SWITCH_PREV,AL\n");
    parts_put(out, PART_MAIN, "    CALL PART_SWITCH_POLL\n");
    parts_put(out, PART_PROC,
        "; 从配置的 8255 端口读取拨码，结果放在 AL。\n"
        "PART_SWITCH_READ:\n"
        "    PUSH DX\n"
        "    MOV DX,PPI_%s\n"
        "    IN AL,DX\n", port);
    if (mode == SW_TWO_BITS) parts_put(out, PART_PROC, "; 只保留 K1、K0，组合值为 0～3。\n" "    AND AL,03H\n");
    else if (mode == 2 || mode == 3)
        parts_put(out, PART_PROC,
            "    ; TEST 检查选定的一位。下面的 MOV 保持 ZF，JZ 仍可判断该位是否为 0。\n"
            "    TEST AL,0%02XH\n"
            "    MOV AL,0\n"
            "    JZ PART_SWITCH_READ_DONE\n"
            "    INC AL\n"
            "PART_SWITCH_READ_DONE:\n", 1u << bit);
    parts_put(out, PART_PROC,
        "    POP DX\n"
        "    RET\n"
        "; MAIN 每轮调用，更新读值，并用 PART_SWITCH_CHANGED 记录有无指定变化。\n"
        "PART_SWITCH_POLL:\n"
        "    PUSH AX\n"
        "    CALL PART_SWITCH_READ\n"
        "    MOV PART_SWITCH_VALUE,AL\n"
        "    MOV PART_SWITCH_CHANGED,0\n"
        "    CMP AL,PART_SWITCH_PREV\n"
        "    JE PART_SWITCH_UNCHANGED\n"
        "    MOV PART_SWITCH_PREV,AL\n");
    if (mode == 3 && c->value[2])
        parts_put(out, PART_PROC,
            "    CMP AL,%d\n"
            "    JNE PART_SWITCH_UNCHANGED\n", c->value[2] == 1);
    parts_put(out, PART_PROC,
        "    MOV PART_SWITCH_CHANGED,1\n"
        "PART_SWITCH_UNCHANGED:\n"
        "    POP AX\n"
        "    RET\n");
    if (mode == 1)
        parts_put(out, PART_WIRE, "拨码输入：K0～K7 对接 8255 %s0～%s7；显示与动作可读取 PART_SWITCH_VALUE。\n", port, port);
    else if (mode == SW_TWO_BITS)
        parts_put(out, PART_WIRE, "拨码输入：K0 → 8255 %s0，K1 → %s1；取 K1K0 作为两位值。\n", port, port);
    else
        parts_put(out, PART_WIRE, "拨码输入：K%d 接 8255 %s%d；读值为 0/1，发生指定变化时 PART_SWITCH_CHANGED 为 1。\n",
                  bit, port, bit);
}

static void pulse_mode(PartOutput *out, int kk1, int kk2, int divide1, int divide2)
{
    if (!kk1 && !kk2) return;
    if (kk1 && kk1 == kk2) {
        out->error = "KK1 和 KK2 需要分别接到两条不同的系统中断输入。";
        return;
    }
    parts_use(out, M_PIC);
    parts_put(out, PART_DATA,
        "PART_KK1_EVENTS DB 0  ; 本轮主循环收到的 KK1 事件数\n"
        "PART_KK2_EVENTS DB 0  ; 本轮主循环收到的 KK2 事件数\n");
    parts_put(out, PART_MAIN, "    CALL PART_PULSE_POLL\n");
    parts_put(out, PART_PROC, "; MAIN 每轮取出 KK 对应的待处理中断计数，再把这批事件交给后续部件。\n" "PART_PULSE_POLL:\n    PUSH AX\n");
    if (kk1) {
        parts_route(out, PART_ROUTE_KK1, kk1);
        parts_put(out, PART_PROC, "    CALL PIC_TAKE%d\n", kk1);
        if (out->preset_raw_kk1) {
            parts_put(out, PART_DATA, "; 起始例程使用分频前的 KK1 事件，同一批中断计数只取一次。\n" "PART_KK1_RAW_EVENTS DB 0\n");
            parts_put(out, PART_PROC, "    MOV PART_KK1_RAW_EVENTS,AL\n");
        }
        pulse_divide(out, 1, divide1);
        parts_put(out, PART_PROC, "    MOV PART_KK1_EVENTS,AL\n");
        parts_put(out, PART_WIRE, "KK1 单脉冲：KK1+ → 系统 MIR%d，事件数读取 PART_KK1_EVENTS。\n", kk1);
    }
    if (kk2) {
        parts_route(out, PART_ROUTE_KK2, kk2);
        parts_put(out, PART_PROC, "    CALL PIC_TAKE%d\n", kk2);
        pulse_divide(out, 2, divide2);
        parts_put(out, PART_PROC, "    MOV PART_KK2_EVENTS,AL\n");
        parts_put(out, PART_WIRE, "KK2 单脉冲：KK2+ → 系统 MIR%d，事件数读取 PART_KK2_EVENTS。\n", kk2);
    }
    parts_put(out, PART_PROC, "    POP AX\n    RET\n");
}

static int lamp_table(const char *input, unsigned *values, int count)
{
    int index;
    for (index = 0; index < count; ++index) {
        char token[12], *end;
        const char *start;
        size_t length;
        unsigned long value;
        int base = 10;
        while (*input == ',' || isspace((unsigned char)*input)) ++input;
        start = input;
        while (*input && *input != ',' && !isspace((unsigned char)*input)) ++input;
        length = (size_t)(input - start);
        if (length == 0 || length >= sizeof(token)) return 0;
        memcpy(token, start, length);
        token[length] = '\0';
        if (token[length - 1] == 'H' || token[length - 1] == 'h') {
            token[--length] = '\0';
            base = 16;
        } else if (length >= 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
            base = 16;
        }
        if (!length || !isxdigit((unsigned char)token[0])) return 0;
        value = strtoul(token, &end, base);
        if (*end || value > 255u) return 0;
        values[index] = (unsigned)value;
    }
    while (*input == ',' || isspace((unsigned char)*input)) ++input;
    return *input == '\0';
}

static void led_table_mode(PartOutput *out, const PartChoice *c)
{
    unsigned values[4];
    int index, two_bits = c->mode == 8, count = two_bits ? 4 : 2;
    const char *input = c->text[two_bits];
    while (isspace((unsigned char)*input)) ++input;
    if (!*input) input = part_specs_io[2].text_default[two_bits];
    if (!lamp_table(input, values, count)) {
        out->error = "拨码灯码表请按顺序填 2 项（K0）或 4 项（K1K0），每项在 00H～FFH。";
        return;
    }
    parts_put(out, PART_DATA, "PART_LED_TABLE DB ");
    for (index = 0; index < count; ++index)
        parts_put(out, PART_DATA, "%s0%02XH", index ? "," : "", values[index]);
    parts_put(out, PART_DATA, "\n");
    parts_put(out, PART_MAIN, "    CALL PART_LED_LOOKUP\n");
    parts_put(out, PART_PROC,
        "; 以 K0 或 K1K0 作为表索引，取出对应灯码后写到数据灯。\n"
        "PART_LED_LOOKUP:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV AL,PART_SWITCH_VALUE\n"
        "    AND AL,%d\n"
        "    LEA BX,PART_LED_TABLE\n"
        "    ; BX 指向灯码表，XLAT 用 AL 作偏移并把查到的一个字节放回 AL。\n"
        "    XLAT\n"
        "    MOV PART_LED_VALUE,AL\n"
        "    CALL PART_LED_WRITE\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n", count - 1);
}

static void led_follow_mode(PartOutput *out, const PartChoice *c)
{
    parts_put(out, PART_MAIN, "    CALL PART_LED_FOLLOW\n");
    parts_put(out, PART_PROC,
        "; 把当前拨码值作为灯码，开关变化后下一次轮询即可反映到数据灯。\n"
        "PART_LED_FOLLOW:\n"
        "    PUSH AX\n"
        "    MOV AL,PART_SWITCH_VALUE\n");
    if (c->mode == 10) {
        parts_put(out, PART_PROC,
            "    ; 八位拨码全高时先写 00H 清灯，再执行设定的退出或返回操作。\n"
            "    CMP AL,0FFH\n"
            "    JNE PART_LED_FOLLOW_WRITE\n"
            "    MOV PART_LED_VALUE,0\n"
            "    CALL PART_LED_WRITE\n"
            "    POP AX\n");
        if (c->value[6] == 0)
            parts_put(out, PART_PROC, "    MOV AX,4C00H\n    INT 21H\n");
        else if (c->value[6] == 1)
            parts_put(out, PART_PROC, "    INT 3\n");
        parts_put(out, PART_PROC, "    RET\nPART_LED_FOLLOW_WRITE:\n");
    }
    parts_put(out, PART_PROC,
        "    MOV PART_LED_VALUE,AL\n"
        "    CALL PART_LED_WRITE\n"
        "    POP AX\n"
        "    RET\n");
}

const char *parts_led_count_name(const char *name)
{
    static const char *const names[] = {"PART_LED_LIT_COUNT", "PART_LED_DARK_COUNT"};
    int index;
    for (index = 0; index < 2; ++index) {
        const char *source = name, *target = names[index];
        while (*target && toupper((unsigned char)*source) == *target) {
            ++source;
            ++target;
        }
        if (!*source && !*target) return names[index];
    }
    return NULL;
}

static void emit_led_counts(PartOutput *out, int mask)
{
    int bit, count = 0;
    for (bit = 0; bit < 8; ++bit)
        if (mask & (1u << bit)) ++count;
    parts_put(out, PART_DATA,
        "PART_LED_LIT_COUNT DB 0  ; 掩码内已点亮的灯数\n"
        "PART_LED_DARK_COUNT DB 0 ; 掩码内尚未点亮的灯数\n");
    parts_put(out, PART_PROC,
        "; AL 是掩码处理后的逻辑灯码。先统计逻辑 1，再用接线位数减去亮灯数。\n"
        "PART_LED_UPDATE_COUNTS:\n"
        "    PUSHF\n"
        "    PUSH AX\n"
        "    PUSH CX\n"
        "    XOR AH,AH\n"
        "    MOV CX,8\n"
        "PART_LED_COUNT_NEXT:\n"
        "    SHR AL,1\n"
        "    ADC AH,0\n"
        "    LOOP PART_LED_COUNT_NEXT\n"
        "    MOV PART_LED_LIT_COUNT,AH\n"
        "    MOV AL,%d\n"
        "    SUB AL,AH\n"
        "    MOV PART_LED_DARK_COUNT,AL\n"
        "    POP CX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n", count);
    parts_put(out, PART_WIRE,
        "数据灯统计：掩码选中的 %d 个灯计入 PART_LED_LIT_COUNT（亮）和 PART_LED_DARK_COUNT（灭）。\n",
        count);
}

static void led_mode(PartOutput *out, const PartChoice *c, int key_selected,
                     int segment_selected, int keypad_owns_pb, int counts)
{
    static const char *const ports[] = {"PB", "PA", "PC"};
    const char *port;
    int trigger, p, mask, bit, sequence;
    if (!c->mode) return;
    sequence = (LED_SEQUENCE_MODES & MODE(c->mode)) != 0;
    p = c->value[0];
    port = ports[p];
    trigger = c->value[4];
    mask = c->value[2];
    parts_use(out, M_PPI);
    if (p == 0) parts_direction(out, PART_PB, PART_OUTPUT);
    if (p == 1) parts_direction(out, PART_PA, PART_OUTPUT);
    if (p == 2) {
        if (mask & 0x0F) parts_direction(out, PART_PCL, PART_OUTPUT);
        if (mask & 0xF0) parts_direction(out, PART_PCH, PART_OUTPUT);
        if (key_selected && (mask & 0x0F)) {
            out->error = "PC0～PC3 提供键盘行输入，请把数据灯选在 PC 高四位。";
            return;
        }
    }
    if ((p == 0 && (segment_selected || keypad_owns_pb)) ||
        (p == 1 && (segment_selected || key_selected))) {
        out->error = "数据灯与数码管或键盘占用了同一组端口。可考虑将数据灯单独接至输出模式的 PC。";
        return;
    }
    parts_put(out, PART_DATA, "PART_LED_VALUE DB %d ; 当前逻辑灯码\n",
              (LED_INITIAL & MODE(c->mode)) ? c->value[1] : 0);
    parts_put(out, PART_INIT, sequence ? "    CALL PART_LED_RESET\n" : "    CALL PART_LED_WRITE\n");
    parts_put(out, PART_PROC,
        "; 将 PART_LED_VALUE 按输出掩码处理后写端口。原逻辑灯码留给下一次运算。\n"
        "PART_LED_WRITE:\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    MOV AL,PART_LED_VALUE\n"
        "    AND AL,0%02XH\n", mask);
    if (counts) parts_put(out, PART_PROC, "    CALL PART_LED_UPDATE_COUNTS\n");
    if (sequence && c->value[9]) {
        parts_put(out, PART_PROC, "    XOR AL,0%02XH\n", mask);
        parts_put(out, PART_WIRE, "数据灯输出低有效，灯码仍按 1 代表亮填写。\n");
    }
    if (sequence && p == 2) {
        parts_put(out, PART_PROC, "    CALL PART_LED_PC_BSR\n    POP DX\n    POP AX\n    RET\n");
        if (mask) ppi_bsr_writer(out, "PART_LED_PC_BSR", mask);
        else parts_put(out, PART_PROC, "PART_LED_PC_BSR:\n    RET\n");
    } else {
        parts_put(out, PART_PROC, "    MOV DX,PPI_%s\n", port);
        if (p == 2)
            parts_put(out, PART_PROC,
                "    PUSH BX\n"
                "    ; 暂存要写的灯位，读回 PC 后把新灯码与保留位合并。\n"
                "    MOV BL,AL\n"
                "    IN AL,DX\n"
                "    AND AL,0%02XH\n"
                "    OR AL,BL\n"
                "    POP BX\n", (unsigned)(~mask & 0xFF));
        parts_put(out, PART_PROC, "    OUT DX,AL\n    POP DX\n    POP AX\n    RET\n");
    }
    if (counts) emit_led_counts(out, mask);
    if (p == 2) {
        parts_put(out, PART_WIRE, "数据灯：PC 输出掩码 0%02XH，连接选中的位：", mask);
        for (bit = 0; bit < 8; bit++)
            if (mask & (1u << bit)) parts_put(out, PART_WIRE, " PC%d → D%d", bit, bit);
        parts_put(out, PART_WIRE, "。其余位保留原值。\n");
    } else {
        parts_put(out, PART_WIRE, "数据灯：8255 %s0～%s7 对接 D0～D7；输出掩码 0%02XH（其余位写零）。\n",
                  port, port, mask);
    }
    if (c->mode == 7 || c->mode == 8) {
        led_table_mode(out, c);
        return;
    }
    if (c->mode == 6 || c->mode == 10) {
        led_follow_mode(out, c);
        return;
    }
    if (c->mode == 1) return;

    if (sequence) led_sequence_mode(out, c);
    else {
        parts_put(out, PART_PROC, "; 推进一步灯型，随后调用 PART_LED_WRITE 输出。\n" "PART_LED_STEP:\n");
        switch (c->mode) {
        case 2: parts_put(out, PART_PROC, "; 八位灯码加一，FFH 加一自然回到 00H。\n" "    INC PART_LED_VALUE\n"); break;
        case 3:
        case 11: parts_put(out, PART_PROC, "; 循环移一位，移出的一位回到另一端。\n" "    %s PART_LED_VALUE,1\n", c->value[3] ? "ROR" : "ROL"); break;
        case 9:
            parts_put(out, PART_PROC,
                "    CMP PART_LED_VALUE,0FFH\n"
                "    JE PART_LED_FILL_CLEAR\n"
                "    ; 左移腾出最低位，再用 OR 补一个 1，灯码依次变为 01H、03H、07H 等。\n"
                "    SHL PART_LED_VALUE,1\n"
                "    OR PART_LED_VALUE,1\n"
                "    JMP PART_LED_FILL_DONE\n"
                "PART_LED_FILL_CLEAR:\n"
                "    MOV PART_LED_VALUE,0\n"
                "PART_LED_FILL_DONE:\n");
            break;
        case 4: parts_put(out, PART_PROC, "; 逻辑移位，移出的灯位丢弃，空出的一位补 0。\n" "    %s PART_LED_VALUE,1\n", c->value[3] ? "SHR" : "SHL"); break;
        case 5: parts_put(out, PART_PROC, "; 掩码为 1 的灯位逐次取反，形成闪烁。\n" "    XOR PART_LED_VALUE,0%02XH\n", c->value[2]); break;
        }
        parts_put(out, PART_PROC, "    CALL PART_LED_WRITE\n    RET\n");
    }

    if (c->mode == 11) {
        parts_put(out, PART_MAIN, "    CALL PART_LED_SOFT_TICK\n");
        parts_put(out, PART_PROC,
            "; 用 CX 做一次软件延时，恢复调用前的 CX 后再移灯。\n"
            "PART_LED_SOFT_TICK:\n"
            "    PUSH CX\n"
            "    MOV CX,%d\n"
            "PART_LED_SOFT_WAIT:\n"
            "    LOOP PART_LED_SOFT_WAIT\n"
            "    POP CX\n"
            "    CALL PART_LED_STEP\n"
            "    RET\n", c->value[7]);
    } else if (trigger == 0) {
        parts_schedule(out, parts_counts_ms(c->value[5]), "PART_LED_STEP");
    } else if (trigger <= 2 || trigger == 5) {
        const char *events = trigger == 1 ? "PART_KK1_EVENTS" : trigger == 2 ? "PART_KK2_EVENTS" : "PART_PIT_EVENTS";
        parts_put(out, PART_MAIN, "    CALL PART_LED_FROM_EVENTS\n");
        parts_put(out, PART_PROC,
            "; 本轮收到几个事件，就推进几步灯型。\n"
            "PART_LED_FROM_EVENTS:\n"
            "    PUSH CX\n"
            "    MOV CL,%s\n"
            "    XOR CH,CH\n"
            "    ; 先把事件字节扩展成 CX，并跳过零次循环，避免 LOOP 从 0000H 减到 FFFFH。\n"
            "    JCXZ PART_LED_EVENTS_DONE\n"
            "PART_LED_EVENTS_LOOP:\n"
            "    CALL PART_LED_STEP\n"
            "    LOOP PART_LED_EVENTS_LOOP\n"
            "PART_LED_EVENTS_DONE:\n"
            "    POP CX\n"
            "    RET\n", events);
    } else if (trigger == 3) {
        parts_put(out, PART_MAIN, "    CALL PART_LED_FROM_SWITCH\n");
        parts_put(out, PART_PROC,
            "; 只在 PART_SWITCH_CHANGED 为 1 的这一轮推进灯型。\n"
            "PART_LED_FROM_SWITCH:\n"
            "    CMP PART_SWITCH_CHANGED,0\n"
            "    JE PART_LED_SWITCH_DONE\n"
            "    CALL PART_LED_STEP\n"
            "PART_LED_SWITCH_DONE:\n"
            "    RET\n");
    }
}

static void delay_mode(PartOutput *out, const PartChoice *c)
{
    if (!c->mode) return;
    if (c->mode == 3) {
        parts_put(out, PART_PROC, "; 通用延时入口默认为短延时，也可以直接 CALL 短、中、长入口。\n" "PART_DELAY:\n    JMP PART_DELAY_SHORT\n");
        delay_preset(out, "SHORT", c->value[0]);
        delay_preset(out, "MEDIUM", c->value[1]);
        delay_preset(out, "LONG", c->value[2]);
        parts_put(out, PART_WIRE,
            "软件延时：CALL PART_DELAY_SHORT、PART_DELAY_MEDIUM 或 PART_DELAY_LONG，分别循环 %d、%d、%d 次。\n",
            c->value[0], c->value[1], c->value[2]);
        return;
    }
    parts_put(out, PART_PROC, "; 用 LOOP 做软件延时，返回时恢复 CX。\n" "PART_DELAY:\n    PUSH CX\n");
    if (c->mode == 1) parts_put(out, PART_PROC, "    MOV CX,%d\n", c->value[0]);
    parts_put(out, PART_PROC,
        "    ; CX 为 0 就直接返回。延时长短取决于循环次数与处理器执行速度。\n"
        "    JCXZ PART_DELAY_DONE\n"
        "PART_DELAY_LOOP:\n"
        "    LOOP PART_DELAY_LOOP\n"
        "PART_DELAY_DONE:\n"
        "    POP CX\n"
        "    RET\n");
    parts_put(out, PART_WIRE, "软件延时：CALL PART_DELAY，保持 CX；%s。\n",
              c->mode == 1 ? "使用配置中的固定循环次数" : "调用前由 CX 提供循环次数，0 次立即返回");
}

static int automatic_pulse_route(const PartOutput *out, int other, int preferred, int mapped)
{
    unsigned busy = out->reserved_mir;
    int channels[3], i;
    channels[0] = other;
    channels[1] = mapped && !(out->cfg.mask & (1u << M_PIT)) ? 0 : out->wire.pit_irq;
    channels[2] = mapped && !(out->cfg.mask & (1u << M_ADC)) ? 0 : out->wire.adc_irq;
    for (i = 0; i < 3; i++)
        if (channels[i] == 6 || channels[i] == 7) busy |= 1u << (channels[i] - 6);
    if (mapped && busy == 3u) return 0;
    if (!(busy & (1u << (preferred - 6)))) return preferred;
    return preferred == 6 ? 7 : 6;
}

void parts_io(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *ppi = &profile->item[PART_PPI];
    const PartChoice *sw = &profile->item[PART_SWITCH];
    const PartChoice *led = &profile->item[PART_LED];
    const PartChoice *pulse = &profile->item[PART_PULSE];
    const PartChoice *segment = &profile->item[PART_SEG];
    PartChoice initial_switch;
    unsigned switch_actions = parts_switch_action_mask(profile);
    unsigned pulse_actions = parts_pulse_action_mask(profile);
    int seg_pulse = segment->mode == PART_SEG_PC_LATCH ? segment->value[3] : -1;
    int switch_kind = sw->mode;
    int kk1 = 0, kk2 = 0, trigger = -1;
    int want_kk1, want_kk2, other, pa7_reserved;
    int key_selected = profile->item[PART_KEY].mode || parts_keys_active(profile) ||
                       (out->cfg.mask & (1u << M_KEY));
    int seg_selected = profile->item[PART_SEG].mode || (out->cfg.mask & (1u << M_SEG)) ||
                       profile->item[PART_KEY].mode >= 5 ||
                       profile->item[PART_PIT].mode == 5;
    int keypad_owns_pb = key_selected && !parts_keys_active(profile);
    int led_counts = ((segment->mode == 2 || segment->mode == 3 || segment->mode == 5) &&
                     parts_led_count_name(segment->text[0])) ||
                    (segment->mode == 5 && parts_led_count_name(segment->text[1]));

    ppi_mode(out, ppi);
    if (out->error) return;
    if (led_counts && !led->mode) {
        out->error = "数码管引用亮灯数或熄灯数时，请先选择八位数据灯输出模式。";
        return;
    }
    if (ppi->mode == 7 && led->mode && led->value[0] == 2 && (ppi->value[9] & led->value[2])) {
        out->error = "8255 PC 掩码 BSR 与数据灯占用了相同的 PC 位，请将两组掩码错开。";
        return;
    }
    if (LED_ACTIONS & MODE(led->mode)) trigger = led->value[4];
    if (trigger == 5 && !out->preset_pit_events && !parts_pit_events_available(profile)) {
        out->error = "数据灯使用 8254 事件时，请配置 8254 工作方式，并选择查询 OUT 或把 OUT 接入 MIR。";
        return;
    }
    if (pulse->mode == 1 || pulse->mode == 3) kk1 = 6 + pulse->value[0];
    if (pulse->mode == 2 || pulse->mode == 3) kk2 = 6 + pulse->value[1];
    if (!switch_kind && (led->mode == 6 || led->mode == 10 || trigger == 3)) switch_kind = 1;
    if (led->mode == 7 && !switch_kind) {
        initial_switch = *sw;
        initial_switch.value[1] = 0;
        sw = &initial_switch;
        switch_kind = 2;
    }
    if (led->mode == 8 && !switch_kind) switch_kind = SW_TWO_BITS;
    if ((led->mode == 8 && switch_kind != 1 && switch_kind != SW_TWO_BITS &&
         !(switch_kind == SW_MASKED && (sw->value[3] & 3) == 3)) ||
        (led->mode == 10 && switch_kind != 1 && !(switch_kind == SW_MASKED && sw->value[3] == 255)) ||
        (led->mode == 7 && switch_kind != 1 &&
         (switch_kind == SW_MASKED ? !(sw->value[3] & 1) : sw->value[1] != 0))) {
        out->error = "灯码模式需要所用的拨码位。K0 模式可选 K0 单位或整字节，K1K0 与全高清灯可选整字节。";
        return;
    }
    want_kk1 = trigger == 1 || (pulse_actions & 1u) || seg_pulse == 0;
    want_kk2 = trigger == 2 || (pulse_actions & 2u) || seg_pulse == 1;
    if (want_kk1 && !kk1) kk1 = out->wire.kk1_irq;
    if (want_kk2 && !kk2) kk2 = out->wire.kk2_irq;
    if (want_kk1 && !kk1) {
        other = kk2;
        if (!other && (pulse_actions || seg_pulse >= 0)) other = out->wire.kk2_irq;
        kk1 = automatic_pulse_route(out, other, (pulse_actions & 1u) ? 6 : 7,
                                   pulse_actions != 0 || seg_pulse >= 0);
    }
    if (want_kk2 && !kk2) {
        other = kk1;
        if (!other && (pulse_actions || seg_pulse >= 0)) other = out->wire.kk1_irq;
        kk2 = automatic_pulse_route(out, other, (pulse_actions & 2u) ? 7 : 6,
                                   pulse_actions != 0 || seg_pulse >= 0);
    }
    if ((want_kk1 && !kk1) || (want_kk2 && !kk2)) {
        out->error = "KK 动作需要空闲的 MIR6 或 MIR7，请调整系统中断接线。";
        return;
    }

    pa7_reserved = (out->cfg.mask & (1u << M_ADC_POLL)) ||
                    (profile->item[PART_PIC].mode == 5 && !switch_actions) ||
                    (ppi->mode && ppi->mode <= 5 && ppi->value[0] == 3);
    if (switch_actions && !switch_kind) {
        initial_switch = *sw;
        initial_switch.value[0] = 0;
        initial_switch.value[3] = switch_actions;
        initial_switch.value[4] = 0;
        initial_switch.value[5] = 3;
        initial_switch.value[6] = 0;
        initial_switch.value[7] = 0;
        sw = &initial_switch;
        switch_kind = SW_MASKED;
    }
    switch_mode(out, sw, switch_kind, key_selected, pa7_reserved);
    if (out->error) return;
    if (switch_actions)
        switch_action_mode(out, sw, switch_kind, switch_actions,
                           key_selected, pa7_reserved);
    if (out->error) return;
    pulse_mode(out, kk1, kk2, pulse->mode & 1 ? pulse->value[2] : 0,
               pulse->mode & 2 ? pulse->value[3] : 0);
    if (out->error) return;
    led_mode(out, led, key_selected, seg_selected, keypad_owns_pb, led_counts);
    if (out->error) return;
    delay_mode(out, &profile->item[PART_DELAY]);
}
