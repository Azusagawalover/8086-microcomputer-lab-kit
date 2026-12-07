#include "parts.h"

#include <ctype.h>
#include <string.h>

#define MODE_BIT(m) (1u << (m))
enum { SEG_WALK = 7, SEG_MASK, SEG_MOVE_SOFT, SEG_MOVE_TIMER, SEG_MOVE_EVENTS };
enum { SEG_MOTION_FRAMES, SEG_MOTION_TIMER, SEG_MOTION_EVENTS };
enum { KEY_SHIFT = 5, KEY_BOUNCE, KEY_COMMANDS };

#define SEG_CUSTOM_FIRST_MODE 12
#define SEG_CUSTOM_LAST_MODE 14
#define SEG_CUSTOM_MMSS 15
#define SEG_CUSTOM_PLAY (MODE_BIT(12) | MODE_BIT(13) | MODE_BIT(14))
#define SEG_CUSTOM (SEG_CUSTOM_PLAY | MODE_BIT(SEG_CUSTOM_MMSS))
#define SEG_PC (MODE_BIT(PART_SEG_PC_RAW) | MODE_BIT(PART_SEG_PC_LATCH))
#define SEG_MOTION (MODE_BIT(PART_SEG_RING) | MODE_BIT(PART_SEG_BOUNCE))
#define SEG_ALL (0xF7Eu | SEG_CUSTOM | SEG_PC | SEG_MOTION)
#define SEG_WIDTH (MODE_BIT(1) | MODE_BIT(2) | MODE_BIT(3) | MODE_BIT(6) | MODE_BIT(SEG_MASK) | MODE_BIT(SEG_MOVE_SOFT) | MODE_BIT(SEG_MOVE_TIMER) | MODE_BIT(SEG_MOVE_EVENTS) | SEG_CUSTOM_PLAY | SEG_MOTION)
#define SEG_VARIABLE 0x3Cu
#define KEY_ALL 0x7Eu
#define KEY_TIMED (MODE_BIT(3) | MODE_BIT(4))
#define FIELD(label, choices, min, max, initial, modes) {label, choices, min, max, initial, modes}
#define KEY_ACTIONS "仅报告键码|数值加一|数值减一|数值清零|状态翻转"

const PartSpec part_specs_display[2] = {
    {
        "六位数码管",
        "原模板／保持现有代码|固定内容|十六进制|十进制数值|分秒 MMSS|分区显示|滚动显示|0～9 逐位左移（实验八）|PC 开关逐位遮显|整串右移／软件帧|整串右移／8254 节拍|整串右移／复用 8254 事件"
        "|多帧播放／循环|多帧播放／往返|多帧播放／停在末帧|分秒 MMSS（独立分和秒）"
        "|PC 原始段码／实时|PC 输入／脉冲锁存|ADC 电压显示（两位小数）|整区环移（可跨边界）|整组往返（保持相邻）",
        M_SEG,
        {
            FIELD("起始显示位（X1～X6）", NULL, 1, 6, 1, SEG_ALL),
            FIELD("显示位数", NULL, 1, 6, 6, SEG_WIDTH),
            FIELD("前导位", "补零|留空", 0, 1, 0, SEG_VARIABLE | MODE_BIT(SEG_CUSTOM_MMSS) | MODE_BIT(PART_SEG_PC_LATCH)),
            FIELD("滚动边界", "循环回卷|补空白后重来", 0, 1, 0, MODE_BIT(6)),
            FIELD("滚动步进（毫秒）", NULL, 20, 60000, 500, MODE_BIT(6)),
            FIELD("数值初值／移动间隔（软件帧数或毫秒，0=默认）", NULL, 0, 65535, 0,
                  SEG_VARIABLE | MODE_BIT(SEG_WALK) | MODE_BIT(SEG_MOVE_SOFT) | MODE_BIT(SEG_MOVE_TIMER)),
            FIELD("数值来源宽度", "16 位字|8 位字节", 0, 1, 0, MODE_BIT(2) | MODE_BIT(3) | MODE_BIT(SEG_CUSTOM_MMSS)),
            FIELD("左区位数", NULL, 1, 5, 4, MODE_BIT(5)),
            FIELD("右区位数", NULL, 1, 5, 2, MODE_BIT(5)),
            FIELD("左区格式", "分秒 MMSS|十进制|十六进制", 0, 2, 0, MODE_BIT(5))
        },
        {"内容、变量名、帧表（每行 内容@停留）或分钟值", "右区字节变量名、播放时基或秒值"},
        {SEG_ALL & ~SEG_PC, MODE_BIT(5) | SEG_CUSTOM}, {"", ""}
    },
    {
        "矩阵键盘",
        "原模板／保持现有代码|单次按下|松手触发|长按触发|按住连发|键入六位左移（实验九）|单键往返，F 退出（实验九）|A～F 功能键手写模板"
        "|数字录入／退格与确认",
        M_KEY,
        {
            FIELD("连续稳定扫描帧数", NULL, 1, 32, 3, KEY_ALL | MODE_BIT(KEY_COMMANDS) | MODE_BIT(PART_KEY_NUMBER)),
            FIELD("长按／首轮连发（毫秒）", NULL, 20, 60000, 500, KEY_TIMED),
            FIELD("后续连发间隔（毫秒）", NULL, 20, 60000, 200, MODE_BIT(4)),
            FIELD("A 键", KEY_ACTIONS, 0, 4, 0, KEY_ALL),
            FIELD("B 键", KEY_ACTIONS, 0, 4, 0, KEY_ALL),
            FIELD("C 键", KEY_ACTIONS, 0, 4, 0, KEY_ALL),
            FIELD("往返端点", "端点停一键|端点停两键", 0, 1, 0, MODE_BIT(KEY_BOUNCE)),
            FIELD("F 键退出", "清屏后 INT 3|DOS INT 21H／4CH（原版）", 0, 1, 0, MODE_BIT(KEY_BOUNCE)),
            FIELD("最大输入位数（数值 0～65535）", NULL, 1, 5, 5, MODE_BIT(PART_KEY_NUMBER))
        },
        {"自定义过程名 A|B|C（空项使用上面的动作）", "A|B|C|D|E|F 过程名（可留空，到生成的 KEY_COMMAND_A～F 填写）"},
        {KEY_ALL, MODE_BIT(KEY_COMMANDS)}, {"", ""}
    }
};

int parts_seg_glyph(unsigned char c)
{
    static const unsigned char codes[16] = {
        0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,
        0x7f,0x6f,0x77,0x7c,0x39,0x5e,0x79,0x71
    };
    if (c >= '0' && c <= '9') return codes[c - '0'];
    if (c >= 'a' && c <= 'f') return codes[c - 'a' + 10];
    if (c >= 'A' && c <= 'F') return codes[c - 'A' + 10];
    if (c == '-') return 0x40;
    if (c == ' ' || c == '_') return 0;
    return -1;
}

