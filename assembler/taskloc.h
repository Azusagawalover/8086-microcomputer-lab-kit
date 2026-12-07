#ifndef ASM_TASK_LOCATION_H
#define ASM_TASK_LOCATION_H

#include "task_rules.h"

/* Return the 1-based generated source line for a field, or zero if the field
 * does not affect this task or its anchor is absent. *anchor, when supplied,
 * receives a static label or instruction name on success.
 */
int task_line(const TaskSpec *spec, const char *asm_text, int field,
              const char **anchor);

#endif
