#include "combomodes.h"
#include "combo.h"

#include <string.h>

static int valid_steps(const ComboModeSequence *sequence)
{
    int i;
    if (!sequence || sequence->count < 2 || sequence->count > COMBO_MODE_STEP_LIMIT) return 0;
    for (i = 0; i < sequence->count; ++i)
        if (sequence->step[i].actions < 1 || sequence->step[i].actions > COMBO_MODE_ACTION_LIMIT) return 0;
    return 1;
}

static ComboRule mode_action_rule(const ComboModeAction *action)
{
    ComboRule rule;
    memset(&rule, 0, sizeof(rule));
    rule.event = CE_CHAIN;
    rule.action = action->action;
    rule.arg = action->arg;
    rule.extra = action->extra;
    return rule;
}

int combo_mode_event_supported(int event)
{
    switch (event) {
    case CE_KEY: case CE_KK1: case CE_KK2:
    case CE_ADC_DONE: case CE_ADC_BAND: case CE_PERIODIC_SLOT: case CE_DELAY_DONE:
    case CE_TIMER_DONE: case CE_CLOCK_DONE: case CE_SWITCH_CHANGED:
        return 1;
    }
    return 0;
}

int combo_mode_has_guard(const ComboModeSequence *sequence)
{
    return sequence->guard.condition != CC_ALWAYS || sequence->guard.logic != CL_SINGLE;
}

static ComboRule trigger_rule(const ComboModeSequence *sequence)
{
    ComboRule rule = sequence->guard;
    rule.event = sequence->event;
    rule.event_arg = sequence->event_arg;
    rule.action = CA_VAR_SET;
    rule.arg = 1;
    rule.extra = 0;
    return rule;
}

unsigned combo_mode_variables(const ComboModeSequence *sequence)
{
    unsigned used;
    int i, j;
    ComboRule condition;
    if (!valid_steps(sequence)) return 0;
    condition = trigger_rule(sequence);
    condition.action = CA_LED_SET; /* The guard and trigger carry the only user variable references. */
    used = combo_rule_used_vars(&condition);
    for (i = 0; i < sequence->count; ++i) {
        const ComboModeStep *step = &sequence->step[i];
        for (j = 0; j < step->actions; ++j) {
            ComboRule rule = mode_action_rule(&step->action[j]);
            used |= combo_rule_used_vars(&rule);
        }
    }
    return used;
}

static ComboRule *append_state(ComboSpec *spec, int event, int event_arg, int action, int slot, int value)
{
    ComboRule *rule = &spec->rule[spec->rows++];
    memset(rule, 0, sizeof(*rule));
    rule->event = event;
    rule->event_arg = event_arg;
    rule->action = action;
    rule->arg = slot;
    rule->extra = value;
    return rule;
}

static void append_outputs(ComboSpec *spec, const ComboModeStep *step)
{
    int i;
    for (i = 0; i < step->actions; ++i)
        spec->rule[spec->rows++] = mode_action_rule(&step->action[i]);
}

static void guard_stage(ComboRule *rule, int slot, int stage)
{
    rule->condition = CC_VAR_EQ;
    rule->condition_arg = (slot << 16) | stage;
}

static void append_transitions(ComboSpec *spec, const ComboModeSequence *sequence, int slot)
{
    ComboRule *leader;
    int i, bound = sequence->count - 1;
    if (sequence->wrap) {
        append_state(spec, sequence->event, sequence->event_arg, CA_VAR_STEP_LIMIT, slot, -bound);
        for (i = 0; i <= bound; ++i) {
            leader = &spec->rule[spec->rows];
            append_outputs(spec, &sequence->step[i]);
            leader->event = sequence->event;
            leader->event_arg = sequence->event_arg;
            guard_stage(leader, slot, i);
        }
    } else {
        /* Descending guards prevent one event from advancing more than one stage. */
        for (i = bound; i > 0; --i) {
            leader = append_state(spec, sequence->event, sequence->event_arg, CA_VAR_SET, slot, i);
            guard_stage(leader, slot, i - 1);
            append_outputs(spec, &sequence->step[i]);
        }
    }
}

static void append_selected_transitions(ComboSpec *spec, const ComboModeSequence *sequence,
                                        int slot, int snapshot, int counter)
{
    ComboRule *rule;
    int i, next, bound = sequence->count - 1;
    int eligible = sequence->wrap ? sequence->count : bound;
    append_state(spec, sequence->event, sequence->event_arg, CA_VAR_SET, snapshot, sequence->count);
    if (counter)
        append_state(spec, sequence->event, sequence->event_arg, CA_VAR_STEP_LIMIT, counter, sequence->every);
    rule = &spec->rule[spec->rows++];
    *rule = trigger_rule(sequence);
    rule->action = CA_VAR_COPY;
    rule->arg = snapshot;
    rule->extra = slot;
    if (counter) guard_stage(rule, counter, sequence->every);
    append_state(spec, CE_CHAIN, 0, CA_VAR_STEP_LIMIT, slot, sequence->wrap ? -bound : bound);
    if (counter) append_state(spec, CE_CHAIN, 0, CA_VAR_SET, counter, 0);
    for (i = 0; i < eligible; ++i) {
        next = (i + 1) % sequence->count;
        rule = &spec->rule[spec->rows];
        append_outputs(spec, &sequence->step[next]);
        rule->event = sequence->event;
        rule->event_arg = sequence->event_arg;
        guard_stage(rule, snapshot, i);
    }
}

