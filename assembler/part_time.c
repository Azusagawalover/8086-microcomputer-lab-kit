#include "parts.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define AT(n) (1u << (n))
#define PIT_TIME (AT(1) | AT(2) | AT(3))
#define PIT_ALL (PIT_TIME | AT(4))
#define PIT_PERIOD_LIST AT(6)
#define PIT_CHANNEL_LIST AT(7)
#define PIT_CHANNELS (PIT_ALL | AT(5) | PIT_PERIOD_LIST)
#define PIC_ALL (AT(1) | AT(2) | AT(3))
#define PIC_BODY (AT(2) | AT(3))
#define PIC_MASK_CONTROLS AT(6)

const PartSpec part_specs_time[2] = {
    {
        "8254 定时与计数",
        "原模板|方式 0 单次定时|方式 2 周期脉冲|方式 3 连续方波|外部脉冲计数|实验十·键盘录入分钟倒计时|方式 3 多档周期切换|多通道独立输出",
        M_PIT,
        {
            {"计数通道", "通道 0|通道 1|通道 2", 0, 2, 0, PIT_CHANNELS},
            {"CLK 来源", "默认时钟／计数时 KK1+|外部 CLK|KK1+|KK2+", 0, 3, 0, PIT_ALL | PIT_PERIOD_LIST},
            {"外部 CLK 频率 Hz", NULL, 1, 10000000, 18432, PIT_TIME | PIT_PERIOD_LIST},
            {"设定时间", NULL, 1, 10000000, 1000, PIT_TIME},
            {"计满脉冲数", NULL, 1, 65536, 4, AT(4)},
            {"OUT／计数读取", "仅输出波形|主循环查询 OUT|OUT 接 MIR6|OUT 接 MIR7|锁存当前计数到变量", 0, PART_PIT_OUT_LATCH, 1, PIT_ALL | PIT_PERIOD_LIST},
            {"完成／到末档后", "停止或保持末档|自动重装或循环", 0, 1, 0, AT(1) | AT(4) | PIT_PERIOD_LIST},
            {"时间单位", "毫秒|微秒", 0, 1, 0, PIT_TIME | PIT_PERIOD_LIST | PIT_CHANNEL_LIST},
            {"实验十计时中断", "MIR6|MIR7", 0, 1, 0, AT(5)},
            {"清屏键动作（默认 C）", "回到输入|INT 3 停止|INT 21H 退出", 0, 2, 2, AT(5)}
        },
        {"周期／通道表（通道,方式,周期,CLK,GATE[,READ]；CLK 可填 OUTn）", "切换来源（KK1、KK2、OUT、CALL）"},
        {PIT_PERIOD_LIST | PIT_CHANNEL_LIST, PIT_PERIOD_LIST}, {NULL, NULL}
    },
    {
        "8259 中断服务",
        "原模板|MAIN 取事件|自定义中断服务|IR6 抢占 IR7|实验三·双中断分区灯|实验三·双向流水灯|独立屏蔽与中断统计",
        M_PIC,
        {
            {"EOI", "沿用主界面设置|自动 03H|手动 01H", 0, 2, 0, AT(1) | AT(2) | PIC_MASK_CONTROLS},
            {"保存现场后 STI", "两路都关中断运行|仅 IR6|仅 IR7|IR6 与 IR7", 0, 3, 0, AT(2) | PIC_MASK_CONTROLS},
            {"MIR6 来源", "沿用接线|8254 OUT|ADC EOC|KK1+|KK2+", 0, 4, 0, PIC_ALL | PIC_MASK_CONTROLS},
            {"MIR7 来源", "沿用接线|8254 OUT|ADC EOC|KK1+|KK2+", 0, 4, 0, PIC_ALL | PIC_MASK_CONTROLS},
            {"中断演示延时次数", NULL, 0, 65535, 60000, AT(3) | AT(4) | AT(5)},
            {"MIR6 上电状态", "放行|屏蔽", 0, 1, 0, PIC_MASK_CONTROLS},
            {"MIR7 上电状态", "放行|屏蔽", 0, 1, 0, PIC_MASK_CONTROLS}
        },
        {"IR6 服务代码", "IR7 服务代码"},
        {PIC_BODY | PIC_MASK_CONTROLS, PIC_BODY | PIC_MASK_CONTROLS}, {"", ""}
    }
};

static unsigned long timer_counts(const PartChoice *timer, int frequency)
{
    double desired;
    if (timer->mode == 4) return (unsigned long)timer->value[4];
    desired = (double)frequency * timer->value[3] /
              (timer->value[7] ? 1000000.0 : 1000.0);
    if (desired < 0.5 || desired >= 65536.5) return 0;
    return (unsigned long)(desired + 0.5);
}

