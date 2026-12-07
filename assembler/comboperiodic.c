#include "comboperiodic.h"

#include <string.h>

static ComboPeriodicSlot *slot_by_number(ComboPeriodicState *state, unsigned slot)
{
    return slot && slot <= COMBO_PERIODIC_SLOTS ? &state->slot[slot - 1u] : NULL;
}

unsigned long combo_periodic_ticks(unsigned ms, unsigned reload)
{
    unsigned long interval;
    if (!ms || ms > COMBO_PERIODIC_MAX_MS || reload < 18u || reload > 65535u) return 0ul;
    interval = 125ul * reload;
    return (2304ul * ms + interval - 1ul) / interval;
}

const char *combo_periodic_status_name(unsigned status)
{
    static const char *const names[] = {"停止", "运行", "暂停"};
    return status <= COMBO_PERIODIC_PAUSED ? names[status] : "未知";
}

static void begin_phase(ComboPeriodicSlot *slot, unsigned old)
{
    slot->skip = old;
    slot->phase = 1;
    slot->status = COMBO_PERIODIC_RUNNING;
}

int combo_periodic_arm(ComboPeriodicState *state, unsigned slot, unsigned ms,
                       unsigned reload, unsigned old)
{
    ComboPeriodicSlot *entry = slot_by_number(state, slot);
    unsigned long ticks;
    if (!entry) return 0;
    if (!ms) {
        combo_periodic_cancel(state, slot);
        return 1;
    }
    ticks = combo_periodic_ticks(ms, reload);
    if (!ticks) return 0;
    entry->period = ticks;
    entry->remaining = ticks;
    entry->pending = 0;
    begin_phase(entry, old);
    return 1;
}

int combo_periodic_control(ComboPeriodicState *state, unsigned slot, unsigned op, unsigned old)
{
    ComboPeriodicSlot *entry = slot_by_number(state, slot);
    if (!entry || op > COMBO_PERIODIC_TOGGLE) return 0;
    if (entry->status == COMBO_PERIODIC_RUNNING && op != COMBO_PERIODIC_RESUME) {
        entry->status = COMBO_PERIODIC_PAUSED;
        entry->pending = 0;
        entry->phase = 0;
        entry->skip = 0;
    } else if (entry->status == COMBO_PERIODIC_PAUSED && op != COMBO_PERIODIC_PAUSE) {
        begin_phase(entry, old);
    }
    return 1;
}

void combo_periodic_cancel(ComboPeriodicState *state, unsigned slot)
{
    ComboPeriodicSlot *entry = slot_by_number(state, slot);
    if (entry) memset(entry, 0, sizeof(*entry));
}

static void collect_slot(ComboPeriodicSlot *entry, unsigned count)
{
    unsigned long elapsed, due;
    unsigned room;
    if (entry->status != COMBO_PERIODIC_RUNNING) return;
    if (count <= entry->skip) {
        entry->skip -= count;
        return;
    }
    elapsed = count - entry->skip;
    entry->skip = 0;
    if (entry->phase) {
        --elapsed;
        entry->phase = 0;
    }
    if (elapsed < entry->remaining) {
        entry->remaining -= elapsed;
        return;
    }
    elapsed -= entry->remaining;
    due = 1ul + elapsed / entry->period;
    entry->remaining = entry->period - elapsed % entry->period;
    room = COMBO_PERIODIC_MAX_PENDING - entry->pending;
    entry->pending += due < room ? (unsigned)due : room;
}

void combo_periodic_collect(ComboPeriodicState *state, unsigned count)
{
    unsigned i;
    for (i = 0; i < COMBO_PERIODIC_SLOTS; ++i) collect_slot(&state->slot[i], count);
}

int combo_periodic_take(ComboPeriodicState *state, unsigned slot)
{
    ComboPeriodicSlot *entry = slot_by_number(state, slot);
    if (!entry || entry->status != COMBO_PERIODIC_RUNNING || !entry->pending) return 0;
    --entry->pending;
    return 1;
}
