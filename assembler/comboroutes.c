#include "comboroutes.h"

#include <stdio.h>
#include <string.h>

#define FIELD_COUNT 4
#define FIELD_BITS ((1u << FIELD_COUNT) - 1u)
#define MODE_BITS ((1u << (TASK_ADC_IRQ + 1)) - 1u)

static const int port_modules[FIELD_COUNT] = {M_PPI, M_PIT, M_ADC, M_DAC};
static const char *const port_names[FIELD_COUNT] = {"8255", "8254", "ADC", "DAC"};
static const char *const mir_names[FIELD_COUNT] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
static const char *const mode_names[] = {"ADC 延时", "ADC PA7 查询", "ADC EOC 中断"};

typedef struct {
    int known, io[FIELD_COUNT], mir[FIELD_COUNT], clock, pa7;
} RouteReference;

typedef struct {
    ComboSpec trial;
    const ComboSpec *draft;
    const ComboRouteOptions *options;
    ComboRouteSet *out;
    RouteReference reference;
    unsigned active_io, active_mir;
    int lock_mir[FIELD_COUNT], preferred_mir[FIELD_COUNT];
    unsigned preference[COMBO_ROUTE_CHOICES];
    char mode_issue[sizeof(((ComboRouteSet *)0)->issue)];
} RouteSearch;

static int mir_valid(int mir) {
    return mir == 0 || mir == 6 || mir == 7;
}

static void read_reference(RouteReference *ref, unsigned mask, const int *io,
                           const WireConfig *wire) {
    int i;
    mask = asm_expand(mask);
    ref->known = 1;
    for (i = 0; i < FIELD_COUNT; ++i)
        ref->io[i] = mask & (1u << port_modules[i]) ? io[i] : -1;
    ref->clock = ref->io[1] >= 0 ? wire->pit_clock : -1;
    ref->mir[0] = ref->io[1] >= 0 ? wire->pit_irq : 0;
    ref->mir[1] = ref->io[2] >= 0 ? wire->adc_irq : 0;
    ref->mir[2] = wire->kk1_irq;
    ref->mir[3] = wire->kk2_irq;
    ref->pa7 = (mask & (1u << M_ADC_POLL)) != 0u;
}

static int opposes_lock(const ComboParseTrace *trace, int setting, int value) {
    const ComboSettingSource *source = &trace->setting[setting];
    return source->source.begin < source->source.end && source->value != value;
}

static const char *retention_plan_error(ComboRouteRetention *out, const char *context,
                                        const char *error) {
    TaskWriter message;
    task_writer_init(&message, out->error, sizeof(out->error));
    task_write(&message, "%s%s", context, error);
    return out->error;
}

