#include "comboreuse.h"

#include "combo.h"
#include "combo_examples.h"
#include "comboadcbatch.h"
#include "comboarith.h"
#include "comboclocks.h"
#include "combodelays.h"
#include "comboruntimestate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    REUSE_T1 = 1u << 0, REUSE_ADC = 1u << 1, REUSE_WORD_SRAM = 1u << 2,
    REUSE_DAC_TABLE = 1u << 3, REUSE_BATCH = 1u << 4, REUSE_EXTERNAL = 1u << 5,
    REUSE_LED = 1u << 6, REUSE_DISPLAY = 1u << 7, REUSE_DAC = 1u << 8,
    REUSE_VALUE = 1u << 9, REUSE_FLAG = 1u << 10
};

enum {
    PROVIDE_TIMER_START = 1u << 0, PROVIDE_TIMER_STEP = 1u << 1,
    PROVIDE_ADC_START = 1u << 2, PROVIDE_SRAM_VERIFY = 1u << 3,
    PROVIDE_DAC_START = 1u << 4, PROVIDE_DAC_STEP = 1u << 5,
    PROVIDE_BATCH_START = 1u << 6, PROVIDE_EXTERNAL_ARM = 1u << 7
};

typedef struct {
    unsigned vars, writes, inputs, initializers, clock_slots, clock_starts, clock_consumers;
    unsigned delays, delay_arms, delay_consumers, periodic, periodic_arms, periodic_consumers;
    unsigned delay_states, periodic_states;
    unsigned delay_cancels, periodic_pauses, periodic_resumes, periodic_cancels;
    unsigned adc_session_watches, adc_session_commands, adc_session_arms;
    unsigned records, definitions, record_writes, valid_consumers;
    unsigned resources, provides, consumes;
    int manual;
} ReuseUses;

typedef struct {
    ComboPlan original;
    ReuseUses selected, entry, prior, outside;
    unsigned char rows[COMBO_LIMIT];
    unsigned inherited, borrowed_vars;
} ReusePlan;

static char reuse_error[768];

static unsigned slot_bit(int slot, int first, int limit)
{
    return slot >= first && slot - first < limit ? 1u << (slot - first) : 0;
}

static unsigned variable(int slot)
{
    return slot_bit(slot, 1, COMBO_VAR_LIMIT);
}

static unsigned clock_slot(int slot)
{
    return slot_bit(slot, 2, COMBO_AUX_CLOCKS);
}

static unsigned record_bit(int packed)
{
    return slot_bit((int)((unsigned)packed >> 16), 1, COMBO_SRAM_RECORDS);
}

static unsigned adc_session_number(int argument)
{
    ComboAdcBand band;
    return combo_adc_band_decode_confirm(argument, &band, NULL) ? band.session : 0u;
}

static unsigned adc_session_bit(int argument)
{
    return slot_bit(adc_session_number(argument), 1, COMBO_ADC_BAND_SESSION_LIMIT);
}

int combo_reuse_group(const ComboSpec *spec, int row, int *first, int *end)
{
    if (!spec || spec->rows < 1 || spec->rows > COMBO_LIMIT || row < 0 || row >= spec->rows)
        return 0;
    while (row > 0 && combo_group_member(spec->rule[row].event)) --row;
    if (spec->rule[row].event < 0 || spec->rule[row].event >= CE_COUNT ||
        combo_group_member(spec->rule[row].event)) return 0;
    if (first) *first = row;
    if (end) *end = combo_group_end(spec, row, NULL);
    return 1;
}

static int remap_var(const ComboReuseBindings *map, int slot)
{
    return variable(slot) ? map->var[slot - 1] : slot;
}

static int remap_clock(const ComboReuseBindings *map, int slot)
{
    return clock_slot(slot) ? map->clock[slot - 2] : slot;
}

static int remap_condition(const ComboReuseBindings *map, int kind, int argument)
{
    ComboComparison comparison;
    unsigned slot, state;
    int negate;
    if (kind >= CC_VAR_EQ && kind <= CC_VAR_LT)
        return (remap_var(map, argument >> 16) << 16) | (argument & 0xFFFF);
    if (kind >= CC_CLOCK_RUNNING && kind <= CC_CLOCK_DONE) return remap_clock(map, argument);
    if (kind == CC_COMPARE_OPERANDS && combo_compare_unpack(argument, &comparison))
        return combo_compare_pack((unsigned)remap_var(map, (int)comparison.left),
                                  (unsigned)remap_var(map, (int)comparison.right), comparison.operation);
    if (combo_runtime_state_unpack(kind, argument, &slot, &state, &negate)) {
        const int *slots = kind == CC_DELAY_STATE ? map->delay : map->periodic;
        return combo_runtime_state_pack(kind, (unsigned)slots[slot - 1u], state, negate);
    }
    return argument;
}

static void remap_group_record(const ComboReuseBindings *map, ComboRule *row)
{
    unsigned i, target, fields = 0u, values = 0u;
    int slot, index = (row->arg >> 4) & 0xF;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if (!((unsigned)row->arg & (1u << i))) continue;
        target = (unsigned)map->sram_record[i] - 1u;
        slot = (row->extra >> (4u * i)) & 0xF;
        fields |= 1u << target;
        values |= (unsigned)remap_var(map, slot) << (4u * target);
    }
    row->arg = (row->arg & ~0xFF) | (remap_var(map, index) << 4) | (int)fields;
    row->extra = (int)values;
}

static void remap_row(const ComboReuseBindings *map, ComboRule *row)
{
    ComboArithmetic arithmetic;
    unsigned session, record, repeat;
    int action = row->action;
    if (row->event == CE_VAR_CHANGED) row->event_arg = remap_var(map, row->event_arg);
    if (row->event == CE_CLOCK_DONE) row->event_arg = remap_clock(map, row->event_arg);
    if (row->event == CE_DELAY_DONE) row->event_arg = map->delay[row->event_arg - 1];
    if (row->event == CE_PERIODIC_SLOT) row->event_arg = map->periodic[row->event_arg - 1];
    if (row->event == CE_ADC_BAND && (session = adc_session_number(row->event_arg)) != 0u)
        row->event_arg = combo_adc_band_session_arg(row->event_arg, (unsigned)map->adc_session[session - 1u]);
    row->condition_arg = remap_condition(map, row->condition, row->condition_arg);
    if (row->logic != CL_SINGLE)
        row->condition_arg2 = remap_condition(map, row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3)
        row->condition_arg3 = remap_condition(map, row->condition3, row->condition_arg3);
    if ((action >= CA_VAR_SET && action <= CA_VAR_SHOW) ||
        (action >= CA_VAR_ACC_ADC && action <= CA_VAR_TO_DAC) ||
        action == CA_VAR_STEP_LIMIT || action == CA_VAR_ARITHMETIC || action == CA_ADC_BATCH_STORE ||
        action == CA_ADC_BAND_MEAN)
        row->arg = remap_var(map, row->arg);
    if (action == CA_VAR_COPY) row->extra = remap_var(map, row->extra);
    if (action == CA_VAR_ARITHMETIC && combo_arith_unpack(row->extra, &arithmetic))
        row->extra = combo_arith_pack((unsigned)remap_var(map, (int)arithmetic.left),
                                     (unsigned)remap_var(map, (int)arithmetic.right), arithmetic.operation);
    if (action >= CA_CLOCK_START && action <= CA_CLOCK_SHOW) row->arg = remap_clock(map, row->arg);
    if (action == CA_DELAY_ARM || action == CA_DELAY_ARM_FULL || action == CA_DELAY_CANCEL)
        row->arg = map->delay[row->arg - 1];
    if (action >= CA_PERIODIC_ARM && action <= CA_PERIODIC_CANCEL)
        row->arg = map->periodic[row->arg - 1];
    if (action == CA_ADC_BAND_SESSION) row->arg = map->adc_session[row->arg - 1];
    if (action == CA_ADC_BATCH_START &&
        combo_adc_batch_decode_options(row->extra, &repeat, &session) && session)
        row->extra = combo_adc_batch_options(repeat, (unsigned)map->adc_session[session - 1u]);
    if (action == CA_PERIODIC_ARM && row->extra < 0) row->extra = -remap_var(map, -row->extra);
    if (action == CA_DIGIT_INPUT)
        row->arg = (row->arg & ~0xFF) | (remap_var(map, (row->arg >> 4) & 0xF) << 4) |
                   remap_var(map, row->arg & 0xF);
    if ((action >= CA_SRAM_RECORD_DEFINE && action <= CA_SRAM_RECORD_REWIND) ||
        (action >= CA_SRAM_RECORD_LOAD_VAR && action <= CA_SRAM_RECORD_CLEAR_VALID)) {
        record = ((unsigned)row->arg >> 16) - 1u;
        row->arg = (row->arg & 0xFFFF) | (map->sram_record[record] << 16);
        if (action == CA_SRAM_RECORD_DEFINE)
            row->arg = (int)(((unsigned)row->arg & ~(COMBO_SRAM_BYTES - 1u)) | (unsigned)map->sram_offset[record]);
    }
    if (action == CA_SRAM_RECORD_LOAD_VAR || action == CA_SRAM_RECORD_STORE_VAR)
        row->arg = (row->arg & ~0xFFFF) | remap_var(map, row->arg & 0xFFFF);
    if ((action >= CA_SRAM_RECORD_LOAD && action <= CA_SRAM_RECORD_NEXT) ||
        (action >= CA_SRAM_RECORD_LOAD_VAR && action <= CA_SRAM_RECORD_VALID_COUNT))
        row->extra = remap_var(map, row->extra);
    if (action == CA_SRAM_CAPTURE_FIELDS || action == CA_SRAM_READ_FIELDS) remap_group_record(map, row);
}

static unsigned group_destinations(const ComboRule *row)
{
    unsigned i, written = 0;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        if ((unsigned)row->arg & (1u << i)) written |= variable((row->extra >> (4u * i)) & 0xF);
    }
    if (row->arg & 0x100) written |= variable((row->arg >> 4) & 0xF);
    return written;
}

static unsigned action_writes(const ComboRule *row)
{
    switch (row->action) {
    case CA_ADC_BAND_MEAN:
        return variable(row->arg);
    case CA_VAR_SET: case CA_VAR_ADD: case CA_VAR_ADC: case CA_VAR_MAX_ADC: case CA_VAR_COPY:
    case CA_VAR_ACC_ADC: case CA_VAR_DIV: case CA_VAR_STEP_LIMIT: case CA_VAR_ARITHMETIC: case CA_ADC_BATCH_STORE:
        return variable(row->arg);
    case CA_DIGIT_INPUT:
        return variable(row->arg & 0xF) | variable((row->arg >> 4) & 0xF);
    case CA_SRAM_RECORD_LOAD: case CA_SRAM_RECORD_NEXT: case CA_SRAM_RECORD_LOAD_VAR:
    case CA_SRAM_RECORD_NEXT_VALID: case CA_SRAM_RECORD_VALID_COUNT:
        return variable(row->extra);
    case CA_SRAM_CAPTURE_FIELDS:
        return (row->arg & 0x100) ? variable((row->arg >> 4) & 0xF) : 0;
    case CA_SRAM_READ_FIELDS:
        return group_destinations(row);
    }
    return 0;
}