static int emit_segment_text(PartOutput *out, const char *text, int width, int roll)
{
    unsigned char data[64];
    int count = 0, code, index;
    while (*text) {
        if (*text == '.') {
            if (count == 0) {
                out->error = "数码管小数点前要有一个字符。";
                return 0;
            }
            data[count - 1] |= 0x80;
            ++text;
            continue;
        }
        code = parts_seg_glyph((unsigned char)*text++);
        if (code < 0 || count == 32) {
            out->error = "数码管内容限 32 个 0～F、横线或空白，小数点附在前一字符上。";
            return 0;
        }
        data[count++] = (unsigned char)code;
    }
    if (!count || ((roll < 0 || roll == 2) && count > width)) {
        out->error = "固定或整串移动的内容应放得进当前显示区。可以缩短内容或增加显示位数。";
        return 0;
    }
    if (roll < 0) {
        while (count < width) data[count++] = 0;
    } else if (roll == 1) {
        for (index = 0; index < width; ++index) data[count++] = 0;
    }
    parts_put(out, PART_DATA, "PART_SEG_CONTENT DB ");
    for (index = 0; index < count; ++index) {
        parts_put(out, PART_DATA, "%s0%02XH", index ? "," : "", (unsigned)data[index]);
    }
    parts_put(out, PART_DATA, "\n");
    return count;
}

void parts_emit_segment_number(PartOutput *out)
{
    parts_put(out, PART_PROC,
        "; 把 AX 中的无符号数从个位开始写入显示缓冲。BX 为进制，DI 指向区间末位，CX 为宽度。\n"
        "; BP 为 0 时补前导零，否则补空白。过程使用 AX、CX、DX、DI 及标志位。\n"
        "PART_SEG_WRITE_NUMBER:\n"
        "PART_SEG_NUMBER_NEXT:\n"
        "    ; 除法得到商 AX 和余数 DX，余数是当前要编码的数字。先保存商，供下一位使用。\n"
        "    XOR DX,DX\n"
        "    DIV BX\n"
        "    PUSH AX\n"
        "    MOV AL,DL\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [DI],AL\n"
        "    POP AX\n"
        "    DEC DI\n"
        "    DEC CX\n"
        "    JZ PART_SEG_NUMBER_DONE\n"
        "    OR BP,BP\n"
        "    JZ PART_SEG_NUMBER_NEXT\n"
        "    OR AX,AX\n"
        "    JNZ PART_SEG_NUMBER_NEXT\n"
        "PART_SEG_NUMBER_BLANK:\n"
        "    MOV BYTE PTR [DI],0\n"
        "    DEC DI\n"
        "    LOOP PART_SEG_NUMBER_BLANK\n"
        "PART_SEG_NUMBER_DONE:\n"
        "    RET\n");
}

static void emit_load_value(PartOutput *out, const char *name, int byte_value)
{
    if (byte_value)
        parts_put(out, PART_PROC, "    XOR AX,AX\n    MOV AL,%s\n", name);
    else
        parts_put(out, PART_PROC, "    MOV AX,%s\n", name);
}

static void emit_numeric_region(PartOutput *out, int start, int width, int radix, int leading)
{
    parts_put(out, PART_PROC,
        "    LEA DI,DIGITS+%d\n"
        "    MOV CX,%d\n"
        "    MOV BX,%d\n"
        "    MOV BP,%d\n"
        "    CALL PART_SEG_WRITE_NUMBER\n",
        start + width - 1, width, radix, leading);
}

static void emit_frame_clock(PartOutput *out, int frames)
{
    parts_put(out, PART_DATA, "PART_SEG_FRAME_COUNT DW %d\n", frames);
    parts_put(out, PART_INIT, "    MOV PART_SEG_FRAME_COUNT,%d\n", frames);
    parts_put(out, PART_MAIN, "    CALL PART_SEG_FRAME_CLOCK\n");
    parts_put(out, PART_PROC,
        "; MAIN 每刷新一帧调用一次。帧计数减到零时重装 %d，再把位置推进一步。\n"
        "PART_SEG_FRAME_CLOCK:\n"
        "    DEC PART_SEG_FRAME_COUNT\n"
        "    JNZ PART_SEG_FRAME_DONE\n"
        "    MOV PART_SEG_FRAME_COUNT,%d\n"
        "    CALL PART_SEG_MOVE_TICK\n"
        "PART_SEG_FRAME_DONE:\n"
        "    RET\n", frames, frames);
    parts_put(out, PART_WIRE, "位置每刷新 %d 帧移动一位，实际时长随设备速度变化。\n", frames);
}

static void emit_segment_walk(PartOutput *out, int frames)
{
    parts_put(out, PART_DATA, "PART_SEG_WALK_POS DB 5\nPART_SEG_WALK_VALUE DB 0\n");
    parts_put(out, PART_INIT, "    MOV PART_SEG_WALK_POS,5\n    MOV PART_SEG_WALK_VALUE,0\n");
    parts_put(out, PART_PROC,
        "    ; 清除上一帧的段码，只在 PART_SEG_WALK_POS 对应的一位写入当前数字。\n"
        "    CALL SEG_CLEAR\n"
        "    MOV AL,PART_SEG_WALK_VALUE\n"
        "    CALL SEG_ENCODE\n"
        "    XOR BX,BX\n"
        "    MOV BL,PART_SEG_WALK_POS\n"
        "    MOV DIGITS[BX],AL\n");
    parts_put(out, PART_PROC, "    JMP PART_SEG_RENDER_DONE\n"
        "; 位置下标从 5（X6）逐步减到 0（X1），每次调用移动一位。\n"
        "PART_SEG_MOVE_TICK:\n"
        "    CMP PART_SEG_WALK_POS,0\n"
        "    JE PART_SEG_WALK_NEXT\n"
        "    DEC PART_SEG_WALK_POS\n"
        "    RET\n"
        "PART_SEG_WALK_NEXT:\n"
        "    ; 到达左端后回到 X6 并换下一个数字，9 的下一个数字是 0。\n"
        "    MOV PART_SEG_WALK_POS,5\n"
        "    INC PART_SEG_WALK_VALUE\n"
        "    CMP PART_SEG_WALK_VALUE,10\n"
        "    JB PART_SEG_WALK_DONE\n"
        "    MOV PART_SEG_WALK_VALUE,0\n"
        "PART_SEG_WALK_DONE:\n"
        "    RET\n");
    emit_frame_clock(out, frames ? frames : 11);
}

static void emit_segment_mask(PartOutput *out, int start, int width)
{
    if (start < 4) parts_direction(out, PART_PCL, PART_INPUT);
    if (start + width > 4) parts_direction(out, PART_PCH, PART_INPUT);
    parts_put(out, PART_WIRE,
        "开关 K%d～K%d 接 PC%d～PC%d，逐位控制 X%d～X%d；输入高时显示指定数字，输入低时熄灭该位。\n",
        start, start + width - 1, start, start + width - 1, start + 1, start + width);
    parts_put(out, PART_PROC,
        "    ; DL 保存整组 PC 拨码的读值，BL 是隔离当前开关的一位掩码。\n"
        "    MOV DX,PPI_PC\n"
        "    IN AL,DX\n"
        "    MOV DL,AL\n"
        "    MOV BL,%u\n"
        "    LEA SI,PART_SEG_CONTENT\n"
        "    LEA DI,DIGITS+%d\n"
        "    MOV CX,%d\n"
        "PART_SEG_MASK_NEXT:\n"
        "    ; 默认段码为 00H（熄灭）。开关为高电平时，改为从内容表取段码。\n"
        "    XOR AL,AL\n"
        "    TEST DL,BL\n"
        "    JZ PART_SEG_MASK_WRITE\n"
        "    MOV AL,[SI]\n"
        "PART_SEG_MASK_WRITE:\n"
        "    MOV [DI],AL\n"
        "    INC SI\n"
        "    INC DI\n"
        "    SHL BL,1\n"
        "    LOOP PART_SEG_MASK_NEXT\n", 1u << start, start, width);
}

