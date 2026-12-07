#ifndef MICROASM_WIREVIEW_H
#define MICROASM_WIREVIEW_H

#include <windows.h>
#include "project.h"

/* Compare canonical physical endpoints from a to b. NULL a means no
 * baseline wiring; b is required. Text is UTF-8/LF and capacity includes
 * NUL. The returned error remains valid until the next wireview call.
 * Unknown custom GPIO peripherals and the optional software-scope ADC
 * circuit are explicitly left for confirmation, not invented as edges.
 */
const char *wire_changes(const Project *a, const Project *b,
                          char *out, size_t capacity);

/* Draw a theme-aware logical summary. b is the target when supplied;
 * otherwise a is shown. With a and b, changed nodes show removed/added
 * connections in red/green. No window state or project data is changed.
 * The textual wire_build list remains the detailed accessible fallback.
 */
void wire_draw(HDC dc, const RECT *rectangle,
                const Project *a, const Project *b);

#endif
