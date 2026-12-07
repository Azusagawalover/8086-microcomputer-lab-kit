#include "taskbuild.h"

static const char *const waveform_step[4] = {
    "DAC_SAW_STEP", "DAC_SQUARE_STEP", "DAC_TRIANGLE_STEP", "DAC_STAIR_STEP"
};

static void write_pit_init(TaskWriter *init, const TaskSpec *s, unsigned reload) {
    if (s->v[R_MS] == 0) return;
    task_write(init,
               "    MOV AX,0%04XH\n"
               "    CALL PIT_MODE3\n", reload & 0xffffu);
}

static void write_adc_output(TaskWriter *main, const TaskSpec *s, int display) {
    int threshold = s->v[R_THRESHOLD];
    int action = s->v[R_ADC_ACTION];
    task_write(main, "Q_ADC_OUTPUT:\n    MOV Q_ADC_VALUE,AL\n");
    if (threshold >= 0) {
        task_write(main, "    CMP AL,%d\n", threshold);
        if (action == 2) {
            task_write(main,
                       "    JBE Q_ADC_PUBLISH\n"
                       "    MOV AL,%d\n", threshold);
        } else {
            task_write(main, "    %s Q_ADC_PUBLISH\n", action == 0 ? "JAE" : "JB");
            if (display)
                task_write(main, "    CALL SEG_CLEAR\n    RET\n");
            else
                task_write(main, "    XOR AL,AL\n");
        }
        task_write(main, "Q_ADC_PUBLISH:\n");
    }
    task_write(main, "    CALL %s\n    RET\n", display ? "SEG_SHOW_U8" : "PPI_WRITE_PB");
}

static void write_bounded_adc_poll(TaskWriter *main) {
    task_write(main,
               "Q_ADC_POLL:\n"
               "    MOV DX,PPI_PA\n"
               "    MOV CX,ADC_DELAY_COUNT\n"
               "Q_ADC_WAIT_LOW:\n"
               "    IN AL,DX\n"
               "    TEST AL,ADC_EOC_MASK\n"
               "    JZ Q_ADC_LOW_SEEN\n"
               "    LOOP Q_ADC_WAIT_LOW\n"
               "    JMP Q_ADC_POLL_TIMEOUT\n"
               "Q_ADC_LOW_SEEN:\n"
               "    MOV CX,ADC_DELAY_COUNT\n"
               "Q_ADC_WAIT_HIGH:\n"
               "    IN AL,DX\n"
               "    TEST AL,ADC_EOC_MASK\n"
               "    JNZ Q_ADC_POLL_DONE\n"
               "    LOOP Q_ADC_WAIT_HIGH\n"
               "Q_ADC_POLL_TIMEOUT:\n"
               "    MOV Q_ADC_TIMEOUT,1\n"
               "    RET\n"
               "Q_ADC_POLL_DONE:\n"
               "    MOV Q_ADC_TIMEOUT,0\n"
               "    CALL ADC_READ\n"
               "    JMP Q_ADC_OUTPUT\n");
}

