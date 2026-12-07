#include "taskbuild.h"

static unsigned reload_word(unsigned reload) {
    return reload == 65536U ? 0U : reload;
}

/* The initial one-shot prevents the mode-3 initial high level from counting
 * as an elapsed period. Once the one-shot has elapsed, OUT0 is already high
 * when the periodic mode is selected.
 */
static void write_event_loop(TaskWriter *w, const int *r) {
    task_write(w, "QTM_KEYS:\n");
    if (r[R_START_KEY] >= 0 || r[R_PAUSE_KEY] >= 0 || r[R_RESET_KEY] >= 0)
        task_write(w, "    CALL KEY_READ\n");
    if (r[R_RESET_KEY] >= 0)
        task_write(w, "    CMP AL,%02XH\n    JNE QTM_CHECK_PAUSE\n"
                      "    CALL QTM_RESET\n    JMP QTM_DRAW\n",
                   (unsigned)r[R_RESET_KEY]);
    task_write(w, "QTM_CHECK_PAUSE:\n");
    if (r[R_PAUSE_KEY] >= 0)
        task_write(w, "    CMP AL,%02XH\n    JNE QTM_CHECK_START\n"
                      "    CALL QTM_PAUSE\n    JMP QTM_DRAW\n",
                   (unsigned)r[R_PAUSE_KEY]);
    task_write(w, "QTM_CHECK_START:\n");
    if (r[R_START_KEY] >= 0)
        task_write(w, "    CMP AL,%02XH\n    JNE QTM_EVENTS\n"
                      "    CALL QTM_START\n    JMP QTM_DRAW\n",
                   (unsigned)r[R_START_KEY]);
    task_write(w,
        "\nQTM_EVENTS:\n"
        "    CALL PIC_TAKE%d\n"
        "    CMP QTM_STATE,1\n"
        "    JNE QTM_DRAW\n"
        "    OR AL,AL\n"
        "    JZ QTM_DRAIN\n"
        "    CMP QTM_FIRST_TICK,0\n"
        "    JE QTM_ENQUEUE\n"
        "    CALL PIT_OUT0         ; 方式0计满才接受首拍\n"
        "    TEST AL,80H\n"
        "    JZ QTM_DRAIN\n"
        "    MOV QTM_FIRST_TICK,0\n"
        "    MOV AX,QTM_RELOAD\n"
        "    CALL PIT_MODE3        ; OUT0已为高，转入连续计时\n"
        "    MOV AL,1\n"
        "QTM_ENQUEUE:\n"
        "    XOR AH,AH\n"
        "    ADD QTM_QUEUE,AX\n"
        "    JNC QTM_DRAIN\n"
        "    MOV QTM_QUEUE,0FFFFH\n"
        "QTM_DRAIN:\n"
        "    MOV CX,4              ; 分批处理积压，再扫键和刷新\n"
        "QTM_NEXT_TICK:\n"
        "    CMP QTM_QUEUE,0\n"
        "    JE QTM_DRAW\n"
        "    DEC QTM_QUEUE\n"
        "    CALL QTM_TICK\n"
        "    CMP QTM_STATE,1\n"
        "    JNE QTM_DRAW\n"
        "    LOOP QTM_NEXT_TICK\n", r[R_IRQ]);
}

static void write_display(TaskWriter *w, const int *r, int flash) {
    int i;
    task_write(w,
        "\nQTM_DRAW:\n"
        "    CMP QTM_BLANK,0\n"
        "    JE QTM_FORMAT\n"
        "    CALL SEG_CLEAR\n"
        "    JMP QTM_REFRESH\n"
        "QTM_FORMAT:\n"
        "    MOV AX,QTM_VALUE\n"
        "    CALL %s\n", r[R_SECONDS] ? "QTM_SHOW_SECONDS" : "SEG_SHOW_MMSS");
    if (flash) {
        task_write(w,
            "    CMP QTM_STATE,1\n"
            "    JNE QTM_REFRESH\n"
            "    CMP QTM_DARK,0\n"
            "    JE QTM_REFRESH\n");
        for (i = 0; i < 6; i++)
            if ((r[R_FLASH_MASK] & (1 << i)) != 0)
                task_write(w, "    MOV DIGITS+%d,0\n", i);
    }
    task_write(w,
        "QTM_REFRESH:\n"
        "    CALL SEG_REFRESH\n"
        "    JMP MAIN\n");
    if (r[R_SECONDS]) {
        task_write(w,
            "\nQTM_SHOW_SECONDS:          ; AX为总秒数，显示四位十进制\n"
            "    CALL SEG_CLEAR\n"
            "    LEA SI,DIGITS+3\n"
            "    MOV BX,10\n"
            "    MOV CX,4\n"
            "QTM_NEXT_DIGIT:\n"
            "    XOR DX,DX\n"
            "    DIV BX\n"
            "    PUSH AX\n"
            "    MOV AL,DL\n"
            "    CALL SEG_ENCODE\n"
            "    MOV [SI],AL\n"
            "    POP AX\n"
            "    DEC SI\n"
            "    LOOP QTM_NEXT_DIGIT\n"
            "    RET\n");
    }
}

