; DAC样点输出与四种波形步进

; 上箱与读代码
; 接线  实验箱 D/A 单元（TLC7528）CS 随 DAC_BASE 选 IOY，XD0～XD7→D0～D7，IOW#→WR，OUT→示波器。
;       用 TDX 虚拟示波器时，辅助 ADC 需用 IOY3，D/A 选另一个空闲 IOY。
; 思路  DAC_WRITE 用 AL 传一个样点。各 STEP 入口输出一个样点并更新状态，主循环决定调用间隔。
; 测试  在主循环等间隔调用一个步进过程，用示波器检查样点顺序和周期。

; ===== MAIN 调用示例 =====
; 连续输出锯齿波：先让 DS 指向 DATA，将本模块 INIT 放在进入 MAIN 之前。
; D/A 的 CS 可接 IOY0，此时 DAC_BASE=0600H。DAC OUT 接示波器输入。
; MAIN:
;     CALL DAC_SAW_STEP       ; 输出一个样点，并更新下次要输出的值
;     MOV CX,2000H            ; 每个样点保持一段时间，数值越大，波形变化越慢
; DAC_SAMPLE_HOLD:
;     LOOP DAC_SAMPLE_HOLD
;     JMP MAIN
; 换成 DAC_SQUARE_STEP、DAC_TRIANGLE_STEP、DAC_STAIR_STEP 可分别输出方波、三角波、阶梯波。
; 固定输出时可在 MAIN 执行 MOV AL,80H，然后 CALL DAC_WRITE。AL 是 0～255 的数字码。

; DAC自定义默认06C0H对应IOY3，波形例程用0600H对应IOY0，XD0~7接D0~7，IOW#接WR。DAC_WRITE把AL作为0~255样点输出，保留全部通用寄存器。四个STEP入口各自只输出一个样点并更新独立状态，保留通用寄存器，可能改变标志位。需先初始化DS和此模块状态，主循环决定调用哪个STEP以及调用间隔。默认幅度代码范围0~255，锯齿每次加1，方波两端交替，三角端点不重复，阶梯参数DAC_STAIR_LEVELS表示含0和255的平台总数，范围2~256，默认6。变量是共享可变状态，若主循环和中断都调用同一个STEP，调用方必须安排互斥；推荐只在主循环输出，中断只改模式标志。软件延时不能直接换算成精确周期，数字代码也不能直接当作实测电压。使用板载 ADC 辅助观察波形时，DAC OUT接ADC IN0，ADC CS接IOY3、A/B/C接GND、CLK接1MHz，数据与读写线接总线。若同时通过ADC模块采样同一ADC，应统一ADC_BASE及控制权，不能同时让软件示波器和主程序无协调地启动转换。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
DAC_IO_PORT EQU DAC_BASE   ; 样点写端口，DAC_BASE 由骨架按实际 IOY 片选定义。
DAC_STAIR_LEVELS EQU 6   ; 阶梯波每轮的总级数，包含 0 和 255，允许 2～256 级。

; ========== DATA ==========
DAC_SAW_VALUE DB 0   ; 下次锯齿波输出的样点，逐次加 1。
DAC_SQUARE_VALUE DB 0   ; 下次方波输出的样点，只在 00H、FFH 之间切换。
DAC_TRI_VALUE DB 0   ; 下次三角波输出的样点，范围 0～255。
DAC_TRI_DOWN DB 0   ; 三角波的方向标志，0 上升，1 下降。
DAC_STAIR_INDEX DW 0   ; 下次阶梯的索引，从 0 开始。用字保存索引，递增后可与 256 比较。

; ========== INIT ==========
    ; 启动时重置每种波形的进度。切换波形后要从头开始时，可以单独重置该波形的状态。
    MOV DAC_SAW_VALUE,0
    MOV DAC_SQUARE_VALUE,0
    MOV DAC_TRI_VALUE,0
    MOV DAC_TRI_DOWN,0
    MOV DAC_STAIR_INDEX,0

; ========== PROC ==========
; 接线：DAC的CS接DAC_BASE对应的IOY，XD0～XD7接D0～D7，IOW#接WR。
; DAC_WRITE输入AL=0～255样点，写入后保持全部通用寄存器，包括AL。
DAC_WRITE:
    PUSH DX
    MOV DX,DAC_IO_PORT
    OUT DX,AL   ; 把当前 AL 的数字码写入 D/A 单元，保持到下次写入。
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
    INC DAC_SAW_VALUE   ; 变量是字节，FFH 加 1 后自然回到 00H。
    POP AX
    RET

; 矩形波样点在0和255之间交替；主循环的保持时间决定高、低电平宽度。
DAC_SQUARE_STEP:
    PUSH AX
    MOV AL,DAC_SQUARE_VALUE
    CALL DAC_WRITE
    NOT AL   ; 逐位取反，在 00H 与 FFH 间切换。
    MOV DAC_SQUARE_VALUE,AL
    POP AX
    RET

; 三角波从0逐步升至255，再经254逐步降至0，然后重新上升。
; 上下端点各输出一次，转向后先改变一个幅值，避免端点被额外重复保持。
DAC_TRIANGLE_STEP:
    PUSH AX
    MOV AL,DAC_TRI_VALUE
    CALL DAC_WRITE
    ; 当前样点已输出，下面只计算下次输出的方向和样点。
    CMP DAC_TRI_DOWN,0
    JNE DAC_TRI_DESCEND
    CMP AL,0FFH
    JNE DAC_TRI_INCREMENT
    ; 到达 255 后改为下降，下一点直接取 254。
    MOV DAC_TRI_DOWN,1
    DEC AL
    JMP DAC_TRI_SAVE
DAC_TRI_INCREMENT:
    INC AL
    JMP DAC_TRI_SAVE
; 降到 0 后改为上升，下一点直接取 1。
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
    MUL BX   ; 用无符号乘法算索引 × 255，乘积存入 DX:AX。
    MOV BX,DAC_STAIR_LEVELS-1
    DIV BX   ; DX:AX 除以级数减 1，整数商在 AX，余数在 DX。AL 就是样点。
    CALL DAC_WRITE
    INC DAC_STAIR_INDEX
    CMP DAC_STAIR_INDEX,DAC_STAIR_LEVELS
    JB DAC_STAIR_READY   ; 递增后的索引仍在范围内，直接返回。
    MOV DAC_STAIR_INDEX,0
DAC_STAIR_READY:
    POP DX
    POP BX
    POP AX
    RET