const char *combo_routes_retain_locked(const ComboSpec *current, const ComboSpec *parsed,
                                       const ComboParseTrace *trace, const ComboRouteOptions *options,
                                       ComboRouteRetention *out) {
    ComboSpec candidate;
    ComboPlan plan;
    RouteReference old_wires, new_wires;
    const char *error;
    int i;
    unsigned bit;
    if (!out) return "缺少保留接线的候选输出。";
    out->error[0] = 0;
    if (!current || !parsed || !trace || !options)
        return strcpy(out->error, "缺少当前草稿或新提取的接线数据。");
    if (!((options->locked_io | options->locked_mir) & FIELD_BITS) ||
        ((options->locked_io | options->locked_mir) & ~FIELD_BITS))
        return strcpy(out->error, "请先在接线方案中选择有效的锁定项。");
    error = combo_plan_ex(current, &plan, NULL);
    if (error) return retention_plan_error(out, "无法核定当前草稿的接线。", error);
    read_reference(&old_wires, plan.mask, current->io, &plan.wire);

    candidate = *parsed;
    for (i = 0; i < FIELD_COUNT; ++i) {
        bit = 1u << i;
        if (options->locked_io & bit) {
            if (opposes_lock(trace, COMBO_SETTING_PPI_IOY + i, current->io[i])) {
                sprintf(out->error, "新题面指定 %s 接 IOY%d，当前锁定为 IOY%d。",
                        port_names[i], trace->setting[COMBO_SETTING_PPI_IOY + i].value, current->io[i]);
                return out->error;
            }
            candidate.io[i] = current->io[i];
        }
        if (options->locked_mir & bit) {
            int route = current->route[i] ? current->route[i] : old_wires.mir[i];
            if (opposes_lock(trace, COMBO_SETTING_OUT0_MIR + i, route)) {
                char locked[24];
                if (route) sprintf(locked, "MIR%d", route);
                else strcpy(locked, "断开");
                sprintf(out->error, "新题面指定 %s 接 MIR%d，当前锁定为%s。", mir_names[i],
                        trace->setting[COMBO_SETTING_OUT0_MIR + i].value, locked);
                return out->error;
            }
            candidate.route[i] = route;
        }
    }
    error = combo_plan_ex(&candidate, &plan, NULL);
    if (error) return retention_plan_error(out, "保留锁定接线后无法生成。", error);
    read_reference(&new_wires, plan.mask, candidate.io, &plan.wire);
    for (i = 0; i < FIELD_COUNT; ++i) {
        bit = 1u << i;
        if ((options->locked_io & bit) && old_wires.io[i] >= 0 && new_wires.io[i] < 0) {
            sprintf(out->error, "新提取不再使用 %s，无法保留这路锁定的片选接线。", port_names[i]);
            return out->error;
        }
        if ((options->locked_mir & bit) && old_wires.mir[i] != new_wires.mir[i]) {
            sprintf(out->error, "新提取会改变 %s 锁定接线的接通状态。", mir_names[i]);
            return out->error;
        }
    }
    out->spec = candidate;
    return NULL;
}

static unsigned endpoint_changes(int old_endpoint, int new_endpoint) {
    if (old_endpoint == new_endpoint) return 0;
    return (unsigned)(old_endpoint >= 0) + (unsigned)(new_endpoint >= 0);
}

static unsigned score(const RouteSearch *s, ComboRouteCandidate *choice) {
    const RouteReference *ref = &s->reference;
    unsigned preferred = 0, edit_count;
    int i, active_io, old_mir, expected, next_mir;
    for (i = 0; i < FIELD_COUNT; ++i) {
        active_io = (s->active_io & (1u << i)) != 0u;
        if (active_io && choice->io[i] != s->draft->io[i]) preferred++;
        if (ref->known) {
            edit_count = endpoint_changes(ref->io[i], active_io ? choice->io[i] : -1);
        } else {
            edit_count = active_io ? endpoint_changes(s->draft->io[i], choice->io[i]) : 0;
        }
        if (edit_count) choice->io_changed |= 1u << i;
        choice->route_edits += edit_count;

        expected = s->draft->route[i] ? s->draft->route[i] : s->preferred_mir[i];
        next_mir = choice->route[i];
        if (next_mir != expected) preferred++;
        if (ref->known) old_mir = ref->mir[i];
        else old_mir = s->draft->route[i];
        edit_count = endpoint_changes(old_mir ? old_mir : -1, next_mir ? next_mir : -1);
        if (!ref->known && !old_mir) edit_count = 0; /* Auto implies no known wire. */
        if (edit_count) choice->mir_changed |= 1u << i;
        choice->route_edits += edit_count;
    }
    if (ref->known) {
        choice->route_edits += endpoint_changes(ref->clock, s->active_io & 2u ? choice->plan.wire.pit_clock : -1);
        choice->route_edits += ref->pa7 != ((choice->plan.mask & (1u << M_ADC_POLL)) != 0u);
    }
    choice->adc_changed = choice->adc_mode != s->draft->adc_mode;
    return preferred;
}

static int better(const ComboRouteCandidate *a, unsigned a_preference,
                  const ComboRouteCandidate *b, unsigned b_preference) {
    if (a->route_edits != b->route_edits) return a->route_edits < b->route_edits;
    if (a->adc_changed != b->adc_changed) return a->adc_changed < b->adc_changed;
    return a_preference < b_preference;
}

