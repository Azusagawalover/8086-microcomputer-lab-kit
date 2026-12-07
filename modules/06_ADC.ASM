; ADC0809启动、读取与延时采样

; 上箱与读代码
; 接线  ADC CS 随 ADC_BASE 选择 IOY。XD0～XD7→D0～D7，IOW#/IOR#→WR/RD，1 MHz→CLK。
;       固定 IN0 时 A/B/C 各接 GND，ADJ→IN0。
; 思路  ADC_START 向 ADC 端口写字节触发转换，确认完成后 ADC_READ 从同一端口读 AL。延时版封装在 ADC_SAMPLE_DELAY。
; 测试  将板上的可调模拟输入接 ADC，调整电压，检查采样码是否随输入变化。

; ===== MAIN 调用示例 =====
; 延时采样并把结果送灯：同时使用 01_PPI，先配置 PB 为输出（如 90H），PB 接 LED。
; 示例片选可选 ADC→IOY1、8255→IOY0，分别配置 ADC_BASE=0640H、PPI_BASE=0600H。
; MAIN:
;     CALL ADC_SAMPLE_DELAY   ; 启动一次转换，等待后返回 AL=00H～FFH
;     CALL PPI_WRITE_PB       ; 直接用 AL 里的采样码更新 LED
;     JMP MAIN
; 若用 EOC 中断，另接 EOC→MIR6，装 03_PIC 并放行 IR6。
; 使用中断采样时，在开始新一轮前调用 PIC_TAKE6 取走已有待处理事件，然后 CALL ADC_START。
; 等待期间用 PIC_TAKE6 取完成事件，确认本轮完成后 CALL ADC_READ，把 AL 送显示。

; 接线按实验四。ADC CS接所选IOY，自定义默认0680H对应IOY2，A/D例程用0640H对应IOY1。XD0~7接D0~7，IOW#/IOR#分别接WR/RD，CLK接系统1MHz，A/B/C接GND选择IN0，IN0接ADJ。写入01H用于产生写启动脉冲，通道由A/B/C引脚选择。ADC_START保留所有通用寄存器，ADC_READ返回AL并保留AH和其他通用寄存器，ADC_SAMPLE_DELAY返回AL并保留其他通用寄存器。调用前需有有效堆栈。ADC_DELAY_COUNT必须为1~65535，软件等待需按实验箱速度验证。若EOC接MIR6而采用延时或查询，应屏蔽IR6并保留系统通信IR4。采用EOC中断时先装向量，主循环清完成标志后启动，收到IRQ后由主循环PIC_TAKE6取事件，再调用ADC_READ得到结果。必须防止首次EOC初始高电平引起的旧请求被当作本轮完成。此模块不安装中断服务程序。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
; ADC_BASE 由骨架定义，须对应 ADC 的 CS 接线，例如 IOY1 为 0640H。
ADC_IO_PORT EQU ADC_BASE   ; 启动写和结果读共用这个地址，由读写信号区分。
ADC_DELAY_COUNT EQU 0FFFFH   ; 延时版装入 CX 的循环次数，FFFFH 等于 65535。

; ========== DATA ==========


; ========== INIT ==========


; 本模块只用端口和寄存器，DATA、INIT 两区没有需要加入的内容。

; ========== PROC ==========
; 接线：ADC的CS接ADC_BASE对应的IOY，XD0～XD7接D0～D7。
; IOW#/IOR#接WR/RD；CLK接系统1MHz；A/B/C接GND选择IN0；IN0接电位器ADJ。
; 模拟通道由A/B/C三根硬件地址线选择；向数据端口写字节只产生本次启动信号。
; ADC_START启动一次转换，无参数和返回值，保持全部通用寄存器。
ADC_START:
    PUSH AX
    PUSH DX
    MOV DX,ADC_IO_PORT
    MOV AL,01H   ; 选 IN0 靠 A/B/C 接线。这里装入一个用于启动写操作的字节。
    OUT DX,AL
    POP DX
    POP AX
    RET

; ADC_READ返回AL=8位转换结果，保持AH及其他通用寄存器。
; 应先用延时、EOC查询或完成中断确认转换结束，再调用此读取过程。
ADC_READ:
    PUSH DX
    MOV DX,ADC_IO_PORT
    IN AL,DX   ; 读到 00H～FFH 的采样码并作为返回值，AH 保留。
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
    LOOP ADC_DELAY_LOOP   ; 每次将 CX 减 1，直到 CX 为 0。
    POP CX
    CALL ADC_READ
    RET
