#include "combo.h"
#include "combocompare.h"
#include "comboadcbatch.h"
#include "comboadctime.h"
#include "comboclocks.h"
#include "combodelays.h"
#include "combodacplay.h"
#include "comboexternal.h"
#include "combogestureasm.h"
#include "comboperiodicasm.h"
#include "comboruntimestate.h"
#include "combovars.h"

#include <stdio.h>

#define HAS_EVENT(bits, event) ((bits) & (1u << (event)))

static int device_action(int action)
{
    switch (action) {
    case CA_ADC_START:
    case CA_ADC_CANCEL:
    case CA_ADC_BAND_SESSION:
    case CA_ADC_BAND_MEAN:
    case CA_DAC_STEP:
    case CA_DAC_ADC:
    case CA_DAC_SET:
    case CA_DAC_SELECT:
    case CA_DAC_NEXT:
    case CA_SRAM_VERIFY:
    case CA_SRAM_LOG_ADC:
    case CA_SRAM_LOAD_VALUE:
    case CA_SRAM_STORE_VALUE:
    case CA_SRAM_RECORD_DEFINE:
    case CA_SRAM_RECORD_LOAD:
    case CA_SRAM_RECORD_STORE:
    case CA_SRAM_RECORD_APPEND:
    case CA_SRAM_RECORD_NEXT:
    case CA_SRAM_RECORD_REWIND:
    case CA_SRAM_RECORD_LOAD_VAR:
    case CA_SRAM_RECORD_STORE_VAR:
    case CA_SRAM_RECORD_NEXT_VALID:
    case CA_SRAM_RECORD_VALID_COUNT:
    case CA_SRAM_RECORD_CLEAR_VALID:
    case CA_SRAM_CAPTURE_FIELDS:
    case CA_SRAM_READ_FIELDS:
    case CA_EXT_ARM:
    case CA_DAC_TABLE_START:
    case CA_DAC_TABLE_START_REVERSE:
    case CA_DAC_TABLE_PAUSE:
    case CA_DAC_TABLE_STEP:
    case CA_DAC_TABLE_STOP:
    case CA_ADC_BATCH_START:
    case CA_ADC_BATCH_CANCEL:
    case CA_ADC_BATCH_STORE:
        return 1;
    }
    return 0;
}

static int timed_events(unsigned events, const ComboPlan *p)
{
    return HAS_EVENT(events, CE_PERIOD) || HAS_EVENT(events, CE_RUN_PERIOD) ||
        p->clocks || p->delays || p->adc_timeout_ticks;
}

static unsigned period_ticks(const ComboRule *rule, const ComboPlan *plan)
{
    return (unsigned)rule->event_arg / plan->tick_ms;
}

static void add_byte(TaskWriter *code, const char *name, int initial)
{
    task_write(code, "%s DB %u\n", name, (unsigned)initial);
}

static void reset_word(ComboAsm *a, const char *name, unsigned initial)
{
    task_write(&a->data, "%s DW %u\n", name, initial);
    task_write(&a->init, "    MOV %s,%u\n", name, initial);
}

static void write_state(const ComboSpec *spec, const ComboPlan *p, ComboAsm *a, unsigned events)
{
    int i;

    if (p->tick_ms || HAS_EVENT(events, CE_BOOT)) {
        add_byte(&a->data, "C_BOOT_FLAG", 1);
        task_write(&a->init, "    MOV C_BOOT_FLAG,1\n");
    }
    if (p->tick_ms) {
        add_byte(&a->data, "C_PIT_FIRST", 1);
        task_write(&a->init, "    MOV C_PIT_FIRST,1\n");
    }
    if (timed_events(events, p)) reset_word(a, "C_PITQ", 0);
    if (HAS_EVENT(events, CE_RUN_PERIOD)) {
        reset_word(a, "C_RUN_EPOCH", 0);
        reset_word(a, "C_RUN_PHASE", 0);
        reset_word(a, "C_RUN_SKIP", 0);
    }
    if (p->wire.kk1_irq) reset_word(a, "C_KK1Q", 0);
    if (p->wire.kk2_irq) reset_word(a, "C_KK2Q", 0);
    if (p->switches) {
        add_byte(&a->data, "C_SW", 0);
        task_write(&a->init, "    MOV C_SW,0\n");
    }
    if (HAS_EVENT(events, CE_SWITCH_CHANGED)) {
        add_byte(&a->data, "C_SW_SEEN", 0);
        add_byte(&a->data, "C_SW_DIFF", 0);
        task_write(&a->init, "    MOV C_SW_SEEN,0\n    MOV C_SW_DIFF,0\n");
    }
    if (HAS_EVENT(events, CE_VALUE_CHANGED)) reset_word(a, "C_VALUE_PREV", 0);
    if (p->key) {
        add_byte(&a->data, "C_KEY", 255);
        task_write(&a->init, "    MOV C_KEY,0FFH\n");
    }
    for (i = 0; i < spec->rows; i++) {
        if (spec->rule[i].event == CE_PERIOD || spec->rule[i].event == CE_RUN_PERIOD) {
            unsigned count = period_ticks(&spec->rule[i], p);
            task_write(&a->data, "C_PERIOD_%d DW %u\n", i + 1, count);
            task_write(&a->init, "    MOV C_PERIOD_%d,%u\n", i + 1, count);
        }
    }
}

/* The longest inline action writes six display digits. The guard and that
 * action still fit within an 8086 short conditional jump.
 */
