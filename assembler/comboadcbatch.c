#include "comboadcbatch.h"

#include <string.h>

static const char *const statistics[] = {"均值", "最小值", "最大值", "总和", "样本数"};
static const char *const result_labels[] = {
    "C_ADC_BATCH_MEAN", "C_ADC_BATCH_MIN", "C_ADC_BATCH_MAX",
    "C_ADC_BATCH_SUM", "C_ADC_BATCH_COUNT"
};

static int valid_statistic(int statistic)
{
    return statistic >= 0 && statistic < COMBO_ADC_BATCH_STAT_COUNT;
}

static int valid_start(unsigned samples, int repeat)
{
    return samples > 0u && samples <= COMBO_ADC_BATCH_MAX && (repeat == 0 || repeat == 1);
}

int combo_adc_batch_options(unsigned repeat, unsigned session)
{
    if (repeat > 1 || session > COMBO_ADC_BAND_SESSION_LIMIT) return -1;
    return (int)((session << 1) | repeat);
}

int combo_adc_batch_decode_options(int options, unsigned *repeat, unsigned *session)
{
    unsigned mode = (unsigned)options & 1u, id = (unsigned)options >> 1;
    if (combo_adc_batch_options(mode, id) < 0) return 0;
    if (repeat) *repeat = mode;
    if (session) *session = id;
    return 1;
}

static unsigned binding_bit(const ComboAdcBandPlan *plan, unsigned session)
{
    unsigned i = combo_adc_band_session_index(plan, session);
    return i < COMBO_ADC_BAND_LIMIT ? 1u << i : 0u;
}

const char *combo_adc_batch_stat_name(int statistic)
{
    return valid_statistic(statistic) ? statistics[statistic] : "无效统计项";
}

static void clear_work(ComboAdcBatch *batch)
{
    batch->count = 0;
    batch->sum = 0;
    batch->minimum = 255u;
    batch->maximum = 0;
}

int combo_adc_batch_start(ComboAdcBatch *batch, unsigned samples, int repeat)
{
    if (!batch || !valid_start(samples, repeat)) return 0;
    memset(batch, 0, sizeof(*batch));
    batch->target = samples;
    batch->repeat = repeat;
    clear_work(batch);
    return 1;
}

int combo_adc_batch_start_scoped(ComboAdcBatch *batch, const ComboAdcBandPlan *plan,
                                 const ComboAdcBandState *bands, unsigned samples, int options)
{
    unsigned repeat, session, bind = 0;
    if (!combo_adc_batch_decode_options(options, &repeat, &session)) return 0;
    if (session) {
        bind = binding_bit(plan, session);
        if (!(bind & bands->active)) return 0;
    }
    if (!combo_adc_batch_start(batch, samples, (int)repeat)) return 0;
    batch->binding = bind;
    return 1;
}

void combo_adc_batch_begin(ComboAdcBatch *batch, unsigned eligible)
{
    batch->in_flight = batch->target ? batch->binding & eligible : 0;
}

void combo_adc_batch_end_session(ComboAdcBatch *batch, const ComboAdcBandPlan *plan, unsigned session)
{
    if (!batch->binding || batch->binding != binding_bit(plan, session)) return;
    batch->target = batch->binding = batch->in_flight = 0;
    clear_work(batch);
}

void combo_adc_batch_cancel(ComboAdcBatch *batch)
{
    if (!batch) return;
    batch->target = batch->binding = batch->in_flight = 0;
    batch->pending = 0;
    clear_work(batch);
}

