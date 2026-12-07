#ifndef MICROASM_COMBO_PERIODIC_H
#define MICROASM_COMBO_PERIODIC_H

#define COMBO_PERIODIC_SLOTS 4u
#define COMBO_PERIODIC_MAX_MS 65535u
#define COMBO_PERIODIC_MAX_TICKS 67108ul
#define COMBO_PERIODIC_MAX_PENDING 255u

enum ComboPeriodicStatus { COMBO_PERIODIC_STOPPED, COMBO_PERIODIC_RUNNING, COMBO_PERIODIC_PAUSED };
enum ComboPeriodicControl { COMBO_PERIODIC_PAUSE, COMBO_PERIODIC_RESUME, COMBO_PERIODIC_TOGGLE };

typedef struct {
    unsigned long period, remaining;
    unsigned skip, status, phase, pending;
} ComboPeriodicSlot;

typedef struct {
    ComboPeriodicSlot slot[COMBO_PERIODIC_SLOTS];
} ComboPeriodicState;

unsigned long combo_periodic_ticks(unsigned ms, unsigned reload);
const char *combo_periodic_status_name(unsigned status);

/* Slots are numbered 1..4. Zero ms stops a slot. Each start snapshots a
 * duration and old IRQ count. Resume keeps the remaining whole intervals and
 * starts from the first fresh edge. Pause/stop suppress pending callbacks. */
int combo_periodic_arm(ComboPeriodicState *state, unsigned slot, unsigned ms,
                       unsigned reload, unsigned old);
int combo_periodic_control(ComboPeriodicState *state, unsigned slot, unsigned op, unsigned old);
void combo_periodic_cancel(ComboPeriodicState *state, unsigned slot);
void combo_periodic_collect(ComboPeriodicState *state, unsigned count);
int combo_periodic_take(ComboPeriodicState *state, unsigned slot);

#endif
