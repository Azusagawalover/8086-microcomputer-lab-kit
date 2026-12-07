#ifndef ASM_OFFLINE_PREFLIGHT_H
#define ASM_OFFLINE_PREFLIGHT_H

#include <stddef.h>
#include <wchar.h>

/* Run an explicitly selected UASM/JWasm executable in a temporary directory.
 * The UTF-8 report contains the result and original assembler line numbers.
 * NULL means the assembler ran to completion, including diagnostic failures.
 * Other returns are UTF-8 launch, input or timeout errors. */
const char *offline_assemble(const wchar_t *assembler, const char *utf8_asm,
                             char *report, size_t cap);

#endif