static void write_adc(const TaskSpec *s, Project *p, TaskWriter *main,
                      TaskWriter *data, TaskWriter *init, unsigned reload) {
    const int display = s->v[R_KIND] == TASK_ADC_DISPLAY;
    const int poll = s->v[R_ADC_WAIT] == TASK_ADC_POLL;
    const int eoc_irq = s->v[R_ADC_WAIT] == TASK_ADC_IRQ;
    const int display_delay = display && s->v[R_ADC_WAIT] == TASK_ADC_DELAY;
    const int paced = s->v[R_MS] > 0;

    task_write(data, "Q_ADC_VALUE DB 0              ; 最近一次 ADC 原始值\n");
    if (paced)
        task_write(data, "Q_ADC_DUE DB 0                ; 忙时合并待启动请求\n");
    if (eoc_irq)
        task_write(data, "Q_ADC_BUSY DB 0\n");
    if (poll)
        task_write(data, "Q_ADC_TIMEOUT DB 0             ; 1 表示 EOC 等待超时\n");
    if (display_delay)
        task_write(data,
                   "Q_ADC_WAIT_FRAMES EQU (ADC_DELAY_COUNT+SEG_DELAY_COUNT*6-1)/(SEG_DELAY_COUNT*6)\n"
                   "Q_ADC_LEFT DW 0\n");

    write_pit_init(init, s, reload);
    if (!display)
        task_write(init, "    XOR AL,AL\n    CALL PPI_WRITE_PB\n");
    task_write(main, "    CALL Q_ADC_STEP\n");
    if (display) task_write(main, "    CALL SEG_REFRESH\n");
    task_write(main, "    JMP MAIN\n\nQ_ADC_STEP:\n");

    if (paced) {
        task_write(main,
                   "    CALL PIC_TAKE%d\n"
                   "    OR AL,AL\n"
                   "    JZ Q_ADC_CHECK\n"
                   "    MOV Q_ADC_DUE,1\n"
                   "Q_ADC_CHECK:\n", p->wire.pit_irq);
    }
    if (eoc_irq) {
        task_write(main,
                   "    CMP Q_ADC_BUSY,0\n"
                   "    JE Q_ADC_START_NEXT\n"
                   "    CALL PIC_TAKE%d\n"
                   "    OR AL,AL\n"
                   "    JZ Q_ADC_RETURN\n"
                   "    MOV Q_ADC_BUSY,0\n"
                   "    CALL ADC_READ\n"
                   "    CALL Q_ADC_OUTPUT\n", p->wire.adc_irq);
    }
    if (display_delay) {
        task_write(main,
                   "    CMP Q_ADC_LEFT,0\n"
                   "    JE Q_ADC_START_NEXT\n"
                   "    DEC Q_ADC_LEFT\n"
                   "    JNZ Q_ADC_RETURN\n"
                   "    CALL ADC_READ\n"
                   "    CALL Q_ADC_OUTPUT\n");
    }
    if (eoc_irq || display_delay)
        task_write(main, "Q_ADC_START_NEXT:\n");
    if (paced) {
        task_write(main,
                   "    CMP Q_ADC_DUE,0\n"
                   "    JE Q_ADC_RETURN\n"
                   "    MOV Q_ADC_DUE,0\n");
    }
    if (eoc_irq)
        task_write(main,
                   "    CALL PIC_TAKE%d          ; 启动前清除旧事件\n"
                   "    MOV Q_ADC_BUSY,1\n"
                   "    CALL ADC_START\n", p->wire.adc_irq);
    else if (display_delay)
        task_write(main,
                   "    CALL ADC_START\n"
                   "    MOV Q_ADC_LEFT,Q_ADC_WAIT_FRAMES ; 等待时继续刷新\n");
    else if (poll)
        task_write(main, "    CALL ADC_START\n    CALL Q_ADC_POLL\n");
    else
        task_write(main, "    CALL ADC_SAMPLE_DELAY\n    CALL Q_ADC_OUTPUT\n");
    task_write(main, "Q_ADC_RETURN:\n    RET\n\n");

    if (poll) write_bounded_adc_poll(main);
    write_adc_output(main, s, display);
}

static void write_dac(const TaskSpec *s, Project *p, TaskWriter *main, TaskWriter *data,
                      TaskWriter *init, unsigned reload) {
    const int trigger = s->v[R_TRIGGER];
    const int wave_key = s->v[R_WAVE_KEY];
    const int ext_irq = trigger == TASK_KK1 ? p->wire.kk1_irq :
                        trigger == TASK_KK2 ? p->wire.kk2_irq : 0;
    const int switching = wave_key >= 0 || ext_irq != 0;
    const int paced = s->v[R_MS] > 0;
    unsigned i;

    if (switching)
        task_write(data, "Q_DAC_WAVE DB %d               ; 锯齿、方波、三角、阶梯\n", s->v[R_WAVE]);
    write_pit_init(init, s, reload);
    if (wave_key >= 0) {
        task_write(main,
                   "    CALL KEY_READ\n"
                   "    CMP AL,0%02XH\n"
                   "    JNE Q_DAC_SAMPLE\n"
                   "    INC Q_DAC_WAVE\n"
                   "    AND Q_DAC_WAVE,3\n"
                   "Q_DAC_SAMPLE:\n", (unsigned)wave_key);
    } else if (ext_irq) {
        task_write(main,
                   "    CALL PIC_TAKE%d\n"
                   "    ADD Q_DAC_WAVE,AL\n"
                   "    AND Q_DAC_WAVE,3\n", ext_irq);
    }
    if (paced) {
        task_write(main,
                   "    CALL PIC_TAKE%d\n"
                   "    XOR AH,AH\n"
                   "    MOV CX,AX\n"
                   "    JCXZ Q_DAC_RETURN\n"
                   "Q_DAC_NEXT:\n", p->wire.pit_irq);
    }
    task_write(main, "    CALL %s\n", switching ? "Q_DAC_OUTPUT" : waveform_step[s->v[R_WAVE]]);
    if (paced)
        task_write(main, "    LOOP Q_DAC_NEXT\nQ_DAC_RETURN:\n");
    task_write(main, "    JMP MAIN\n");
    if (!switching) return;

    task_write(main, "\nQ_DAC_OUTPUT:\n");
    for (i = 0; i < 3; ++i) {
        task_write(main,
                   "    CMP Q_DAC_WAVE,%u\n"
                   "    JNE Q_DAC_TRY%u\n"
                   "    JMP %s\n"
                   "Q_DAC_TRY%u:\n", i, i + 1, waveform_step[i], i + 1);
    }
    task_write(main, "    JMP %s\n", waveform_step[3]);
}

