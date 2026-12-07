#include "comboplaydraft.h"
#include "combocompare.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define DRAFT_MAX_WORK 45000u
#define DRAFT_MAX_TRIALS 768u
#define DRAFT_MAX_WAIT 6000ul
#define DRAFT_MAX_LINES 80u
#define DRAFT_MAX_ASSERTIONS 8u
#define DRAFT_CONFIRM_LINES (COMBO_PLAYBACK_LINE_LIMIT - DRAFT_MAX_ASSERTIONS - 1u)
#define DRAFT_MAX_MOVES 160u
#define DRAFT_DEPTH 3u
#define DRAFT_BEAM 4u
#define DRAFT_PATH DRAFT_CONFIRM_LINES
#define DRAFT_MAX_ADC_ARMS 6u
#define DRAFT_REPLAY_REPORT 32768u

typedef struct { int kind; unsigned value; } DraftInput;

typedef struct { DraftInput first, repeat; } DraftAdcArm;

typedef struct {
    DraftInput input[DRAFT_PATH];
    unsigned size, lines, cost;
} DraftPath;

typedef struct {
    unsigned key_mask;
    unsigned char adc[256], pa[256];
    int sram_failure;
} DraftStimuli;

typedef struct {
    ComboModel model;
    DraftPath path;
    unsigned promise;
} DraftState;

typedef struct {
    DraftPath path[DRAFT_MAX_MOVES];
    unsigned size;
    int band_limited;
} DraftMoves;

typedef struct {
    ComboModel current, trial, result;
    DraftState beam[2][DRAFT_BEAM];
    DraftStimuli stimuli;
    DraftMoves moves;
    DraftPath best;
    unsigned trials, work, gain, input_lines, line_limit;
    int exhausted;
} DraftSearch;

static void mark_neighbors(unsigned char *values, unsigned center)
{
    if (center > 255u) return;
    values[center] = 1;
    if (center) values[center - 1u] = 1;
    if (center < 255u) values[center + 1u] = 1;
}

static void observe_condition(DraftStimuli *stimuli, int condition, unsigned arg)
{
    if (condition == CC_KEY_IS) stimuli->key_mask |= 1u << arg;
    if (condition == CC_ADC_GE || condition == CC_ADC_LT) mark_neighbors(stimuli->adc, arg);
    if (condition == CC_SW_MASK || condition == CC_SW_CLEAR) {
        stimuli->pa[arg] = 1;
        stimuli->pa[255u ^ arg] = 1;
    }
    if (condition >= CC_VALUE_GE && condition <= CC_VALUE_LT) mark_neighbors(stimuli->pa, arg);
    if (condition == CC_VALUE_EQ || condition == CC_VALUE_NE) mark_neighbors(stimuli->pa, arg);
    if (condition == CC_SRAM_BAD) stimuli->sram_failure = 1;
}

static void read_rules(DraftStimuli *stimuli, const ComboSpec *spec)
{
    int i;
    ComboAdcBand band;
    const ComboRule *row;
    stimuli->adc[0] = stimuli->adc[255] = 1;
    stimuli->pa[0] = stimuli->pa[255] = 1;
    for (i = 0; i < spec->rows; ++i) {
        row = &spec->rule[i];
        if (row->event == CE_KEY) stimuli->key_mask |= 1u << row->event_arg;
        if (row->event == CE_KEY_ANY) stimuli->key_mask |= 1u;
        if (row->event == CE_SWITCH_CHANGED) {
            stimuli->pa[row->event_arg] = 1;
            stimuli->pa[255u ^ (unsigned)row->event_arg] = 1;
        }
        if (row->event == CE_ADC_BAND && combo_adc_band_decode_confirm(row->event_arg, &band, NULL)) {
            mark_neighbors(stimuli->adc, band.low);
            mark_neighbors(stimuli->adc, band.high);
        }
        observe_condition(stimuli, row->condition, (unsigned)row->condition_arg);
        if (row->logic != CL_SINGLE) observe_condition(stimuli, row->condition2, (unsigned)row->condition_arg2);
        if (row->logic >= CL_AND3) observe_condition(stimuli, row->condition3, (unsigned)row->condition_arg3);
    }
}

static int repeated_input(int kind)
{
    return kind == COMBO_INPUT_TICK || kind == COMBO_INPUT_KK1 || kind == COMBO_INPUT_KK2;
}

