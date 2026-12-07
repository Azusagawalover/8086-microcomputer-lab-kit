typedef struct {
    Phrase label, action[COMBO_MODE_ACTION_LIMIT];
} ModeStepSource;

typedef struct {
    ComboModeSequence sequence;
    ModeStepSource source[COMBO_MODE_STEP_LIMIT];
    Phrase heading, trigger, frequency, predicate, ending, reset;
    const char *end, *issue;
} ModePrompt;

enum ModeParseStatus { MODE_UNRELATED, MODE_COMPLETE, MODE_NEEDS_REVIEW };

static int mode_noun(Phrase *f) {
    static const char *const names[] = {"工作模式", "运行模式", "模式", "档位", "档", NULL};
    return any(f, names);
}

static int mode_count(Phrase *f, int *count) {
    Phrase q = *f;
    int n;
    if (!decimal(&q, &n, NULL)) return 0;
    if (take(&q, "种") || take(&q, "个")) {
        if (!mode_noun(&q)) return 0;
    } else if (!mode_noun(&q)) return 0;
    *count = n;
    *f = q;
    return 1;
}

static int mode_trigger(Phrase *f, ModePrompt *mode) {
    static const char *const every[] = {"每来一次", "每次", "每", NULL};
    static const char *const count[] = {"每累计", "每满", "每", NULL};
    ComboModeSequence *sequence = &mode->sequence;
    Phrase q = *f;
    ComboRule row;
    int frequency;
    if (any(&q, count) && decimal(&q, &frequency, NULL) && take(&q, "次")) {
        mode->frequency = *f;
        mode->frequency.end = q.p;
        if (frequency < 1 || frequency > 65535) mode->issue = "累计切换次数须为 1～65535。";
        sequence->every = frequency;
    } else q = *f;
    if (!event(&q, &row, 0)) {
        if (mode->frequency.p) return 0;
        q = *f;
        if (!any(&q, every) || !event(&q, &row, 0)) return 0;
    }
    if (!combo_mode_event_supported(row.event)) return 0;
    sequence->event = row.event;
    sequence->event_arg = row.event_arg;
    *f = q;
    return 1;
}

static int mode_motion(Phrase *f, int *wrap, int *expected, int *inline_list) {
    static const char *const switch_mode[] = {"切换", "换档", "切档", NULL};
    Phrase q = *f;
    int explicit_modes = 0, count = -1, behaviour = -1, colon;
    if (take(&q, "在")) {
        if (!mode_count(&q, &count) || (!take(&q, "之间") && !take(&q, "间"))) return 0;
        explicit_modes = 1;
    }
    take(&q, "依次");
    if (take(&q, "循环")) behaviour = 1;
    if (!any(&q, switch_mode) && (behaviour != 1 || q.p == q.end || *q.p != ':')) return 0;
    take(&q, "到下一");
    if (!explicit_modes) explicit_modes = mode_count(&q, &count) || mode_noun(&q);
    else mode_noun(&q);
    if (behaviour < 0 && take(&q, "并循环")) behaviour = 1;
    colon = take(&q, ":");
    if (!explicit_modes && !colon) return 0;
    *wrap = behaviour;
    *expected = count;
    *inline_list = colon;
    *f = q;
    return 1;
}

static int mode_find_unparsed_guard(Phrase *f, ModePrompt *mode, int *expected, int *inline_list) {
    Phrase q = *f;
    while (q.p < q.end && (!separator(*q.p) || *q.p == ',' ||
                          (*q.p == '!' && q.p + 1 < q.end && q.p[1] == '='))) {
        if (mode_motion(&q, &mode->sequence.wrap, expected, inline_list)) {
            mode->issue = "切换模式前的条件未能完整识别，请核对整组要求。";
            *f = q;
            return 1;
        }
        ++q.p;
    }
    return 0;
}

