#ifndef MICROASM_COMBO_REVIEW_H
#define MICROASM_COMBO_REVIEW_H

#include <stddef.h>
#include "combo_rules.h"

/* Nonblocking review. Returns a configuration/capacity error or NULL. */
const char *combo_review(const ComboSpec *spec, char *out, size_t cap);

#endif