static unsigned input_lines(DraftInput input)
{
    return repeated_input(input.kind) ? (input.value + COMBO_MODEL_MAX_STEP - 1u) / COMBO_MODEL_MAX_STEP : 1u;
}

static void append_input(DraftPath *path, int kind, unsigned value)
{
    DraftInput *input = &path->input[path->size++];
    input->kind = kind;
    input->value = value;
    path->lines += input_lines(*input);
    path->cost += repeated_input(kind) ? value :
        kind == COMBO_INPUT_KEY_DOWN || kind == COMBO_INPUT_KEY_UP ? COMBO_GESTURE_STABLE_FRAMES : 1u;
}

static int same_path(const DraftPath *a, const DraftPath *b)
{
    unsigned i;
    if (a->size != b->size) return 0;
    for (i = 0; i < a->size; ++i)
        if (a->input[i].kind != b->input[i].kind || a->input[i].value != b->input[i].value) return 0;
    return 1;
}

static void add_move(DraftMoves *moves, const DraftPath *move)
{
    unsigned i;
    if (moves->size == DRAFT_MAX_MOVES || move->cost > DRAFT_MAX_WAIT) return;
    for (i = 0; i < moves->size; ++i)
        if (same_path(&moves->path[i], move)) return;
    moves->path[moves->size++] = *move;
}

static void add_single(DraftMoves *moves, int kind, unsigned long value)
{
    DraftPath path;
    if (repeated_input(kind) && !value) return;
    if (repeated_input(kind) && value > DRAFT_MAX_WAIT) value = DRAFT_MAX_WAIT;
    memset(&path, 0, sizeof(path));
    append_input(&path, kind, (unsigned)value);
    add_move(moves, &path);
}

static void add_gesture(DraftMoves *moves, unsigned key, unsigned hold)
{
    DraftPath path;
    memset(&path, 0, sizeof(path));
    append_input(&path, COMBO_INPUT_KEY_DOWN, key);
    if (hold) append_input(&path, COMBO_INPUT_TICK, hold);
    append_input(&path, COMBO_INPUT_KEY_UP, COMBO_KEY_EMPTY);
    add_move(moves, &path);
}

static void comparison_adc(DraftMoves *moves, const ComboModel *model, int condition, int argument)
{
    ComboComparison comparison;
    unsigned operand, value;
    if (condition != CC_COMPARE_OPERANDS || !combo_compare_unpack(argument, &comparison)) return;
    if (comparison.left == COMBO_OPERAND_ADC) operand = comparison.right;
    else if (comparison.right == COMBO_OPERAND_ADC) operand = comparison.left;
    else return;
    if (!operand || operand > COMBO_VAR_LIMIT) return;
    value = model->values[operand - 1u];
    if (value > 255u) return;
    add_single(moves, COMBO_INPUT_ADC, value);
    if (value) add_single(moves, COMBO_INPUT_ADC, value - 1u);
    if (value < 255u) add_single(moves, COMBO_INPUT_ADC, value + 1u);
}

static void adc_moves(DraftMoves *moves, const DraftStimuli *stimuli, const ComboModel *model)
{
    int i;
    unsigned value;
    const ComboRule *row;
    if (!model->plan.adc) return;
    if (!model->adc_busy && !model->adc_time.hold && model->spec.adc_mode != TASK_ADC_DELAY) return;
    add_single(moves, COMBO_INPUT_ADC, 0u);
    add_single(moves, COMBO_INPUT_ADC, 255u);
    for (i = 0; i < model->spec.rows; ++i) {
        row = &model->spec.rule[i];
        comparison_adc(moves, model, row->condition, row->condition_arg);
        if (row->logic != CL_SINGLE) comparison_adc(moves, model, row->condition2, row->condition_arg2);
        if (row->logic >= CL_AND3) comparison_adc(moves, model, row->condition3, row->condition_arg3);
    }
    for (value = 1u; value < 255u; ++value)
        if (stimuli->adc[value]) add_single(moves, COMBO_INPUT_ADC, value);
}

