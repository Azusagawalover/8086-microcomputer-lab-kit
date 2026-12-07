#include "combogestures.h"

#include <string.h>

static int valid_rule(unsigned kind, unsigned key, unsigned hold_ms, unsigned gap_ms)
{
    if (key >= COMBO_GESTURE_KEYS || !hold_ms || hold_ms > COMBO_GESTURE_MAX_HOLD_MS) return 0;
    if (kind == COMBO_GESTURE_REPEAT) return gap_ms && gap_ms <= COMBO_GESTURE_MAX_GAP_MS;
    return (kind == COMBO_GESTURE_SHORT || kind == COMBO_GESTURE_LONG) && !gap_ms;
}

int combo_gesture_pack(unsigned kind, unsigned key, unsigned hold_ms, unsigned gap_ms, int *packed)
{
    if (!valid_rule(kind, key, hold_ms, gap_ms)) return 0;
    *packed = (int)(key | (hold_ms << 4) | (gap_ms << 18));
    return 1;
}

int combo_gesture_unpack(unsigned kind, int packed, unsigned *key, unsigned *hold_ms, unsigned *gap_ms)
{
    unsigned code = (unsigned)packed;
    unsigned k = code & 15u;
    unsigned hold = (code >> 4) & COMBO_GESTURE_MAX_HOLD_MS;
    unsigned gap = (code >> 18) & COMBO_GESTURE_MAX_GAP_MS;
    if (packed < 0 || !valid_rule(kind, k, hold, gap)) return 0;
    *key = k;
    *hold_ms = hold;
    *gap_ms = gap;
    return 1;
}

unsigned combo_gesture_ticks(unsigned ms, unsigned reload)
{
    unsigned long interval;
    if (!ms || ms > COMBO_GESTURE_MAX_HOLD_MS || reload < 18u || reload > 65535u) return 0;
    interval = 1000ul * reload;
    return (unsigned)((18432ul * ms + interval - 1ul) / interval);
}

int combo_gesture_add(ComboGestureConfig *config, unsigned kind, unsigned key,
                      unsigned hold_ms, unsigned gap_ms, unsigned reload)
{
    unsigned hold, gap;
    if (!valid_rule(kind, key, hold_ms, gap_ms)) return 0;
    hold = combo_gesture_ticks(hold_ms, reload);
    gap = combo_gesture_ticks(gap_ms, reload);
    if (!hold || (config->hold[key] && config->hold[key] != hold) ||
        (gap && config->gap[key] && config->gap[key] != gap)) return 0;
    config->event[key] |= (unsigned char)kind;
    config->hold[key] = (unsigned short)hold;
    if (gap) config->gap[key] = (unsigned short)gap;
    return 1;
}

void combo_gesture_init(ComboGestureState *state)
{
    memset(state, 0, sizeof(*state));
    state->key = COMBO_KEY_EMPTY;
    state->raw = COMBO_KEY_EMPTY;
    state->short_key = COMBO_KEY_EMPTY;
    state->long_key = COMBO_KEY_EMPTY;
}

static void clear_active(ComboGestureState *state)
{
    state->key = COMBO_KEY_EMPTY;
    state->matched = 0;
    state->phase = 0;
    state->qualified = 0;
    state->long_key = COMBO_KEY_EMPTY;
    state->remaining = 0;
    state->skip = 0;
    state->gap = 0;
    state->repeats = 0;
    state->flags = 0;
}

void combo_gesture_observe(const ComboGestureConfig *config, ComboGestureState *state,
                           unsigned raw, unsigned stable_frames, unsigned old_irq)
{
    state->raw = raw;
    state->matched = state->key < COMBO_GESTURE_KEYS && state->key == raw &&
        stable_frames >= COMBO_GESTURE_STABLE_FRAMES;
    if (stable_frames < COMBO_GESTURE_STABLE_FRAMES) return;
    if (raw == COMBO_KEY_EMPTY) {
        if (state->key < COMBO_GESTURE_KEYS && !state->qualified && (state->flags & COMBO_GESTURE_SHORT))
            state->short_key = state->key;
        clear_active(state);
        state->blocked = 0;
        return;
    }
    if (state->blocked || state->matched) return;
    if (state->key < COMBO_GESTURE_KEYS || raw >= COMBO_GESTURE_KEYS || !config->event[raw]) {
        clear_active(state);
        state->blocked = 1;
        return;
    }
    state->key = raw;
    state->matched = 1;
    state->phase = 1;
    state->flags = config->event[raw];
    state->remaining = config->hold[raw];
    state->gap = config->gap[raw];
    state->skip = old_irq;
}

static void queue_repeats(ComboGestureState *state, unsigned count)
{
    unsigned available = COMBO_GESTURE_MAX_PENDING - state->repeats;
    state->repeats += count < available ? count : available;
}

void combo_gesture_collect(ComboGestureState *state, unsigned batch)
{
    unsigned elapsed, repeats;
    if (batch <= state->skip) {
        state->skip -= batch;
        return;
    }
    elapsed = batch - state->skip;
    state->skip = 0;
    if (!state->matched || !state->remaining) return;
    if (state->phase) {
        state->phase = 0;
        --elapsed;
    }
    if (elapsed < state->remaining) {
        state->remaining -= elapsed;
        return;
    }
    if (!state->qualified) {
        elapsed -= state->remaining;
        state->qualified = 1;
        if (state->flags & COMBO_GESTURE_LONG) state->long_key = state->key;
        else if (state->flags & COMBO_GESTURE_REPEAT) queue_repeats(state, 1);
        state->remaining = state->gap;
        if (!state->remaining) return;
        if (elapsed < state->remaining) {
            state->remaining -= elapsed;
            return;
        }
    }
    elapsed -= state->remaining;
    repeats = 1u + elapsed / state->gap;
    state->remaining = state->gap - elapsed % state->gap;
    queue_repeats(state, repeats);
}

unsigned combo_gesture_take(ComboGestureState *state, unsigned kind)
{
    unsigned key;
    if (kind == COMBO_GESTURE_SHORT) {
        key = state->short_key;
        state->short_key = COMBO_KEY_EMPTY;
        return key;
    }
    if (!state->matched) return COMBO_KEY_EMPTY;
    if (kind == COMBO_GESTURE_LONG) {
        key = state->long_key;
        state->long_key = COMBO_KEY_EMPTY;
        return key;
    }
    if (kind == COMBO_GESTURE_REPEAT && state->repeats) {
        --state->repeats;
        return state->key;
    }
    return COMBO_KEY_EMPTY;
}
