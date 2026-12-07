; 8255 并行接口

; 上箱与读代码
; 接线  CS 随 PPI_BASE 选择 IOY。系统 XD0～XD7→D0～D7、XA1/XA2→A0/A1、IOW#/IOR#→WR/RD。
; 思路  先把控制字送给 PPI_SET_MODE，再按方向调用读写过程。读值和待写值都经 AL 传递。
; 测试  用 90H 配置 8255，拨动接 PA 的开关，检查 PB 数据灯能否显示读值。

; PPI_BASE 随片选填写，IOY0=0600H、IOY1=0640H、IOY2=0680H、IOY3=06C0H。XD0～XD7→D0～D7，XA1→A0，XA2→A1，IOW#→WR，IOR#→RD；寄存器偏移依次是0、2、4、6。PPI_CONTROL 常用80H（A/B/C全输出）、89H（A/B输出，C全输入）、90H（A输入，B/C输出）。重写方式控制字会清输出锁存，应重新写入期望的输出值。读端口返回AL，所有入口占用DX。

; ===== MAIN 调用示例 =====
; 把开关状态送到数据灯。K0～K7 接 PA0～PA7，PB0～PB7 接数据灯。
; EQU 区设 PPI_BASE EQU 0600H（CS 接 IOY0）、PPI_CONTROL EQU 90H（PA 输入、PB 输出）。
; MAIN 前执行本片段 INIT，把 PPI_CONTROL 经 AL 传给 PPI_SET_MODE。
;
; MAIN:
;     CALL PPI_READ_PA       ; AL = PA 上读到的八位开关值
;     CALL PPI_WRITE_PB      ; 直接把 AL 写向数据灯
;     JMP MAIN
;
; 读矩阵键盘行时用 PPI_READ_PC。例如 89H 下可读 PC0～PC3，再用 AND AL,0FH 取低四位。
; 输出时先把位选、段码或灯值放进 AL，再调 PPI_WRITE_PA、PPI_WRITE_PB 或 PPI_WRITE_PC。
; 端口对应位须设为输出，例如 89H 可输出 PA/PB，80H 则让 PA/PB/PC 都能输出。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
; PPI_BASE 由骨架按 8255 片选给出。例如 CS 接 IOY0 时，下面四个地址为 0600H、0602H、0604H、0606H。
PPI_PA   EQU PPI_BASE+00H  ; A 口地址，用于位选输出或开关／EOC 输入。
PPI_PB   EQU PPI_BASE+02H  ; B 口地址，常用于输出数码管段码或数据灯值。
PPI_PC   EQU PPI_BASE+04H  ; C 口地址，高、低四位的输入输出方向可以分别设定。
PPI_CTRL EQU PPI_BASE+06H  ; 控制口地址，方式控制字写入这里。

; ========== DATA ==========


; ========== INIT ==========
    ; PPI_CONTROL 由骨架给出。方式 0 的控制字中，D7=1，D6～D5、D2 都为 0。
    ; D4、D3、D1、D0 分别设置 PA、PC 高四位、PB、PC 低四位，1 输入，0 输出。
    ; 例如 89H 让 C 口全输入，81H 仅让 C 口低四位输入，两种都让 A/B 口输出。
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE

; ========== PROC ==========
; 8255接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1，寄存器间隔为2。
; IOW#接WR，IOR#接RD，CS接PPI_BASE对应的IOY；代码基址与实际片选必须一致。
; PA/PB/PC方向要与接线相符；89H适合键盘数码管，90H适合PA读开关或EOC。

PPI_SET_MODE:
    ; AL输入方式控制字，返回保持AL、占用DX；重写方式字会清输出锁存，必要时重新输出。
    ; 这些端口地址超过 0FFH，先送到 DX，再用 OUT DX,AL 写一个字节。
    MOV DX,PPI_CTRL
    OUT DX,AL
    RET

PPI_READ_PA:
    ; 返回AL=PA输入值，占用DX；调用前应将PA设为输入。
    ; 读取的是 PA 的八位值。只查接在 PA7 的 EOC 时，调用者用 TEST AL,80H。
    MOV DX,PPI_PA
    IN AL,DX
    RET

PPI_READ_PC:
    ; 返回AL=PC读值；只把配置为输入的位作为外部输入信号解释。
    ; 本入口会把DX改为相应端口地址，调用者需要时自行保存DX。
    ; 例如键盘行线只接 PC0～PC3，调用者可用 AND AL,0FH 留下这四位。
    MOV DX,PPI_PC
    IN AL,DX
    RET

PPI_WRITE_PA:
    ; AL输入PA输出值，返回保持AL、占用DX；数码管接法中PA控制位选。
    ; 写入的位选电平由接线解释。本实验的低有效位选用 0FEH 选中 X1。
    MOV DX,PPI_PA
    OUT DX,AL
    RET

PPI_WRITE_PB:
    ; AL输入PB输出值，返回保持AL、占用DX；PB可接数据灯或数码管段选。
    ; 数码管需要调用者先准备段码，例如显示 1 的段码是 06H。
    MOV DX,PPI_PB
    OUT DX,AL
    RET

PPI_WRITE_PC:
    ; AL输入PC输出值，只有配置为输出的位才驱动外部引脚。
    ; 返回保持AL，DX改为PC端口地址。
    MOV DX,PPI_PC
    OUT DX,AL
    RET
