; 4×4 矩阵键盘

; 上箱与读代码
; 接线  8255 用 89H，PA0～PA3→X1～X4，键盘 Y1～Y4→PC0～PC3。与数码管共用时沿用位选的 X1～X4。
; 思路  逐列拉低读行，用连续扫描帧消抖。确认按下后锁定，确认松开后才接受下一次。
; 测试  KEY_READ 返回 00H～0FH 代表新键，FFH 代表无新键。长按同一键时应只上报一次。

; PA0～3→X1～4，PC0～3←Y1～4。KEY_READ 返回 AL=0～0FH 表示新键，FFH 表示无新键。稳定三帧确认，松开后允许再次输入。扫描时暂时关段选，故与数码管共用时要循环刷新。

; 依赖模块：ppi
; 以下为片段。复制到骨架中同名分区。

; ===== MAIN 调用示例 =====
; 下面用到 01_PPI、04_SEG 和本模块。PPI_CONTROL 配置 89H，设置 DS、栈并执行各模块 INIT。
; 每认到一个新键，就把对应字符放到最右 X6。等待按键和长按期间也继续刷新。
; MAIN:
;     CALL KEY_READ         ; AL 是 00H～0FH 的新键码，或 FFH
;     CMP AL,0FFH
;     JE KEY_MAIN_REFRESH   ; 无新键就跳过段码转换
;     CALL SEG_ENCODE       ; AL 从键码转为共阴段码
;     MOV DIGITS+5,AL       ; DIGITS+5 对应最右 X6
; KEY_MAIN_REFRESH:
;     CALL SEG_REFRESH
;     JMP MAIN
; 键盘单独使用时，先检查 FFH，再按实际键码分支，例如比较 0AH 响应 A 键。

; ===== A～F 功能键调用示例 =====
; 在上例的 JE KEY_MAIN_REFRESH 之后、CALL SEG_ENCODE 之前插入两行。
;     CALL KEY_HANDLE_COMMAND   ; AL 仍是 KEY_READ 返回的键码
;     JC KEY_MAIN_REFRESH      ; A～F 已处理，跳过段码转换，继续刷新
; 0～9 继续执行原来的数字处理。A～F 的动作在文件末尾 KEY_COMMAND_A～F 各自填写。

; ========== EQU ==========
; 按下和松开各需连续得到 3 次相同结果，单位是完整扫描帧。
; 一帧最多检查四列，实际消抖时间取决于主循环调用频率。
KEY_STABLE_FRAMES EQU 3

; ========== DATA ==========
; 上一轮原始键值。00H～0FH 为单键，FEH 为多键，FFH 为无键。
LAST_RAW DB 0FFH
; 同一原始结果连续出现的次数，计到 KEY_STABLE_FRAMES 后停止累加。
KEY_FRAMES DB 0
; 单次按键锁。0 允许上报，1 表示本次已经上报，等待确认松手。
KEY_LOCK DB 0

; ========== INIT ==========

    ; DS 指向 DATA 后重置扫描状态，允许上报第一个稳定按键。
    MOV LAST_RAW,0FFH
    MOV KEY_FRAMES,0
    MOV KEY_LOCK,0

; ========== PROC ==========
; 读取一次新按键事件：AL=0～0FH为键号，FFH为无新事件；会改变FLAGS。
; 保持AH、BX、CX、DX；键盘扫描会使用与数码管共用的PA/PB。
; 在主循环反复调用。与数码管共用 PA/PB 时，每轮接着调用 SEG_REFRESH。
KEY_READ:
    PUSH BX
    PUSH CX
    PUSH DX
    ; 扫描内部会占用 AH，先把调用者的 AH 借 BL 单独压栈。
    MOV BL,AH
    PUSH BX
    CALL KEY_READ_BODY
    POP BX
    MOV AH,BL
    ; 先保护 AL 的返回值，再写 FFH 取消全部列选中，最后恢复 AX。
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


; 内部过程，给原始扫描结果消抖，并在按键锁允许时上报一次新键。
KEY_READ_BODY:
    CALL KEY_SCAN_MATRIX
    ; 结果变化时重新累计。清零后落入 KEY_SAME，本轮计作第 1 帧。
    CMP AL,LAST_RAW
    JE KEY_SAME
    MOV LAST_RAW,AL
    MOV KEY_FRAMES,0