static void add_candidate(RouteSearch *s) {
    ComboRouteSet *out = s->out;
    ComboRouteCandidate choice;
    unsigned preference, position, i;
    const char *error;
    memset(&choice, 0, sizeof(choice));
    error = combo_plan(&s->trial, &choice.plan);
    if (error) {
        if (!s->mode_issue[0]) strcpy(s->mode_issue, error);
        return;
    }
    memcpy(choice.io, s->trial.io, sizeof(choice.io));
    memcpy(choice.route, s->trial.route, sizeof(choice.route));
    choice.adc_mode = s->trial.adc_mode;
    preference = score(s, &choice);
    for (position = 0; position < out->count; ++position) {
        if (better(&choice, preference, &out->candidate[position], s->preference[position]))
            break;
    }
    if (position == COMBO_ROUTE_CHOICES) return;
    if (out->count < COMBO_ROUTE_CHOICES) out->count++;
    for (i = out->count - 1; i > position; --i) {
        out->candidate[i] = out->candidate[i - 1];
        s->preference[i] = s->preference[i - 1];
    }
    out->candidate[position] = choice;
    s->preference[position] = preference;
}

static void search_mir(RouteSearch *s, int i, unsigned occupied) {
    unsigned bit, choices;
    int mir;
    if (i == FIELD_COUNT) {
        add_candidate(s);
        return;
    }
    if (!(s->active_mir & (1u << i))) {
        s->trial.route[i] = 0;
        search_mir(s, i + 1, occupied);
        return;
    }
    choices = s->options->locked_mir & (1u << i) ? 1u << (s->lock_mir[i] - 6) : 3u;
    for (mir = 6; mir <= 7; mir++) {
        bit = 1u << (mir - 6);
        if (!(choices & bit) || (occupied & bit)) continue;
        s->trial.route[i] = mir;
        search_mir(s, i + 1, occupied | bit);
    }
}

static void search_io(RouteSearch *s, int i, unsigned occupied) {
    unsigned bit, choices;
    int io;
    if (i == FIELD_COUNT) {
        search_mir(s, 0, 0);
        return;
    }
    if (!(s->active_io & (1u << i))) {
        s->trial.io[i] = s->draft->io[i];
        search_io(s, i + 1, occupied);
        return;
    }
    choices = s->options->locked_io & (1u << i) ? 1u << s->draft->io[i] : FIELD_BITS;
    for (io = 0; io < FIELD_COUNT; ++io) {
        bit = 1u << io;
        if (!(choices & bit) || (occupied & bit)) continue;
        s->trial.io[i] = io;
        search_io(s, i + 1, occupied | bit);
    }
}

static int locks_fit(RouteSearch *s) {
    int i, io, mir, active;
    int reserved_io[FIELD_COUNT] = {-1, -1, -1, -1};
    int reserved_mir[2] = {-1, -1};
    for (i = 0; i < FIELD_COUNT; ++i) {
        if (s->options->locked_io & (1u << i)) {
            if (s->reference.known && s->reference.io[i] >= 0 && !(s->active_io & (1u << i))) {
                sprintf(s->mode_issue, "此方式会拆除已锁定的 %s 片选接线。", port_names[i]);
                return 0;
            }
            if (s->active_io & (1u << i)) {
                io = s->draft->io[i];
                if (reserved_io[io] >= 0) {
                    sprintf(s->mode_issue, "%s 与 %s 都锁定在 IOY%d。",
                            port_names[reserved_io[io]], port_names[i], io);
                    return 0;
                }
                reserved_io[io] = i;
            }
        }
        if (!(s->options->locked_mir & (1u << i))) continue;
        mir = s->lock_mir[i];
        active = (s->active_mir & (1u << i)) != 0u;
        if (active && !mir) {
            sprintf(s->mode_issue, "%s 已锁定为断开，当前规则需要它触发中断。", mir_names[i]);
            return 0;
        }
        if (!active && mir) {
            sprintf(s->mode_issue, "此方式会拆除已锁定的 %s → MIR%d。", mir_names[i], mir);
            return 0;
        }
        if (!mir) continue;
        if (reserved_mir[mir - 6] >= 0) {
            sprintf(s->mode_issue, "%s 与 %s 都锁定在 MIR%d。",
                    mir_names[reserved_mir[mir - 6]], mir_names[i], mir);
            return 0;
        }
        reserved_mir[mir - 6] = i;
    }
    return 1;
}

