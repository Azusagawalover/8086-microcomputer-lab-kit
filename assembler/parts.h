#ifndef ASM_PARTS_H
#define ASM_PARTS_H

#include "assist.h"

#define PART_FIELDS 10
#define PART_TEXT_CAP 1536
#define PART_DAC_PLAYLIST_LIMIT 64
#define PART_ZONE_CAP 65536
#define PART_WIRE_CAP 8192
#define PART_JOBS 12

enum {
    PART_PPI, PART_PIT, PART_PIC, PART_SEG, PART_KEY, PART_ADC, PART_DAC, PART_SRAM,
    PART_SWITCH, PART_LED, PART_PULSE, PART_DELAY, PART_TDX, PART_LINK, PART_COUNT
};
enum { PART_DATA, PART_INIT, PART_MAIN, PART_PROC, PART_WIRE, PART_ZONE_COUNT };
enum { PART_ROUTE_PIT, PART_ROUTE_ADC, PART_ROUTE_KK1, PART_ROUTE_KK2 };
enum { PART_PA, PART_PB, PART_PCL, PART_PCH };
enum { PART_OUTPUT, PART_INPUT };
enum { PART_KEY_NUMBER = 8 };
enum { PART_PIT_OUT_LATCH = 4 };
enum { PART_ADC_QUERY_PC4 = 4 };
enum { PART_SEG_PC_RAW = 16, PART_SEG_PC_LATCH, PART_SEG_ADC_VOLTAGE };
enum { PART_SEG_RING = 19, PART_SEG_BOUNCE };
enum {
    PART_DAC_SINGLE_CYCLE = 9, PART_DAC_SINGLE_CYCLE_PIT, PART_DAC_WAVE_CALLS,
    PART_DAC_BACKGROUND, PART_DAC_PLAYLIST, PART_DAC_HALF_RECTIFIED,
    PART_DAC_TRAPEZOID, PART_DAC_DUTY, PART_DAC_ASYM_TRIANGLE,
    PART_DAC_SWITCH_MAP
};

typedef struct {
    const char *label;
    const char *choices;  /* NULL for numeric, otherwise pipe-separated zero-based choices. */
    int min, max, initial;
    unsigned modes;      /* Bits 1..31 identify modes where the field appears. */
} PartField;

typedef struct {
    const char *name;
    const char *modes;    /* Pipe-separated, first entry always uses the original template. */
    int module;           /* Base M_* checkbox or -1 for optional utility blocks. */
    PartField fields[PART_FIELDS];
    const char *text_labels[2];
    unsigned text_modes[2];
    const char *text_default[2];
} PartSpec;

typedef struct {
    int mode;
    int value[PART_FIELDS];
    char text[2][PART_TEXT_CAP];
} PartChoice;

#define PART_KEY_COUNT 16
#define PART_PULSE_COUNT 2
#define PART_SWITCH_COUNT 8
#define PART_RULE_COUNT 12
#define PART_ACTION_TEXT_CAP 384
#define PART_RULE_NAME_CAP 48
#define PART_HOOK_COUNT 3