static int mode_heading(Phrase *f, ModePrompt *mode, int *expected, int *inline_list) {
    Phrase q = *f, predicate;
    int grouped, matched;
    optional_item_number(&q);
    mode->heading.p = mode->trigger.p = q.p;
    if (!mode_trigger(&q, mode)) return 0;
    mode->trigger.end = q.p;
    take(&q, ",");
    predicate = q;
    matched = guard(&q, &mode->sequence.guard, &grouped);
    if (matched == GUARD_VALID) {
        mode->predicate = predicate;
        mode->predicate.end = q.p;
        take(&q, ",");
        if (!take(&q, "则") && !take(&q, "就")) take(&q, "才");
    }
    if (matched == GUARD_INVALID) {
        if (!mode_find_unparsed_guard(&predicate, mode, expected, inline_list)) return 0;
        q = predicate;
    } else if (!mode_motion(&q, &mode->sequence.wrap, expected, inline_list)) return 0;
    mode->heading.end = q.p;
    if (!*inline_list && !wave_boundary(q))
        mode->issue = "切换模式的标题后请用冒号、句号或换行分隔各档。";
    *f = q;
    return 1;
}

static int mode_step_label(Phrase *f, int *ordinal) {
    static const char *const initial[] = {"默认模式", "初始模式", "上电模式", "默认档", "初始档", NULL};
    static const char *const indexed[] = {"工作模式", "运行模式", "模式", "档位", "档", NULL};
    Phrase q = *f;
    int n = 1;
    if (!any(&q, initial)) {
        if (take(&q, "第")) {
            if (!mode_count(&q, &n)) return 0;
        } else if (!any(&q, indexed) || !decimal(&q, &n, NULL)) return 0;
    }
    *ordinal = n;
    *f = q;
    return 1;
}

static int mode_policy(Phrase f, int *wrap) {
    static const char *const hold[] = {"到最后一档后保持", "到最后一档保持", "到最后保持", "到末档保持",
        "到达末档后保持", "最后一档保持", "末档保持", "到最后停止切换", "末档不再切换", NULL};
    static const char *const loop[] = {"到最后返回首档", "到末档后回到初始模式", "以后循环切换", "之后循环切换",
        "以后循环", "之后循环", "循环切换", "循环", NULL};
    int selected;
    if (any(&f, hold)) selected = 0;
    else if (any(&f, loop)) selected = 1;
    else return 0;
    if (f.p != f.end) return 0;
    *wrap = selected;
    return 1;
}

static int mode_reset(Phrase f, int *key) {
    static const char *const reset[] = {"恢复默认模式", "恢复初始模式", "回到默认模式", "回到初始模式",
        "恢复初始档", "恢复默认档", "回到首档", "复位模式", "复位", NULL};
    int selected;
    if (!key_event(&f, &selected)) return 0;
    take(&f, "后");
    if (!any(&f, reset) || f.p != f.end) return 0;
    *key = selected;
    return 1;
}

static int mode_actions(Phrase f, const Proposal *p, int event_kind,
                        ComboModeStep *step, ModeStepSource *source) {
    static const char *const joins[] = {"并且", "然后", "同时", "以及", "接着", "并", "且", "再", NULL};
    ComboRule row;
    ComboModeAction *entry;
    Phrase span;
    for (;;) {
        if (step->actions == COMBO_MODE_ACTION_LIMIT) return 0;
        memset(&row, 0, sizeof(row));
        row.event = event_kind;
        span = f;
        if (!action(&f, &row, p) || row.condition != CC_ALWAYS || row.logic != CL_SINGLE) return 0;
        span.end = f.p;
        source->action[step->actions] = span;
        entry = &step->action[step->actions++];
        entry->action = row.action;
        entry->arg = row.arg;
        entry->extra = row.extra;
        if (f.p == f.end) return 1;
        if (!any(&f, joins)) return 0;
    }
}

static int mode_separator(Phrase *f) {
    return wave_next_clause(f) || take(f, "、");
}

