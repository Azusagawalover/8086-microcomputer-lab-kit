#ifndef ASM_LABGUIDE_H
#define ASM_LABGUIDE_H

#include "project.h"

/* UTF-8 concept search. Return matching preset indices, best first. */
int lab_search(const char *query, int ids[13]);

/* Main locations to edit when adapting the selected preset. */
const char *lab_hint(int preset);

/* Write an LF-separated UTF-8 bench checklist. NULL indicates success. */
const char *lab_acceptance(const Project *project, char *out, size_t capacity);

#endif
