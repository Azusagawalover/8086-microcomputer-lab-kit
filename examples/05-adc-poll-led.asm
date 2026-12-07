; 8086 教学例程：查询 ADC0809 后显示采样结果

; 上箱与读代码
; 功能  查询 EOC 确认 ADC0809 完成，再用数据灯显示采样码。
; 接线  8255 CS→IOY0（0600H），ADC0809 CS→IOY1（0640H）。
; 总线  XD0～XD7、IOW#/IOR# 分接两片的 D0～D7、WR/RD，8255 另接 XA1/XA2→A0/A1。
;       ADC A/B/C 各接 GND 选 IN0，ADJ→IN0，系统 1 MHz→ADC CLK。
;       8255 用 90H。ADC EOC→8255 PA7，PB0～PB7→数据灯 D0～D7。
; 思路  ADC_SAMPLE_POLL 启动后用 80H 掩码看 PA7，先等 EOC 变低、再等变高，读 AL 后送 PB。
; 测试  转 ADJ 看灯码。若卡在原值，先查 EOC→PA7、PA 输入方向和 ADC 时钟。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
PPI_BASE EQU 0600H ; 芯片 CS 接系统 IOY0
ADC_BASE EQU 0640H ; 芯片 CS 接系统 IOY1
PPI_CONTROL EQU 90H  ; 8255 方式 0，PA 输入，PB、PC 输出。

; -- 8255 并行接口 --
PPI_PA   EQU PPI_BASE+00H  ; 0600H，A 口。S09 从 PA7 读 EOC。
PPI_PB   EQU PPI_BASE+02H  ; 0602H，B 口。本例用它驱动八只数据灯。
PPI_PC   EQU PPI_BASE+04H  ; 0604H，C 口。供通用 PC 读写子程序取地址。
PPI_CTRL EQU PPI_BASE+06H  ; 0606H，控制口。写方式字来配置各口方向。
; -- ADC0809 模数转换 --
ADC_IO_PORT EQU ADC_BASE  ; 0640H，写时启动 ADC，读时取转换结果。
ADC_DELAY_COUNT EQU 0FFFFH  ; 保留给 ADC_SAMPLE_DELAY 的软件循环次数。
; -- ADC0809 查询采样 --
ADC_EOC_MASK EQU 80H  ; 10000000B，只检查 PA 的最高一位 PA7。

SSTACK SEGMENT STACK
    DW 128 DUP(?)  ; 为 CALL、PUSH 和中断预留 128 个字的堆栈。
STACK_TOP LABEL WORD  ; 栈顶偏移。第一次压栈时，SP 先减 2。
SSTACK ENDS

DATA SEGMENT
CORE_ANCHOR DB 0  ; 生成器保留的数据段占位字节。
; ===== 用户变量 USER DATA =====

DATA ENDS

CODE SEGMENT
    ASSUME CS:CODE, DS:DATA, SS:SSTACK
START:
    CLI  ; 先禁止可屏蔽中断，准备设置堆栈和外设。
    MOV AX,SSTACK
    MOV SS,AX
    MOV SP,OFFSET STACK_TOP  ; 与上面的 SS 一起指定运行时栈顶。
    MOV AX,DATA
    MOV DS,AX  ; 装入 DATA 段地址，供后续直接访问变量。
; -- 8255 并行接口 --
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE  ; 把 AL 中的 90H 写到 8255 控制口。
; ===== 用户初始化 USER INIT（此时仍关中断） =====

    STI  ; 初始化结束，重新开放可屏蔽中断。

; ===== 主循环 MAIN =====
; 查询过程在同一轮等到 EOC 先低后高，再把返回的采样码原样送到 PB。
MAIN:
    CALL ADC_SAMPLE_POLL  ; 启动一次转换，等 EOC 先变低再变高，采样码读入 AL。
    CALL PPI_WRITE_PB  ; 把结果送到 PB，EOC 接 PA7，8255 选 90H。
    JMP MAIN

