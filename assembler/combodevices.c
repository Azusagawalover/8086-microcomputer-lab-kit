#include "combo.h"
#include "comboadcbatch.h"
#include "comboadctime.h"
#include "combodacplay.h"
#include "comboexternal.h"

static const char *const wave_step[] = {
    "DAC_SAW_STEP", "DAC_SQUARE_STEP", "DAC_TRIANGLE_STEP", "DAC_STAIR_STEP"
};

static int uses_action(const ComboSpec *spec, int action)
{
    int index;
    for (index = 0; index < spec->rows; ++index) {
        if (spec->rule[index].action == action) return 1;
    }
    return 0;
}

void combo_device_action(const ComboRule *rule, int index,
                         const ComboPlan *plan, ComboAsm *code)
{
    TaskWriter *main = &code->main;
    ComboSramAccess access;
    ComboSramIndexedAccess indexed;
    switch (rule->action) {
    case CA_EXT_ARM:
        combo_ext_action(rule, main);
        break;
    case CA_ADC_START:
        task_write(main, "    CALL C_ADC_BEGIN\n");
        break;
    case CA_ADC_CANCEL:
        task_write(main, "    CALL C_ADC_CANCEL\n");
        break;
    case CA_ADC_BAND_SESSION:
        combo_adc_band_emit_session(&plan->adc_bands, (unsigned)rule->arg, (unsigned)rule->extra, main);
        combo_adc_batch_emit_end_session(plan, (unsigned)rule->arg, index + 1, main);
        break;
    case CA_ADC_BAND_MEAN:
        combo_adc_band_emit_mean(plan->adc_mean_watch[index], (unsigned)rule->arg, main);
        break;
    case CA_ADC_BATCH_START:
        combo_adc_batch_emit_action(plan, rule, index + 1, main);
        break;
    case CA_ADC_BATCH_CANCEL:
        if (plan->adc_batch_sessions)
            task_write(main, "    MOV C_ADC_BATCH_BINDING,0\n    MOV C_ADC_BATCH_INFLIGHT,0\n");
        combo_adc_batch_emit_cancel(main);
        break;
    case CA_ADC_BATCH_STORE:
        combo_adc_batch_emit_store((unsigned)rule->arg, rule->extra, index, main);
        break;
    case CA_DAC_TABLE_START:
        combo_dac_play_emit_start(main, (unsigned)rule->arg, rule->extra);
        break;
    case CA_DAC_TABLE_START_REVERSE:
        combo_dac_play_emit_start_reverse(main, (unsigned)rule->arg, rule->extra);
        break;
    case CA_DAC_TABLE_PAUSE:
        combo_dac_play_emit_pause(main, rule->arg);
        break;
    case CA_DAC_TABLE_STEP:
        combo_dac_play_emit_step(main);
        break;
    case CA_DAC_TABLE_STOP:
        combo_dac_play_emit_stop(main, rule->arg);
        break;
    case CA_DAC_STEP:
        task_write(main, "    MOV C_DAC_WAVE,%d\n    CALL %s\n", rule->arg, wave_step[rule->arg]);
        break;
    case CA_DAC_SELECT:
        task_write(main, "    MOV C_DAC_WAVE,%d\n", rule->arg);
        break;
    case CA_DAC_NEXT:
        task_write(main, "    CALL C_DAC_NEXT\n");
        break;
    case CA_DAC_ADC:
        task_write(main, "    CALL C_DAC_FROM_ADC\n");
        break;
    case CA_DAC_SET:
    case CA_SRAM_VERIFY:
        task_write(main,
                   "    PUSH AX\n"
                   "    MOV AL,%d\n"
                   "    CALL %s\n"
                   "    POP AX\n", rule->arg,
                   rule->action == CA_DAC_SET ? "DAC_WRITE" : "C_SRAM_BEGIN");
        break;
    case CA_SRAM_LOG_ADC:
        task_write(main, "    CALL C_SRAM_LOG_ADC\n");
        break;
    case CA_SRAM_LOAD_VALUE:
    case CA_SRAM_STORE_VALUE:
        task_write(main,
                   "    PUSH SI\n"
                   "    MOV SI,C_SRAM_BASE+%d\n"
                   "    CALL %s\n"
                   "    POP SI\n", rule->arg * 2,
                   rule->action == CA_SRAM_LOAD_VALUE ? "C_SRAM_LOAD_AT" : "C_SRAM_STORE_AT");
        break;
    case CA_SRAM_RECORD_DEFINE:
        break;
    case CA_SRAM_RECORD_LOAD:
    case CA_SRAM_RECORD_STORE:
    case CA_SRAM_RECORD_APPEND:
    case CA_SRAM_RECORD_NEXT:
    case CA_SRAM_RECORD_REWIND:
        if (!combo_sram_record_access(&plan->records, rule->action, rule->arg, rule->extra, &access)) {
            int mark = (plan->sram_sparse.tracked & (1u << (access.record - 1u))) != 0;
            combo_sram_record_emit(&plan->records, &access, (unsigned)index + 1u, mark, main);
            if (rule->action == CA_SRAM_RECORD_REWIND)
                combo_sram_sparse_emit_rewind(&plan->sram_sparse, access.record, main);
        }
        break;
    case CA_SRAM_RECORD_LOAD_VAR:
    case CA_SRAM_RECORD_STORE_VAR:
    case CA_SRAM_RECORD_NEXT_VALID:
    case CA_SRAM_RECORD_VALID_COUNT:
    case CA_SRAM_RECORD_CLEAR_VALID:
        if (!combo_sram_indexed_access(&plan->records, rule->action - CA_SRAM_RECORD_LOAD_VAR,
                                       rule->arg, rule->extra, &indexed))
            combo_sram_indexed_emit(&plan->records, &plan->sram_sparse, &indexed, (unsigned)index + 1u, main);
        break;
    case CA_SRAM_CAPTURE_FIELDS:
        combo_sram_capture_emit((unsigned)index + 1u, main);
        break;
    case CA_SRAM_READ_FIELDS:
        combo_sram_group_read_emit((unsigned)index + 1u, main);
        break;
    default:
        break;
    }
}