static int adc_arm(const ComboModel *model, int i, DraftAdcArm *arm)
{
    const ComboRule *row = &model->spec.rule[i];
    const ComboPeriodicSlot *slot;
    unsigned key = 0;
    switch (row->event) {
    case CE_KEY: case CE_KEY_ANY:
        if (row->event == CE_KEY) key = (unsigned)row->event_arg;
        else if (row->condition == CC_KEY_IS) key = (unsigned)row->condition_arg;
        else if (row->logic != CL_SINGLE && row->condition2 == CC_KEY_IS) key = (unsigned)row->condition_arg2;
        else if (row->logic >= CL_AND3 && row->condition3 == CC_KEY_IS) key = (unsigned)row->condition_arg3;
        arm->first.kind = arm->repeat.kind = COMBO_INPUT_KEY;
        arm->first.value = arm->repeat.value = key;
        return 1;
    case CE_KK1: case CE_KK2:
        arm->first.kind = arm->repeat.kind = row->event == CE_KK1 ? COMBO_INPUT_KK1 : COMBO_INPUT_KK2;
        arm->first.value = arm->repeat.value = 1u;
        return 1;
    case CE_RUN_PERIOD:
        if (model->running != COMBO_TIMER_RUNNING) return 0;
        /* The interval lookup is shared with ordinary period rules. */
    case CE_PERIOD:
        if (!model->plan.tick_ms || !model->period_remaining[i]) return 0;
        arm->first.kind = arm->repeat.kind = COMBO_INPUT_TICK;
        arm->first.value = model->period_remaining[i];
        arm->repeat.value = (unsigned)row->event_arg / model->plan.tick_ms;
        return 1;
    case CE_PERIODIC_SLOT:
        slot = &model->periodic.slot[row->event_arg - 1];
        if (slot->status != COMBO_PERIODIC_RUNNING || slot->period > DRAFT_MAX_WAIT) return 0;
        arm->first.kind = arm->repeat.kind = COMBO_INPUT_TICK;
        arm->first.value = (unsigned)slot->remaining + slot->skip + slot->phase;
        arm->repeat.value = (unsigned)slot->period;
        return 1;
    }
    return 0;
}

static unsigned adc_arms(const ComboModel *model, DraftAdcArm arms[DRAFT_MAX_ADC_ARMS])
{
    DraftAdcArm choice;
    unsigned count = 0, k;
    int i, end, j;
    for (i = 0; i < model->spec.rows && count < DRAFT_MAX_ADC_ARMS; i = end) {
        end = combo_group_end(&model->spec, i, NULL);
        if (!adc_arm(model, i, &choice)) continue;
        for (j = i; j < end && model->spec.rule[j].action != CA_ADC_START; ++j) {}
        if (j == end) continue;
        for (k = 0; k < count; ++k) {
            if (choice.first.kind == arms[k].first.kind && choice.first.value == arms[k].first.value &&
                choice.repeat.value == arms[k].repeat.value) break;
        }
        if (k == count) arms[count++] = choice;
    }
    return count;
}

typedef struct {
    const DraftAdcArm *arm;
    unsigned settle, next_wait, initial_settle;
    int converting;
} DraftBandConversion;

static void append_sample_ticks(DraftPath *path, unsigned ticks)
{
    DraftInput *last = path->size ? &path->input[path->size - 1u] : NULL;
    if (!last || last->kind != COMBO_INPUT_TICK) {
        append_input(path, COMBO_INPUT_TICK, ticks);
        return;
    }
    path->lines -= input_lines(*last);
    last->value += ticks;
    path->lines += input_lines(*last);
    path->cost += ticks;
}

static void append_band_samples(DraftPath *path, DraftBandConversion *conversion,
                                unsigned value, unsigned samples)
{
    const DraftAdcArm *arm = conversion->arm;
    unsigned period = arm && arm->repeat.kind == COMBO_INPUT_TICK ? arm->repeat.value : 0u;
    unsigned elapsed;
    if (conversion->settle && samples) append_input(path, COMBO_INPUT_ADC, value);
    for (; samples; --samples) {
        if (!conversion->converting && arm) {
            if (period) append_sample_ticks(path, conversion->next_wait);
            else append_input(path, arm->first.kind, conversion->next_wait);
            conversion->next_wait = arm->repeat.value;
        }
        if (!conversion->settle) {
            append_input(path, COMBO_INPUT_ADC, value);
            conversion->converting = 0;
            continue;
        }
        elapsed = conversion->initial_settle;
        append_sample_ticks(path, elapsed);
        conversion->initial_settle = conversion->settle;
        conversion->converting = 0;
        if (!period) continue;
        /* A callback on the completion tick can start the next conversion. */
        if (elapsed < conversion->next_wait) conversion->next_wait -= elapsed;
        else {
            elapsed = (elapsed - conversion->next_wait) % period;
            conversion->next_wait = period - elapsed;
            conversion->converting = elapsed == 0u;
        }
    }
}

