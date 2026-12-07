; 8086 教学例程：矩阵键盘与数码管

; 上箱与读代码
; 功能  新按键显示在最右一位，原有内容整体左移。
; 接线  8255 CS→IOY0（0600H，89H）。
;       PA0～PA5→X1～X6，PB0～PB7→A、B、C、D、E、F、G、Dp。
;       键盘 Y1～Y4→PC0～PC3，键盘列与位选共用 X1～X4。
; 总线  XD0～XD7→8255 D0～D7，XA1/XA2→A0/A1，IOW#/IOR#→WR/RD。
; 思路  KEY_READ 提供一次新键事件，SEG_ENCODE 转段码。旧段码左移后填最右位，每轮刷新。
; 测试  初始空白，依次按 1、2、F 应在右侧看到 12F，长按一键只新增一位。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
PPI_BASE EQU 0600H ; 芯片 CS 接系统 IOY0
; 方式 0。PA、PB 为输出，PC 的高四位和低四位均为输入。
PPI_CONTROL EQU 89H

; -- 8255 并行接口 --
; PA 驱动位选和键盘列，PB 输出段码，PC 读取键盘行，PPI_CTRL 用来配置方向。
PPI_PA   EQU PPI_BASE+00H
PPI_PB   EQU PPI_BASE+02H
PPI_PC   EQU PPI_BASE+04H
PPI_CTRL EQU PPI_BASE+06H
; -- 数码管显示 --
; 每位点亮时的 LOOP 次数，决定一次 SEG_REFRESH 的主要延时。
SEG_DELAY_COUNT EQU 03FFH
; -- 矩阵键盘 --
; 按下或松开都要连续 3 轮得到相同原始结果，消抖时间随主循环速度变化。
KEY_STABLE_FRAMES EQU 3

SSTACK SEGMENT STACK
    ; 为 CALL、PUSH 和中断准备 128 个字。栈从 STACK_TOP 向低地址增长。
    DW 128 DUP(?)
STACK_TOP LABEL WORD
SSTACK ENDS

DATA SEGMENT
; -- 数码管显示 --
; 六个缓冲字节从左到右对应 X1～X6。每一格保存段码，00H 为熄灭。
DIGITS DB 6 DUP(0)
; 按 0～F 排列的共阴段码表，键值可以直接用作查表索引。
SEG_TABLE DB 3FH,06H,5BH,4FH,66H,6DH,7DH,07H
          DB 7FH,6FH,77H,7CH,39H,5EH,79H,71H
; -- 矩阵键盘 --
; 上一轮的原始扫描结果。00H～0FH 为单键，FEH 为多键，FFH 为无键。
LAST_RAW DB 0FFH
; 相同结果连续出现的轮数，到 KEY_STABLE_FRAMES 后停止递增。
KEY_FRAMES DB 0
; 0 允许上报新键，1 表示已上报，等待所有键稳定松开。
KEY_LOCK DB 0
; ===== 用户变量 USER DATA =====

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
    ; DS 指向 DATA 后才能访问键盘状态、段码表和显示缓冲。
    MOV AX,DATA
    MOV DS,AX
; -- 8255 并行接口 --
    MOV AL,PPI_CONTROL
    CALL PPI_SET_MODE
; -- 数码管显示 --
    CALL SEG_CLEAR
    CALL SEG_BLANK
; -- 矩阵键盘 --

    ; 清除上次扫描的状态，让程序可以接受首次有效按键。
    MOV LAST_RAW,0FFH
    MOV KEY_FRAMES,0
    MOV KEY_LOCK,0
; ===== 用户初始化 USER INIT（此时仍关中断） =====

    STI

; ===== 主循环 MAIN =====
MAIN:
    CALL KEY_READ  ; AL 返回新键编号，FFH 表示无新键。
    CMP AL,0FFH
    ; FFH 表示没有新键，本轮直接刷新原显示。
    JE SHOW_KEYS
    CALL SEG_ENCODE  ; 将 AL 的 0～F 键值转为七段段码。
    LEA SI,DIGITS
    MOV CX,5
MOVE_DIGITS:  ; 旧内容左移一位，最左的旧数字被挤出。
    ; 每次以右侧相邻字节覆盖当前位置，AL 中的新段码留到最后写。
    MOV AH,[SI+1]
    MOV [SI],AH
    INC SI
    LOOP MOVE_DIGITS
    MOV [SI],AL  ; 最右一位放新按键对应的段码。
SHOW_KEYS:  ; 主循环常态刷新，不因无新键而灭屏。
    CALL SEG_REFRESH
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
    ; JA 按无符号数检查表下标，确保 XLAT 访问 0～15 项。
    CMP AL,15
    JA SEG_INVALID
    PUSH BX
    LEA BX,SEG_TABLE
    ; 以 AL 作偏移读取 DS:[BX+AL]，例如 02H 得到 5BH。
    XLAT
    POP BX
    RET
SEG_INVALID:
    XOR AL,AL
    RET

; 立即关闭实际位选和段选，保留DIGITS缓冲区，下一次刷新仍可显示原内容。
SEG_BLANK:
    PUSH AX
    PUSH DX
    ; PA 全 1 关位选，随后 PB 全 0 关段选。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    XOR AL,AL
    CALL PPI_WRITE_PB
    POP DX
    POP AX
    RET

; 把DIGITS的六个段码字节置0，保持通用寄存器和FLAGS。
SEG_CLEAR:
    ; 每条覆盖两个字节，三条正好清零六位缓冲。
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
    ; SI 指向当前段码，BL 的低电平选中当前位，CX 为本帧剩余位数。
    LEA SI,DIGITS
    MOV BL,0FEH
    MOV CX,6
