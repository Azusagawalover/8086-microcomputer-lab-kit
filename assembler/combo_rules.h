#ifndef MICROASM_COMBO_RULES_H
#define MICROASM_COMBO_RULES_H

#define COMBO_LEGACY_LIMIT 24
#define COMBO_LIMIT 64
#define COMBO_BRANCH_LIMIT 4
#define COMBO_TEXT_CAP 8192
#define COMBO_HOOK_LIMIT 99
#define COMBO_VAR_LIMIT 8
#define COMBO_VAR_NAME_CAP 40
#define COMBO_AUX_CLOCKS 2
#define COMBO_DAC_TABLE_LIMIT 32
#define COMBO_MARKER "; 组合生成"
#define COMBO_SWITCH_MARKER "; 组合开关输入"
#define COMBO_HOOK_BEGIN "; ASM_GUI_USER_BEGIN"
#define COMBO_HOOK_END "; ASM_GUI_USER_END"

enum ComboEvent {
    CE_BOOT, CE_KEY, CE_PERIOD, CE_KK1, CE_KK2, CE_ADC_DONE, CE_TIMER_DONE,
    CE_SRAM_DONE, CE_RUN_PERIOD, CE_SWITCH_CHANGED, CE_ADC_TIMEOUT,
    CE_VALUE_CHANGED, CE_KEY_ANY, CE_VAR_CHANGED, CE_CLOCK_DONE, CE_CHAIN,
    CE_DELAY_DONE, CE_EXT_DONE, CE_DAC_TABLE_DONE, CE_ADC_BATCH_DONE, CE_ELSE,
    CE_KEY_SHORT, CE_KEY_LONG, CE_KEY_REPEAT, CE_PERIODIC_SLOT, CE_ADC_BAND,
    CE_ELSE_IF, CE_COUNT
};

enum ComboCondition {
    CC_ALWAYS, CC_RUNNING, CC_PAUSED, CC_ADC_GE, CC_ADC_LT, CC_TIME_GE,
    CC_TIME_LE, CC_VALUE_GE, CC_VALUE_LT, CC_FLAG_SET, CC_FLAG_CLEAR,
    CC_SW_MASK, CC_SRAM_OK, CC_SRAM_BAD, CC_ADC_VALID, CC_ADC_BUSY,
    CC_ADC_FAILED, CC_TIMER_IDLE, CC_TIMER_DONE, CC_SW_CLEAR, CC_KEY_IS,
    CC_LED_MASK, CC_VALUE_EQ, CC_VALUE_NE, CC_DISPLAY_FROZEN, CC_SRAM_BUSY,
    CC_DAC_WAVE, CC_TIME_LEFT_LE, CC_TIME_LEFT_GE,
    CC_VAR_EQ, CC_VAR_NE, CC_VAR_GE, CC_VAR_LT,
    CC_CLOCK_RUNNING, CC_CLOCK_PAUSED, CC_CLOCK_DONE, CC_ADC_BATCH_ACTIVE, CC_COMPARE_OPERANDS,
    CC_PERIODIC_STATE, CC_DELAY_STATE, CC_COUNT
};

