#ifndef MICROASM_COMBO_ADC_BAND_H
#define MICROASM_COMBO_ADC_BAND_H

#include "taskbuild.h"

#define COMBO_ADC_BAND_LIMIT 4u
#define COMBO_ADC_BAND_SAMPLE_LIMIT 16u
#define COMBO_ADC_BAND_SESSION_LIMIT 4u

enum ComboAdcBandEdge {
    COMBO_ADC_BAND_RISE = 1, COMBO_ADC_BAND_FALL = 2, COMBO_ADC_BAND_EITHER = 3
};

enum ComboAdcBandSessionOp {
    COMBO_ADC_BAND_SESSION_ARM, COMBO_ADC_BAND_SESSION_CLOSE
};

typedef struct {
    unsigned char low, high;
    unsigned char rise_samples, fall_samples, initial_edges, session;
} ComboAdcBand;

typedef struct {
    ComboAdcBand band[COMBO_ADC_BAND_LIMIT];
    unsigned count, confirmation, managed, mean;
} ComboAdcBandPlan;

typedef struct {
    unsigned char side[COMBO_ADC_BAND_LIMIT];
    unsigned char candidate[COMBO_ADC_BAND_LIMIT], streak[COMBO_ADC_BAND_LIMIT];
    unsigned short sum[COMBO_ADC_BAND_LIMIT];
    unsigned char mean[COMBO_ADC_BAND_LIMIT], current_mean[COMBO_ADC_BAND_LIMIT];
    unsigned pending, active, eligible;
} ComboAdcBandState;

/* Bits 0..7 low, 8..15 high, 16..17 listening edges, 18..21 rise samples
 * minus one, 22..25 fall samples minus one, 26..27 initial notification edges,
 * and 28..30 session ID (0 persistent, 1..4 managed).
 * Bounds are inclusive and low < high. A single threshold T uses T-1/T.
 * The original encoding is unchanged with counts of one and silent startup. */
int combo_adc_band_arg(unsigned low, unsigned high, unsigned edges);
int combo_adc_band_decode(int arg, unsigned *low, unsigned *high, unsigned *edges);
int combo_adc_band_confirm_arg(unsigned low, unsigned high, unsigned edges,
                               unsigned rise_samples, unsigned fall_samples, unsigned initial_edges);
int combo_adc_band_session_arg(int arg, unsigned session);
int combo_adc_band_decode_confirm(int arg, ComboAdcBand *band, unsigned *edges);
const char *combo_adc_band_watch(ComboAdcBandPlan *plan, int arg);
unsigned combo_adc_band_mask(const ComboAdcBandPlan *plan, int arg);
/* The plan index is zero-based and COMBO_ADC_BAND_LIMIT means no match. */
unsigned combo_adc_band_index(const ComboAdcBandPlan *plan, int arg);
unsigned combo_adc_band_session_index(const ComboAdcBandPlan *plan, unsigned session);
void combo_adc_band_session_control(const ComboAdcBandPlan *plan, ComboAdcBandState *state,
                                    unsigned session, unsigned operation);

/* Capture once for a successful conversion. Bands share state regardless of
 * which directions the rules listen to. The caller clears pending after
 * dispatching one event so simultaneous rows run in their original order. */
void combo_adc_band_capture(const ComboAdcBandPlan *plan, ComboAdcBandState *state,
                            unsigned value);
/* Only an accepted START admits an in-flight conversion to the active sessions. */
void combo_adc_band_begin(ComboAdcBandState *state);
void combo_adc_band_break(const ComboAdcBandPlan *plan, ComboAdcBandState *state);
void combo_adc_band_data(const ComboAdcBandPlan *plan, TaskWriter *data, TaskWriter *init);
void combo_adc_band_helpers(const ComboAdcBandPlan *plan, TaskWriter *code);
void combo_adc_band_emit_begin(const ComboAdcBandPlan *plan, TaskWriter *code);
void combo_adc_band_emit_session(const ComboAdcBandPlan *plan, unsigned session,
                                 unsigned operation, TaskWriter *code);
void combo_adc_band_emit_break(const ComboAdcBandPlan *plan, const char *end_label, TaskWriter *code);
void combo_adc_band_dispatch(const ComboAdcBandPlan *plan, int event, TaskWriter *code);
void combo_adc_band_emit_mean(unsigned watch, unsigned destination, TaskWriter *code);

#endif
