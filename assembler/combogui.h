#ifndef MICROASM_COMBO_GUI_H
#define MICROASM_COMBO_GUI_H

#include "workbench.h"

int combo_gui_register(HINSTANCE instance);
int combo_gui_open(HWND owner, HFONT font, HFONT mono, WorkbenchFileDialog dialog,
                   const WCHAR *assembler, Project *project);

#endif