static void adc_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *code)
{
    TaskWriter *data = &code->data;
    TaskWriter *init = &code->init;
    unsigned settled_intervals;
    task_write(data,
               "C_ADC_VALUE DB 0       ; 最近有效采样码\n"
               "C_ADC_VALID DB 0\n"
               "C_ADC_DONE DB 0\n"
               "C_ADC_BUSY DB 0\n"
               "C_ADC_TIMEOUT DB 0    ; 最近一次请求超时\n"
               "C_ADC_TIMEOUT_EVENT DB 0\n");
    task_write(init,
               "    MOV C_ADC_VALUE,0\n"
               "    MOV C_ADC_VALID,0\n"
               "    MOV C_ADC_DONE,0\n"
               "    MOV C_ADC_BUSY,0\n"
               "    MOV C_ADC_TIMEOUT,0\n"
               "    MOV C_ADC_TIMEOUT_EVENT,0\n");
    if (spec->adc_mode == 0) {
        /* A take can initially observe edges queued before START. Two
         * batches establish a post-start edge. Wait full later intervals
         * until at least 1 ms at the board's 18.432 kHz has passed. */
        settled_intervals = (19u + plan->reload - 1u) / plan->reload;
        task_write(data,
                   "C_ADC_BATCHES EQU %u\n"
                   "C_ADC_LEFT DB 0\n", 2u + settled_intervals);
        task_write(init, "    MOV C_ADC_LEFT,0\n");
    } else if (!plan->adc_timeout_ticks) {
        task_write(data,
                   "C_ADC_POLL_LIMIT EQU %u\n"
                   "C_ADC_POLLS DW 0\n", spec->adc_mode == 1 ? 4096u : 65535u);
        task_write(init, "    MOV C_ADC_POLLS,0\n");
    }
}

