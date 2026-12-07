; ADC0809查询EOC完成

; 上箱与读代码
; 接线  沿用 06_ADC 的基本接法，另接 ADC EOC→8255 PA7，控制字 90H 使 PA 为输入。
; 思路  ADC_SAMPLE_POLL 启动后先等 EOC 低、再等高，完成后从 ADC 读值到 AL。
; 测试  调整模拟输入并检查采样值。若等待卡住，检查 EOC 接线、PA7 方向和 ADC 时钟。

; ===== MAIN 调用示例 =====
; 查询采样并把结果送灯：同时使用 06_ADC、01_PPI。ADC EOC 接 PA7，PB 接 LED。
; 先写入 90H 设 PA 输入、PB 输出。片选可选 ADC→IOY1、8255→IOY0。
; MAIN:
;     CALL ADC_SAMPLE_POLL    ; 扫到 EOC 低再高后读 ADC，返回 AL=采样码
;     CALL PPI_WRITE_PB       ; 把该字节送到 PB 的八只 LED
;     JMP MAIN

; 依赖adc和ppi。EOC接8255 PA7，PPI须设置PA为输入，例如方式0控制字90H使PA输入、PB/PC输出。与PA输出的数码管位选/键盘列扫描不能同时使用这套端口方向。调用ADC_SAMPLE_POLL会启动一次转换，先等EOC从高到低，再等低到高，最后返回AL采样值，其他通用寄存器保留，标志位会改变。程序没有超时，若停在ADC_WAIT_BUSY或ADC_WAIT_DONE，应检查EOC、PA7方向、ADC时钟、片选和启动写信号。软件轮询若始终错过短低电平也可能停在等待忙状态，需要上箱观察。延时与查询模式应屏蔽EOC接入的IRQ，避免意外进入旧中断。

; 依赖模块：adc、ppi
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
ADC_EOC_MASK EQU 80H   ; 10000000B，仅取 PA7 上的 EOC 电平。

; ========== DATA ==========


; ========== INIT ==========


; ========== PROC ==========
; 附加接线：ADC EOC接8255 PA7，先将整个PA口设置为输入。
; ADC_SAMPLE_POLL通过EOC等待一次完整转换，AL返回采样值，保持其他通用寄存器。
; 先等待EOC变低，再等待变高，避免误认上一次完成电平；会改FLAGS，等待循环未设超时。
; 数码管和矩阵键盘需要PA输出；同一个8255的PA输入查询方式与该接法存在方向冲突。
ADC_SAMPLE_POLL:
    CALL ADC_START
    PUSH DX
    MOV DX,PPI_PA   ; 等待期间读取 8255 的 PA，PPI_PA 由 01_PPI 定义。
; TEST 只更新标志位。PA7 为 0 时 ZF=1，其余七位不影响判断。
ADC_WAIT_BUSY:
    IN AL,DX
    TEST AL,ADC_EOC_MASK
    JNZ ADC_WAIT_BUSY   ; ZF=0 表示 EOC 仍为高。继续等，读到低就进入下一段。
; 已确认本轮出现过低电平，此处等待转换完成。
ADC_WAIT_DONE:
    IN AL,DX
    TEST AL,ADC_EOC_MASK
    JZ ADC_WAIT_DONE   ; ZF=1 表示 EOC 仍为低。继续等，读到高即可取样。
    POP DX
    CALL ADC_READ   ; 切换到 ADC 的数据端口，返回 AL 中的本轮采样码。
    RET