int combo_adc_batch_capture(ComboAdcBatch *batch, unsigned sample)
{
    int eligible;
    if (!batch || sample > 255u) return 0;
    eligible = !batch->binding || batch->in_flight;
    batch->in_flight = 0;
    if (!eligible || !batch->target) return 0;
    batch->sum += sample;
    if (sample < batch->minimum) batch->minimum = sample;
    if (sample > batch->maximum) batch->maximum = sample;
    if (++batch->count != batch->target) return 0;
    batch->last[COMBO_ADC_BATCH_MEAN] = batch->sum / batch->count;
    batch->last[COMBO_ADC_BATCH_MIN] = batch->minimum;
    batch->last[COMBO_ADC_BATCH_MAXIMUM] = batch->maximum;
    batch->last[COMBO_ADC_BATCH_SUM] = batch->sum;
    batch->last[COMBO_ADC_BATCH_COUNT] = batch->count;
    batch->ready = 1;
    batch->pending = 1;
    if (!batch->repeat) batch->target = 0;
    clear_work(batch);
    return 1;
}

int combo_adc_batch_take(ComboAdcBatch *batch)
{
    if (!batch || !batch->pending) return 0;
    batch->pending = 0;
    return 1;
}

int combo_adc_batch_read(const ComboAdcBatch *batch, int statistic, unsigned *value)
{
    if (!batch || !batch->ready || !valid_statistic(statistic) || !value) return 0;
    *value = batch->last[statistic];
    return 1;
}

void combo_adc_batch_data(ComboAsm *assembly)
{
    int i;
    task_write(&assembly->data,
        "C_ADC_BATCH_TARGET DW 0\n"
        "C_ADC_BATCH_REPEAT DB 0\n"
        "C_ADC_BATCH_PENDING DB 0\n"
        "C_ADC_BATCH_READY DB 0\n"
        "C_ADC_BATCH_WORK_COUNT DW 0\n"
        "C_ADC_BATCH_WORK_SUM DW 0\n"
        "C_ADC_BATCH_WORK_MIN DB 255\n"
        "C_ADC_BATCH_WORK_MAX DB 0\n");
    for (i = 0; i < COMBO_ADC_BATCH_STAT_COUNT; ++i)
        task_write(&assembly->data, "%s DW 0\n", result_labels[i]);
    task_write(&assembly->init,
        "    CALL C_ADC_BATCH_CANCEL\n"
        "    MOV C_ADC_BATCH_READY,0\n"
        "    MOV C_ADC_BATCH_REPEAT,0\n");
    for (i = 0; i < COMBO_ADC_BATCH_STAT_COUNT; ++i)
        task_write(&assembly->init, "    MOV %s,0\n", result_labels[i]);
}

void combo_adc_batch_emit_start(unsigned samples, int repeat, TaskWriter *code)
{
    if (!valid_start(samples, repeat)) {
        code->ok = 0;
        return;
    }
    task_write(code,
        "    PUSH AX\n"
        "    PUSH BX\n"
        "    MOV AX,%u\n"
        "    MOV BL,%d\n"
        "    CALL C_ADC_BATCH_START\n"
        "    POP BX\n"
        "    POP AX\n", samples, repeat);
}

void combo_adc_batch_emit_cancel(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_BATCH_CANCEL\n");
}

void combo_adc_batch_emit_store(unsigned slot, int statistic, int index, TaskWriter *code)
{
    if (slot < 1u || slot > COMBO_VAR_LIMIT || !valid_statistic(statistic) || index < 0) {
        code->ok = 0;
        return;
    }
    task_write(code,
        "    PUSHF\n"
        "    PUSH AX\n"
        "    CMP C_ADC_BATCH_READY,0\n"
        "    JE C_ADC_BATCH_STORE_END_%d\n"
        "    MOV AX,%s\n"
        "    MOV C_VAR_%u,AX\n"
        "C_ADC_BATCH_STORE_END_%d:\n"
        "    POP AX\n"
        "    POPF\n", index, result_labels[statistic], slot, index);
}

void combo_adc_batch_emit_capture(TaskWriter *code)
{
    task_write(code, "    CALL C_ADC_BATCH_CAPTURE\n");
}

void combo_adc_batch_emit_done(unsigned event, TaskWriter *code)
{
    task_write(code,
        "    CMP C_ADC_BATCH_PENDING,0\n"
        "    JE C_ADC_BATCH_NO_DONE\n"
        "    MOV C_ADC_BATCH_PENDING,0\n"
        "    CALL C_EVENT_%u\n"
        "C_ADC_BATCH_NO_DONE:\n", event);
}

