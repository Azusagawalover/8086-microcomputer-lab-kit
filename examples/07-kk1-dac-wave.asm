; 8086 教学例程：拨码选 DAC 波形，KK1 触发播放一个周期
; 8255 CS 接 IOY0。开关 K0～K7 接 PA0～PA7，PB0～PB7 可接数据灯。
; 8254 CS 接 IOY1。18.432 kHz 接 CLK1，GATE1 保持高。
; TLC7528 CS 接 IOY3。DAC OUT 接示波器，地夹接实验箱 GND。
; 8255、8254 共用数据总线和读写信号。XA1/XA2 接各片 A0/A1。
; DAC 接 XD0～XD7、IOW#，KK1+ 接系统 MIR7。
; 主循环读取 OUT1 的锁存状态来定时。K0、K3、K5、K7 的映射在 DAC_SWITCH_TABLE。
; 每次只让一位已配置的开关有效。按一次 KK1，观察一轮输出后回到 DAC 码 0。
; 播放期间的新触发被忽略。表中周期是计数目标，软件轮询也会带来额外开销。

; ===== 板卡配置与端口常量 =====
PPI_BASE EQU 0600H ; 片选 IOY0
PIT_BASE EQU 0640H ; 片选 IOY1
DAC_BASE EQU 06C0H ; 片选 IOY3
PPI_CONTROL EQU 90H ; 8255 方式和端口方向
PIC_MASK EQU 6FH ; 位为 0 时放行，IR4 用于 TDX 通信

; -- 8255 并行接口 --
; · PPI_BASE 由骨架按 8255 片选给出。例如 CS 接 IOY0 时，下面四个地址为 0600H、0602H、0604H、0606H。
PPI_PA   EQU PPI_BASE+00H  ; · A 口地址，用于位选输出或开关／EOC 输入。
PPI_PB   EQU PPI_BASE+02H  ; · B 口地址，常用于输出数码管段码或数据灯值。
PPI_PC   EQU PPI_BASE+04H  ; · C 口地址，高、低四位的输入输出方向可以分别设定。
PPI_CTRL EQU PPI_BASE+06H  ; · 控制口地址，方式控制字写入这里。
; -- 8254 定时计数 --
; 本例用计数器 1 控制样点间隔，PIT_CNT0 供下方附带的计数器 0 辅助过程使用。
PIT_CNT0 EQU PIT_BASE+00H  ; · 计数器 0 端口，用于装初值，也用于读回锁存的状态。
PIT_CTRL EQU PIT_BASE+06H  ; · 8254 控制口，用于写方式控制字或状态读回命令。
; -- DAC样点输出与四种波形步进 --
DAC_IO_PORT EQU DAC_BASE  ; · 样点写端口，DAC_BASE 由骨架按实际 IOY 片选定义。
; 阶梯数量，范围2～256，包含最低和最高两个台阶。
DAC_STAIR_LEVELS EQU 6  ; · 阶梯波每轮的总级数，包含 0 和 255，允许 2～256 级。

SSTACK SEGMENT STACK
    DW 128 DUP(?)  ; · 预留 128 个字，供 CALL、PUSH 和中断临时保存现场使用。
STACK_TOP LABEL WORD  ; · 栈顶初始位置，入栈时 SP 向低地址移动。
SSTACK ENDS

DATA SEGMENT
; -- 8259 中断及事件计数 --
PIC_PENDING6 DB 00H  ; · IR6 已服务、主程序尚未取走的事件数，取值 0～255。
PIC_PENDING7 DB 00H  ; · IR7 独立计数，由 PIC_IRQ7 增加、PIC_TAKE7 取走并清零。
; -- DAC样点输出与四种波形步进 --
; 各波形分别保存幅值或阶梯索引；DAC_TRI_DOWN为0时上升、1时下降。
DAC_SAW_VALUE DB 0  ; · 下次锯齿波输出的样点，逐次加 1。
DAC_SQUARE_VALUE DB 0  ; · 下次方波输出的样点，只在 00H、FFH 之间切换。
DAC_TRI_VALUE DB 0  ; · 下次三角波输出的样点，范围 0～255。
DAC_TRI_DOWN DB 0  ; · 三角波的方向标志，0 上升，1 下降。
DAC_STAIR_INDEX DW 0  ; · 下次阶梯的索引，从 0 开始。用字保存索引，递增后可与 256 比较。
; ===== 用户变量与常量（USER DATA） =====

