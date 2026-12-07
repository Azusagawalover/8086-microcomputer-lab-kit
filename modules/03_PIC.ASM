; 8259 中断及事件计数

; 上箱与读代码
; 接线  事件源接系统 MIR6 或 MIR7，例如 KK1+、8254 OUT0 或 ADC EOC。每个输入只接一个信号源。
; 思路  STI 前装向量、设屏蔽字。自动 EOI 的 ISR 累加事件次数，主循环用 PIC_TAKE6/7 取数并清零。
; 测试  将 KK1+ 接 MIR7，用主循环读取 PIC_TAKE7，检查一次有效沿是否产生一次事件。

; PIC_INSTALL 由核心在各部件初始化后、STI前调用，要求DS指向DATA、堆栈可用、IF=0。系统8259使用20H/21H，装0000:0038H和0000:003CH处的向量，对应MIR6与MIR7。ICW4=03H已启用自动EOI，ISR以IRET结束。屏蔽字AFH放行IR4/6，6FH放行IR4/7，2FH放行IR4/6/7。IR4保留给系统串口。中断程序只对相应的字节计数加1并在255饱和；主循环调PIC_TAKE6/7一次取走AL中的0～255个事件。PIC_STOP在退出前屏蔽IR6/7，保留其它屏蔽位与原IF。它不恢复向量或清除软件计数；安装一次即可开始。高频或长时间关中断时，8259可能合并多个沿，软件计数代表实际服务的中断次数。

; ===== MAIN 调用示例 =====
; KK1+ 接系统 MIR7，每有一次中断就把 PB 数据灯的二进制累计值加一。
; 选 01_PPI，PPI_BASE=0600H、PPI_CONTROL=80H。设 PIC_MASK EQU 6FH，放行 IR4 和 IR7。
; DATA 区添加 IRQ_TOTAL DB 0。在 INIT 中配好 8255，把 IRQ_TOTAL 清零并写入 PB。
; DS 指向 DATA 且栈可用时，保持 CLI，CALL PIC_INSTALL，然后 STI 进入 MAIN。
; 拼装骨架已安排 PIC_INSTALL 和 STI，手工写骨架时按这个顺序调用。
;
; MAIN:
;     CALL PIC_TAKE7         ; AL = 当前积攒的 IR7 事件数，取完清零
;     OR AL,AL
;     JZ MAIN                ; AL=0，这轮无事件
;     ADD IRQ_TOTAL,AL       ; 累加整批次数，8 位计数按 256 循环
;     MOV AL,IRQ_TOTAL
;     CALL PPI_WRITE_PB
;     JMP MAIN
;
; 接 MIR6 时改用 PIC_TAKE6 和 PIC_MASK=0AFH。两路都用时设 2FH，分别取数。
; 程序结束前可 CALL PIC_STOP 屏蔽 IR6/IR7。PIC_IRQ6、PIC_IRQ7 由硬件按向量进入并 IRET。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
; PIC_MASK 由骨架生成，作为 OCW1 写入 21H。D0～D7 对应 IR0～IR7，1 屏蔽，0 放行。


; ========== DATA ==========
PIC_PENDING6 DB 00H      ; IR6 已服务、主程序尚未取走的事件数，取值 0～255。
PIC_PENDING7 DB 00H      ; IR7 独立计数，由 PIC_IRQ7 增加、PIC_TAKE7 取走并清零。

; ========== INIT ==========


; ========== PROC ==========
; 使用实验箱的系统主 8259，中断源接系统 MIR6/MIR7，中断类型号分别为 0EH/0FH。
; PIC_MASK由主框架根据IRQ选择生成，IR4保持放行以供TDX与电脑联机通信。

PIC_INSTALL:
    ; 调用前需IF=0、栈有效、DS指向DATA；安装向量和配置控制器期间保持关中断。
    ; 安装IR6/IR7向量，清空软件事件计数，再依次写入8259初始化字和屏蔽字。
    ; 保持AX、SI、DS与原IF状态；XOR AX,AX 会改变算术状态标志。
    PUSH AX
    PUSH SI
    MOV PIC_PENDING6,00H
    MOV PIC_PENDING7,00H

    ; 中断向量表从 0000:0000 开始，每个表项占 4 字节，先偏移 IP，再段址 CS。
    ; 0EH×4=0038H，0FH×4=003CH。临时把 DS 切到 0000H，写完再恢复。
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
    MOV AL,PIC_MASK         ; ICW 初始化序列之后写 OCW1，决定哪些 IRQ 能被响应。
    OUT 21H,AL
    POP SI
    POP AX
    RET

PIC_IRQ6:
    ; IR6中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。
    ; 中断发生时 DS 可能指向别处，先切到 DATA 才能访问 PIC_PENDING6。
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
    IRET                    ; 从中断栈帧取回 IP、CS 和 FLAGS，回到被中断的位置。

PIC_IRQ7:
    ; IR7中断入口：把待处理事件加1，到255后保持255，避免计数回绕到0。
    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。
    PUSH AX
    PUSH DS
    MOV AX,DATA
    MOV DS,AX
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
    ; 如果 ISR 在读完之后、清零之前增加计数，新事件就会被这次清零覆盖。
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
    IN AL,21H               ; 读当前屏蔽寄存器。
    OR AL,0C0H              ; 11000000B 置 D7、D6 为 1，保留其他位。
    OUT 21H,AL              ; 写回屏蔽寄存器，停止响应 IR6、IR7。
    POP AX
    POPF
    RET
