#ifndef MICROASM_COMBO_SRAM_GROUP_READ_H
#define MICROASM_COMBO_SRAM_GROUP_READ_H

#include "combosramcapture.h"

#define COMBO_SRAM_GROUP_READ_VALID 0x200u

typedef struct {
    unsigned mask, index_slot, limit;
    unsigned destination[COMBO_SRAM_RECORDS];
    int advance, only_valid;
} ComboSramGroupRead;

/* Same common-index argument as capture. Bit 9 requires every selected field
 * to be marked valid. extra names distinct destinations 0 (current value) and
 * 1..8 (Vn); no destination can equal the index while advance is enabled. */
const char *combo_sram_group_read_access(const ComboSramLayout *layout, int arg, int extra,
                                         ComboSramGroupRead *access);
void combo_sram_group_read_track(ComboSramLayout *layout, ComboSramSparsePlan *sparse,
                                 const ComboSramGroupRead *access);

/* Range and validity are checked before any SRAM reads. All results are read
 * before committing to values. A skipped read leaves all values unchanged. */
int combo_sram_group_read_run(const ComboSramLayout *layout, const ComboSramValidity *valid,
                              const ComboSramGroupRead *access, unsigned values[COMBO_VAR_LIMIT + 1u],
                              const unsigned char memory[COMBO_SRAM_BYTES]);
void combo_sram_group_read_emit(unsigned row, TaskWriter *code);
void combo_sram_group_read_helper(const ComboSramLayout *layout, const ComboSramGroupRead *access,
                                  unsigned row, TaskWriter *code);
void combo_sram_group_read_describe(int arg, int extra, TaskWriter *code);

#endif
