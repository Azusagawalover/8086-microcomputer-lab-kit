#ifndef ASM_PROJECTCOMPARE_H
#define ASM_PROJECTCOMPARE_H

#include <stddef.h>
#include "project.h"

/* UTF-8/LF report; NULL on success. If a supplied output buffer is nonempty,
 * it is always NUL terminated. Differences include configuration, question
 * or combination rules when present, and all three user-code sections.
 */
const char *project_compare(const Project *a, const Project *b, char *out, size_t cap);

/* Explain rule and hardware changes between two well-formed rule drafts.
 * changed excludes differences in the question text itself. */
const char *project_compare_combination(const ComboSpec *a, const ComboSpec *b,
                                       char *out, size_t cap, int *changed);

/* Convert the guarded S06/S07 timer structure in place, or return an error.
 * On failure the entire Project remains unchanged. Hardware settings and
 * DATA/INIT are preserved. A preset 5/6 changes to 6/5; other presets retain
 * their index. MAIN comments attached to direction/start/end are updated.
 * Rule-based projects change direction in their respective generators.
 */
const char *project_flip_timer(Project *p);

#endif
