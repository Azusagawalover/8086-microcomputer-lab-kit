; 8086 教学例程：六位数码管扫描

; 上箱与读代码
; 功能  在六位数码管固定显示 123456。
; 接线  8255 CS→IOY0（0600H，89H）。
;       PA0～PA5→X1～X6，PB0～PB7→A、B、C、D、E、F、G、Dp。
; 总线  XD0～XD7→8255 D0～D7，XA1/XA2→A0/A1，IOW#/IOR#→WR/RD。
; 思路  初始化将 FIXED_SEG 的六个段码复制到 DIGITS，MAIN 循环调用 SEG_REFRESH 动态扫描。
; 测试  从左到右应为 123456。要换显示内容，改 FIXED_SEG 的六个段码。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
PPI_BASE EQU 0600H ; 芯片 CS 接系统 IOY0
; 方式 0。PA、PB 为输出，PC 的高四位和低四位均为输入。
PPI_CONTROL EQU 89H

; -- 8255 并行接口 --
; PA 是位选输出，PB 是段码输出。PC 和控制口继续按基址加 04H、06H 寻址。
PPI_PA   EQU PPI_BASE+00H
PPI_PB   EQU PPI_BASE+02H
PPI_PC   EQU PPI_BASE+04H
PPI_CTRL EQU PPI_BASE+06H
; -- 数码管显示 --
; 每位点亮时的 LOOP 次数，数值越大，单次点亮越久，整帧刷新也越慢。
SEG_DELAY_COUNT EQU 03FFH

SSTACK SEGMENT STACK
    ; 为 CALL、PUSH 和中断准备 128 个字。栈从 STACK_TOP 向低地址增长。
    DW 128 DUP(?)
STACK_TOP LABEL WORD
SSTACK ENDS

DATA SEGMENT
; -- 数码管显示 --
; 六个段码从左到右对应 X1～X6。00H 为熄灭，06H 为显示 1。
DIGITS DB 6 DUP(0)
; 按 0～F 排列的共阴段码表，数字可直接用作 XLAT 的索引。
SEG_TABLE DB 3FH,06H,5BH,4FH,66H,6DH,7DH,07H
          DB 7FH,6FH,77H,7CH,39H,5EH,79H,71H
; ===== 用户变量 USER DATA =====
FIXED_SEG DB 06H,5BH,4FH,66H,6DH,7DH  ; 从左到右是 123456 的段码。改这六个字节即可换内容。
DATA ENDS

CODE SEGMENT
    ASSUME CS:CODE, DS:DATA, SS:SSTACK
; ASSUME 为汇编器标注段寄存器用途，START 负责实际设置 SS:SP 和 DS。
START:
    ; 初始化期间关可屏蔽中断，先把栈准备好。
    CLI
    MOV AX,SSTACK
    MOV SS,AX
    MOV SP,OFFSET STACK_TOP
    ; DS 指向 DATA 后才能访问 FIXED_SEG、DIGITS 和 SEG_TABLE。
    MOV AX,DATA
    MOV DS,AX
; -- 8255 并行接口 --
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE
; -- 数码管显示 --
    CALL SEG_CLEAR
    CALL SEG_BLANK
; ===== 用户初始化 USER INIT（此时仍关中断） =====
    ; SI 指向固定段码，DI 指向显示缓冲，CX 为待复制的字节数。
    LEA SI,FIXED_SEG
    LEA DI,DIGITS
    MOV CX,6
COPY_FIXED:  ; 依次把固定段码复制到实际显示缓冲。
    MOV AL,[SI]
    MOV [DI],AL
    INC SI
    INC DI
    LOOP COPY_FIXED
    ; 初始化结束后恢复可屏蔽中断，主循环持续刷新显示。
    STI

; ===== 主循环 MAIN =====
MAIN:
    CALL SEG_REFRESH  ; 反复刷整帧，PA 选显示位，PB 输出段码。
    JMP MAIN

; -- 8255 并行接口 --
; 8255接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1，寄存器间隔为2。
; IOW#接WR，IOR#接RD，CS接PPI_BASE对应的IOY；代码基址与实际片选必须一致。
; PA/PB/PC方向要与接线相符；89H适合键盘数码管，90H适合PA读开关或EOC。

PPI_SET_MODE:
    ; AL输入方式控制字，返回保持AL、占用DX；重写方式字会清输出锁存，必要时重新输出。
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
; -- 数码管显示 --
; AL输入0～15，返回对应共阴数码管段码；其他输入（如FFH）返回空白00H。
; 保持除AL外的通用寄存器；范围判断会改变FLAGS。
SEG_ENCODE:
    ; 15 是十进制，即 0FH。JA 按无符号数判断 AL 是否超出段码表。
    CMP AL,15
    JA SEG_INVALID
    ; 借用 BX 作查表基址，返回前恢复调用者的 BX。
    PUSH BX
    LEA BX,SEG_TABLE
    ; 以原 AL 为表内偏移，从 DS:BX 开始查一个字节。AL=02H 时返回 5BH。
    XLAT
    POP BX
    RET
SEG_INVALID:
    ; 超出范围时返回空白段码 00H。
    XOR AL,AL
    RET

; 立即关闭实际位选和段选，保留DIGITS缓冲区，下一次刷新仍可显示原内容。
SEG_BLANK:
    ; AL 用来送位选和段码，PA/PB 写入过程会用 DX 装端口地址。
    PUSH AX
    PUSH DX
    ; 位选低有效，向 PA 写全 1，关掉 X1～X6。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    ; AL 清零后写入 PB，熄灭 A～G 和小数点的段信号。
    XOR AL,AL
    CALL PPI_WRITE_PB
    POP DX
    POP AX
    RET