static unsigned action_input_vars(const ComboRule *row)
{
    switch (row->action) {
    case CA_VAR_ADD: case CA_VAR_MAX_ADC: case CA_VAR_ACC_ADC: case CA_VAR_DIV: case CA_VAR_STEP_LIMIT:
    case CA_VAR_SHOW: case CA_VAR_EXPORT: case CA_VAR_TO_DAC:
        return variable(row->arg);
    case CA_VAR_COPY:
    case CA_SRAM_RECORD_STORE:
    case CA_SRAM_RECORD_APPEND:
        return variable(row->extra);
    case CA_DIGIT_INPUT:
        return action_writes(row);
    case CA_VAR_ARITHMETIC:
        return combo_arith_variables(row->extra);
    case CA_PERIODIC_ARM:
        return row->extra < 0 ? variable(-row->extra) : 0;
    case CA_SRAM_RECORD_LOAD_VAR:
        return variable(row->arg & 0xFFFF);
    case CA_SRAM_RECORD_STORE_VAR:
        return variable(row->arg & 0xFFFF) | variable(row->extra);
    case CA_SRAM_CAPTURE_FIELDS:
        return combo_sram_capture_slots(row->arg, row->extra);
    case CA_SRAM_READ_FIELDS:
        return variable((row->arg >> 4) & 0xF);
    }
    return 0;
}

static unsigned condition_refs(int kind, int argument)
{
    if (kind >= CC_VAR_EQ && kind <= CC_VAR_LT) return variable(argument >> 16);
    if (kind == CC_COMPARE_OPERANDS) return combo_compare_variables(argument);
    return 0;
}

static unsigned row_inputs(const ComboRule *row)
{
    unsigned inputs = action_input_vars(row) | condition_refs(row->condition, row->condition_arg);
    if (row->event == CE_VAR_CHANGED) inputs |= variable(row->event_arg);
    if (row->logic != CL_SINGLE) inputs |= condition_refs(row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3) inputs |= condition_refs(row->condition3, row->condition_arg3);
    return inputs;
}

static void condition_uses(ReuseUses *use, int kind, int argument)
{
    unsigned slot, bit;
    if (kind == CC_FLAG_SET || kind == CC_FLAG_CLEAR) use->resources |= REUSE_FLAG;
    if (kind == CC_VALUE_GE || kind == CC_VALUE_LT || kind == CC_VALUE_EQ || kind == CC_VALUE_NE)
        use->resources |= REUSE_VALUE;
    if (kind == CC_LED_MASK) use->resources |= REUSE_LED;
    if (kind == CC_DISPLAY_FROZEN) use->resources |= REUSE_DISPLAY;
    if (kind == CC_DAC_WAVE) use->resources |= REUSE_DAC;
    if (kind >= CC_CLOCK_RUNNING && kind <= CC_CLOCK_DONE) {
        bit = clock_slot(argument);
        use->clock_slots |= bit;
        use->clock_consumers |= bit;
    }
    if (combo_runtime_state_unpack(kind, argument, &slot, NULL, NULL)) {
        if (kind == CC_DELAY_STATE) {
            bit = slot_bit((int)slot, 1, COMBO_DELAY_SLOTS);
            use->delays |= bit;
            use->delay_states |= bit;
        } else {
            bit = slot_bit((int)slot, 1, COMBO_PERIODIC_SLOTS);
            use->periodic |= bit;
            use->periodic_states |= bit;
        }
    }
    if (kind == CC_ADC_GE || kind == CC_ADC_LT || (kind >= CC_ADC_VALID && kind <= CC_ADC_FAILED) ||
        (kind == CC_COMPARE_OPERANDS && combo_compare_uses_adc(argument))) {
        use->resources |= REUSE_ADC;
        use->consumes |= PROVIDE_ADC_START;
    }
    if (kind == CC_RUNNING || kind == CC_PAUSED || kind == CC_TIME_GE || kind == CC_TIME_LE ||
        kind == CC_TIMER_IDLE || kind == CC_TIMER_DONE || kind == CC_TIME_LEFT_LE || kind == CC_TIME_LEFT_GE)
        use->resources |= REUSE_T1;
    if (kind == CC_RUNNING || kind == CC_PAUSED || kind == CC_TIMER_DONE) use->consumes |= PROVIDE_TIMER_START;
    if (kind == CC_TIMER_DONE) use->consumes |= PROVIDE_TIMER_STEP;
    if (kind == CC_SRAM_OK || kind == CC_SRAM_BAD || kind == CC_SRAM_BUSY) {
        use->resources |= REUSE_WORD_SRAM;
        use->consumes |= PROVIDE_SRAM_VERIFY;
    }
    if (kind == CC_ADC_BATCH_ACTIVE) {
        use->resources |= REUSE_BATCH | REUSE_ADC;
        use->consumes |= PROVIDE_BATCH_START;
    }
}

static void event_uses(ReuseUses *use, const ComboRule *row)
{
    unsigned bit;
    switch (row->event) {
    case CE_CLOCK_DONE:
        bit = clock_slot(row->event_arg);
        use->clock_slots |= bit;
        use->clock_consumers |= bit;
        break;
    case CE_DELAY_DONE:
        bit = slot_bit(row->event_arg, 1, COMBO_DELAY_SLOTS);
        use->delays |= bit;
        use->delay_consumers |= bit;
        break;
    case CE_PERIODIC_SLOT:
        bit = slot_bit(row->event_arg, 1, COMBO_PERIODIC_SLOTS);
        use->periodic |= bit;
        use->periodic_consumers |= bit;
        break;
    case CE_ADC_DONE: case CE_ADC_TIMEOUT: case CE_ADC_BAND:
        use->resources |= REUSE_ADC;
        use->consumes |= PROVIDE_ADC_START;
        if (row->event == CE_ADC_BAND) use->adc_session_watches |= adc_session_bit(row->event_arg);
        break;
    case CE_ADC_BATCH_DONE:
        use->resources |= REUSE_ADC | REUSE_BATCH;
        use->consumes |= PROVIDE_ADC_START | PROVIDE_BATCH_START;
        break;
    case CE_TIMER_DONE: case CE_RUN_PERIOD:
        use->resources |= REUSE_T1;
        use->consumes |= PROVIDE_TIMER_START;
        if (row->event == CE_TIMER_DONE) use->consumes |= PROVIDE_TIMER_STEP;
        break;
    case CE_SRAM_DONE:
        use->resources |= REUSE_WORD_SRAM;
        use->consumes |= PROVIDE_SRAM_VERIFY;
        break;
    case CE_DAC_TABLE_DONE:
        use->resources |= REUSE_DAC_TABLE;
        use->consumes |= PROVIDE_DAC_START | PROVIDE_DAC_STEP;
        break;
    case CE_EXT_DONE:
        use->resources |= REUSE_EXTERNAL;
        use->consumes |= PROVIDE_EXTERNAL_ARM;
        break;
    }
}

static void record_uses(ReuseUses *use, const ComboRule *row)
{
    const int action = row->action;
    unsigned bits;
    if (action >= CA_SRAM_RECORD_DEFINE && action <= CA_SRAM_RECORD_REWIND) {
        bits = record_bit(row->arg);
        use->records |= bits;
        if (action == CA_SRAM_RECORD_DEFINE) use->definitions |= bits;
        if (action == CA_SRAM_RECORD_STORE || action == CA_SRAM_RECORD_APPEND) use->record_writes |= bits;
    } else if (action >= CA_SRAM_RECORD_LOAD_VAR && action <= CA_SRAM_RECORD_CLEAR_VALID) {
        bits = record_bit(row->arg);
        use->records |= bits;
        if (action == CA_SRAM_RECORD_STORE_VAR) use->record_writes |= bits;
        if (action == CA_SRAM_RECORD_NEXT_VALID) use->valid_consumers |= bits;
    } else if (action == CA_SRAM_CAPTURE_FIELDS || action == CA_SRAM_READ_FIELDS) {
        bits = (unsigned)row->arg & 0xFu;
        use->records |= bits;
        if (action == CA_SRAM_CAPTURE_FIELDS) use->record_writes |= bits;
        else if ((unsigned)row->arg & COMBO_SRAM_GROUP_READ_VALID) use->valid_consumers |= bits;
    }
}

static void action_uses(ReuseUses *use, const ComboRule *row)
{
    unsigned bit;
    int action = row->action;
    if ((action >= CA_LED_SET && action <= CA_LED_SWITCH) || action == CA_LED_SHIFT_ZERO || action == CA_LED_BITS)
        use->resources |= REUSE_LED;
    if ((action >= CA_DISPLAY_TIME && action <= CA_DISPLAY_BLINK) ||
        (action >= CA_DISPLAY_TIME_AT && action <= CA_DISPLAY_SHIFT) ||
        action == CA_DISPLAY_SECONDS_AT || action == CA_DISPLAY_ADC_HEX_AT || action == CA_DISPLAY_WINDOW ||
        action == CA_ZONE_BLINK || action == CA_ZONE_FREEZE || action == CA_ZONE_HOLD_VISIBLE ||
        action == CA_VAR_SHOW || action == CA_CLOCK_SHOW) use->resources |= REUSE_DISPLAY;
    if ((action >= CA_DAC_STEP && action <= CA_DAC_SET) || action == CA_DAC_SELECT || action == CA_DAC_NEXT ||
        action == CA_VAR_TO_DAC || (action >= CA_DAC_TABLE_START && action <= CA_DAC_TABLE_STOP) ||
        action == CA_DAC_TABLE_START_REVERSE || action == CA_DAC_TABLE_PAUSE ||
        (action == CA_ADC_BAND_MEAN && !row->arg)) use->resources |= REUSE_DAC;
    if (action == CA_FLAG_SET || action == CA_FLAG_TOGGLE) use->resources |= REUSE_FLAG;
    if (action == CA_VALUE_SET || action == CA_VALUE_ADD || action == CA_VALUE_ADC || action == CA_VALUE_SWITCH ||
        action == CA_VAR_EXPORT || action == CA_DISPLAY_VALUE || action == CA_DISPLAY_VALUE_AT ||
        action == CA_SRAM_LOAD_VALUE || action == CA_SRAM_STORE_VALUE) use->resources |= REUSE_VALUE;
    if (action >= CA_CLOCK_START && action <= CA_CLOCK_SHOW) {
        bit = clock_slot(row->arg);
        use->clock_slots |= bit;
        if (action == CA_CLOCK_START) use->clock_starts |= bit;
    }
    if (action == CA_DELAY_ARM || action == CA_DELAY_ARM_FULL || action == CA_DELAY_CANCEL) {
        bit = slot_bit(row->arg, 1, COMBO_DELAY_SLOTS);
        use->delays |= bit;
        if (action == CA_DELAY_CANCEL) {
            use->delay_consumers |= bit;
            use->delay_cancels |= bit;
        }
        else use->delay_arms |= bit;
    }
    if (action >= CA_PERIODIC_ARM && action <= CA_PERIODIC_CANCEL) {
        bit = slot_bit(row->arg, 1, COMBO_PERIODIC_SLOTS);
        use->periodic |= bit;
        if (action == CA_PERIODIC_ARM) use->periodic_arms |= bit;
        else {
            use->periodic_consumers |= bit;
            if (action == CA_PERIODIC_CANCEL) use->periodic_cancels |= bit;
            else {
                if (row->extra != COMBO_PERIODIC_RESUME) use->periodic_pauses |= bit;
                if (row->extra != COMBO_PERIODIC_PAUSE) use->periodic_resumes |= bit;
            }
        }
    }
    if (action <= CA_TIMER_STEP || action == CA_TIMER_STOP || action == CA_DISPLAY_TIME ||
        action == CA_DISPLAY_TIME_AT || action == CA_DISPLAY_SECONDS_AT) use->resources |= REUSE_T1;
    if (action == CA_TIMER_START) use->provides |= PROVIDE_TIMER_START;
    if (action == CA_TIMER_STEP || (action == CA_TIMER_STOP && row->arg)) use->provides |= PROVIDE_TIMER_STEP;
    if (action == CA_ADC_START) {
        use->resources |= REUSE_ADC;
        use->provides |= PROVIDE_ADC_START;
    }
    if (action == CA_ADC_BAND_SESSION) {
        bit = slot_bit(row->arg, 1, COMBO_ADC_BAND_SESSION_LIMIT);
        use->resources |= REUSE_ADC;
        use->consumes |= PROVIDE_ADC_START;
        use->adc_session_commands |= bit;
        if (row->extra == COMBO_ADC_BAND_SESSION_ARM) use->adc_session_arms |= bit;
    }
    if (action == CA_DISPLAY_ADC || action == CA_DISPLAY_ADC_AT || action == CA_DISPLAY_ADC_HEX_AT ||
        action == CA_ADC_CANCEL || action == CA_LED_ADC || action == CA_DAC_ADC || action == CA_SRAM_LOG_ADC ||
        action == CA_VALUE_ADC || action == CA_VAR_ADC || action == CA_VAR_MAX_ADC || action == CA_VAR_ACC_ADC ||
        (action == CA_VAR_ARITHMETIC && combo_arith_uses_adc(row->extra)) ||
        (action == CA_SRAM_CAPTURE_FIELDS && combo_sram_capture_adc(row->arg, row->extra)) ||
        ((action == CA_SRAM_RECORD_STORE || action == CA_SRAM_RECORD_APPEND || action == CA_SRAM_RECORD_STORE_VAR) &&
         row->extra == COMBO_SRAM_VALUE_ADC)) {
        use->resources |= REUSE_ADC;
        use->consumes |= PROVIDE_ADC_START;
    }
    if (action == CA_SRAM_VERIFY || action == CA_SRAM_LOG_ADC ||
        action == CA_SRAM_LOAD_VALUE || action == CA_SRAM_STORE_VALUE) use->resources |= REUSE_WORD_SRAM;
    if (action == CA_SRAM_VERIFY) use->provides |= PROVIDE_SRAM_VERIFY;
    if (action == CA_DAC_TABLE_START || action == CA_DAC_TABLE_START_REVERSE) {
        use->resources |= REUSE_DAC_TABLE;
        use->provides |= PROVIDE_DAC_START;
        use->consumes |= PROVIDE_DAC_STEP;
    } else if (action == CA_DAC_TABLE_STEP || action == CA_DAC_TABLE_STOP || action == CA_DAC_TABLE_PAUSE) {
        use->resources |= REUSE_DAC_TABLE;
        use->consumes |= PROVIDE_DAC_START;
        if (action == CA_DAC_TABLE_STEP) use->provides |= PROVIDE_DAC_STEP;
    }
    if (action >= CA_ADC_BATCH_START && action <= CA_ADC_BATCH_STORE) {
        unsigned session;
        use->resources |= REUSE_BATCH | REUSE_ADC;
        if (action == CA_ADC_BATCH_START) {
            use->provides |= PROVIDE_BATCH_START;
            if (combo_adc_batch_decode_options(row->extra, NULL, &session) && session)
                use->adc_session_commands |= slot_bit((int)session, 1, COMBO_ADC_BAND_SESSION_LIMIT);
        } else use->consumes |= PROVIDE_BATCH_START;
        use->consumes |= PROVIDE_ADC_START;
    }
    if (action == CA_EXT_ARM) {
        use->resources |= REUSE_EXTERNAL;
        use->provides |= PROVIDE_EXTERNAL_ARM;
    }
    if (action == CA_USER_CALL) use->manual = 1;
    record_uses(use, row);
}