void combo_adc_batch_helpers(TaskWriter *code)
{
    int i;
    task_write(code,
        "\nC_ADC_BATCH_START:\n"
        "    MOV C_ADC_BATCH_TARGET,AX\n"
        "    MOV C_ADC_BATCH_REPEAT,BL\n"
        "    MOV C_ADC_BATCH_PENDING,0\n"
        "    MOV C_ADC_BATCH_READY,0\n");
    for (i = 0; i < COMBO_ADC_BATCH_STAT_COUNT; ++i)
        task_write(code, "    MOV %s,0\n", result_labels[i]);
    task_write(code,
        "    JMP C_ADC_BATCH_CLEAR_WORK\n"
        "C_ADC_BATCH_CANCEL:\n"
        "    MOV C_ADC_BATCH_TARGET,0\n"
        "    MOV C_ADC_BATCH_PENDING,0\n"
        "C_ADC_BATCH_CLEAR_WORK:\n"
        "    MOV C_ADC_BATCH_WORK_COUNT,0\n"
        "    MOV C_ADC_BATCH_WORK_SUM,0\n"
        "    MOV C_ADC_BATCH_WORK_MIN,255\n"
        "    MOV C_ADC_BATCH_WORK_MAX,0\n"
        "    RET\n"
        "\nC_ADC_BATCH_CAPTURE:\n"
        "    PUSHF\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    CMP C_ADC_BATCH_TARGET,0\n"
        "    JNE C_ADC_BATCH_COLLECT\n"
        "    JMP C_ADC_BATCH_CAPTURE_END\n"
        "C_ADC_BATCH_COLLECT:\n"
        "    XOR AH,AH\n"
        "    ADD C_ADC_BATCH_WORK_SUM,AX\n"
        "    CMP AL,C_ADC_BATCH_WORK_MIN\n"
        "    JAE C_ADC_BATCH_CHECK_MAX\n"
        "    MOV C_ADC_BATCH_WORK_MIN,AL\n"
        "C_ADC_BATCH_CHECK_MAX:\n"
        "    CMP AL,C_ADC_BATCH_WORK_MAX\n"
        "    JBE C_ADC_BATCH_COUNT_SAMPLE\n"
        "    MOV C_ADC_BATCH_WORK_MAX,AL\n"
        "C_ADC_BATCH_COUNT_SAMPLE:\n"
        "    INC C_ADC_BATCH_WORK_COUNT\n"
        "    MOV AX,C_ADC_BATCH_WORK_COUNT\n"
        "    CMP AX,C_ADC_BATCH_TARGET\n"
        "    JNE C_ADC_BATCH_CAPTURE_END\n"
        "    MOV C_ADC_BATCH_COUNT,AX\n"
        "    MOV AL,C_ADC_BATCH_WORK_MIN\n"
        "    MOV AH,0\n"
        "    MOV C_ADC_BATCH_MIN,AX\n"
        "    MOV AL,C_ADC_BATCH_WORK_MAX\n"
        "    MOV C_ADC_BATCH_MAX,AX\n"
        "    MOV AX,C_ADC_BATCH_WORK_SUM\n"
        "    MOV C_ADC_BATCH_SUM,AX\n"
        "    XOR DX,DX\n"
        "    DIV C_ADC_BATCH_WORK_COUNT\n"
        "    MOV C_ADC_BATCH_MEAN,AX\n"
        "    MOV C_ADC_BATCH_READY,1\n"
        "    MOV C_ADC_BATCH_PENDING,1\n"
        "    CMP C_ADC_BATCH_REPEAT,0\n"
        "    JNE C_ADC_BATCH_RESTART\n"
        "    MOV C_ADC_BATCH_TARGET,0\n"
        "C_ADC_BATCH_RESTART:\n"
        "    CALL C_ADC_BATCH_CLEAR_WORK\n"
        "C_ADC_BATCH_CAPTURE_END:\n"
        "    POP DX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n");
}

