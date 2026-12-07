#ifndef ASM_QUESTION_GUI_H
#define ASM_QUESTION_GUI_H

#include "workbench.h"

int question_register(HINSTANCE instance);

/* Commit to *project only after explicit Apply. */
int question_open(HWND owner, HFONT font, HFONT mono, WorkbenchFileDialog choose_file,
                  const WCHAR *preflight_program, Project *project);

#endif
