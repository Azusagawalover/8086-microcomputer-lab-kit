#ifndef MICROASM_COMBO_H
#define MICROASM_COMBO_H

#include "combo_rules.h"
#include "comboresource.h"
#include "combogestures.h"
#include "comboperiodic.h"
#include "taskbuild.h"
#include "comboadcband.h"
#include "combosramread.h"

typedef struct {
    unsigned mask, irq, tick_ms, reload, vars, clocks, delays, delay_full, gestures;
    unsigned periodic, periodic_events, periodic_variable;
    ComboGestureConfig gesture;
    ComboAdcBandPlan adc_bands;
    unsigned char adc_mean_watch[COMBO_LIMIT];
    unsigned adc_batch_sessions;
    WireConfig wire;
    int ppi, preset;
    int timer, led, display, switches, key, adc, dac, sram, verify_words, log_adc;
    int zone_blink, zone_freeze, pit_wave, ext_clock, dac_table, adc_batch;
    int zone_hold;
    int adc_guard;
    unsigned long adc_timeout_ticks;
    int legacy_sram;
    ComboSramLayout records;
    ComboSramSparsePlan sram_sparse;
} ComboPlan;

typedef struct {
    TaskWriter main, data, init;
} ComboAsm;

/* Validate first, then generate. A failure leaves the target project intact. */
const char *combo_plan(const ComboSpec *spec, ComboPlan *plan);
const char *combo_plan_ex(const ComboSpec *spec, ComboPlan *plan, ComboPlanIssue *issue);
const char *combo_build(const ComboSpec *spec, Project *project);
const char *combo_build_ex(const ComboSpec *spec, Project *project, ComboPlanIssue *issue);
int combo_display_range(int mask, int *first, int *width);
unsigned combo_pit_reload(unsigned milliseconds);
unsigned combo_used_vars(const ComboSpec *spec);
unsigned combo_gesture_event_kind(int event);

/* Validate one rule and inspect its variable references without planning hardware. */
const char *combo_validate_row(const ComboRule *row, int adc_mode);
unsigned combo_rule_used_vars(const ComboRule *row);

/* A group starts with a real event and ends before the next real event.
 * A branch starts at the group leader, ELSE_IF or ELSE and includes its
 * trailing CHAIN actions. Branch helpers return -1 for an invalid index. */
int combo_group_member(int event);
int combo_group_end(const ComboSpec *spec, int leader, int *else_row);
int combo_branch_start(const ComboSpec *spec, int row);
int combo_branch_end(const ComboSpec *spec, int start);
int combo_group_has_else_if(const ComboSpec *spec, int leader);
const char *combo_validate_groups(const ComboSpec *spec);

/* Private emitter interfaces. Actions emit the individual rule body. */
void combo_schedule(const ComboSpec*,const ComboPlan*,ComboAsm*);
void combo_action(const ComboRule*,int,const ComboPlan*,ComboAsm*);
void combo_action_data(const ComboSpec*,const ComboPlan*,ComboAsm*);
void combo_action_helpers(const ComboSpec*,const ComboPlan*,ComboAsm*);
void combo_device_action(const ComboRule*,int,const ComboPlan*,ComboAsm*);
void combo_device_data(const ComboSpec*,const ComboPlan*,ComboAsm*);
void combo_device_helpers(const ComboSpec*,const ComboPlan*,ComboAsm*);

#endif