static void skip_when(TaskWriter *w, const char *jump, const char *target)
{
    task_write(w, "    %s %s\n", jump, target);
}

static void runtime_condition(TaskWriter *w, const ComboPlan *plan, int kind, int argument, const char *fail)
{
    unsigned number, state;
    int negate, zero_is_true;
    if (!combo_runtime_state_unpack(kind, argument, &number, &state, &negate)) {
        w->ok = 0;
        return;
    }
    if (kind == CC_PERIODIC_STATE) {
        zero_is_true = state != COMBO_RUNTIME_PERIOD_PHASE;
        if (zero_is_true) task_write(w, "    CMP C_PR%u_STATE,%u\n", number, state);
        else task_write(w, "    CMP C_PR%u_PHASE,0\n", number);
    } else {
        zero_is_true = state == COMBO_RUNTIME_DELAY_IDLE;
        if (state == COMBO_RUNTIME_DELAY_PHASE) task_write(w, "    CMP C_DELAY%u_PHASE,0\n", number);
        else if (plan->delay_full & (1u << (number - 1u)))
            task_write(w, "    MOV AX,C_DELAY%u_LEFT\n    OR AX,C_DELAY%u_HI\n", number, number);
        else task_write(w, "    CMP C_DELAY%u_LEFT,0\n", number);
    }
    task_write(w, "    %s %s\n", zero_is_true != negate ? "JNZ" : "JZ", fail);
}

static void condition(TaskWriter *w, const ComboPlan *plan, int kind, int argument, const char *fail)
{
    const char *local = NULL;
    const char *jump = NULL;
    char operand[32];
    unsigned rhs = (unsigned)argument;
    switch (kind) {
    case CC_ALWAYS:
        return;
    case CC_RUNNING:
        local = "C_TSTATE"; rhs = 1; jump = "JNE"; break;
    case CC_PAUSED:
        local = "C_TSTATE"; rhs = 2; jump = "JNE"; break;
    case CC_TIMER_IDLE:
        local = "C_TSTATE"; rhs = 0; jump = "JNE"; break;
    case CC_TIMER_DONE:
        local = "C_TSTATE"; rhs = 3; jump = "JNE"; break;
    case CC_ADC_GE:
    case CC_ADC_LT:
        task_write(w, "    CMP C_ADC_VALID,0\n    JE %s\n", fail);
        local = "C_ADC_VALUE"; jump = kind == CC_ADC_GE ? "JB" : "JAE"; break;
    case CC_ADC_VALID:
        local = "C_ADC_VALID"; rhs = 0; jump = "JE"; break;
    case CC_ADC_BUSY:
        local = "C_ADC_BUSY"; rhs = 0; jump = "JE"; break;
    case CC_ADC_FAILED:
        local = "C_ADC_TIMEOUT"; rhs = 0; jump = "JE"; break;
    case CC_ADC_BATCH_ACTIVE:
        local = "C_ADC_BATCH_TARGET"; rhs = 0; jump = "JE"; break;
    case CC_COMPARE_OPERANDS:
        combo_compare_emit(w, argument, fail);
        return;
    case CC_PERIODIC_STATE: case CC_DELAY_STATE:
        runtime_condition(w, plan, kind, argument, fail);
        return;
    case CC_TIME_GE:
        local = "C_TVAL"; jump = "JB"; break;
    case CC_TIME_LE:
        local = "C_TVAL"; jump = "JA"; break;
    case CC_TIME_LEFT_LE:
    case CC_TIME_LEFT_GE:
        task_write(w, "    CALL C_TIMER_DISTANCE\n");
        local = "AX"; jump = kind == CC_TIME_LEFT_LE ? "JA" : "JB"; break;
    case CC_VALUE_GE:
        local = "C_VALUE"; jump = "JB"; break;
    case CC_VALUE_LT:
        local = "C_VALUE"; jump = "JAE"; break;
    case CC_VALUE_EQ:
        local = "C_VALUE"; jump = "JNE"; break;
    case CC_VALUE_NE:
        local = "C_VALUE"; jump = "JE"; break;
    case CC_FLAG_SET:
        local = "C_FLAG"; rhs = 0; jump = "JE"; break;
    case CC_FLAG_CLEAR:
        local = "C_FLAG"; rhs = 0; jump = "JNE"; break;
    case CC_SW_MASK:
    case CC_SW_CLEAR:
    case CC_LED_MASK:
        task_write(w, "    MOV AL,%s\n    AND AL,%u\n",
                   kind == CC_LED_MASK ? "C_LED" : "C_SW", rhs);
        if (kind == CC_SW_CLEAR) rhs = 0;
        local = "AL"; jump = "JNE"; break;
    case CC_KEY_IS:
        local = "C_KEY"; jump = "JNE"; break;
    case CC_DISPLAY_FROZEN:
        local = "C_FROZEN"; rhs = 0; jump = "JE"; break;
    case CC_SRAM_OK:
        local = "C_SRAM_RESULT"; rhs = 1; jump = "JNE"; break;
    case CC_SRAM_BAD:
        local = "C_SRAM_RESULT"; rhs = 2; jump = "JNE"; break;
    case CC_SRAM_BUSY:
        local = "C_SRAM_PHASE"; rhs = 0; jump = "JE"; break;
    case CC_DAC_WAVE:
        local = "C_DAC_WAVE"; jump = "JNE"; break;
    case CC_VAR_EQ: case CC_VAR_NE: case CC_VAR_GE: case CC_VAR_LT:
        sprintf(operand, "C_VAR_%u", rhs >> 16);
        rhs &= 65535u;
        local = operand;
        jump = kind == CC_VAR_EQ ? "JNE" : kind == CC_VAR_NE ? "JE" :
            kind == CC_VAR_GE ? "JB" : "JAE";
        break;
    case CC_CLOCK_RUNNING: case CC_CLOCK_PAUSED: case CC_CLOCK_DONE:
        sprintf(operand, "C_T%u_STATE", rhs);
        local = operand;
        rhs = kind == CC_CLOCK_RUNNING ? 1u : kind == CC_CLOCK_PAUSED ? 2u : 3u;
        jump = "JNE";
        break;
    }
    if (!local) return;
    task_write(w, "    CMP %s,%u\n    %s %s\n", local, rhs, jump, fail);
}

