#include "comboadcband.h"

/* The side and edge values agree so a new side directly supplies its edge. */
enum { UNKNOWN_SIDE, HIGH_SIDE, LOW_SIDE };

int combo_adc_band_confirm_arg(unsigned low, unsigned high, unsigned edges,
                               unsigned rise_samples, unsigned fall_samples, unsigned initial_edges)
{
    if (low >= high || high > 255u || !edges || edges > COMBO_ADC_BAND_EITHER) return 0;
    if (!rise_samples || rise_samples > COMBO_ADC_BAND_SAMPLE_LIMIT ||
        !fall_samples || fall_samples > COMBO_ADC_BAND_SAMPLE_LIMIT ||
        initial_edges > COMBO_ADC_BAND_EITHER) return 0;
    return (int)((initial_edges << 26) | ((fall_samples - 1u) << 22) |
                 ((rise_samples - 1u) << 18) | (edges << 16) | (high << 8) | low);
}

int combo_adc_band_arg(unsigned low, unsigned high, unsigned edges)
{
    return combo_adc_band_confirm_arg(low, high, edges, 1, 1, 0);
}

int combo_adc_band_session_arg(int arg, unsigned session)
{
    if (!session || session > COMBO_ADC_BAND_SESSION_LIMIT ||
        !combo_adc_band_decode_confirm(arg, NULL, NULL)) return 0;
    return (int)(((unsigned)arg & 0x0FFFFFFFu) | (session << 28));
}

int combo_adc_band_decode_confirm(int arg, ComboAdcBand *band, unsigned *edges)
{
    unsigned raw = (unsigned)arg;
    unsigned low = raw & 255u, high = (raw >> 8) & 255u;
    unsigned mask = (raw >> 16) & COMBO_ADC_BAND_EITHER;
    unsigned session = raw >> 28;
    if (session > COMBO_ADC_BAND_SESSION_LIMIT || !mask || low >= high) return 0;
    if (band) {
        band->low = (unsigned char)low;
        band->high = (unsigned char)high;
        band->rise_samples = (unsigned char)(1u + ((raw >> 18) & 15u));
        band->fall_samples = (unsigned char)(1u + ((raw >> 22) & 15u));
        band->initial_edges = (unsigned char)((raw >> 26) & COMBO_ADC_BAND_EITHER);
        band->session = (unsigned char)session;
    }
    if (edges) *edges = mask;
    return 1;
}

int combo_adc_band_decode(int arg, unsigned *low, unsigned *high, unsigned *edges)
{
    ComboAdcBand band;
    if (!combo_adc_band_decode_confirm(arg, &band, edges)) return 0;
    if (low) *low = band.low;
    if (high) *high = band.high;
    return 1;
}

static unsigned band_index(const ComboAdcBandPlan *plan, const ComboAdcBand *band)
{
    unsigned i;
    for (i = 0; i < plan->count; ++i) {
        const ComboAdcBand *watch = &plan->band[i];
        if (watch->low == band->low && watch->high == band->high &&
            watch->rise_samples == band->rise_samples && watch->fall_samples == band->fall_samples &&
            watch->initial_edges == band->initial_edges && watch->session == band->session) break;
    }
    return i;
}

unsigned combo_adc_band_session_index(const ComboAdcBandPlan *plan, unsigned session)
{
    unsigned i;
    if (session)
        for (i = 0; i < plan->count; ++i)
            if (plan->band[i].session == session) return i;
    return COMBO_ADC_BAND_LIMIT;
}

const char *combo_adc_band_watch(ComboAdcBandPlan *plan, int arg)
{
    ComboAdcBand band;
    unsigned i;
    if (!combo_adc_band_decode_confirm(arg, &band, NULL))
        return "ADC 阈值事件应选择上穿、下穿或任意方向，并填写 0～255 内低阈值小于高阈值。";
    i = band_index(plan, &band);
    if (i < plan->count) return NULL;
    if (combo_adc_band_session_index(plan, band.session) < COMBO_ADC_BAND_LIMIT)
        return "同一 ADC 确认会话的阈值、确认次数和首次触发设置必须一致。";
    if (i == COMBO_ADC_BAND_LIMIT) return "一个组合工程最多配置四组不同的 ADC 阈值。";
    plan->band[i] = band;
    if (band.rise_samples > 1 || band.fall_samples > 1 || band.initial_edges)
        plan->confirmation |= 1u << i;
    if (band.session) plan->managed |= 1u << i;
    ++plan->count;
    return NULL;
}

