#ifndef MICROASM_COMBO_SRAM_INDEXED_H
#define MICROASM_COMBO_SRAM_INDEXED_H

#include "combosramrecords.h"

/* Internal operation order. The combination rule IDs are assigned at merge. */
enum ComboSramIndexedOp {
    COMBO_SRAM_LOAD_VAR,
    COMBO_SRAM_STORE_VAR,
    COMBO_SRAM_NEXT_VALID,
    COMBO_SRAM_VALID_COUNT,
    COMBO_SRAM_CLEAR_VALID,
    COMBO_SRAM_INDEXED_COUNT
};

enum ComboSramIndexedResult {
    COMBO_SRAM_SKIPPED,
    COMBO_SRAM_READ,
    COMBO_SRAM_WRITTEN,
    COMBO_SRAM_COUNTED,
    COMBO_SRAM_CLEARED
};

typedef struct {
    int operation;
    unsigned record, index_slot, value_slot;
} ComboSramIndexedAccess;

typedef struct {
    unsigned count[COMBO_SRAM_RECORDS], next[COMBO_SRAM_RECORDS], first[COMBO_SRAM_RECORDS];
    unsigned char marks[COMBO_SRAM_BYTES / 8u];
} ComboSramValidity;

typedef struct {
    unsigned tracked, scan; /* Bit 0 = R1. */
} ComboSramSparsePlan;

/* arg = record:16 | index variable:0 (1..8 for dynamic access, otherwise 0).
 * extra = value variable as in v16. CLEAR_VALID takes extra 0. */
const char *combo_sram_indexed_access(const ComboSramLayout *layout, int operation, int arg, int extra,
                                     ComboSramIndexedAccess *access);
void combo_sram_indexed_track(ComboSramLayout *layout, ComboSramSparsePlan *plan,
                             const ComboSramIndexedAccess *access);

/* Call after an actual v16 fixed/sequential write to a tracked record.
 * Clearing valid marks does not access the SRAM window. */
void combo_sram_valid_mark(ComboSramValidity *state, unsigned record, unsigned offset);
int combo_sram_valid_contains(const ComboSramValidity *state, unsigned offset);
void combo_sram_valid_rewind(ComboSramValidity *state, unsigned record);
int combo_sram_indexed_run(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                           ComboSramValidity *state, ComboSramCursors *cursors,
                           const ComboSramIndexedAccess *access, unsigned char memory[COMBO_SRAM_BYTES],
                           unsigned dynamic_index, unsigned *value, int adc_valid, unsigned *offset);

void combo_sram_sparse_data(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                            TaskWriter *data, TaskWriter *init);
void combo_sram_sparse_helpers(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                               TaskWriter *code);
/* V16 write hook: SI holds the just-written byte offset. */
void combo_sram_sparse_emit_mark(const ComboSramSparsePlan *plan, unsigned record, TaskWriter *code);
void combo_sram_sparse_emit_rewind(const ComboSramSparsePlan *plan, unsigned record, TaskWriter *code);
void combo_sram_indexed_emit(const ComboSramLayout *layout, const ComboSramSparsePlan *plan,
                             const ComboSramIndexedAccess *access, unsigned row, TaskWriter *code);

#endif
