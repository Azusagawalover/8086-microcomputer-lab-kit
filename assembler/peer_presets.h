#ifndef ASM_PEER_PRESETS_H
#define ASM_PEER_PRESETS_H

#include "lab_presets.h"

#define PEER_PRESET_FIRST LAB_PRESET_LIMIT
#define PEER_PRESET_COUNT 0
#define PEER_PRESET_LIMIT (PEER_PRESET_FIRST + PEER_PRESET_COUNT)

typedef struct {
    const char *id, *title, *category, *description, *source, *wiring;
} PeerPreset;

const PeerPreset *peer_preset_at(int index);
int peer_preset_matches(const PeerPreset *peer, const char *query);

#endif