static void emit_reload(PartOutput *out, unsigned control, int offset,
                        unsigned long counts, int repeating)
{
    unsigned encoded = (unsigned)(counts & 0xFFFFUL);
    parts_put(out, PART_PROC,
        "; PART_PIT_RELOAD 设置所选通道并重新开始，保留 AX、DX、FLAGS。\n"
        "PART_PIT_RELOAD:\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CLI\n"
        "    ; · 控制字选通道、读写顺序和工作方式。\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    ; · 两个计数字节写入同一通道口，先低字节，再高字节。\n"
        "    MOV DX,PIT_BASE+0%02XH\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    ; · 以该方式的初始 OUT 电平为比较起点，避免把初始高电平算成上升沿。\n"
        "    MOV PART_PIT_LAST,0%02XH\n"
        "    MOV PART_PIT_RUNNING,1\n"
        "    POPF\n"
        "    POP DX\n"
        "    POP AX\n"
        "    RET\n",
        control, offset, encoded & 0xFFu, encoded >> 8, repeating ? 0x80u : 0u);
}

static void emit_status(PartOutput *out, int channel, int offset)
{
    unsigned command = 0xE0u | (2u << channel);
    parts_put(out, PART_PROC,
        "\n; PART_PIT_READ 读取所选通道状态字，AL 位 7 是 OUT，位 6 表示新初值尚未装入。\n"
        "PART_PIT_READ:\n"
        "    ; · 先向控制口发读回命令，再从该通道口读取锁存的状态。\n"
        "    PUSH DX\n"
        "    PUSHF\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+0%02XH\n"
        "    IN AL,DX\n"
        "    POPF\n"
        "    POP DX\n"
        "    RET\n",
        command, offset);
}

static void emit_pit_latched_count(PartOutput *out, unsigned channel, unsigned long initial,
                                  unsigned mode, int indexed)
{
    char suffix[2];
    suffix[0] = indexed ? (char)('0' + channel) : '\0';
    suffix[1] = '\0';
    parts_put(out, PART_DATA,
        "PART_PIT_COUNT%s DW 0%04lXH  ; 最近一次有效的 16 位计数，上电时暂存设定初值。\n",
        suffix, initial & 0xFFFFUL);
    parts_put(out, PART_MAIN, "    CALL PART_PIT_SNAPSHOT%s\n", suffix);
    parts_put(out, PART_PROC,
        "\n; PART_PIT_READ_COUNT%s 锁存通道 %u 的状态和计数，AX 返回原始计数。\n"
        "; CF=1 表示新初值尚未装入，AX 此时不可用；保留 BX、DX 和其余 FLAGS。\n"
        "PART_PIT_READ_COUNT%s:\n"
        "    PUSHF\n"
        "    PUSH BX\n"
        "    PUSH DX\n"
        "    CLI\n"
        "    ; · 同一条命令锁存状态和计数；关闭中断防止别的读写拆散这组 I/O。\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+0%02XH\n"
        "    ; · 先读状态，再从同一端口读低、高字节。哪怕初值未装入也读完这两个字节。\n"
        "    IN AL,DX\n"
        "    MOV BL,AL\n"
        "    IN AL,DX\n"
        "    MOV AH,AL\n"
        "    IN AL,DX\n"
        "    XCHG AL,AH\n"
        "    TEST BL,40H\n"
        "    POP DX\n"
        "    POP BX\n"
        "    JNZ PART_PIT_COUNT_NOT_READY%s\n"
        "    POPF\n"
        "    CLC\n"
        "    RET\n"
        "PART_PIT_COUNT_NOT_READY%s:\n"
        "    POPF\n"
        "    STC\n"
        "    RET\n"
        "\n; MAIN 每轮刷新快照。初值尚未装入时，变量保留上一次有效值。\n"
        "PART_PIT_SNAPSHOT%s:\n"
        "    PUSHF\n"
        "    PUSH AX\n"
        "    CALL PART_PIT_READ_COUNT%s\n"
        "    JC PART_PIT_SNAPSHOT_DONE%s\n"
        "    MOV PART_PIT_COUNT%s,AX\n"
        "PART_PIT_SNAPSHOT_DONE%s:\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n",
        suffix, channel, suffix, 0xC0u | (2u << channel), channel * 2u, suffix, suffix,
        suffix, suffix, suffix, suffix, suffix);
    parts_put(out, PART_WIRE,
        "通道 %u 锁存读数需要 IOR# → 8254 RD。MAIN 更新 PART_PIT_COUNT%s（DW）；"
        "也可 CALL PART_PIT_READ_COUNT%s，CF 为 0 时 AX 才有效。\n"
        "要显示此值，可在部件联动里给「每轮 MAIN」添加「数码管显示字」，变量填 PART_PIT_COUNT%s。\n"
        "写入初值 0000H 表示 65536；读回保留 0000H 原码，需结合当前状态解释。\n",
        channel, suffix, suffix, suffix);
    if (mode == 0)
        parts_put(out, PART_WIRE,
            "方式 0 第一次 CLK 用于装入初值；计满后 OUT 保持高，持续 CLK 可让内部计数回绕。"
            "要显示停在 0，可先取计数，再用 PART_PIT_READ%s 检查 OUT 是否已经为高。\n", suffix);
    else if (mode == 2)
        parts_put(out, PART_WIRE, "方式 2 每个周期会重装。读数是当时的递减计数，跨多个周期的脉冲数需另行累计。\n");
    else
        parts_put(out, PART_WIRE, "方式 3 按半周期的内部规则递减，读数需结合方波相位，不能直接当作整周期剩余的 CLK 数。\n");
}