static void write_sram(const TaskSpec *s, TaskWriter *main, TaskWriter *data) {
    unsigned offset = (unsigned)s->v[R_MEM_ADDR], words = (unsigned)s->v[R_MEM_COUNT];
    task_write(data,
               "Q_SRAM_OK DB 0                 ; 1 通过，2 校验失败\n"
               "Q_SRAM_FAIL DW 0FFFFH          ; 失败字节偏移\n"
               "Q_SRAM_EXPECT DW 0\n"
               "Q_SRAM_ACTUAL DW 0\n");
    task_write(main,
               "    MOV SI,0%04XH\n"
               "    XOR BX,BX\n"
               "    MOV CX,%u\n"
               "Q_SRAM_WRITE:\n"
               "    CALL Q_SRAM_PATTERN\n"
               "    CALL SRAM_WRITE_WORD\n"
               "    INC BX\n"
               "    ADD SI,2\n"
               "    LOOP Q_SRAM_WRITE\n"
               "    MOV SI,0%04XH\n"
               "    XOR BX,BX\n"
               "    MOV CX,%u\n"
               "Q_SRAM_READ:\n"
               "    CALL Q_SRAM_PATTERN\n"
               "    MOV DX,AX\n"
               "    CALL SRAM_READ_WORD\n"
               "    CMP AX,DX\n"
               "    JNE Q_SRAM_MISMATCH\n"
               "    INC BX\n"
               "    ADD SI,2\n"
               "    LOOP Q_SRAM_READ\n"
               "    MOV Q_SRAM_OK,1\n"
               "    JMP Q_SRAM_REPORT\n"
               "Q_SRAM_MISMATCH:\n"
               "    MOV Q_SRAM_OK,2\n"
               "    MOV Q_SRAM_FAIL,SI\n"
               "    MOV Q_SRAM_EXPECT,DX\n"
               "    MOV Q_SRAM_ACTUAL,AX\n"
               "Q_SRAM_REPORT:\n"
               "    INT 3\n"
               "Q_SRAM_STOP:\n"
               "    JMP Q_SRAM_STOP\n\n"
               "Q_SRAM_PATTERN:\n", offset, words, offset, words);
    if (s->v[R_PATTERN] == 0)
        task_write(main, "    MOV AX,BX\n");
    else if (s->v[R_PATTERN] == 1)
        task_write(main,
                   "    MOV AX,55AAH\n"
                   "    TEST BX,1\n"
                   "    JZ Q_SRAM_PATTERN_DONE\n"
                   "    MOV AX,0AA55H\n"
                   "Q_SRAM_PATTERN_DONE:\n");
    else
        task_write(main, "    MOV AX,0FFFFH\n");
    task_write(main, "    RET\n");
}

const char *task_analog(const TaskSpec *s, Project *p) {
    TaskWriter code[3];
    unsigned tick_ms = 0, reload = 0;
    const char *error;
    int i;

    if (s->v[R_KIND] != TASK_SRAM && s->v[R_MS] > 0) {
        error = task_tick(s, &tick_ms, &reload);
        if (error) return error;
    }
    for (i = 0; i < 3; ++i)
        task_writer_init(&code[i], p->code[i], sizeof(p->code[i]));
    switch (s->v[R_KIND]) {
    case TASK_ADC_LED:
    case TASK_ADC_DISPLAY:
        write_adc(s, p, &code[0], &code[1], &code[2], reload);
        break;
    case TASK_DAC:
        write_dac(s, p, &code[0], &code[1], &code[2], reload);
        break;
    case TASK_SRAM:
        write_sram(s, &code[0], &code[1]);
        break;
    default:
        return "请选择 ADC、DAC 或 SRAM 生成方案。";
    }
    for (i = 0; i < 3; ++i)
        if (!code[i].ok) return "生成的模拟量或 SRAM 代码超过段容量。";
    return NULL;
}