enum {
    PAK_NONE, PAK_PB_FIXED, PAK_PB_ADC, PAK_DAC_FIXED, PAK_DAC_ADC,
    PAK_ADC_REQUEST, PAK_LED_STEP, PAK_DAC_STEP, PAK_SRAM_RUN, PAK_SRAM_ADC,
    PAK_TDX_RUN, PAK_PIT_RELOAD, PAK_SEG_ADC, PAK_LED_SET, PAK_LED_RESET,
    PAK_LED_REVERSE, PAK_LED_PAUSE, PAK_SEG_CLEAR, PAK_SEG_FIXED, PAK_SEG_STEP,
    PAK_SEG_RESET, PAK_SEG_PAUSE, PAK_KEY_ADD, PAK_KEY_SUB, PAK_KEY_ZERO,
    PAK_KEY_TOGGLE, PAK_BSR, PAK_TDX_CHAR, PAK_BREAK, PAK_EXIT, PAK_CALL,
    PAK_INLINE, PAK_PIT_NEXT, PAK_PIT_FIRST, PAK_DAC_NEXT_WAVE, PAK_DAC_RESTART,
    PAK_DAC_PAUSE, PAK_DAC_RESUME, PAK_DAC_SELECT, PAK_IRQ_MASK,
    PAK_SEG_U8_DEC, PAK_SEG_U8_HEX, PAK_SEG_U16_DEC, PAK_SEG_U16_HEX,
    PAK_PIT_RELOAD_CHANNEL, PAK_DAC_START_WAVE, PAK_DAC_STOP, PAK_DAC_START_SEQUENCE,
    PAK_DAC_KEY_NUMBER, PAK_COUNT
};
enum {
    PEV_NONE, PEV_PIT, PEV_ADC, PEV_ADC_GE, PEV_ADC_LT, PEV_KK1, PEV_KK2,
    PEV_KEY, PEV_SWITCH, PEV_SWITCH_EQ, PEV_INIT, PEV_MAIN, PEV_SRAM_FAIL,
    PEV_KEY_ANY, PEV_SRAM_DONE, PEV_DAC_DONE, PEV_KEY_NUMBER_CONFIRMED,
    PEV_COUNT
};
enum { PCO_ALWAYS, PCO_EQ, PCO_NE, PCO_GE, PCO_LT, PCO_COUNT };
enum { PKB_INHERIT, PKB_REPLACE, PKB_ALONGSIDE, PKB_IGNORE, PKB_COUNT };
enum { PKT_INHERIT, PKT_PRESS, PKT_RELEASE, PKT_LONG, PKT_REPEAT, PKT_COUNT };
enum { PH_INIT, PH_MAIN, PH_EVENT };

typedef struct {
    int kind, value;
    char text[PART_ACTION_TEXT_CAP];
} PartAction;

typedef struct {
    int behavior, trigger, hold_ms, repeat_ms;
    PartAction action[2];
} PartKeyRule;

typedef struct {
    int event, argument, repeat, condition, compare;
    char variable[PART_RULE_NAME_CAP];
    PartAction action[2];
} PartRule;

typedef struct {
    int event, argument;
    PartAction slot[PART_HOOK_COUNT];
} PartHook;

typedef struct {
    PartChoice item[PART_COUNT];
    PartKeyRule key[PART_KEY_COUNT];
    PartRule rule[PART_RULE_COUNT];
    PartHook hook[PART_COUNT];
    int countdown_key[3];  /* 0 selects the default A/B/C, otherwise hexadecimal key code. */
    PartAction pulse_action[PART_PULSE_COUNT][2];
    PartAction switch_action[PART_SWITCH_COUNT][2][2];  /* Per bit, rising and falling. */
} PartsProfile;

typedef struct {
    unsigned long counts;
    const char *procedure;
} PartJob;

typedef struct {
    AsmConfig cfg;
    WireConfig wire;
    char zone[PART_ZONE_COUNT][PART_ZONE_CAP];
    size_t used[PART_ZONE_COUNT];
    char irq_code[2][PART_TEXT_CAP];
    char preset_main[PART_ZONE_CAP];
    char preset_init[PART_ZONE_CAP];
    int irq_custom;       /* nonzero = replace both PIC service bodies */
    unsigned irq_sti;    /* bit0 MIR6, bit1 MIR7 */
    int direction[4];    /* -1 unclaimed */
    unsigned claimed_channels;
    unsigned claimed_routes;
    unsigned reserved_mir;
    int preset_raw_kk1;
    int preset_pit_events;
    int timer_profile;   /* nonzero = custom 8254 wiring supplied */
    int raw_pit_wiring; /* USER INIT owns counter 0 alongside scheduled jobs */
    int effective_tick_irq;
    int dac_once_irq;       /* MIR number for the DAC single-cycle trigger. */
    int seg_latch_irq;      /* MIR number for the PC display capture, zero if disabled. */
    int init_adc;        /* internal reserved for specialized ADC */
    int custom_display;
    int custom_pb;
    int custom_numeric_display;
    unsigned custom_serial;
    PartJob jobs[PART_JOBS];
    int job_count;
    const char *error;
} PartOutput;