static void write_controls(TaskWriter *w, const int *r, int flash) {
    if (r[R_RESET_KEY] >= 0) {
        task_write(w,
            "\nQTM_RESET:\n"
            "    MOV QTM_STATE,0\n"
            "    MOV QTM_VALUE,%s\n"
            "    MOV QTM_BLANK,%d\n"
            "    CALL QTM_ZERO_PHASE\n"
            "    CALL QTM_DROP_EVENTS\n"
            "    RET\n", r[R_RESET] == 1 ? "0" : "QTM_BEGIN", r[R_RESET] == 2);
    }
    task_write(w, "\nQTM_START:\n");
    if (!r[R_RESTART]) {
        task_write(w,
            "    CMP QTM_STATE,1\n"
            "    JNE QTM_NEW_RUN\n"
            "    RET\n"
            "QTM_NEW_RUN:\n");
    }
    task_write(w,
        "    MOV QTM_VALUE,QTM_BEGIN\n"
        "    MOV QTM_BLANK,0\n"
        "    CALL QTM_ZERO_PHASE\n");
    if (flash) task_write(w, "    CALL QTM_FLASH_START\n");
    task_write(w, "    JMP QTM_ARM\n");
    if (r[R_PAUSE_KEY] >= 0) {
        task_write(w,
            "\nQTM_PAUSE:\n"
            "    CMP QTM_STATE,1\n"
            "    JNE QTM_RESUME_CHECK\n"
            "    MOV QTM_STATE,2\n"
            "    CALL QTM_DROP_EVENTS\n"
            "    RET\n"
            "QTM_RESUME_CHECK:\n"
            "    CMP QTM_STATE,2\n"
            "    JE QTM_RESUME\n"
            "    RET\n"
            "QTM_RESUME:\n");
        if (!r[R_KEEP_PHASE]) {
            task_write(w, "    CALL QTM_ZERO_PHASE\n");
            if (flash) task_write(w, "    CALL QTM_FLASH_START\n");
        }
        task_write(w, "    JMP QTM_ARM\n");
    }
    task_write(w,
        "\nQTM_ARM:\n"
        "    CALL QTM_DROP_EVENTS\n"
        "    MOV AX,QTM_RELOAD\n"
        "    CALL PIT_MODE0\n"
        "    MOV QTM_FIRST_TICK,1\n"
        "    MOV QTM_STATE,1\n"
        "    RET\n"
        "\nQTM_DROP_EVENTS:\n"
        "    MOV QTM_QUEUE,0\n"
        "    MOV QTM_FIRST_TICK,0\n"
        "    CALL PIC_TAKE%d\n"
        "    RET\n"
        "\nQTM_ZERO_PHASE:\n"
        "    MOV QTM_PHASE,0\n", r[R_IRQ]);
    if (flash) {
        task_write(w,
            "    MOV QTM_FLASH_PHASE,0\n"
            "    MOV QTM_FLASHING,0\n"
            "    MOV QTM_DARK,0\n");
    }
    task_write(w, "    RET\n");
}

