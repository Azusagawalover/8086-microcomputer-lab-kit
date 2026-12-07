; 8086 教学例程：8254 定时中断与 LED 计数

; 上箱与读代码
; 功能  用 8254 周期中断驱动八位数据灯做二进制计数。
; 接线  8255 CS→IOY0（0600H，80H），PB0～PB7→数据灯 D0～D7。
;       8254 CS→IOY1（0640H），18.432 kHz→CLK0，GATE0 保持高，OUT0→系统 MIR6。
; 总线  XD0～XD7、XA1/XA2、IOW#/IOR# 分别接两片的 D0～D7、A0/A1、WR/RD。
;       共用总线用转换单元按信号分组，两个 CS 各接对应 IOY。
; 思路  通道 0 用方式 3，初值 4800H。MAIN 取出 IR6 事件数，加到灯码后写 PB。
; 测试  稳定运行后约每秒加 1，观察 00H、01H、02H……FFH、00H。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
PPI_BASE EQU 0600H ; 芯片 CS 接系统 IOY0
PIT_BASE EQU 0640H ; 芯片 CS 接系统 IOY1
PPI_CONTROL EQU 80H           ; 8255 方式 0，PA、PB 和 PC 全部输出。本例使用 PB。
PIC_MASK EQU 0AFH ; 10101111B，放行系统 IR4 和 OUT0 使用的 IR6。

; -- 8255 并行接口 --
PPI_PA   EQU PPI_BASE+00H     ; PA 端口地址。8255 的 A1:A0=00 时选中。
PPI_PB   EQU PPI_BASE+02H     ; PB 端口地址。本例通过这个端口更新八位数据灯。
PPI_PC   EQU PPI_BASE+04H     ; PC 端口地址。高、低四位的输入输出方向可以分别设定。
PPI_CTRL EQU PPI_BASE+06H     ; 8255 控制口地址，方式控制字写入这里。
; -- 8254 定时计数器 --
PIT_CNT0 EQU PIT_BASE+00H     ; 计数器 0 端口，8254 的 A1:A0=00 时选中。
PIT_CTRL EQU PIT_BASE+06H     ; 8254 控制口，接收方式控制字或读回命令。

SSTACK SEGMENT STACK
    DW 128 DUP(?)             ; 分配 128 个字的栈空间，供 CALL、PUSH 和中断使用。
STACK_TOP LABEL WORD          ; 标记栈空间的末端地址，作为 SP 的初值。
SSTACK ENDS

DATA SEGMENT
; -- 8259 中断控制器 --
PIC_PENDING6 DB 00H           ; IR6 已服务、MAIN 尚未取走的定时事件数，最多记录到 255。
PIC_PENDING7 DB 00H           ; IR7 独立计数。本例的屏蔽字关闭 IR7。
; ===== 用户变量 USER DATA =====
LED_VALUE DB 0                ; 写给 PB 的八位累计值，初始 00H 让数据灯全灭。
DATA ENDS

CODE SEGMENT
    ; ASSUME 给汇编器声明段寄存器用途。下面的指令才实际设置 SS:SP 与 DS。
    ASSUME CS:CODE, DS:DATA, SS:SSTACK
START:
    CLI
    MOV AX,SSTACK
    MOV SS,AX
    MOV SP,OFFSET STACK_TOP   ; 栈从末端向低地址增长，压入一个字会先把 SP 减 2。
    MOV AX,DATA
    MOV DS,AX                    ; 此后普通变量访问使用 DATA 段。
; -- 8255 并行接口 --
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE
; ===== 用户初始化 USER INIT（此时仍关中断） =====
    MOV LED_VALUE,0
    XOR AL,AL                 ; 把首个灯码 00H 放进 AL，再写到 PB。
    CALL PPI_WRITE_PB
    MOV AX,4800H  ; 设初值 N，18.432 kHz 下 N 为 18432 时正好一秒。
    CALL PIT_MODE3  ; 配置计数器 0 的方式 3，OUT0 上升沿接 MIR6。
    CALL PIC_INSTALL          ; OUT0 方波已启动。此时安装向量和设置 IRQ 屏蔽，再由 STI 开中断。
    STI

