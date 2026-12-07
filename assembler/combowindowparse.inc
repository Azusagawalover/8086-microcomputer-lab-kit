#define COMBO_WINDOW_EVENT_LIMIT 4

typedef struct {
    ComboModeStep step;
    ModeStepSource source;
} WindowStageActions;

typedef struct {
    ComboRule event[COMBO_WINDOW_EVENT_LIMIT];
    WindowStageActions stage[COMBO_WINDOW_EVENT_LIMIT - 2];
    ComboModeStep success, timeout;
    ModeStepSource success_source, timeout_source;
    Phrase source[COMBO_WINDOW_EVENT_LIMIT], limit, expiration;
    const char *end, *issue;
    int events, duration_ms, order[COMBO_WINDOW_EVENT_LIMIT], repeats, stage_actions;
} WindowPrompt;

static const char *window_sentence_end(Phrase phrase) {
    const char *cursor = phrase.p, *end = phrase.end;
    char delimiter;
    while (next_fragment(&cursor, end, &phrase, &delimiter)) {
        if (delimiter != ',') return delimiter ? cursor - 1 : cursor;
    }
    return cursor;
}

static int window_output(Phrase *f, const Proposal *p, int event_kind, ComboModeStep *step,
                         ModeStepSource *source, int may_skip) {
    static const char *const skip[] = {"放弃本次等待", "放弃本次", "放弃", "保持不变", "不执行动作", NULL};
    const char *cursor = f->p;
    Phrase item = *f;
    char delimiter;
    int i;
    if (!next_fragment(&cursor, f->end, &item, &delimiter)) return 0;
    f->p = delimiter ? cursor - 1 : cursor;
    if (may_skip && any(&item, skip)) return item.p == item.end;
    if (!mode_actions(item, p, event_kind, step, source)) return 0;
    for (i = 0; i < step->actions; ++i)
        if (used_delay_action(step->action[i].action)) return 0;
    return 1;
}

static const char *window_stage_close(Phrase f, const Proposal *p) {
    const char *cursor, *original;
    int depth = 0, quoted = 0;
    for (cursor = f.p; cursor < f.end; ++cursor) {
        if (*cursor == '\r' || *cursor == '\n') return NULL;
        if (*cursor == ';') {
            original = p->norm.input + p->norm.original[cursor - p->norm.text];
            if (!strncmp(original, "。", strlen("。"))) return NULL;
        }
        if (*cursor == '"') quoted = !quoted;
        else if (!quoted && *cursor == '(') ++depth;
        else if (!quoted && *cursor == ')') {
            if (!depth) return cursor;
            --depth;
        }
    }
    return NULL;
}

static const char *window_ordered_sentence_end(Phrase f, const Proposal *p) {
    const char *cursor, *close, *end = window_sentence_end(f);
    Phrase group = f;
    int quoted = 0;
    for (cursor = f.p; cursor < end; ++cursor) {
        if (*cursor == '"') quoted = !quoted;
        if (quoted || *cursor != '(') continue;
        group.p = cursor + 1;
        close = window_stage_close(group, p);
        if (close) {
            cursor = close;
            if (close > end) {
                group.p = close + 1;
                end = window_sentence_end(group);
            }
        }
    }
    return end;
}

static int window_stage_group(Phrase *f, const Proposal *p, Phrase *body) {
    const char *close;
    *body = *f;
    take(body, "(");
    close = window_stage_close(*body, p);
    if (!close) return 0;
    f->p = close + 1;
    trim(f);
    body->end = close;
    return 1;
}

static int read_window_stage_actions(Phrase body, const Proposal *p, int event_kind,
                                     WindowStageActions *stage) {
    if (!take(&body, "本步执行") && !take(&body, "执行")) return 0;
    return window_output(&body, p, event_kind, &stage->step, &stage->source, 0) &&
           body.p == body.end;
}

static int read_window_duration(Phrase *f, int *duration_ms) {
    static const char *const within[] = {"以内", "之内", "内", NULL};
    static const char *const units[] = {"毫秒", "秒钟", "秒", "分钟", "MS", "S", NULL};
    Phrase q = *f;
    const char *number;
    if (time_ms(&q, duration_ms, 0) && any(&q, within)) {
        *f = q;
        return 1;
    }
    q = *f;
    take(&q, "-");
    number = q.p;
    while (q.p < q.end && (digit(*q.p) || *q.p == '.')) ++q.p;
    if (q.p == number) return 0;
    trim(&q);
    if (!any(&q, units) || !any(&q, within)) return 0;
    *f = q;
    return -1;
}