DAC_BACKGROUND_IDLE EQU 0
DAC_BUSY DB 0 ; 1 表示正在输出一轮
DAC_DONE_NEW DB 0 ; 本轮 MAIN 自然播完一次时为 1
DAC_BACKGROUND_SLOT DW 0 ; 波形编号乘 2 后的字表偏移
DAC_BACKGROUND_INDEX DW 0 ; 当前点号，从 0 开始
DAC_BACKGROUND_COUNTS DW 256,2,512,DAC_STAIR_LEVELS,64,100,100,300
DAC_BACKGROUND_COUNTS_INIT DW 72,9216,36,3072 ; 各波形的单点计数初值
DAC_BACKGROUND_POINTS DW OFFSET DAC_SAW_STEP,OFFSET DAC_SQUARE_STEP,OFFSET DAC_BACKGROUND_TRIANGLE,OFFSET DAC_STAIR_STEP
    DW OFFSET DAC_BACKGROUND_TABLE_POINT,OFFSET DAC_BACKGROUND_TABLE_POINT
    DW OFFSET DAC_BACKGROUND_TABLE_POINT,OFFSET DAC_BACKGROUND_TABLE_POINT
DAC_BACKGROUND_RELOAD DW 0 ; 当前波形的单点计数初值
DAC_SWITCH_PENDING DW 0FFFFH ; 当前锁存映射项的字节偏移，FFFFH 表示没有请求
DAC_SWITCH_MASK EQU 0A9H ; 只读取映射中使用的拨码位
DAC_SWITCH_BYTES EQU 24
; 每项依次为拨码位掩码、波形表字节偏移、单点计数初值。
DAC_SWITCH_TABLE LABEL WORD
    DW 001H,0,72 ; K0 → 锯齿波，整轮目标 1000 ms
    DW 020H,8,346 ; K5 → 半波整流（正弦），整轮目标 1200 ms
    DW 008H,6,3072 ; K3 → 阶梯波，整轮目标 1000 ms
    DW 080H,12,129 ; K7 → 梯形波，整轮目标 700 ms
DAC_BACKGROUND_SAMPLE_TABLES LABEL WORD
    DW OFFSET DAC_SEQUENCE_HALF_WAVE
    DW 0 ; 当前配置未用此波形
    DW OFFSET DAC_SEQUENCE_TRAPEZOID
    DW 0 ; 当前配置未用此波形
DAC_SEQUENCE_HALF_WAVE LABEL BYTE
    DB 0,25,50,74,98,120,142,162,180,197,212,225,236,244,250,254
    DB 255,254,250,244,236,225,212,197,180,162,142,120,98,74,50,25
    DB 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    DB 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
DAC_SEQUENCE_TRAPEZOID LABEL BYTE
    DB 0,10,20,31,41,51,61,71,82,92,102,112,122,133,143,153
    DB 163,173,184,194,204,214,224,235,245,255,255,255,255,255,255,255
    DB 255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255
    DB 255,255,255,245,235,224,214,204,194,184,173,163,153,143,133,122
    DB 112,102,92,82,71,61,51,41,31,20,10,0,0,0,0,0
    DB 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    DB 0,0,0,0
DATA ENDS

CODE SEGMENT
    ASSUME CS:CODE, DS:DATA, SS:SSTACK
; · 依次准备栈、数据段和所选部件，再进入主循环。
START:
    CLI
    MOV AX,SSTACK
    MOV SS,AX
    MOV SP,OFFSET STACK_TOP  ; · 将 SP 指向预留空间末尾，第一次入栈从栈顶往下写。
    MOV AX,DATA
    MOV DS,AX  ; · DS 指向 DATA，后面的变量和表通过这个段访问。