; 把DIGITS的六个段码字节置0，保持通用寄存器和FLAGS。
SEG_CLEAR:
    ; 每次写零覆盖两个字节。三条依次清 [0～1]、[2～3]、[4～5]。
    MOV WORD PTR DIGITS,0
    MOV WORD PTR DIGITS+2,0
    MOV WORD PTR DIGITS+4,0
    RET

; 从左到右刷新六位一帧，保持通用寄存器；DIGITS[0]对应X1，DIGITS[5]对应X6。
; 主循环应反复调用刷新，等待计时或按键时也继续刷新，避免长时间停留在一位。
SEG_REFRESH:
    PUSH AX
    PUSH BX
    PUSH CX
    PUSH DX
    PUSH SI
    ; SI 指向最左一位段码，BL 保存当前位选，CX 记这帧还剩几位。
    LEA SI,DIGITS
    MOV BL,0FEH
    MOV CX,6
SEG_NEXT_DIGIT:
    ; 先关全部位选，避免上一位在换段码时短暂显示下一位的字形。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    ; PB 输出当前位的段码。第一轮读 DIGITS[0]，S04 中为 5BH。
    MOV AL,[SI]
    CALL PPI_WRITE_PB
    ; 段码就绪后才打开当前位。第一轮 BL=FEH，点亮最左侧 X1。
    MOV AL,BL
    CALL PPI_WRITE_PA
    ; 内层延时也用 CX，先压栈保存外层还要刷新几位。
    PUSH CX
    MOV CX,SEG_DELAY_COUNT
SEG_WAIT:
    LOOP SEG_WAIT
    ; 取回外层计数。SI 前进一字节，指向下一位的段码。
    POP CX
    INC SI
    ; 把位选中的那个 0 移到下一位。前两次位选依次是 FEH、FDH。
    ROL BL,1
    LOOP SEG_NEXT_DIGIT
    ; 六位刷新结束后关显示，返回 MAIN 后由下一次调用继续刷新。
    CALL SEG_BLANK
    POP SI
    POP DX
    POP CX
    POP BX
    POP AX
    RET

; AL输入分钟，AH输入秒。分钟限 0～99，秒限 0～59，超出时按各自的最大值显示。
; 分钟和秒分别拆成两位段码，写入 DIGITS[0～3]，后两位设为空白。
; 保持通用寄存器。比较与除法会改变 FLAGS。
; 拼到计时题时可用 MOV AX,0502H 传入 2 分 5 秒，再刷新显示 0205。
SEG_SHOW_MMSS:
    PUSH AX
    PUSH BX
    PUSH DX
    CMP AL,99
    JBE SEG_MMSS_MIN_READY
    MOV AL,99
SEG_MMSS_MIN_READY:
    CMP AH,59
    JBE SEG_MMSS_SEC_READY
    MOV AH,59
SEG_MMSS_SEC_READY:
    ; BL 暂存秒。SEG_ENCODE_PAIR 会保留 BX，可先用 AX 处理分钟。
    MOV BL,AH
    XOR AH,AH
    CALL SEG_ENCODE_PAIR
    ; 低字节 AL 在前，分钟十位、个位依次写入缓冲第 0、1 格。
    MOV WORD PTR DIGITS,AX
    MOV AL,BL
    XOR AH,AH
    CALL SEG_ENCODE_PAIR
    ; 秒的两个段码写第 2、3 格，第 4、5 格清空。
    MOV WORD PTR DIGITS+2,AX
    MOV WORD PTR DIGITS+4,0
    POP DX
    POP BX
    POP AX
    RET

; AL输入0～255，在DIGITS[0～2]写百、十、个位段码，保留前导0，其余位清空。
; 保持通用寄存器；比较、除法等操作会改变FLAGS。
SEG_SHOW_U8:
    PUSH AX
    PUSH BX
    PUSH DX
    ; 输入只在 AL。先清 AH，再用完整的 AX 参加字节除法。
    XOR AH,AH
    MOV BL,100
    ; 除以 100 后 AL 是百位，AH 是剩余两位。例如 164 得到 1 余 64。
    DIV BL
    ; 把余数暂存在 DL，先处理 AL 里的百位。SEG_ENCODE 返回百位段码。
    MOV DL,AH
    CALL SEG_ENCODE
    MOV DIGITS,AL
    ; 取回余数到 AL，再清 AH，使 AX 恰好等于剩余的两位数。
    MOV AL,DL
    XOR AH,AH
    CALL SEG_ENCODE_PAIR
    ; 十位、个位段码写第 1、2 格。后面的三格写 00H，显示空白。
    MOV WORD PTR DIGITS+1,AX
    MOV BYTE PTR DIGITS+3,0
    MOV WORD PTR DIGITS+4,0
    POP DX
    POP BX
    POP AX
    RET

; 内部过程：AX输入0～99，返回AL=十位段码、AH=个位段码，会占用DL。
SEG_ENCODE_PAIR:
    MOV DL,10
    ; AX 除以 10，AL 得十位，AH 得个位。输入 23 时结果为 AL=2、AH=3。
    DIV DL
    ; 先把十位转段码，再调换 AL 与 AH，把个位送到 AL 查表。
    CALL SEG_ENCODE
    XCHG AL,AH
    CALL SEG_ENCODE
    ; 个位查表完成，交换回十位在 AL、个位在 AH 的顺序。
    XCHG AL,AH
    RET

CODE ENDS
END START
