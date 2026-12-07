#include "combokeysequence.h"
#include "combo.h"
#include "combocompare.h"
#include "combodelays.h"

#include <stdio.h>
#include <string.h>

static ComboRule *append_rule(ComboSpec *spec, int event, int event_arg, int action, int arg, int extra)
{
    ComboRule *row = &spec->rule[spec->rows++];
    memset(row, 0, sizeof(*row));
    row->event = event;
    row->event_arg = event_arg;
    row->action = action;
    row->arg = arg;
    row->extra = extra;
    return row;
}

static void append_outputs(ComboSpec *spec, int event, const ComboModeAction *actions, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        append_rule(spec, event, 0, actions[i].action, actions[i].arg, actions[i].extra);
}

static int spare_variable(const ComboSpec *spec, unsigned used)
{
    int i;
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if (!(used & (1u << i)) && !spec->var_name[i][0]) return i + 1;
    return 0;
}

static unsigned delay_bit(int slot)
{
    return slot > 0 && (unsigned)slot <= COMBO_DELAY_SLOTS ? 1u << (slot - 1) : 0u;
}

static int spare_delay(const ComboSpec *spec)
{
    unsigned used = 0, slot;
    const ComboRule *row;
    int i;
    for (i = 0; i < spec->rows; ++i) {
        row = &spec->rule[i];
        if (row->event == CE_DELAY_DONE) used |= delay_bit(row->event_arg);
        if (row->action == CA_DELAY_ARM || row->action == CA_DELAY_ARM_FULL || row->action == CA_DELAY_CANCEL)
            used |= delay_bit(row->arg);
    }
    for (slot = 1u; slot <= COMBO_DELAY_SLOTS; ++slot)
        if (!(used & delay_bit((int)slot))) return (int)slot;
    return 0;
}

static void name_variable(ComboSpec *spec, int number, const char *description)
{
    int i;
    char name[COMBO_VAR_NAME_CAP];
    sprintf(name, "%s V%d", description, number);
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if (!strcmp(name, spec->var_name[i])) return;
    strcpy(spec->var_name[number - 1], name);
}

static int variable_value(int slot, unsigned value)
{
    return (slot << 16) | (int)value;
}

static void append_keys(ComboSpec *spec, const ComboKeySequence *sequence, ComboKeySequenceInfo *info)
{
    unsigned i, next;
    ComboRule *row;
    info->boot_row = spec->rows;
    append_rule(spec, CE_BOOT, 0, CA_VAR_SET, info->stage_slot, 0);
    info->snapshot_row = spec->rows;
    append_rule(spec, CE_KEY_ANY, 0, CA_VAR_COPY, info->snapshot_slot, info->stage_slot);
    for (i = 0; i < sequence->key_count; ++i) {
        next = i + 1u;
        info->key_row[i] = spec->rows;
        row = append_rule(spec, CE_KEY_ANY, 0, CA_VAR_SET, info->stage_slot,
                          next == sequence->key_count ? 0 : (int)next);
        row->condition = CC_VAR_EQ;
        row->condition_arg = variable_value(info->snapshot_slot, i);
        row->logic = CL_AND;
        row->condition2 = CC_KEY_IS;
        row->condition_arg2 = (int)sequence->key[i];
        if (!i)
            append_rule(spec, CE_CHAIN, 0, CA_DELAY_ARM_FULL, info->delay_slot, (int)sequence->duration_ms);
        if (next == sequence->key_count) {
            append_rule(spec, CE_CHAIN, 0, CA_DELAY_CANCEL, info->delay_slot, 0);
            if (sequence->success_count) info->success_row = spec->rows;
            append_outputs(spec, CE_CHAIN, sequence->success, sequence->success_count);
        }
    }
}