; -- 8255 并行接口 --
    ; · PPI_CONTROL 由骨架给出。方式 0 的控制字中，D7=1，D6～D5、D2 都为 0。
    ; · D4、D3、D1、D0 分别设置 PA、PC 高四位、PB、PC 低四位，1 输入，0 输出。
    ; · 例如 89H 让 C 口全输入，81H 仅让 C 口低四位输入，两种都让 A/B 口输出。
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE
; -- DAC样点输出与四种波形步进 --
    ; · 启动时重置每种波形的进度。切换波形后要从头开始时，可以单独重置该波形的状态。
    MOV DAC_SAW_VALUE,0
    MOV DAC_SQUARE_VALUE,0
    MOV DAC_TRI_VALUE,0
    MOV DAC_TRI_DOWN,0
    MOV DAC_STAIR_INDEX,0
; ===== 用户初始化（USER INIT，此时中断关闭） =====
    MOV AL,DAC_BACKGROUND_IDLE
    CALL DAC_WRITE
    CALL PIC_INSTALL             ; 安装中断向量并配置 8259
    STI

; ===== 主循环（MAIN） =====
; · 每轮从这里开始，按下方顺序执行各项处理。
MAIN:
    CALL DAC_BACKGROUND_PUMP ; 只查询并推进一次，随后继续其他任务
    CALL DAC_SWITCH_PUMP ; 有 KK1 请求才启动所选波形

    CALL PPI_READ_PA  ; 从 PA 读 K0～K7，8 位开关状态进入 AL。
    CALL PPI_WRITE_PB  ; 将 AL 原样送 PB0～PB7，D0～D7 跟随开关。
    JMP MAIN

; -- 8255 并行接口 --
; 8255接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1，寄存器间隔为2。
; IOW#接WR，IOR#接RD，CS接PPI_BASE对应的IOY；代码基址与实际片选必须一致。
; PA/PB/PC方向要与接线相符；89H适合键盘数码管，90H适合PA读开关或EOC。

PPI_SET_MODE:
    ; AL输入方式控制字，返回保持AL、占用DX；重写方式字会清输出锁存，必要时重新输出。
    ; · 这些端口地址超过 0FFH，先送到 DX，再用 OUT DX,AL 写一个字节。
    MOV DX,PPI_CTRL
    OUT DX,AL
    RET

PPI_READ_PA:
    ; 返回AL=PA输入值，占用DX；调用前应将PA设为输入。
    ; · 读取的是 PA 的八位值。只查接在 PA7 的 EOC 时，调用者用 TEST AL,80H。
    MOV DX,PPI_PA
    IN AL,DX
    RET

PPI_READ_PC:
    ; 返回AL=PC读值；只把配置为输入的位作为外部输入信号解释。
    ; 本入口会把DX改为相应端口地址，调用者需要时自行保存DX。
    ; · 例如键盘行线只接 PC0～PC3，调用者可用 AND AL,0FH 留下这四位。
    MOV DX,PPI_PC
    IN AL,DX
    RET

PPI_WRITE_PA:
    ; AL输入PA输出值，返回保持AL、占用DX；数码管接法中PA控制位选。
    ; · 写入的位选电平由接线解释。本实验的低有效位选用 0FEH 选中 X1。
    MOV DX,PPI_PA
    OUT DX,AL
    RET

PPI_WRITE_PB:
    ; AL输入PB输出值，返回保持AL、占用DX；PB可接数据灯或数码管段选。
    ; · 数码管需要调用者先准备段码，例如显示 1 的段码是 06H。
    MOV DX,PPI_PB
    OUT DX,AL
    RET

PPI_WRITE_PC:
    ; AL输入PC输出值，只有配置为输出的位才驱动外部引脚。
    ; 返回保持AL，DX改为PC端口地址。
    MOV DX,PPI_PC
    OUT DX,AL
    RET
