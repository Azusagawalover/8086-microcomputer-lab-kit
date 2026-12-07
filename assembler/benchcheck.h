#ifndef ASM_BENCHCHECK_H
#define ASM_BENCHCHECK_H

#include "project.h"

/* Outputs UTF-8/LF. On success, returns NULL. An error is a static UTF-8 message.
 * The calculation uses binary 8254 counting, writes LSB then MSB, and includes
 * a complete pasteable instruction sequence with contextual comments.
 */
const char *bench_pit(double clock_hz, double duration_ms, int channel,
                       int mode, int ioy, char *out, size_t cap);

/* Diagnostic findings are warnings in out, not errors. No input is modified.
 * bench_check reads the three project areas and the current module and wire
 * settings. bench_check_text checks a complete, separately decoded ASM file.
 * Both report 1-based line numbers where available. Output is UTF-8/LF.
 */
const char *bench_check(const Project *project, char *out, size_t cap);
const char *bench_check_text(const char *source, char *out, size_t cap);

#endif