static int window_next_event(Phrase *f) {
    static const char *const joins[] = {"接着", "然后", "随后", "再", NULL};
    Phrase q = *f, boundary;
    if (take(&q, ",")) {
        boundary = q;
        if (take(&boundary, "则") || take(&boundary, "就")) return 0;
        any(&q, joins);
    } else if (take(&q, "、") || take(&q, "→") || take(&q, "->")) {
        any(&q, joins);
    } else if (!any(&q, joins)) return 0;
    *f = q;
    return 1;
}

static void order_window_transitions(WindowPrompt *window) {
    int i, j, earlier, later;
    for (i = 1; i < window->events; ++i) window->order[i] = i;
    /* A shared event handler reads the current stage for every row. Run later
     * guards first so a stage just advanced by this dispatch cannot match again. */
    for (i = 1; i < window->events - 1; ++i) {
        for (j = i + 1; j < window->events; ++j) {
            earlier = window->order[i];
            later = window->order[j];
            if (earlier < later && same_wait_event(&window->event[earlier], &window->event[later])) {
                window->order[i] = later;
                window->order[j] = earlier;
                window->repeats = 1;
            }
        }
    }
}

static const char *read_window_events(Phrase *f, const Proposal *p, WindowPrompt *window) {
    static const char *const ordered_words[] = {"依次", "按顺序", NULL};
    Phrase q = *f, body;
    ComboRule *event_part;
    const char *event_issue = "请列出 3～4 个有明确顺序的事件，用按键、KK 脉冲或 ADC 完成。";
    int n = 1, mixed = 0, ordered = any(&q, ordered_words);
    if (window->event[0].event == CE_BOOT)
        return "混合事件窗口的起点须为按键、KK 脉冲或 ADC 完成。";
    do {
        if (n == COMBO_WINDOW_EVENT_LIMIT) return event_issue;
        if (n == 1 && !take(&q, "再")) take(&q, "接着");
        if (ordered) take(&q, "等待");
        window->source[n] = q;
        event_part = &window->event[n];
        if (!wait_event(&q, event_part) || event_part->event == CE_BOOT)
            return ordered ? event_issue : "请明确第二个事件。混合事件窗口使用不同类型的按键、KK 脉冲或 ADC 完成。";
        window->source[n].end = q.p;
        if (same_wait_event(event_part, &window->event[0]))
            return "起点事件也在后续步骤中，重启和推进的优先级需要核对。";
        if (q.p < q.end && *q.p == '(') {
            if (!window_stage_group(&q, p, &body))
                return "中间动作的括号尚未闭合，请核对整句。";
            if (!ordered || n >= COMBO_WINDOW_EVENT_LIMIT - 1)
                return "括号内的执行动作应跟在中间步骤后，末步动作写在“则”后。";
            if (!read_window_stage_actions(body, p, event_part->event, &window->stage[n - 1]))
                return "请用“（执行…）”写清中间动作，多项用“并”连接。";
            window->stage_actions += window->stage[n - 1].step.actions;
        }
        mixed |= event_part->event != window->event[0].event;
        ++n;
    } while (ordered && window_next_event(&q));
    if (ordered && n < 3) return event_issue;
    if (n == 3 && window->stage[1].step.actions)
        return "末步动作请写在“则”后。";
    if (!mixed) return "请用顺序按键规则组描述全部由按键组成的顺序。";
    window->events = n;
    order_window_transitions(window);
    *f = q;
    return NULL;
}