; -- 8254 定时计数 --
; 8254接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1。
; IOW#接WR，IOR#接RD；CS接PIT_BASE对应的IOY。读OUT状态时RD线必须连接。
; 本例 18.432 kHz 接 CLK1，GATE1 保持高。主循环轮询通道 1 的计满状态。

PIT_MODE0:
    ; AX输入计数器0初值；方式0在计满时使OUT0由低变高，一次完成后需重新装数。
    ; 重新写方式0会把OUT0拉低；18.432kHz输入配4800H，约1秒后计满。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX  ; · 暂存初值，空出 AL 来装控制字。
    ; 计数器0，先低后高，方式0，二进制计数。
    MOV AL,30H  ; · 00110000B：选计数器 0、先低后高、方式 0、二进制计数。
    JMP SHORT PIT_LOAD

PIT_MODE3:
    ; AX输入方式3初值，可用2～65535；写入0代表65536。
    ; 方式3连续输出方波；输入18.432kHz、初值4800H时，一个完整输出周期为1秒。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX
    ; 计数器0，先低后高，方式3，二进制计数。
    MOV AL,36H  ; · 00110110B：与 30H 的差别在 D3～D1，选方式 3。
; · 公共装数入口：AL 是控制字，BX 是 16 位初值。
PIT_LOAD:
    PUSH DX
    ; · 保存原 FLAGS，关中断后连续写控制字和两个字节，避免 8254 写入序列被打断。
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    OUT DX,AL
    MOV DX,PIT_CNT0
    MOV AX,BX
    OUT DX,AL               ; 先写初值低8位，因控制字指定先低字节后高字节。
    MOV AL,AH
    OUT DX,AL               ; 再写初值高8位，完成一次16位初值装入。
    MOV AX,BX
    POPF  ; · 恢复原 FLAGS，其中 IF 决定返回后中断是否开放。
    POP DX
    POP BX
    RET

PIT_OUT0:
    ; 读取计数器0状态，AL返回00H代表OUT低、80H代表OUT高。
    ; 应先配置计数器0，并接好RD读信号；查询状态也需要有效栈。
    ; 返回时保持DX、AH和FLAGS；只有AL用于交付OUT状态。
    ; · 写读回命令和取状态保持在同一个关中断区间，防止期间有其他代码访问计数器。
    PUSH DX
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    MOV AL,0E2H             ; E2H读回命令：锁存计数器0状态，下一次读计数器0端口取得状态字。
    OUT DX,AL
    MOV DX,PIT_CNT0
    IN AL,DX
    AND AL,80H  ; · 仅保留状态字的 D7，D7 就是锁存时的 OUT0 电平。
    POPF
    POP DX
    RET
; -- 8259 中断及事件计数 --
; 使用CPU内部主8259，中断源接系统MIR6/MIR7，向量入口分别为0EH/0FH。
; PIC_MASK由主框架根据IRQ选择生成，IR4保持放行以供TDX与电脑联机通信。