static void write_conditions(TaskWriter *w, const ComboPlan *plan, const ComboRule *r, int row, const char *fail)
{
    char second[32], third[32], pass[32];
    if (r->logic >= CL_AND3) {
        sprintf(second, "C_GUARD_B_%d", row);
        sprintf(third, "C_GUARD_C_%d", row);
        sprintf(pass, "C_GUARD_OK_%d", row);
        switch (r->logic) {
        case CL_AND3:
            condition(w, plan, r->condition, r->condition_arg, fail);
            condition(w, plan, r->condition2, r->condition_arg2, fail);
            break;
        case CL_OR3:
            condition(w, plan, r->condition, r->condition_arg, second);
            task_write(w, "    JMP SHORT %s\n%s:\n", pass, second);
            condition(w, plan, r->condition2, r->condition_arg2, third);
            task_write(w, "    JMP SHORT %s\n%s:\n", pass, third);
            break;
        case CL_A_AND_GROUP:
            condition(w, plan, r->condition, r->condition_arg, fail);
            condition(w, plan, r->condition2, r->condition_arg2, third);
            task_write(w, "    JMP SHORT %s\n%s:\n", pass, third);
            break;
        case CL_A_OR_GROUP:
            condition(w, plan, r->condition, r->condition_arg, second);
            task_write(w, "    JMP SHORT %s\n%s:\n", pass, second);
            condition(w, plan, r->condition2, r->condition_arg2, fail);
            break;
        case CL_GROUP_AND_C:
            condition(w, plan, r->condition, r->condition_arg, second);
            task_write(w, "    JMP SHORT %s\n%s:\n", third, second);
            condition(w, plan, r->condition2, r->condition_arg2, fail);
            task_write(w, "%s:\n", third);
            break;
        case CL_GROUP_OR_C:
            condition(w, plan, r->condition, r->condition_arg, third);
            condition(w, plan, r->condition2, r->condition_arg2, third);
            task_write(w, "    JMP SHORT %s\n%s:\n", pass, third);
            break;
        }
        condition(w, plan, r->condition3, r->condition_arg3, fail);
        task_write(w, "%s:\n", pass);
        return;
    }
    if (r->logic == CL_OR) {
        sprintf(second, "C_TEST_ALT_%d", row);
        condition(w, plan, r->condition, r->condition_arg, second);
        task_write(w, "    JMP SHORT C_BODY_%d\n%s:\n", row, second);
        condition(w, plan, r->condition2, r->condition_arg2, fail);
        task_write(w, "C_BODY_%d:\n", row);
    } else {
        condition(w, plan, r->condition, r->condition_arg, fail);
        if (r->logic == CL_AND) condition(w, plan, r->condition2, r->condition_arg2, fail);
    }
}

static void write_rule_action(const ComboRule *r, int index, int event, const ComboPlan *p, ComboAsm *a,
                              int dac_timed, int dac_resume_period)
{
    TaskWriter *w = &a->main;
    if (r->action == CA_DAC_TABLE_STEP && (event == CE_PERIOD || event == CE_RUN_PERIOD))
        task_write(w, "    CALL C_DAC_TIMED_STEP\n");
    else if (device_action(r->action)) combo_device_action(r, index, p, a);
    else combo_action(r, index, p, a);
    if (dac_timed && (r->action == CA_DAC_TABLE_START || r->action == CA_DAC_TABLE_START_REVERSE))
        task_write(w, "    CALL C_DAC_CLOCK_ARM\n");
    if (dac_resume_period && r->action == CA_DAC_TABLE_PAUSE)
        task_write(w, "    JNC C_DAC_PAUSE_END_%d\n"
                      "    CALL C_DAC_CLOCK_RESUME\n"
                      "C_DAC_PAUSE_END_%d:\n", index + 1, index + 1);
}

static void write_ordered_branches(const ComboSpec *spec, const ComboPlan *p, ComboAsm *a,
                                   int event, int leader, int end, int dac_timed, int dac_resume_period)
{
    TaskWriter *w = &a->main;
    int arm, next, i, row;
    char fail[32];
    for (arm = leader; arm < end; arm = next) {
        const ComboRule *r = &spec->rule[arm];
        row = arm + 1;
        next = combo_branch_end(spec, arm);
        if (arm != leader) task_write(w, "C_RULE_%d:\n", row);
        if (r->event != CE_ELSE) {
            sprintf(fail, "C_BRANCH_FAIL_%d", row);
            write_conditions(w, p, r, row, fail);
            task_write(w, "    JMP SHORT C_BRANCH_BODY_%d\n", row);
            if (arm == leader)
                task_write(w, "C_GROUP_SKIP_%d:\n    JMP C_SKIP_%d\n", row, row);
            /* Keep conditional jumps local even when the branch has many actions. */
            task_write(w, "%s:\n", fail);
            if (next < end) task_write(w, "    JMP C_RULE_%d\n", next + 1);
            else task_write(w, "    JMP C_SKIP_%d\n", leader + 1);
            task_write(w, "C_BRANCH_BODY_%d:\n", row);
        }
        for (i = arm; i < next; ++i) {
            if (i != arm) task_write(w, "C_RULE_%d:\n", i + 1);
            write_rule_action(&spec->rule[i], i, event, p, a, dac_timed, dac_resume_period);
        }
        if (next < end) task_write(w, "    JMP C_SKIP_%d\n", leader + 1);
    }
}