unsigned combo_adc_band_mask(const ComboAdcBandPlan *plan, int arg)
{
    ComboAdcBand band;
    unsigned edges, i;
    if (!combo_adc_band_decode_confirm(arg, &band, &edges)) return 0;
    i = band_index(plan, &band);
    return i < plan->count ? edges << (i * 2u) : 0u;
}

unsigned combo_adc_band_index(const ComboAdcBandPlan *plan, int arg)
{
    ComboAdcBand band;
    unsigned i;
    if (!combo_adc_band_decode_confirm(arg, &band, NULL)) return COMBO_ADC_BAND_LIMIT;
    i = band_index(plan, &band);
    return i < plan->count ? i : COMBO_ADC_BAND_LIMIT;
}

void combo_adc_band_session_control(const ComboAdcBandPlan *plan, ComboAdcBandState *state,
                                    unsigned session, unsigned operation)
{
    unsigned i = combo_adc_band_session_index(plan, session);
    unsigned bit;
    if (i == COMBO_ADC_BAND_LIMIT || operation > COMBO_ADC_BAND_SESSION_CLOSE) return;
    bit = 1u << i;
    if (operation == COMBO_ADC_BAND_SESSION_ARM) state->active |= bit;
    else state->active &= ~bit;
    state->eligible &= ~bit;
    state->pending &= ~(COMBO_ADC_BAND_EITHER << (i * 2u));
    state->side[i] = state->candidate[i] = state->streak[i] = 0;
    state->sum[i] = 0;
}

void combo_adc_band_begin(ComboAdcBandState *state)
{
    state->eligible = state->active;
}

void combo_adc_band_capture(const ComboAdcBandPlan *plan, ComboAdcBandState *state,
                            unsigned value)
{
    unsigned i, side, count, bit;
    state->pending = 0;
    for (i = 0; i < plan->count; ++i) {
        const ComboAdcBand *band = &plan->band[i];
        bit = 1u << i;
        if (band->session && !(state->eligible & bit)) continue;
        if (value >= band->high) side = HIGH_SIDE;
        else if (value <= band->low) side = LOW_SIDE;
        else side = UNKNOWN_SIDE;
        if (side == UNKNOWN_SIDE || state->side[i] == side) {
            state->streak[i] = 0;
            state->sum[i] = 0;
            continue;
        }
        count = side == HIGH_SIDE ? band->rise_samples : band->fall_samples;
        if (plan->confirmation & bit) {
            if (state->candidate[i] != side) {
                state->candidate[i] = (unsigned char)side;
                state->streak[i] = 0;
                state->sum[i] = 0;
            }
            if (plan->mean & bit) state->sum[i] = (unsigned short)(state->sum[i] + value);
            if (++state->streak[i] < count) continue;
            state->streak[i] = 0;
        }
        if (state->side[i] != UNKNOWN_SIDE || (band->initial_edges & side)) {
            state->pending |= side << (i * 2u);
            if (plan->mean & bit) state->mean[i] = (unsigned char)(state->sum[i] / count);
        }
        state->sum[i] = 0;
        state->side[i] = (unsigned char)side;
    }
    state->eligible = 0;
}

void combo_adc_band_break(const ComboAdcBandPlan *plan, ComboAdcBandState *state)
{
    unsigned i, admitted = ~plan->managed | state->eligible;
    for (i = 0; i < plan->count; ++i) {
        if (!(admitted & (1u << i))) continue;
        state->streak[i] = 0;
        state->sum[i] = 0;
    }
    state->eligible = 0;
}