static void sram_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *code)
{
    TaskWriter *data = &code->data;
    TaskWriter *init = &code->init;
    task_write(data,
               "C_SRAM_BASE EQU %d\n"
               "C_SRAM_WORDS EQU %d\n"
               "C_SRAM_RESULT DB 0     ; 1 校验通过，2 校验失败\n"
               "C_SRAM_DONE DB 0\n"
               "C_SRAM_PHASE DB 0\n", spec->sram_offset, spec->sram_words);
    task_write(init, "    MOV C_SRAM_RESULT,0\n    MOV C_SRAM_DONE,0\n    MOV C_SRAM_PHASE,0\n");
    if (plan->verify_words) {
        task_write(data,
                   "C_SRAM_PATTERN DB 0\n"
                   "C_SRAM_INDEX DW 0\n"
                   "C_SRAM_FAIL DW 0FFFFH  ; 首个不符的字节偏移\n"
                   "C_SRAM_EXPECT DW 0\n"
                   "C_SRAM_ACTUAL DW 0\n");
        task_write(init,
                   "    MOV C_SRAM_PATTERN,0\n"
                   "    MOV C_SRAM_INDEX,0\n"
                   "    MOV C_SRAM_FAIL,0FFFFH\n"
                   "    MOV C_SRAM_EXPECT,0\n"
                   "    MOV C_SRAM_ACTUAL,0\n");
    }
    if (plan->log_adc) {
        task_write(data, "C_SRAM_LOG_INDEX DW 0\n");
        task_write(init, "    MOV C_SRAM_LOG_INDEX,0\n");
    }
    if (plan->log_adc && plan->verify_words) {
        task_write(data,
                   "C_SRAM_LOG_PENDING DB 0\n"
                   "C_SRAM_LOG_VALUE DB 0\n");
        task_write(init, "    MOV C_SRAM_LOG_PENDING,0\n    MOV C_SRAM_LOG_VALUE,0\n");
    }
}

void combo_device_data(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *code)
{
    if (plan->ext_clock) {
        task_write(&code->init,
            "    ; 外部计数连线：KK%d+ 接 8254 CLK0，OUT0 接系统 MIR%d，GATE0 保持高电平。\n",
            plan->ext_clock, plan->wire.pit_irq);
        combo_ext_data(code);
    }
    if (plan->adc) adc_data(spec, plan, code);
    if (plan->adc_bands.count)
        combo_adc_band_data(&plan->adc_bands, &code->data, &code->init);
    if (plan->adc_batch) combo_adc_batch_data(code);
    if (plan->adc_batch_sessions) combo_adc_batch_binding_data(code);
    if (plan->adc_timeout_ticks) combo_adc_time_data(plan->adc_timeout_ticks, code);
    else if (plan->adc_guard) combo_adc_time_guard_data(code);
    if (plan->dac_table)
        combo_dac_play_emit_data(&code->data, &code->init, spec->dac_samples, spec->dac_sample_count);
    if (plan->dac) {
        task_write(&code->data, "C_DAC_WAVE DB 0\n");
        task_write(&code->init, "    MOV C_DAC_WAVE,0\n");
    }
    if (plan->legacy_sram) sram_data(spec, plan, code);
    combo_sram_record_data(&plan->records, &code->data, &code->init);
    combo_sram_sparse_data(&plan->records, &plan->sram_sparse, &code->data, &code->init);
}

static void adc_begin(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *main)
{
    task_write(main,
               "\nC_ADC_BEGIN:\n"
               "    PUSHF\n"
               "    PUSH AX\n"
               "    CMP C_ADC_BUSY,0\n"
               "    JNE C_ADC_BEGIN_END\n");
    if (plan->adc_guard) combo_adc_time_emit_arm_guard(main, "C_ADC_BEGIN_END");
    task_write(main, "    MOV C_ADC_TIMEOUT,0\n");
    if (spec->adc_mode == 2)
        task_write(main, "    CALL PIC_TAKE%d    ; 清除旧的 EOC 事件\n", plan->wire.adc_irq);
    if (spec->adc_mode == 0)
        task_write(main, "    MOV C_ADC_LEFT,C_ADC_BATCHES\n");
    else if (!plan->adc_timeout_ticks)
        task_write(main, "    MOV C_ADC_POLLS,C_ADC_POLL_LIMIT\n");
    combo_adc_band_emit_begin(&plan->adc_bands, main);
    if (plan->adc_batch_sessions) task_write(main, "    CALL C_ADC_BATCH_SAMPLE_BEGIN\n");
    task_write(main,
               "    MOV C_ADC_BUSY,1\n"
               "    CALL ADC_START\n");
    if (plan->adc_timeout_ticks) combo_adc_time_emit_arm(main);
    task_write(main,
               "C_ADC_BEGIN_END:\n"
               "    POP AX\n"
               "    POPF\n"
               "    RET\n");
}