static void emit_segment_bounce_tick(PartOutput *out, int last, int hold)
{
    parts_put(out, PART_PROC,
        "; 整组始终相邻，到达端点后切换方向。\n"
        "PART_SEG_MOVE_TICK:\n");
    if (!last) {
        parts_put(out, PART_PROC, "    RET ; 整组已经占满显示区，没有移动余量。\n");
        return;
    }
    parts_put(out, PART_PROC,
        "    CMP PART_SEG_MOVING_LEFT,0\n"
        "    JNE PART_SEG_MOVE_LEFT\n"
        "    CMP PART_SEG_OFFSET,%d\n"
        "    JB PART_SEG_MOVE_RIGHT_STEP\n"
        "    MOV PART_SEG_MOVING_LEFT,1\n"
        "    %s\n"
        "PART_SEG_MOVE_RIGHT_STEP:\n"
        "    INC PART_SEG_OFFSET\n"
        "    RET\n"
        "PART_SEG_MOVE_LEFT:\n"
        "    CMP PART_SEG_OFFSET,0\n"
        "    JA PART_SEG_MOVE_LEFT_STEP\n"
        "    MOV PART_SEG_MOVING_LEFT,0\n"
        "    %s\n"
        "PART_SEG_MOVE_LEFT_STEP:\n"
        "    DEC PART_SEG_OFFSET\n"
        "    RET\n", last,
        hold ? "RET ; 在右端额外停一拍。" : "JMP PART_SEG_MOVE_LEFT_STEP",
        hold ? "RET ; 在左端额外停一拍。" : "JMP PART_SEG_MOVE_RIGHT_STEP");
}

static void emit_segment_motion(PartOutput *out, const PartChoice *part,
                                int start, int width, int count)
{
    int mode = part->mode;
    int ring = mode == PART_SEG_RING, bounce = mode == PART_SEG_BOUNCE;
    int left = (ring || bounce) && part->value[2];
    int source = ring || bounce ? part->value[3] : mode - SEG_MOVE_SOFT;
    int interval = part->value[5], last = ring ? width - 1 : width - count;
    int initial = bounce && left ? last : 0;
    const char *description = ring ? (left ? "整区向左环移" : "整区向右环移") :
                              bounce ? "整组往返" : "整串右移";
    parts_put(out, PART_DATA, "PART_SEG_OFFSET DB %d\n", initial);
    parts_put(out, PART_INIT, "    MOV PART_SEG_OFFSET,%d\n", initial);
    if (bounce && last) {
        parts_put(out, PART_DATA, "PART_SEG_MOVING_LEFT DB %d\n", left);
        parts_put(out, PART_INIT, "    MOV PART_SEG_MOVING_LEFT,%d\n", left);
    }
    parts_put(out, PART_PROC,
        "    ; 先清空移动区域的旧段码，再按偏移重画整串。\n"
        "    LEA DI,DIGITS+%d\n"
        "    XOR AL,AL\n"
        "    MOV CX,%d\n"
        "PART_SEG_MOVE_CLEAR:\n"
        "    MOV [DI],AL\n"
        "    INC DI\n"
        "    LOOP PART_SEG_MOVE_CLEAR\n"
        "    ; DI = DIGITS + 显示区起点 + PART_SEG_OFFSET。偏移为 0 时，字符贴在显示区左端。\n"
        "    LEA DI,DIGITS+%d\n"
        "    XOR AX,AX\n"
        "    MOV AL,PART_SEG_OFFSET\n"
        "    ADD DI,AX\n"
        "    LEA SI,PART_SEG_CONTENT\n"
        "    MOV CX,%d\n"
        "PART_SEG_MOVE_DRAW:\n"
        "    ; SI 读整串段码，DI 逐格写入缓冲，直到写完全部字符。\n"
        "    MOV AL,[SI]\n"
        "    MOV [DI],AL\n"
        "    INC SI\n"
        "    INC DI\n", start, width, start, count);
    if (ring)
        parts_put(out, PART_PROC,
            "    ; 到达显示区末位之后，下一字符从显示区首位继续。\n"
            "    CMP DI,OFFSET DIGITS+%d\n"
            "    JB PART_SEG_MOVE_DRAW_NEXT\n"
            "    LEA DI,DIGITS+%d\n"
            "PART_SEG_MOVE_DRAW_NEXT:\n", start + width, start);
    parts_put(out, PART_PROC,
        "    LOOP PART_SEG_MOVE_DRAW\n"
        "    JMP PART_SEG_RENDER_DONE\n");
    if (bounce) {
        emit_segment_bounce_tick(out, last, part->value[6]);
    } else if (left) {
        parts_put(out, PART_PROC,
            "; 偏移每拍减 1，到显示区首位后环回末位。\n"
            "PART_SEG_MOVE_TICK:\n"
            "    CMP PART_SEG_OFFSET,0\n"
            "    JE PART_SEG_MOVE_WRAP\n"
            "    DEC PART_SEG_OFFSET\n"
            "    RET\n"
            "PART_SEG_MOVE_WRAP:\n"
            "    MOV PART_SEG_OFFSET,%d\n"
            "    RET\n", last);
    } else {
        parts_put(out, PART_PROC, "%s\n", ring ?
            "; 偏移每拍加 1，到显示区末位后环回首位。" :
            "; 每来一个步进节拍，偏移加 1。到达「显示区宽度 - 字符数 + 1」时回到偏移 0。");
        parts_put(out, PART_PROC,
            "PART_SEG_MOVE_TICK:\n"
            "    INC PART_SEG_OFFSET\n"
            "    CMP PART_SEG_OFFSET,%d\n"
            "    JB PART_SEG_MOVE_DONE\n"
            "    MOV PART_SEG_OFFSET,0\n"
            "PART_SEG_MOVE_DONE:\n"
            "    RET\n", last + 1);
    }
    if (ring) parts_put(out, PART_WIRE, "%s：内容与空白一起移动，移出边界的部分回到另一侧。\n", description);
    if (bounce)
        parts_put(out, PART_WIRE, "%s：初始靠%s，从这里向%s移动。%s\n", description,
                  left ? "右" : "左", left ? "左" : "右",
                  part->value[6] ? "两端各额外停一拍。" : "到端点后下一拍折返。");
    if (source == SEG_MOTION_FRAMES) {
        emit_frame_clock(out, interval ? interval : 93);
    } else if (source == SEG_MOTION_TIMER) {
        int ms = interval ? interval : 1000;
        parts_schedule(out, parts_counts_ms(ms), "PART_SEG_MOVE_TICK");
        parts_put(out, PART_WIRE, "%s目标间隔 %d ms，由公共 8254 节拍驱动。\n", description, ms);
    } else if (source == SEG_MOTION_EVENTS) {
        parts_put(out, PART_MAIN, "    CALL PART_SEG_MOVE_EVENTS\n");
        parts_put(out, PART_PROC,
            "; MAIN 先更新 PART_PIT_EVENTS。这里按本轮事件数逐次调用移动入口，0 次时直接返回。\n"
            "PART_SEG_MOVE_EVENTS:\n"
            "    PUSH CX\n"
            "    XOR CH,CH\n"
            "    MOV CL,PART_PIT_EVENTS\n"
            "    JCXZ PART_SEG_MOVE_EVENTS_DONE\n"
            "PART_SEG_MOVE_EVENTS_NEXT:\n"
            "    CALL PART_SEG_MOVE_TICK\n"
            "    LOOP PART_SEG_MOVE_EVENTS_NEXT\n"
            "PART_SEG_MOVE_EVENTS_DONE:\n"
            "    POP CX\n"
            "    RET\n");
        parts_put(out, PART_WIRE, "%s复用所选 8254 的 PART_PIT_EVENTS。\n", description);
    } else {
        parts_put(out, PART_WIRE,
            "%s由联动中的「数码管移动一步」或 CALL PART_SEG_MOVE_TICK 推进一位。\n", description);
    }
}