void combo_adc_band_data(const ComboAdcBandPlan *plan, TaskWriter *data, TaskWriter *init)
{
    unsigned i;
    task_write(data, "C_ADC_BAND_PENDING DB 0\n");
    task_write(init, "    MOV C_ADC_BAND_PENDING,0\n");
    if (plan->managed) {
        task_write(data, "C_ADC_BAND_ACTIVE DB 0\nC_ADC_BAND_ELIGIBLE DB 0\nC_ADC_BAND_CURRENT DB 0\n");
        task_write(init, "    MOV C_ADC_BAND_ACTIVE,0\n    MOV C_ADC_BAND_ELIGIBLE,0\n    MOV C_ADC_BAND_CURRENT,0\n");
    } else if (plan->mean) {
        task_write(data, "C_ADC_BAND_CURRENT DB 0\n");
        task_write(init, "    MOV C_ADC_BAND_CURRENT,0\n");
    }
    for (i = 0; i < plan->count; ++i) {
        task_write(data, "C_ADC_BAND_SIDE_%u DB 0\n", i + 1u);
        task_write(init, "    MOV C_ADC_BAND_SIDE_%u,0\n", i + 1u);
        if (!(plan->confirmation & (1u << i))) continue;
        task_write(data, "C_ADC_BAND_CANDIDATE_%u DB 0\nC_ADC_BAND_COUNT_%u DB 0\n", i + 1u, i + 1u);
        task_write(init, "    MOV C_ADC_BAND_CANDIDATE_%u,0\n    MOV C_ADC_BAND_COUNT_%u,0\n",
                   i + 1u, i + 1u);
        if (plan->mean & (1u << i)) {
            unsigned label = i + 1u;
            task_write(data, "C_ADC_BAND_SUM_%u DW 0\nC_ADC_BAND_MEAN_%u DB 0\nC_ADC_BAND_MEAN_CUR_%u DB 0\n",
                       label, label, label);
            task_write(init, "    MOV C_ADC_BAND_SUM_%u,0\n    MOV C_ADC_BAND_MEAN_%u,0\n    MOV C_ADC_BAND_MEAN_CUR_%u,0\n",
                       label, label, label);
        }
    }
}

static void write_legacy_capture(const ComboAdcBand *band, unsigned i, TaskWriter *code)
{
    unsigned label = i + 1u;
    task_write(code,
            "    CMP AL,%u\n"
            "    JB C_ADC_BAND_CHECK_LOW_%u\n"
            "    CMP C_ADC_BAND_SIDE_%u,%u\n"
            "    JNE C_ADC_BAND_HIGH_%u\n"
            "    OR C_ADC_BAND_PENDING,%u\n"
            "C_ADC_BAND_HIGH_%u:\n"
            "    MOV C_ADC_BAND_SIDE_%u,%u\n"
            "    JMP SHORT C_ADC_BAND_NEXT_%u\n"
            "C_ADC_BAND_CHECK_LOW_%u:\n"
            "    CMP AL,%u\n"
            "    JA C_ADC_BAND_NEXT_%u\n"
            "    CMP C_ADC_BAND_SIDE_%u,%u\n"
            "    JNE C_ADC_BAND_LOW_%u\n"
            "    OR C_ADC_BAND_PENDING,%u\n"
            "C_ADC_BAND_LOW_%u:\n"
            "    MOV C_ADC_BAND_SIDE_%u,%u\n"
            "C_ADC_BAND_NEXT_%u:\n",
            (unsigned)band->high, label, label, (unsigned)LOW_SIDE, label,
            (unsigned)COMBO_ADC_BAND_RISE << (i * 2u), label, label, (unsigned)HIGH_SIDE,
            label, label, (unsigned)band->low, label, label, (unsigned)HIGH_SIDE,
            label, (unsigned)COMBO_ADC_BAND_FALL << (i * 2u), label, label,
            (unsigned)LOW_SIDE, label);
}

static void write_confirm_capture(const ComboAdcBand *band, unsigned label, int mean, TaskWriter *code)
{
    task_write(code,
        "    CMP AL,%u\n"
        "    JB C_ADC_BAND_CHECK_LOW_%u\n"
        "    CALL C_ADC_BAND_CONFIRM_1_%u\n"
        "    JMP SHORT C_ADC_BAND_NEXT_%u\n"
        "C_ADC_BAND_CHECK_LOW_%u:\n"
        "    CMP AL,%u\n"
        "    JA C_ADC_BAND_DEADBAND_%u\n"
        "    CALL C_ADC_BAND_CONFIRM_2_%u\n"
        "    JMP SHORT C_ADC_BAND_NEXT_%u\n"
        "C_ADC_BAND_DEADBAND_%u:\n"
        "    MOV C_ADC_BAND_COUNT_%u,0\n",
        (unsigned)band->high, label, label, label, label,
        (unsigned)band->low, label, label, label, label, label);
    if (mean) task_write(code, "    MOV C_ADC_BAND_SUM_%u,0\n", label);
    task_write(code, "C_ADC_BAND_NEXT_%u:\n", label);
}