static void write_rules(const ComboSpec *spec, const ComboPlan *p, ComboAsm *a,
                        unsigned events, int dac_timed, int dac_resume_period)
{
    int event, i, end, otherwise, j, row, local_failure;
    char fail[40], else_fail[40];
    const ComboRule *r;
    TaskWriter *w = &a->main;
    for (event = 0; event < CE_COUNT; event++) {
        if (!HAS_EVENT(events, event)) continue;
        task_write(w, "\nC_EVENT_%d:\n", event);
        for (i = 0; i < spec->rows; i++) {
            r = &spec->rule[i];
            if (r->event != event) continue;
            row = i + 1;
            end = combo_group_end(spec, i, &otherwise);
            local_failure = end != i + 1 || r->logic >= CL_AND3 || r->condition == CC_COMPARE_OPERANDS ||
                combo_is_runtime_state(r->condition) || (r->logic != CL_SINGLE &&
                (r->condition2 == CC_COMPARE_OPERANDS || combo_is_runtime_state(r->condition2)));
            sprintf(fail, local_failure ? "C_GROUP_SKIP_%d" : "C_SKIP_%d", row);
            task_write(w, "C_RULE_%d:\n", row);
            if (event == CE_KEY || combo_gesture_event_kind(event)) {
                task_write(w, "    CMP C_KEY,%u\n", (unsigned)r->event_arg & (COMBO_GESTURE_KEYS - 1u));
                skip_when(w, "JNE", fail);
            } else if (event == CE_PERIOD || event == CE_RUN_PERIOD) {
                if (row == dac_resume_period) {
                    task_write(w, "    CMP C_DAC_DWELL_STATE,0\n");
                    skip_when(w, "JNE", fail);
                }
                task_write(w, "    DEC C_PERIOD_%d\n", row);
                skip_when(w, "JNZ", fail);
                task_write(w, "    MOV C_PERIOD_%d,%u\n", row, period_ticks(r, p));
            } else if (event == CE_SWITCH_CHANGED) {
                task_write(w, "    TEST C_SW_DIFF,%u\n", (unsigned)r->event_arg);
                skip_when(w, "JZ", fail);
            } else if (event == CE_PERIODIC_SLOT) {
                task_write(w, "    CMP C_PR_EVENT,%u\n", (unsigned)r->event_arg);
                skip_when(w, "JNE", fail);
            } else if (event == CE_ADC_BAND) {
                task_write(w, "    TEST %s,%u\n",
                           (p->adc_bands.managed || p->adc_bands.mean) ?
                               "C_ADC_BAND_CURRENT" : "C_ADC_BAND_PENDING",
                           combo_adc_band_mask(&p->adc_bands, r->event_arg));
                skip_when(w, "JZ", fail);
            } else if (event == CE_VAR_CHANGED || event == CE_CLOCK_DONE || event == CE_DELAY_DONE) {
                const char *slot = event == CE_VAR_CHANGED ? "C_VAR_EVENT" :
                    event == CE_CLOCK_DONE ? "C_CLOCK_EVENT" : "C_DELAY_EVENT";
                task_write(w, "    CMP %s,%u\n", slot, (unsigned)r->event_arg);
                skip_when(w, "JNE", fail);
            }
            if (combo_group_has_else_if(spec, i)) {
                write_ordered_branches(spec, p, a, event, i, end, dac_timed, dac_resume_period);
                task_write(w, "C_SKIP_%d:\n", row);
                i = end - 1;
                continue;
            }
            if (otherwise >= 0) sprintf(else_fail, "C_GROUP_ELSE_%d", row);
            write_conditions(w, p, r, row, otherwise >= 0 ? else_fail : fail);
            if (local_failure) {
                task_write(w, "    JMP SHORT C_GROUP_BODY_%d\n%s:\n"
                              "    JMP C_SKIP_%d\n", row, fail, row);
                if (otherwise >= 0)
                    task_write(w, "%s:\n    JMP C_RULE_%d\n", else_fail, otherwise + 1);
                task_write(w, "C_GROUP_BODY_%d:\n", row);
            }
            for (j = i; j < end; j++) {
                if (j == otherwise) task_write(w, "    JMP C_SKIP_%d\n", row);
                if (j != i) task_write(w, "C_RULE_%d:\n", j + 1);
                write_rule_action(&spec->rule[j], j, event, p, a, dac_timed, dac_resume_period);
            }
            task_write(w, "C_SKIP_%d:\n", row);
            i = end - 1;
        }
        task_write(w, "    RET\n");
    }
}