PIC_INSTALL:
    ; 调用前需IF=0、栈有效、DS指向DATA；安装向量和配置控制器期间保持关中断。
    ; 安装IR6/IR7向量，清空软件事件计数，再依次写入8259初始化字和屏蔽字。
    ; 保持AX、SI、DS与原IF状态；清零等操作会改变其他FLAGS。
    ; · 保持AX、SI、DS与原IF状态；XOR AX,AX 会改变算术状态标志。
    PUSH AX
    PUSH SI
    MOV PIC_PENDING6,00H
    MOV PIC_PENDING7,00H

    ; · 中断向量表从 0000:0000 开始，每个表项占 4 字节，先偏移 IP，再段址 CS。
    ; · 0EH×4=0038H，0FH×4=003CH。临时把 DS 切到 0000H，写完再恢复。
    PUSH DS
    ; 临时令DS=0，访问物理零段中的中断向量表。
    XOR AX,AX
    MOV DS,AX
    MOV SI,0038H
    MOV AX,OFFSET PIC_IRQ6
    MOV [SI],AX
    MOV SI,003AH
    MOV AX,CS
    MOV [SI],AX
    MOV SI,003CH
    MOV AX,OFFSET PIC_IRQ7
    MOV [SI],AX
    MOV SI,003EH
    MOV AX,CS
    MOV [SI],AX
    POP DS

    MOV AL,11H              ; ICW1=11H：边沿触发、级联方式，并要求继续写入ICW4。
    OUT 20H,AL
    MOV AL,08H              ; ICW2=08H：设置主片中断类型基值，IR6/IR7对应0EH/0FH。
    OUT 21H,AL
    MOV AL,04H              ; ICW3=04H：系统从片级联在主片IR2。
    OUT 21H,AL
    MOV AL,03H              ; ICW4=03H：8086方式、自动EOI，中断返回前无需另发手动EOI。
    OUT 21H,AL
    MOV AL,PIC_MASK  ; · ICW 初始化序列之后写 OCW1，决定哪些 IRQ 能被响应。
    OUT 21H,AL
    POP SI
    POP AX
    RET

PIC_IRQ6:
    ; IR6中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。
    ; · 中断发生时 DS 可能指向别处，先切到 DATA 才能访问 PIC_PENDING6。
    PUSH AX
    PUSH DS
    MOV AX,DATA
    MOV DS,AX
    CMP PIC_PENDING6,0FFH
    JE PIC_IRQ6_DONE
    INC PIC_PENDING6
PIC_IRQ6_DONE:
    POP DS
    POP AX
    IRET  ; · 从中断栈帧取回 IP、CS 和 FLAGS，回到被中断的位置。

PIC_IRQ7:
    ; IR7中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 保存现场后读取、锁存拨码选择，DAC 由主循环输出。
    PUSH AX
    PUSH DS
    MOV AX,DATA
    MOV DS,AX
    CALL PART_DAC_ONCE_IRQ
    CMP PIC_PENDING7,0FFH
    JE PIC_IRQ7_DONE
    INC PIC_PENDING7
PIC_IRQ7_DONE:
    POP DS
    POP AX
    IRET

PIC_TAKE6:
    ; DS应指向DATA、栈有效；AL返回已累计的IR6事件数，并将该计数清零。
    ; 保持AH及FLAGS，包括调用前的IF；取数和清零在同一个关中断区间内完成。
    ; · 如果 ISR 在读完之后、清零之前增加计数，新事件就会被这次清零覆盖。
    PUSHF
    CLI
    MOV AL,PIC_PENDING6
    MOV PIC_PENDING6,00H
    POPF
    RET

PIC_TAKE7:
    ; DS应指向DATA、栈有效；AL返回已累计的IR7事件数，并将该计数清零。
    ; 保持AH及FLAGS，包括调用前的IF；取数和清零在同一个关中断区间内完成。
    PUSHF
    CLI
    MOV AL,PIC_PENDING7
    MOV PIC_PENDING7,00H
    POPF
    RET

PIC_STOP:
    ; 只把IR6、IR7的屏蔽位置1，保留IR4等其他中断的原屏蔽状态。
    ; 需要有效栈；返回时保持AX与FLAGS，包括原来的IF。
    PUSHF
    CLI
    PUSH AX
    IN AL,21H  ; · 读当前屏蔽寄存器。
    OR AL,0C0H  ; · 11000000B 置 D7、D6 为 1，保留其他位。
    OUT 21H,AL  ; · 写回屏蔽寄存器，停止响应 IR6、IR7。
    POP AX
    POPF
    RET
; -- DAC样点输出与四种波形步进 --
; 接线：DAC的CS接DAC_BASE对应的IOY，XD0～XD7接D0～D7，IOW#接WR。
; DAC_WRITE输入AL=0～255样点，写入后保持全部通用寄存器，包括AL。
DAC_WRITE:
    PUSH DX
    MOV DX,DAC_IO_PORT
    OUT DX,AL  ; · 把当前 AL 的数字码写入 D/A 单元，保持到下次写入。
    POP DX
    RET