static int read_window_prompt(Phrase q, const Proposal *p, WindowPrompt *window) {
    static const char *const expires[] = {"否则", "超时后", "到期后", NULL};
    Phrase after, body;
    int timed, supported, joined;
    memset(window, 0, sizeof(*window));
    optional_item_number(&q);
    window->source[0] = q;
    if (!wait_event(&q, &window->event[0])) return MODE_UNRELATED;
    window->source[0].end = q.p;
    take(&q, ",");
    take(&q, "若");
    take(&q, "在");
    window->limit = q;
    timed = read_window_duration(&q, &window->duration_ms);
    if (!timed) return MODE_UNRELATED;
    window->limit.end = q.p;
    window->end = window_ordered_sentence_end(q, p);
    if (timed < 0 || (unsigned)window->duration_ms > COMBO_DELAY_MAX_MS) {
        window->issue = "窗口时长须为 1～65535 整毫秒。";
        return MODE_NEEDS_REVIEW;
    }
    take(&q, ",");
    window->issue = read_window_events(&q, p, window);
    if (window->issue) return MODE_NEEDS_REVIEW;
    take(&q, ",");
    if (!take(&q, "则") && !take(&q, "就")) {
        window->issue = "请用“则”明确按顺序完成全部事件时执行的动作。";
        return MODE_NEEDS_REVIEW;
    }
    take(&q, ",");
    body = q;
    supported = window_output(&q, p, window->event[window->events - 1].event, &window->success,
                              &window->success_source, 0);
    after = q;
    wave_next_clause(&after);
    window->expiration = after;
    if (after.p == body.p || !any(&after, expires)) {
        window->issue = "请写明成功动作，接着用“否则”或“超时后”给出到期动作。";
        return MODE_NEEDS_REVIEW;
    }
    take(&after, "超时后");
    window->expiration.end = after.p;
    window->end = window_sentence_end(after);
    take(&after, ",");
    if (!window_output(&after, p, CE_DELAY_DONE, &window->timeout, &window->timeout_source, 1) ||
        !supported) {
        window->issue = "请核对成功和到期动作。多项动作可用“并”连接，超时也可写“放弃”。";
        return MODE_NEEDS_REVIEW;
    }
    q = after;
    joined = take(&q, ",");
    if (!joined && window->events > 2) joined = wave_next_clause(&q);
    if (!joined && q.p < q.end && *q.p == ';' && continuation_after_semicolon(p, q.p + 1, q.end)) {
        take(&q, ";");
        joined = 1;
    }
    if (joined && (unresolved_tail(q) || explicit_guard_intro(q) || sentence_choice(q) ||
        take(&q, "到期优先") || take(&q, "同一轮") || take(&q, "同轮") || take(&q, "边界") ||
        take(&q, "错序") || take(&q, "乱序") || take(&q, "顺序不对") || take(&q, "每步"))) {
        window->end = window_sentence_end(q);
        window->issue = "窗口后还有附加条件或同轮规则，请核对整组要求。";
        return MODE_NEEDS_REVIEW;
    }
    window->end = after.p;
    return MODE_COMPLETE;
}

static unsigned window_action_variables(const ComboModeStep *step) {
    ComboRule rule = {0};
    unsigned used = 0;
    int i;
    for (i = 0; i < step->actions; ++i) {
        rule.action = step->action[i].action;
        rule.arg = step->action[i].arg;
        rule.extra = step->action[i].extra;
        used |= combo_rule_used_vars(&rule);
    }
    return used;
}

static void reserve_window_variables(Proposal *p, const WindowPrompt *window, int count) {
    unsigned used = 0;
    int i, j;
    for (i = 0; i < count; ++i) {
        used |= window_action_variables(&window[i].success) | window_action_variables(&window[i].timeout);
        for (j = 0; j < window[i].events - 2; ++j)
            used |= window_action_variables(&window[i].stage[j].step);
    }
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if ((used & (1u << i)) && !p->draft.var_name[i][0])
            sprintf(p->draft.var_name[i], "V%d", i + 1);
}

static unsigned window_delay_ref(int condition, int arg) {
    unsigned slot;
    return condition == CC_DELAY_STATE &&
        combo_runtime_state_unpack(condition, arg, &slot, NULL, NULL) ? 1u << (slot - 1) : 0;
}

static unsigned window_delay_refs(const ComboSpec *spec) {
    unsigned used = 0;
    const ComboRule *row;
    int i;
    for (i = 0; i < spec->rows; ++i) {
        row = &spec->rule[i];
        used |= window_delay_ref(row->condition, row->condition_arg) |
                window_delay_ref(row->condition2, row->condition_arg2) |
                window_delay_ref(row->condition3, row->condition_arg3);
    }
    return used;
}

static ComboRule *append_window_row(ComboSpec *spec, int event_kind, int event_arg,
                                    int action_kind, int arg, int extra) {
    ComboRule *row = &spec->rule[spec->rows++];
    memset(row, 0, sizeof(*row));
    row->event = event_kind;
    row->event_arg = event_arg;
    row->action = action_kind;
    row->arg = arg;
    row->extra = extra;
    return row;
}

static void append_window_outputs(ComboSpec *spec, const ComboModeStep *step) {
    int i;
    for (i = 0; i < step->actions; ++i)
        append_window_row(spec, CE_CHAIN, 0, step->action[i].action, step->action[i].arg, step->action[i].extra);
}