static void emit_pit_poll(PartOutput *out, int route, int repeating, int reload)
{
    parts_put(out, PART_MAIN, "    CALL PART_PIT_POLL\n");
    parts_put(out, PART_PROC,
        "\n; PART_PIT_POLL 不阻塞。每轮写当前事件数，并把事件累加进 PART_PIT_TOTAL。\n"
        "PART_PIT_POLL:\n"
        "    PUSH AX\n"
        "    ; · 每轮先清零，没有新事件时保持为 0。\n"
        "    MOV PART_PIT_EVENTS,0\n");
    if (route != 0) {
        parts_put(out, PART_PROC,
            "    ; · 从对应的 MIR 事件计数取走本轮积累的中断。\n"
            "    CALL PIC_TAKE%d\n"
            "    OR AL,AL\n"
            "    JZ PART_PIT_POLL_DONE\n"
            "    CMP PART_PIT_RUNNING,0\n"
            "    JE PART_PIT_POLL_DONE\n", route);
        if (!repeating) {
            parts_put(out, PART_PROC,
                "    ; · 单次定时还要检查初值已装入且 OUT 已升高。\n"
                "    CALL PART_PIT_READ\n"
                "    TEST AL,40H\n"
                "    JNZ PART_PIT_POLL_DONE\n"
                "    TEST AL,80H\n"
                "    JZ PART_PIT_POLL_DONE\n"
                "    MOV AL,1\n");
        }
    } else {
        parts_put(out, PART_PROC,
            "    CMP PART_PIT_RUNNING,0\n"
            "    JE PART_PIT_POLL_DONE\n"
            "    CALL PART_PIT_READ\n"
            "    TEST AL,40H\n"
            "    JNZ PART_PIT_POLL_DONE\n"
            "    ; · 查询时只保留 OUT 位。电平变化才更新旧值，只有变高才计一次。\n"
            "    AND AL,80H\n"
            "    CMP AL,PART_PIT_LAST\n"
            "    JE PART_PIT_POLL_DONE\n"
            "    MOV PART_PIT_LAST,AL\n"
            "    OR AL,AL\n"
            "    JZ PART_PIT_POLL_DONE\n"
            "    MOV AL,1\n");
    }
    parts_put(out, PART_PROC,
        "    ; · AL 保存本轮事件数，清零 AH 后以 16 位加进累计值。\n"
        "    MOV PART_PIT_EVENTS,AL\n"
        "    XOR AH,AH\n"
        "    ADD PART_PIT_TOTAL,AX\n");
    if (!repeating) {
        if (reload) parts_put(out, PART_PROC, "    ; · 单次定时计满后，按配置重新装数并开始下一轮。\n    CALL PART_PIT_RELOAD\n");
        else parts_put(out, PART_PROC, "    ; · 单次定时计满后，标记停止，等待再次装数。\n    MOV PART_PIT_RUNNING,0\n");
    }
    parts_put(out, PART_PROC,
        "PART_PIT_POLL_DONE:\n"
        "    POP AX\n"
        "    RET\n");
}

