#ifndef MICROASM_COMBO_REUSE_H
#define MICROASM_COMBO_REUSE_H

#include "project.h"
#include "comboadcband.h"
#include "combodelays.h"
#include "comboperiodic.h"
#include "combosramrecords.h"

typedef struct {
    int var[COMBO_VAR_LIMIT];   /* Source V1..V8 to destination V1..V8. */
    int clock[COMBO_AUX_CLOCKS]; /* Source T2..T3 to destination T2..T3. */
    int delay[COMBO_DELAY_SLOTS]; /* Source delay slots to destination slots, 1..4. */
    int periodic[COMBO_PERIODIC_SLOTS]; /* Source periodic slots to destination slots, 1..4. */
    int adc_session[COMBO_ADC_BAND_SESSION_LIMIT]; /* Source managed ADC sessions to destination IDs. */
    int sram_record[COMBO_SRAM_RECORDS]; /* Source records to destination IDs, 1..4. */
    int sram_offset[COMBO_SRAM_RECORDS]; /* Explicit destination byte offsets, 0000H..3FFFH. */
    unsigned sram_explicit_offsets; /* Bit i distinguishes an explicit offset from the source default. */
} ComboReuseBindings;

typedef struct {
    int source_first, source_end, target_first, target_end;
    unsigned vars, clocks; /* Referenced source slots, bit 0 = V1/T2. */
    unsigned shared_vars, shared_clocks; /* Occupied destination slots. */
    unsigned delays, periodic; /* Referenced source slots, bit 0 = slot 1. */
    unsigned shared_delays, shared_periodic; /* Occupied destination slots. */
    unsigned adc_sessions, shared_adc_sessions; /* One bit per source/destination session. */
    unsigned sram_records, shared_sram_records; /* One bit per source/destination record. */
    unsigned sram_source_base[COMBO_SRAM_RECORDS];
    ComboReuseBindings resolved;
} ComboReuseReview;

enum ComboReuseGroupStatus {
    COMBO_REUSE_GROUP_NONE, COMBO_REUSE_GROUP_SELECTED, COMBO_REUSE_GROUP_DEPENDENCY
};

typedef struct {
    ComboReuseReview bindings;
    /* Entries are keyed by zero-based source group leader. */
    unsigned char groups[COMBO_LIMIT];
    int group_count, row_count;
} ComboReuseSetReview;

/* Rows are zero-based, end exclusive. A child row selects its whole group. */
int combo_reuse_group(const ComboSpec *spec, int row, int *first, int *end);

/* The caller loads a saved Project via project_load. Inspect validates the
 * combination source and returns its references for the binding controls. */
const char *combo_reuse_inspect(const Project *source, int row, ComboReuseReview *review);

/* A zero entry keeps the source ID. A referenced delay or periodic slot
 * can share an existing matching provider. A locally armed timer slot needs
 * an unused destination slot. A managed ADC session may share an existing
 * session if its threshold and confirmation settings agree.
 * SRAM ID bindings keep the source byte offset unless the corresponding
 * explicit-offset bit is set. Other layout fields remain fixed. An existing
 * target definition must match the resulting layout.
 * Positive entries explicitly bind to a valid, distinct destination resource.
 * Preview appends one whole group to a copy, validates and generates it before
 * returning the candidate. Source/destination are immutable and candidate is
 * unchanged on error. Review/report can describe an unsuccessful attempt.
 * The caller keeps the source file path separately for provenance and reruns
 * preview against the current draft before committing an explicit application. */
const char *combo_reuse_preview(const Project *source, int row, const ComboSpec *destination,
                                const ComboReuseBindings *bindings, ComboSpec *candidate,
                                ComboReuseReview *review, char *report, size_t capacity);

/* Each requested row selects its whole group. Duplicate groups are folded and
 * selected groups are appended in source order. Optional dependency expansion
 * includes only uniquely identifiable source groups. Inspect returns its
 * selection and binding masks even when expansion needs a choice. */
const char *combo_reuse_set_inspect(const Project *source, const int *rows, unsigned count,
                                    int include_dependencies, const ComboSpec *destination,
                                    const ComboReuseBindings *bindings, ComboReuseSetReview *review);
const char *combo_reuse_set_preview(const Project *source, const int *rows, unsigned count,
                                    int include_dependencies, const ComboSpec *destination,
                                    const ComboReuseBindings *bindings, ComboSpec *candidate,
                                    ComboReuseSetReview *review, char *report, size_t capacity);

#endif
