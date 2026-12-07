; 六位数码管

; 上箱与读代码
; 接线  8255 用 89H，PA0～PA5→X1～X6，PB0～PB7→A、B、C、D、E、F、G、Dp。
; 思路  DIGITS 存六个段码。每扫一位先关位选，再换段码、开该位。MAIN 持续调用 SEG_REFRESH。
; 测试  依次给六位写入不同段码，检查从左到右的位序。

; PA0～5→X1～6，PB0～7→A～G、Dp。DIGITS 由左至右存段码。SEG_REFRESH 刷一帧，SEG_ENCODE 将 AL 数字变段码，SEG_SHOW_MMSS 和 SEG_SHOW_U8 只更新缓冲。要稳定显示，在 MAIN 快速重复调用 SEG_REFRESH。

; 依赖模块：ppi
; 以下为片段。复制到骨架中同名分区。

; ===== MAIN 调用示例 =====
; 先拼入 01_PPI，给 PPI_CONTROL 配置 89H。设置 DS、栈，按顺序执行 8255 和数码管的 INIT。
; 下面在左侧四位固定显示 0205。只有时间变动时才需要重写缓冲，显示循环每轮刷新一帧。
; MAIN:
;     MOV AL,2             ; AL 是分钟，范围 0～99
;     MOV AH,5             ; AH 是秒，范围 0～59
;     CALL SEG_SHOW_MMSS   ; 把 0205 的段码写入 DIGITS[0～3]
; SEG_MAIN_REFRESH:
;     CALL SEG_REFRESH     ; 从缓冲取段码，实际点亮数码管
;     JMP SEG_MAIN_REFRESH
; 显示 0～255 的数值时，改用 AL 传入数值并调用 SEG_SHOW_U8，例如 AL=27 显示 027。
; 显示一个 0～F 时，把数值放入 AL，调用 SEG_ENCODE，再把 AL 写入对应的 DIGITS 字节。
; SEG_CLEAR 清缓冲，下一帧熄灭。SEG_BLANK 立即熄灭并保留缓冲，下一帧恢复原内容。

; ========== EQU ==========
; 每位数码管点亮后执行的 LOOP 次数，影响亮度和整帧刷新速度。
; 这是软件延时，实际点亮时间取决于实验箱执行指令的速度。
SEG_DELAY_COUNT EQU 03FFH

; ========== DATA ==========
; 六字节显示缓冲。DIGITS+0 对应最左 X1，DIGITS+5 对应最右 X6。
; 每格存段码，例如 06H 显示 1，00H 熄灭该位。
DIGITS DB 6 DUP(0)
; 从 0 到 F 排列的 16 项共阴段码表，表下标就是要显示的数字。
; 段码的 bit0～bit7 对应 A～G、Dp，置 1 点亮该段。
SEG_TABLE DB 3FH,06H,5BH,4FH,66H,6DH,7DH,07H
          DB 7FH,6FH,77H,7CH,39H,5EH,79H,71H

; ========== INIT ==========
    ; DS 指向 DATA，且 8255 的 PA、PB 已设为输出后再初始化显示。
    ; 先清软件缓冲，再关闭 PA 位选和 PB 段选。
    CALL SEG_CLEAR
    CALL SEG_BLANK

; ========== PROC ==========
; AL输入0～15，返回对应共阴数码管段码；其他输入（如FFH）返回空白00H。
; 保持除AL外的通用寄存器；范围判断会改变FLAGS。
SEG_ENCODE:
    ; AL 在 0～15 内才能索引十六项表，JA 按无符号数判断。
    CMP AL,15
    JA SEG_INVALID
    PUSH BX
    LEA BX,SEG_TABLE
    ; XLAT 用旧 AL 作偏移，从 DS:[BX+AL] 取段码放回 AL。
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
    ; 位选低有效，FFH 同时关闭六个位选。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    XOR AL,AL
    CALL PPI_WRITE_PB
    POP DX
    POP AX
    RET

; 把DIGITS的六个段码字节置0，保持通用寄存器和FLAGS。
SEG_CLEAR:
    ; 一个 WORD 覆盖两个相邻字节，三次写入正好清零六格。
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
    ; SI 指向当前缓冲格，BL 存位选掩码，CX 数每帧剩余位数。
    ; FEH 只有 bit0 为 0，第一位选 X1。
    LEA SI,DIGITS
    MOV BL,0FEH
    MOV CX,6
SEG_NEXT_DIGIT:
    ; 先关上一位，换好 PB 段码后再开当前位，避免串影。
    MOV AL,0FFH
    CALL PPI_WRITE_PA
    MOV AL,[SI]
    CALL PPI_WRITE_PB
    MOV AL,BL
    CALL PPI_WRITE_PA
    ; CX 临时改作点亮延时计数。压栈保存本帧剩余位数。
    PUSH CX
    MOV CX,SEG_DELAY_COUNT
SEG_WAIT:
    LOOP SEG_WAIT
    POP CX
    ; SI 指到下一格，位选依次为 FEH、FDH、FBH、F7H、EFH、DFH。
    INC SI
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
; 例如 MOV AX,0502H 表示 2 分 5 秒，缓冲显示 0205 加两位空白。
SEG_SHOW_MMSS:
    PUSH AX
    PUSH BX
    PUSH DX
    ; 分和秒分别用无符号数判断范围。例如 60 秒按 59 秒显示。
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
    ; 字节除法的被除数是 AX，先清 AH 才能按 AL 的原值计算。
    XOR AH,AH
    MOV BL,100
    ; 除以 100 后，AL 是百位，AH 是剩余值。例如 164 得到 1 余 64。
    DIV BL
    ; 用 DL 暂存余数。先查表写百位，再把余数取回拆成两位。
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
    ; 字节除法 AX ÷ DL，商 AL 是十位，余数 AH 是个位。
    ; 两次查表之间交换 AL、AH，使两个数字都经 AL 编码。
    DIV DL
    CALL SEG_ENCODE
    XCHG AL,AH
    CALL SEG_ENCODE
    XCHG AL,AH
    RET