static void write_confirm_side(const ComboAdcBand *band, unsigned i, unsigned side,
                               int mean, TaskWriter *code)
{
    unsigned label = i + 1u;
    unsigned count = side == HIGH_SIDE ? band->rise_samples : band->fall_samples;
    task_write(code,
        "C_ADC_BAND_CONFIRM_%u_%u:\n"
        "    CMP C_ADC_BAND_SIDE_%u,%u\n"
        "    JE C_ADC_BAND_CLEAR_%u_%u\n"
        "    CMP C_ADC_BAND_CANDIDATE_%u,%u\n"
        "    JE C_ADC_BAND_BUMP_%u_%u\n"
        "    MOV C_ADC_BAND_CANDIDATE_%u,%u\n"
        "    MOV C_ADC_BAND_COUNT_%u,0\n",
        side, label, label, side, side, label, label, side, side, label, label, side, label);
    if (mean) task_write(code, "    MOV C_ADC_BAND_SUM_%u,0\n", label);
    task_write(code, "C_ADC_BAND_BUMP_%u_%u:\n", side, label);
    if (mean)
        task_write(code, "    PUSH AX\n    XOR AH,AH\n    ADD C_ADC_BAND_SUM_%u,AX\n    POP AX\n", label);
    task_write(code,
        "    INC C_ADC_BAND_COUNT_%u\n"
        "    CMP C_ADC_BAND_COUNT_%u,%u\n"
        "    JB C_ADC_BAND_RETURN_%u_%u\n",
        label, label, count, side, label);
    if (!(band->initial_edges & side))
        task_write(code,
            "    CMP C_ADC_BAND_SIDE_%u,0\n"
            "    JE C_ADC_BAND_COMMIT_%u_%u\n",
            label, side, label);
    if (mean)
        task_write(code,
            "    PUSH AX\n"
            "    PUSH BX\n"
            "    MOV AX,C_ADC_BAND_SUM_%u\n"
            "    MOV BL,%u\n"
            "    DIV BL\n"
            "    MOV C_ADC_BAND_MEAN_%u,AL\n"
            "    POP BX\n"
            "    POP AX\n", label, count, label);
    task_write(code,
        "    OR C_ADC_BAND_PENDING,%u\n"
        "C_ADC_BAND_COMMIT_%u_%u:\n"
        "    MOV C_ADC_BAND_SIDE_%u,%u\n"
        "C_ADC_BAND_CLEAR_%u_%u:\n"
        "    MOV C_ADC_BAND_COUNT_%u,0\n",
        side << (i * 2u), side, label, label, side, side, label, label);
    if (mean) task_write(code, "    MOV C_ADC_BAND_SUM_%u,0\n", label);
    task_write(code,
        "C_ADC_BAND_RETURN_%u_%u:\n"
        "    RET\n", side, label);
}

void combo_adc_band_helpers(const ComboAdcBandPlan *plan, TaskWriter *code)
{
    unsigned i;
    task_write(code, "\n; 仅收录有效采样的穿越状态，保持 AL 中的采样值\n"
        "C_ADC_BAND_CAPTURE:\n"
        "    MOV C_ADC_BAND_PENDING,0\n");
    for (i = 0; i < plan->count; ++i) {
        unsigned bit = 1u << i;
        if (plan->managed & (1u << i))
            task_write(code, "    TEST C_ADC_BAND_ELIGIBLE,%u\n    JZ C_ADC_BAND_NEXT_%u\n", 1u << i, i + 1u);
        if (plan->confirmation & bit) write_confirm_capture(&plan->band[i], i + 1u, (plan->mean & bit) != 0, code);
        else write_legacy_capture(&plan->band[i], i, code);
    }
    if (plan->managed) task_write(code, "    MOV C_ADC_BAND_ELIGIBLE,0\n");
    task_write(code, "    RET\n");
    for (i = 0; i < plan->count; ++i) {
        unsigned bit = 1u << i;
        if (!(plan->confirmation & bit)) continue;
        write_confirm_side(&plan->band[i], i, HIGH_SIDE, (plan->mean & bit) != 0, code);
        write_confirm_side(&plan->band[i], i, LOW_SIDE, (plan->mean & bit) != 0, code);
    }
}

void combo_adc_band_emit_begin(const ComboAdcBandPlan *plan, TaskWriter *code)
{
    if (plan->managed)
        task_write(code, "    MOV AL,C_ADC_BAND_ACTIVE\n    MOV C_ADC_BAND_ELIGIBLE,AL\n");
}

