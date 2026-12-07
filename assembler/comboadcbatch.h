#ifndef MICROASM_COMBO_ADC_BATCH_H
#define MICROASM_COMBO_ADC_BATCH_H

#include "combo.h"

#define COMBO_ADC_BATCH_MAX 255u

enum ComboAdcBatchStatistic {
    COMBO_ADC_BATCH_MEAN, COMBO_ADC_BATCH_MIN, COMBO_ADC_BATCH_MAXIMUM,
    COMBO_ADC_BATCH_SUM, COMBO_ADC_BATCH_COUNT, COMBO_ADC_BATCH_STAT_COUNT
};

typedef struct {
    unsigned target, count, sum, minimum, maximum;
    unsigned last[COMBO_ADC_BATCH_STAT_COUNT];
    unsigned binding, in_flight;
    int repeat, ready, pending;
} ComboAdcBatch;

/* CA_ADC_BATCH_START.extra: bit 0 repeats; bits 1..3 select the managed
 * ADC confirmation session (0 allows all accepted samples). */
int combo_adc_batch_options(unsigned repeat, unsigned session);
int combo_adc_batch_decode_options(int options, unsigned *repeat, unsigned *session);

/* Each feed is one accepted conversion, not one read of the last ADC value.
 * Starting clears the previous batch result and any pending completion.
 * Cancel discards collection and pending completion but retains the result.
 * Read returns 0 until a batch completes, with the destination left intact. */
int combo_adc_batch_start(ComboAdcBatch *batch, unsigned samples, int repeat);
int combo_adc_batch_start_scoped(ComboAdcBatch *batch, const ComboAdcBandPlan *plan,
                                 const ComboAdcBandState *bands, unsigned samples, int options);
void combo_adc_batch_begin(ComboAdcBatch *batch, unsigned eligible);
void combo_adc_batch_end_session(ComboAdcBatch *batch, const ComboAdcBandPlan *plan, unsigned session);
void combo_adc_batch_cancel(ComboAdcBatch *batch);
int combo_adc_batch_capture(ComboAdcBatch *batch, unsigned sample);
int combo_adc_batch_take(ComboAdcBatch *batch);
int combo_adc_batch_read(const ComboAdcBatch *batch, int statistic, unsigned *value);
const char *combo_adc_batch_stat_name(int statistic);

void combo_adc_batch_data(ComboAsm *assembly);
void combo_adc_batch_emit_start(unsigned samples, int repeat, TaskWriter *code);
void combo_adc_batch_emit_cancel(TaskWriter *code);
void combo_adc_batch_emit_store(unsigned slot, int statistic, int index, TaskWriter *code);
/* Call capture in C_ADC_FINISH with AL as the sample, before dispatching ADC_DONE.
 * Dispatch batch completion after the normal ADC_DONE handler for that pass. */
void combo_adc_batch_emit_capture(TaskWriter *code);
void combo_adc_batch_emit_done(unsigned event, TaskWriter *code);
void combo_adc_batch_helpers(TaskWriter *code);

void combo_adc_batch_binding_data(ComboAsm *assembly);
void combo_adc_batch_binding_helpers(TaskWriter *code);
void combo_adc_batch_emit_action(const ComboPlan *plan, const ComboRule *rule, int row, TaskWriter *code);
void combo_adc_batch_emit_end_session(const ComboPlan *plan, unsigned session, int row, TaskWriter *code);

#endif
