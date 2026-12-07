#include "taskloc.h"
#include <string.h>

#define FAMILY(kind) (1u << (kind))
#define TIMERS (FAMILY(TASK_UP) | FAMILY(TASK_DOWN))
#define MOVEMENT (FAMILY(TASK_LED) | FAMILY(TASK_SCROLL))
#define ADCS (FAMILY(TASK_ADC_LED) | FAMILY(TASK_ADC_DISPLAY))
#define ALL_FAMILIES ((1u << TASK_KIND_COUNT) - 1u)

typedef struct {
    int field;
    unsigned families;
    const char *symbol;
} FieldLocation;

/* Scan declarations rather than uses. These are real generated symbols. */
static const FieldLocation locations[] = {
    {R_KIND, TIMERS, "QTM_KEYS"},
    {R_KIND, FAMILY(TASK_LED), "DT_POS"},
    {R_KIND, FAMILY(TASK_SCROLL), "DT_CONTENTS"},
    {R_KIND, ADCS, "Q_ADC_STEP"},
    {R_KIND, FAMILY(TASK_DAC), "Q_DAC_WAVE"},
    {R_KIND, FAMILY(TASK_SRAM), "Q_SRAM_WRITE"},
    {R_KIND, ALL_FAMILIES, "MAIN"},
    {R_FIRST, TIMERS, "QTM_BEGIN"},
    {R_FIRST, FAMILY(TASK_LED), "DT_FIRST"},
    {R_LAST, TIMERS, "QTM_END"},
    {R_LAST, FAMILY(TASK_LED), "DT_LAST"},
    {R_MS, TIMERS, "QTM_VALUE_EVERY"},
    {R_START_KEY, TIMERS, "QTM_AUTO_START"},
    {R_START_KEY, TIMERS, "QTM_CHECK_START"},
    {R_START_KEY, FAMILY(TASK_LED), "DT_LED_KEY"},
    {R_START_KEY, FAMILY(TASK_SCROLL), "MAIN"},
    {R_PAUSE_KEY, TIMERS, "QTM_CHECK_PAUSE"},
    {R_RESET_KEY, TIMERS, "QTM_KEYS"},
    {R_RESET, TIMERS, "QTM_RESET"},
    {R_FINISH, TIMERS, "QTM_FINISH"},
    {R_RESTART, TIMERS, "QTM_START"},
    {R_KEEP_PHASE, TIMERS, "QTM_RESUME"},
    {R_FLASH_AT, TIMERS, "QTM_FLASH_DISTANCE"},
    {R_FLASH_MS, TIMERS, "QTM_FLASH_EVERY"},
    {R_FLASH_MASK, TIMERS, "QTM_FORMAT"},
    {R_SECONDS, TIMERS, "QTM_FORMAT"},
    {R_TRIGGER, FAMILY(TASK_LED), "DT_LED_KEY"},
    {R_TRIGGER, MOVEMENT, "MAIN"},
    {R_TRIGGER, FAMILY(TASK_DAC), "Q_DAC_WAVE"},
    {R_TRIGGER, FAMILY(TASK_DAC), "MAIN"},
    {R_IRQ, ALL_FAMILIES, "PIC_MASK"},
    {R_RIGHT, MOVEMENT, "DT_MOVE"},
    {R_RIGHT, MOVEMENT, "DT_ADVANCE"},
    {R_STEP, MOVEMENT, "DT_STEP"},
    {R_WRAP, MOVEMENT, "DT_ADVANCE"},
    {R_DIGITS, FAMILY(TASK_SCROLL), "DT_CONTENTS"},
    {R_DIGIT_LEN, FAMILY(TASK_SCROLL), "DT_LENGTH"},
    {R_ADC_WAIT, ADCS, "Q_ADC_POLL"},
    {R_ADC_WAIT, ADCS, "Q_ADC_START_NEXT"},
    {R_ADC_WAIT, ADCS, "Q_ADC_STEP"},
    {R_THRESHOLD, ADCS, "Q_ADC_OUTPUT"},
    {R_ADC_ACTION, ADCS, "Q_ADC_OUTPUT"},
    {R_WAVE, FAMILY(TASK_DAC), "Q_DAC_WAVE"},
    {R_WAVE, FAMILY(TASK_DAC), "MAIN"},
    {R_WAVE, TIMERS, "QTM_TICK"},
    {R_WAVE_KEY, FAMILY(TASK_DAC), "MAIN"},
    {R_PATTERN, FAMILY(TASK_SRAM), "Q_SRAM_PATTERN"},
    {R_PPI, ALL_FAMILIES, "PPI_BASE"},
    {R_PIT, ALL_FAMILIES, "PIT_BASE"},
    {R_ADC, ALL_FAMILIES, "ADC_BASE"},
    {R_DAC, ALL_FAMILIES, "DAC_BASE"},
    {R_AUX_DAC, TIMERS, "QTM_TICK"}
};