static void collect_rule(ReuseUses *use, const ComboRule *row, unsigned *assigned)
{
    unsigned writes = action_writes(row);
    if (row->event != CE_CHAIN) *assigned = 0;
    use->inputs |= row_inputs(row) & ~*assigned;
    use->vars |= combo_rule_used_vars(row);
    use->writes |= writes;
    use->initializers |= writes & ~action_input_vars(row);
    if (row->action == CA_VAR_SET || row->action == CA_VAR_COPY) *assigned |= writes;
    event_uses(use, row);
    condition_uses(use, row->condition, row->condition_arg);
    if (row->logic != CL_SINGLE) condition_uses(use, row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3) condition_uses(use, row->condition3, row->condition_arg3);
    action_uses(use, row);
}

static void entry_uses(ReuseUses *use, const ComboSpec *spec, int first)
{
    const ComboRule *row = &spec->rule[first];
    memset(use, 0, sizeof(*use));
    event_uses(use, row);
    if (combo_group_has_else_if(spec, first)) return;
    condition_uses(use, row->condition, row->condition_arg);
    if (row->logic != CL_SINGLE) condition_uses(use, row->condition2, row->condition_arg2);
    if (row->logic >= CL_AND3) condition_uses(use, row->condition3, row->condition_arg3);
}

static void collect(ReuseUses *use, const ComboSpec *spec, int first, int end, const unsigned char *skip)
{
    unsigned assigned = 0;
    int i;
    memset(use, 0, sizeof(*use));
    for (i = first; i < end; ++i) {
        if (skip && skip[i]) {
            assigned = 0;
            continue;
        }
        collect_rule(use, &spec->rule[i], &assigned);
    }
}

static const char *check_names(const ComboSpec *spec)
{
    int i;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        if (!memchr(spec->var_name[i], '\0', COMBO_VAR_NAME_CAP)) return "变量名称缺少结束标记。";
    }
    return NULL;
}

static void inspect_records(const ComboPlan *source_plan, const ReuseUses *uses, ComboReuseReview *review)
{
    unsigned i;
    review->sram_records = uses->records;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i)
        review->sram_source_base[i] = (uses->records & (1u << i)) ? source_plan->records.record[i].base : 0u;
}

static const char *inspect_source(const Project *source, int row, ComboPlan *plan,
                                  ComboReuseReview *review, ReuseUses *selected)
{
    const char *error;
    int first, end;
    if (!source || source->combo.active != 1 || source->task.active)
        return "请选择已保存的组合工程。";
    if (!combo_reuse_group(&source->combo, row, &first, &end)) return "请选择源工程中的完整功能组。";
    error = check_names(&source->combo);
    if (!error) error = combo_plan(&source->combo, plan);
    if (error) return error;
    collect(selected, &source->combo, first, end, NULL);
    memset(review, 0, sizeof(*review));
    review->source_first = first;
    review->source_end = end;
    review->vars = selected->vars;
    review->clocks = selected->clock_slots;
    review->delays = selected->delays;
    review->periodic = selected->periodic;
    review->adc_sessions = selected->adc_session_commands | selected->adc_session_watches;
    inspect_records(plan, selected, review);
    return NULL;
}

const char *combo_reuse_inspect(const Project *source, int row, ComboReuseReview *review)
{
    ComboPlan plan;
    ReuseUses selected;
    if (!review) return "缺少功能组检查输出。";
    return inspect_source(source, row, &plan, review, &selected);
}

static const char *check_destination(const ComboSpec *spec)
{
    const char *error;
    int i;
    if (!spec || spec->rows < 0 || spec->rows > COMBO_LIMIT) return "目标规则数量无效。";
    error = check_names(spec);
    if (!error && spec->rows) error = combo_validate_groups(spec);
    if (error) return error;
    for (i = 0; i < spec->rows; ++i) {
        error = combo_validate_row(&spec->rule[i], spec->adc_mode);
        if (error) {
            sprintf(reuse_error, "请先修正目标第 %d 条规则。%s", i + 1, error);
            return reuse_error;
        }
    }
    return NULL;
}

static const char *bind_variables(const ComboSpec *destination, const ComboReuseBindings *binding,
                                  const ReuseUses *prior, unsigned inherited, unsigned borrowed, ComboReuseReview *review)
{
    unsigned reserved = prior->vars, mapped = 0, bit;
    int i, target, explicit_binding;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        if (destination->var_name[i][0]) reserved |= 1u << i;
    }
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        if (!(review->vars & (1u << i))) continue;
        explicit_binding = binding->var[i] != 0;
        target = explicit_binding ? binding->var[i] : i + 1;
        bit = variable(target);
        if (!bit || (bit & mapped)) {
            sprintf(reuse_error, "源变量 V%d 须绑定一个不同的目标变量 V1～V8。", i + 1);
            return reuse_error;
        }
        if (!explicit_binding && (bit & reserved) && !(borrowed & (1u << i))) {
            sprintf(reuse_error, "目标 V%d 已使用，请明确绑定源 V%d。", target, i + 1);
            return reuse_error;
        }
        if ((inherited & (1u << i)) &&
            ((!explicit_binding && !(borrowed & (1u << i))) || !(bit & prior->writes))) {
            sprintf(reuse_error, "源 V%d 依赖组外赋值或变化事件。请明确绑定到目标中已有赋值规则的变量。", i + 1);
            return reuse_error;
        }
        mapped |= bit;
        if (bit & reserved) review->shared_vars |= bit;
        review->resolved.var[i] = target;
    }
    return NULL;
}

static const char *bind_clocks(const ComboSpec *source, const ComboSpec *destination,
                               const ComboReuseBindings *binding, const ReuseUses *selected,
                               const ReuseUses *entry, const ReuseUses *prior, ComboReuseReview *review)
{
    unsigned mapped = 0, source_bit, target_bit;
    unsigned inherited = (selected->clock_consumers & ~selected->clock_starts) | entry->clock_consumers;
    int i, target, explicit_binding, first, last, target_first, target_last;
    for (i = 0; i < COMBO_AUX_CLOCKS; ++i) {
        source_bit = 1u << i;
        if (!(review->clocks & source_bit)) continue;
        explicit_binding = binding->clock[i] != 0;
        target = explicit_binding ? binding->clock[i] : i + 2;
        target_bit = clock_slot(target);
        if (!target_bit || (target_bit & mapped)) {
            sprintf(reuse_error, "源计时器 T%d 须绑定一个不同的目标 T2 或 T3。", i + 2);
            return reuse_error;
        }
        if (!explicit_binding && (target_bit & prior->clock_slots)) {
            sprintf(reuse_error, "目标 T%d 已使用，请明确绑定源 T%d。", target, i + 2);
            return reuse_error;
        }
        combo_clock_range(source, i + 2, &first, &last);
        combo_clock_range(destination, target, &target_first, &target_last);
        if (first != target_first || last != target_last) {
            sprintf(reuse_error, "源 T%d 的范围为 %d→%d 秒，目标 T%d 为 %d→%d 秒。请选择匹配的计时器。",
                    i + 2, first, last, target, target_first, target_last);
            return reuse_error;
        }
        if ((inherited & source_bit) && !(prior->clock_starts & target_bit)) {
            sprintf(reuse_error, "目标 T%d 缺少启动规则，无法提供源 T%d 的状态或到时事件。", target, i + 2);
            return reuse_error;
        }
        mapped |= target_bit;
        if (target_bit & prior->clock_slots) review->shared_clocks |= target_bit;
        review->resolved.clock[i] = target;
    }
    return NULL;
}

static int provider_matches(const ComboRule *row, unsigned provider, int slot)
{
    switch (provider) {
    case REUSE_BATCH: return row->action == CA_ADC_BATCH_START;
    case REUSE_EXTERNAL: return row->action == CA_EXT_ARM;
    case REUSE_DAC_TABLE: return row->action == CA_DAC_TABLE_START || row->action == CA_DAC_TABLE_START_REVERSE;
    default:
        if (row->arg != slot) return 0;
        if (provider == 0) return row->action == CA_DELAY_ARM || row->action == CA_DELAY_ARM_FULL;
        return row->action == CA_PERIODIC_ARM;
    }
}

