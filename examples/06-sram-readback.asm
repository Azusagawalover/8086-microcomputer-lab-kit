; 8086 教学例程：外接 SRAM 按字写入并读回

; 上箱与读代码
; 功能  在外部 SRAM 写入 16 个字，再逐字读回比较。
; 接线  MY0→SRAM CS，MRD#/MWR#→RD/WR，BLE#/BHE# 接同名端。
;       XD0～XD15→D0～D15，XA1～XA15→A0～A14，地址线按面板引出的位数接。
; 思路  从 ES:SI=8000H:0000H 开始写入 0000H～000FH，SI 每次加 2，随后从头读回比较。
; 测试  INT 3 暂停后检查 MEMORY_OK，全对时为 1。TDX 内存窗口 8000:0000 应见 00 00 01 00 … 0F 00。

; 先核对片选，再按题目修改变量、初始化和 MAIN。
; 各部件入口注明接线、参数和寄存器用途。
.8086

; ===== 片选与端口配置 =====
SRAM_SEG EQU 8000H  ; 外接 SRAM 的段地址，8000:0000 对应物理地址 80000H。


SSTACK SEGMENT STACK
    DW 128 DUP(?)     ; 为调用和寄存器保护预留 128 个字的栈空间。
STACK_TOP LABEL WORD  ; 栈顶地址，用来初始化 SP。
SSTACK ENDS

DATA SEGMENT
; ===== 用户变量 USER DATA =====
MEMORY_OK DB 0  ; 0 表示尚未全部核验通过，1 表示 16 个字都回读一致。
DATA ENDS

CODE SEGMENT
    ASSUME CS:CODE, DS:DATA, SS:SSTACK
START:
    CLI  ; 先关中断，再建立 SS:SP 和 DS。
    MOV AX,SSTACK
    MOV SS,AX
    MOV SP,OFFSET STACK_TOP
    MOV AX,DATA
    MOV DS,AX
; ===== 用户初始化 USER INIT（此时仍关中断） =====
    MOV MEMORY_OK,0  ; 每次运行先清结果标志。
    STI

; ===== 主循环 MAIN =====
MAIN:
    XOR SI,SI  ; SI 记录字节偏移，从 8000:0000 开始。
    XOR AX,AX  ; AX 放第一个待写入的字 0000H。
    MOV CX,16  ; 测试长度是 16 个字，即 32 字节。
WRITE_WORDS:  ; 从 8000:0000 依次写 0000H 到 000FH。
    CALL SRAM_WRITE_WORD  ; 按 SI 定位，写入 AX。过程保留 AX、SI 和 CX。
    INC AX  ; 为下一位置生成下一个测试值。
    ADD SI,2  ; 一个字占两个字节，偏移加二。
    LOOP WRITE_WORDS
    XOR SI,SI  ; 回到同一段的起点开始核验。
    XOR BX,BX  ; BX 保存当前地址应当读到的值，从 0000H 开始。
    MOV CX,16  ; 测试长度是 16 个字，即 32 字节。
READ_WORDS:  ; 从同一组地址顺序读回并比较。
    CALL SRAM_READ_WORD  ; 按 SI 定位，把回读值放进 AX。
    CMP AX,BX  ; AX 是实测值，BX 是预期值。失败时连同 SI 一起检查。
    JNE MEMORY_STOP  ; 一旦不相等，保留失败标记并停下检查。
    INC BX
    ADD SI,2  ; 一个字占两个字节，偏移加二。
    LOOP READ_WORDS
    MOV MEMORY_OK,1  ; 读循环全部比较通过后才置 1。
MEMORY_STOP:  ; INT 3 暂停，检查 8000:0000 的内容和 MEMORY_OK 标记。
    INT 3
MEMORY_WAIT:  ; 若从断点继续执行，停在等待循环，不重新写内存。
    JMP MEMORY_WAIT
    JMP MAIN

; -- SRAM 读写 --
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
    MOV DX,SRAM_SEG
    MOV ES,DX          ; 载入外部 SRAM 的段地址，调用者原来的 ES 已入栈。
    MOV ES:[SI],AX     ; 低地址存 AL，下一地址存 AH，写入后 SI 保持原值。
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
    MOV AX,ES:[SI]     ; 依次把低址、高址的字节读到 AL、AH。
    POP DX
    POP ES
    RET

CODE ENDS
END START