; 各STEP入口每次只输出一个样点，随后保存下一次需要的幅值或方向。
; 调用前DS指向DATA；各STEP保持通用寄存器，算术操作可能改变FLAGS。
; 样点间隔、波形选择及切换由主循环安排，需要保留其他任务的执行机会。
; 锯齿波样点依次为0、1、…、255、0、…，每次STEP增加一个数字量。
DAC_SAW_STEP:
    PUSH AX
    MOV AL,DAC_SAW_VALUE
    CALL DAC_WRITE
    INC DAC_SAW_VALUE  ; · 变量是字节，FFH 加 1 后自然回到 00H。
    POP AX
    RET

; 矩形波样点在0和255之间交替；主循环的保持时间决定高、低电平宽度。
DAC_SQUARE_STEP:
    PUSH AX
    MOV AL,DAC_SQUARE_VALUE
    CALL DAC_WRITE
    NOT AL  ; · 逐位取反，在 00H 与 FFH 间切换。
    MOV DAC_SQUARE_VALUE,AL
    POP AX
    RET

; 三角波从0逐步升至255，再经254逐步降至0，然后重新上升。
; 上下端点各输出一次，转向后先改变一个幅值，避免端点被额外重复保持。
DAC_TRIANGLE_STEP:
    PUSH AX
    MOV AL,DAC_TRI_VALUE
    CALL DAC_WRITE
    ; · 当前样点已输出，下面只计算下次输出的方向和样点。
    CMP DAC_TRI_DOWN,0
    JNE DAC_TRI_DESCEND
    CMP AL,0FFH
    JNE DAC_TRI_INCREMENT
    ; · 到达 255 后改为下降，下一点直接取 254。
    MOV DAC_TRI_DOWN,1
    DEC AL
    JMP DAC_TRI_SAVE
DAC_TRI_INCREMENT:
    INC AL
    JMP DAC_TRI_SAVE
; · 降到 0 后改为上升，下一点直接取 1。
DAC_TRI_DESCEND:
    CMP AL,0
    JNE DAC_TRI_DECREMENT
    MOV DAC_TRI_DOWN,0
    INC AL
    JMP DAC_TRI_SAVE
DAC_TRI_DECREMENT:
    DEC AL
DAC_TRI_SAVE:
    MOV DAC_TRI_VALUE,AL
    POP AX
    RET

; 阶梯波含DAC_STAIR_LEVELS个台阶，包含0和255两个端点。
; 台阶数范围为2～256；幅值取索引×255除以台阶数减1的整数商。
; 默认6阶依次输出0、51、102、153、204、255，再回到0。
DAC_STAIR_STEP:
    PUSH AX
    PUSH BX
    PUSH DX
    MOV AX,DAC_STAIR_INDEX
    MOV BX,255
    ; 用DX:AX保留阶梯索引乘255的完整乘积。
    MUL BX  ; · 用无符号乘法算索引 × 255，乘积存入 DX:AX。
    MOV BX,DAC_STAIR_LEVELS-1
    ; 除以台阶数减1，取整数商作为本阶幅值。
    DIV BX  ; · DX:AX 除以级数减 1，整数商在 AX，余数在 DX。AL 就是样点。
    CALL DAC_WRITE
    INC DAC_STAIR_INDEX
    CMP DAC_STAIR_INDEX,DAC_STAIR_LEVELS
    JB DAC_STAIR_READY  ; · 递增后的索引仍在范围内，直接返回。
    MOV DAC_STAIR_INDEX,0
DAC_STAIR_READY:
    POP DX
    POP BX
    POP AX
    RET


; ===== DAC 拨码选波／KK1 单周期播放 =====
; 从 MAIN 启动，送出第一个点后立即返回。四个入口保持寄存器与标志。
DAC_START_SAW:
    PUSH AX
    MOV AL,0
    JMP DAC_START_NUMBER
