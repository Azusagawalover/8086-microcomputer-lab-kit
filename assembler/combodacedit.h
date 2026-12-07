#ifndef MICROASM_COMBO_DAC_EDIT_H
#define MICROASM_COMBO_DAC_EDIT_H

#include <windows.h>
#include "combodacinput.h"

typedef struct {
    unsigned period_ms;
    unsigned tick_ms;
    unsigned reload;
    int running_only;
} ComboDacEditorRate;

/* Return 1 after applying the table, 0 on cancel, or -1 on window failure.
 * The destination must hold COMBO_DAC_PLAY_MAX_SAMPLES bytes. A period of
 * zero means the current rules do not supply a single unconditional STEP. */
int combo_dac_editor_open(HWND owner, HINSTANCE instance, HFONT font, HFONT mono,
                          unsigned char *samples, unsigned *count,
                          const ComboDacEditorRate *rate);

#endif