extern const PartSpec part_specs_io[5];      /* PPI, SWITCH, LED, PULSE, DELAY */
extern const PartSpec part_specs_time[2];    /* PIT, PIC */
extern const PartSpec part_specs_display[2]; /* SEG, KEY */
extern const PartSpec part_specs_analog[4];  /* ADC, DAC, SRAM, TDX */

const PartSpec *parts_spec(int part);
const PartField *parts_field(int part, int field, int mode);
int parts_active(const PartsProfile *profile);
int parts_manual_dac_active(const PartsProfile *profile, const char *name, unsigned mask);
void parts_dac_manual_emit(PartOutput *out, const PartsProfile *profile, unsigned selected);
void parts_defaults(PartsProfile *profile);
int parts_pit_events_available(const PartsProfile *profile);
int parts_keys_active(const PartsProfile *profile);
unsigned parts_pulse_action_mask(const PartsProfile *profile);
unsigned parts_switch_action_mask(const PartsProfile *profile);
int parts_extensions_active(const PartsProfile *profile);
const char *parts_action_choices(void);
const char *parts_event_choices(void);
const char *parts_condition_choices(void);
const char *parts_validate(const PartsProfile *profile);
void parts_put(PartOutput *out, int zone, const char *format, ...);
void parts_use(PartOutput *out, int module);
void parts_direction(PartOutput *out, int port, int input);
void parts_route(PartOutput *out, int source, int mir);
void parts_claim_channel(PartOutput *out, int channel);
void parts_schedule(PartOutput *out, unsigned long counts, const char *procedure);
unsigned long parts_counts_ms(int ms);
int parts_name_ok(const char *name);
int parts_seg_glyph(unsigned char c);
void parts_emit_segment_number(PartOutput *out);

void parts_io(PartOutput *out, const PartsProfile *profile);
const char *parts_led_count_name(const char *name);
void parts_time(PartOutput *out, const PartsProfile *profile);
void parts_time_main(PartOutput *out, const PartsProfile *profile);
void parts_display(PartOutput *out, const PartsProfile *profile);
void parts_key_finish(PartOutput *out, const PartsProfile *profile);
void parts_analog(PartOutput *out, const PartsProfile *profile);
typedef struct {
    unsigned wave, ms, reload;
} DacSequenceRound;

typedef struct {
    unsigned bit;
    DacSequenceRound round;
} DacSwitchRound;

const char *parts_dac_wave_name(unsigned wave);
const char *parts_dac_wave_token(unsigned wave);
int parts_dac_parse_playlist(const char *text, DacSequenceRound *rounds, const char **problem);
int parts_dac_parse_switch_map(const char *text, DacSwitchRound *rounds, const char **problem);
void parts_dac_background(PartOutput *out, const PartsProfile *profile);
void parts_tdx(PartOutput *out, const PartsProfile *profile);

const char *parts_build(const PartsProfile *profile, const AsmConfig *cfg,
                        const WireConfig *wire, char *code, size_t code_capacity,
                        char *wiring, size_t wiring_capacity);
const char *parts_resolve(const PartsProfile *profile, const AsmConfig *cfg,
                          const WireConfig *wire, AsmConfig *resolved, WireConfig *routes);
const char *parts_wiring(const PartsProfile *profile, const AsmConfig *cfg,
                         const WireConfig *wire, char *wiring, size_t capacity);
int parts_dialog(void *parent, unsigned module_mask, PartsProfile *profile);

#endif