enum ComboAction {
    CA_TIMER_START, CA_TIMER_PAUSE, CA_TIMER_RESET, CA_TIMER_STEP,
    CA_ADC_START, CA_DISPLAY_TIME, CA_DISPLAY_ADC, CA_DISPLAY_VALUE,
    CA_DISPLAY_TEXT, CA_DISPLAY_CLEAR, CA_DISPLAY_FREEZE, CA_DISPLAY_BLINK,
    CA_LED_SET, CA_LED_ADC, CA_LED_SHIFT, CA_LED_SWITCH, CA_DAC_STEP,
    CA_DAC_ADC, CA_DAC_SET, CA_SRAM_VERIFY, CA_SRAM_LOG_ADC,
    CA_VALUE_SET, CA_VALUE_ADD, CA_FLAG_SET, CA_FLAG_TOGGLE,
    CA_TIMER_STOP, CA_ADC_CANCEL, CA_DISPLAY_TIME_AT, CA_DISPLAY_ADC_AT,
    CA_DISPLAY_VALUE_AT, CA_DISPLAY_SHIFT, CA_LED_SHIFT_ZERO, CA_LED_BITS,
    CA_DAC_SELECT, CA_DAC_NEXT, CA_SRAM_LOAD_VALUE, CA_SRAM_STORE_VALUE,
    CA_VALUE_ADC, CA_VALUE_SWITCH, CA_DISPLAY_SECONDS_AT, CA_DISPLAY_ADC_HEX_AT,
    CA_USER_CALL, CA_ZONE_BLINK, CA_ZONE_FREEZE,
    CA_VAR_SET, CA_VAR_ADD, CA_VAR_ADC, CA_VAR_MAX_ADC, CA_VAR_COPY, CA_VAR_SHOW,
    CA_CLOCK_START, CA_CLOCK_PAUSE, CA_CLOCK_RESET, CA_CLOCK_SHOW,
    CA_VAR_ACC_ADC, CA_VAR_DIV, CA_VAR_EXPORT, CA_VAR_TO_DAC,
    CA_PIT_WAVE, CA_VAR_STEP_LIMIT, CA_DELAY_ARM, CA_DELAY_CANCEL,
    CA_DISPLAY_WINDOW, CA_DIGIT_INPUT, CA_EXT_ARM,
    CA_DAC_TABLE_START, CA_DAC_TABLE_STEP, CA_DAC_TABLE_STOP,
    CA_ADC_BATCH_START, CA_ADC_BATCH_CANCEL, CA_ADC_BATCH_STORE,
    CA_SRAM_RECORD_DEFINE, CA_SRAM_RECORD_LOAD, CA_SRAM_RECORD_STORE,
    CA_SRAM_RECORD_APPEND, CA_SRAM_RECORD_NEXT, CA_SRAM_RECORD_REWIND,
    CA_DELAY_ARM_FULL,
    CA_SRAM_RECORD_LOAD_VAR, CA_SRAM_RECORD_STORE_VAR, CA_SRAM_RECORD_NEXT_VALID,
    CA_SRAM_RECORD_VALID_COUNT, CA_SRAM_RECORD_CLEAR_VALID,
    CA_DAC_TABLE_START_REVERSE, CA_DAC_TABLE_PAUSE,
    CA_SRAM_CAPTURE_FIELDS, CA_ZONE_HOLD_VISIBLE, CA_SRAM_READ_FIELDS, CA_VAR_ARITHMETIC,
    CA_PERIODIC_ARM, CA_PERIODIC_PAUSE, CA_PERIODIC_CANCEL, CA_ADC_BAND_SESSION,
    CA_ADC_BAND_MEAN, CA_COUNT
};

enum ComboLogic {
    CL_SINGLE, CL_AND, CL_OR, CL_AND3, CL_OR3,
    CL_A_AND_GROUP, CL_A_OR_GROUP, CL_GROUP_AND_C, CL_GROUP_OR_C, CL_COUNT
};