static int mode_item(Phrase f, Phrase *item, const char **boundary, int *continued) {
    static const char list_separator[] = "、";
    const char *cursor = f.p, *position;
    char delimiter;
    int quoted = 0;
    *item = f;
    if (!next_fragment(&cursor, f.end, item, &delimiter)) return 0;
    *boundary = delimiter ? cursor - 1 : cursor;
    *continued = 0;
    for (position = item->p; (size_t)(item->end - position) >= sizeof(list_separator) - 1; ++position) {
        if (*position == '"') quoted = !quoted;
        if (!quoted && !memcmp(position, list_separator, sizeof(list_separator) - 1)) {
            *boundary = item->end = position;
            *continued = 1;
            break;
        }
    }
    while (item->end > item->p && spaces(item->end[-1])) --item->end;
    return 1;
}

static int read_mode_prompt(Phrase q, const Proposal *p, ModePrompt *mode) {
    static const char bad_order[] = "请按顺序列出初始模式、模式2、模式3等，每档的动作使用“并”连接。";
    static const char bad_output[] = "每档可填写 1～4 条可识别的动作，暂不支持档内条件。";
    ComboModeSequence *sequence = &mode->sequence;
    Phrase body, item, label;
    int expected = -1, shorthand = 0, style = 0, ending = 0;
    int ordinal, wrap, reset, in_list = 0, more, explicit_step;
    const char *boundary, *consumed;
    memset(mode, 0, sizeof(*mode));
    sequence->reset_key = sequence->wrap = -1;
    if (!mode_heading(&q, mode, &expected, &shorthand)) return MODE_UNRELATED;
    consumed = q.p;
    mode_separator(&q);
    while (mode_item(q, &item, &boundary, &more)) {
        body = item;
        explicit_step = mode_step_label(&body, &ordinal);
        if (explicit_step || (shorthand && style != 1 && !ending && (!style || in_list))) {
            if (!explicit_step) ordinal = sequence->count + 1;
            if (sequence->count >= COMBO_MODE_STEP_LIMIT || ordinal != sequence->count + 1 ||
                ending || (style && style != (explicit_step ? 1 : 2))) {
                if (!mode->issue) mode->issue = bad_order;
            } else {
                label = item;
                label.end = body.p;
                if (explicit_step && !take(&body, ":") && !take(&body, "时")) {
                    if (!mode->issue) mode->issue = bad_order;
                } else if (!mode_actions(body, p, sequence->event,
                                         &sequence->step[sequence->count], &mode->source[sequence->count])) {
                    if (!mode->issue) mode->issue = bad_output;
                }
                if (!explicit_step) label = mode->source[sequence->count].action[0];
                mode->source[sequence->count++].label = label;
            }
            if (!style) style = explicit_step ? 1 : 2;
        } else if (mode_policy(item, &wrap)) {
            if (sequence->wrap >= 0 && sequence->wrap != wrap && !mode->issue)
                mode->issue = "标题和末档要求的切换方式不一致。";
            sequence->wrap = wrap;
            mode->ending = item;
            ending = 1;
        } else if (mode_reset(item, &reset)) {
            if (((sequence->event == CE_KEY && sequence->event_arg == reset) ||
                 (sequence->reset_key >= 0 && sequence->reset_key != reset)) && !mode->issue)
                mode->issue = "请用与切换键不同的一个按键恢复初始模式。";
            sequence->reset_key = reset;
            mode->reset = item;
            ending = 1;
        } else break;

        consumed = boundary;
        q.p = boundary;
        in_list = more;
        if (!mode_separator(&q)) break;
    }
    mode->end = consumed;
    if (!mode->issue && (sequence->count < 2 || (expected >= 0 && expected != sequence->count)))
        mode->issue = "切换模式须列出 2～8 档，且应与题面给出的档数一致。";
    if (!mode->issue && sequence->wrap < 0)
        mode->issue = "请明确末档以后循环切换或保持末档。";
    if (!mode->issue && sequence->every > 1 && combo_mode_has_guard(sequence))
        mode->issue = "请先明确是否只累计满足条件的事件。";
    return mode->issue ? MODE_NEEDS_REVIEW : MODE_COMPLETE;
}