#include "part_seg_custom.inc"
#include "part_seg_voltage.inc"

static void emit_segment_pc_value(PartOutput *out, const PartChoice *part, int start, int width)
{
    static const char *const formats[] = {"原始段码", "三位十进制", "两位十六进制"};
    const int latched = part->mode == PART_SEG_PC_LATCH;
    const int format = latched ? part->value[9] : 0;
    parts_direction(out, PART_PCL, PART_INPUT);
    parts_direction(out, PART_PCH, PART_INPUT);
    parts_put(out, PART_WIRE,
        "拨码 K0～K7 分别接 8255 PC0～PC7，PC 全口输入。\n");
    if (latched) {
        int pulse = part->value[3];
        out->seg_latch_irq = pulse ? out->wire.kk2_irq : out->wire.kk1_irq;
        parts_put(out, PART_DATA,
            "PART_SEG_PC_VALUE DB 0%02XH ; 中断入口更新的八位锁存值\n", part->value[5]);
        parts_put(out, PART_INIT, "    MOV PART_SEG_PC_VALUE,0%02XH\n", part->value[5]);
        parts_put(out, PART_WIRE,
            "PC 脉冲锁存：KK%d+ → 系统 MIR%d，按下时读取开关，按%s显示。"
            "初始值 %d，拨动开关后要等下一次脉冲才更新。\n",
            pulse + 1, out->seg_latch_irq, formats[format], part->value[5]);
        emit_load_value(out, "PART_SEG_PC_VALUE", 1);
    } else {
        parts_put(out, PART_WIRE,
            "PC 原始段码实时显示：拨码直接控制 X%d 的 a～g、DP；K0 对应 a，K7 对应 DP。\n", start + 1);
        parts_put(out, PART_PROC,
            "    ; 每次刷新前读 C 口。每一位直接作为相应的段选信号。\n"
            "    MOV DX,PPI_PC\n"
            "    IN AL,DX\n");
    }
    if (format)
        emit_numeric_region(out, start, width, format == 1 ? 10 : 16, part->value[2]);
    else
        parts_put(out, PART_PROC,
            "    ; AL 是原始段码，可直接写入显示缓冲。\n"
            "    MOV DIGITS+%d,AL\n", start);
}

