#ifndef ASM_TASK_RULES_H
#define ASM_TASK_RULES_H

enum TaskKind {
    TASK_UP, TASK_DOWN, TASK_SWITCH, TASK_LED, TASK_SCROLL,
    TASK_ADC_LED, TASK_ADC_DISPLAY, TASK_DAC, TASK_SRAM, TASK_KIND_COUNT
};

enum TaskField {
    R_KIND, R_FIRST, R_LAST, R_MS, R_START_KEY, R_PAUSE_KEY, R_RESET_KEY,
    R_RESET, R_FINISH, R_RESTART, R_KEEP_PHASE, R_FLASH_AT, R_FLASH_MS, R_FLASH_MASK,
    R_SECONDS, R_TRIGGER, R_IRQ, R_RIGHT, R_STEP, R_WRAP, R_DIGITS, R_DIGIT_LEN,
    R_ADC_WAIT, R_THRESHOLD, R_ADC_ACTION, R_WAVE, R_WAVE_KEY, R_MEM_ADDR,
    R_MEM_COUNT, R_PATTERN, R_PPI, R_PIT, R_ADC, R_DAC, R_AUX_DAC, R_COUNT
};

/* Persist as explicit signed 32-bit fields, never raw structure bytes. */
typedef struct { int v[R_COUNT]; } TaskSpec;

enum { TASK_CLOCK = 0, TASK_KK1 = 1, TASK_KK2 = 2, TASK_KEY = 3 };
enum { TASK_ADC_DELAY, TASK_ADC_POLL, TASK_ADC_IRQ };
enum { TASK_UNSET, TASK_SUGGESTED, TASK_FOUND, TASK_REVIEW, TASK_CONFLICT, TASK_EDITED };

typedef struct {
    unsigned start, length; /* UTF-8 byte range in the original question */
    unsigned char status;
} TaskEvidence;

/* R_FIRST/R_LAST: seconds (timer) or D0..D7 positions (LED).
 * R_MS: update/sample period in milliseconds (0 permits a fixed display
 * or continuous sampling for the corresponding task families).
 * Keys: 0..15, -1 disabled or any key for a digital trigger.
 * R_RESET: 0 first value,1 zero,2 blank.
 * R_FINISH: 0 keep,1 blank. R_RESTART/R_KEEP_PHASE/R_SECONDS: boolean.
 * R_FLASH_AT: -1 off, else distance from endpoint in seconds.
 * R_FLASH_MS: each on/off interval. R_FLASH_MASK: bits X1..X6 to blank.
 * R_IRQ: 6 or 7. R_RIGHT: toward D0 for LEDs or toward X6 for display.
 * R_STEP: position count. R_WRAP: bool.
 * R_DIGITS/R_DIGIT_LEN: decimal contents + count, leading zeros retained by count.
 * R_THRESHOLD: -1 off or 0..255; R_ADC_ACTION: 0 blank below threshold,
 * 1 blank at/above threshold, 2 saturate at threshold.
 * R_WAVE: 0 sawtooth,1 square,2 triangle,3 staircase.
 * R_MEM_ADDR: byte offset within 8000:0000 window; R_MEM_COUNT: words;
 * R_PATTERN: 0 indices ascending,1 alternating 55AA/AA55,2 all FFFF.
 * R_PPI/R_PIT/R_ADC/R_DAC: IOY 0..3. R_AUX_DAC: timer also outputs DAC samples.
 */
#define TASK_TEXT_CAP 8192
#define TASK_GENERATED_MARKER "; 按题生成"

void task_defaults(TaskSpec *out, int kind);

#endif
