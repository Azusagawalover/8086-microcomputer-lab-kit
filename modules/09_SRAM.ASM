; SRAM单字读写

; 上箱与读代码
; 接线  MY0→SRAM CS，MRD#/MWR#→RD/WR，BLE#/BHE# 接同名端。
;       XD0～XD15→D0～D15，XA1～XA15→A0～A14，地址线按面板引出的位数接。
; 思路  用 ES:SI 访问外部段，默认 ES=8000H。写字时 AX 传值，读字时 AX 返回数据，SI 每次加 2。
; 测试  通过 SRAM_WRITE_WORD 写入 1234H，再读回。字节窗口应先显示 34，再显示 12。

; ===== MAIN 调用示例 =====
; 配置区定义 SRAM_SEG EQU 8000H，对应 MY0。准备有效堆栈后进入 MAIN。
; 这段会覆盖 8000:0000 起的两个字节，用于验证读写。
; MAIN:
;     XOR SI,SI                ; SI 是字节偏移，0 对应 8000:0000
;     MOV AX,1234H             ; AX 是要写入的 16 位数据
;     CALL SRAM_WRITE_WORD
;     CALL SRAM_READ_WORD      ; SI 仍为 0，读出的字返回 AX
;     XOR BX,BX
;     CMP AX,1234H
;     JNE SRAM_TEST_DONE
;     INC BX
; SRAM_TEST_DONE:
;     INT 3                    ; 在 TDX 检查 AX，BX=1 表示一致，BX=0 表示不一致
; SRAM_TEST_WAIT:
;     JMP SRAM_TEST_WAIT
; 连续读写多个字时，每次访问后 ADD SI,2，让 SI 指向下一个字。

; 默认SRAM_SEG=8000H，MY0选中外接16KB SRAM。按实验板面板接线。XA1~15接SRAM A0~14，XD0~15接D0~15，BLE#和BHE#分别接同名脚，MWR#接WR，MRD#接RD，MY0接CS。两个入口通过ES访问SRAM，因此不改变DS，均保存恢复ES。SRAM_WRITE_WORD输入AX和SI，保存全部通用寄存器；SRAM_READ_WORD输入SI、返回AX，保存其他通用寄存器。SI单位为字节，每次顺序写一个字应加2。无越界检查，单字起始偏移有效范围0000H~3FFEH，奇数偏移为非规则字。小端示例：写AX=1234H后，低地址字节为34H，高地址为12H。Memory窗口按8000:0000查看。读写外接SRAM需要实际硬件连接，普通PC内存仿真只能验证访问地址和数据。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
; SRAM_SEG 由骨架定义，给出用 ES 访问外部 SRAM 时的段地址。
; 默认 8000H，物理起始地址 = 8000H × 10H = 80000H。


; ========== DATA ==========
; 本模块没有内部变量。调用者用 SI 指定位置，用 AX 传递 16 位数据。


; ========== INIT ==========


; ========== PROC ==========
; SRAM_SEG=8000H时，外部SRAM的CS接MY0，8000:0000对应物理地址80000H。
; 按板上引脚接XA1～XA15到A0～A14、XD0～XD15到D0～D15，并接同名BLE#/BHE#。
; 使用存储器读写控制：MWR#接WR、MRD#接RD；这两根是存储器控制线。
; SI为字节偏移，一个16位字占两个字节，顺序写字时通常把SI加2。
; 16KB单元内单次字访问的起始偏移范围为0000H～3FFEH，需同时容纳两个字节。
; 接口不做越界判断；SI为奇数时进行非规则字访问，范围由调用者检查。

; SRAM_WRITE_WORD输入AX=待写16位数据、SI=字节偏移，低字节写低地址。
; 返回时恢复ES及全部通用寄存器，SI保持原偏移。
SRAM_WRITE_WORD:
    PUSH ES
    PUSH DX
    ; 段地址先经 DX 装入 ES，结束前恢复两者，便于和其他部件一起调用。
    MOV DX,SRAM_SEG
    MOV ES,DX
    ; ES: 段超越把访问转到 SRAM。AX 的低字节 AL 写 [SI]，AH 写 [SI+1]。
    MOV ES:[SI],AX
    POP DX
    POP ES
    RET

; SRAM_READ_WORD输入SI=字节偏移，返回AX=读出的16位字。
; 返回时恢复ES及除AX外的通用寄存器，SI保持原偏移。
SRAM_READ_WORD:
    PUSH ES
    PUSH DX
    MOV DX,SRAM_SEG
    MOV ES,DX
    ; ES:[SI] 的字节进入 AL，ES:[SI+1] 的字节进入 AH。
    MOV AX,ES:[SI]
    POP DX
    POP ES
    RET