static const char *expand_window(ComboSpec *spec, const WindowPrompt *window) {
    ComboSpec candidate = *spec;
    ComboPlan plan;
    ComboRule *row;
    const char *error;
    unsigned vars = combo_used_vars(spec);
    int i, j, pos, variable = 0, slot = free_delay_slot(spec, window_delay_refs(spec)), adc_start = 0;
    int last = window->events - 1;
    if (!slot) return "混合事件窗口需要一个未被引用的单次延时槽。";
    if (spec->rows + window->events + 4 + window->success.actions + window->timeout.actions +
        window->stage_actions > COMBO_LIMIT)
        return "混合事件窗口剩余规则位置不足。";
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if (!(vars & (1u << i)) && !spec->var_name[i][0]) { variable = i + 1; break; }
    if (!variable) return "混合事件窗口需要一个未被引用的变量保存开窗状态。";
    for (i = 0; i < spec->rows; ++i) adc_start |= spec->rule[i].action == CA_ADC_START;
    for (i = 0; i <= last; ++i) {
        if (window->event[i].event == CE_ADC_DONE) {
            if (!adc_start) return "等待 ADC 完成前需要已写明的 ADC 启动规则或前置步骤。";
            break;
        }
        if (i > 0 && i < last)
            for (j = 0; j < window->stage[i - 1].step.actions; ++j)
                adc_start |= window->stage[i - 1].step.action[j].action == CA_ADC_START;
    }

    sprintf(candidate.var_name[variable-1], "窗口状态 V%d", variable);
    append_window_row(&candidate, CE_BOOT, 0, CA_VAR_SET, variable, 0);
    append_window_row(&candidate, window->event[0].event, window->event[0].event_arg, CA_VAR_SET, variable, 1);
    append_window_row(&candidate, CE_CHAIN, 0, CA_DELAY_ARM_FULL, slot, window->duration_ms);

    for (pos = 1; pos <= last; ++pos) {
        i = window->order[pos];
        row = append_window_row(&candidate, window->event[i].event, window->event[i].event_arg,
                                CA_VAR_SET, variable, i == last ? 0 : i + 1);
        row->condition = CC_VAR_EQ;
        row->condition_arg = (variable << 16) | i;
        if (i == last) {
            append_window_row(&candidate, CE_CHAIN, 0, CA_DELAY_CANCEL, slot, 0);
            append_window_outputs(&candidate, &window->success);
        } else append_window_outputs(&candidate, &window->stage[i - 1].step);
    }

    row = append_window_row(&candidate, CE_DELAY_DONE, slot, CA_VAR_SET, variable, 0);
    row->condition = window->events == 2 ? CC_VAR_EQ : CC_VAR_GE;
    row->condition_arg = (variable << 16) | 1;
    append_window_outputs(&candidate, &window->timeout);
    error = combo_plan(&candidate, &plan);
    if (error) return error;
    *spec = candidate;
    return NULL;
}

static void append_window_prompt(Proposal *p, const WindowPrompt *window) {
    const Phrase empty = {0};
    Phrase trigger = window->source[0], completion = window->source[window->events - 1];
    int first = p->draft.rows, row = first, i, pos, step;
    const char *issue = expand_window(&p->draft, window);
    if (issue) {
        unknown(p, trigger.p, window->end);
        note(p, issue);
        note(p, "\r\n");
        return;
    }
    if (p->trace) {
        trace_mode_row(p, row++, trigger, empty, window->limit);
        trace_mode_row(p, row++, trigger, empty, window->limit);
        trace_mode_row(p, row++, trigger, empty, window->limit);
        for (pos = 1; pos < window->events; ++pos) {
            step = window->order[pos];
            trace_mode_row(p, row++, window->source[step],
                           step == 1 ? window->limit : window->source[step - 1], window->source[step]);
            if (step == window->events - 1) {
                trace_mode_row(p, row++, completion, empty, completion);
                for (i = 0; i < window->success.actions; ++i)
                    trace_mode_row(p, row++, completion, empty, window->success_source.action[i]);
            } else for (i = 0; i < window->stage[step - 1].step.actions; ++i)
                trace_mode_row(p, row++, window->source[step], empty, window->stage[step - 1].source.action[i]);
        }
        trace_mode_row(p, row++, window->expiration, window->limit, window->expiration);
        for (i = 0; i < window->timeout.actions; ++i)
            trace_mode_row(p, row++, window->expiration, empty, window->timeout_source.action[i]);
    }
    place_source_rows(p, first, trigger.p);
    note(p, "窗口等到首个新节拍再开始累计，时长按实际节拍向上取整。开窗事件可重新计时。");
    if (window->events > 2) note(p, "各步共享总时限。还未轮到的后续事件会被忽略。");
    if (window->repeats) note(p, "重复步骤每次派发只推进一步。每一步都需要单独派发一次事件。");
    if (window->stage_actions)
        note(p, "中间步骤推进后立即执行本步动作。之后仍可能超时，已执行的动作会保留。");
    note(p, "末步事件在到期回调之前派发时可完成窗口。\r\n");
}