; ===== 主循环 MAIN =====
MAIN:
    CALL PIC_TAKE6  ; 读取并清空 MIR6 计数，以免重复处理同一拍。
    OR AL,AL                  ; AL 内容不变。检测本轮有没有取到定时事件。
    JZ MAIN                   ; AL=0，没有新一拍，继续等 OUT0 上升沿。
    ADD LED_VALUE,AL  ; LED 显示二进制结果，有几拍加几，FFH 后回到 00H。
    MOV AL,LED_VALUE
    CALL PPI_WRITE_PB
    JMP MAIN

; -- 8255 并行接口 --
; 8255接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1，寄存器间隔为2。
; IOW#接WR，IOR#接RD，CS接PPI_BASE对应的IOY；代码基址与实际片选必须一致。
; PA/PB/PC方向要与接线相符；89H适合键盘数码管，90H适合PA读开关或EOC。

PPI_SET_MODE:
    ; AL输入方式控制字，返回保持AL、占用DX；重写方式字会清输出锁存，必要时重新输出。
    ; 这里的端口号大于 FFH，先装入 DX，再用 OUT DX,AL 写一个字节。
    MOV DX,PPI_CTRL
    OUT DX,AL
    RET

PPI_READ_PA:
    ; 返回AL=PA输入值，占用DX；调用前应将PA设为输入。
    MOV DX,PPI_PA
    IN AL,DX
    RET

PPI_READ_PC:
    ; 返回AL=PC读值；只把配置为输入的位作为外部输入信号解释。
    ; 本入口会把DX改为相应端口地址，调用者需要时自行保存DX。
    ; 例如读取键盘行值后可用 AND AL,0FH 提取 PC0～PC3。
    MOV DX,PPI_PC
    IN AL,DX
    RET

PPI_WRITE_PA:
    ; AL输入PA输出值，返回保持AL、占用DX；数码管接法中PA控制位选。
    MOV DX,PPI_PA
    OUT DX,AL
    RET

PPI_WRITE_PB:
    ; AL输入PB输出值，返回保持AL、占用DX；PB可接数据灯或数码管段选。
    MOV DX,PPI_PB
    OUT DX,AL
    RET

PPI_WRITE_PC:
    ; AL输入PC输出值，只有配置为输出的位才驱动外部引脚。
    ; 返回保持AL，DX改为PC端口地址。
    MOV DX,PPI_PC
    OUT DX,AL
    RET
; -- 8254 定时计数器 --
; 8254接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1。
; IOW#接WR，IOR#接RD；CS接PIT_BASE对应的IOY。读OUT状态时RD线必须连接。
; 常用接法：18.432kHz接CLK0，GATE0保持高；需要中断时OUT0接选定的系统MIR6或MIR7。

PIT_MODE0:
    ; AX输入计数器0初值；方式0在计满时使OUT0由低变高，一次完成后需重新装数。
    ; 重新写方式0会把OUT0拉低；18.432kHz输入配4800H，约1秒后计满。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX                    ; 保存初值，空出 AL 写控制字。
    MOV AL,30H                   ; 计数器 0、先低后高、方式 0、二进制计数。
    JMP SHORT PIT_LOAD

PIT_MODE3:
    ; AX输入方式3初值，可用2～65535；写入0代表65536。
    ; 方式3连续输出方波；输入18.432kHz、初值4800H时，一个完整输出周期为1秒。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX
    MOV AL,36H                   ; D3～D1 为 011，选择方式 3，输出周期 N 除以 CLK0 频率。