static void add_band_move(DraftMoves *moves, const ComboModel *model, const DraftAdcArm *arm,
                          unsigned seed, unsigned seed_samples, unsigned threshold, unsigned samples)
{
    DraftPath move;
    DraftBandConversion conversion;
    if (!model->adc_busy && !arm) return;
    memset(&move, 0, sizeof(move));
    conversion.arm = arm;
    conversion.converting = model->adc_busy;
    conversion.next_wait = arm ? arm->first.value : 0u;
    conversion.settle = model->spec.adc_mode == TASK_ADC_DELAY ? (model->plan.reload >= 19u ? 3u : 4u) : 0u;
    conversion.initial_settle = model->adc_busy && model->adc_delay ? model->adc_delay : conversion.settle;
    append_band_samples(&move, &conversion, seed, seed_samples);
    append_band_samples(&move, &conversion, threshold, samples);
    if (move.cost > DRAFT_MAX_WAIT && model->plan.adc_bands.confirmation) moves->band_limited = 1;
    add_move(moves, &move);
}

static unsigned band_samples(const ComboModel *model, unsigned index, unsigned side)
{
    const ComboAdcBand *band = &model->plan.adc_bands.band[index];
    unsigned samples = side == COMBO_ADC_BAND_RISE ? band->rise_samples : band->fall_samples;
    if (model->adc_bands.candidate[index] == side && model->adc_bands.streak[index] < samples)
        samples -= model->adc_bands.streak[index];
    return samples;
}

static void adc_band_moves(DraftMoves *moves, const ComboModel *model)
{
    DraftAdcArm arms[DRAFT_MAX_ADC_ARMS];
    const ComboAdcBand *band;
    unsigned uncovered = 0, n, i, direction, mask, seed, threshold, seed_samples, samples, side;
    int row, end, branch;
    if (!model->plan.adc_bands.count) return;
    for (row = 0; row < model->spec.rows; row = end) {
        const ComboRule *rule = &model->spec.rule[row];
        end = combo_group_end(&model->spec, row, NULL);
        if (rule->event != CE_ADC_BAND) continue;
        for (branch = row; branch < end && combo_rule_covered(model, (unsigned)branch); ++branch) {}
        if (branch < end) uncovered |= combo_adc_band_mask(&model->plan.adc_bands, rule->event_arg);
    }
    if (!uncovered) return;
    n = adc_arms(model, arms);
    for (i = 0; i < model->plan.adc_bands.count; ++i) {
        mask = (uncovered >> (i * 2u)) & COMBO_ADC_BAND_EITHER;
        band = &model->plan.adc_bands.band[i];
        if (band->session && (!(model->adc_bands.active & (1u << i)) ||
            (model->adc_busy && !(model->adc_bands.eligible & (1u << i))))) continue;
        side = model->adc_bands.side[i];
        for (direction = COMBO_ADC_BAND_RISE; direction <= COMBO_ADC_BAND_FALL; ++direction) {
            unsigned k, opposite = direction == COMBO_ADC_BAND_RISE ? COMBO_ADC_BAND_FALL : COMBO_ADC_BAND_RISE;
            if (!(mask & direction)) continue;
            threshold = direction == COMBO_ADC_BAND_RISE ? band->high : band->low;
            seed = opposite == COMBO_ADC_BAND_RISE ? band->high : band->low;
            seed_samples = side == opposite || (!side && (band->initial_edges & direction)) ?
                0u : band_samples(model, i, opposite);
            samples = seed_samples ? (direction == COMBO_ADC_BAND_RISE ? band->rise_samples : band->fall_samples) :
                band_samples(model, i, direction);
            add_band_move(moves, model, NULL, seed, seed_samples, threshold, samples);
            for (k = 0; k < n; ++k)
                add_band_move(moves, model, &arms[k], seed, seed_samples, threshold, samples);
        }
    }
}

