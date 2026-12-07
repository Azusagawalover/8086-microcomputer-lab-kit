#ifndef MICROASM_COMBOWORKFLOW_H
#define MICROASM_COMBOWORKFLOW_H

#include "project.h"

/* Save a clean combo_build draft as the next baseline and carry forward edits.
 * Conflict bits identify MAIN, DATA and INIT. Conflicted sections use fresh
 * generated code, with intact named hook bodies carried forward by number.
 * Review is set when hand edits coexist with changed hardware assignments.
 * The caller chooses whether to apply the draft. Errors leave all outputs intact.
 */
const char *combo_workflow_merge(const Project *current, Project *draft,
                                 unsigned *conflicts, int *review);

#endif