SEG_NEXT_DIGIT:
    ; 关位选、换段码、开当前位，按此顺序避免串影。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    MOV AL,[SI]
    CALL PPI_WRITE_PB
    MOV AL,BL
    CALL PPI_WRITE_PA
    ; 内层延时用 CX，暂存外层的剩余位数后再延时。
    PUSH CX
    MOV CX,SEG_DELAY_COUNT
SEG_WAIT:
    LOOP SEG_WAIT
    POP CX
    INC SI
    ; ROL 把位选的 0 移到下一位，FEH、FDH 依次到 DFH。
    ROL BL,1
    LOOP SEG_NEXT_DIGIT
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
; 例如 MOV AX,0502H 表示 2 分 5 秒，写入 0205 的段码。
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
    XOR AH,AH
    MOV BL,100
    ; AX 除以 100，AL 得到百位，AH 保留剩余两位，暂存于 DL。
    DIV BL
    MOV DL,AH
    CALL SEG_ENCODE
    MOV DIGITS,AL
    MOV AL,DL
    XOR AH,AH
    CALL SEG_ENCODE_PAIR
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
    ; 字节除法的商 AL 是十位，余数 AH 是个位。交换 AL、AH 可逐个查表。
    DIV DL
    CALL SEG_ENCODE
    XCHG AL,AH
    CALL SEG_ENCODE
    XCHG AL,AH
    RET
; -- 矩阵键盘 --
; 读取一次新按键事件：AL=0～0FH为键号，FFH为无新事件；会改变FLAGS。
; 保持AH、BX、CX、DX；键盘扫描会使用与数码管共用的PA/PB。
KEY_READ:
    PUSH BX
    PUSH CX
    PUSH DX
    ; 内层用 AH 暂存键码，把调用者的 AH 借 BL 压栈。
    MOV BL,AH
    PUSH BX
    CALL KEY_READ_BODY
    POP BX
    MOV AH,BL
    ; 保护返回键码，先向 PA 写 FFH 将所有列恢复为高电平。
    PUSH AX
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    POP AX
    POP DX
    POP CX
    POP BX
    RET

; 列扫描前先关闭位选与段选，避免拉低键盘列时让数码管产生误亮。
KEY_BLANK_SHARED:
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    XOR AL,AL
    CALL PPI_WRITE_PB
    RET


; 内部过程，给原始扫描结果消抖，只在锁允许时上报一次新键。
KEY_READ_BODY:
    CALL KEY_SCAN_MATRIX
    CMP AL,LAST_RAW
    JE KEY_SAME
    ; 键值变化时重建连续计数，本轮接着计为第 1 帧。
    MOV LAST_RAW,AL
    MOV KEY_FRAMES,0
KEY_SAME:
    ; 计数到门槛后直接确认，避免长按时计数回绕。
    CMP KEY_FRAMES,KEY_STABLE_FRAMES
    JAE KEY_CONFIRMED
    INC KEY_FRAMES
    CMP KEY_FRAMES,KEY_STABLE_FRAMES
    JB KEY_NO_EVENT
KEY_CONFIRMED:
    CMP AL,0FFH
    JNE KEY_DOWN
    ; 连续三轮无键才解锁，本轮仍属于无新键事件。
    MOV KEY_LOCK,0
    JMP KEY_NO_EVENT
KEY_DOWN:
    ; 多键或已有按键锁时返回无事件。新单键首次确认后置锁。
    CMP AL,0FEH
    JE KEY_NO_EVENT
    CMP KEY_LOCK,0
    JNE KEY_NO_EVENT
    MOV KEY_LOCK,1
    RET
KEY_NO_EVENT:
    MOV AL,0FFH
    RET

; 逐列扫描，返回 AL=单键、FEH 多键或 FFH 无键。
KEY_SCAN_MATRIX:
    CALL KEY_BLANK_SHARED
    ; AH 存首个键码，BL 记列号，BH 以 FEH、FDH、FBH、F7H 逐列拉低。
    MOV AH,0FFH
    XOR BL,BL
    MOV BH,0FEH
SCAN_COLUMN:
    MOV DX,PPI_PA
    MOV AL,BH
    OUT DX,AL
    ; 给换列后的电平短暂稳定时间。连续扫描结果另由 KEY_READ_BODY 判断。
    MOV CX,20H
SCAN_SETTLE:
    LOOP SCAN_SETTLE
    MOV DX,PPI_PC
    IN AL,DX
    ; 取反并只保留 PC0～PC3，使有效行在 AL 中以 1 表示。
    NOT AL
    AND AL,0FH
    JZ SCAN_NEXT
    ; 前一列已有键或当前列出现多个有效行时，转为多键结果。
    CMP AH,0FFH
    JNE SCAN_MULTIPLE
    CMP AL,1
    JE SCAN_ROW0
    CMP AL,2
    JE SCAN_ROW1
    CMP AL,4
    JE SCAN_ROW2
    CMP AL,8
    JNE SCAN_MULTIPLE
    MOV AL,12
    JMP SCAN_STORE
SCAN_ROW0:
    XOR AL,AL
    JMP SCAN_STORE
SCAN_ROW1:
    MOV AL,4
    JMP SCAN_STORE
SCAN_ROW2:
    MOV AL,8
SCAN_STORE:
    ; 键值 = 行号×4 + 列号。第三行第四列计算为 8+3=0BH。
    ADD AL,BL
    MOV AH,AL
SCAN_NEXT:
    ROL BH,1
    INC BL
    CMP BL,4
    JB SCAN_COLUMN
    MOV AL,AH
    RET
SCAN_MULTIPLE:
    MOV AL,0FEH
    RET

CODE ENDS
END START