static int providers_in(const ComboSpec *source, const ComboSpec *destination, unsigned provider, int slot)
{
    int i, j;
    for (i = 0; i < source->rows; ++i) {
        const ComboRule *row = &source->rule[i];
        if (!provider_matches(row, provider, slot)) continue;
        for (j = 0; j < destination->rows; ++j) {
            const ComboRule *other = &destination->rule[j];
            if (row->action == other->action && row->arg == other->arg && row->extra == other->extra) break;
        }
        if (j == destination->rows) return 0;
    }
    return 1;
}

static int same_providers(const ComboSpec *source, const ComboSpec *destination, unsigned provider, int slot)
{
    return providers_in(source, destination, provider, slot) && providers_in(destination, source, provider, slot);
}

static int same_adc_band(const ComboAdcBand *source, const ComboAdcBand *target)
{
    return source->low == target->low && source->high == target->high &&
           source->rise_samples == target->rise_samples && source->fall_samples == target->fall_samples &&
           source->initial_edges == target->initial_edges;
}

static int find_adc_session_band(const ComboSpec *spec, unsigned session, ComboAdcBand *band)
{
    int i;
    for (i = 0; i < spec->rows; ++i)
        if (spec->rule[i].event == CE_ADC_BAND &&
            combo_adc_band_decode_confirm(spec->rule[i].event_arg, band, NULL) &&
            band->session == session) return 1;
    return 0;
}

static int same_batch_cohorts(const ComboSpec *source, const ComboSpec *destination)
{
    ComboAdcBand from, to;
    unsigned session, compared = 0;
    int i;
    for (i = 0; i < source->rows; ++i) {
        const ComboRule *row = &source->rule[i];
        if (row->action != CA_ADC_BATCH_START ||
            !combo_adc_batch_decode_options(row->extra, NULL, &session) || !session ||
            (compared & (1u << (session - 1u)))) continue;
        if (!find_adc_session_band(source, session, &from) ||
            !find_adc_session_band(destination, session, &to) || !same_adc_band(&from, &to)) return 0;
        compared |= 1u << (session - 1u);
    }
    return 1;
}

static int same_slot_providers(const ComboSpec *source, const ComboSpec *destination,
                               unsigned periodic, int from, int to, const ComboReuseBindings *map)
{
    unsigned char matched[COMBO_LIMIT] = {0};
    int found, extra, i, j;
    for (i = 0; i < source->rows; ++i) {
        const ComboRule *row = &source->rule[i];
        if (!provider_matches(row, periodic, from)) continue;
        extra = row->extra;
        if (periodic && extra < 0 && map->var[-extra - 1]) extra = -map->var[-extra - 1];
        found = 0;
        for (j = 0; j < destination->rows; ++j) {
            const ComboRule *other = &destination->rule[j];
            if (other->arg != to || other->action != row->action || other->extra != extra) continue;
            matched[j] = 1;
            found = 1;
        }
        if (!found) return 0;
    }
    for (j = 0; j < destination->rows; ++j) {
        if (provider_matches(&destination->rule[j], periodic, to) && !matched[j]) return 0;
    }
    return 1;
}

static const char *bind_slots(const ComboSpec *source, const ComboSpec *destination,
                              const ComboReuseBindings *binding, const ReuseUses *selected,
                              const ReuseUses *entry, const ReuseUses *prior, const ReuseUses *outside,
                              ComboReuseReview *review)
{
    int periodic, slot, limit, to, *resolved;
    unsigned uses, arms, need, occupied, supplied, mapped, from_bit, to_bit, *shared;
    const int *request;
    const char *name;
    for (periodic = 0; periodic < 2; ++periodic) {
        limit = periodic ? COMBO_PERIODIC_SLOTS : COMBO_DELAY_SLOTS;
        name = periodic ? "周期槽" : "延时槽";
        request = periodic ? binding->periodic : binding->delay;
        resolved = periodic ? review->resolved.periodic : review->resolved.delay;
        shared = periodic ? &review->shared_periodic : &review->shared_delays;
        uses = periodic ? selected->periodic : selected->delays;
        arms = periodic ? selected->periodic_arms : selected->delay_arms;
        supplied = periodic ? prior->periodic_arms : prior->delay_arms;
        occupied = periodic ? prior->periodic : prior->delays;
        need = periodic ? ((selected->periodic_consumers & ~arms) | entry->periodic_consumers |
                           (selected->periodic_states & (~arms | outside->periodic_arms))) :
                          ((selected->delay_consumers & ~arms) | entry->delay_consumers |
                           (selected->delay_states & (~arms | outside->delay_arms)));
        mapped = 0u;
        for (slot = 1; slot <= limit; ++slot) {
            from_bit = slot_bit(slot, 1, limit);
            if (!(uses & from_bit)) continue;
            to = request[slot - 1] ? request[slot - 1] : slot;
            to_bit = slot_bit(to, 1, limit);
            if (!to_bit || (to_bit & mapped)) {
                sprintf(reuse_error, "源%s %d 须绑定到一个独立的目标槽 1～%d。", name, slot, limit);
                return reuse_error;
            }
            if ((from_bit & arms) && (to_bit & occupied)) {
                sprintf(reuse_error, "目标%s %d 已被使用。源组启动的槽位须绑定到空闲槽。", name, to);
                return reuse_error;
            }
            if ((from_bit & need) && (!(to_bit & supplied) ||
                !same_slot_providers(source, destination, (unsigned)periodic, slot, to, &review->resolved))) {
                sprintf(reuse_error, "目标%s %d 缺少与源组匹配的%s。", name, to,
                        periodic ? "周期配置" : "启动时长及模式");
                return reuse_error;
            }
            mapped |= to_bit;
            *shared |= to_bit & occupied;
            resolved[slot - 1] = to;
        }
    }
    return NULL;
}

static const char *check_state_controls(const ReuseUses *selected, const ReuseUses *outside,
                                        const ReuseUses *prior, const ComboReuseReview *review)
{
    unsigned mask, bit, mapped;
    const char *missing;
    int periodic, slot, limit, to;
    for (periodic = 0; periodic < 2; ++periodic) {
        mask = periodic ? selected->periodic_states : selected->delay_states;
        limit = periodic ? COMBO_PERIODIC_SLOTS : COMBO_DELAY_SLOTS;
        for (slot = 1; slot <= limit; ++slot) {
            bit = slot_bit(slot, 1, limit);
            if (!(mask & bit)) continue;
            to = periodic ? review->resolved.periodic[slot - 1] : review->resolved.delay[slot - 1];
            mapped = slot_bit(to, 1, limit);
            missing = NULL;
            if (periodic) {
                if ((outside->periodic_pauses & bit) && !(prior->periodic_pauses & mapped)) missing = "暂停";
                else if ((outside->periodic_resumes & bit) && !(prior->periodic_resumes & mapped)) missing = "恢复";
                else if ((outside->periodic_cancels & bit) && !(prior->periodic_cancels & mapped)) missing = "取消";
            } else if ((outside->delay_cancels & bit) && !(prior->delay_cancels & mapped)) missing = "取消";
            if (missing) {
                sprintf(reuse_error, "目标%s %d 缺少源组外的%s规则。该状态条件依赖这些动作。",
                        periodic ? "周期槽" : "延时槽", to, missing);
                return reuse_error;
            }
        }
    }
    return NULL;
}

static const char *check_resources(const ComboSpec *source, const ComboSpec *destination,
                                   const ReuseUses *selected, const ReuseUses *entry, const ReuseUses *prior)
{
    unsigned resources = selected->resources;
    unsigned inherited = (selected->consumes & ~selected->provides) | entry->consumes;
    unsigned missing = inherited & ~prior->provides;
    if ((resources & REUSE_T1) &&
        (source->timer_first != destination->timer_first || source->timer_last != destination->timer_last))
        return "源组引用 T1，起止秒数与目标 T1 不同。请先核对计时范围。";
    if ((resources & REUSE_ADC) && (source->adc_mode != destination->adc_mode ||
                                   source->adc_timeout_ms != destination->adc_timeout_ms))
        return "源组所用 ADC 模式或超时与目标不同。请先在目标硬件页核对对应设置。";
    if ((resources & REUSE_WORD_SRAM) && (source->sram_offset != destination->sram_offset ||
                                         source->sram_words != destination->sram_words))
        return "源组引用原有 SRAM 字区，目标的偏移或字数不同。";
    if ((resources & REUSE_DAC_TABLE) && (source->dac_sample_count != destination->dac_sample_count ||
        memcmp(source->dac_samples, destination->dac_samples, source->dac_sample_count)))
        return "源组使用不同的 DAC 样点表。请先在目标配置相同样点。";
    if (missing & PROVIDE_ADC_START) return "目标缺少启动 ADC 的规则，无法提供采样和超时事件。";
    if (missing & (PROVIDE_TIMER_START | PROVIDE_TIMER_STEP)) return "目标缺少 T1 的启动或步进规则。";
    if (missing & PROVIDE_SRAM_VERIFY) return "目标缺少 SRAM 写入回读校验规则。";
    if (missing & PROVIDE_BATCH_START) return "目标缺少 ADC 开始收集规则。";
    if (missing & (PROVIDE_DAC_START | PROVIDE_DAC_STEP)) return "目标缺少 DAC 样点表的启动或推进规则。";
    if (missing & PROVIDE_EXTERNAL_ARM) return "目标缺少 8254 外部脉冲计数的启动规则。";
    if ((inherited & PROVIDE_EXTERNAL_ARM) && !same_providers(source, destination, REUSE_EXTERNAL, 0))
        return "目标外部计数的脉冲源或次数与源组不同。";
    if ((inherited & PROVIDE_BATCH_START) && !same_providers(source, destination, REUSE_BATCH, 0))
        return "目标 ADC 批次的样本数或收集模式与源组不同。";
    if ((inherited & PROVIDE_BATCH_START) && !same_batch_cohorts(source, destination))
        return "目标 ADC 批次绑定的确认会话配置与源组不同。";
    if ((inherited & PROVIDE_DAC_START) && !same_providers(source, destination, REUSE_DAC_TABLE, 0))
        return "目标 DAC 表播放的方向、轮数或结束值与源组不同。";
    return NULL;
}

static const char *bind_records(const ComboPlan *source_plan, const ComboSpec *destination,
                                const ReuseUses *selected, const ReuseUses *prior,
                                const ComboReuseBindings *request, ComboReuseReview *review)
{
    ComboSramLayout layout;
    const char *error;
    unsigned from_bit, to_bit, mapped = 0u;
    int i, target, packed_arg, packed_extra;
    if (!selected->records) return NULL;
    memset(&layout, 0, sizeof(layout));
    for (i = 0; i < destination->rows; ++i) {
        const ComboRule *row = &destination->rule[i];
        if (row->action != CA_SRAM_RECORD_DEFINE) continue;
        error = combo_sram_record_define(&layout, row->arg, row->extra);
        if (error) return error;
    }
    for (i = 0; i < (int)COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *a = &source_plan->records.record[i], *b;
        ComboSramRecord expected;
        from_bit = 1u << i;
        if (!(selected->records & from_bit)) continue;
        target = request->sram_record[i] ? request->sram_record[i] : i + 1;
        to_bit = slot_bit(target, 1, COMBO_SRAM_RECORDS);
        if (!to_bit || (mapped & to_bit)) {
            sprintf(reuse_error, "源 SRAM R%d 须绑定到不同的目标记录 R1～R%u。", i + 1, COMBO_SRAM_RECORDS);
            return reuse_error;
        }
        expected = *a;
        if (request->sram_explicit_offsets & from_bit) {
            if (request->sram_offset[i] < 0 || (unsigned)request->sram_offset[i] >= COMBO_SRAM_BYTES) {
                sprintf(reuse_error, "源 SRAM R%d 的目标偏移须在 0000H～3FFFH。", i + 1);
                return reuse_error;
            }
            expected.base = (unsigned)request->sram_offset[i];
            error = combo_sram_record_pack((unsigned)target, &expected, &packed_arg, &packed_extra);
            if (error) return error;
        }
        b = &layout.record[target - 1];
        if ((selected->definitions & from_bit) && (prior->definitions & to_bit)) {
            sprintf(reuse_error, "目标已定义 SRAM R%d。请使用现有定义或先分配新的记录区。", target);
        } else if (!(selected->definitions & from_bit) && !b->count) {
            sprintf(reuse_error, "目标缺少 SRAM R%d 定义。请先添加与来源相同的记录布局。", target);
        } else if (!(selected->definitions & from_bit) &&
                   (expected.base != b->base || expected.count != b->count ||
                    expected.stride != b->stride || expected.width != b->width)) {
            sprintf(reuse_error, "目标 SRAM R%d 的地址、条数、步长或宽度与源组不同。", target);
        } else if ((selected->valid_consumers & from_bit) &&
                   !(selected->record_writes & from_bit) && !(prior->record_writes & to_bit)) {
            sprintf(reuse_error, "目标 SRAM R%d 缺少写入来源，无法提供有效记录。", target);
        } else {
            mapped |= to_bit;
            review->resolved.sram_record[i] = target;
            review->resolved.sram_offset[i] = (int)expected.base;
            review->resolved.sram_explicit_offsets |= request->sram_explicit_offsets & from_bit;
            review->shared_sram_records |= prior->records & to_bit;
            continue;
        }
        return reuse_error;
    }
    return NULL;
}