static void write_boot(TaskWriter *w, const ComboPlan *p, unsigned events)
{
    if (!p->tick_ms && !HAS_EVENT(events, CE_BOOT)) return;
    task_write(w,
        "    CMP C_BOOT_FLAG,0\n"
        "    JE C_INPUTS\n"
        "    MOV C_BOOT_FLAG,0\n");
    if (p->tick_ms)
        task_write(w,
            "    MOV AX,0%04XH\n"
            "    CALL PIT_MODE0         ; 等首个完整节拍，滤除旧中断\n",
            p->reload & 0xFFFFu);
    if (HAS_EVENT(events, CE_BOOT)) {
        if (p->switches) task_write(w, "    CALL PPI_READ_PA\n    MOV C_SW,AL\n");
        task_write(w, "    CALL C_EVENT_%d\n", CE_BOOT);
    }
}

static void queue_add(TaskWriter *w, const char *queue, const char *end)
{
    task_write(w,
        "    XOR AH,AH\n"
        "    ADD %s,AX\n"
        "    JNC %s\n"
        "    MOV %s,0FFFFH\n",
        queue, end, queue);
}

static void write_pit_collection(TaskWriter *w, const ComboSpec *spec, const ComboPlan *p, unsigned events)
{
    if (!p->wire.pit_irq) return;
    if (p->ext_clock) {
        combo_ext_collect(p->wire.pit_irq, w);
        return;
    }
    task_write(w,
        "    CALL PIC_TAKE%d\n"
        "    OR AL,AL\n"
        "    JZ C_PIT_COLLECTED\n"
        "    CMP C_PIT_FIRST,0\n"
        "    JE C_PIT_ADD\n"
        "    CALL PIT_OUT0\n"
        "    TEST AL,80H\n"
        "    JZ C_PIT_COLLECTED\n"
        "    MOV C_PIT_FIRST,0\n"
        "    MOV AX,0%04XH\n"
        "    CALL PIT_MODE3\n"
        "    MOV AL,1\n"
        "C_PIT_ADD:\n",
        p->wire.pit_irq, p->reload & 0xFFFFu);
    combo_delay_emit_collect(p->delay_full, w);
    if (p->gestures) combo_gesture_emit_collect(w);
    combo_periodic_emit_collect(p->periodic, w);
    if (p->adc && spec->adc_mode == 0)
        task_write(w, "    PUSH AX\n    CALL C_ADC_CLOCK\n    POP AX\n");
    if (timed_events(events, p)) queue_add(w, "C_PITQ", "C_PIT_COLLECTED");
    task_write(w, "C_PIT_COLLECTED:\n");
}

static void write_external_collection(TaskWriter *w, const ComboPlan *p)
{
    if (p->wire.adc_irq) {
        task_write(w,
            "    CALL PIC_TAKE%d\n"
            "    OR AL,AL\n"
            "    JZ C_EOC_COLLECTED\n"
            "    CALL C_ADC_IRQ\n"
            "C_EOC_COLLECTED:\n", p->wire.adc_irq);
    }
    if (p->wire.kk1_irq) {
        task_write(w, "    CALL PIC_TAKE%d\n", p->wire.kk1_irq);
        queue_add(w, "C_KK1Q", "C_KK1_COLLECTED");
        task_write(w, "C_KK1_COLLECTED:\n");
    }
    if (p->wire.kk2_irq) {
        task_write(w, "    CALL PIC_TAKE%d\n", p->wire.kk2_irq);
        queue_add(w, "C_KK2Q", "C_KK2_COLLECTED");
        task_write(w, "C_KK2_COLLECTED:\n");
    }
}

static void write_queue(TaskWriter *w, int event, const char *queue)
{
    task_write(w,
        "    CMP %s,0\n"
        "    JE C_QUEUE_DONE_%d\n"
        "    DEC %s\n"
        "    CALL C_EVENT_%d\n"
        "C_QUEUE_DONE_%d:\n", queue, event, queue, event, event);
}

static void write_done(TaskWriter *w, unsigned events, int event, const char *latch)
{
    if (!HAS_EVENT(events, event)) return;
    task_write(w,
        "    CMP %s,0\n"
        "    JE C_NOT_DONE_%d\n"
        "    MOV %s,0\n"
        "    CALL C_EVENT_%d\n"
        "C_NOT_DONE_%d:\n", latch, event, latch, event, event);
}

static void write_switches(TaskWriter *w, unsigned events)
{
    task_write(w, "    CALL PPI_READ_PA\n");
    if (!HAS_EVENT(events, CE_SWITCH_CHANGED)) {
        task_write(w, "    MOV C_SW,AL\n");
        return;
    }
    task_write(w,
        "    MOV AH,C_SW\n"
        "    MOV C_SW,AL\n"
        "    XOR AH,AL\n"
        "    MOV C_SW_DIFF,AH\n"
        "    CMP C_SW_SEEN,0\n"
        "    JNE C_SW_WATCH\n"
        "    MOV C_SW_SEEN,1\n"
        "    JMP SHORT C_SW_DONE\n"
        "C_SW_WATCH:\n"
        "    OR AH,AH\n"
        "    JZ C_SW_DONE\n"
        "    CALL C_EVENT_%d\n"
        "C_SW_DONE:\n", CE_SWITCH_CHANGED);
}

static void write_keys(TaskWriter *w, const ComboPlan *p, unsigned events)
{
    task_write(w, "    CALL %s\n", p->led ? "DT_LED_KEY" : "KEY_READ");
    if (p->gestures) combo_gesture_emit_observe(p->led, w);
    task_write(w,
        "    CMP AL,0FH\n"
        "    JA C_KEY_DONE\n"
        "    MOV C_KEY,AL\n");
    if (HAS_EVENT(events, CE_KEY)) task_write(w, "    CALL C_EVENT_%d\n", CE_KEY);
    if (HAS_EVENT(events, CE_KEY_ANY)) task_write(w, "    CALL C_EVENT_%d\n", CE_KEY_ANY);
    task_write(w, "C_KEY_DONE:\n");
}

