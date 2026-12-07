#include "peer_presets.h"
#include <stddef.h>

const PeerPreset *peer_preset_at(int index)
{
    (void)index;
    return NULL;
}

int peer_preset_matches(const PeerPreset *preset, const char *query)
{
    (void)preset;
    (void)query;
    return 0;
}