static void emit_segment(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *part = &profile->item[PART_SEG];
    const int mode = part->mode;
    const int *value = part->value;
    const int start = mode == SEG_WALK ? 0 : value[0] - 1;
    const int split = mode == 5;
    const int motion_extended = mode == PART_SEG_RING || mode == PART_SEG_BOUNCE;
    const int motion = motion_extended || (mode >= SEG_MOVE_SOFT && mode <= SEG_MOVE_EVENTS);
    const int mmss = mode == 4 || (split && value[9] == 0);
    const int pc_input = mode == PART_SEG_PC_RAW || mode == PART_SEG_PC_LATCH;
    const int pc_format = mode == PART_SEG_PC_LATCH ? value[9] : 0;
    static const int pc_width[3] = {1, 3, 2};
    const int width = mode == SEG_WALK ? 6 :
        (mode == 4 || mode == SEG_CUSTOM_MMSS) ? 4 :
        mode == PART_SEG_ADC_VOLTAGE ? 3 :
        pc_input ? pc_width[pc_format] : split ? value[7] : value[1];
    const int right_width = split ? value[8] : 0;
    const int left_byte = (mode == 2 || mode == 3) && value[6] == 1;
    const char *left = part->text[0][0] ? part->text[0] : "PART_SEG_VALUE";
    const char *right = part->text[1][0] ? part->text[1] :
        (profile->item[PART_ADC].mode ? "PART_ADC_VALUE" : "PART_SEG_RIGHT");
    int count;
    if (!mode) return;
    if (mode == PART_SEG_ADC_VOLTAGE && !profile->item[PART_ADC].mode) {
        out->error = "ADC 电压显示需要先选择一种 ADC 采样模式。";
        return;
    }
    if (start < 0 || width < 1 || start + width + right_width > 6 ||
        (mmss && width != 4)) {
        out->error = "数码管显示区必须在 X1～X6 内，MMSS 区占四位。";
        return;
    }
    if (mode == SEG_MASK && start < 4 &&
        ((out->cfg.mask & (1u << M_KEY)) || profile->item[PART_KEY].mode)) {
        out->error = "PC0～PC3 已连接矩阵键盘，逐位遮显可改选 X5、X6 或取消键盘。";
        return;
    }
    if (out->init_adc == PART_ADC_QUERY_PC4 &&
        (pc_input || (mode == SEG_MASK && start <= 4 && start + width > 4))) {
        out->error = "ADC EOC 已接到 PC4，请释放数码管拨码输入的 PC4 或改用其他 ADC 采样方式。";
        return;
    }
    if (pc_input && ((out->cfg.mask & (1u << M_KEY)) ||
        profile->item[PART_KEY].mode || parts_keys_active(profile) || profile->item[PART_PIT].mode == 5)) {
        out->error = "PC 原始段码或锁存需要占用 PC0～PC7。请取消使用 PC0～PC3 的矩阵键盘及键控倒计时。";
        return;
    }
    if ((mode == SEG_MOVE_EVENTS || (motion_extended && value[3] == SEG_MOTION_EVENTS)) &&
        !out->preset_pit_events && !parts_pit_events_available(profile)) {
        out->error = "复用 8254 事件时，请先设置 8254 模式并选择查询 OUT 或接 MIR。";
        return;
    }
    parts_use(out, M_SEG);
    parts_direction(out, PART_PA, PART_OUTPUT);
    parts_direction(out, PART_PB, PART_OUTPUT);
    parts_put(out, PART_WIRE, "数码管模式使用 PA0～PA5 位选、PB0～PB7 段选，显示区 X%d～X%d。\n",
              start + 1, start + width + right_width);
    parts_put(out, PART_MAIN, "    CALL PART_SEG_RENDER\n    CALL SEG_REFRESH\n");
    parts_put(out, PART_PROC,
        "; 按当前模式把段码写进 DIGITS。返回后由 MAIN 调用 SEG_REFRESH 把缓冲送到数码管。\n"
        "; 保持通用寄存器，标志位随所选显示模式改变。\n"
        "PART_SEG_RENDER:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "    PUSH SI\n"
        "    PUSH DI\n"
        "    PUSH BP\n");
    if (mode >= SEG_CUSTOM_FIRST_MODE && mode <= SEG_CUSTOM_LAST_MODE) {
        emit_segment_custom_play(out, profile, start, width);
    } else if (mode == PART_SEG_ADC_VOLTAGE) {
        emit_segment_voltage(out, start, value[5]);
    } else if (pc_input) {
        emit_segment_pc_value(out, part, start, width);
    } else if (mode == SEG_CUSTOM_MMSS) {
        emit_segment_custom_mmss(out, part, start);
    } else if (mode == SEG_WALK) {
        emit_segment_walk(out, value[5]);
    } else if (mode == SEG_MASK || motion) {
        char default_fixed[7];
        const char *text = part->text[0];
        if (!*text && mode == SEG_MASK) {
            memcpy(default_fixed, "123456", (size_t)width);
            default_fixed[width] = 0;
            text = default_fixed;
        } else if (!*text) {
            memcpy(default_fixed, "123", (size_t)(width < 3 ? width : 3));
            default_fixed[width < 3 ? width : 3] = 0;
            text = default_fixed;
        }
        count = emit_segment_text(out, text, width, mode == SEG_MASK ? -1 : 2);
        if (!count) return;
        if (mode == SEG_MASK) emit_segment_mask(out, start, width);
        else emit_segment_motion(out, part, start, width, count);
    } else if (mode == 1 || mode == 6) {
        char default_fixed[7];
        const char *text = part->text[0];
        if (!*text && mode == 1) {
            memcpy(default_fixed, "123456", (size_t)width);
            default_fixed[width] = 0;
            text = default_fixed;
        } else if (!*text) text = "123456 ABCDEF";
        count = emit_segment_text(out, text, width, mode == 1 ? -1 : value[3]);
        if (!count) return;
        if (mode == 6) {
            parts_put(out, PART_DATA, "PART_SEG_OFFSET DB 0\n");
            parts_put(out, PART_INIT, "    MOV PART_SEG_OFFSET,0\n");
            parts_schedule(out, parts_counts_ms(value[4]), "PART_SEG_SCROLL_TICK");
        }
        parts_put(out, PART_PROC, "    XOR BX,BX\n");
        if (mode == 6)
            parts_put(out, PART_PROC,
                "    MOV BL,PART_SEG_OFFSET  ; BX 从滚动窗口的当前起点开始。\n");
        parts_put(out, PART_PROC,
            "    ; SI 指向已编码的内容表，BX 为表内下标，DI 指向显示区第一格，CX 为需要复制的位数。\n"
            "    LEA SI,PART_SEG_CONTENT\n"
            "    LEA DI,DIGITS+%d\n"
            "    MOV CX,%d\n"
            "PART_SEG_COPY_NEXT:\n"
            "    MOV AL,[BX+SI]\n"
            "    MOV [DI],AL\n"
            "    INC DI\n"
            "    INC BX\n"
            "    CMP BX,%d\n"
            "    JB PART_SEG_COPY_MORE\n"
            "    XOR BX,BX\n"
            "PART_SEG_COPY_MORE:\n"
            "    LOOP PART_SEG_COPY_NEXT\n", start, width, count);
    } else {
        const char *left_count = mode == 4 ? NULL : parts_led_count_name(left);
        if ((part->text[0][0] && !parts_name_ok(left)) ||
            (split && part->text[1][0] && !parts_name_ok(right))) {
            out->error = "数码管数据来源请填写 DATA 中的变量名，或留空使用内置变量。";
            return;
        }
        if (!part->text[0][0]) {
            const int initial = mmss && value[5] > 5999 ? 5999 : value[5];
            if (left_byte && initial > 255) {
                out->error = "数码管选择 8 位字节来源时，数值初值最大为 255。";
                return;
            }
            parts_put(out, PART_DATA, "PART_SEG_VALUE %s %d\n", left_byte ? "DB" : "DW", initial);
            parts_put(out, PART_INIT, "    MOV PART_SEG_VALUE,%d\n", initial);
        }
        if (split && !part->text[1][0] && !profile->item[PART_ADC].mode) {
            parts_put(out, PART_DATA, "PART_SEG_RIGHT DB 0\n");
            parts_put(out, PART_INIT, "    MOV PART_SEG_RIGHT,0\n");
        }
        emit_load_value(out, left_count ? left_count : left, left_byte || left_count);
        if (mmss) {
            parts_put(out, PART_PROC,
                "; 分秒：AX 的总秒数限定为 0～5999，分、秒各写两位。\n"
                "    CMP AX,5999\n"
                "    JBE PART_SEG_SECONDS_OK\n"
                "    MOV AX,5999\n"
                "PART_SEG_SECONDS_OK:\n"
                "    XOR DX,DX\n"
                "    MOV BX,60\n"
                "    DIV BX\n"
                "    PUSH DX\n");
            emit_numeric_region(out, start, 2, 10, value[2]);
            parts_put(out, PART_PROC, "    POP AX\n");
            emit_numeric_region(out, start + 2, 2, 10, 0);
        } else {
            emit_numeric_region(out, start, width,
                mode == 2 || (split && value[9] == 2) ? 16 : 10, value[2]);
        }
        if (split) {
            const char *right_count = parts_led_count_name(right);
            emit_load_value(out, right_count ? right_count : right, 1);
            emit_numeric_region(out, start + width, right_width, 16, value[2]);
        }
    }
    parts_put(out, PART_PROC,
        "PART_SEG_RENDER_DONE:\n"
        "    POP BP\n"
        "    POP DI\n"
        "    POP SI\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n");
    if (mode == 6) {
        parts_put(out, PART_PROC,
            "; 调度器触发时把滚动窗口的起点后移一格，到达内容表末尾后回到表头。\n"
            "PART_SEG_SCROLL_TICK:\n"
            "    INC PART_SEG_OFFSET\n"
            "    CMP PART_SEG_OFFSET,%d\n"
            "    JB PART_SEG_SCROLL_DONE\n"
            "    MOV PART_SEG_OFFSET,0\n"
            "PART_SEG_SCROLL_DONE:\n"
            "    RET\n", count);
    }
    if ((mode >= 2 && mode <= 5) || mode == SEG_CUSTOM_MMSS ||
        mode == PART_SEG_ADC_VOLTAGE || pc_format)
        parts_emit_segment_number(out);
    if (mode == PART_SEG_PC_LATCH)
        parts_put(out, PART_PROC,
            "; IRQ 到达时锁存实际 PC 输入，只更新一个字节，主循环继续扫描显示。\n"
            "PART_SEG_CAPTURE_PC:\n"
            "    PUSH AX\n"
            "    PUSH DX\n"
            "    MOV DX,PPI_PC\n"
            "    IN AL,DX\n"
            "    MOV PART_SEG_PC_VALUE,AL\n"
            "    POP DX\n"
            "    POP AX\n"
            "    RET\n");
}

