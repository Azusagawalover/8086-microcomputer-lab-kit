#include "taskbuild.h"

/* Both movement families use an inclusive path. Each event that crosses an
 * endpoint first lands on it. A subsequent event wraps or keeps that position.
 * The complete six-digit carousel uses modular rotation.
 */
static void write_path(TaskWriter *code, int right, int wrap)
{
    task_write(code,
        "\nDT_ADVANCE:\n"
        "    MOV AL,DT_POS\n"
        "    CMP AL,DT_LAST\n"
        "    JNE DT_MOVE\n");
    if (wrap) task_write(code, "    MOV DT_POS,DT_FIRST\n");
    task_write(code, "    RET\nDT_MOVE:\n");
    if (right) {
        task_write(code,
            "    SUB AL,DT_STEP\n"
            "    JC DT_EDGE\n"
            "    CMP AL,DT_LAST\n"
            "    JAE DT_STORE\n");
    } else {
        task_write(code,
            "    ADD AL,DT_STEP\n"
            "    CMP AL,DT_LAST\n"
            "    JBE DT_STORE\n");
    }
    task_write(code,
        "DT_EDGE:\n"
        "    MOV AL,DT_LAST\n"
        "DT_STORE:\n"
        "    MOV DT_POS,AL\n"
        "    RET\n");
}

static const char *write_clock(TaskWriter *init, const TaskSpec *s)
{
    const char *error;
    unsigned reload, base_ms;
    if (s->v[R_TRIGGER] != TASK_CLOCK) return NULL;
    error = task_tick(s, &base_ms, &reload);
    if (error || !base_ms) return error;
    task_write(init,
        "    ; 方式 3，板载时钟下每约 %u ms 推进一次\n"
        "    MOV AX,0%04XH\n"
        "    CALL PIT_MODE3\n", base_ms, reload & 0xFFFFu);
    return NULL;
}

static void write_event(TaskWriter *code, const TaskSpec *s, int led)
{
    if (s->v[R_TRIGGER] != TASK_KEY) {
        task_write(code,
            "    ; 取走本次积压的事件，每次最多 255 拍\n"
            "    CALL PIC_TAKE%d\n", s->v[R_IRQ]);
    } else if (led) {
        task_write(code, "    CALL DT_LED_KEY\n");
    } else {
        task_write(code,
            "    CALL KEY_READ\n"
            "    CMP AL,0FFH\n"
            "    JE DT_REFRESH\n");
        if (s->v[R_START_KEY] >= 0) {
            task_write(code,
                "    CMP AL,0%02XH\n"
                "    JNE DT_REFRESH\n", (unsigned)s->v[R_START_KEY]);
        }
        task_write(code, "    MOV AL,1\n");
    }
}

/* KEY_READ seizes PB to blank the segment bus. For the keyboard-to-LED
 * variant, use the same matrix mapping and three-scan debounce without
 * accessing PB, which remains dedicated to the LEDs.
 */
void task_write_led_key_data(TaskWriter *data)
{
    task_write(data,
        "DT_RAW DB 0FFH\n"
        "DT_FRAMES DB 0\n"
        "DT_LOCK DB 0\n");
}