DAC_START_SQUARE:
    PUSH AX
    MOV AL,1
    JMP DAC_START_NUMBER
DAC_START_TRIANGLE:
    PUSH AX
    MOV AL,2
    JMP DAC_START_NUMBER
DAC_START_STAIRS:
    PUSH AX
    MOV AL,3
DAC_START_NUMBER:
    CALL DAC_START_WAVE
    POP AX
    RET

; AL 是波形号，0 锯齿、1 方波、2 三角、3 阶梯。忙时忽略新请求。
DAC_START_WAVE:
    PUSHF
    PUSH BX
    CLI ; 保持锁存的 KK1 请求优先于手动启动
    CMP DAC_SWITCH_PENDING,0FFFFH
    JNE DAC_START_RETURN
    CMP AL,3
    JA DAC_START_RETURN
    CMP DAC_BUSY,0
    JNE DAC_START_RETURN
    XOR BX,BX
    MOV BL,AL
    SHL BX,1 ; DW 表的字节偏移
    PUSH AX
    MOV AX,DAC_BACKGROUND_COUNTS_INIT[BX]
    MOV DAC_BACKGROUND_RELOAD,AX
    POP AX
    CALL DAC_BACKGROUND_START_ROUND
    JMP SHORT DAC_START_RETURN
; BX 为波形编号乘 2。每轮都重置点号和样点发生器。
DAC_BACKGROUND_START_ROUND:
    MOV DAC_BACKGROUND_SLOT,BX
    MOV DAC_BACKGROUND_INDEX,0
    MOV DAC_SAW_VALUE,0
    MOV DAC_SQUARE_VALUE,0FFH
    MOV DAC_TRI_VALUE,0
    MOV DAC_TRI_DOWN,0
    MOV DAC_STAIR_INDEX,0
    MOV DAC_BUSY,1
    JMP DAC_BACKGROUND_POINT
DAC_START_RETURN:
    POP BX
    POPF
    RET

; 手动停止时回到空闲输出码。随后仍可启动新一轮。
DAC_STOP:
    PUSHF
    CMP DAC_BUSY,0
    JE DAC_STOP_RETURN
    PUSH AX
    MOV AL,DAC_BACKGROUND_IDLE
    CALL DAC_WRITE
    MOV DAC_BUSY,0
    POP AX
DAC_STOP_RETURN:
    POPF
    RET

; MAIN 每轮查询一次，OUT 已高且初值已装入时才前进。
; 自然播完时 DAC_DONE_NEW 在当前 MAIN 轮为 1，下一轮清零。
DAC_BACKGROUND_PUMP:
    MOV DAC_DONE_NEW,0
    PUSHF
    CMP DAC_BUSY,0
    JE DAC_BACKGROUND_RETURN
    PUSH AX
    PUSH BX
    CALL DAC_BACKGROUND_READ
    AND AL,0C0H ; D7 是 OUT，D6 表示初值尚未装入
    CMP AL,80H
    JNE DAC_BACKGROUND_RESTORE
    MOV BX,DAC_BACKGROUND_SLOT
    INC DAC_BACKGROUND_INDEX
    MOV AX,DAC_BACKGROUND_COUNTS[BX]
    CMP DAC_BACKGROUND_INDEX,AX
    JB DAC_BACKGROUND_NEXT
    ; 末点计满后才回空闲电平并发布完成事件。
    CALL DAC_STOP
    MOV DAC_DONE_NEW,1
    JMP SHORT DAC_BACKGROUND_RESTORE
DAC_BACKGROUND_NEXT:
    CALL DAC_BACKGROUND_POINT
DAC_BACKGROUND_RESTORE:
    POP BX
    POP AX
DAC_BACKGROUND_RETURN:
    POPF
    RET