static const char *bind_adc_sessions(const ReusePlan *plan, const ComboSpec *destination,
                                     const ComboReuseBindings *request, ComboReuseReview *review)
{
    const ComboAdcBandPlan *adc = &plan->original.adc_bands;
    const ReuseUses *selected = &plan->selected, *prior = &plan->prior;
    unsigned touched = review->adc_sessions;
    unsigned needed_arms = (touched & ~selected->adc_session_arms) |
        plan->entry.adc_session_watches;
    unsigned target_used = prior->adc_session_commands | prior->adc_session_watches;
    unsigned from, bit, to_bit, index, mapped = 0u;
    unsigned reverse[COMBO_ADC_BAND_SESSION_LIMIT] = {0};
    int i, to;
    if (!touched) return NULL;
    for (from = 1u; from <= COMBO_ADC_BAND_SESSION_LIMIT; ++from) {
        bit = 1u << (from - 1u);
        if (!(touched & bit)) continue;
        to = request->adc_session[from - 1u] ? request->adc_session[from - 1u] : (int)from;
        to_bit = slot_bit(to, 1, COMBO_ADC_BAND_SESSION_LIMIT);
        if (!to_bit || (mapped & to_bit)) {
            sprintf(reuse_error, "源 ADC 确认会话 %u 须绑定到不同的目标会话 1～%u。", from,
                    COMBO_ADC_BAND_SESSION_LIMIT);
            return reuse_error;
        }
        if (!(selected->adc_session_watches & bit) && !(prior->adc_session_watches & to_bit)) {
            sprintf(reuse_error, "目标缺少 ADC 确认会话 %d 的阈值规则。", to);
            return reuse_error;
        }
        if ((needed_arms & bit) && !(prior->adc_session_arms & to_bit)) {
            sprintf(reuse_error, "目标缺少 ADC 确认会话 %d 的启动规则。", to);
            return reuse_error;
        }
        mapped |= to_bit;
        review->shared_adc_sessions |= target_used & to_bit;
        review->resolved.adc_session[from - 1u] = to;
        reverse[to - 1] = from;
    }
    for (i = 0; i < destination->rows; ++i) {
        const ComboRule *row = &destination->rule[i];
        ComboAdcBand target;
        const ComboAdcBand *source;
        if (row->event != CE_ADC_BAND || !combo_adc_band_decode_confirm(row->event_arg, &target, NULL) ||
            !target.session || !reverse[target.session - 1u]) continue;
        index = combo_adc_band_session_index(adc, reverse[target.session - 1u]);
        if (index == COMBO_ADC_BAND_LIMIT) return "源 ADC 确认会话缺少阈值配置。";
        source = &adc->band[index];
        if (same_adc_band(source, &target)) continue;
        sprintf(reuse_error, "目标 ADC 确认会话 %u 的阈值、确认次数或首次触发与源组不同。", (unsigned)target.session);
        return reuse_error;
    }
    return NULL;
}

static void copy_unused_names(ComboSpec *draft, const ComboSpec *source, const ComboReuseReview *review)
{
    int i, j, target;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        const char *name = source->var_name[i];
        target = review->resolved.var[i];
        if (!target || !*name || (review->shared_vars & variable(target))) continue;
        for (j = 0; j < COMBO_VAR_LIMIT; ++j) {
            if (!strcmp(name, draft->var_name[j])) break;
        }
        if (j == COMBO_VAR_LIMIT) memcpy(draft->var_name[target - 1], name, COMBO_VAR_NAME_CAP);
    }
}

static int key_event(int event)
{
    return event == CE_KEY || event == CE_KEY_ANY || combo_gesture_event_kind(event) != 0;
}

static int event_overlap(const ComboRule *left, const ComboRule *right)
{
    unsigned left_edges, right_edges;
    if (combo_group_member(left->event) || combo_group_member(right->event)) return 0;
    if (key_event(left->event) && key_event(right->event))
        return left->event == CE_KEY_ANY || right->event == CE_KEY_ANY ||
               (left->event_arg & 15) == (right->event_arg & 15);
    if (left->event != right->event) return 0;
    if (left->event == CE_SWITCH_CHANGED) return (left->event_arg & right->event_arg) != 0;
    if (left->event == CE_ADC_BAND) {
        /* A sufficiently large move may cross several bands in the same direction. */
        return combo_adc_band_decode(left->event_arg, NULL, NULL, &left_edges) &&
            combo_adc_band_decode(right->event_arg, NULL, NULL, &right_edges) && (left_edges & right_edges);
    }
    return left->event_arg == right->event_arg;
}

static void write_irq(TaskWriter *writer, const char *name, int original, int current)
{
    if (current != 6 && current != 7) return;
    task_write(writer, "  %s → MIR%d", name, current);
    if ((original == 6 || original == 7) && original != current)
        task_write(writer, "（源工程 MIR%d）", original);
    task_write(writer, "\n");
}

static void write_moved_irq(TaskWriter *writer, const char *name, int before, int after)
{
    if ((before == 6 || before == 7) && (after == 6 || after == 7) && before != after)
        task_write(writer, "  目标原有 %s 走 MIR%d，合并后自动分配为 MIR%d。请核对实验箱连线。\n",
                   name, before, after);
}

static const char *band_direction(unsigned edges)
{
    if (edges == COMBO_ADC_BAND_RISE) return "上穿";
    if (edges == COMBO_ADC_BAND_FALL) return "下穿";
    return "上穿或下穿";
}

static void write_band(TaskWriter *writer, int argument)
{
    ComboAdcBand band;
    unsigned edges, first;
    if (!combo_adc_band_decode_confirm(argument, &band, &edges)) return;
    if (band.session) task_write(writer, "  ADC 确认会话 %u。\n", (unsigned)band.session);
    task_write(writer, "  ADC 阈值 %u～%u，方向 %s。", (unsigned)band.low, (unsigned)band.high, band_direction(edges));
    if (band.rise_samples == 1 && band.fall_samples == 1 && !band.initial_edges) {
        task_write(writer, "首个有效边界样本用于建立初始侧。\n");
        return;
    }
    first = band.initial_edges & edges;
    task_write(writer, "上侧连续 %u 次、下侧连续 %u 次确认。\n",
               (unsigned)band.rise_samples, (unsigned)band.fall_samples);
    if (first) task_write(writer, "  首次确认允许触发本组的%s动作。\n", band_direction(first));
    else task_write(writer, "  首次确认建立初始侧。\n");
}