static int spare_mode_variable(const ComboSpec *spec, unsigned used)
{
    int slot;
    for (slot = 1; slot <= COMBO_VAR_LIMIT; ++slot)
        if (!(used & (1u << (slot - 1))) && !spec->var_name[slot - 1][0]) return slot;
    return 0;
}

const char *combo_mode_expand(ComboSpec *spec, const ComboModeSequence *sequence, int *stage_slot)
{
    unsigned used;
    int needed, i, j, slot, snapshot = 0, counter = 0, grouped, selected;
    const char *error;
    ComboRule trigger;
    if (!spec || !sequence) return "缺少切换档位设置。";
    if (spec->rows < 0 || spec->rows > COMBO_LIMIT) return "当前组合题的规则数量无效。";
    if (!valid_steps(sequence)) return "切换设置须有 2～8 档，每档 1～4 项动作。";
    if (!combo_mode_event_supported(sequence->event)) return "请选择支持的档位切换事件。";
    if ((sequence->event == CE_KK1 || sequence->event == CE_KK2 || sequence->event == CE_ADC_DONE ||
         sequence->event == CE_TIMER_DONE) && sequence->event_arg)
        return "该档位切换事件的事件值填 0。";
    trigger = trigger_rule(sequence);
    error = combo_validate_row(&trigger, spec->adc_mode);
    if (error) return error;
    if (sequence->reset_key < -1 || sequence->reset_key > 15 ||
        (sequence->event == CE_KEY && sequence->event_arg == sequence->reset_key))
        return "复位键填 -1 或 0～F，并和切换键不同。";
    if (sequence->wrap != 0 && sequence->wrap != 1) return "末档处理填 0 保持或 1 循环。";

    if (sequence->every < 0 || sequence->every > 65535) return "累计切换次数填 1～65535。";
    grouped = sequence->every > 1;
    if (grouped && combo_mode_has_guard(sequence))
        return "请先明确是否只累计满足条件的事件。";
    selected = combo_mode_has_guard(sequence) || grouped;
    needed = 1 + sequence->step[0].actions;
    if (sequence->reset_key >= 0) needed += 1 + sequence->step[0].actions;
    if (selected) needed += 3;
    if (grouped) needed += 3 + (sequence->reset_key >= 0);
    if (sequence->wrap) needed += !selected + sequence->step[0].actions;
    for (i = 0; i < sequence->count; ++i) {
        const ComboModeStep *step = &sequence->step[i];
        if (i) needed += step->actions + (!selected && !sequence->wrap);
        for (j = 0; j < step->actions; ++j) {
            ComboRule rule = mode_action_rule(&step->action[j]);
            error = combo_validate_row(&rule, spec->adc_mode);
            if (error) return error;
        }
    }
    if (needed > COMBO_LIMIT - spec->rows) return "档位切换需要更多规则位置，请缩减规则数量。";
    used = combo_used_vars(spec) | combo_mode_variables(sequence);
    slot = spare_mode_variable(spec, used);
    if (!slot) return "档位切换需要一个未使用的变量槽。";
    if (selected) {
        snapshot = spare_mode_variable(spec, used | (1u << (slot - 1)));
        if (!snapshot) return "此模式切换需要两个空闲变量槽。";
    }
    if (grouped) {
        counter = spare_mode_variable(spec, used | (1u << (slot - 1)) | (1u << (snapshot - 1)));
        if (!counter) return "累计次数切换需要三个空闲变量槽。";
    }

    strcpy(spec->var_name[slot - 1], "切换档位");
    append_state(spec, CE_BOOT, 0, CA_VAR_SET, slot, 0);
    if (counter) {
        strcpy(spec->var_name[counter - 1], "切换事件计数");
        append_state(spec, CE_CHAIN, 0, CA_VAR_SET, counter, 0);
    }
    append_outputs(spec, &sequence->step[0]);
    if (snapshot) {
        strcpy(spec->var_name[snapshot - 1], "切换前档位");
        append_selected_transitions(spec, sequence, slot, snapshot, counter);
    } else append_transitions(spec, sequence, slot);
    if (sequence->reset_key >= 0) {
        append_state(spec, CE_KEY, sequence->reset_key, CA_VAR_SET, slot, 0);
        if (counter) append_state(spec, CE_CHAIN, 0, CA_VAR_SET, counter, 0);
        append_outputs(spec, &sequence->step[0]);
    }
    if (stage_slot) *stage_slot = slot;
    return NULL;
}
