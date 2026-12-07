#ifndef MICROASM_WORKBENCH_H
#define MICROASM_WORKBENCH_H

#include <windows.h>
#include "project.h"

typedef int (*WorkbenchFileDialog)(HWND owner, WCHAR *path, const WCHAR *filter,
                                   const WCHAR *ext, const WCHAR *caption, int open);

int workbench_register(HINSTANCE instance);
/* Decode a source file as UTF-8. The caller frees the result on success. */
const char *workbench_read_asm(const WCHAR *path, char **result);

/* 0 = close, -1 = apply a draft to *project, 1..13 = load preset result-1. */
int workbench_open(HWND owner, HFONT ui, HFONT mono, WorkbenchFileDialog choose_file,
                   Project *project);

#endif