static void write_report(TaskWriter *writer, const ComboSpec *source, const ComboSpec *destination,
                         const ComboSpec *draft, const ComboPlan *source_plan, const Project *built,
                         const ReusePlan *plan, const ComboReuseReview *review,
                         const ComboReuseSetReview *set)
{
    int i, j, mapped, shown = 0, next = review->target_first;
    char state[COMBO_RUNTIME_STATE_TEXT_CAP];
    ComboPlan old_plan;
    const ReuseUses *selected = &plan->selected, *prior = &plan->prior;
    if (set && set->group_count > 1)
        task_write(writer, "来源 %d 组共 %d 条规则 · 目标规则 %d～%d\n",
                   set->group_count, set->row_count, review->target_first + 1, review->target_end);
    else task_write(writer, "来源规则 %d～%d · 目标规则 %d～%d\n",
                    review->source_first + 1, review->source_end, review->target_first + 1, review->target_end);
    for (i = review->source_first; i < review->source_end; ++i) {
        const ComboRule *row = &source->rule[i];
        if (!plan->rows[i]) continue;
        if (set && set->group_count > 1 && set->groups[i]) {
            const int end = combo_group_end(source, i, NULL);
            task_write(writer, "  %s组 %d～%d → 目标 %d～%d\n",
                       set->groups[i] == COMBO_REUSE_GROUP_SELECTED ? "所选" : "依赖",
                       i + 1, end, next + 1, next + end - i);
        }
        ++next;
        task_write(writer, "  源第 %d 条 · %s → %s\n", i + 1,
                   combo_event_name(row->event), combo_action_name(row->action));
        if (combo_runtime_state_format(state, row->condition, row->condition_arg))
            task_write(writer, "    状态条件  %s\n", state);
        if (row->logic != CL_SINGLE && combo_runtime_state_format(state, row->condition2, row->condition_arg2))
            task_write(writer, "    状态条件  %s\n", state);
        if (row->logic >= CL_AND3 && combo_runtime_state_format(state, row->condition3, row->condition_arg3))
            task_write(writer, "    状态条件  %s\n", state);
    }
    if (review->vars || review->clocks || review->delays || review->periodic ||
        review->adc_sessions || review->sram_records)
        task_write(writer, "\n资源绑定\n");
    for (i = 0; i < COMBO_VAR_LIMIT; ++i) {
        mapped = review->resolved.var[i];
        if (!mapped) continue;
        task_write(writer, "  源 V%d", i + 1);
        if (source->var_name[i][0]) task_write(writer, "（%s）", source->var_name[i]);
        task_write(writer, " → 目标 V%d", mapped);
        if (draft->var_name[mapped - 1][0]) task_write(writer, "（%s）", draft->var_name[mapped - 1]);
        if (review->shared_vars & variable(mapped)) task_write(writer, "，与现有规则或变量名称共享");
        task_write(writer, "\n");
    }
    for (i = 0; i < COMBO_AUX_CLOCKS; ++i) {
        mapped = review->resolved.clock[i];
        if (!mapped) continue;
        task_write(writer, "  源 T%d → 目标 T%d%s\n", i + 2, mapped,
                   review->shared_clocks & clock_slot(mapped) ? "，与现有计时规则共享" : "");
    }
    for (i = 0; i < (int)COMBO_DELAY_SLOTS; ++i) {
        mapped = review->resolved.delay[i];
        if (mapped) task_write(writer, "  源延时槽 %d → 目标延时槽 %d%s\n", i + 1, mapped,
                               review->shared_delays & slot_bit(mapped, 1, COMBO_DELAY_SLOTS) ? "，匹配现有启动规则" : "");
    }
    for (i = 0; i < (int)COMBO_PERIODIC_SLOTS; ++i) {
        mapped = review->resolved.periodic[i];
        if (mapped) task_write(writer, "  源周期槽 %d → 目标周期槽 %d%s\n", i + 1, mapped,
                               review->shared_periodic & slot_bit(mapped, 1, COMBO_PERIODIC_SLOTS) ? "，匹配现有启动规则" : "");
    }
    for (i = 0; i < (int)COMBO_ADC_BAND_SESSION_LIMIT; ++i) {
        mapped = review->resolved.adc_session[i];
        if (mapped) task_write(writer, "  源 ADC 确认会话 %d → 目标 ADC 确认会话 %d%s\n", i + 1, mapped,
                               review->shared_adc_sessions & slot_bit(mapped, 1, COMBO_ADC_BAND_SESSION_LIMIT) ?
                               "，与现有会话共享" : "");
    }
    for (i = 0; i < (int)COMBO_SRAM_RECORDS; ++i) {
        mapped = review->resolved.sram_record[i];
        if (mapped) task_write(writer, "  源 SRAM R%d → 目标 SRAM R%d%s\n", i + 1, mapped,
                               review->shared_sram_records & slot_bit(mapped, 1, COMBO_SRAM_RECORDS) ?
                               "，与现有布局共享" : "");
        if (review->resolved.sram_explicit_offsets & (1u << i))
            task_write(writer, "    起点 8000:%04XH → 8000:%04XH\n", review->sram_source_base[i],
                       (unsigned)review->resolved.sram_offset[i]);
    }
    if (selected->records) task_write(writer, "  SRAM 记录编号与布局已核对。\n");
    if (review->resolved.sram_explicit_offsets)
        task_write(writer, "  原始地址回放断言仍读取指定偏移，核对其中的物理地址。\n");
    if (selected->resources & REUSE_DAC_TABLE) task_write(writer, "  已核对现有 DAC 样点表。\n");
    if (selected->resources & REUSE_ADC) task_write(writer, "  已核对 ADC 转换模式与超时。\n");
    for (i = review->target_first; i < review->target_end; ++i)
        if (draft->rule[i].event == CE_ADC_BAND) write_band(writer, draft->rule[i].event_arg);
    if (selected->resources & REUSE_T1) task_write(writer, "  已核对 T1 起止秒数。\n");
    if (selected->resources & prior->resources)
        task_write(writer, "  源组和现有规则使用共同设备或全局状态，核对执行顺序。\n");
    for (i = 0; i < destination->rows; ++i) {
        for (j = review->target_first; j < review->target_end; ++j)
            if (event_overlap(&draft->rule[j], &destination->rule[i])) break;
        if (j == review->target_end) continue;
        if (!shown) task_write(writer, "\n与目标触发条件可能重叠的规则");
        task_write(writer, "%s %d", shown ? "、" : "", i + 1);
        shown = 1;
    }
    if (shown) task_write(writer, "。同一事件中，目标原有规则先执行。\n");
    task_write(writer, "\n沿用目标硬件配置\n");
    task_write(writer, "  8255 IOY%d，8254 IOY%d，ADC IOY%d，DAC IOY%d。\n",
               destination->io[0], destination->io[1], destination->io[2], destination->io[3]);
    if (memcmp(source->io, destination->io, sizeof(source->io)))
        task_write(writer, "  源工程 IOY 顺序为 %d、%d、%d、%d。\n",
                   source->io[0], source->io[1], source->io[2], source->io[3]);
    write_irq(writer, "8254 OUT0", source_plan->wire.pit_irq, built->wire.pit_irq);
    write_irq(writer, "ADC EOC", source_plan->wire.adc_irq, built->wire.adc_irq);
    write_irq(writer, "KK1+", source_plan->wire.kk1_irq, built->wire.kk1_irq);
    write_irq(writer, "KK2+", source_plan->wire.kk2_irq, built->wire.kk2_irq);
    if (destination->rows && !combo_plan(destination, &old_plan)) {
        write_moved_irq(writer, "8254 OUT0", old_plan.wire.pit_irq, built->wire.pit_irq);
        write_moved_irq(writer, "ADC EOC", old_plan.wire.adc_irq, built->wire.adc_irq);
        write_moved_irq(writer, "KK1+", old_plan.wire.kk1_irq, built->wire.kk1_irq);
        write_moved_irq(writer, "KK2+", old_plan.wire.kk2_irq, built->wire.kk2_irq);
    }
}

static const char *apply_reuse(const ComboSpec *source, const ComboSpec *destination,
                               const ComboReuseBindings *bindings, ComboSpec *candidate,
                               const ReusePlan *plan, ComboReuseReview *review,
                               const ComboReuseSetReview *set, char *report, size_t capacity)
{
    ComboReuseBindings request = {0};
    ComboSpec draft;
    Project *built;
    TaskWriter writer;
    const char *error;
    int i;
    if (bindings) request = *bindings;
    if (review->target_end > COMBO_LIMIT) return "目标规则容量不足。请先腾出所需行数。";
    if (plan->selected.manual) return "此组调用了手写子程序。手写主体包含独立变量和标签，请手工重建该组。";
    error = bind_variables(destination, &request, &plan->prior, plan->inherited, plan->borrowed_vars, review);
    if (!error) error = bind_clocks(source, destination, &request, &plan->selected, &plan->entry, &plan->prior, review);
    if (!error) error = check_resources(source, destination, &plan->selected, &plan->entry, &plan->prior);
    if (!error) error = bind_slots(source, destination, &request, &plan->selected, &plan->entry,
                                  &plan->prior, &plan->outside, review);
    if (!error) error = check_state_controls(&plan->selected, &plan->outside, &plan->prior, review);
    if (!error) error = bind_records(&plan->original, destination, &plan->selected, &plan->prior, &request, review);
    if (!error) error = bind_adc_sessions(plan, destination, &request, review);
    if (error) return error;

    draft = *destination;
    draft.active = 1;
    for (i = review->source_first; i < review->source_end; ++i) {
        ComboRule *imported;
        if (!plan->rows[i]) continue;
        imported = &draft.rule[draft.rows++];
        *imported = source->rule[i];
        remap_row(&review->resolved, imported);
    }
    copy_unused_names(&draft, source, review);
    built = (Project *)malloc(sizeof(*built));
    if (!built) return "可用内存不足，无法验证导入。";
    error = combo_build(&draft, built);
    if (!error && report && capacity) {
        task_writer_init(&writer, report, capacity);
        write_report(&writer, source, destination, &draft, &plan->original, built, plan, review, set);
        if (!writer.ok) error = "预览报告空间不足。";
    }
    free(built);
    if (error) return error;
    *candidate = draft;
    return NULL;
}

const char *combo_reuse_preview(const Project *source, int row, const ComboSpec *destination,
                                const ComboReuseBindings *bindings, ComboSpec *candidate,
                                ComboReuseReview *review, char *report, size_t capacity)
{
    ComboReuseReview local_review;
    ReusePlan plan;
    const ComboRule *anchor;
    const char *error;
    int count;
    if (report && capacity) report[0] = '\0';
    if (!source || !destination || !candidate || candidate == destination || candidate == &source->combo)
        return "预览须使用独立的来源、目标规则和输出缓冲区。";
    if (!review) review = &local_review;
    error = inspect_source(source, row, &plan.original, review, &plan.selected);
    if (!error) error = check_destination(destination);
    if (error) return error;
    count = review->source_end - review->source_first;
    review->target_first = destination->rows;
    review->target_end = destination->rows + count;
    memset(plan.rows, 0, sizeof(plan.rows));
    memset(plan.rows + review->source_first, 1, (size_t)count);
    collect(&plan.prior, destination, 0, destination->rows, NULL);
    collect(&plan.outside, &source->combo, 0, source->combo.rows, plan.rows);
    anchor = &source->combo.rule[review->source_first];
    entry_uses(&plan.entry, &source->combo, review->source_first);
    plan.inherited = plan.selected.inputs & plan.outside.writes;
    plan.borrowed_vars = 0u;
    if (anchor->event == CE_VAR_CHANGED) plan.inherited |= variable(anchor->event_arg);
    return apply_reuse(&source->combo, destination, bindings, candidate, &plan, review, NULL, report, capacity);
}

enum ReuseDependency {
    DEP_DEVICE, DEP_CLOCK, DEP_DELAY, DEP_PERIODIC, DEP_SESSION_ARM, DEP_VARIABLE,
    DEP_RECORD_LAYOUT, DEP_RECORD_VALUE, DEP_DELAY_CANCEL,
    DEP_PERIODIC_PAUSE, DEP_PERIODIC_RESUME, DEP_PERIODIC_CANCEL, DEP_SESSION_WATCH, DEP_COUNT
};

typedef struct {
    const ComboSpec *source;
    ComboReuseSetReview *review;
    int end[COMBO_LIMIT];
    ReuseUses group[COMBO_LIMIT], entry[COMBO_LIMIT];
    unsigned target[DEP_COUNT];
    unsigned target_vars;
} ReuseSet;

static unsigned supplied(const ReuseUses *use, int kind)
{
    switch (kind) {
    case DEP_DEVICE: return use->provides;
    case DEP_CLOCK: return use->clock_starts;
    case DEP_DELAY: return use->delay_arms;
    case DEP_PERIODIC: return use->periodic_arms;
    case DEP_SESSION_ARM: return use->adc_session_arms;
    case DEP_VARIABLE: return use->writes;
    case DEP_RECORD_LAYOUT: return use->definitions;
    case DEP_RECORD_VALUE: return use->record_writes;
    case DEP_DELAY_CANCEL: return use->delay_cancels;
    case DEP_PERIODIC_PAUSE: return use->periodic_pauses;
    case DEP_PERIODIC_RESUME: return use->periodic_resumes;
    case DEP_PERIODIC_CANCEL: return use->periodic_cancels;
    case DEP_SESSION_WATCH: return use->adc_session_watches;
    }
    return 0u;
}

static unsigned entry_mask(const ReuseUses *entry, const ComboRule *row, int kind)
{
    switch (kind) {
    case DEP_DEVICE: return entry->consumes;
    case DEP_CLOCK: return entry->clock_consumers;
    case DEP_DELAY: return entry->delay_consumers;
    case DEP_PERIODIC: return entry->periodic_consumers;
    case DEP_SESSION_ARM: return entry->adc_session_watches;
    case DEP_VARIABLE: return row->event == CE_VAR_CHANGED ? variable(row->event_arg) : 0u;
    }
    return 0u;
}

static unsigned entry_requires(const ReuseSet *set, int first, int kind)
{
    return entry_mask(&set->entry[first], &set->source->rule[first], kind);
}

static unsigned source_slots(unsigned target, const int *map, int first, int limit, int explicit_only)
{
    unsigned source = 0u;
    int i, slot;
    for (i = 0; i < limit; ++i) {
        slot = map[i] ? map[i] : explicit_only ? 0 : i + first;
        if (slot_bit(slot, first, limit) & target) source |= 1u << i;
    }
    return source;
}

enum { BRANCH_TRUE = 1u, BRANCH_FALSE = 2u, BRANCH_BOTH = 3u };

static unsigned runtime_condition_options(int condition, int argument, const unsigned *available,
                                          unsigned *missing_delay, unsigned *missing_periodic)
{
    unsigned slot, state, bit;
    int negate, kind;
    if (condition == CC_ALWAYS) return BRANCH_TRUE;
    if (!combo_runtime_state_unpack(condition, argument, &slot, &state, &negate)) return BRANCH_BOTH;
    kind = condition == CC_DELAY_STATE ? DEP_DELAY : DEP_PERIODIC;
    bit = 1u << (slot - 1u);
    if (available[kind] & bit) return BRANCH_BOTH;
    if (kind == DEP_DELAY) *missing_delay |= bit;
    else *missing_periodic |= bit;
    return (state == 0u) != negate ? BRANCH_TRUE : BRANCH_FALSE;
}