static int parse_key_callbacks(const char *text, char names[][PART_TEXT_CAP], int slots)
{
    const char *start, *end;
    int index;
    size_t length;
    for (index = 0; index < slots; ++index) {
        while (*text == ' ' || *text == '\t') ++text;
        start = text;
        while (*text && *text != '|') ++text;
        end = text;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) --end;
        length = (size_t)(end - start);
        if (length >= PART_TEXT_CAP) return 0;
        memcpy(names[index], start, length);
        names[index][length] = 0;
        if (length && !parts_name_ok(names[index])) return 0;
        if (*text && index + 1 == slots) return 0;
        if (*text) ++text;
    }
    return 1;
}

static void emit_key_actions(PartOutput *out, const PartChoice *part, char names[3][PART_TEXT_CAP])
{
    static const char key_name[] = "ABC";
    int index, action;
    parts_put(out, PART_PROC, "    MOV AL,PART_KEY_EVENT\n");
    for (index = 0; index < 3; ++index) {
        action = part->value[3 + index];
        if (!names[index][0] && !action) continue;
        parts_put(out, PART_PROC,
            "    CMP AL,0%XH\n"
            "    JNE PART_KEY_NEXT_%c\n", 10 + index, key_name[index]);
        if (names[index][0])
            parts_put(out, PART_PROC, "    CALL %s\n", names[index]);
        else if (action == 1)
            parts_put(out, PART_PROC, "    INC PART_KEY_VALUE\n");
        else if (action == 2)
            parts_put(out, PART_PROC, "    DEC PART_KEY_VALUE\n");
        else if (action == 3)
            parts_put(out, PART_PROC, "    MOV PART_KEY_VALUE,0\n");
        else if (action == 4)
            parts_put(out, PART_PROC, "    XOR PART_KEY_VALUE,1\n");
        parts_put(out, PART_PROC,
            "    JMP PART_KEY_RETURN\n"
            "PART_KEY_NEXT_%c:\n", key_name[index]);
    }
}

static void emit_key_commands(PartOutput *out, char names[][PART_TEXT_CAP], int mapped)
{
    static const char keys[] = "ABCDEF";
    static const char *const examples[] = {
        "启动计时", "暂停或继续", "清屏", "请求一次 ADC 采样", "切换显示内容", "停止当前任务"
    };
    int index;
    parts_put(out, PART_MAIN,
        "    ; 手写 A～F 分派时，把下面的示例复制到 MAIN 手写区再按题意补全。\n"
        "    ; MOV AL,PART_KEY_EVENT ; 使用本轮已消抖的键码。\n"
        "    ; CMP AL,0FFH\n"
        "    ; JE KEY_MAIN_IDLE\n");
    if (mapped)
        parts_put(out, PART_MAIN,
            "    ; CMP PART_KEY_SKIP_DEFAULT,0 ; 被按键映射替换的键跳过手写分派。\n"
            "    ; JNE KEY_MAIN_IDLE\n");
    parts_put(out, PART_MAIN,
        "    ; CALL KEY_HANDLE_COMMAND\n"
        "    ; JC KEY_MAIN_IDLE ; A～F 已处理。\n"
        "    ; 在此处理 AL 中的 0～9。\n"
        "    ; KEY_MAIN_IDLE: ; 在此继续本轮任务。\n");
    parts_put(out, PART_PROC,
        "; AL 输入已消抖的键码。A～F 进入对应分支并返回 CF=1，其他键保留 AL 并返回 CF=0。\n"
        "; 在 MAIN 调用 KEY_HANDLE_COMMAND，紧接着用 JC 判断。\n"
        "KEY_HANDLE_COMMAND:\n");
    for (index = 0; index < 6; ++index)
        parts_put(out, PART_PROC, "    CMP AL,0%XH\n    JE KEY_COMMAND_%c\n", 10 + index, keys[index]);
    parts_put(out, PART_PROC, "    CLC\n    RET\n");
    for (index = 0; index < 6; ++index) {
        parts_put(out, PART_PROC, "\nKEY_COMMAND_%c:\n", keys[index]);
        if (names[index][0])
            parts_put(out, PART_PROC, "    CALL %s\n", names[index]);
        else
            parts_put(out, PART_PROC, "    ; 可在这里填写 %c 键动作，例如%s。\n", keys[index], examples[index]);
        parts_put(out, PART_PROC, "    STC\n    RET\n");
    }
    parts_put(out, PART_WIRE,
        "手写 A～F 分派时，在 MAIN 用 MOV AL,PART_KEY_EVENT 取已消抖的键码，再 CALL KEY_HANDLE_COMMAND。\n"
        "CF=1 表示 A～F 已分派，CF=0 时可自行处理键码。入口不会重复扫描键盘。\n");
}

#include "part_keymap.inc"
#include "part_key_decimal.inc"

