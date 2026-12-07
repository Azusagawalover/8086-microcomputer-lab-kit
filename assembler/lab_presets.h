#ifndef ASM_LAB_PRESETS_H
#define ASM_LAB_PRESETS_H

#include "parts.h"

#define LAB_PRESET_FIRST 14
#define LAB_PRESET_COUNT 0
#define LAB_PRESET_LIMIT (LAB_PRESET_FIRST + LAB_PRESET_COUNT)

typedef struct {
    const char *id;
    const char *title;
    const char *description;
    void (*configure)(AsmConfig *, WireConfig *, PartsProfile *);
} LabPreset;

const LabPreset *lab_preset_at(int position);
void lab_preset_apply(const LabPreset *preset, AsmConfig *cfg,
                      WireConfig *wire, PartsProfile *profile);

#endif
