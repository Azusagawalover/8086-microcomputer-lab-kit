#ifndef MICROASM_COMBO_NAMES_H
#define MICROASM_COMBO_NAMES_H

#include <stddef.h>

#define COMBO_NAME_LIMIT 24
#define COMBO_NAME_CAP 64
#define COMBO_NAME_TARGET_CAP 32

/* Half-open byte offsets into the original UTF-8 question. */
typedef struct {
    unsigned begin, end;
} ComboSourceSpan;

enum ComboNameKind {
    COMBO_NAME_ANY, COMBO_NAME_CLOCK, COMBO_NAME_DISPLAY,
    COMBO_NAME_KEY, COMBO_NAME_VARIABLE
};

enum ComboNameStatus {
    COMBO_NAME_OK, COMBO_NAME_UNKNOWN, COMBO_NAME_AMBIGUOUS,
    COMBO_NAME_INVALID, COMBO_NAME_FULL
};

typedef struct {
    char name[COMBO_NAME_CAP]; /* Spelling shown in the question. */
    char key[COMBO_NAME_CAP];  /* Spelling used for lookup. */
    int kind, target;
    ComboSourceSpan source;
    int conflicting_target, ambiguous;
    ComboSourceSpan conflict;
} ComboNameBinding;

typedef struct {
    unsigned count;
    ComboNameBinding binding[COMBO_NAME_LIMIT];
} ComboNames;

/* Initialize the scope to zero before collecting declarations. Targets are
 * clock ID 1..3, contiguous display mask, key 0..F, or variable ID 1..8.
 * The first conflicting declaration marks just this name/kind ambiguous
 * and preserves both origins. Repeating a known declaration is idempotent. */
int combo_name_define(ComboNames *names, int kind, const char *name, size_t bytes,
                      int target, ComboSourceSpan source);

/* Exact matches trim surrounding whitespace. Prefix matches start at the
 * supplied byte, prefer the longest match for the requested kind, and do
 * not match inside an ASCII identifier. A non-null match points into names.
 * Output parameters change only when a binding is found, even if ambiguous. */
int combo_name_lookup(const ComboNames *names, int kind, const char *name, size_t bytes,
                      const ComboNameBinding **match);
int combo_name_prefix(const ComboNames *names, int kind, const char *text, size_t bytes,
                      const ComboNameBinding **match, size_t *used);

const char *combo_name_kind_label(int kind);
int combo_name_target_text(int kind, int target, char text[COMBO_NAME_TARGET_CAP]);

#endif