static void emit_key(PartOutput *out, const PartChoice *part,
                     const PartsProfile *profile, int mapped)
{
    const int mode = part->mode;
    const int timed = mapped ? key_map_timed(part, profile) : mode == 3 || mode == 4;
    const int initial_ticks = (part->value[1] + 9) / 10;
    const int repeat_ticks = (part->value[2] + 9) / 10;
    const int manual_commands = mode == KEY_COMMANDS;
    const int decimal_input = mode == PART_KEY_NUMBER;
    char names[6][PART_TEXT_CAP];
    if (!mode) return;
    if (!decimal_input &&
        !parse_key_callbacks(part->text[manual_commands], names, manual_commands ? 6 : 3)) {
        out->error = manual_commands ?
            "A～F 分派请按 A|B|C|D|E|F 的顺序填写过程名。空项可留空，例如 START||CLEAR|||STOP。" :
            "A/B/C 自定义调用请用竖线分隔过程名，例如 ACTION_A||ACTION_C。";
        return;
    }
    parts_use(out, M_KEY);
    parts_direction(out, PART_PA, PART_OUTPUT);
    parts_direction(out, PART_PB, PART_OUTPUT);
    parts_direction(out, PART_PCL, PART_INPUT);
    parts_put(out, PART_WIRE, "矩阵键盘 PA0～PA3 接 X1～X4，PC0～PC3 接 Y1～Y4，连续 %d 帧消抖。\n",
              part->value[0]);
    parts_put(out, PART_DATA,
        "; PART_KEY_EVENT 为本轮键码，0FFH 表示无事件。\n"
        "PART_KEY_EVENT DB 0FFH\n"
        "PART_KEY_VALUE DB 0\n"
        "PART_KEY_RAW DB 0FFH\n"
        "PART_KEY_STABLE DB 0FFH\n"
        "PART_KEY_FRAMES DB 0\n");
    if (mapped) emit_key_map_tables(out, part, profile, timed);
    parts_put(out, PART_INIT,
        "    MOV PART_KEY_EVENT,0FFH\n"
        "    MOV PART_KEY_VALUE,0\n"
        "    MOV PART_KEY_RAW,0FFH\n"
        "    MOV PART_KEY_STABLE,0FFH\n"
        "    MOV PART_KEY_FRAMES,0\n");
    if (decimal_input) emit_key_decimal(out, part->value[8]);
    if (timed) {
        parts_put(out, PART_DATA,
            "PART_KEY_HOLD DW 0\n"
            "PART_KEY_PENDING DB 0FFH\n");
        parts_put(out, PART_INIT,
            "    MOV PART_KEY_HOLD,0\n"
            "    MOV PART_KEY_PENDING,0FFH\n");
        parts_schedule(out, parts_counts_ms(10), "PART_KEY_TICK");
    }
    parts_put(out, PART_MAIN, "    CALL PART_KEY_SERVICE\n");
    parts_put(out, PART_PROC,
        "; 每轮扫描并消抖，把新事件交给 PART_KEY_EVENT。键码是 00H～0FH，FFH 表示本轮无事件。\n"
        "PART_KEY_SERVICE:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH DX\n"
        "    MOV PART_KEY_EVENT,0FFH\n");
    if (decimal_input) parts_put(out, PART_PROC, "    MOV PART_KEY_INPUT_NEW,0\n");
    parts_put(out, PART_PROC,
        "    CALL KEY_SCAN_MATRIX\n"
        "    MOV BL,AL\n"
        "    MOV AL,0FFH  ; 扫描结束后将 PA 恢复为全高，关闭位选。\n"
        "    CALL PPI_WRITE_PA\n"
        "    MOV AL,BL\n"
        "    CMP AL,0FEH  ; FEH 表示同时检测到多个键，重新开始消抖。\n"
        "    JNE PART_KEY_SINGLE\n"
        "    MOV PART_KEY_RAW,AL\n"
        "    MOV PART_KEY_FRAMES,0\n"
        "    JMP PART_KEY_HANDOFF\n"
        "PART_KEY_SINGLE:\n"
        "    ; 原始键码变化时重置连续帧数，之后每次扫描相同键码就累计一帧。\n"
        "    CMP AL,PART_KEY_RAW\n"
        "    JE PART_KEY_SAME\n"
        "    MOV PART_KEY_RAW,AL\n"
        "    MOV PART_KEY_FRAMES,0\n"
        "PART_KEY_SAME:\n"
        "    CMP PART_KEY_FRAMES,%d\n"
        "    JAE PART_KEY_VERIFY\n"
        "    INC PART_KEY_FRAMES\n"
        "PART_KEY_VERIFY:\n"
        "    CMP PART_KEY_FRAMES,%d\n"
        "    JB PART_KEY_HANDOFF\n"
        "    ; 消抖通过后只处理稳定状态的变化。重新稳定松手后才接收新的按下。\n"
        "    CMP AL,PART_KEY_STABLE\n"
        "    JE PART_KEY_HANDOFF\n"
        "    CMP AL,0FFH\n"
        "    JE PART_KEY_RELEASE\n"
        "    CMP PART_KEY_STABLE,0FFH\n"
        "    JNE PART_KEY_HANDOFF\n"
        "    MOV PART_KEY_STABLE,AL\n",
        part->value[0], part->value[0]);
    if (mapped) {
        emit_key_map_press(out, timed);
    } else {
        if (timed) parts_put(out, PART_PROC, "    MOV PART_KEY_HOLD,%d\n", initial_ticks);
        if (mode == 1 || mode == 4 || mode == KEY_SHIFT || mode == KEY_BOUNCE || manual_commands || decimal_input)
            parts_put(out, PART_PROC, "    MOV PART_KEY_EVENT,AL\n");
    }
    parts_put(out, PART_PROC,
        "    JMP PART_KEY_HANDOFF\n"
        "PART_KEY_RELEASE:\n"
        "    ; FFH 已连续达到消抖要求，这次结束上一键的稳定按下状态。\n");
    if (mapped) {
        emit_key_map_release(out, timed);
    } else {
        if (mode == 2)
            parts_put(out, PART_PROC, "    MOV AL,PART_KEY_STABLE\n    MOV PART_KEY_EVENT,AL\n");
        if (timed) parts_put(out, PART_PROC, "    MOV PART_KEY_HOLD,0\n");
    }
    parts_put(out, PART_PROC, "    MOV PART_KEY_STABLE,0FFH\nPART_KEY_HANDOFF:\n");
    if (timed) {
        parts_put(out, PART_PROC,
            "    CMP PART_KEY_EVENT,0FFH\n"
            "    JNE PART_KEY_ACTIONS\n"
            "    MOV AL,PART_KEY_PENDING\n");
        if (mapped)
            parts_put(out, PART_PROC,
                "    CMP AL,PART_KEY_RAW\n"
                "    JNE PART_KEY_ACTIONS\n");
        parts_put(out, PART_PROC,
            "    MOV PART_KEY_EVENT,AL\n"
            "    MOV PART_KEY_PENDING,0FFH\n");
    }
    parts_put(out, PART_PROC, "PART_KEY_ACTIONS:\n");
    if (mapped) emit_key_map_handoff(out);
    if (decimal_input)
        parts_put(out, PART_PROC, "    MOV AL,PART_KEY_EVENT\n    CALL PART_KEY_INPUT_HANDLE\n");
    else if (!manual_commands)
        emit_key_actions(out, part, names);
    parts_put(out, PART_PROC,
        "PART_KEY_RETURN:\n"
        "    POP DX\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n");
    if (manual_commands) emit_key_commands(out, names, mapped);
    if (timed) {
        parts_put(out, PART_PROC,
            "; 调度器每 10 ms 更新一次，前台继续扫描，不阻塞显示。\n"
            "PART_KEY_TICK:\n"
            "    PUSH AX\n"
            "    CMP PART_KEY_HOLD,0\n"
            "    JE PART_KEY_TICK_END\n"
            "    MOV AL,PART_KEY_STABLE\n"
            "    CMP AL,PART_KEY_RAW\n"
            "    JNE PART_KEY_TICK_END\n"
            "    DEC PART_KEY_HOLD\n"
            "    JNZ PART_KEY_TICK_END\n"
            "    MOV PART_KEY_PENDING,AL\n");
        if (mapped) emit_key_map_repeat(out);
        else if (mode == 4) parts_put(out, PART_PROC, "    MOV PART_KEY_HOLD,%d\n", repeat_ticks);
        parts_put(out, PART_PROC, "PART_KEY_TICK_END:\n    POP AX\n    RET\n");
    }
}

