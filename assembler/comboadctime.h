#ifndef MICROASM_COMBO_ADC_TIME_H
#define MICROASM_COMBO_ADC_TIME_H

#include "combo.h"

#define COMBO_ADC_TIMEOUT_MAX_MS 65535u

enum ComboAdcTimeEvidence {
    COMBO_ADC_TIME_EOC_IRQ, COMBO_ADC_TIME_PA7_LOW, COMBO_ADC_TIME_PA7_HIGH
};

enum ComboAdcTimeHold {
    COMBO_ADC_TIME_READY, COMBO_ADC_TIME_WAIT_LOW, COMBO_ADC_TIME_WAIT_HIGH,
    COMBO_ADC_TIME_WAIT_IRQ
};

typedef struct {
    unsigned long left;
    unsigned skip;
    int dirty, due, hold;
} ComboAdcTime;

/* Only interrupt and PA7 wait modes have trustworthy completion evidence.
 * The target uses 18.432 kHz. Round up to whole actual PIT periods and add
 * one edge for unknown START phase. The response can lag queued periods.
 * This measures collected PIT ticks, not ideal wall time during IRQ loss. */
unsigned long combo_adc_time_ticks(int adc_mode, unsigned ms, unsigned reload);
int combo_adc_time_arm(ComboAdcTime *time, unsigned long ticks);
void combo_adc_time_sync(ComboAdcTime *time, unsigned queued);
void combo_adc_time_tick(ComboAdcTime *time);
void combo_adc_time_stop(ComboAdcTime *time);
void combo_adc_time_abandon(ComboAdcTime *time, int adc_mode, int busy_phase);
int combo_adc_time_observe(ComboAdcTime *time, int evidence);
int combo_adc_time_expire(ComboAdcTime *time, int adc_mode, int busy_phase);

/* Check the arm guard before START, then arm immediately after START.
 * The emitter snapshots old queued ticks and accepted IRQ counts.
 * Mark a period callback only when its current tick still sits in C_PITQ
 * even though TICK already ran. Collect completion evidence before CHECK. */
void combo_adc_time_data(unsigned long ticks, ComboAsm *assembly);
/* A guard can consume abandoned EOC evidence without allocating a PIT timeout. */
void combo_adc_time_guard_data(ComboAsm *assembly);
void combo_adc_time_guard_helpers(int adc_mode, TaskWriter *code);
void combo_adc_time_emit_arm_guard(TaskWriter *code, const char *end_label);
void combo_adc_time_emit_arm(TaskWriter *code);
void combo_adc_time_emit_stop(TaskWriter *code);
void combo_adc_time_emit_abandon(TaskWriter *code);
void combo_adc_time_emit_poll_guard(TaskWriter *code, const char *end_label);
void combo_adc_time_emit_irq_guard(TaskWriter *code, const char *end_label);
void combo_adc_time_emit_period_callback(int active, TaskWriter *code);
void combo_adc_time_emit_tick(TaskWriter *code);
void combo_adc_time_emit_check(TaskWriter *code);
/* Caller supplies legacy C_ADC_BUSY (0 = idle, 1 = wait low/IRQ, 2 = wait
 * high), C_ADC_EXPIRE (clear busy, latch timeout, leave last value),
 * C_PITQ, C_PIT_FIRST and PIC_PENDING for the stable PIT IRQ line. */
void combo_adc_time_helpers(int adc_mode, int pit_irq, TaskWriter *code);

#endif