static void trace_mode_row(Proposal *p, int row, Phrase event_source, Phrase condition_source, Phrase output) {
    ComboRuleSource *trace = &p->trace->rule[row];
    trace->event = wave_span(p, event_source);
    trace->condition = wave_span(p, condition_source);
    trace->action = wave_span(p, output);
}

static void trace_mode_step(Proposal *p, int *row, const ModePrompt *mode, int stage,
                            Phrase event_source, Phrase condition_source) {
    int i;
    for (i = 0; i < mode->sequence.step[stage].actions; ++i)
        trace_mode_row(p, (*row)++, event_source, condition_source, mode->source[stage].action[i]);
}

static void append_mode_prompt(Proposal *p, const ModePrompt *mode) {
    const ComboModeSequence *sequence = &mode->sequence;
    const Phrase empty = {0};
    int first = p->draft.rows, row = first, stage, next, eligible;
    int grouped = sequence->every > 1;
    const char *issue = combo_mode_expand(&p->draft, sequence, NULL);
    if (issue) {
        unknown(p, mode->heading.p, mode->end);
        note(p, issue);
        note(p, "\r\n");
        return;
    }
    if (!p->trace) { place_source_rows(p, first, mode->heading.p); return; }

    trace_mode_row(p, row++, mode->source[0].label, empty, mode->source[0].label);
    if (grouped) trace_mode_row(p, row++, mode->source[0].label, empty, mode->frequency);
    trace_mode_step(p, &row, mode, 0, mode->source[0].label, empty);
    if (combo_mode_has_guard(sequence) || grouped) {
        trace_mode_row(p, row++, mode->trigger, empty, mode->heading);
        if (grouped) trace_mode_row(p, row++, mode->trigger, empty, mode->frequency);
        trace_mode_row(p, row++, mode->trigger, grouped ? mode->frequency : mode->predicate, mode->heading);
        trace_mode_row(p, row++, mode->trigger, empty, mode->ending.p ? mode->ending : mode->heading);
        if (grouped) trace_mode_row(p, row++, mode->trigger, empty, mode->frequency);
        eligible = sequence->wrap ? sequence->count : sequence->count - 1;
        for (stage = 0; stage < eligible; ++stage) {
            next = (stage + 1) % sequence->count;
            trace_mode_step(p, &row, mode, next, mode->trigger, mode->source[stage].label);
        }
    } else if (sequence->wrap) {
        trace_mode_row(p, row++, mode->heading, empty, mode->ending.p ? mode->ending : mode->heading);
        for (stage = 0; stage < sequence->count; ++stage)
            trace_mode_step(p, &row, mode, stage, mode->trigger, mode->source[stage].label);
    } else for (stage = sequence->count - 1; stage > 0; --stage) {
        Phrase destination = stage == sequence->count - 1 && mode->ending.p ? mode->ending : mode->source[stage].label;
        trace_mode_row(p, row++, mode->heading, mode->source[stage-1].label, destination);
        trace_mode_step(p, &row, mode, stage, mode->trigger, mode->source[stage-1].label);
    }
    if (sequence->reset_key >= 0) {
        trace_mode_row(p, row++, mode->reset, empty, mode->reset);
        if (grouped) trace_mode_row(p, row++, mode->reset, empty, mode->reset);
        trace_mode_step(p, &row, mode, 0, mode->reset, empty);
    }
    place_source_rows(p, first, mode->heading.p);
}

static void reserve_mode_variables(Proposal *p, const ModePrompt *mode, int count) {
    unsigned slots = 0;
    int i;
    for (i = 0; i < count; ++i) slots |= combo_mode_variables(&mode[i].sequence);
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if ((slots & (1u << i)) && !p->draft.var_name[i][0]) sprintf(p->draft.var_name[i], "V%d", i + 1);
}