static void adc_cancel(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *main)
{
    task_write(main, "C_ADC_CANCEL:\n");
    combo_adc_band_emit_break(&plan->adc_bands, "C_ADC_CANCEL_BAND_END", main);
    if (plan->adc_batch_sessions) task_write(main, "    MOV C_ADC_BATCH_INFLIGHT,0\n");
    if (plan->adc_guard) combo_adc_time_emit_abandon(main);
    task_write(main,
               "    MOV C_ADC_BUSY,0\n"
               "    MOV C_ADC_DONE,0\n"
               "    MOV C_ADC_TIMEOUT_EVENT,0\n");
    if (spec->adc_mode == 0) task_write(main, "    MOV C_ADC_LEFT,0\n");
    else if (!plan->adc_timeout_ticks) task_write(main, "    MOV C_ADC_POLLS,0\n");
    task_write(main, "    RET\n");
}

static void adc_poll(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *main)
{
    task_write(main, "C_ADC_POLL_STEP:\n");
    if (spec->adc_mode == 1) {
        task_write(main,
                   "    PUSHF\n"
                   "    PUSH AX\n"
                   "    PUSH DX\n");
        if (plan->adc_guard) combo_adc_time_emit_poll_guard(main, "C_ADC_POLL_END");
        task_write(main,
                   "    CMP C_ADC_BUSY,0\n"
                   "    JE C_ADC_POLL_END\n"
                   "    MOV DX,PPI_PA\n"
                   "    IN AL,DX\n"
                   "    CMP C_ADC_BUSY,1\n"
                   "    JNE C_ADC_POLL_HIGH\n"
                   "    TEST AL,ADC_EOC_MASK\n"
                   "    JNZ C_ADC_POLL_WAIT\n"
                   "    MOV C_ADC_BUSY,2\n");
        if (!plan->adc_timeout_ticks) task_write(main, "    MOV C_ADC_POLLS,C_ADC_POLL_LIMIT\n");
        task_write(main,
                   "    JMP C_ADC_POLL_END\n"
                   "C_ADC_POLL_HIGH:\n"
                   "    TEST AL,ADC_EOC_MASK\n"
                   "    JZ C_ADC_POLL_WAIT\n"
                   "    CALL C_ADC_FINISH\n"
                   "    JMP C_ADC_POLL_END\n"
                   "C_ADC_POLL_WAIT:\n");
        if (!plan->adc_timeout_ticks)
            task_write(main, "    DEC C_ADC_POLLS\n    JNZ C_ADC_POLL_END\n    CALL C_ADC_EXPIRE\n");
        task_write(main,
                   "C_ADC_POLL_END:\n"
                   "    POP DX\n"
                   "    POP AX\n"
                   "    POPF\n");
    } else if (spec->adc_mode == 2 && !plan->adc_timeout_ticks) {
        task_write(main,
                   "    PUSHF\n"
                   "    CMP C_ADC_BUSY,0\n"
                   "    JE C_ADC_IRQ_POLL_END\n"
                   "    DEC C_ADC_POLLS\n"
                   "    JNZ C_ADC_IRQ_POLL_END\n"
                   "    CALL C_ADC_EXPIRE\n"
                   "C_ADC_IRQ_POLL_END:\n"
                   "    POPF\n");
    }
    task_write(main, "    RET\n");
    if (spec->adc_mode != 0) {
        task_write(main, "C_ADC_EXPIRE:\n");
        combo_adc_band_emit_break(&plan->adc_bands, "C_ADC_EXPIRE_BAND_END", main);
        if (plan->adc_batch_sessions) task_write(main, "    MOV C_ADC_BATCH_INFLIGHT,0\n");
        if (plan->adc_guard && !plan->adc_timeout_ticks)
            combo_adc_time_emit_abandon(main);
        task_write(main,
                   "    MOV C_ADC_BUSY,0\n"
                   "    MOV C_ADC_TIMEOUT,1\n"
                   "    MOV C_ADC_TIMEOUT_EVENT,1\n"
                   "    RET\n");
    }
}