void task_write_led_key(TaskWriter *code, int key, int raw)
{
    task_write(code,
        "\n; 键盘扫描保留 PB 的灯样，连续三帧确认按下或松开\n"
        "DT_LED_KEY:\n"
        "    CALL DT_KEY_SCAN\n"
        "    CMP AL,DT_RAW\n"
        "    JE DT_KEY_STABLE\n"
        "    MOV DT_RAW,AL\n"
        "    MOV DT_FRAMES,0\n"
        "DT_KEY_STABLE:\n"
        "    CMP DT_FRAMES,3\n"
        "    JAE DT_KEY_CONFIRM\n"
        "    INC DT_FRAMES\n"
        "    CMP DT_FRAMES,3\n"
        "    JB DT_KEY_NONE\n"
        "DT_KEY_CONFIRM:\n"
        "    CMP AL,0FFH\n"
        "    JNE DT_KEY_DOWN\n"
        "    MOV DT_LOCK,0\n"
        "    JMP SHORT DT_KEY_NONE\n"
        "DT_KEY_DOWN:\n"
        "    CMP AL,0FEH\n"
        "    JE DT_KEY_NONE\n"
        "    CMP DT_LOCK,0\n"
        "    JNE DT_KEY_NONE\n"
        "    MOV DT_LOCK,1\n");
    if (key >= 0) task_write(code, "    CMP AL,0%02XH\n    JNE DT_KEY_NONE\n", (unsigned)key);
    if (!raw) task_write(code,"    MOV AL,1\n");
    task_write(code,
        "    RET\n"
        "DT_KEY_NONE:\n");
    task_write(code, raw ? "    MOV AL,0FFH\n" : "    XOR AL,AL\n");
    task_write(code,
        "    RET\n"
        "\nDT_KEY_SCAN:\n"
        "    MOV AH,0FFH\n"
        "    MOV BX,00FEH\n"
        "DT_KEY_COL:\n"
        "    MOV AL,BL\n"
        "    CALL PPI_WRITE_PA\n"
        "    MOV CX,0200H\n"
        "DT_KEY_SETTLE:\n"
        "    LOOP DT_KEY_SETTLE\n"
        "    CALL PPI_READ_PC\n"
        "    NOT AL\n"
        "    AND AL,0FH\n"
        "    JZ DT_KEY_NEXT\n"
        "    CMP AH,0FFH\n"
        "    JNE DT_KEY_MULTIPLE\n"
        "    XOR DL,DL\n"
        "DT_KEY_ROW:\n"
        "    SHR AL,1\n"
        "    JC DT_KEY_ROW_FOUND\n"
        "    ADD DL,4\n"
        "    JMP SHORT DT_KEY_ROW\n"
        "DT_KEY_ROW_FOUND:\n"
        "    OR AL,AL\n"
        "    JNZ DT_KEY_MULTIPLE\n"
        "    ADD DL,BH\n"
        "    MOV AH,DL\n"
        "DT_KEY_NEXT:\n"
        "    ROL BL,1\n"
        "    INC BH\n"
        "    CMP BH,4\n"
        "    JB DT_KEY_COL\n"
        "    JMP SHORT DT_KEY_RELEASE\n"
        "DT_KEY_MULTIPLE:\n"
        "    MOV AH,0FEH\n"
        "DT_KEY_RELEASE:\n"
        "    MOV AL,0FFH\n"
        "    CALL PPI_WRITE_PA\n"
        "    MOV AL,AH\n"
        "    RET\n");
}

static const char *build_led(const TaskSpec *s, TaskWriter *code, TaskWriter *data, TaskWriter *init)
{
    int key = s->v[R_TRIGGER] == TASK_KEY;
    task_write(data,
        "DT_FIRST EQU %d\n"
        "DT_LAST EQU %d\n"
        "DT_STEP EQU %d\n"
        "DT_POS DB DT_FIRST\n",
        s->v[R_FIRST], s->v[R_LAST], s->v[R_STEP]);
    if (key) {
        task_write_led_key_data(data);
        task_write(init, "    MOV AL,0FFH\n    CALL PPI_WRITE_PA\n");
    }
    task_write(init, "    MOV AL,0%02XH\n    CALL PPI_WRITE_PB\n",
               1u << s->v[R_FIRST]);
    write_event(code, s, 1);
    task_write(code,
        "    OR AL,AL\n"
        "    JZ MAIN\n"
        "    XOR AH,AH\n"
        "    MOV CX,AX\n"
        "DT_EVENTS:\n"
        "    CALL DT_ADVANCE\n"
        "    LOOP DT_EVENTS\n"
        "    MOV CL,DT_POS\n"
        "    MOV AL,1\n"
        "    SHL AL,CL\n"
        "    CALL PPI_WRITE_PB\n"
        "    JMP MAIN\n");
    write_path(code, s->v[R_RIGHT], s->v[R_WRAP]);
    if (key) task_write_led_key(code, s->v[R_START_KEY], 0);
    return write_clock(init, s);
}

static void write_carousel(TaskWriter *code, int right, int wrap)
{
    task_write(code, "\nDT_ADVANCE:\n");
    if (wrap) {
        task_write(code, "    MOV AL,DT_POS\n");
        if (right) {
            task_write(code,
                "    ADD AL,DT_STEP\n"
                "    CMP AL,6\n"
                "    JB DT_CAR_STORE\n"
                "    SUB AL,6\n");
        } else {
            task_write(code,
                "    SUB AL,DT_STEP\n"
                "    JNC DT_CAR_STORE\n"
                "    ADD AL,6\n");
        }
        task_write(code, "DT_CAR_STORE:\n    MOV DT_POS,AL\n");
    }
    task_write(code, "    RET\n");
}

