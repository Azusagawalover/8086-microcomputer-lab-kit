#ifndef ASM_ASSIST_H
#define ASM_ASSIST_H

#include "engine.h"

typedef struct {
    int pit_irq;    /* 0 = disconnected, 6 = MIR6, 7 = MIR7. */
    int adc_irq;
    int kk1_irq;
    int kk2_irq;
    int pit_clock;  /* 0 = 18.432kHz, 1 = KK1+, 2 = KK2+. */
} WireConfig;

/* Build a UTF-8/LF wiring list for the selected modules and explicit routes.
 * Return NULL on success, or engine-owned UTF-8 error text on failure.
 * capacity includes NUL. A nonempty output buffer is always terminated.
 * Module entries are ordered as in engine.h. Unselected PIT/ADC routes
 * are ignored; KK routes are active when nonzero.
 */
const char *wire_build(const AsmConfig *cfg, const WireConfig *wire,
                       char *out, size_t capacity);

/* Check direct CALL/JMP targets in USER DATA, USER INIT and MAIN.
 * Known module targets require their modules, unless user code defines
 * the same symbol. Semicolon comments and quoted text are ignored.
 * Unknown symbols and full assembler semantics remain for the assembler.
 * Error text remains valid until another assist function is called.
 */
const char *check_calls(const AsmConfig *cfg);
/* Bits 0 and 1 identify MAIN consumers of the corresponding PIC queue. */
unsigned main_irq_calls(const char *main_code);
int user_defines_symbol(const AsmConfig *cfg, const char *symbol);

#endif