; BX 选择样点过程与计数表项。先输出样点，然后装入一次停留时间。
DAC_BACKGROUND_POINT:
    PUSH AX
    PUSH DX
    CALL WORD PTR DAC_BACKGROUND_POINTS[BX]
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    MOV AL,070H
    OUT DX,AL
    MOV DX,PIT_BASE+2
    MOV AX,DAC_BACKGROUND_RELOAD
    OUT DX,AL ; 8254 规定先写低字节
    MOV AL,AH
    OUT DX,AL
    POPF
    POP DX
    POP AX
    RET

; 状态读回命令只锁存所选通道状态，读其计数器端口取出 AL。
DAC_BACKGROUND_READ:
    PUSH DX
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    MOV AL,0E4H
    OUT DX,AL
    MOV DX,PIT_BASE+2
    IN AL,DX
    POPF
    POP DX
    RET

; 三角波共 512 点，两端各多停一个样点，与整周期 CALL 的波形一致。
DAC_BACKGROUND_TRIANGLE:
    CMP DAC_BACKGROUND_INDEX,256
    JE DAC_BACKGROUND_TOP
    CMP DAC_BACKGROUND_INDEX,511
    JE DAC_BACKGROUND_BOTTOM
    JMP DAC_TRIANGLE_STEP
DAC_BACKGROUND_TOP:
    MOV AL,0FFH
    JMP DAC_WRITE
DAC_BACKGROUND_BOTTOM:
    XOR AL,AL
    JMP DAC_WRITE

; KK1 的中断入口仅锁存映射项，不等待、不改变 DAC 输出。
PART_DAC_ONCE_IRQ:
    CMP DAC_BUSY,0
    JNE DAC_SWITCH_IRQ_RETURN
    CMP DAC_SWITCH_PENDING,0FFFFH
    JNE DAC_SWITCH_IRQ_RETURN ; 已锁存的请求与播放中的按键都不排队
    PUSH AX
    PUSH BX
    PUSH DX
    MOV DX,PPI_PA
    IN AL,DX
    AND AL,DAC_SWITCH_MASK
    XOR AH,AH
    XOR BX,BX
DAC_SWITCH_MATCH:
    CMP AX,DAC_SWITCH_TABLE[BX]
    JE DAC_SWITCH_LATCH
    ADD BX,6
    CMP BX,DAC_SWITCH_BYTES
    JB DAC_SWITCH_MATCH
    JMP SHORT DAC_SWITCH_IRQ_RESTORE ; 未拨中或同时拨中多个，不触发
DAC_SWITCH_LATCH:
    MOV DAC_SWITCH_PENDING,BX ; 播放途中改拨码只影响下一次触发
DAC_SWITCH_IRQ_RESTORE:
    POP DX
    POP BX
    POP AX
DAC_SWITCH_IRQ_RETURN:
    RET

; 读取锁存的周期和波形，送出首点后立即回到 MAIN。
DAC_SWITCH_PUMP:
    PUSHF
    CMP DAC_BUSY,0
    JNE DAC_SWITCH_RETURN
    CMP DAC_SWITCH_PENDING,0FFFFH
    JE DAC_SWITCH_RETURN
    PUSH AX
    PUSH BX
    MOV BX,DAC_SWITCH_PENDING
    MOV AX,DAC_SWITCH_TABLE[BX+4]
    MOV DAC_BACKGROUND_RELOAD,AX
    MOV BX,DAC_SWITCH_TABLE[BX+2]
    CALL DAC_BACKGROUND_START_ROUND
    MOV DAC_SWITCH_PENDING,0FFFFH ; DAC_BUSY 已置 1，可清掉锁存请求
    POP BX
    POP AX
DAC_SWITCH_RETURN:
    POPF
    RET

; 新增预设波形使用样点表。BX 为波形编号乘 2，前四种由各自的过程输出。
DAC_BACKGROUND_TABLE_POINT:
    PUSH BX
    MOV BX,DAC_BACKGROUND_SAMPLE_TABLES[BX-8] ; 跳过前四种波形的编号
    ADD BX,DAC_BACKGROUND_INDEX ; 表内以字节为单位定位当前样点
    MOV AL,[BX]
    CALL DAC_WRITE
    POP BX
    RET
CODE ENDS
END START