/* Probe a mode with neutral assignments first. The validated mask tells
 * the two searches which fields have physical meaning for that mode. */
static void search_mode(RouteSearch *s, int mode, unsigned allowed) {
    ComboPlan probe;
    const char *error;
    int i;
    s->mode_issue[0] = 0;
    s->trial.adc_mode = mode;
    for (i = 0; i < FIELD_COUNT; ++i) {
        s->trial.io[i] = i;
        s->trial.route[i] = 0;
    }
    error = combo_plan(&s->trial, &probe);
    if (error) {
        if (allowed & COMBO_ROUTE_ADC(mode)) strcpy(s->mode_issue, error);
        return;
    }
    if (probe.adc ? !(allowed & COMBO_ROUTE_ADC(mode)) : mode != s->draft->adc_mode)
        return;
    s->active_io = s->active_mir = 0;
    s->preferred_mir[0] = probe.wire.pit_irq;
    s->preferred_mir[1] = probe.wire.adc_irq;
    s->preferred_mir[2] = probe.wire.kk1_irq;
    s->preferred_mir[3] = probe.wire.kk2_irq;
    for (i = 0; i < FIELD_COUNT; ++i) {
        if (probe.mask & (1u << port_modules[i])) s->active_io |= 1u << i;
        if (s->preferred_mir[i]) s->active_mir |= 1u << i;
    }
    if (locks_fit(s)) search_io(s, 0, 0);
}

static const char *find_routes(const ComboSpec *spec, const ComboRouteOptions *options,
                               ComboRouteSet *out, int strict) {
    static const ComboRouteOptions defaults = {0, 0, 0, NULL};
    RouteSearch s;
    ComboPlan original;
    TaskWriter report;
    unsigned allowed;
    int original_valid;
    int i, mode;
    if (!out) return "缺少接线候选输出。";
    memset(out, 0, sizeof(*out));
    out->strict = strict;
    if (!spec) return strcpy(out->issue, "缺少组合规则。");
    if (!options) options = &defaults;
    if (((options->locked_io | options->locked_mir) & ~FIELD_BITS) || (options->adc_modes & ~MODE_BITS))
        return strcpy(out->issue, "接线锁定项或 ADC 方式范围无效。");
    if (spec->adc_mode < TASK_ADC_DELAY || spec->adc_mode > TASK_ADC_IRQ)
        return strcpy(out->issue, "先选择当前 ADC 等待方式。");
    for (i = 0; i < FIELD_COUNT; ++i) {
        if (spec->io[i] < 0 || spec->io[i] >= FIELD_COUNT) {
            sprintf(out->issue, "%s 的片选应为 IOY0～IOY3。", port_names[i]);
            return out->issue;
        }
        if (!mir_valid(spec->route[i])) {
            sprintf(out->issue, "%s 应选择自动、MIR6 或 MIR7。", mir_names[i]);
            return out->issue;
        }
    }
    memset(&s, 0, sizeof(s));
    s.draft = spec;
    s.trial = *spec;
    s.options = options;
    s.out = out;
    original_valid = combo_plan_ex(spec, &original, &out->origin) == NULL;
    if (options->connected) {
        read_reference(&s.reference, options->connected->mask, options->connected->io, &options->connected->wire);
    } else if (original_valid) {
        read_reference(&s.reference, original.mask, spec->io, &original.wire);
    }
    for (i = 0; i < FIELD_COUNT; ++i) {
        if (!(options->locked_mir & (1u << i))) continue;
        if (strict && options->connected && mir_valid(s.reference.mir[i])) {
            s.lock_mir[i] = s.reference.mir[i];
            continue;
        }
        s.lock_mir[i] = spec->route[i];
        if (!s.lock_mir[i]) {
            if (!s.reference.known || !mir_valid(s.reference.mir[i])) {
                sprintf(out->issue, "先给 %s 指定 MIR6 或 MIR7，再锁定这路接线。", mir_names[i]);
                return out->issue;
            }
            s.lock_mir[i] = s.reference.mir[i];
        }
    }
    allowed = !strict && options->adc_modes ? options->adc_modes : COMBO_ROUTE_ADC(spec->adc_mode);
    task_writer_init(&report, out->issue, sizeof(out->issue));
    for (i = 0; i <= TASK_ADC_IRQ; ++i) {
        mode = (spec->adc_mode + i) % (TASK_ADC_IRQ + 1);
        if (i && !(allowed & COMBO_ROUTE_ADC(mode))) continue;
        search_mode(&s, mode, allowed);
        if (s.mode_issue[0]) task_write(&report, "%s：%s\n", mode_names[mode], s.mode_issue);
    }
    if (out->count) {
        out->issue[0] = 0;
        return NULL;
    }
    if (!out->issue[0])
        strcpy(out->issue, "锁定项和允许的 ADC 方式下没有可用接线。请核对 IOY、MIR 与端口方向。");
    return out->issue;
}