static void emit_countdown(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *p = &profile->item[PART_PIT];
    int channel = p->value[0];
    int irq = 6 + p->value[8];
    int finish = p->value[9];
    int command_key[3], i;
    for (i = 0; i < 3; ++i) {
        command_key[i] = profile->countdown_key[i] ? profile->countdown_key[i] : 10 + i;
        if (command_key[i] < 10 || command_key[i] > 15) {
            out->error = "实验十的启动、暂停和清屏键须从 A～F 选择。";
            return;
        }
    }
    if (command_key[0] == command_key[1] || command_key[0] == command_key[2] ||
        command_key[1] == command_key[2]) {
        out->error = "实验十的启动、暂停和清屏需要使用三个不同的键。";
        return;
    }
    if (profile->item[PART_SEG].mode || profile->item[PART_KEY].mode) {
        out->error = "实验十分秒倒计时直接管理数码管和矩阵键盘，请将这两块恢复为原模板。";
        return;
    }
    if (parts_keys_active(profile)) {
        out->error = "实验十有独立的按键扫描。请在倒计时自定义窗口设置启停、暂停和清屏键。";
        return;
    }
    parts_claim_channel(out, channel);
    parts_use(out, M_KEY);
    parts_use(out, M_SEG);
    parts_direction(out, PART_PA, PART_OUTPUT);
    parts_direction(out, PART_PB, PART_OUTPUT);
    parts_direction(out, PART_PCL, PART_INPUT);
    parts_route(out, PART_ROUTE_PIT, irq);
    if (out->error) return;
    out->timer_profile = 1;
    parts_put(out, PART_DATA,
        "PART_PIT_RUNNING DB 0
"
        "PART_PIT_LAST DB 0
"
        "PART_W10_STATE DB 0   ; 0录入 1运行 2暂停 3闪亮 4闪灭 5已退出
"
        "PART_W10_MINUTES DB 0  ; 最近两位按键录入组成的分钟数
"
        "PART_W10_DIGITS DB 0   ; 已录入位数，最多两位
"
        "PART_W10_SECONDS DW 0 ; 剩余总秒数，每个秒拍减 1
"
        "PART_W10_TICKS DB 0   ; 本轮 MAIN 待处理的秒拍数
"
        "PART_W10_FLASH DB 0   ; 还需完成的亮灭轮数
");
    parts_put(out, PART_INIT, "    CALL PART_PIT_RELOAD
");
    emit_reload(out, 0x36u + (unsigned)channel * 0x40u, channel * 2, 18432UL, 1);
    parts_put(out, PART_MAIN, "    CALL PART_W10_SERVICE
");
    parts_put(out, PART_PROC,
        "
; 实验十：按键优先于本轮待处理的秒拍。所有扫描和闪烁都在 MAIN 完成。
"
        "PART_W10_SERVICE:
"
        "    PUSH AX
"
        "    PUSH BX
"
        "    PUSH CX
"
        "    PUSH DX
"
        "    ; · 暂存本轮积累的秒拍数，再处理当前按键。
"
        "    CALL PIC_TAKE%d
"
        "    MOV PART_W10_TICKS,AL
"
        "    CALL KEY_READ
"
        "    CALL PART_W10_KEY
"
        "    ; · 从内存重新取事件数，因为启停等按键可能已清掉本轮秒拍。
"
        "    XOR CH,CH
"
        "    MOV CL,PART_W10_TICKS
"
        "    JCXZ PART_W10_SHOW
"
        "PART_W10_APPLY:
"
        "    CALL PART_W10_TICK
"
        "    LOOP PART_W10_APPLY
"
        "PART_W10_SHOW:
"
        "    ; · 先更新显示缓冲，再扫描一帧，录入或暂停期间也持续刷新。
"
        "    CALL PART_W10_DRAW
"
        "    CALL SEG_REFRESH
"
        "    POP DX
"
        "    POP CX
"
        "    POP BX
"
        "    POP AX
"
        "    RET
", irq);
    parts_put(out, PART_PROC,
        "
; AL 为 KEY_READ 的键值。优先处理清屏键，数字键只在录入状态有效。
PART_W10_KEY:
"
        "    CMP PART_W10_STATE,5
"
        "    JE PART_W10_KEY_RETURN
"
        "    CMP AL,0%XH
"
        "    JNE PART_W10_NOT_C
"
        "    JMP PART_W10_CMD_C
"
        "PART_W10_NOT_C:
"
        "    CMP PART_W10_STATE,3
"
        "    JAE PART_W10_KEY_RETURN
"
        "    CMP AL,0%XH
"
        "    JE PART_W10_CMD_A
"
        "    CMP AL,0%XH
"
        "    JE PART_W10_CMD_B
"
        "    CMP AL,9
"
        "    JA PART_W10_KEY_RETURN
"
        "    CMP PART_W10_STATE,0
"
        "    JNE PART_W10_KEY_RETURN
"
        "    ; · 暂存新按的数字。旧分钟数除 10 后取余，得到原来的个位。
"
        "    MOV BL,AL
"
        "    MOV AL,PART_W10_MINUTES
"
        "    XOR AH,AH
"
        "    MOV DL,10
"
        "    DIV DL
"
        "    MOV AL,AH
"
        "    ; · 原个位乘 10 再加新数字，只保留最近输入的两位。
"
        "    MUL DL
"
        "    ADD AL,BL
"
        "    MOV PART_W10_MINUTES,AL
"
        "    CMP PART_W10_DIGITS,2
"
        "    JAE PART_W10_KEY_RETURN
"
        "    INC PART_W10_DIGITS
"
        "PART_W10_KEY_RETURN:
"
        "    RET
"
        "; 启动键在录入状态启动，其余可响应状态下取消并返回录入。
"
        "PART_W10_CMD_A:
"
        "    CMP PART_W10_STATE,0
"
        "    JE PART_W10_START
"
        "    JMP PART_W10_RESET
"
        "PART_W10_START:
"
        "    MOV AL,PART_W10_MINUTES
"
        "    OR AL,AL
"
        "    JZ PART_W10_KEY_RETURN
"
        "    ; · MUL BL 用 AL 乘 60，结果在 AX，作为倒计时的总秒数。
"
        "    MOV BL,60
"
        "    MUL BL
"
        "    MOV PART_W10_SECONDS,AX
"
        "    MOV PART_W10_STATE,1
"
        "    ; · 从下个秒拍开始减秒，丢弃本轮已积累的节拍。
"
        "    MOV PART_W10_TICKS,0
"
        "    RET
"
        "; 暂停与继续只影响运行和暂停两种状态。
"
        "PART_W10_CMD_B:
"
        "    CMP PART_W10_STATE,1
"
        "    JE PART_W10_TOGGLE_B
"
        "    CMP PART_W10_STATE,2
"
        "    JNE PART_W10_KEY_RETURN
"
        "PART_W10_TOGGLE_B:
"
        "    ; · 1 XOR 3 = 2，2 XOR 3 = 1，运行和暂停状态可以互换。
"
        "    XOR PART_W10_STATE,3
"
        "    MOV PART_W10_TICKS,0
"
        "    RET
"
        "; 清屏键先复位状态、清空缓冲和关闭显示，再按配置退出或返回。
"
        "PART_W10_CMD_C:
"
        "    CALL PART_W10_RESET
"
        "    CALL SEG_CLEAR
"
        "    CALL SEG_BLANK
", command_key[2], command_key[0], command_key[1]);
    if (finish) {
        parts_put(out, PART_PROC,
            "    MOV PART_W10_STATE,5
"
            "    CALL PIC_STOP
");
        if (finish == 1) parts_put(out, PART_PROC, "    INT 3
");
        else parts_put(out, PART_PROC, "    MOV AX,4C00H
    INT 21H
");
    }
    parts_put(out, PART_PROC,
        "    RET
"
        "; 恢复录入状态，并清掉分钟数、剩余时间和闪烁计数。
"
        "PART_W10_RESET:
"
        "    MOV PART_W10_STATE,0
"
        "    MOV PART_W10_MINUTES,0
"
        "    MOV PART_W10_DIGITS,0
"
        "    MOV PART_W10_SECONDS,0
"
        "    MOV PART_W10_TICKS,0
"
        "    MOV PART_W10_FLASH,0
"
        "    RET
"
        "
; 每次处理一个秒拍，运行时减秒，到零后在亮灭状态间交替。
PART_W10_TICK:
"
        "    CMP PART_W10_STATE,1
"
        "    JNE PART_W10_FLASH_STEP
"
        "    DEC PART_W10_SECONDS
"
        "    JNZ PART_W10_TICK_RETURN
"
        "    ; · 到零这一拍先显示 0000，随后再切换亮灭。
"
        "    MOV PART_W10_FLASH,3
"
        "    MOV PART_W10_STATE,3
"
        "    RET
"
        "PART_W10_FLASH_STEP:
"
        "    CMP PART_W10_STATE,3
"
        "    JNE PART_W10_FLASH_OFF
"
        "    MOV PART_W10_STATE,4
"
        "    RET
"
        "PART_W10_FLASH_OFF:
"
        "    CMP PART_W10_STATE,4
"
        "    JNE PART_W10_TICK_RETURN
"
        "    ; · 每完成一轮亮灭减一次，三轮结束后回到录入状态。
"
        "    DEC PART_W10_FLASH
"
        "    JZ PART_W10_RESET
"
        "    MOV PART_W10_STATE,3
"
        "PART_W10_TICK_RETURN:
"
        "    RET
"
        "
; 根据当前状态更新 DIGITS。闪灭及退出清空，录入时只显示已输入的位。
PART_W10_DRAW:
"
        "    CMP PART_W10_STATE,4
"
        "    JAE PART_W10_DRAW_BLANK
"
        "    CMP PART_W10_STATE,0
"
        "    JE PART_W10_DRAW_INPUT
"
        "    ; · 把剩余时间交给分秒转换过程，显示在左侧四位。
"
        "    MOV AX,PART_W10_SECONDS
"
        "    CALL SEG_SHOW_MMSS
"
        "    RET
"
        "PART_W10_DRAW_BLANK:
"
        "    CALL SEG_CLEAR
"
        "    RET
"
        "PART_W10_DRAW_INPUT:
"
        "    CALL SEG_CLEAR
"
        "    CMP PART_W10_DIGITS,0
"
        "    JE PART_W10_DRAW_RETURN
"
        "    MOV AL,PART_W10_MINUTES
"
        "    XOR AH,AH
"
        "    MOV DL,10
"
        "    DIV DL
"
        "    ; · 除 10 后 AL 是十位、AH 是个位。已输入两位时才写十位。
"
        "    CMP PART_W10_DIGITS,2
"
        "    JB PART_W10_DRAW_ONES
"
        "    CALL SEG_ENCODE
"
        "    MOV [DIGITS],AL
"
        "PART_W10_DRAW_ONES:
"
        "    MOV AL,AH
"
        "    CALL SEG_ENCODE
"
        "    MOV [DIGITS+1],AL
"
        "PART_W10_DRAW_RETURN:
"
        "    RET
");
    parts_put(out, PART_WIRE,
        "实验十：18.432 kHz -> CLK%d，GATE%d 保持高，OUT%d -> MIR%d。计数器方式 3，初值 4800H。
"
        "8255 PA0～PA5 接 X1～X6，PB0～PB7 接段线，PC0～PC3 接键盘 Y1～Y4。键盘列与 X1～X4 共用。
"
        "数字设置最近两位分钟数，非零时 %c 启动，运行或暂停时 %c 取消。%c 暂停或继续，%c %s。
"
        "到零后 MAIN 每秒切换亮灭，完成三次闪烁后清屏并恢复输入。闪烁时扫描和刷新持续运行。
",
        channel, channel, channel, irq,
        command_key[0] - 10 + 'A', command_key[0] - 10 + 'A',
        command_key[1] - 10 + 'A', command_key[2] - 10 + 'A',
        finish == 0 ? "清屏并恢复输入" : finish == 1 ? "清屏并用 INT 3 停止" : "清屏并用 INT 21H 退出");
}

static void emit_pit(PartOutput *out, const PartChoice *p)
{
    int channel, clock, frequency, route, repeating, observe, latch;
    const char *clock_name;
    unsigned control;
    unsigned long counts;
    if (!p->mode) return;
    channel = p->value[0];
    clock = p->value[1];
    frequency = clock == 0 ? 18432 : p->value[2];
    latch = p->value[5] == PART_PIT_OUT_LATCH;
    observe = latch ? 0 : p->value[5];
    route = observe >= 2 ? observe + 4 : 0;
    repeating = p->mode == 2 || p->mode == 3;
    if (!repeating && !observe && p->value[6]) {
        out->error = "8254 自动重装需要查询 OUT 或接入 MIR，主循环才能处理到时事件。";
        return;
    }
    if (p->mode != 4 && clock >= 2) {
        out->error = "8254 按时间生成初值需要已知 CLK 频率。使用 KK 脉冲时请选外部脉冲计数。";
        return;
    }
    counts = timer_counts(p, frequency);
    if (counts < (repeating ? 2UL : 1UL) || counts > 65536UL) {
        out->error = "8254 初值超出所选方式的范围。一次定时可用 1 到 65536，方式 2 和 3 可用 2 到 65536。";
        return;
    }
    parts_use(out, M_PIT);
    parts_claim_channel(out, channel);
    out->timer_profile = 1;
    parts_route(out, PART_ROUTE_PIT, route);
    if (out->error) return;
    control = ((unsigned)channel << 6) | (p->mode == 2 ? 0x34u : p->mode == 3 ? 0x36u : 0x30u);
    parts_put(out, PART_DATA,
        "PART_PIT_RUNNING DB 0\n"
        "PART_PIT_LAST DB 0\n"
        "PART_PIT_EVENTS DB 0  ; 该轮 MAIN 取到的到时或周期事件\n"
        "PART_PIT_TOTAL DW 0   ; 累计事件数，超过 FFFFH 回绕\n");
    parts_put(out, PART_INIT, "    CALL PART_PIT_RELOAD\n");
    emit_reload(out, control, channel * 2, counts, repeating);
    emit_status(out, channel, channel * 2);
    if (observe) emit_pit_poll(out, route, repeating, p->value[6]);
    if (latch) emit_pit_latched_count(out, (unsigned)channel, counts, repeating ? (unsigned)p->mode : 0u, 0);

    clock_name = (clock == 2 || (p->mode == 4 && clock == 0)) ? "KK1+" :
                 clock == 3 ? "KK2+" : clock == 1 ? "外部 CLK" : "系统 18.432 kHz";
    parts_put(out, PART_WIRE,
        "8254 通道 %d，%s -> CLK%d，GATE%d 保持高。控制字 %02XH，写入初值 %lu（低 %02XH，高 %02XH）。\n",
        channel, clock_name, channel, channel, control, counts,
        (unsigned)counts & 0xFFu, ((unsigned)counts >> 8) & 0xFFu);
    if (p->mode != 4)
        parts_put(out, PART_WIRE, "按设置的 CLK 频率换算，实际间隔 %.3f ms。\n",
                  (double)counts * 1000.0 / frequency);
    if (route)
        parts_put(out, PART_WIRE, "OUT%d -> 系统 MIR%d。MAIN 用 PART_PIT_EVENTS 取本轮事件。\n", channel, route);
    else if (observe) {
        parts_put(out, PART_WIRE, "通过 RD 读回 OUT%d 状态，采集低到高的变化。\n", channel);
        if (p->mode == 2)
            parts_put(out, PART_WIRE, "方式 2 的低脉冲宽度只有一个 CLK。快速脉冲请用 MIR 中断计数。\n");
    } else
        parts_put(out, PART_WIRE, "从 OUT%d 观察输出。需要读状态时接 RD，再调用 PART_PIT_READ。\n", channel);
}

static int route_used(const PartOutput *out, int mir)
{
    const WireConfig *r = &out->wire;
    if (out->reserved_mir & (1u << (mir - 6))) return 1;
    return r->pit_irq == mir || r->adc_irq == mir || r->kk1_irq == mir || r->kk2_irq == mir;
}

static int token_equals(const char *start, const char *end, const char *expected)
{
    while (start < end && *expected) {
        if (toupper((unsigned char)*start++) != *expected++) return 0;
    }
    return start == end && !*expected;
}

static int forbidden_token(const char *start, const char *end)
{
    static const char *const tokens[] = {
        "IRET", "IRETD", "RETF", "END", "SEGMENT", "ENDS", "PROC", "ENDP",
        "INCLUDE", "INCLUDELIB", "ORG", ".MODEL", ".CODE", ".DATA", ".STACK"
    };
    unsigned i;
    for (i = 0; i < sizeof(tokens) / sizeof(tokens[0]); ++i)
        if (token_equals(start, end, tokens[i])) return 1;
    return 0;
}

static int body_line_ok(const char *text, const char *end)
{
    const char *first, *last;
    int token;
    for (token = 0; token < 2; ++token) {
        while (text < end && isspace((unsigned char)*text)) ++text;
        first = text;
        while (text < end && (isalnum((unsigned char)*text) || *text == '_' || *text == '.')) ++text;
        last = text;
        while (text < end && isspace((unsigned char)*text)) ++text;
        if (last == first) break;
        if (text < end && *text == ':') {
            ++text;
            continue;
        }
        if (forbidden_token(first, last)) return 0;
    }
    return 1;
}

static int fill_irq_body(char *dest, const char *source, int irq, int delay, int count_first)
{
    const char *p, *line = source, *end;
    size_t copied = 0;
    int useful = 0;
    int quote = 0, comment = 0;
    if (count_first) copied = (size_t)sprintf(dest, "    INC PART_IRQ%d_COUNT\n", irq);
    for (p = source; *p; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch == '\r') continue;
        if (ch == '\n') {
            if (!body_line_ok(line, p)) return 0;
            quote = comment = 0;
            line = p + 1;
        } else if (!comment) {
            if (ch >= 128 || (ch < 32 && ch != '\t')) return 0;
            if (ch == '\'' || ch == '"') {
                if (!quote) quote = ch;
                else if (quote == ch) quote = 0;
            } else if (ch == ';' && !quote) comment = 1;
            if (!comment && !isspace(ch)) useful = 1;
        }
        if (copied + 1u >= PART_TEXT_CAP) return 0;
        dest[copied++] = (char)ch;
    }
    end = p;
    if (!body_line_ok(line, end)) return 0;
    if (useful || count_first) {
        dest[copied] = 0;
        return 1;
    }
    if (delay <= 0) {
        sprintf(dest, "    INC PART_IRQ%d_COUNT\n", irq);
        return 1;
    }
    sprintf(dest,
        "    INC PART_IRQ%d_COUNT\n"
        "    MOV CX,%d\n"
        "PART_IRQ%d_DEMO_WAIT:\n"
        "    LOOP PART_IRQ%d_DEMO_WAIT\n",
        irq, delay, irq, irq);
    return 1;
}

#include "part_irq_gap.inc"
#include "part_time_period.inc"
#include "part_time_channels.inc"

static void emit_pic_mask_control(PartOutput *out, const PartChoice *p)
{
    unsigned mask = (p->value[5] ? 0x40u : 0u) | (p->value[6] ? 0x80u : 0u);
    out->cfg.irq |= 3u;
    parts_put(out, PART_PROC,
        "\n; 开中断前应用用户选择的 IR6/IR7 屏蔽设置。\n"
        "PART_IRQ_SET_BOOT:\n"
        "    PUSH AX\n"
        "    MOV AL,0%02XH\n"
        "    CALL PART_IRQ_SET_MASK\n"
        "    POP AX\n"
        "    RET\n"
        "\n; AL 的位 6、7 分别控制 IR6、IR7。1 表示屏蔽，其余屏蔽位保持。\n"
        "PART_IRQ_SET_MASK:\n"
        "    PUSHF\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    CLI\n"
        "    MOV BL,AL\n"
        "    AND BL,0C0H\n"
        "    IN AL,21H\n"
        "    AND AL,3FH\n"
        "    OR AL,BL\n"
        "    OUT 21H,AL\n"
        "    POP BX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n", mask);
    parts_put(out, PART_WIRE,
        "8259 上电屏蔽：MIR6 %s，MIR7 %s。PART_IRQ6_COUNT / PART_IRQ7_COUNT 统计服务次数，"
        "超过 FFFFH 回绕。可给 AL 提供屏蔽位并调用 PART_IRQ_SET_MASK。\n"
        "需要驱动定时或联动的信号线路必须在运行时放行。\n",
        p->value[5] ? "屏蔽" : "放行", p->value[6] ? "屏蔽" : "放行");
}

static void emit_pic(PartOutput *out, const PartChoice *p)
{
    int index, source, irq;
    if (!p->mode) return;
    if (p->mode == 4 || p->mode == 5) {
        emit_pic_lab3(out, p);
        return;
    }
    parts_use(out, M_PIC);
    if (p->mode == 3) out->cfg.pic_eoi = ASM_EOI_MANUAL;
    else if (p->value[0]) out->cfg.pic_eoi = p->value[0] == 2 ? ASM_EOI_MANUAL : ASM_EOI_AUTO;
    for (index = 0; index < 2; ++index) {
        irq = index + 6;
        source = p->value[2 + index];
        if (source) {
            if ((source == 1 && !(out->cfg.mask & (1u << M_PIT))) ||
                (source == 2 && !(out->cfg.mask & (1u << M_ADC)))) {
                /* The source's own parameter panel may select it in the same operation. */
                parts_use(out, source == 1 ? M_PIT : M_ADC);
            }
            parts_route(out, source - 1, irq);
        }
    }
    if (p->mode == 3) {
        if (!route_used(out, 6)) parts_route(out, PART_ROUTE_KK1, 6);
        if (!route_used(out, 7)) parts_route(out, PART_ROUTE_KK2, 7);
        out->cfg.irq |= 3u;
    }
    if (out->error) return;
    if (p->mode == 1) {
        parts_put(out, PART_WIRE, "8259 前台取事件模式。在 MAIN 调用 PIC_TAKE6 或 PIC_TAKE7，AL 返回待处理次数。\n");
        return;
    }
    if (p->mode == 6) {
        if (p->value[1] && out->cfg.pic_eoi != ASM_EOI_MANUAL) {
            out->error = "独立屏蔽模式要在中断中执行 STI，请选择手动 EOI。";
            return;
        }
        emit_pic_mask_control(out, p);
    }
    out->irq_custom = 1;
    out->irq_sti = p->mode == 3 ? 2u : (unsigned)p->value[1];
    for (index = 0; index < 2; ++index) {
        if (!fill_irq_body(out->irq_code[index], p->text[index], index + 6,
                           p->mode == 3 ? p->value[4] : 0, p->mode == 6)) {
            out->error = "中断服务框填写 8086 指令和注释。生成器统一处理 IRET、段定义和文件包含。";
            return;
        }
    }
    parts_put(out, PART_DATA, "PART_IRQ6_COUNT DW 0\nPART_IRQ7_COUNT DW 0\n");
    if (p->mode == 3)
        parts_put(out, PART_WIRE, "中断嵌套采用手动 EOI。IR7 保存现场后 STI，优先级更高的 IR6 可插入。\n");
    else
        parts_put(out, PART_WIRE, "自定义 ISR 在已保存寄存器的服务段中运行，代码返回后统一恢复现场。\n");
}

void parts_time(PartOutput *out, const PartsProfile *profile)
{
    if (profile->item[PART_PIT].mode == 5) emit_countdown(out, profile);
    else if (profile->item[PART_PIT].mode == 6) emit_pit_periods(out, &profile->item[PART_PIT]);
    else if (profile->item[PART_PIT].mode == 7) emit_pit_channels(out, &profile->item[PART_PIT]);
    else emit_pit(out, &profile->item[PART_PIT]);
    if (!out->error) emit_pic(out, &profile->item[PART_PIC]);
}

void parts_time_main(PartOutput *out, const PartsProfile *profile)
{
    if (!out->error && profile->item[PART_PIT].mode == 6)
        emit_period_switch(out, &profile->item[PART_PIT]);
}
