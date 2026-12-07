#ifndef ASM_PROJECT_H
#define ASM_PROJECT_H

#include <wchar.h>
#include "engine.h"
#include "assist.h"
#include "parts.h"
#include "task_rules.h"
#include "combo_rules.h"

/* Reserve three UTF-8 bytes per UTF-16 code unit, including room for NUL. */
#define PROJECT_EDITOR_CAP 81920
#define EDIT_CAP (3u * PROJECT_EDITOR_CAP)

typedef struct {
    int active;                      /* 1 for a question-based project. */
    int variant;                     /* 0 whole question, 1 A, 2 B. */
    TaskSpec spec;
    char question[TASK_TEXT_CAP];    /* Original UTF-8 question. */
    char base[3][EDIT_CAP];          /* Last generated MAIN, DATA, INIT. */
} TaskMeta;

typedef struct {
    int has_base;                   /* 1 when the generated baseline is known. */
    char base[3][EDIT_CAP];         /* Last generated MAIN, DATA, INIT. */
} ComboMeta;

typedef struct {
    int preset;                 /* 0..12 original, 13 custom, 14..47 labs, 48+ peer starters. */
    unsigned mask;              /* M_* module bits, expanded only when building. */
    int io[4];                  /* PPI, PIT, ADC, DAC; each is IOY index 0..3. */
    int ppi;                    /* Control byte, not the GUI selection index. */
    unsigned irq;               /* bit0 = IRQ6, bit1 = IRQ7. */
    WireConfig wire;            /* IRQ fields use 0, 6 or 7; clock uses 0..2. */
    int section;                /* 0 = MAIN, 1 = DATA, 2 = INIT. */
    char code[3][EDIT_CAP];      /* UTF-8, NUL terminated. */
    TaskMeta task;               /* Zero when using a v1 project. */
    ComboSpec combo;             /* Active only for combination projects. */
    ComboMeta combo_meta;        /* Optional baseline for combination projects. */
    int pic_eoi;                /* ASM_EOI_AUTO or ASM_EOI_MANUAL. */
    PartsProfile parts;         /* Optional custom parts and operating modes. */
} Project;

/* NULL is success; errors are immutable UTF-8 strings.
 * Source-only projects use the original v1 file format.
 * Question mode (v2) and combination mode (v3-v7) are mutually exclusive.
 * Combination projects with no ADC timeout or DAC table retain the prior format.
 * Active custom part modes add a versioned trailer to any project kind.
 * Routing and module conflicts are valid project data and can be saved.
 * Saving uses a sibling temporary file and replaces the destination only
 * after a complete write. Loading never changes *p on any failure.
 */
const char *project_save(const wchar_t *path, const Project *p);
const char *project_load(const wchar_t *path, Project *p);

#endif