static const char *build_scroll(const TaskSpec *s, TaskWriter *code, TaskWriter *data, TaskWriter *init)
{
    int i, digits[6];
    int count = s->v[R_DIGIT_LEN], value = s->v[R_DIGITS];
    int right = s->v[R_RIGHT], wrap = s->v[R_WRAP];
    int fixed = s->v[R_TRIGGER] == TASK_CLOCK && s->v[R_MS] == 0;
    int initial = right ? 0 : 6 - count;
    int limit = right ? 6 - count : 0;
    for (i = count - 1; i >= 0; i--) {
        digits[i] = value % 10;
        value /= 10;
    }
    task_write(data,
        "DT_LENGTH EQU %d\n"
        "DT_FIRST EQU %d\n"
        "DT_LAST EQU %d\n"
        "DT_STEP EQU %d\n"
        "DT_POS DB DT_FIRST\n"
        "DT_CONTENTS DB ", count, initial, limit, s->v[R_STEP]);
    for (i = 0; i < count; i++) task_write(data, "%s%d", i ? "," : "", digits[i]);
    task_write(data, " ; 从左到右的数字，保留前导零\n");
    task_write(init,
        "    LEA SI,DT_CONTENTS\n"
        "    MOV CX,DT_LENGTH\n"
        "DT_ENCODE:\n"
        "    MOV AL,[SI]\n"
        "    CALL SEG_ENCODE\n"
        "    MOV [SI],AL\n"
        "    INC SI\n"
        "    LOOP DT_ENCODE\n"
        "    CALL DT_RENDER\n");
    if (!fixed) {
        write_event(code, s, 0);
        task_write(code,
            "    OR AL,AL\n"
            "    JZ DT_REFRESH\n"
            "    XOR AH,AH\n"
            "    MOV CX,AX\n"
            "DT_EVENTS:\n"
            "    CALL DT_ADVANCE\n"
            "    LOOP DT_EVENTS\n"
            "    CALL DT_RENDER\n"
            "DT_REFRESH:\n");
    }
    task_write(code, "    CALL SEG_REFRESH\n    JMP MAIN\n");
    if (!fixed) {
        if (count == 6) write_carousel(code, right, wrap);
        else write_path(code, !right, wrap);
    }
    task_write(code,
        "\n; 重建段码缓冲，主循环持续动态扫描\n"
        "DT_RENDER:\n"
        "    CALL SEG_CLEAR\n"
        "    LEA SI,DT_CONTENTS\n"
        "    XOR BX,BX\n"
        "    MOV BL,DT_POS\n"
        "    MOV CX,DT_LENGTH\n"
        "DT_COPY:\n"
        "    MOV AL,[SI]\n"
        "    MOV DIGITS[BX],AL\n"
        "    INC SI\n"
        "    INC BX\n");
    if (count == 6 && wrap) {
        task_write(code,
            "    CMP BX,6\n"
            "    JB DT_COPY_NEXT\n"
            "    XOR BX,BX\n"
            "DT_COPY_NEXT:\n");
    }
    task_write(code, "    LOOP DT_COPY\n    RET\n");
    return write_clock(init, s);
}

const char *task_digital(const TaskSpec *s, Project *p)
{
    TaskWriter code, data, init;
    const char *error = NULL;
    task_writer_init(&code, p->code[0], sizeof(p->code[0]));
    task_writer_init(&data, p->code[1], sizeof(p->code[1]));
    task_writer_init(&init, p->code[2], sizeof(p->code[2]));
    if (s->v[R_KIND] == TASK_SWITCH) {
        task_write(&code,
            "    ; 开关 K0～K7 的状态随时送到 D0～D7\n"
            "    CALL PPI_READ_PA\n"
            "    CALL PPI_WRITE_PB\n");
    } else if (s->v[R_KIND] == TASK_LED) error = build_led(s, &code, &data, &init);
    else if (s->v[R_KIND] == TASK_SCROLL) error = build_scroll(s, &code, &data, &init);
    else return "所选题型不是数字输出题。";
    if (error) return error;
    return code.ok && data.ok && init.ok ? NULL : "数字输出代码超过编辑区容量。";
}