static void waiting_moves(DraftMoves *moves, const ComboModel *model)
{
    unsigned i, remaining;
    int row;
    for (i = 0; i < COMBO_DELAY_SLOTS; ++i)
        if (model->delays.left[i]) add_single(moves, COMBO_INPUT_TICK, (unsigned long)model->delays.left[i] +
            model->delays.skip[i] + ((model->delays.phase >> i) & 1u));
    for (i = 0; i < COMBO_PERIODIC_SLOTS; ++i) {
        const ComboPeriodicSlot *slot = &model->periodic.slot[i];
        if (slot->status == COMBO_PERIODIC_RUNNING)
            add_single(moves, COMBO_INPUT_TICK, slot->remaining + slot->skip + slot->phase);
    }
    if (model->adc_busy) {
        if (model->adc_delay) add_single(moves, COMBO_INPUT_TICK, model->adc_delay);
        if (model->adc_time.left) add_single(moves, COMBO_INPUT_TICK, model->adc_time.left + model->adc_time.skip);
        else if (model->adc_polls) add_single(moves, COMBO_INPUT_TICK, model->adc_polls);
    }
    if (model->sram_phase) add_single(moves, COMBO_INPUT_TICK, (unsigned long)model->spec.sram_words * 2u - model->sram_index);
    for (row = 0; row < model->spec.rows; ++row) {
        int event = model->spec.rule[row].event;
        if ((event == CE_PERIOD || (event == CE_RUN_PERIOD && model->running == COMBO_TIMER_RUNNING)) &&
            !combo_rule_covered(model, (unsigned)row)) add_single(moves, COMBO_INPUT_TICK, model->period_remaining[row]);
    }
    for (i = 0; i < COMBO_AUX_CLOCKS; ++i)
        if (model->clock_states[i] == COMBO_TIMER_RUNNING) add_single(moves, COMBO_INPUT_TICK, model->clock_ticks[i]);
    if (model->running == COMBO_TIMER_RUNNING && model->plan.tick_ms) {
        unsigned last = (unsigned)model->spec.timer_last;
        remaining = model->timer > last ? model->timer - last : last - model->timer;
        add_single(moves, COMBO_INPUT_TICK, remaining * (1000ul / model->plan.tick_ms));
    }
    if (model->plan.ext_clock && (model->external.left || model->external.load_pending))
        add_single(moves, model->plan.ext_clock == 1 ? COMBO_INPUT_KK1 : COMBO_INPUT_KK2,
                   (unsigned long)model->external.left + (unsigned)model->external.load_pending);
}

static void gather_moves(DraftMoves *moves, const DraftStimuli *stimuli, const ComboModel *model)
{
    unsigned i, flags, hold;
    moves->size = 0;
    moves->band_limited = 0;
    adc_band_moves(moves, model);
    waiting_moves(moves, model);
    adc_moves(moves, stimuli, model);
    for (i = 0; i < COMBO_GESTURE_KEYS; ++i)
        if (stimuli->key_mask & (1u << i)) add_single(moves, COMBO_INPUT_KEY, i);
    for (i = 0; i < COMBO_GESTURE_KEYS; ++i) {
        flags = model->plan.gesture.event[i];
        hold = model->plan.gesture.hold[i] + 1u;
        if (flags & COMBO_GESTURE_SHORT) add_gesture(moves, i, 0u);
        if (flags & COMBO_GESTURE_LONG) add_gesture(moves, i, hold);
        if (flags & COMBO_GESTURE_REPEAT)
            add_gesture(moves, i, hold + ((flags & COMBO_GESTURE_LONG) ? model->plan.gesture.gap[i] : 0u));
    }
    if (model->plan.wire.kk1_irq || model->plan.ext_clock == 1) add_single(moves, COMBO_INPUT_KK1, 1u);
    if (model->plan.wire.kk2_irq || model->plan.ext_clock == 2) add_single(moves, COMBO_INPUT_KK2, 1u);
    if (model->plan.switches)
        for (i = 0; i < 256u; ++i)
            if (stimuli->pa[i] && i != model->switches) add_single(moves, COMBO_INPUT_SWITCH, i);
    if (model->plan.verify_words && stimuli->sram_failure && !model->sram_failure_armed)
        add_single(moves, COMBO_INPUT_FAIL_SRAM, (unsigned)model->spec.sram_offset);
    add_single(moves, COMBO_INPUT_TICK, 1u);
    if (model->plan.tick_ms || model->sram_phase || model->adc_busy) {
        add_single(moves, COMBO_INPUT_TICK, 4u);
        add_single(moves, COMBO_INPUT_TICK, 20u);
    }
}

