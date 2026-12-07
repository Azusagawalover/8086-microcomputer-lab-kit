#ifndef ASM_ENGINE_H
#define ASM_ENGINE_H

#include <stddef.h>

enum {
    M_PPI = 0,
    M_PIT,
    M_PIC,
    M_SEG,
    M_KEY,
    M_ADC,
    M_ADC_POLL,
    M_DAC,
    M_SRAM,
    M_COUNT
};

enum {
    ASM_EOI_AUTO = 0,
    ASM_EOI_MANUAL = 1
};

typedef struct {
    unsigned mask;
    int io[4];
    int ppi;
    unsigned irq;
    const char *name;
    const char *data;
    const char *init;
    const char *main;
    int pic_eoi;  /* ASM_EOI_* when M_PIC is selected. */
} AsmConfig;

typedef struct {
    const char *id;
    const char *title;
    const char *notes;
    unsigned deps;
    const char *equ;
    const char *data;
    const char *init;
    const char *code;
} AsmModule;

typedef struct {
    const char *id;
    const char *title;
    const char *description;
    AsmConfig cfg;
} AsmPreset;

extern const AsmModule asm_modules[M_COUNT];
extern const AsmPreset asm_presets[13];

/* Dependencies are expanded in the same array order used by engine.js. */
unsigned asm_expand(unsigned mask);

/* The generated source is UTF-8 with ASCII instructions and Chinese comments.
 * NULL means success. An error is UTF-8 text owned by the engine.
 * capacity includes the trailing NUL. The output is always NUL-terminated
 * when out != NULL and capacity > 0, including after a capacity error.
 * Dynamic error text is valid until the next asm_build call.
 */
const char *asm_build(const AsmConfig *cfg, char *out, size_t capacity);

#define ASM_TEACHING_ALLOWANCE 65536u

/* Add reading notes to final output, after all code and device selection. */
void asm_annotate(char *source, size_t capacity);
/* Remove the presentation notes before comparing an imported source skeleton. */
void asm_remove_teaching_notes(char *source);

#endif
