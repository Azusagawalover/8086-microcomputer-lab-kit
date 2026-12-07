#ifndef MICROASM_COMBOPARSE_H
#define MICROASM_COMBOPARSE_H

#include <stddef.h>
#include "combonames.h"
#include "combo_rules.h"
#include "comboresource.h"

#define COMBO_TRACE_FRAGMENT_LIMIT 48

typedef struct {
    ComboSourceSpan event, condition, action;
} ComboRuleSource;

typedef struct {
    ComboSourceSpan source;
    int value;
} ComboSettingSource;

typedef struct {
    ComboRuleSource rule[COMBO_LIMIT];
    ComboSourceSpan pending[COMBO_TRACE_FRAGMENT_LIMIT];
    ComboSourceSpan hardware[COMBO_TRACE_FRAGMENT_LIMIT];
    unsigned pending_count, hardware_count, pending_omitted, hardware_omitted;
    ComboSettingSource setting[COMBO_SETTING_COUNT];
    ComboNames names;
} ComboParseTrace;

/* Parse explicitly worded combinations into an editable proposal.
 * notes are UTF-8 and include the original unrecognized fragments.
 * Failure leaves *out intact. NULL indicates at least one usable row.
 */
const char *combo_parse(const char *utf8, ComboSpec *out, char *notes, size_t cap);
const char *combo_parse_complete(const char *utf8, ComboSpec *out, char *notes,
                                 size_t cap, int *complete);

/* Rule spans use the same row indices as the successful proposal. Pending
 * and hardware spans can also be inspected after a parse failure. */
const char *combo_parse_traced(const char *utf8, ComboSpec *out, char *notes,
                               size_t cap, int *complete, ComboParseTrace *trace);

#endif