static int execute_move(ComboModel *model, const DraftPath *move)
{
    unsigned i, left, count;
    int kind;
    for (i = 0; i < move->size; ++i) {
        kind = move->input[i].kind;
        left = move->input[i].value;
        do {
            count = repeated_input(kind) && left > COMBO_MODEL_MAX_STEP ? COMBO_MODEL_MAX_STEP : left;
            if (combo_model_input(model, kind, count)) return 0;
            left -= count;
        } while (left);
    }
    return 1;
}

static int same_state(const ComboModel *a, const ComboModel *b)
{
    const size_t first = offsetof(ComboModel, period_remaining);
    const size_t size = offsetof(ComboModel, passes) - first;
    return !memcmp((const unsigned char *)a + first, (const unsigned char *)b + first, size);
}

static unsigned preparation(const ComboModel *before, const ComboModel *after)
{
    unsigned score;
    if (same_state(before, after)) return 0;
    score = 1u;
    if (before->adc_busy != after->adc_busy || before->adc_time.hold != after->adc_time.hold) score += 24u;
    if (before->adc_bands.active != after->adc_bands.active) score += 24u;
    if (memcmp(before->adc_bands.side, after->adc_bands.side, sizeof(before->adc_bands.side))) score += 28u;
    else if (memcmp(before->adc_bands.streak, after->adc_bands.streak, sizeof(before->adc_bands.streak))) score += 12u;
    if (before->sram_phase != after->sram_phase || before->sram_failure_armed != after->sram_failure_armed) score += 16u;
    if (before->external.left != after->external.left || before->external.load_pending != after->external.load_pending) score += 12u;
    if (before->running != after->running || before->flag != after->flag || before->last_key != after->last_key) score += 8u;
    if (memcmp(before->values, after->values, sizeof(before->values)) || before->value != after->value) score += 6u;
    if (memcmp(&before->periodic, &after->periodic, sizeof(before->periodic)) ||
        memcmp(&before->delays, &after->delays, sizeof(before->delays))) score += 4u;
    if (before->switches != after->switches || before->analog_input != after->analog_input) score += 2u;
    return score;
}

static int path_preferred(const DraftPath *new_path, const DraftPath *old_path)
{
    return new_path->lines < old_path->lines || (new_path->lines == old_path->lines && new_path->cost < old_path->cost);
}

static void save_preparation(DraftState *beam, unsigned *size, const ComboModel *model,
                             const DraftPath *path, unsigned promise)
{
    unsigned i, replace = 0;
    for (i = 0; i < *size; ++i) {
        if (same_state(&beam[i].model, model)) {
            if (!path_preferred(path, &beam[i].path)) return;
            replace = i;
            break;
        }
        if (beam[i].promise < beam[replace].promise ||
            (beam[i].promise == beam[replace].promise && path_preferred(&beam[replace].path, &beam[i].path)))
            replace = i;
    }
    if (i == *size) {
        if (*size < DRAFT_BEAM) replace = (*size)++;
        else if (promise < beam[replace].promise ||
            (promise == beam[replace].promise && !path_preferred(path, &beam[replace].path))) return;
    }
    beam[replace].model = *model;
    beam[replace].path = *path;
    beam[replace].promise = promise;
}

static void probe_moves(DraftSearch *search, const ComboModel *origin, const DraftPath *prefix,
                        DraftState *next, unsigned *next_count, unsigned initial_hits)
{
    DraftMoves *moves = &search->moves;
    DraftPath path;
    const DraftPath *move;
    unsigned i, k, gain, promise;
    gather_moves(moves, &search->stimuli, origin);
    if (moves->band_limited) search->exhausted = 1;
    for (i = 0; i < moves->size; ++i) {
        if (search->trials == DRAFT_MAX_TRIALS) { search->exhausted = 1; return; }
        move = &moves->path[i];
        if (prefix->size + move->size > DRAFT_PATH || move->cost > DRAFT_MAX_WORK - search->work ||
            search->input_lines + prefix->lines + move->lines > search->line_limit) {
            search->exhausted = 1;
            continue;
        }
        path = *prefix;
        for (k = 0; k < move->size; ++k) append_input(&path, move->input[k].kind, move->input[k].value);
        search->trial = *origin;
        search->trials++;
        search->work += move->cost;
        if (!execute_move(&search->trial, move)) continue;
        gain = combo_rule_covered_count(&search->trial) - initial_hits;
        if (gain && (gain > search->gain || (gain == search->gain && path_preferred(&path, &search->best)))) {
            search->gain = gain;
            search->best = path;
            search->result = search->trial;
        } else if (!gain && next && !search->gain) {
            promise = preparation(origin, &search->trial);
            if (promise && !same_state(&search->current, &search->trial))
                save_preparation(next, next_count, &search->trial, &path, promise);
        }
    }
}