static void adc_helpers(const ComboSpec *spec, const ComboPlan *plan, TaskWriter *main)
{
    adc_begin(spec, plan, main);
    if (uses_action(spec, CA_ADC_CANCEL)) adc_cancel(spec, plan, main);
    adc_poll(spec, plan, main);
    task_write(main, "C_ADC_CLOCK:\n");
    if (spec->adc_mode == 0)
        task_write(main,
                   "    PUSHF\n"
                   "    PUSH AX\n"
                   "    CMP C_ADC_BUSY,0\n"
                   "    JE C_ADC_CLOCK_END\n"
                   "    DEC C_ADC_LEFT\n"
                   "    JNZ C_ADC_CLOCK_END\n"
                   "    CALL C_ADC_FINISH\n"
                   "C_ADC_CLOCK_END:\n"
                   "    POP AX\n"
                   "    POPF\n");
    task_write(main, "    RET\nC_ADC_IRQ:\n");
    if (spec->adc_mode == 2) {
        task_write(main,
                   "    PUSHF\n"
                   "    PUSH AX\n");
        if (plan->adc_guard) combo_adc_time_emit_irq_guard(main, "C_ADC_IRQ_END");
        task_write(main,
                   "    CMP C_ADC_BUSY,0\n"
                   "    JE C_ADC_IRQ_END\n"
                   "    CALL C_ADC_FINISH\n"
                   "C_ADC_IRQ_END:\n"
                   "    POP AX\n"
                   "    POPF\n");
    }
    task_write(main,
               "    RET\n"
               "C_ADC_FINISH:\n"
               "    CALL ADC_READ\n"
               "    MOV C_ADC_VALUE,AL\n"
               "    MOV C_ADC_VALID,1\n"
               "    MOV C_ADC_BUSY,0\n"
               "    MOV C_ADC_TIMEOUT,0\n"
               "    MOV C_ADC_DONE,1\n");
    if (plan->adc_bands.count) task_write(main, "    CALL C_ADC_BAND_CAPTURE\n");
    if (plan->adc_batch_sessions) task_write(main, "    CALL C_ADC_BATCH_CAPTURE_FRESH\n");
    else if (plan->adc_batch) combo_adc_batch_emit_capture(main);
    if (plan->adc_timeout_ticks) combo_adc_time_emit_stop(main);
    task_write(main, "    RET\n");
    if (plan->adc_bands.count) combo_adc_band_helpers(&plan->adc_bands, main);
}

static void dac_helpers(TaskWriter *main)
{
    task_write(main,
               "\nC_DAC_FROM_ADC:\n"
               "    PUSHF\n"
               "    PUSH AX\n"
               "    CMP C_ADC_VALID,0\n"
               "    JE C_DAC_ADC_END\n"
               "    MOV AL,C_ADC_VALUE\n"
               "    CALL DAC_WRITE\n"
               "C_DAC_ADC_END:\n"
               "    POP AX\n"
               "    POPF\n"
               "    RET\n");
}

static void dac_next(TaskWriter *main)
{
    int i;
    task_write(main, "\nC_DAC_NEXT:\n");
    for (i = 0; i < 3; i++)
        task_write(main,
                   "    CMP C_DAC_WAVE,%d\n"
                   "    JNE C_DAC_WAVE_NEXT_%d\n"
                   "    JMP %s\n"
                   "C_DAC_WAVE_NEXT_%d:\n",
                   i, i, wave_step[i], i);
    task_write(main, "    JMP %s\n", wave_step[3]);
}

