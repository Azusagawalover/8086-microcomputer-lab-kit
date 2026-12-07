; 8254 定时计数

; 上箱与读代码
; 接线  CS 随 PIT_BASE，计数器 0 的 CLK0 接选定时钟，GATE0 保持高。要触发中断时 OUT0 接系统 MIR6。
;       XD0～XD7→D0～D7，XA1/XA2→A0/A1，IOW#/IOR#→WR/RD。调用 PIT_OUT0 时 RD 必接。
; 思路  AX 传初值，配置工作方式后先写低字节、再写高字节。方式 0 计满一次，方式 3 连续输出方波。
; 测试  CLK0 为 18.432 kHz、AX 为 4800H 时，方式 3 的 OUT0 周期应约为 1 秒。

; PIT_BASE 按8254的CS选定，计数器0地址为基址，控制口为基址+6。总线接法同8255，片选分别接各自IOY。18.432kHz→CLK0，GATE0板上已有上拉，可悬空；中断场景OUT0→系统MIR6，轮询场景可读取OUT状态。PIT_MODE0和PIT_MODE3以AX传入计数值，连续写低、高字节并保留AX。按18.432kHz时钟，AX=4800H对应约1秒；方式3输出周期为N/f，方式0到计数终点输出升高后保持，可按需重新装载。PIT_OUT0以8254读回命令E2H读状态位7，返回AL=00H或80H。使用读回需要连接RD。调用者每次读取后应记住上次电平，用于判断上升沿。

; ===== MAIN 调用示例 =====
; 查询方式 0 的计满状态，每次计满让 PB 上的二进制灯值加一，然后重新开始。
; 选 01_PPI，PPI_BASE=0600H、PPI_CONTROL=80H。PIT_BASE=0640H，8254 的 CS 接 IOY1，RD 必接。
; DATA 区添加 PIT_TICKS DB 0。在 INIT 中先配好 8255，把 PIT_TICKS 清零并写入 PB。
; 再用 MOV AX,4800H 和 CALL PIT_MODE0 启动首轮，18.432 kHz 的 CLK0 下约 1 秒计满。
;
; MAIN:
;     CALL PIT_OUT0          ; AL = 00H 表示 OUT0 低，80H 表示高
;     TEST AL,80H
;     JZ MAIN                ; 还未计满，继续查询
;     INC PIT_TICKS          ; 8 位计数到 255 后下一次回到 0
;     MOV AL,PIT_TICKS
;     CALL PPI_WRITE_PB
;     MOV AX,4800H
;     CALL PIT_MODE0         ; 拉低 OUT0 并重装计数，开始下一轮
;     JMP MAIN
;
; 连续方波时，在 INIT 用 MOV AX,4800H 和 CALL PIT_MODE3，MAIN 无需重装。
; 用方式 3 统计周期时，比较当前和上一轮 PIT_OUT0 返回值，只在 00H→80H 时加一。
; 用中断统计周期时，OUT0 接对应的系统 MIR6/MIR7，MAIN 改用 03_PIC 的 PIC_TAKE6/7。

; 依赖模块：无
; 以下为片段。复制到骨架中同名分区。

; ========== EQU ==========
; PIT_BASE 由骨架按 8254 的 CS 所接 IOY 给出，本模块只使用计数器 0。
PIT_CNT0 EQU PIT_BASE+00H  ; 计数器 0 端口，用于装初值，也用于读回锁存的状态。
PIT_CTRL EQU PIT_BASE+06H  ; 8254 控制口，用于写方式控制字或状态读回命令。

; ========== DATA ==========


; ========== INIT ==========


; ========== PROC ==========
; 8254接线：XD0～XD7接D0～D7，XA1接A0，XA2接A1。
; IOW#接WR，IOR#接RD；CS接PIT_BASE对应的IOY。读OUT状态时RD线必须连接。
; 常用接法：18.432kHz接CLK0，GATE0保持高；需要中断时OUT0接选定的系统MIR6或MIR7。

PIT_MODE0:
    ; AX输入计数器0初值；方式0在计满时使OUT0由低变高，一次完成后需重新装数。
    ; 重新写方式0会把OUT0拉低；18.432kHz输入配4800H，约1秒后计满。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX               ; 暂存初值，空出 AL 来装控制字。
    MOV AL,30H              ; 00110000B：选计数器 0、先低后高、方式 0、二进制计数。
    JMP SHORT PIT_LOAD

PIT_MODE3:
    ; AX输入方式3初值，可用2～65535；写入0代表65536。
    ; 方式3连续输出方波；输入18.432kHz、初值4800H时，一个完整输出周期为1秒。
    ; 保持通用寄存器和FLAGS；装数时短暂关中断，并恢复进入过程前的IF。
    PUSH BX
    MOV BX,AX
    MOV AL,36H              ; 00110110B：与 30H 的差别在 D3～D1，选方式 3。
; 公共装数入口：AL 是控制字，BX 是 16 位初值。
PIT_LOAD:
    PUSH DX
    ; 保存原 FLAGS，关中断后连续写控制字和两个字节，避免 8254 写入序列被打断。
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    OUT DX,AL
    MOV DX,PIT_CNT0
    MOV AX,BX
    OUT DX,AL               ; 先写初值低8位，因控制字指定先低字节后高字节。
    MOV AL,AH
    OUT DX,AL               ; 再写初值高8位，完成一次16位初值装入。
    MOV AX,BX               ; AL 写高字节时已被改动，这里恢复调用者的 AX。
    POPF                    ; 恢复原 FLAGS，其中 IF 决定返回后中断是否开放。
    POP DX
    POP BX
    RET

PIT_OUT0:
    ; 读取计数器0状态，AL返回00H代表OUT低、80H代表OUT高。
    ; 应先配置计数器0，并接好RD读信号；查询状态也需要有效栈。
    ; 返回时保持DX、AH和FLAGS；只有AL用于交付OUT状态。
    ; 写读回命令和取状态保持在同一个关中断区间，防止期间有其他代码访问计数器。
    PUSH DX
    PUSHF
    CLI
    MOV DX,PIT_CTRL
    MOV AL,0E2H             ; E2H读回命令：锁存计数器0状态，下一次读计数器0端口取得状态字。
    OUT DX,AL
    MOV DX,PIT_CNT0
    IN AL,DX
    AND AL,80H              ; 仅保留状态字的 D7，D7 就是锁存时的 OUT0 电平。
    POPF
    POP DX
    RET