KEY_SAME:
    ; 已到门槛就直接确认，否则累加一次再比较，防止计数回绕。
    CMP KEY_FRAMES,KEY_STABLE_FRAMES
    JAE KEY_CONFIRMED
    INC KEY_FRAMES
    CMP KEY_FRAMES,KEY_STABLE_FRAMES
    JB KEY_NO_EVENT
KEY_CONFIRMED:
    ; 连续三帧无键才解锁。松手本身仍返回 FFH。
    CMP AL,0FFH
    JNE KEY_DOWN
    MOV KEY_LOCK,0
    JMP KEY_NO_EVENT
KEY_DOWN:
    ; 多键和已经锁住的单键本轮均无事件，锁的状态保持。
    CMP AL,0FEH
    JE KEY_NO_EVENT
    CMP KEY_LOCK,0
    JNE KEY_NO_EVENT
    MOV KEY_LOCK,1
    RET
KEY_NO_EVENT:
    MOV AL,0FFH
    RET

; 扫描一帧矩阵，返回 AL=单键码、FEH（多键）或 FFH（无键）。
; AH 暂存首个有效键，BL 为从 0 开始的列号，BH 为本列的位选值。
KEY_SCAN_MATRIX:
    CALL KEY_BLANK_SHARED
    MOV AH,0FFH
    XOR BL,BL
    ; FEH 从 X1 开始，ROL 依次得到 FDH、FBH、F7H，逐列拉低。
    MOV BH,0FEH
SCAN_COLUMN:
    MOV DX,PPI_PA
    MOV AL,BH
    OUT DX,AL
    ; 换列后稍等电平稳定。此延时发生在每一列，消抖则跨扫描帧。
    MOV CX,20H
SCAN_SETTLE:
    LOOP SCAN_SETTLE
    MOV DX,PPI_PC
    IN AL,DX
    ; PC0～PC3 对应 Y1～Y4，取反后 1 表示该行检测到按键。
    ; 只保留低四位，结果为 0 时本列没有按键。
    NOT AL
    AND AL,0FH
    JZ SCAN_NEXT
    ; 已在前一列找到键，当前列又有有效行，就按多键处理。
    ; 单行掩码为 01H、02H、04H、08H，其他非零值也表示多键。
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
    ; 键码 = 行号×4 + 列号。例如 Y3、X4 得到 8+3=0BH。
    ADD AL,BL
    MOV AH,AL
SCAN_NEXT:
    ROL BH,1
    INC BL
    CMP BL,4
    JB SCAN_COLUMN
    ; 扫完四列，AH 中是唯一按键的编号或初始值 FFH。
    MOV AL,AH
    RET
SCAN_MULTIPLE:
    MOV AL,0FEH
    RET

; ========== A～F 功能键 ==========
; AL 输入 KEY_READ 的结果。键码 0AH～0FH 分别对应 A～F。
; 返回 CF=1 表示已进入功能键分支，CF=0 时 AL 保留原值。
; 在对应分支的 STC 前填写动作，长一些的动作可用 CALL 调用自己的子程序。
; 动作结束后由 STC 设置返回标志，MAIN 紧接着用 JC 判断。
KEY_HANDLE_COMMAND:
    CMP AL,0AH
    JE KEY_COMMAND_A
    CMP AL,0BH
    JE KEY_COMMAND_B
    CMP AL,0CH
    JE KEY_COMMAND_C
    CMP AL,0DH
    JE KEY_COMMAND_D
    CMP AL,0EH
    JE KEY_COMMAND_E
    CMP AL,0FH
    JE KEY_COMMAND_F
    CLC
    RET

KEY_COMMAND_A:
    ; 在这里填写 A 键动作，例如启动计时。
    STC
    RET

KEY_COMMAND_B:
    ; 在这里填写 B 键动作，例如切换暂停或继续。
    STC
    RET

KEY_COMMAND_C:
    ; 在这里填写 C 键动作。与 04_SEG 一起使用时，清屏可调用 SEG_CLEAR。
    ; CALL SEG_CLEAR
    STC
    RET

KEY_COMMAND_D:
    ; 在这里填写 D 键动作，例如请求一次 ADC 采样。
    STC
    RET

KEY_COMMAND_E:
    ; 在这里填写 E 键动作，例如切换显示内容。
    STC
    RET

KEY_COMMAND_F:
    ; 在这里填写 F 键动作，例如停止当前任务。
    STC
    RET