/* Admit a tick to the relative clock only after seeing a stable epoch and
 * resume phase. The global clock still consumes every queued tick.
 */
static void write_timed_queue(TaskWriter *w, unsigned events, const ComboPlan *p, int dac_timed)
{
    if (!HAS_EVENT(events, CE_RUN_PERIOD)) {
        if (HAS_EVENT(events, CE_PERIOD)) write_queue(w, CE_PERIOD, "C_PITQ");
        return;
    }
    task_write(w, "    CMP C_PITQ,0\n    JE C_REL_NO_TICK\n");
    if (HAS_EVENT(events, CE_PERIOD)) {
        if (p->adc_timeout_ticks) combo_adc_time_emit_period_callback(1, w);
        if (dac_timed) task_write(w, "    MOV C_DAC_TICK_HEAD,1\n");
        task_write(w, "    CALL C_EVENT_%d\n", CE_PERIOD);
        if (dac_timed) task_write(w, "    MOV C_DAC_TICK_HEAD,0\n");
        if (p->adc_timeout_ticks) combo_adc_time_emit_period_callback(0, w);
    }
    task_write(w,
        "    CALL C_RUN_SYNC\n"
        "    DEC C_PITQ\n"
        "    CMP C_RUN_SKIP,0\n"
        "    JE C_REL_RUNNING\n"
        "    DEC C_RUN_SKIP\n"
        "    JMP SHORT C_REL_DONE\n"
        "C_REL_RUNNING:\n"
        "    CMP C_TSTATE,1\n"
        "    JNE C_REL_DONE\n"
        "    CALL C_EVENT_%d\n"
        "    JMP SHORT C_REL_DONE\n"
        "C_REL_NO_TICK:\n"
        "    CALL C_RUN_SYNC\n"
        "C_REL_DONE:\n", CE_RUN_PERIOD);
}

static void write_aux_queue(TaskWriter *w, const ComboPlan *p, unsigned events, int dac_timed)
{
    combo_clock_sync(p, w);
    combo_delay_sync(p->delays, w);
    task_write(w, "    CMP C_PITQ,0\n    JE C_AUX_NO_TICK\n    DEC C_PITQ\n");
    combo_clock_tick(p, w);
    combo_delay_tick(p->delays, w);
    if (p->adc_timeout_ticks) combo_adc_time_emit_tick(w);
    if (dac_timed) task_write(w, "    CALL C_DAC_CLOCK_TICK\n");
    task_write(w, "    INC C_PITQ\n");
    if (HAS_EVENT(events, CE_PERIOD) || HAS_EVENT(events, CE_RUN_PERIOD))
        write_timed_queue(w, events, p, dac_timed);
    else task_write(w, "    DEC C_PITQ\n");
    task_write(w, "    JMP SHORT C_AUX_QUEUE_DONE\nC_AUX_NO_TICK:\n");
    if (HAS_EVENT(events, CE_RUN_PERIOD)) task_write(w, "    CALL C_RUN_SYNC\n");
    task_write(w, "C_AUX_QUEUE_DONE:\n");
}

static void write_relative_sync(const ComboSpec *spec, const ComboPlan *p, TaskWriter *w)
{
    int i;
    task_write(w,
        "\nC_RUN_SYNC:\n"
        "    MOV AX,C_TIMER_EPOCH\n"
        "    CMP AX,C_RUN_EPOCH\n"
        "    JE C_RUN_CHECK_PHASE\n"
        "    MOV C_RUN_EPOCH,AX\n"
        "    CALL C_RUN_RESET_ROWS\n"
        "    MOV AX,C_PITQ\n"
        "    MOV C_RUN_SKIP,AX\n"
        "C_RUN_CHECK_PHASE:\n"
        "    MOV AX,C_TIMER_PHASE\n"
        "    CMP AX,C_RUN_PHASE\n"
        "    JE C_RUN_SYNC_DONE\n"
        "    MOV C_RUN_PHASE,AX\n"
        "    MOV AX,C_PITQ\n"
        "    MOV C_RUN_SKIP,AX\n"
        "C_RUN_SYNC_DONE:\n"
        "    RET\n"
        "C_RUN_RESET_ROWS:\n");
    for (i = 0; i < spec->rows; i++) {
        if (spec->rule[i].event == CE_RUN_PERIOD)
            task_write(w, "    MOV C_PERIOD_%d,%u\n", i + 1, period_ticks(&spec->rule[i], p));
    }
    task_write(w, "    RET\n");
}

static void write_value_change(TaskWriter *w)
{
    task_write(w,
        "    MOV AX,C_VALUE\n"
        "    CMP AX,C_VALUE_PREV\n"
        "    JE C_VALUE_SAME\n"
        "    MOV C_VALUE_PREV,AX\n"
        "    CALL C_EVENT_%d\n"
        "C_VALUE_SAME:\n", CE_VALUE_CHANGED);
}

