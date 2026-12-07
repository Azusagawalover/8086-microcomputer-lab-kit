; 8086 教学例程：拨码开关控制 LED

; 上箱与读代码
; 功能  拨动 K0～K7，数据灯显示各位开关状态。
; 接线  8255 CS→IOY0（0600H）。K0～K7→PA0～PA7，PB0～PB7→数据灯 D0～D7。
; 总线  XD0～XD7→8255 D0～D7，XA1/XA2→A0/A1，IOW#/IOR#→WR/RD。
; 思路  写控制字 90H 设 PA 输入、PB 输出。MAIN 从 PA 读一个字节到 AL，再原样写给 PB。
; 测试  只让 PA0、PA2 为高，读值应为 05H，对应 D0、D2 点亮。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
PPI_BASE EQU 0600H ; 芯片 CS 接系统 IOY0
PPI_CONTROL EQU 90H  ; 方式 0，PA 输入接开关，PB 输出接数据灯

; -- 8255 并行接口 --
PPI_PA   EQU PPI_BASE+00H     ; PA 端口地址。8255 的 A1:A0=00 时选中。
PPI_PB   EQU PPI_BASE+02H     ; PB 端口地址。本例通过这个端口更新八位数据灯。
PPI_PC   EQU PPI_BASE+04H     ; PC 端口地址。高、低四位的输入输出方向可以分别设定。
PPI_CTRL EQU PPI_BASE+06H     ; 8255 控制口地址，方式控制字写入这里。

SSTACK SEGMENT STACK
    DW 128 DUP(?)             ; 分配 128 个字的栈空间，供 CALL、PUSH 和中断使用。
STACK_TOP LABEL WORD          ; 标记栈空间的末端地址，作为 SP 的初值。
SSTACK ENDS

DATA SEGMENT
CORE_ANCHOR DB 0              ; 通用骨架的数据段占位字节，开关值直接通过 AL 传递。
; ===== 用户变量 USER DATA =====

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
    MOV AL,PPI_CONTROL        ; 90H 的 D4=1，设 PA 输入。PB、PC 设为输出。
    CALL PPI_SET_MODE
; ===== 用户初始化 USER INIT（此时仍关中断） =====

    STI                       ; 栈和端口已配置完毕，允许可屏蔽中断。

; ===== 主循环 MAIN =====
MAIN:
    CALL PPI_READ_PA  ; 从 PA 读 K0～K7，8 位开关状态进入 AL。
    CALL PPI_WRITE_PB  ; 将 AL 原样送 PB0～PB7，D0～D7 跟随开关。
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

CODE ENDS
END START