static unsigned branch_and(unsigned a, unsigned b)
{
    return ((a & b) & BRANCH_TRUE) | ((a | b) & BRANCH_FALSE);
}

static unsigned branch_or(unsigned a, unsigned b)
{
    return ((a | b) & BRANCH_TRUE) | ((a & b) & BRANCH_FALSE);
}

static unsigned runtime_guard_options(const ComboRule *row, const unsigned *available, unsigned *missing)
{
    unsigned delays = 0, periods = 0;
    unsigned first, second = BRANCH_TRUE, third = BRANCH_TRUE, options;
    first = runtime_condition_options(row->condition, row->condition_arg, available, &delays, &periods);
    if (row->logic != CL_SINGLE)
        second = runtime_condition_options(row->condition2, row->condition_arg2, available, &delays, &periods);
    if (row->logic >= CL_AND3)
        third = runtime_condition_options(row->condition3, row->condition_arg3, available, &delays, &periods);
    switch (row->logic) {
    case CL_AND: options = branch_and(first, second); break;
    case CL_OR: options = branch_or(first, second); break;
    case CL_AND3: options = branch_and(branch_and(first, second), third); break;
    case CL_OR3: options = branch_or(branch_or(first, second), third); break;
    case CL_A_AND_GROUP: options = branch_and(first, branch_or(second, third)); break;
    case CL_A_OR_GROUP: options = branch_or(first, branch_and(second, third)); break;
    case CL_GROUP_AND_C: options = branch_and(branch_or(first, second), third); break;
    case CL_GROUP_OR_C: options = branch_or(branch_and(first, second), third); break;
    default: options = first; break;
    }
    if (!(options & BRANCH_TRUE) && missing) {
        missing[DEP_DELAY] |= delays;
        missing[DEP_PERIODIC] |= periods;
    }
    return options;
}

static int repeated_predicate(const ComboSpec *spec, int first, int arm)
{
    const ComboRule *test = &spec->rule[arm];
    int i;
    for (i = first; i < arm; i = combo_branch_end(spec, i)) {
        const ComboRule *prior = &spec->rule[i];
        if (prior->logic != test->logic || prior->condition != test->condition ||
            prior->condition_arg != test->condition_arg) continue;
        if (test->logic != CL_SINGLE && (prior->condition2 != test->condition2 ||
            prior->condition_arg2 != test->condition_arg2)) continue;
        if (test->logic >= CL_AND3 && (prior->condition3 != test->condition3 ||
            prior->condition_arg3 != test->condition_arg3)) continue;
        return 1;
    }
    return 0;
}

static unsigned first_match_arms(const ComboSpec *spec, int first, int end,
                                 const unsigned *available, unsigned *missing)
{
    unsigned skipped[DEP_PERIODIC + 1] = {0};
    unsigned arms = 0, options, bit = 1u;
    int arm;
    for (arm = first; arm < end; arm = combo_branch_end(spec, arm), bit <<= 1u) {
        const ComboRule *row = &spec->rule[arm];
        /* Reaching this predicate means every earlier predicate tested false. */
        if (row->event != CE_ELSE && repeated_predicate(spec, first, arm)) continue;
        options = row->event == CE_ELSE ? BRANCH_TRUE : runtime_guard_options(row, available, skipped);
        if (options & BRANCH_TRUE) arms |= bit;
        if (!(options & BRANCH_FALSE)) break;
    }
    if (!arms && missing) {
        missing[DEP_DELAY] |= skipped[DEP_DELAY];
        missing[DEP_PERIODIC] |= skipped[DEP_PERIODIC];
    }
    return arms;
}

static void supply_arms(const ComboSpec *spec, int first, int end, unsigned arms,
                        unsigned available[DEP_COUNT])
{
    ReuseUses use;
    int arm, next, kind;
    for (arm = first; arm < end && arms; arm = next, arms >>= 1u) {
        next = combo_branch_end(spec, arm);
        if (!(arms & 1u)) continue;
        collect(&use, spec, arm, next, NULL);
        for (kind = 0; kind < DEP_COUNT; ++kind) available[kind] |= supplied(&use, kind);
    }
}

static void trace_seeds(const ComboSpec *spec, const unsigned char *groups,
                        const ReuseUses *group_uses, unsigned available[DEP_COUNT],
                        unsigned missing[DEP_VARIABLE + 1])
{
    unsigned char ready[COMBO_LIMIT] = {0};
    ReuseUses event, group;
    int i, end, otherwise, kind, changed, alternative;
    unsigned options;
    do {
        changed = 0;
        for (i = 0; i < spec->rows; i = end) {
            const ComboRule *row = &spec->rule[i];
            const ReuseUses *use;
            end = combo_group_end(spec, i, &otherwise);
            if (groups && !groups[i]) continue;
            alternative = combo_group_has_else_if(spec, i);
            if (!alternative && ready[i] == BRANCH_BOTH) continue;
            memset(&event, 0, sizeof(event));
            event_uses(&event, row);
            for (kind = DEP_DEVICE; kind <= DEP_VARIABLE; ++kind)
                if (entry_mask(&event, row, kind) & ~available[kind]) break;
            if (kind <= DEP_VARIABLE) continue;
            if (alternative) {
                options = first_match_arms(spec, i, end, available, NULL) & ~ready[i];
                if (options) {
                    ready[i] |= (unsigned char)options;
                    changed = 1;
                    supply_arms(spec, i, end, options, available);
                }
                continue;
            }
            options = runtime_guard_options(row, available, NULL);
            if (otherwise < 0) options &= BRANCH_TRUE;
            if (!(options & ~ready[i])) continue;
            ready[i] = (unsigned char)options;
            changed = 1;
            use = group_uses ? &group_uses[i] : &group;
            if (!group_uses || (otherwise >= 0 && options != BRANCH_BOTH)) {
                collect(&group, spec, options & BRANCH_TRUE ? i : otherwise,
                        otherwise >= 0 && options == BRANCH_TRUE ? otherwise : end, NULL);
                use = &group;
            }
            for (kind = 0; kind < DEP_COUNT; ++kind) available[kind] |= supplied(use, kind);
        }
    } while (changed);
    if (!missing) return;
    memset(missing, 0, (DEP_VARIABLE + 1u) * sizeof(*missing));
    for (i = 0; i < spec->rows; i = end) {
        const ComboRule *row = &spec->rule[i];
        end = combo_group_end(spec, i, NULL);
        if ((groups && !groups[i]) || ready[i]) continue;
        memset(&event, 0, sizeof(event));
        event_uses(&event, row);
        for (kind = DEP_DEVICE; kind <= DEP_VARIABLE; ++kind)
            missing[kind] |= entry_mask(&event, row, kind) & ~available[kind];
        if (combo_group_has_else_if(spec, i)) first_match_arms(spec, i, end, available, missing);
        else runtime_guard_options(row, available, missing);
    }
}

static void set_target_providers(ReuseSet *set, const ComboSpec *destination,
                                 const ReuseUses *prior, const ComboReuseBindings *map)
{
    unsigned ready[DEP_COUNT] = {0};
    trace_seeds(destination, NULL, NULL, ready, NULL);
    set->target[DEP_DEVICE] = ready[DEP_DEVICE];
    set->target[DEP_CLOCK] = source_slots(ready[DEP_CLOCK], map->clock, 2, COMBO_AUX_CLOCKS, 0);
    set->target[DEP_DELAY] = source_slots(ready[DEP_DELAY], map->delay, 1, COMBO_DELAY_SLOTS, 0);
    set->target[DEP_PERIODIC] = source_slots(ready[DEP_PERIODIC], map->periodic, 1, COMBO_PERIODIC_SLOTS, 0);
    set->target[DEP_SESSION_ARM] = source_slots(ready[DEP_SESSION_ARM], map->adc_session, 1,
                                              COMBO_ADC_BAND_SESSION_LIMIT, 0);
    set->target[DEP_VARIABLE] = source_slots(ready[DEP_VARIABLE], map->var, 1, COMBO_VAR_LIMIT, 1);
    set->target_vars = source_slots(ready[DEP_VARIABLE], map->var, 1, COMBO_VAR_LIMIT, 0);
    set->target[DEP_RECORD_LAYOUT] = source_slots(prior->definitions, map->sram_record, 1, COMBO_SRAM_RECORDS, 0);
    set->target[DEP_RECORD_VALUE] = source_slots(ready[DEP_RECORD_VALUE], map->sram_record, 1, COMBO_SRAM_RECORDS, 0);
    set->target[DEP_DELAY_CANCEL] = source_slots(ready[DEP_DELAY_CANCEL], map->delay, 1, COMBO_DELAY_SLOTS, 0);
    set->target[DEP_PERIODIC_PAUSE] = source_slots(ready[DEP_PERIODIC_PAUSE], map->periodic, 1, COMBO_PERIODIC_SLOTS, 0);
    set->target[DEP_PERIODIC_RESUME] = source_slots(ready[DEP_PERIODIC_RESUME], map->periodic, 1, COMBO_PERIODIC_SLOTS, 0);
    set->target[DEP_PERIODIC_CANCEL] = source_slots(ready[DEP_PERIODIC_CANCEL], map->periodic, 1, COMBO_PERIODIC_SLOTS, 0);
    set->target[DEP_SESSION_WATCH] = source_slots(prior->adc_session_watches, map->adc_session, 1,
                                                COMBO_ADC_BAND_SESSION_LIMIT, 0);
}

static void scan_set(ReuseSet *set, ReusePlan *plan)
{
    const ComboSpec *source = set->source;
    ComboReuseSetReview *review = set->review;
    unsigned entry[DEP_VARIABLE + 1] = {0};
    unsigned other, alternative_inputs = 0;
    int i, j, kind, first = source->rows, end = 0, count = 0;
    memset(plan->rows, 0, sizeof(plan->rows));
    memset(&plan->selected, 0, sizeof(plan->selected));
    memset(&plan->entry, 0, sizeof(plan->entry));
    review->group_count = 0;
    for (i = 0; i < source->rows; i = set->end[i]) {
        unsigned assigned = 0;
        if (!review->groups[i]) continue;
        if (i < first) first = i;
        end = set->end[i];
        count += end - i;
        ++review->group_count;
        for (j = i; j < end; ++j) {
            plan->rows[j] = 1;
            collect_rule(&plan->selected, &source->rule[j], &assigned);
        }
        if (combo_group_has_else_if(source, i)) {
            other = 0;
            for (j = 0; j < source->rows; j = set->end[j])
                if (j != i && review->groups[j]) other |= set->group[j].initializers;
            /* An assignment in another arm of this group cannot precede the read. */
            alternative_inputs |= set->group[i].inputs & ~other;
        }
        for (kind = DEP_DEVICE; kind <= DEP_VARIABLE; ++kind) {
            unsigned needed = entry_requires(set, i, kind);
            if (!needed) continue;
            other = 0u;
            for (j = 0; j < source->rows; j = set->end[j])
                if (j != i && review->groups[j]) other |= supplied(&set->group[j], kind);
            entry[kind] |= needed & ~other;
        }
    }
    collect(&plan->outside, source, 0, source->rows, plan->rows);
    plan->entry.consumes = entry[DEP_DEVICE];
    plan->entry.clock_consumers = entry[DEP_CLOCK];
    plan->entry.delay_consumers = entry[DEP_DELAY];
    plan->entry.periodic_consumers = entry[DEP_PERIODIC];
    plan->entry.adc_session_watches = entry[DEP_SESSION_ARM];
    plan->inherited = ((plan->selected.inputs & ~plan->selected.initializers) | alternative_inputs) &
        plan->outside.writes;
    plan->inherited |= entry[DEP_VARIABLE];
    plan->borrowed_vars = 0u;
    review->row_count = count;
    review->bindings.source_first = first;
    review->bindings.source_end = end;
    review->bindings.target_end = review->bindings.target_first + count;
    review->bindings.vars = plan->selected.vars;
    review->bindings.clocks = plan->selected.clock_slots;
    review->bindings.delays = plan->selected.delays;
    review->bindings.periodic = plan->selected.periodic;
    review->bindings.adc_sessions = plan->selected.adc_session_commands | plan->selected.adc_session_watches;
    inspect_records(&plan->original, &plan->selected, &review->bindings);
}

