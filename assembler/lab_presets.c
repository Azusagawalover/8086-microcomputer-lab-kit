#include "lab_presets.h"
#include <stddef.h>
#include <string.h>

const LabPreset *lab_preset_at(int index)
{
    (void)index;
    return NULL;
}

void lab_preset_apply(const LabPreset *preset, AsmConfig *cfg,
                      WireConfig *wire, PartsProfile *profile)
{
    static const AsmConfig defaults = {
        0u, {0, 1, 2, 3}, 0x89, 0u, "CUSTOM", "", "", "", ASM_EOI_AUTO
    };
    *cfg = defaults;
    memset(wire, 0, sizeof(*wire));
    parts_defaults(profile);
    if (preset) {
        cfg->name = preset->id;
        preset->configure(cfg, wire, profile);
    }
}