static int find_path(DraftSearch *search)
{
    DraftPath empty;
    unsigned depth, count, next_count, hits, i;
    memset(&empty, 0, sizeof(empty));
    search->gain = 0;
    hits = combo_rule_covered_count(&search->current);
    count = 0;
    probe_moves(search, &search->current, &empty, search->beam[0], &count, hits);
    for (depth = 1u; !search->gain && count && depth < DRAFT_DEPTH; ++depth) {
        next_count = 0;
        for (i = 0; i < count; ++i) {
            DraftState *parent = &search->beam[(depth - 1u) & 1u][i];
            DraftState *next = depth + 1u < DRAFT_DEPTH ? search->beam[depth & 1u] : NULL;
            probe_moves(search, &parent->model, &parent->path, next, &next_count, hits);
        }
        count = next_count;
    }
    return search->gain != 0u;
}

static void write_input(TaskWriter *writer, DraftInput input)
{
    static const char *const repeat_names[] = {"节拍", "KK1", "KK2"};
    unsigned count;
    if (repeated_input(input.kind)) {
        unsigned index = input.kind == COMBO_INPUT_TICK ? 0u : input.kind == COMBO_INPUT_KK1 ? 1u : 2u;
        while (input.value) {
            count = input.value < COMBO_MODEL_MAX_STEP ? input.value : COMBO_MODEL_MAX_STEP;
            task_write(writer, "%s %u\n", repeat_names[index], count);
            input.value -= count;
        }
        return;
    }
    switch (input.kind) {
    case COMBO_INPUT_KEY: task_write(writer, "按键 %X\n", input.value); break;
    case COMBO_INPUT_KEY_DOWN: task_write(writer, "按住 %X\n", input.value); break;
    case COMBO_INPUT_KEY_UP: task_write(writer, "松开\n"); break;
    case COMBO_INPUT_ADC: task_write(writer, "ADC %u\n", input.value); break;
    case COMBO_INPUT_SWITCH: task_write(writer, "PA %u\n", input.value); break;
    case COMBO_INPUT_FAIL_SRAM: task_write(writer, "SRAM失败 %04XH\n", input.value); break;
    }
}

static int write_sram_assertion(TaskWriter *writer, const ComboModel *model)
{
    const unsigned address = model->sram_write_addr;
    const unsigned width = model->sram_write_width;
    const int digits = (int)(width * 2u);
    unsigned i, distance;
    if (!model->sram_written ||
        (model->sram_write_from_verify && (model->sram_phase || model->sram_verify_status != 1u))) return 0;
    for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *record = &model->plan.records.record[i];
        if (!record->count || record->width != width || address < record->base) continue;
        distance = address - record->base;
        if (distance % record->stride || distance / record->stride >= record->count) continue;
        task_write(writer, "检查SRAM记录 R%u %u %0*XH\n", i + 1u, distance / record->stride,
                   digits, model->sram_write_word);
        return 1;
    }
    task_write(writer, "检查SRAM %04XH %u %0*XH\n", address, width, digits, model->sram_write_word);
    return 1;
}