static void emit_keyboard_display(PartOutput *out, const PartChoice *part,
                                  const PartsProfile *profile, int mapped)
{
    parts_use(out, M_SEG);
    if (!mapped) parts_put(out, PART_MAIN, "    CALL PART_KEY_DISPLAY\n    CALL SEG_REFRESH\n");
    parts_put(out, PART_PROC,
        "; 读取已消抖的本轮键码，更新 DIGITS。没有新键时，MAIN 仍持续刷新原有显示。\n"
        "PART_KEY_DISPLAY:\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    PUSH CX\n"
        "    PUSH SI\n");
    if (mapped)
        parts_put(out, PART_PROC,
            "    CMP PART_KEY_SKIP_DEFAULT,0\n"
            "    JE PART_KEY_DISPLAY_CHECK\n"
            "    JMP PART_KEY_DISPLAY_DONE\n"
            "PART_KEY_DISPLAY_CHECK:\n");
    parts_put(out, PART_PROC,
        "    MOV AL,PART_KEY_EVENT\n"
        "    CMP AL,0FFH\n"
        "    JNE PART_KEY_DISPLAY_HAVE_KEY\n"
        "    JMP PART_KEY_DISPLAY_DONE\n"
        "PART_KEY_DISPLAY_HAVE_KEY:\n");
    if (part->mode == KEY_SHIFT) {
        parts_put(out, PART_PROC,
            "    ; 从左向右复制后面一格的段码，将原 X2～X6 挪到 X1～X5，再把新键写入 X6。\n"
            "    LEA SI,DIGITS\n"
            "    MOV CX,5\n"
            "PART_KEY_DISPLAY_SHIFT_NEXT:\n"
            "    MOV AL,[SI+1]\n"
            "    MOV [SI],AL\n"
            "    INC SI\n"
            "    LOOP PART_KEY_DISPLAY_SHIFT_NEXT\n"
            "    MOV AL,PART_KEY_EVENT\n"
            "    CALL SEG_ENCODE\n"
            "    MOV DIGITS+5,AL  ; DIGITS[5] 对应最右侧 X6。\n");
        parts_put(out, PART_WIRE, "键入显示：每次新键将旧六位左移一码，最新键写入 X6；F 也显示。\n");
    } else {
        parts_put(out, PART_DATA, "PART_KEY_SEG_POS DB 5\nPART_KEY_SEG_DIR DB 0\n");
        parts_put(out, PART_INIT, "    MOV PART_KEY_SEG_POS,5\n    MOV PART_KEY_SEG_DIR,0\n");
        parts_put(out, PART_PROC,
            "    CMP AL,0FH\n"
            "    JNE PART_KEY_BOUNCE_DRAW\n");
        if (part->value[7] == 0) {
            parts_put(out, PART_PROC,
                "    ; F 键先清缓冲和实际位选，再以 INT 3 返回实验箱调试环境。\n"
                "    CALL SEG_CLEAR\n"
                "    CALL SEG_BLANK\n"
                "    INT 3\n");
        } else {
            parts_put(out, PART_PROC,
                "    ; F 键调用 DOS 的 4CH 退出功能，AL=00H 为退出码。\n"
                "    MOV AX,4C00H\n    INT 21H\n");
        }
        parts_put(out, PART_PROC,
            "PART_KEY_BOUNCE_STOP:\n"
            "    JMP PART_KEY_BOUNCE_STOP\n"
            "PART_KEY_BOUNCE_DRAW:\n"
            "    ; 清空原来的数字，在 PART_KEY_SEG_POS 指定的位置写入当前键码。\n"
            "    CALL SEG_CLEAR\n"
            "    CALL SEG_ENCODE\n"
            "    XOR BX,BX\n"
            "    MOV BL,PART_KEY_SEG_POS\n"
            "    MOV DIGITS[BX],AL\n"
            "    ; 此处为下一次按键准备位置。方向 0 朝 X1，方向 1 朝 X6。\n"
            "    CMP PART_KEY_SEG_DIR,0\n"
            "    JNE PART_KEY_BOUNCE_RIGHT\n"
            "    CMP PART_KEY_SEG_POS,0\n"
            "    JE PART_KEY_BOUNCE_LEFT_END\n"
            "    DEC PART_KEY_SEG_POS\n"
            "    JMP PART_KEY_DISPLAY_DONE\n"
            "PART_KEY_BOUNCE_LEFT_END:\n"
            "    MOV PART_KEY_SEG_DIR,1  ; 到达 X1，切换为向右。\n");
        if (!part->value[6]) parts_put(out, PART_PROC, "    INC PART_KEY_SEG_POS\n");
        else parts_put(out, PART_PROC, "    ; 保持端点下标，下一键仍显示在 X1。\n");
        parts_put(out, PART_PROC,
            "    JMP PART_KEY_DISPLAY_DONE\n"
            "PART_KEY_BOUNCE_RIGHT:\n"
            "    CMP PART_KEY_SEG_POS,5\n"
            "    JE PART_KEY_BOUNCE_RIGHT_END\n"
            "    INC PART_KEY_SEG_POS\n"
            "    JMP PART_KEY_DISPLAY_DONE\n"
            "PART_KEY_BOUNCE_RIGHT_END:\n"
            "    MOV PART_KEY_SEG_DIR,0  ; 到达 X6，切换为向左。\n");
        if (!part->value[6]) parts_put(out, PART_PROC, "    DEC PART_KEY_SEG_POS\n");
        else parts_put(out, PART_PROC, "    ; 保持端点下标，下一键仍显示在 X6。\n");
        if (mapped && (profile->key[15].behavior == PKB_REPLACE ||
                       profile->key[15].behavior == PKB_IGNORE))
            parts_put(out, PART_WIRE,
                "往返显示：未改写的 0～E 键从 X6 开始往返，端点%s，F 按自定义设置处理。\n",
                part->value[6] ? "停两键" : "停一键");
        else
            parts_put(out, PART_WIRE,
                "往返显示：最新的 0～E 键从 X6 开始往返，端点%s，F 用 %s 退出。\n",
                part->value[6] ? "停两键" : "停一键", part->value[7] ? "DOS INT 21H/4CH" : "清屏后 INT 3");
    }
    parts_put(out, PART_PROC,
        "PART_KEY_DISPLAY_DONE:\n"
        "    POP SI\n"
        "    POP CX\n"
        "    POP BX\n"
        "    POP AX\n"
        "    RET\n");
}

void parts_display(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *key = &profile->item[PART_KEY];
    const int key_display = key->mode == KEY_SHIFT || key->mode == KEY_BOUNCE;
    const int mapped = parts_keys_active(profile);
    PartChoice defaults;
    if (key_display && profile->item[PART_SEG].mode) {
        out->error = "键盘显示模式已经使用六位显示缓冲。请把数码管模式设回原模板。";
        return;
    }
    if (mapped && !key->mode) {
        memset(&defaults, 0, sizeof(defaults));
        defaults.mode = 1;
        defaults.value[0] = part_specs_display[1].fields[0].initial;
        key = &defaults;
    }
    emit_key(out, key, profile, mapped);
    if (out->error) return;
    if (key_display) emit_keyboard_display(out, key, profile, mapped);
    else emit_segment(out, profile);
}

void parts_key_finish(PartOutput *out, const PartsProfile *profile)
{
    int mode = profile->item[PART_KEY].mode;
    if ((mode == KEY_SHIFT || mode == KEY_BOUNCE) && parts_keys_active(profile))
        parts_put(out, PART_MAIN, "    CALL PART_KEY_DISPLAY\n    CALL SEG_REFRESH\n");
}