static const char *text_start(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static const char *line_after(const char *s) {
    while (*s && *s != '\r' && *s != '\n') s++;
    if (*s == '\r') s++;
    if (*s == '\n') s++;
    return s;
}

static int ascii_upper(int ch) {
    return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}

static int symbol_char(int ch) {
    int upper = ascii_upper(ch);
    return (upper >= 'A' && upper <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '_' || ch == '@' || ch == '$' || ch == '?';
}

/* Do not accept aliases which happen to start with the same letters. */
static const char *after_token(const char *s, const char *word) {
    while (*word)
        if (ascii_upper((unsigned char)*s++) != *word++) return NULL;
    return symbol_char((unsigned char)*s) ? NULL : s;
}

static int is_declaration(const char *line, const char *symbol) {
    static const char *const words[] = {"EQU", "DB", "DW", "DD", "LABEL", "SEGMENT"};
    const char *end = after_token(text_start(line), symbol);
    unsigned i;
    if (!end) return 0;
    if (*end == '=') return 1;
    end = text_start(end);
    if (*end == ':') return 1;
    for (i = 0; i < sizeof(words) / sizeof(words[0]); i++)
        if (after_token(end, words[i])) return 1;
    return 0;
}

static int find_declaration(const char *text, const char *symbol) {
    int n = 1;
    for (; *text; text = line_after(text), n++)
        if (is_declaration(text, symbol)) return n;
    return 0;
}

static int is_instruction(const char *line, const char *opcode, const char *operand) {
    const char *tail = after_token(text_start(line), opcode);
    return tail && (*tail == ' ' || *tail == '\t') &&
           after_token(text_start(tail), operand) != NULL;
}

static int reload_line(const char *text) {
    static const char init[] = "; ===== 用户初始化（USER INIT，此时中断关闭） =====";
    const char *next, *start;
    int n = 1, in_init = 0;
    for (; *text; text = line_after(text), n++) {
        if (!in_init) {
            if (!strncmp(text_start(text), init, sizeof(init) - 1)) in_init = 1;
            continue;
        }
        if (is_declaration(text, "MAIN")) return 0;
        if (!is_instruction(text, "MOV", "AX")) continue;
        next = line_after(text);
        while (*next) {
            start = text_start(next);
            if (*start != ';' && *start != '\r' && *start != '\n') break;
            next = line_after(next);
        }
        if (is_instruction(next, "CALL", "PIT_MODE3")) return n;
    }
    return 0;
}

static int memory_parameter_line(const char *text, int field) {
    const char *operand = field == R_MEM_ADDR ? "SI" : "CX";
    int n = 1, candidate = 0, in_main = 0;
    for (; *text; text = line_after(text), n++) {
        if (is_declaration(text, "MAIN")) {
            in_main = 1;
            continue;
        }
        if (!in_main) continue;
        if (is_declaration(text, "Q_SRAM_WRITE")) return candidate;
        if (is_instruction(text, "MOV", operand)) candidate = n;
    }
    return 0;
}

static int inactive_field(const int *r, int field) {
    int kind = r[R_KIND], trigger = r[R_TRIGGER];
    if (field == R_START_KEY && (kind == TASK_LED || kind == TASK_SCROLL))
        return trigger != TASK_KEY;
    if (field == R_THRESHOLD || field == R_ADC_ACTION) return r[R_THRESHOLD] < 0;
    if (field == R_FLASH_MS || field == R_FLASH_MASK) return r[R_FLASH_AT] < 0;
    if (field == R_TRIGGER || field == R_RIGHT || field == R_STEP || field == R_WRAP)
        return kind == TASK_SCROLL && trigger == TASK_CLOCK && !r[R_MS];
    if (field == R_WAVE && (kind == TASK_UP || kind == TASK_DOWN)) return !r[R_AUX_DAC];
    if (field == R_WAVE_KEY) return r[R_WAVE_KEY] < 0;
    if (field == R_AUX_DAC) return !r[R_AUX_DAC];
    return 0;
}

int task_line(const TaskSpec *spec, const char *asm_text, int field,
              const char **anchor) {
    unsigned i, family;
    const int *r;
    int n, kind;
    if (anchor) *anchor = NULL;
    if (!spec || !asm_text || field < 0 || field >= R_COUNT) return 0;
    r = spec->v;
    kind = r[R_KIND];
    if (kind < 0 || kind >= TASK_KIND_COUNT || inactive_field(r, field)) return 0;
    family = FAMILY(kind);
    if (field == R_MS && !(family & TIMERS) && r[R_MS] > 0 &&
        ((family & (ADCS | FAMILY(TASK_DAC))) ||
         ((family & MOVEMENT) && r[R_TRIGGER] == TASK_CLOCK))) {
        n = reload_line(asm_text);
        if (n && anchor) *anchor = "MOV AX";
        return n;
    }
    if (kind == TASK_SRAM && (field == R_MEM_ADDR || field == R_MEM_COUNT)) {
        n = memory_parameter_line(asm_text, field);
        if (n && anchor) *anchor = field == R_MEM_ADDR ? "MOV SI" : "MOV CX";
        return n;
    }
    for (i = 0; i < sizeof(locations) / sizeof(locations[0]); i++) {
        const FieldLocation *location = &locations[i];
        if (location->field != field || !(family & location->families)) continue;
        n = find_declaration(asm_text, location->symbol);
        if (n) {
            if (anchor) *anchor = location->symbol;
            return n;
        }
    }
    return 0;
}
