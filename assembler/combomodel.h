#ifndef MICROASM_COMBO_MODEL_H
#define MICROASM_COMBO_MODEL_H

#include "combo.h"
#include "comboadcbatch.h"
#include "comboadctime.h"
#include "combodacplay.h"
#include "combodelays.h"
#include "comboexternal.h"

enum ComboInput {
    COMBO_INPUT_KEY, COMBO_INPUT_TICK, COMBO_INPUT_ADC, COMBO_INPUT_SWITCH,
    COMBO_INPUT_KK1, COMBO_INPUT_KK2, COMBO_INPUT_FAIL_SRAM,
    COMBO_INPUT_KEY_DOWN, COMBO_INPUT_KEY_UP
};

enum ComboTimerPhase {
    COMBO_TIMER_IDLE, COMBO_TIMER_RUNNING, COMBO_TIMER_PAUSED, COMBO_TIMER_DONE
};

enum ComboFrameInput {
    COMBO_FRAME_KEY = 1u << COMBO_INPUT_KEY,
    COMBO_FRAME_TICK = 1u << COMBO_INPUT_TICK,
    COMBO_FRAME_ADC = 1u << COMBO_INPUT_ADC,
    COMBO_FRAME_SWITCH = 1u << COMBO_INPUT_SWITCH,
    COMBO_FRAME_KK1 = 1u << COMBO_INPUT_KK1,
    COMBO_FRAME_KK2 = 1u << COMBO_INPUT_KK2,
    COMBO_FRAME_ALL = (COMBO_FRAME_KK2 << 1) - 1u
};

typedef struct {
    unsigned inputs, key, adc, switches;
} ComboFrame;

#define COMBO_MODEL_HISTORY 24
#define COMBO_MODEL_LOG_CAP 180
#define COMBO_MODEL_MAX_STEP 1000u
#define COMBO_MODEL_PIT_HISTORY 16u
#define COMBO_MODEL_OUTPUT_HISTORY 64u
#define COMBO_MODEL_SRAM_HISTORY 64u

typedef struct {
    unsigned count;
    int overflow;
} ComboCount;

/* Includes rule-driven writes from boot onward, including repeated values. */
typedef struct {
    ComboCount writes;
    unsigned char bytes[COMBO_MODEL_OUTPUT_HISTORY];
} ComboOutputHistory;

typedef struct {
    ComboCount writes;
    ComboSramWrite first[COMBO_MODEL_SRAM_HISTORY];
} ComboSramHistory;

typedef struct {
    unsigned long words[2];
} ComboRuleCoverage;

typedef struct {
    ComboSpec spec;
    ComboPlan plan;
    unsigned period_remaining[COMBO_LIMIT];
    unsigned value, timer, led, switches, adc, analog_input, dac;
    unsigned zone_hidden, zone_frozen, zone_held;
    unsigned values[COMBO_VAR_LIMIT], value_previous[COMBO_VAR_LIMIT];
    unsigned clock_values[COMBO_AUX_CLOCKS], clock_ticks[COMBO_AUX_CLOCKS], clock_pending;
    int clock_states[COMBO_AUX_CLOCKS];
    unsigned value_snapshot, switch_snapshot, last_key, timer_epoch, timer_phase, run_epoch;
    unsigned wave_position[4], wave_selected;
    unsigned sram_index, sram_cursor, sram_verify_pattern, sram_verify_status;
    unsigned sram_write_addr, sram_write_word, sram_failure_at, sram_expected, sram_actual;
    unsigned sram_pending_adc, sram_write_width;
    unsigned adc_delay, adc_polls;
    unsigned adc_epoch, frame_old_tick, frame_skip_clocks, frame_skip_dac;
    unsigned pit_wave_writes, pit_wave_reload, pit_wave_ms;
    unsigned short pit_wave_history[COMBO_MODEL_PIT_HISTORY];
    ComboOutputHistory led_history, dac_history;
    ComboDelayState delays;
    ComboPeriodicState periodic;
    ComboGestureState gesture;
    unsigned held_keys, held_frames, held_lock;
    ComboExtState external;
    ComboAdcBatch adc_batch;
    ComboAdcBandState adc_bands;
    ComboAdcTime adc_time;
    ComboDacPlayback dac_play;
    int dac_dwell_rule, dac_dwell_phase;
    ComboSramCursors records;
    ComboSramValidity sram_valid;
    unsigned char sram_memory[COMBO_SRAM_BYTES];
    int ready, running, flag, freeze, dark, adc_valid, adc_busy, adc_timeout, dac_valid;
    int sram_phase, sram_pending_log, sram_failure_armed, sram_written, sram_write_from_verify;
    int done_adc, done_adc_timeout, done_timer, done_sram;
    char digits[7], held_digits[6];
    unsigned long passes, event_count;
    ComboSramHistory sram_history;
    ComboRuleCoverage coverage;
    unsigned char last_rule_skip[COMBO_LIMIT], last_guard[COMBO_LIMIT];
    ComboCount rule_counts[COMBO_LIMIT];
    unsigned log_next, log_size;
    char log[COMBO_MODEL_HISTORY][COMBO_MODEL_LOG_CAP];
} ComboModel;

/* Inputs: KEY 0..15, TICK/KK1/KK2 count 1..1000, ADC and SWITCH 0..255,
 * FAIL_SRAM a byte offset in the configured region for the next verification.
 * KEY_DOWN/UP model stable matrix changes; KEY_UP 255 releases all keys. */
const char *combo_model_init(ComboModel *model, const ComboSpec *spec);
const char *combo_model_input(ComboModel *model, int kind, unsigned value);
void combo_model_visible_frame(const ComboModel *model, char frame[7]);
/* Inputs in one frame are pending at the start of the same scheduler pass.
 * KEY is already debounced. TICK advances one collected base period. */
const char *combo_model_frame(ComboModel *model, const ComboFrame *frame);
const char *combo_model_report(const ComboModel *model, char *out, size_t capacity);
/* Coverage tracks action rows entered by the rule model. Row index is zero-based. */
int combo_rule_covered(const ComboModel *model, unsigned row);
unsigned combo_rule_covered_count(const ComboModel *model);
void combo_rule_coverage_report(const ComboModel *model, TaskWriter *writer);
/* Write the failed assertion's reason and the guard snapshot at that point. */
void combo_rule_explain_missing(const ComboModel *model, unsigned row, TaskWriter *writer);
const char *combo_accept(const ComboSpec *spec, const Project *project, char *out, size_t capacity);

#endif
