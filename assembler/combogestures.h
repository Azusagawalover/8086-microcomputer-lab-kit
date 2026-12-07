#ifndef MICROASM_COMBO_GESTURES_H
#define MICROASM_COMBO_GESTURES_H

#define COMBO_GESTURE_KEYS 16u
#define COMBO_GESTURE_SHORT 1u
#define COMBO_GESTURE_LONG 2u
#define COMBO_GESTURE_REPEAT 4u
#define COMBO_GESTURE_MAX_HOLD_MS 16383u
#define COMBO_GESTURE_MAX_GAP_MS 8191u
#define COMBO_GESTURE_STABLE_FRAMES 3u
#define COMBO_GESTURE_MAX_PENDING 255u
#define COMBO_KEY_EMPTY 255u
#define COMBO_KEY_AMBIGUOUS 254u

typedef struct {
    unsigned short hold[COMBO_GESTURE_KEYS], gap[COMBO_GESTURE_KEYS];
    unsigned char event[COMBO_GESTURE_KEYS];
} ComboGestureConfig;

typedef struct {
    unsigned key, raw, flags, blocked, matched, phase, qualified;
    unsigned short_key, long_key, remaining, skip, gap, repeats;
} ComboGestureState;

/* A shared per-key cutoff decides short versus long. The packed form keeps
 * the persistent rule width: key in bits 0..3, hold in 4..17, gap in 18..30. */
int combo_gesture_pack(unsigned kind, unsigned key, unsigned hold_ms, unsigned gap_ms, int *packed);
int combo_gesture_unpack(unsigned kind, int packed, unsigned *key, unsigned *hold_ms, unsigned *gap_ms);
unsigned combo_gesture_ticks(unsigned ms, unsigned reload);
int combo_gesture_add(ComboGestureConfig *config, unsigned kind, unsigned key,
                      unsigned hold_ms, unsigned gap_ms, unsigned reload);

void combo_gesture_init(ComboGestureState *state);
void combo_gesture_observe(const ComboGestureConfig *config, ComboGestureState *state,
                           unsigned raw, unsigned stable_frames, unsigned old_irq);
void combo_gesture_collect(ComboGestureState *state, unsigned batch);
unsigned combo_gesture_take(ComboGestureState *state, unsigned kind);

#endif