void combo_adc_band_emit_session(const ComboAdcBandPlan *plan, unsigned session,
                                 unsigned operation, TaskWriter *code)
{
    unsigned i = combo_adc_band_session_index(plan, session);
    unsigned bit;
    if (i == COMBO_ADC_BAND_LIMIT || operation > COMBO_ADC_BAND_SESSION_CLOSE) {
        code->ok = 0;
        return;
    }
    bit = 1u << i;
    if (operation == COMBO_ADC_BAND_SESSION_ARM)
        task_write(code, "    OR C_ADC_BAND_ACTIVE,%u\n", bit);
    else
        task_write(code, "    AND C_ADC_BAND_ACTIVE,%u\n", 255u ^ bit);
    task_write(code,
        "    AND C_ADC_BAND_ELIGIBLE,%u\n"
        "    AND C_ADC_BAND_PENDING,%u\n"
        "    MOV C_ADC_BAND_SIDE_%u,0\n",
        255u ^ bit, 255u ^ ((unsigned)COMBO_ADC_BAND_EITHER << (i * 2u)), i + 1u);
    if (plan->confirmation & bit)
        task_write(code, "    MOV C_ADC_BAND_CANDIDATE_%u,0\n    MOV C_ADC_BAND_COUNT_%u,0\n", i + 1u, i + 1u);
    if (plan->mean & bit) task_write(code, "    MOV C_ADC_BAND_SUM_%u,0\n", i + 1u);
}

void combo_adc_band_emit_break(const ComboAdcBandPlan *plan, const char *end_label, TaskWriter *code)
{
    unsigned i, bit;
    if (!plan->confirmation && !plan->managed) return;
    task_write(code, "    PUSHF\n    CMP C_ADC_BUSY,0\n    JE %s\n", end_label);
    for (i = 0; i < plan->count; ++i) {
        bit = 1u << i;
        if (!(plan->confirmation & bit)) continue;
        if (plan->managed & bit)
            task_write(code, "    TEST C_ADC_BAND_ELIGIBLE,%u\n    JZ %s_%u\n", bit, end_label, i + 1u);
        task_write(code, "    MOV C_ADC_BAND_COUNT_%u,0\n", i + 1u);
        if (plan->mean & bit) task_write(code, "    MOV C_ADC_BAND_SUM_%u,0\n", i + 1u);
        if (plan->managed & bit) task_write(code, "%s_%u:\n", end_label, i + 1u);
    }
    if (plan->managed) task_write(code, "    MOV C_ADC_BAND_ELIGIBLE,0\n");
    task_write(code, "%s:\n    POPF\n", end_label);
}

void combo_adc_band_dispatch(const ComboAdcBandPlan *plan, int event, TaskWriter *code)
{
    unsigned i;
    if (plan->managed || plan->mean) {
        task_write(code,
            "    CMP C_ADC_BAND_PENDING,0\n"
            "    JE C_ADC_BAND_DISPATCH_END\n"
            "    PUSH AX\n"
            "    MOV AL,C_ADC_BAND_PENDING\n"
            "    MOV C_ADC_BAND_CURRENT,AL\n");
        for (i = 0; i < plan->count; ++i) {
            if (plan->mean & (1u << i))
                task_write(code, "    MOV AL,C_ADC_BAND_MEAN_%u\n    MOV C_ADC_BAND_MEAN_CUR_%u,AL\n", i + 1u, i + 1u);
        }
        task_write(code,
            "    POP AX\n"
            "    MOV C_ADC_BAND_PENDING,0\n"
            "    CALL C_EVENT_%d\n"
            "    MOV C_ADC_BAND_CURRENT,0\n"
            "C_ADC_BAND_DISPATCH_END:\n", event);
        return;
    }
    task_write(code,
        "    CMP C_ADC_BAND_PENDING,0\n"
        "    JE C_ADC_BAND_DISPATCH_END\n"
        "    CALL C_EVENT_%d\n"
        "    MOV C_ADC_BAND_PENDING,0\n"
        "C_ADC_BAND_DISPATCH_END:\n", event);
}

void combo_adc_band_emit_mean(unsigned watch, unsigned destination, TaskWriter *code)
{
    if (!watch || watch > COMBO_ADC_BAND_LIMIT || destination > COMBO_VAR_LIMIT) {
        code->ok = 0;
        return;
    }
    task_write(code, "    PUSH AX\n    MOV AL,C_ADC_BAND_MEAN_CUR_%u\n", watch);
    if (destination)
        task_write(code, "    MOV AH,0\n    MOV C_VAR_%u,AX\n", destination);
    else task_write(code, "    CALL DAC_WRITE\n");
    task_write(code, "    POP AX\n");
}