static void sram_verify_helpers(const ComboPlan *plan, TaskWriter *main)
{
    task_write(main,
               "\nC_SRAM_BEGIN:\n"
               "    PUSHF\n"
               "    CMP C_SRAM_PHASE,0\n"
               "    JNE C_SRAM_BEGIN_END\n"
               "    MOV C_SRAM_PATTERN,AL\n"
               "    MOV C_SRAM_RESULT,0\n"
               "    MOV C_SRAM_DONE,0\n"
               "    MOV C_SRAM_FAIL,0FFFFH\n"
               "    MOV C_SRAM_EXPECT,0\n"
               "    MOV C_SRAM_ACTUAL,0\n"
               "    MOV C_SRAM_INDEX,0\n"
               "    MOV C_SRAM_PHASE,1\n");
    if (plan->log_adc)
        task_write(main, "    MOV C_SRAM_LOG_INDEX,0\n");
    task_write(main,
               "C_SRAM_BEGIN_END:\n"
               "    POPF\n"
               "    RET\n"
               "C_SRAM_POLL_STEP:\n"
               "    PUSHF\n"
               "    PUSH AX\n"
               "    PUSH BX\n"
               "    PUSH DX\n"
               "    PUSH SI\n"
               "    CMP C_SRAM_PHASE,0\n"
               "    JNE C_SRAM_RUNNING\n");
    if (plan->log_adc)
        task_write(main, "    CALL C_SRAM_FLUSH_LOG\n");
    task_write(main,
               "    JMP C_SRAM_POLL_END\n"
               "C_SRAM_RUNNING:\n"
               "    MOV BX,C_SRAM_INDEX\n"
               "    MOV SI,BX\n"
               "    SHL SI,1\n"
               "    ADD SI,C_SRAM_BASE\n"
               "    CALL C_SRAM_WANTED\n"
               "    CMP C_SRAM_PHASE,1\n"
               "    JNE C_SRAM_READ_ONE\n"
               "    CALL SRAM_WRITE_WORD\n"
               "    INC C_SRAM_INDEX\n"
               "    CMP C_SRAM_INDEX,C_SRAM_WORDS\n"
               "    JB C_SRAM_POLL_END\n"
               "    MOV C_SRAM_INDEX,0\n"
               "    MOV C_SRAM_PHASE,2\n"
               "    JMP C_SRAM_POLL_END\n"
               "C_SRAM_READ_ONE:\n"
               "    MOV DX,AX\n"
               "    CALL SRAM_READ_WORD\n"
               "    CMP AX,DX\n"
               "    JNE C_SRAM_MISMATCH\n"
               "    INC C_SRAM_INDEX\n"
               "    CMP C_SRAM_INDEX,C_SRAM_WORDS\n"
               "    JB C_SRAM_POLL_END\n"
               "    MOV C_SRAM_RESULT,1\n"
               "    JMP C_SRAM_FINISH\n"
               "C_SRAM_MISMATCH:\n"
               "    MOV C_SRAM_RESULT,2\n"
               "    MOV C_SRAM_FAIL,SI\n"
               "    MOV C_SRAM_EXPECT,DX\n"
               "    MOV C_SRAM_ACTUAL,AX\n"
               "C_SRAM_FINISH:\n"
               "    MOV C_SRAM_PHASE,0\n"
               "    MOV C_SRAM_DONE,1\n"
               "C_SRAM_POLL_END:\n"
               "    POP SI\n"
               "    POP DX\n"
               "    POP BX\n"
               "    POP AX\n"
               "    POPF\n"
               "    RET\n"
               "C_SRAM_WANTED:\n"
               "    MOV AX,BX\n"
               "    CMP C_SRAM_PATTERN,0\n"
               "    JE C_SRAM_WANTED_END\n"
               "    MOV AX,0FFFFH\n"
               "    CMP C_SRAM_PATTERN,1\n"
               "    JNE C_SRAM_WANTED_END\n"
               "    MOV AX,55AAH\n"
               "    TEST BX,1\n"
               "    JZ C_SRAM_WANTED_END\n"
               "    MOV AX,0AA55H\n"
               "C_SRAM_WANTED_END:\n"
               "    RET\n");
}