void combo_adc_batch_binding_data(ComboAsm *assembly)
{
    task_write(&assembly->data, "C_ADC_BATCH_BINDING DB 0\nC_ADC_BATCH_INFLIGHT DB 0\n");
    task_write(&assembly->init, "    MOV C_ADC_BATCH_BINDING,0\n    MOV C_ADC_BATCH_INFLIGHT,0\n");
}

void combo_adc_batch_binding_helpers(TaskWriter *code)
{
    task_write(code,
        "\nC_ADC_BATCH_SAMPLE_BEGIN:\n"
        "    MOV AL,0\n"
        "    CMP C_ADC_BATCH_TARGET,0\n"
        "    JE C_ADC_BATCH_SAMPLE_SAVE\n"
        "    MOV AL,C_ADC_BATCH_BINDING\n"
        "    AND AL,C_ADC_BAND_ELIGIBLE\n"
        "C_ADC_BATCH_SAMPLE_SAVE:\n"
        "    MOV C_ADC_BATCH_INFLIGHT,AL\n"
        "    RET\n"
        "C_ADC_BATCH_CAPTURE_FRESH:\n"
        "    CMP C_ADC_BATCH_BINDING,0\n"
        "    JE C_ADC_BATCH_CAPTURE_NOW\n"
        "    CMP C_ADC_BATCH_INFLIGHT,0\n"
        "    JE C_ADC_BATCH_CAPTURE_CLEAR\n"
        "C_ADC_BATCH_CAPTURE_NOW:\n"
        "    CALL C_ADC_BATCH_CAPTURE\n"
        "C_ADC_BATCH_CAPTURE_CLEAR:\n"
        "    MOV C_ADC_BATCH_INFLIGHT,0\n"
        "    RET\n"
        "C_ADC_BATCH_DISCARD_WORK:\n"
        "    MOV C_ADC_BATCH_TARGET,0\n"
        "    MOV C_ADC_BATCH_BINDING,0\n"
        "    MOV C_ADC_BATCH_INFLIGHT,0\n"
        "    JMP C_ADC_BATCH_CLEAR_WORK\n");
}

void combo_adc_batch_emit_action(const ComboPlan *plan, const ComboRule *rule, int row, TaskWriter *code)
{
    unsigned repeat, session, bind;
    if (!combo_adc_batch_decode_options(rule->extra, &repeat, &session)) {
        code->ok = 0;
        return;
    }
    bind = binding_bit(&plan->adc_bands, session);
    if (session && !bind) {
        code->ok = 0;
        return;
    }
    if (bind)
        task_write(code, "    TEST C_ADC_BAND_ACTIVE,%u\n    JZ C_ADC_BATCH_SCOPE_END_%d\n", bind, row);
    if (plan->adc_batch_sessions)
        task_write(code, "    MOV C_ADC_BATCH_BINDING,%u\n    MOV C_ADC_BATCH_INFLIGHT,0\n", bind);
    combo_adc_batch_emit_start((unsigned)rule->arg, (int)repeat, code);
    if (bind) task_write(code, "C_ADC_BATCH_SCOPE_END_%d:\n", row);
}

void combo_adc_batch_emit_end_session(const ComboPlan *plan, unsigned session, int row, TaskWriter *code)
{
    unsigned bind;
    if (!session || session > COMBO_ADC_BAND_SESSION_LIMIT ||
        !(plan->adc_batch_sessions & (1u << (session - 1u)))) return;
    bind = binding_bit(&plan->adc_bands, session);
    task_write(code,
        "    CMP C_ADC_BATCH_BINDING,%u\n"
        "    JNE C_ADC_BATCH_KEEP_WORK_%d\n"
        "    CALL C_ADC_BATCH_DISCARD_WORK\n"
        "C_ADC_BATCH_KEEP_WORK_%d:\n", bind, row, row);
}
