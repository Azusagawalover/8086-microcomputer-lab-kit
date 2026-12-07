#ifndef ASM_TIMELINE_H
#define ASM_TIMELINE_H

#include "project.h"

#define TRACE_HISTORY 24
#define TRACE_LINE_CAP 280
#define TRACE_MAX_STEPS 1000U

typedef struct {
    int ready;
    int preset;
    int phase;
    int clock;
    int irq;
    int irq_enabled;
    int start_key;
    int pause_key;
    int clear_key;
    int out0;
    unsigned limit;
    unsigned value;
    unsigned long first_reload;
    unsigned long repeat_reload;
    unsigned long remaining;
    unsigned long event_number;
    unsigned log_size;
    unsigned log_next;
    char log[TRACE_HISTORY][TRACE_LINE_CAP];
} LabTrace;

/* Return NULL on success, or a static UTF-8 error. Initialize with the
 * current engineering settings before using a trace. Use timing-specific
 * overrides of the S03, S06 and S07 setups. Call again to reset.
 */
const char *trace_init(LabTrace *trace, const Project *project);
const char *trace_key(LabTrace *trace, int hex_key);

/* With the board clock, one step models one reload interval. With an
 * external pulse source, one step is one pulse on CLK0. The output is an
 * idealized timing model of the supported code, with no hardware access.
 */
const char *trace_tick(LabTrace *trace, unsigned steps);
const char *trace_render(const LabTrace *trace, char *out, size_t capacity);

#endif