; -- 8255 并行接口 --
; 8255接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1，寄存器间隔为2。
; IOW#接WR，IOR#接RD，CS接PPI_BASE对应的IOY；代码基址与实际片选必须一致。
; PA/PB/PC方向要与接线相符；89H适合键盘数码管，90H适合PA读开关或EOC。

PPI_SET_MODE:
    ; AL输入方式控制字，返回保持AL、占用DX；重写方式字会清输出锁存，必要时重新输出。
    MOV DX,PPI_CTRL  ; 方式字写控制寄存器，和 PA、PB、PC 的数据口地址分开。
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
    MOV DX,PPI_PC
    IN AL,DX
    RET

PPI_WRITE_PA:
    ; AL输入PA输出值，返回保持AL、占用DX；数码管接法中PA控制位选。
    MOV DX,PPI_PA
    OUT DX,AL
    RET

; 本例的点灯入口，调用前应将 PB 配置为输出。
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
; -- ADC0809 模数转换 --
; 接线：ADC的CS接ADC_BASE对应的IOY，XD0～XD7接D0～D7。
; IOW#/IOR#接WR/RD；CLK接系统1MHz；A/B/C接GND选择IN0；IN0接电位器ADJ。
; 模拟通道由A/B/C三根硬件地址线选择；向数据端口写字节只产生本次启动信号。
; ADC_START启动一次转换，无参数和返回值，保持全部通用寄存器。
ADC_START:
    PUSH AX
    PUSH DX
    MOV DX,ADC_IO_PORT
    MOV AL,01H  ; 写这个字节用来产生启动信号，A/B/C 引脚决定通道。
    OUT DX,AL
    POP DX
    POP AX
    RET

; ADC_READ返回AL=8位转换结果，保持AH及其他通用寄存器。
; 应先用延时、EOC查询或完成中断确认转换结束，再调用此读取过程。
; 读同一个 I/O 地址取 8 位采样码，AL 的范围是 00H～FFH。
ADC_READ:
    PUSH DX
    MOV DX,ADC_IO_PORT
    IN AL,DX
    POP DX
    RET

; ADC_SAMPLE_DELAY依次启动、等待、读取，返回AL=采样值，保持其他通用寄存器。
; ADC_DELAY_COUNT是软件循环次数，实际等待时间需要根据实验箱执行速度核对。
; 若EOC还连着MIR6，采用延时或查询方式时应屏蔽该ADC完成中断，避免额外响应。
ADC_SAMPLE_DELAY:
    CALL ADC_START
    PUSH CX
    MOV CX,ADC_DELAY_COUNT
ADC_DELAY_LOOP:
    LOOP ADC_DELAY_LOOP  ; 每次 CX 减 1，直到 CX 为 0 再读 ADC。
    POP CX
    CALL ADC_READ
    RET
; -- ADC0809 查询采样 --
; 附加接线：ADC EOC接8255 PA7，先将整个PA口设置为输入。
; ADC_SAMPLE_POLL通过EOC等待一次完整转换，AL返回采样值，保持其他通用寄存器。
; 先等待EOC变低，再等待变高，避免误认上一次完成电平；会改FLAGS，等待循环未设超时。
; 数码管和矩阵键盘需要PA输出；同一个8255的PA输入查询方式与该接法存在方向冲突。
ADC_SAMPLE_POLL:
    CALL ADC_START
    PUSH DX
    MOV DX,PPI_PA
; TEST 只更新标志位，PA0～PA6 的输入不影响这里的分支。
ADC_WAIT_BUSY:
    IN AL,DX
    TEST AL,ADC_EOC_MASK
    JNZ ADC_WAIT_BUSY  ; 位 7 为 1，ZF=0。继续等到读到忙状态的低电平。
ADC_WAIT_DONE:
    IN AL,DX
    TEST AL,ADC_EOC_MASK
    JZ ADC_WAIT_DONE  ; 位 7 为 0，ZF=1。继续等到读到完成状态的高电平。
    POP DX
    CALL ADC_READ
    RET

CODE ENDS
END START
