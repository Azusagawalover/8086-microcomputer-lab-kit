#ifndef ASM_TASK_PARSE_H
#define ASM_TASK_PARSE_H

#include "task_rules.h"

/* Parse bounded UTF-8 into a draft. Evidence ranges reference the original
 * text bytes. kind_hint -1 guesses the family, 0..TASK_KIND_COUNT-1 fixes it.
 * NULL indicates success; review/conflict status still requires confirmation.
 */
const char *task_parse(const char *text, int kind_hint, TaskSpec *out, TaskEvidence ev[R_COUNT]);

/* Successful split returns 2 and an A start/length then B start/length.
 * Shared text, if present, precedes the earlier heading.
 */
int task_split(const char *text, unsigned ranges[4]);

/* 0 = no recognized pair, 1 = A/B, 2 = explicit numbered parts (1)/(2).
 * Numbered headings are line-oriented and the first two form the pair.
 */
int task_split_kind(const char *text, unsigned ranges[4]);

#endif