static void write_assertions(TaskWriter *writer, const ComboModel *model)
{
    char frame[7];
    unsigned i, assertions = 0;
    if (model->plan.display) {
        combo_model_visible_frame(model, frame);
        for (i = 0; i < 6u; ++i) if (frame[i] == ' ') frame[i] = '_';
        task_write(writer, "检查显示 %s\n", frame);
        ++assertions;
    }
    if (model->plan.led) { task_write(writer, "检查LED %02XH\n", model->led); ++assertions; }
    if (model->dac_valid) { task_write(writer, "检查DAC %02XH\n", model->dac); ++assertions; }
    if (model->adc_valid) { task_write(writer, "检查ADC %u\n", model->adc); ++assertions; }
    if (model->pit_wave_writes) { task_write(writer, "检查8254初值 %04XH\n", model->pit_wave_reload); ++assertions; }
    if (assertions < DRAFT_MAX_ASSERTIONS && write_sram_assertion(writer, model)) ++assertions;
    for (i = 0; i < COMBO_VAR_LIMIT && assertions < DRAFT_MAX_ASSERTIONS; ++i)
        if ((model->plan.vars & (1u << i)) && model->values[i]) {
            task_write(writer, "检查变量 V%u %u\n", i + 1u, model->values[i]);
            ++assertions;
        }
    for (i = (unsigned)model->spec.rows; i > 0u && assertions < DRAFT_MAX_ASSERTIONS; --i)
        if (combo_rule_covered(model, i - 1u)) {
            task_write(writer, "检查规则 %u\n", i);
            ++assertions;
            break;
        }
}

static const char *draft(DraftSearch *search, const ComboSpec *spec, int assertions,
                         TaskWriter *script, TaskWriter *report, char *replay_report)
{
    const char *error = combo_model_init(&search->current, spec);
    unsigned i;
    if (error) return error;
    search->line_limit = search->current.plan.adc_bands.confirmation ? DRAFT_CONFIRM_LINES : DRAFT_MAX_LINES;
    read_rules(&search->stimuli, spec);
    task_write(script, "# 由当前规则模型推演的回放草稿\n");
    while (combo_rule_covered_count(&search->current) < (unsigned)spec->rows && script->ok && find_path(search)) {
        for (i = 0; i < search->best.size; ++i) write_input(script, search->best.input[i]);
        search->input_lines += search->best.lines;
        search->current = search->result;
    }
    if (!search->input_lines) {
        task_write(script, "节拍 1\n");
        if (combo_model_input(&search->current, COMBO_INPUT_TICK, 1u)) return "无法生成基础回放输入。";
        search->input_lines = 1;
    }
    if (assertions) write_assertions(script, &search->current);
    if (!script->ok) return "回放草稿超出脚本缓冲区。";
    error = combo_playback(spec, script->text, &search->trial, replay_report, DRAFT_REPLAY_REPORT);
    if (error || memcmp(&search->current.coverage, &search->trial.coverage, sizeof(search->trial.coverage)))
        return "草稿复跑结果与搜索不一致。";
    task_write(report, "自动回放草稿 · %u 条输入\n\n", search->input_lines);
    combo_rule_coverage_report(&search->trial, report);
    if (combo_rule_covered_count(&search->trial) < (unsigned)spec->rows)
        task_write(report, "%s。未命中的规则可按题目继续补充输入。\n",
                   search->exhausted ? "已达到自动搜索预算" : "当前搜索未找到更多命中路径");
    if (assertions) task_write(report, "检查值来自这次模型推演，可按题目预期修改。\n");
    return report->ok ? NULL : "回放草稿报告超出缓冲区。";
}

const char *combo_replay_draft(const ComboSpec *spec, int assertions, char *script, size_t script_capacity,
                              char *report, size_t report_capacity)
{
    DraftSearch *search;
    TaskWriter script_writer, report_writer;
    char *script_scratch, *report_scratch;
    const char *error;
    if (!spec || !script || !report || script == report || !script_capacity || !report_capacity)
        return "请提供规则、脚本区和报告区。";
    search = (DraftSearch *)calloc(1u, sizeof(*search));
    script_scratch = (char *)malloc(COMBO_PLAYBACK_SCRIPT_CAP);
    report_scratch = (char *)malloc(DRAFT_REPLAY_REPORT);
    if (!search || !script_scratch || !report_scratch) error = "回放草稿可用内存不足。";
    else {
        task_writer_init(&script_writer, script_scratch, script_capacity < COMBO_PLAYBACK_SCRIPT_CAP ?
                         script_capacity : COMBO_PLAYBACK_SCRIPT_CAP);
        task_writer_init(&report_writer, report_scratch, report_capacity < DRAFT_REPLAY_REPORT ?
                         report_capacity : DRAFT_REPLAY_REPORT);
        error = draft(search, spec, assertions, &script_writer, &report_writer, report_scratch);
        if (!error) {
            memcpy(script, script_scratch, script_writer.length + 1u);
            memcpy(report, report_scratch, report_writer.length + 1u);
        }
    }
    free(report_scratch);
    free(script_scratch);
    free(search);
    return error;
}