static void write_main(const ComboSpec *spec, const ComboPlan *p, ComboAsm *a,
                       unsigned events, int dac_timed)
{
    TaskWriter *w = &a->main;
    write_boot(w, p, events);
    task_write(w, "C_INPUTS:\n");
    if (p->switches) write_switches(w, events);
    if (p->key) write_keys(w, p, events);
    write_pit_collection(w, spec, p, events);
    write_external_collection(w, p);
    if (timed_events(events, p) || p->wire.kk1_irq || p->wire.kk2_irq)
        task_write(w, "    ; 每轮每路处理一个排队事件\n");
    if (p->clocks || p->delays || p->adc_timeout_ticks || dac_timed)
        write_aux_queue(w, p, events, dac_timed);
    else write_timed_queue(w, events, p, 0);
    if (HAS_EVENT(events, CE_KK1)) write_queue(w, CE_KK1, "C_KK1Q");
    if (HAS_EVENT(events, CE_KK2)) write_queue(w, CE_KK2, "C_KK2Q");
    if (p->adc && spec->adc_mode != 0) task_write(w, "    CALL C_ADC_POLL_STEP\n");
    if (p->adc_timeout_ticks) combo_adc_time_emit_check(w);
    if (p->verify_words) task_write(w, "    CALL C_SRAM_POLL_STEP\n");
    write_done(w, events, CE_ADC_DONE, "C_ADC_DONE");
    if (p->adc_bands.count) combo_adc_band_dispatch(&p->adc_bands, CE_ADC_BAND, w);
    if (HAS_EVENT(events, CE_ADC_BATCH_DONE)) combo_adc_batch_emit_done(CE_ADC_BATCH_DONE, w);
    write_done(w, events, CE_ADC_TIMEOUT, "C_ADC_TIMEOUT_EVENT");
    write_done(w, events, CE_TIMER_DONE, "C_TDONE");
    write_done(w, events, CE_SRAM_DONE, "C_SRAM_DONE");
    write_done(w, events, CE_EXT_DONE, "C_EXT_DONE");
    if (HAS_EVENT(events, CE_DAC_TABLE_DONE)) combo_dac_play_emit_pending(w, CE_DAC_TABLE_DONE);
    combo_clock_done(p, events, w);
    if (HAS_EVENT(events, CE_DELAY_DONE)) combo_delay_done(p->delays, CE_DELAY_DONE, w);
    if (p->gestures)
        combo_gesture_emit_dispatch(HAS_EVENT(events, CE_KEY_SHORT) ? CE_KEY_SHORT : -1,
                                    HAS_EVENT(events, CE_KEY_LONG) ? CE_KEY_LONG : -1,
                                    HAS_EVENT(events, CE_KEY_REPEAT) ? CE_KEY_REPEAT : -1, w);
    combo_periodic_emit_dispatch(p->periodic_events, CE_PERIODIC_SLOT, w);
    if (HAS_EVENT(events, CE_VALUE_CHANGED)) write_value_change(w);
    combo_var_watch(spec, w);
    combo_clock_sync(p, w);
    combo_delay_sync(p->delays, w);
    if (p->display) {
        task_write(w,
            "    CMP C_BLINK,0\n"
            "    JE C_VISIBLE\n"
            "    CALL SEG_BLANK\n"
            "    JMP MAIN\n"
            "C_VISIBLE:\n"
            "    CALL %s\n", p->zone_hold ? "C_ZONE_HOLD_REFRESH" :
                             p->zone_blink ? "C_ZONE_REFRESH" : "SEG_REFRESH");
    }
    task_write(w, "    JMP MAIN\n");
}

static int distance_condition(int condition)
{
    return condition == CC_TIME_LEFT_LE || condition == CC_TIME_LEFT_GE;
}

static void write_distance_if_used(const ComboSpec *spec, TaskWriter *w)
{
    int i;
    const ComboRule *r;
    for (i = 0; i < spec->rows; i++) {
        r = &spec->rule[i];
        if (!distance_condition(r->condition) &&
            (r->logic == CL_SINGLE || !distance_condition(r->condition2)) &&
            (r->logic < CL_AND3 || !distance_condition(r->condition3))) continue;
        task_write(w,
            "\n; AX 返回当前计时值距终点的秒数\n"
            "C_TIMER_DISTANCE:\n"
            "    MOV AX,C_TVAL\n"
            "    SUB AX,C_TLAST\n"
            "    JNC C_TIMER_DISTANCE_DONE\n"
            "    NEG AX\n"
            "C_TIMER_DISTANCE_DONE:\n"
            "    RET\n");
        return;
    }
}

/* A fresh start follows the existing period phase. A resume rephases only
 * its dedicated row. Discard the first new edge so all dwell ticks span
 * full intervals even when a key arrives immediately before an edge. */
