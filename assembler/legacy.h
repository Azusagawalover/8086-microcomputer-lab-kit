#ifndef ASM_LEGACY_H
#define ASM_LEGACY_H

#include <stddef.h>

#define LEGACY_MAX_BYTES (512u * 1024u)
#define LEGACY_MAX_PARTS 256

typedef enum {
    LEGACY_RAW, LEGACY_PORT, LEGACY_DATA, LEGACY_INIT, LEGACY_MAIN,
    LEGACY_ISR, LEGACY_PROC, LEGACY_LABEL
} LegacyKind;

typedef struct {
    LegacyKind kind;
    int target;          /* 0 = MAIN, 1 = DATA, 2 = INIT, -1 = manual reuse. */
    size_t start, end;   /* UTF-8 byte range [start, end) in the unchanged source. */
    unsigned first_line, last_line; /* Inclusive, 1-based source lines. */
    char title[160];    /* NUL-terminated UTF-8. */
} LegacyPart;

typedef struct {
    unsigned count;
    int truncated;
    LegacyPart parts[LEGACY_MAX_PARTS];
} LegacyScan;

/* Accepts NUL-terminated UTF-8 and keeps RAW at index zero. Recognition is
 * for navigation and reuse. It does not assemble source or install an ISR. */
const char *legacy_scan(const char *utf8, LegacyScan *out);

#endif
