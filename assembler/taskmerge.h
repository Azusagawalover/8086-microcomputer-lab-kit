#ifndef ASM_TASKMERGE_H
#define ASM_TASKMERGE_H

#include "project.h"

/* Merge editable code against an explicit generation baseline. Only
 * generated->code and the optional conflicts output change on success.
 * A conflict bit identifies MAIN, DATA or INIT. Setting that bit in keep
 * keeps the current section. Inputs and outputs remain intact on failure.
 */
const char *project_merge_sections(const char baseline[3][EDIT_CAP],
                                   const Project *current, Project *generated,
                                   unsigned keep, unsigned *conflicts);

/* Merge freshly generated code with edits made since the current baseline.
 * Safe changes merge by line. Each conflict bit identifies MAIN, DATA or
 * INIT. A set bit in keep selects the old code for that conflicted section.
 * The newly generated code becomes the new baseline, independently of merge
 * choices. The generated project and conflicts are unchanged on failure.
 */
const char *task_merge(const Project *current, Project *generated,
                       unsigned keep, unsigned *conflicts);

/* Import an editor-modified ASM export decoded to UTF-8. The fixed
 * framework must match the draft's hardware and module selection. Import
 * replaces the editable sections atomically, leaving the baseline intact.
 */
const char *project_import_edits(const char *full, Project *draft);
const char *task_import_edits(const char *full, Project *draft);

#endif
