#ifndef MICROASM_COMBO_SRAM_RECORDS_H
#define MICROASM_COMBO_SRAM_RECORDS_H

#include "taskbuild.h"

#define COMBO_SRAM_BYTES 0x4000u
#define COMBO_SRAM_RECORDS 4u
#define COMBO_SRAM_VALUE_ADC 9u

enum ComboSramRecordOp {
    COMBO_SRAM_OP_DEFINE = 71,
    COMBO_SRAM_OP_LOAD,
    COMBO_SRAM_OP_STORE,
    COMBO_SRAM_OP_APPEND,
    COMBO_SRAM_OP_NEXT,
    COMBO_SRAM_OP_REWIND
};

typedef struct {
    unsigned base, count, stride, width;
} ComboSramRecord;

typedef struct {
    unsigned short offset, value;
    unsigned char width;
} ComboSramWrite;

typedef struct {
    ComboSramRecord record[COMBO_SRAM_RECORDS];
    unsigned read_cursor, write_cursor; /* Bit 0 = R1. */
    int byte_load, byte_store;
} ComboSramLayout;

typedef struct {
    int operation;
    unsigned record, index, value_slot;
} ComboSramAccess;

typedef struct {
    unsigned read[COMBO_SRAM_RECORDS], write[COMBO_SRAM_RECORDS];
} ComboSramCursors;

/* Define: arg = record:16 | word:14 | byte offset:0.
 * extra = (count - 1):14 | (stride - 1):0. The record IDs are R1..R4.
 * Load/store: arg = record:16 | element index:0. Append/next/rewind
 * use element index 0. Access extra = 0 (value), 1..8 (Vn), or 9 (ADC).
 * ADC is a write source only. Rewind takes extra 0 and resets both cursors.
 */
const char *combo_sram_record_pack(unsigned slot, const ComboSramRecord *record,
                                  int *arg, int *extra);
const char *combo_sram_record_define(ComboSramLayout *layout, int arg, int extra);
const char *combo_sram_record_check(const ComboSramLayout *layout,
                                   int legacy_base, int legacy_words, int legacy_active);
const char *combo_sram_record_access(const ComboSramLayout *layout, int operation,
                                    int arg, int extra, ComboSramAccess *access);
void combo_sram_record_track(ComboSramLayout *layout, const ComboSramAccess *access);

/* Offsets and widths have already been validated by the layout planner.
 * A byte write changes only its byte. A word uses low byte, then high byte. */
unsigned combo_sram_read(const unsigned char memory[COMBO_SRAM_BYTES], unsigned offset, unsigned width);
void combo_sram_write(unsigned char memory[COMBO_SRAM_BYTES], unsigned offset, unsigned width, unsigned value);

/* Caller zeroes the cursor state and supplies the shared SRAM backing memory.
 * value is the chosen source or destination. A skipped ADC write keeps the
 * cursor unchanged. Returns 1 when an element is read or written (address is
 * then reported), 0 when skipped or after rewinding. */
int combo_sram_record_run(const ComboSramLayout *layout, ComboSramCursors *cursors,
                          const ComboSramAccess *access, unsigned char memory[COMBO_SRAM_BYTES],
                          unsigned *value, int adc_valid, unsigned *address);

/* These emit the already planned layout. row is the unique 1-based rule ID.
 * The word helpers come from M_SRAM; ADC validity/value use C_ADC_* if needed. */
void combo_sram_record_data(const ComboSramLayout *layout, TaskWriter *data, TaskWriter *init);
void combo_sram_record_emit(const ComboSramLayout *layout, const ComboSramAccess *access,
                            unsigned row, int mark_write, TaskWriter *code);
void combo_sram_record_helpers(const ComboSramLayout *layout, TaskWriter *code);

#endif