static void write_ticks(TaskWriter *w, const int *r, int flash) {
    static const char *wave[] = {"DAC_SAW_STEP", "DAC_SQUARE_STEP",
                                "DAC_TRIANGLE_STEP", "DAC_STAIR_STEP"};
    task_write(w, "\nQTM_TICK:\n");
    if (r[R_AUX_DAC]) task_write(w, "    CALL %s\n", wave[r[R_WAVE]]);
    task_write(w,
        "    INC QTM_PHASE\n"
        "    CMP QTM_PHASE,QTM_VALUE_EVERY\n"
        "    JB QTM_AFTER_VALUE\n"
        "    MOV QTM_PHASE,0\n"
        "    %s QTM_VALUE\n"
        "    CMP QTM_VALUE,QTM_END\n"
        "    JNE QTM_AFTER_VALUE\n"
        "    CALL QTM_FINISH\n"
        "    RET\n"
        "QTM_AFTER_VALUE:\n", r[R_KIND] == TASK_UP ? "INC" : "DEC");
    if (flash) {
        task_write(w,
            "    CMP QTM_FLASHING,0\n"
            "    JNE QTM_BLINK\n"
            "    CALL QTM_FLASH_START\n"
            "    RET\n"
            "QTM_BLINK:\n"
            "    INC QTM_FLASH_PHASE\n"
            "    CMP QTM_FLASH_PHASE,QTM_FLASH_EVERY\n"
            "    JB QTM_TICK_DONE\n"
            "    MOV QTM_FLASH_PHASE,0\n"
            "    XOR QTM_DARK,1\n"
            "QTM_TICK_DONE:\n");
    }
    task_write(w,
        "    RET\n"
        "\nQTM_FINISH:\n"
        "    MOV QTM_STATE,3\n"
        "    MOV QTM_QUEUE,0\n"
        "    MOV QTM_BLANK,%d\n"
        "    RET\n", r[R_FINISH] == 1);
    if (flash) {
        task_write(w,
            "\nQTM_FLASH_START:            ; 进入阈值时先保持一拍亮\n"
            "    MOV AX,%s\n"
            "    SUB AX,%s\n"
            "    JZ QTM_FLASH_TEST_DONE\n"
            "    CMP AX,QTM_FLASH_DISTANCE\n"
            "    JA QTM_FLASH_TEST_DONE\n"
            "    MOV QTM_FLASH_PHASE,0\n"
            "    MOV QTM_DARK,0\n"
            "    MOV QTM_FLASHING,1\n"
            "QTM_FLASH_TEST_DONE:\n"
            "    RET\n",
            r[R_KIND] == TASK_UP ? "QTM_END" : "QTM_VALUE",
            r[R_KIND] == TASK_UP ? "QTM_VALUE" : "QTM_END");
    }
}

const char *task_timer(const TaskSpec *s, Project *p) {
    TaskWriter w[3];
    unsigned ms, reload;
    int i, flash;
    const int *r = s->v;
    const char *error = task_tick(s, &ms, &reload);
    if (error) return error;
    flash = r[R_FLASH_AT] >= 0;
    for (i = 0; i < 3; i++) task_writer_init(&w[i], p->code[i], EDIT_CAP);
    task_write(&w[1],
        "QTM_BEGIN EQU %d\n"
        "QTM_END EQU %d\n"
        "QTM_RELOAD EQU %s%04XH\n"
        "QTM_VALUE_EVERY EQU %u\n"
        "QTM_STATE DB 0            ; 待机、运行、暂停、到时\n"
        "QTM_VALUE DW QTM_BEGIN\n"
        "QTM_BLANK DB 0\n"
        "QTM_PHASE DW 0\n"
        "QTM_QUEUE DW 0\n"
        "QTM_FIRST_TICK DB 0\n",
        r[R_FIRST], r[R_LAST], reload_word(reload) >= 0xA000U ? "0" : "",
        reload_word(reload), (unsigned)r[R_MS] / ms);
    if (flash) {
        task_write(&w[1],
            "QTM_FLASH_DISTANCE EQU %d\n"
            "QTM_FLASH_EVERY EQU %u\n"
            "QTM_FLASH_PHASE DW 0\n"
            "QTM_FLASHING DB 0\n"
            "QTM_DARK DB 0\n",
            r[R_FLASH_AT], (unsigned)r[R_FLASH_MS] / ms);
    }
    task_write(&w[2],
        "    MOV QTM_STATE,0\n"
        "    MOV QTM_VALUE,QTM_BEGIN\n"
        "    MOV QTM_BLANK,0\n"
        "    CALL QTM_ZERO_PHASE\n");
    if (r[R_START_KEY] < 0) {
        /* Start automatically from MAIN after the core has installed the PIC. */
        task_write(&w[1], "QTM_AUTO_START DB 1\n");
        task_write(&w[0],
            "    CMP QTM_AUTO_START,0\n"
            "    JE QTM_KEYS\n"
            "    MOV QTM_AUTO_START,0\n"
            "    CALL QTM_START\n");
    }
    write_event_loop(&w[0], r);
    write_display(&w[0], r, flash);
    write_controls(&w[0], r, flash);
    write_ticks(&w[0], r, flash);
    for (i = 0; i < 3; i++) {
        if (!w[i].ok) return "计时代码超出工程编辑区容量。";
    }
    return NULL;
}