static void scan_borrowed_variables(const ReuseSet *set, ReusePlan *plan)
{
    unsigned slots = plan->selected.periodic & ~plan->selected.periodic_arms & set->target[DEP_PERIODIC];
    unsigned borrowed = 0u;
    int i;
    if (!slots) return;
    for (i = 0; i < set->source->rows; ++i) {
        const ComboRule *row = &set->source->rule[i];
        if (!plan->rows[i] && row->action == CA_PERIODIC_ARM && row->extra < 0 &&
            (slots & slot_bit(row->arg, 1, COMBO_PERIODIC_SLOTS))) borrowed |= variable(-row->extra);
    }
    plan->borrowed_vars = borrowed & ~plan->selected.vars;
    plan->inherited |= plan->borrowed_vars & plan->outside.writes;
    set->review->bindings.vars |= plan->borrowed_vars;
}

static void seed_needs(const ReuseSet *set, unsigned missing[DEP_VARIABLE + 1])
{
    unsigned available[DEP_COUNT];
    memcpy(available, set->target, sizeof(available));
    trace_seeds(set->source, set->review->groups, set->group, available, missing);
}

static void dependency_needs(const ReusePlan *plan, unsigned need[DEP_COUNT])
{
    const ReuseUses *a = &plan->selected, *b = &plan->outside, *entry = &plan->entry;
    need[DEP_DEVICE] = (a->consumes & ~a->provides) | entry->consumes;
    need[DEP_CLOCK] = (a->clock_consumers & ~a->clock_starts) | entry->clock_consumers;
    need[DEP_DELAY] = ((a->delay_consumers | a->delay_states) & ~a->delay_arms) | entry->delay_consumers;
    need[DEP_PERIODIC] = ((a->periodic_consumers | a->periodic_states) & ~a->periodic_arms) | entry->periodic_consumers;
    need[DEP_SESSION_ARM] = ((a->adc_session_watches | a->adc_session_commands) & ~a->adc_session_arms) |
        entry->adc_session_watches;
    need[DEP_VARIABLE] = plan->inherited;
    need[DEP_RECORD_LAYOUT] = a->records & ~a->definitions;
    need[DEP_RECORD_VALUE] = a->valid_consumers & ~a->record_writes;
    need[DEP_DELAY_CANCEL] = a->delay_states & b->delay_cancels & ~a->delay_cancels;
    need[DEP_PERIODIC_PAUSE] = a->periodic_states & b->periodic_pauses & ~a->periodic_pauses;
    need[DEP_PERIODIC_RESUME] = a->periodic_states & b->periodic_resumes & ~a->periodic_resumes;
    need[DEP_PERIODIC_CANCEL] = a->periodic_states & b->periodic_cancels & ~a->periodic_cancels;
    need[DEP_SESSION_WATCH] = a->adc_session_commands & ~a->adc_session_watches;
}

static void dependency_name(char name[80], int kind, unsigned index)
{
    static const char *const device[] = {
        "T1 启动", "T1 步进", "ADC 启动", "SRAM 校验", "DAC 播放启动", "DAC 推进", "ADC 批次启动", "外部计数启动"
    };
    static const char *const slot[] = {
        "", "计时器 T%u", "延时槽 %u 启动", "周期槽 %u 启动", "ADC 确认会话 %u 启动", "变量 V%u 写入",
        "SRAM R%u 定义", "SRAM R%u 写入", "延时槽 %u 取消",
        "周期槽 %u 暂停", "周期槽 %u 恢复", "周期槽 %u 取消", "ADC 确认会话 %u 阈值"
    };
    if (kind == DEP_DEVICE) sprintf(name, "%s", device[index]);
    else sprintf(name, slot[kind], index + (kind == DEP_CLOCK ? 2u : 1u));
}

/* Recompute after each addition. A group providing several capabilities
 * may resolve an apparent ambiguity before another choice is needed. */
static int expand_set(ReuseSet *set, const ReusePlan *plan)
{
    unsigned need[DEP_COUNT], seeds[DEP_VARIABLE + 1], mask, bit, index;
    unsigned available[DEP_PERIODIC + 1], feasible[DEP_COUNT];
    ReuseUses branch;
    int kind, i, first, next, matches, otherwise, ambiguous = 0;
    unsigned options;
    char name[80];
    dependency_needs(plan, need);
    seed_needs(set, seeds);
    for (kind = DEP_DEVICE; kind <= DEP_VARIABLE; ++kind) need[kind] |= seeds[kind];
    need[DEP_VARIABLE] &= ~(plan->borrowed_vars & set->target_vars);
    for (kind = 0; kind < DEP_COUNT; ++kind) {
        mask = need[kind] & ~set->target[kind];
        for (bit = 1u, index = 0u; mask; bit <<= 1u, ++index) {
            if (!(mask & bit)) continue;
            mask &= ~bit;
            matches = 0;
            first = next = 0;
            available[DEP_DELAY] = kind == DEP_DELAY ? ~bit : ~0u;
            available[DEP_PERIODIC] = kind == DEP_PERIODIC ? ~bit : ~0u;
            for (i = 0; i < set->source->rows; i = set->end[i]) {
                if (set->review->groups[i] || !(supplied(&set->group[i], kind) & bit)) continue;
                if (entry_requires(set, i, kind) & bit) continue;
                if (kind != DEP_SESSION_WATCH && kind != DEP_RECORD_LAYOUT) {
                    if (combo_group_has_else_if(set->source, i)) {
                        options = first_match_arms(set->source, i, set->end[i], available, NULL);
                        memset(feasible, 0, sizeof(feasible));
                        supply_arms(set->source, i, set->end[i], options, feasible);
                        if (!(feasible[kind] & bit)) continue;
                    } else {
                        options = runtime_guard_options(&set->source->rule[i], available, NULL);
                        if (options != BRANCH_BOTH) {
                            combo_group_end(set->source, i, &otherwise);
                            if (otherwise < 0 && options == BRANCH_FALSE) continue;
                            collect(&branch, set->source, options == BRANCH_TRUE ? i : otherwise,
                                    otherwise >= 0 && options == BRANCH_TRUE ? otherwise : set->end[i], NULL);
                            if (!(supplied(&branch, kind) & bit)) continue;
                        }
                    }
                }
                if (!matches) first = i;
                else if (matches == 1) next = i;
                ++matches;
            }
            if (matches == 1) {
                set->review->groups[first] = COMBO_REUSE_GROUP_DEPENDENCY;
                return 1;
            }
            if (matches > 1 && !ambiguous) {
                dependency_name(name, kind, index);
                sprintf(reuse_error, "多个源规则组可提供%s（第 %d、%d 组首行%s）。请明确选择要一起导入的规则组。",
                        name, first + 1, next + 1, matches > 2 ? "等" : "");
                ambiguous = 1;
            }
        }
    }
    return ambiguous ? -1 : 0;
}

static const char *prepare_set(const Project *source, const int *rows, unsigned count,
                                int include_dependencies, const ComboSpec *destination,
                                const ComboReuseBindings *bindings, ComboReuseSetReview *review, ReusePlan *plan)
{
    ComboReuseBindings request = {0};
    ReuseSet set;
    const char *error;
    int first, i, change;
    unsigned j;
    memset(review, 0, sizeof(*review));
    if (!rows || !count || count > COMBO_LIMIT) return "请选择一个或多个有效的源规则组。";
    error = inspect_source(source, rows[0], &plan->original, &review->bindings, &plan->selected);
    if (!error) error = check_destination(destination);
    if (error) return error;
    if (bindings) request = *bindings;
    for (j = 0; j < count; ++j) {
        if (!combo_reuse_group(&source->combo, rows[j], &first, NULL)) return "所选源规则行已失效。";
        review->groups[first] = COMBO_REUSE_GROUP_SELECTED;
    }
    set.source = &source->combo;
    set.review = review;
    for (i = 0; i < set.source->rows; i = set.end[i]) {
        set.end[i] = combo_group_end(set.source, i, NULL);
        collect(&set.group[i], set.source, i, set.end[i], NULL);
        entry_uses(&set.entry[i], set.source, i);
    }
    review->bindings.target_first = destination->rows;
    collect(&plan->prior, destination, 0, destination->rows, NULL);
    set_target_providers(&set, destination, &plan->prior, &request);
    do {
        scan_set(&set, plan);
        if (include_dependencies || review->group_count > 1) scan_borrowed_variables(&set, plan);
        change = include_dependencies ? expand_set(&set, plan) : 0;
    } while (change > 0);
    if (change < 0) return reuse_error;
    if (review->group_count == 1) plan->inherited |= plan->selected.inputs & plan->outside.writes;
    if (include_dependencies || review->group_count > 1) {
        unsigned seeds[DEP_VARIABLE + 1], bit, index;
        int kind;
        char name[80];
        seed_needs(&set, seeds);
        for (kind = DEP_DEVICE; kind <= DEP_VARIABLE; ++kind) {
            if (!seeds[kind]) continue;
            for (bit = 1u, index = 0u; !(seeds[kind] & bit); bit <<= 1u, ++index) {}
            dependency_name(name, kind, index);
            sprintf(reuse_error, "所选规则组缺少可独立触发的%s规则。请一起导入相应功能组或绑定到目标已有规则。", name);
            return reuse_error;
        }
    }
    if (review->group_count > 1) {
        plan->outside.delay_arms &= ~plan->selected.delay_arms;
        plan->outside.periodic_arms &= ~plan->selected.periodic_arms;
        plan->outside.delay_cancels &= ~plan->selected.delay_cancels;
        plan->outside.periodic_pauses &= ~plan->selected.periodic_pauses;
        plan->outside.periodic_resumes &= ~plan->selected.periodic_resumes;
        plan->outside.periodic_cancels &= ~plan->selected.periodic_cancels;
    }
    return NULL;
}

const char *combo_reuse_set_inspect(const Project *source, const int *rows, unsigned count,
                                    int include_dependencies, const ComboSpec *destination,
                                    const ComboReuseBindings *bindings, ComboReuseSetReview *review)
{
    ReusePlan plan;
    if (!review) return "缺少功能组检查输出。";
    return prepare_set(source, rows, count, include_dependencies, destination, bindings, review, &plan);
}

const char *combo_reuse_set_preview(const Project *source, const int *rows, unsigned count,
                                    int include_dependencies, const ComboSpec *destination,
                                    const ComboReuseBindings *bindings, ComboSpec *candidate,
                                    ComboReuseSetReview *review, char *report, size_t capacity)
{
    ComboReuseSetReview local_review;
    ReusePlan plan;
    const char *error;
    if (report && capacity) report[0] = '\0';
    if (!source || !destination || !candidate || candidate == destination || candidate == &source->combo)
        return "预览须使用独立的来源、目标规则和输出缓冲区。";
    if (!review) review = &local_review;
    error = prepare_set(source, rows, count, include_dependencies, destination, bindings, review, &plan);
    if (error) return error;
    return apply_reuse(&source->combo, destination, bindings, candidate, &plan, &review->bindings, review,
                       report, capacity);
}