; 两种方式共用的写入步骤。入口 AL 是控制字，BX 是计数初值。
PIT_LOAD:
    PUSH DX
    PUSHF
    CLI                          ; 控制字和初值连续写入，保护这组 I/O 次序。
    MOV DX,PIT_CTRL
    OUT DX,AL
    MOV DX,PIT_CNT0
    MOV AX,BX
    OUT DX,AL               ; 先写初值低8位，因控制字指定先低字节后高字节。
    MOV AL,AH
    OUT DX,AL               ; 再写初值高8位，完成一次16位初值装入。
    MOV AX,BX                    ; 重新装入原 AX，之前 AL 已用于写高字节。
    POPF                         ; 恢复调用前的 FLAGS，包括 IF。
    POP DX
    POP BX
    RET

PIT_OUT0:
    ; 读取计数器0状态，AL返回00H代表OUT低、80H代表OUT高。
    ; 应先配置计数器0，并接好RD读信号；查询状态也需要有效栈。
    ; 返回时保持DX、AH和FLAGS；只有AL用于交付OUT状态。
    PUSH DX
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    MOV AL,0E2H             ; E2H读回命令：锁存计数器0状态，下一次读计数器0端口取得状态字。
    OUT DX,AL
    MOV DX,PIT_CNT0
    IN AL,DX
    AND AL,80H                ; 仅保留状态字 D7。POPF 会还原原 ZF，调用者要另作 TEST。
    POPF
    POP DX
    RET
; -- 8259 中断控制器 --
; 使用实验箱系统主 8259。MIR6、MIR7 对应的 8086 中断类型号分别是 0EH、0FH。
; PIC_MASK由主框架根据IRQ选择生成，IR4保持放行以供TDX与电脑联机通信。

PIC_INSTALL:
    ; 调用前需IF=0、栈有效、DS指向DATA；安装向量和配置控制器期间保持关中断。
    ; 安装IR6/IR7向量，清空软件事件计数，再依次写入8259初始化字和屏蔽字。
    ; 保持 AX、SI、DS 和原 IF。XOR AX,AX 会改变算术状态标志。
    PUSH AX
    PUSH SI
    MOV PIC_PENDING6,00H
    MOV PIC_PENDING7,00H

    ; 中断向量表位于 0000:0000。每项 4 字节，先存 IP 偏移，再存 CS 段址。
    ; 0EH×4=0038H，0FH×4=003CH。临时令 DS=0000H，写完再恢复。
    PUSH DS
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
    MOV AL,PIC_MASK           ; ICW 初始化结束后写 OCW1，屏蔽位为 1 时对应中断被屏蔽。
    OUT 21H,AL
    POP SI
    POP AX
    RET

PIC_IRQ6:
    ; IR6中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。
    PUSH AX
    PUSH DS
    MOV AX,DATA
    MOV DS,AX                    ; 中断时 DS 可能指向别的段，先切到 DATA。
    CMP PIC_PENDING6,0FFH
    JE PIC_IRQ6_DONE
    INC PIC_PENDING6
PIC_IRQ6_DONE:
    POP DS
    POP AX
    IRET                         ; 恢复硬件入栈的 IP、CS、FLAGS。

PIC_IRQ7:
    ; IR7中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。
    PUSH AX
    PUSH DS
    MOV AX,DATA
    MOV DS,AX                    ; 先切到 DATA，退出前恢复原 DS。
    CMP PIC_PENDING7,0FFH
    JE PIC_IRQ7_DONE
    INC PIC_PENDING7
PIC_IRQ7_DONE:
    POP DS
    POP AX
    IRET                         ; 自动 EOI 由 8259 完成，IRET 恢复 CPU 的中断现场。

PIC_TAKE6:
    ; DS应指向DATA、栈有效；AL返回已累计的IR6事件数，并将该计数清零。
    ; 保持AH及FLAGS，包括调用前的IF；取数和清零在同一个关中断区间内完成。
    ; 保护相邻的读、清零两步，以免中间被 ISR 加数后又误清掉。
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
    IN AL,21H                    ; 读当前中断屏蔽字。
    OR AL,0C0H                   ; 置位 IR6、IR7 对应的 D6、D7，其他位保留。
    OUT 21H,AL                   ; 写回屏蔽字。
    POP AX
    POPF
    RET

CODE ENDS
END START