const char *combo_routes_find(const ComboSpec *spec, const ComboRouteOptions *options,
                             ComboRouteSet *out) {
    return find_routes(spec, options, out, 0);
}

const char *combo_routes_repair(const ComboSpec *spec, const ComboRouteOptions *options,
                               ComboRouteSet *out) {
    return find_routes(spec, options, out, 1);
}

static void changed(ComboRouteChange *changes, unsigned *count, int kind, int before, int after) {
    if (before != after) {
        ComboRouteChange *change = &changes[(*count)++];
        change->kind = kind;
        change->before = before;
        change->after = after;
    }
}

unsigned combo_routes_changes(const ComboSpec *spec, const ComboRouteSet *set, unsigned index,
                              ComboRouteChange changes[COMBO_ROUTE_CHANGE_LIMIT]) {
    const ComboRouteCandidate *choice;
    unsigned count = 0;
    int i;
    if (!spec || !set || index >= set->count || index >= COMBO_ROUTE_CHOICES || !changes) return 0;
    choice = &set->candidate[index];
    for (i = 0; i < FIELD_COUNT; ++i) {
        changed(changes, &count, COMBO_SETTING_PPI_IOY + i, spec->io[i], choice->io[i]);
        if (choice->route[i] || !set->strict)
            changed(changes, &count, COMBO_SETTING_OUT0_MIR + i, spec->route[i], choice->route[i]);
    }
    if (!set->strict) changed(changes, &count, COMBO_SETTING_ADC_MODE, spec->adc_mode, choice->adc_mode);
    return count;
}

const char *combo_routes_apply(ComboSpec *spec, const ComboRouteSet *set, unsigned index) {
    ComboRouteChange changes[COMBO_ROUTE_CHANGE_LIMIT];
    ComboSpec trial;
    ComboPlan plan;
    unsigned i, count;
    const char *error;
    if (!spec || !set || index >= set->count || index >= COMBO_ROUTE_CHOICES)
        return "请选择一项可采用的接线方案。";
    if (set->strict && spec->adc_mode != set->candidate[index].adc_mode)
        return "ADC 等待方式已调整，请重新查找接线方案。";
    trial = *spec;
    count = combo_routes_changes(spec, set, index, changes);
    for (i = 0; i < count; ++i) {
        int kind = changes[i].kind, value = changes[i].after;
        if (kind == COMBO_SETTING_ADC_MODE) trial.adc_mode = value;
        else if (kind >= COMBO_SETTING_OUT0_MIR) trial.route[kind - COMBO_SETTING_OUT0_MIR] = value;
        else trial.io[kind - COMBO_SETTING_PPI_IOY] = value;
    }
    error = combo_plan(&trial, &plan);
    if (error) return error;
    *spec = trial;
    return NULL;
}
