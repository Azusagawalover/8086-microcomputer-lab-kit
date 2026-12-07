#include "comboruntimestate.h"

#include <stdio.h>

#define SLOT_LIMIT 4u
#define NEGATE_BIT 128u

int combo_is_runtime_state(int condition)
{
    return condition == CC_PERIODIC_STATE || condition == CC_DELAY_STATE;
}

int combo_runtime_state_pack(int condition, unsigned slot, unsigned state, int negate)
{
    if (!combo_is_runtime_state(condition) || !slot || slot > SLOT_LIMIT || (negate != 0 && negate != 1)) return -1;
    if (state > (condition == CC_PERIODIC_STATE ? COMBO_RUNTIME_PERIOD_PHASE : COMBO_RUNTIME_DELAY_PHASE)) return -1;
    return (int)((slot << 8) | state | (negate ? NEGATE_BIT : 0u));
}

int combo_runtime_state_unpack(int condition, int packed, unsigned *slot, unsigned *state, int *negate)
{
    unsigned number = (unsigned)packed >> 8;
    unsigned selected = (unsigned)packed & (NEGATE_BIT - 1u);
    int inverted = ((unsigned)packed & NEGATE_BIT) != 0u;
    if (combo_runtime_state_pack(condition, number, selected, inverted) < 0) return 0;
    if (slot) *slot = number;
    if (state) *state = selected;
    if (negate) *negate = inverted;
    return 1;
}

const char *combo_runtime_state_name(int condition, unsigned state)
{
    static const char *const periodic[] = {"停止", "运行", "暂停", "等待新边沿"};
    static const char *const delays[] = {"空闲", "等待", "等待新边沿"};
    if (condition == CC_PERIODIC_STATE && state <= COMBO_RUNTIME_PERIOD_PHASE) return periodic[state];
    if (condition == CC_DELAY_STATE && state <= COMBO_RUNTIME_DELAY_PHASE) return delays[state];
    return "未知状态";
}

int combo_runtime_state_format(char text[COMBO_RUNTIME_STATE_TEXT_CAP], int condition, int packed)
{
    unsigned slot, state;
    int negate;
    if (!combo_runtime_state_unpack(condition, packed, &slot, &state, &negate)) return 0;
    sprintf(text, "%s %u %s%s", condition == CC_PERIODIC_STATE ? "周期任务" : "延时槽",
            slot, negate ? "非" : "", combo_runtime_state_name(condition, state));
    return 1;
}