/* Event arg: key 0..15, period ms, or switch-change mask 1..255.
 * CE_ADC_BAND packs direction, high and low thresholds as documented in comboadcband.h.
 * CA_ADC_BAND_SESSION arg is session ID 1..4; extra 0 arms/restarts, 1 closes.
 * CA_ADC_BAND_MEAN reads the triggering watch's confirmed streak mean.
 * Arg 0 writes DAC, 1..8 writes V1..V8. Extra is 0.
 * CA_ADC_BATCH_START extra packs repeat (bit 0) and session ID (bits 1..3).
 * CC_SW_MASK and CC_LED_MASK: all mask bits set. CC_SW_CLEAR: all clear.
 * CC_KEY_IS: compares the last accepted keypad key since boot.
 * CA_DISPLAY_TEXT: decimal content, row.extra is width 1..6.
 * CA_DISPLAY_*_AT: arg = first position X1..X6, extra = width (TIME=4, ADC_HEX=2).
 * SECONDS means the current timer value in decimal seconds.
 * Numeric ADC/value slots retain only the requested low digits, zero padded.
 * CA_DISPLAY_SHIFT: signed step 1..5; positive toward X6, extra 0 blank/1 wrap.
 * CA_DISPLAY_FREEZE: 0 resume, 1 freeze, 2 toggle; CA_DISPLAY_BLINK:
 * 0 visible, 1 blank, 2 toggle, each applied on the triggering event.
 * CA_LED_SHIFT[_ZERO] positive = toward bit7, negative = toward bit0.
 * CA_LED_BITS: arg mask 1..255; extra 0 clear/1 set/2 toggle.
 * CA_DAC_STEP/SELECT: waveform 0..3; NEXT steps using selected waveform.
 * CA_DAC_TABLE_START[_REVERSE]: arg is cycles, extra is -1 hold or output byte.
 * CA_DAC_TABLE_PAUSE: arg 0 pause, 1 resume, 2 toggle; extra is 0.
 * CA_TIMER_STEP: advance one toward endpoint. CA_TIMER_STOP: 0 hold/1 signal.
 * CA_VALUE_ADD signed delta with 0..65535 saturation. CA_FLAG_SET 0/1.
 * CA_SRAM_VERIFY: pattern 0 ascending, 1 alternating, 2 all FFFF.
 * CA_SRAM_LOAD/STORE_VALUE: word index 0..sram_words-1, skipped during verify.
 * CA_SRAM_RECORD_* packs record number and byte offset or index in arg.
 * The record definition and access encoding is documented in combosramrecords.h.
 * CA_SRAM_RECORD_*_VAR uses the lower arg word for a variable slot, not an index.
 * CA_SRAM_CAPTURE_FIELDS uses a shared index variable and 2..4 record sources.
 * See combosramcapture.h for the packed arguments and the optional increment.
 * CA_SRAM_READ_FIELDS uses the same shared layout with distinct destinations.
 * CA_USER_CALL: arg is a stable hook ID 1..COMBO_HOOK_LIMIT.
 * A group starts with an actual event and its optional guard, followed by
 * CE_CHAIN actions. CE_ELSE_IF starts a guarded alternative and CE_ELSE is
 * the optional final fallback. Both inherit the event and have event_arg 0.
 * CE_ELSE has zero guard parameters.
 * Named value comparisons use (slot << 16) | threshold, slots 1..8.
 * Zone actions use bits 0..5 = X1..X6; extra 0 clear, 1 set, 2 toggle.
 * CA_ZONE_HOLD_VISIBLE keeps scan output while the underlying digits update.
 * Named value and auxiliary timer display use extra = contiguous digit mask.
 * Auxiliary timers are numbered 2 and 3. Timer 1 uses the original controls.
 * Delay actions and CE_DELAY_DONE use slots 1..4. ARM.extra is ms.
 * ARM_FULL starts counting complete intervals after the first new edge.
 * CA_EXT_ARM: arg is physical CLK0 pulses, extra selects KK1+ (1) or KK2+ (2).
 */
typedef struct {
    int event, event_arg, condition, condition_arg, action, arg, extra;
    int logic, condition2, condition_arg2;
    int condition3, condition_arg3;
} ComboRule;

/* Port indices PPI/PIT/ADC/DAC. Routes PIT/EOC/KK1+/KK2+: 0 auto or 6/7.
 * adc_mode: 0 delay using base tick (1+ ms), 1 PA7 poll, 2 EOC IRQ.
 * timer_first/last are seconds (0..5999). SRAM offsets are byte offsets.
 * Data-only type: codec serializes each field explicitly rather than struct bytes.
 */
typedef struct {
    int active, rows;
    int io[4], route[4];
    int adc_mode, timer_first, timer_last, sram_offset, sram_words;
    ComboRule rule[COMBO_LIMIT];
    char question[COMBO_TEXT_CAP]; /* Optional original UTF-8 question. */
    int aux_first[COMBO_AUX_CLOCKS], aux_last[COMBO_AUX_CLOCKS];
    char var_name[COMBO_VAR_LIMIT][COMBO_VAR_NAME_CAP]; /* UTF-8 names, optional. */
    int adc_timeout_ms;
    unsigned dac_sample_count;
    unsigned char dac_samples[COMBO_DAC_TABLE_LIMIT];
} ComboSpec;

#endif