static void append_reset(ComboSpec *spec, const ComboKeySequence *sequence, ComboKeySequenceInfo *info)
{
    ComboRule *row;
    if (sequence->reset_wrong) {
        info->wrong_row = spec->rows;
        row = append_rule(spec, CE_KEY_ANY, 0, CA_VAR_SET, info->stage_slot, 0);
        row->condition = CC_VAR_GE;
        row->condition_arg = variable_value(info->stage_slot, 1u);
        /* A failed match leaves the positive stage equal to its snapshot. */
        row->logic = CL_AND;
        row->condition2 = CC_COMPARE_OPERANDS;
        row->condition_arg2 = combo_compare_pack((unsigned)info->stage_slot, (unsigned)info->snapshot_slot,
                                                 COMBO_COMPARE_EQ);
        append_rule(spec, CE_CHAIN, 0, CA_DELAY_CANCEL, info->delay_slot, 0);
    }
    info->timeout_row = spec->rows;
    row = append_rule(spec, CE_DELAY_DONE, info->delay_slot, CA_VAR_SET, info->stage_slot, 0);
    row->condition = CC_VAR_GE;
    row->condition_arg = variable_value(info->stage_slot, 1u);
    append_outputs(spec, CE_CHAIN, sequence->timeout, sequence->timeout_count);
}

static const char *validate(const ComboKeySequence *sequence)
{
    unsigned i;
    if (sequence->key_count < 2u || sequence->key_count > COMBO_KEY_SEQUENCE_LIMIT)
        return "顺序按键需要 2～8 个键。";
    for (i = 0; i < sequence->key_count; ++i)
        if (sequence->key[i] > 15u) return "顺序按键的键码应为 0～F。";
    if (!sequence->duration_ms || sequence->duration_ms > COMBO_DELAY_MAX_MS)
        return "顺序按键的时限应为 1～65535 毫秒。";
    if (sequence->reset_wrong != 0 && sequence->reset_wrong != 1)
        return "错键处理应选择忽略或复位。";
    if (sequence->success_count > COMBO_KEY_SEQUENCE_ACTION_LIMIT || sequence->timeout_count > COMBO_KEY_SEQUENCE_ACTION_LIMIT)
        return "成功和超时各可接续 0～4 个动作。";
    return NULL;
}

const char *combo_key_sequence_expand(ComboSpec *spec, const ComboKeySequence *sequence, ComboKeySequenceInfo *result)
{
    ComboSpec candidate;
    ComboPlan plan;
    ComboKeySequenceInfo info;
    const char *error;
    unsigned used, needed, i;
    if (!spec || !sequence || spec->rows < 0 || spec->rows > COMBO_LIMIT) return "缺少有效的顺序按键配置。";
    error = validate(sequence);
    if (error) return error;
    needed = sequence->key_count + 5u + sequence->success_count + sequence->timeout_count +
        (sequence->reset_wrong ? 2u : 0u);
    if (needed > (unsigned)(COMBO_LIMIT - spec->rows)) return "顺序按键超出组合规则的剩余行数。";
    candidate = *spec;
    /* Exclude resources referenced by the future result actions too. */
    append_outputs(&candidate, CE_BOOT, sequence->success, sequence->success_count);
    append_outputs(&candidate, CE_BOOT, sequence->timeout, sequence->timeout_count);
    used = combo_used_vars(&candidate);
    info.stage_slot = spare_variable(&candidate, used);
    if (!info.stage_slot) return "顺序按键需要两个空变量槽保存进度和按键时的进度。";
    info.snapshot_slot = spare_variable(&candidate, used | (1u << (info.stage_slot - 1)));
    if (!info.snapshot_slot) return "顺序按键需要两个空变量槽保存进度和按键时的进度。";
    info.delay_slot = spare_delay(&candidate);
    if (!info.delay_slot) return "顺序按键需要一个空闲的单次延时槽。";
    candidate.rows = spec->rows;
    info.wrong_row = info.success_row = -1;
    for (i = 0; i < COMBO_KEY_SEQUENCE_LIMIT; ++i) info.key_row[i] = -1;
    name_variable(&candidate, info.stage_slot, "按键顺序进度");
    name_variable(&candidate, info.snapshot_slot, "按键进度快照");
    append_keys(&candidate, sequence, &info);
    append_reset(&candidate, sequence, &info);
    error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    if (result) *result = info;
    return NULL;
}