static void write_dac_clock(ComboAsm *a, int pit_irq, int timed_head,
                            int resume_row, unsigned resume_ticks)
{
    TaskWriter *w = &a->main;
    reset_word(a, "C_DAC_TICK_SKIP", 0);
    add_byte(&a->data, "C_DAC_TICK_OPEN", 0);
    task_write(&a->init, "    MOV C_DAC_TICK_OPEN,0\n");
    if (timed_head) {
        add_byte(&a->data, "C_DAC_TICK_HEAD", 0);
        task_write(&a->init, "    MOV C_DAC_TICK_HEAD,0\n");
    }
    if (resume_row) {
        add_byte(&a->data, "C_DAC_DWELL_STATE", 0);
        task_write(&a->init, "    MOV C_DAC_DWELL_STATE,0\n");
    }
    task_write(w,
        "\n; DAC 播放从启动后的节拍开始，忽略之前积压的主时基事件\n"
        "C_DAC_CLOCK_ARM:\n"
        "    PUSHF\n"
        "    CLI\n"
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV BX,C_PITQ\n");
    if (timed_head) task_write(w,
        "    CMP C_DAC_TICK_HEAD,0\n"
        "    JE C_DAC_CLOCK_PENDING\n"
        "    DEC BX\n"
        "C_DAC_CLOCK_PENDING:\n");
    task_write(w,
        "    XOR AX,AX\n"
        "    MOV AL,PIC_PENDING%d\n"
        "    CMP C_PIT_FIRST,0\n"
        "    JE C_DAC_CLOCK_SUM\n"
        "    CMP AL,1\n"
        "    JBE C_DAC_CLOCK_SUM\n"
        "    MOV AL,1\n"
        "C_DAC_CLOCK_SUM:\n"
        "    ADD AX,BX\n"
        "    JNC C_DAC_CLOCK_SAVED\n"
        "    MOV AX,0FFFFH\n"
        "C_DAC_CLOCK_SAVED:\n"
        "    MOV C_DAC_TICK_SKIP,AX\n"
        "    MOV C_DAC_TICK_OPEN,0\n", pit_irq);
    if (resume_row) task_write(w, "    MOV C_DAC_DWELL_STATE,0\n");
    task_write(w,
        "    POP BX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n"
        "C_DAC_CLOCK_TICK:\n"
        "    MOV C_DAC_TICK_OPEN,1\n"
        "    CMP C_DAC_TICK_SKIP,0\n"
        "    JE C_DAC_CLOCK_TICK_END\n"
        "    DEC C_DAC_TICK_SKIP\n"
        "    MOV C_DAC_TICK_OPEN,0\n"
        "C_DAC_CLOCK_TICK_END:\n");
    if (resume_row) task_write(w,
        "    CMP C_DAC_TICK_OPEN,0\n"
        "    JE C_DAC_DWELL_EDGE_END\n"
        "    CMP C_DAC_DWELL_STATE,0\n"
        "    JE C_DAC_DWELL_EDGE_END\n"
        "    CMP C_DAC_DWELL_STATE,1\n"
        "    JNE C_DAC_DWELL_COUNT\n"
        "    MOV C_DAC_DWELL_STATE,2\n"
        "    MOV C_DAC_TICK_OPEN,0\n"
        "    JMP SHORT C_DAC_DWELL_EDGE_END\n"
        "C_DAC_DWELL_COUNT:\n"
        "    MOV C_DAC_DWELL_STATE,0\n"
        "C_DAC_DWELL_EDGE_END:\n");
    task_write(w,
        "    RET\n"
        "C_DAC_TIMED_STEP:\n"
        "    CMP C_DAC_TICK_OPEN,0\n"
        "    JE C_DAC_TIMED_STEP_END\n"
        "    JMP C_DAC_PLAY_STEP\n"
        "C_DAC_TIMED_STEP_END:\n"
        "    RET\n");
    if (resume_row) task_write(w,
        "C_DAC_CLOCK_RESUME:\n"
        "    CALL C_DAC_CLOCK_ARM\n"
        "    MOV C_DAC_DWELL_STATE,1\n"
        "    MOV C_PERIOD_%d,%u\n"
        "    RET\n", resume_row, resume_ticks);
}

void combo_schedule(const ComboSpec *spec, const ComboPlan *plan, ComboAsm *a)
{
    unsigned events = 0;
    int i, event = CE_BOOT, dac_timed = 0, resume_row = 0, pause_action = 0;
    unsigned resume_ticks = 0;
    for (i = 0; i < spec->rows; i++) {
        if (!combo_group_member(spec->rule[i].event)) {
            event = spec->rule[i].event;
            events |= 1u << event;
        }
        if (spec->rule[i].action == CA_DAC_TABLE_STEP &&
            (event == CE_PERIOD || event == CE_RUN_PERIOD)) {
            dac_timed = 1;
            resume_row = i + 1;
        }
        if (spec->rule[i].action == CA_DAC_TABLE_PAUSE) pause_action = 1;
    }
    if (!pause_action) resume_row = 0;
    if (resume_row) resume_ticks = period_ticks(&spec->rule[resume_row - 1], plan);
    combo_var_data(spec, plan, a);
    combo_clock_data(spec, plan, a);
    combo_delay_data_full(plan->delays, plan->delay_full, a);
    if (plan->gestures) combo_gesture_emit_data(&plan->gesture, a);
    combo_periodic_data(plan->periodic, a);
    write_state(spec, plan, a, events);
    write_main(spec, plan, a, events, dac_timed);
    write_rules(spec, plan, a, events, dac_timed, resume_row);
    if (HAS_EVENT(events, CE_RUN_PERIOD)) write_relative_sync(spec, plan, &a->main);
    combo_clock_helpers(spec, plan, &a->main);
    combo_delay_helpers_full(plan->delays, plan->delay_full, plan->wire.pit_irq, &a->main);
    if (plan->gestures) combo_gesture_emit_helpers(plan->wire.pit_irq, &a->main);
    combo_periodic_helpers(plan->periodic, plan->periodic_variable, plan->wire.pit_irq, plan->reload, &a->main);
    if (dac_timed)
        write_dac_clock(a, plan->wire.pit_irq, HAS_EVENT(events, CE_PERIOD) && HAS_EVENT(events, CE_RUN_PERIOD),
                        resume_row, resume_ticks);
    write_distance_if_used(spec, &a->main);
}