static void sram_log_helpers(const ComboPlan *plan, TaskWriter *main)
{
    task_write(main,
               "\nC_SRAM_LOG_ADC:\n"
               "    PUSHF\n"
               "    PUSH AX\n"
               "    CMP C_ADC_VALID,0\n"
               "    JE C_SRAM_LOG_END\n");
    if (plan->verify_words)
        task_write(main,
                   "    CMP C_SRAM_PHASE,0\n"
                   "    JE C_SRAM_LOG_READY\n"
                   "    MOV AL,C_ADC_VALUE\n"
                   "    MOV C_SRAM_LOG_VALUE,AL\n"
                   "    MOV C_SRAM_LOG_PENDING,1\n"
                   "    JMP C_SRAM_LOG_END\n"
                   "C_SRAM_LOG_READY:\n"
                   "    CALL C_SRAM_FLUSH_LOG\n");
    task_write(main,
               "    MOV AL,C_ADC_VALUE\n"
               "    CALL C_SRAM_LOG_WORD\n"
               "C_SRAM_LOG_END:\n"
               "    POP AX\n"
               "    POPF\n"
               "    RET\n");
    if (plan->verify_words)
        task_write(main,
                   "C_SRAM_FLUSH_LOG:\n"
                   "    CMP C_SRAM_LOG_PENDING,0\n"
                   "    JE C_SRAM_FLUSH_END\n"
                   "    MOV C_SRAM_LOG_PENDING,0\n"
                   "    MOV AL,C_SRAM_LOG_VALUE\n"
                   "    CALL C_SRAM_LOG_WORD\n"
                   "C_SRAM_FLUSH_END:\n"
                   "    RET\n");
    task_write(main,
               "C_SRAM_LOG_WORD:\n"
               "    PUSH SI\n"
               "    MOV SI,C_SRAM_LOG_INDEX\n"
               "    SHL SI,1\n"
               "    ADD SI,C_SRAM_BASE\n"
               "    XOR AH,AH\n"
               "    CALL SRAM_WRITE_WORD\n"
               "    INC C_SRAM_LOG_INDEX\n"
               "    CMP C_SRAM_LOG_INDEX,C_SRAM_WORDS\n"
               "    JB C_SRAM_LOG_KEEP\n"
               "    MOV C_SRAM_LOG_INDEX,0\n"
               "C_SRAM_LOG_KEEP:\n"
               "    POP SI\n"
               "    RET\n");
}

static void sram_indexed(const ComboPlan *plan, TaskWriter *main, int reading)
{
    const char *operation = reading ? "LOAD" : "STORE";
    task_write(main,
               "\nC_SRAM_%s_AT:\n"
               "    PUSHF\n"
               "    CMP C_SRAM_PHASE,0\n"
               "    JNE C_SRAM_%s_AT_END\n"
               "    PUSH AX\n", operation, operation);
    /* A deferred sample predates this read or write. Commit it first. */
    if (plan->log_adc && plan->verify_words)
        task_write(main, "    CALL C_SRAM_FLUSH_LOG\n");
    if (reading)
        task_write(main, "    CALL SRAM_READ_WORD\n    MOV C_VALUE,AX\n");
    else
        task_write(main, "    MOV AX,C_VALUE\n    CALL SRAM_WRITE_WORD\n");
    task_write(main,
               "    POP AX\n"
               "C_SRAM_%s_AT_END:\n"
               "    POPF\n"
               "    RET\n", operation);
}

void combo_device_helpers(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *code)
{
    ComboSramCapture access;
    ComboSramGroupRead read;
    int i;
    if (plan->ext_clock) combo_ext_helpers(&code->main);
    if (plan->adc) adc_helpers(spec, plan, &code->main);
    if (plan->adc_batch) combo_adc_batch_helpers(&code->main);
    if (plan->adc_batch_sessions) combo_adc_batch_binding_helpers(&code->main);
    if (plan->adc_timeout_ticks) combo_adc_time_helpers(spec->adc_mode, plan->wire.pit_irq, &code->main);
    else if (plan->adc_guard) combo_adc_time_guard_helpers(spec->adc_mode, &code->main);
    if (plan->dac_table) combo_dac_play_emit_helpers(&code->main);
    if (uses_action(spec, CA_DAC_ADC)) dac_helpers(&code->main);
    if (uses_action(spec, CA_DAC_NEXT)) dac_next(&code->main);
    if (plan->verify_words) sram_verify_helpers(plan, &code->main);
    if (plan->log_adc) sram_log_helpers(plan, &code->main);
    if (uses_action(spec, CA_SRAM_LOAD_VALUE)) sram_indexed(plan, &code->main, 1);
    if (uses_action(spec, CA_SRAM_STORE_VALUE)) sram_indexed(plan, &code->main, 0);
    combo_sram_record_helpers(&plan->records, &code->main);
    combo_sram_sparse_helpers(&plan->records, &plan->sram_sparse, &code->main);
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->action == CA_SRAM_CAPTURE_FIELDS &&
            !combo_sram_capture_access(&plan->records, row->arg, row->extra, &access))
            combo_sram_capture_helper(&plan->records, &plan->sram_sparse, &access, (unsigned)i + 1u, &code->main);
        else if (row->action == CA_SRAM_READ_FIELDS &&
                 !combo_sram_group_read_access(&plan->records, row->arg, row->extra, &read))
            combo_sram_group_read_helper(&plan->records, &read, (unsigned)i + 1u, &code->main);
    }
}
