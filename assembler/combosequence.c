#include "combosequence.h"
#include "combo.h"

#include <stdio.h>
#include <string.h>

static char sequence_error[160];

static ComboRule *sequence_rule(ComboSpec *spec, int event, int event_arg,
                                int action, int arg, int extra)
{
    ComboRule *rule = &spec->rule[spec->rows++];
    memset(rule, 0, sizeof(*rule));
    rule->event = event;
    rule->event_arg = event_arg;
    rule->action = action;
    rule->arg = arg;
    rule->extra = extra;
    return rule;
}

static void guard_stage(ComboRule *rule, int condition, int slot, int stage)
{
    rule->condition = condition;
    rule->condition_arg = (slot << 16) | stage;
}

static void append_pulses(ComboSpec *spec, const ComboWaveSequence *sequence, int event, int slot)
{
    ComboRule *rule;
    int stage, wave_event, wave_arg;
    int bound = sequence->count - 1;
    if (sequence->reset_key >= 0 && !sequence->wrap) {
        /* Process high stages first so a single pulse advances only once. */
        for (stage = bound; stage > 0; --stage) {
            rule = sequence_rule(spec, event, 0, CA_VAR_SET, slot, stage);
            guard_stage(rule, CC_VAR_EQ, slot, stage - 1);
            sequence_rule(spec, CE_CHAIN, 0, CA_PIT_WAVE, sequence->period_ms[stage], 0);
        }
        return;
    }

    sequence_rule(spec, event, 0, CA_VAR_STEP_LIMIT, slot, sequence->wrap ? -bound : bound);
    /* A reset and a pulse can run in one scheduler pass. Update the hardware
     * during each event so neither transition is lost to the variable watcher. */
    wave_event = sequence->reset_key >= 0 ? event : CE_VAR_CHANGED;
    wave_arg = sequence->reset_key >= 0 ? 0 : slot;
    for (stage = 1; stage < sequence->count; ++stage) {
        rule = sequence_rule(spec, wave_event, wave_arg, CA_PIT_WAVE, sequence->period_ms[stage], 0);
        guard_stage(rule, CC_VAR_EQ, slot, stage);
    }
    if (sequence->wrap) {
        rule = sequence_rule(spec, wave_event, wave_arg, CA_PIT_WAVE, sequence->period_ms[0], 0);
        guard_stage(rule, CC_VAR_EQ, slot, 0);
    }
}

static int unused_slot(const ComboSpec *spec)
{
    unsigned used = combo_used_vars(spec);
    int i;
    for (i = 0; i < COMBO_VAR_LIMIT; i++)
        if (!(used & (1u << i)) && !spec->var_name[i][0]) return i+1;
    return 0;
}

const char *combo_wave_sequence_expand(ComboSpec *spec, const ComboWaveSequence *sequence, int *slot)
{
    ComboRule *rule;
    int i, stage_slot, needed, event;
    if (!spec || !sequence) return "缺少 8254 方波换档设置。";
    if (spec->rows < 0 || spec->rows > COMBO_LIMIT) return "当前组合题的规则数量无效。";
    if (sequence->source < 1 || sequence->source > 2) return "脉冲来源填 1（KK1+）或 2（KK2+）。";
    if (sequence->reset_key < -1 || sequence->reset_key > 15) return "复位键填 -1 或 0～F。";
    if (sequence->wrap != 0 && sequence->wrap != 1) return "末档处理填 0 保持或 1 循环。";
    if (sequence->count < 2 || sequence->count > COMBO_WAVE_SEQUENCE_LIMIT)
        return "方波换档须有 2～8 个周期，包含初始档。";
    for (i = 0; i < sequence->count; i++) {
        if (sequence->period_ms[i] < 1 || sequence->period_ms[i] > COMBO_WAVE_PERIOD_MAX_MS) {
            sprintf(sequence_error, "第 %d 档方波周期须为 1～%d 毫秒。", i+1, COMBO_WAVE_PERIOD_MAX_MS);
            return sequence_error;
        }
    }
    needed = sequence->count + 2 + sequence->wrap;
    if (sequence->reset_key >= 0)
        needed = sequence->wrap ? needed + 2 : 2 * sequence->count + 2;
    if (needed > COMBO_LIMIT - spec->rows) {
        sprintf(sequence_error, "方波换档需要 %d 条规则，当前还能添加 %d 条。", needed, COMBO_LIMIT - spec->rows);
        return sequence_error;
    }
    stage_slot = unused_slot(spec);
    if (!stage_slot) return "方波换档需要一个未使用的变量槽，请先释放一个槽。";

    event = sequence->source == 1 ? CE_KK1 : CE_KK2;
    strcpy(spec->var_name[stage_slot-1], "方波档位");
    sequence_rule(spec, CE_BOOT, 0, CA_VAR_SET, stage_slot, 0);
    sequence_rule(spec, CE_CHAIN, 0, CA_PIT_WAVE, sequence->period_ms[0], 0);
    append_pulses(spec, sequence, event, stage_slot);
    if (sequence->reset_key >= 0) {
        rule = sequence_rule(spec, CE_KEY, sequence->reset_key, CA_VAR_SET, stage_slot, 0);
        guard_stage(rule, CC_VAR_NE, stage_slot, 0);
        sequence_rule(spec, CE_CHAIN, 0, CA_PIT_WAVE, sequence->period_ms[0], 0);
    }
    if (slot) *slot = stage_slot;
    return NULL;
}

const char *combo_wave_sequence_append(ComboSpec *spec, const ComboWaveSequence *sequence, int *slot)
{
    ComboSpec candidate;
    ComboPlan plan;
    int stage_slot;
    const char *error;
    if (!spec) return "缺少组合规则。";
    candidate = *spec;
    error = combo_wave_sequence_expand(&candidate, sequence, &stage_slot);
    if (!error) error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    if (slot) *slot = stage_slot;
    return NULL;
}
