typedef struct {
    ComboRule start, cancel;
    ComboModeStep success, timeout;
    ModeStepSource success_source, timeout_source;
    Phrase trigger, arm, cadence, sample, limit, match, success_end, expiry, timeout_end;
    Phrase cancel_trigger, cancel_action, abort_action;
    Phrase batch;
    const char *end, *issue;
    int session, period_ms, deadline_ms, match_argument, batch_samples, batch_repeat;
} AdcWindowPrompt;

static const char *const adc_window_cancels[] = {"取消本次等待", "取消确认等待", "取消等待", NULL};
static const char *const adc_window_expires[] = {"等待超时后", "等待到期后", NULL};

static const char *adc_window_scope(Phrase q, const Proposal *p)
{
    const char *end = window_sentence_end(q);
    Phrase tail;
    ComboRule rule;
    int phase = 0;
    for (;;) {
        q.p = end;
        if (!wave_next_clause(&q)) break;
        tail = q;
        if (phase < 1 && (adc_session_event_intent(q) || adc_band_intent(q))) phase = 1;
        else if (phase < 2 && any(&tail, adc_window_expires)) phase = 2;
        else if (phase < 3 && event(&tail, &rule, p->external_source)) {
            take(&tail, ",");
            if (!any(&tail, adc_window_cancels)) break;
            phase = 3;
        } else break;
        end = window_sentence_end(q);
    }
    return end;
}

static int adc_window_arm_intent(Phrase *f)
{
    static const char *const unspecified[] = {"开启", "启动", "开始", NULL};
    int id;
    if (!(any(f, adc_session_arms) || any(f, unspecified) || any(f, adc_session_closes)) ||
        !any(f, adc_session_names)) return 0;
    take(f, "第");
    if (decimal(f, &id, NULL)) take(f, "号");
    return 1;
}

static int adc_window_finish(Phrase *f, const Proposal *p, int event_kind,
                             Phrase *closure, ComboModeStep *step, ModeStepSource *source)
{
    static const char *const closes[] = {"结束本次等待", "结束确认等待", "结束等待", "结束", NULL};
    static const char *const connects[] = {"并且", "然后", "并", "再", NULL};
    int i, action_kind;
    take(f, ",");
    *closure = *f;
    if (!any(f, closes)) return 0;
    closure->end = f->p;
    if (!any(f, connects)) return wave_boundary(*f);
    if (!window_output(f, p, event_kind, step, source, 0)) return 0;
    for (i = 0; i < step->actions; ++i) {
        action_kind = step->action[i].action;
        if (action_kind == CA_ADC_BAND_SESSION ||
            (action_kind >= CA_PERIODIC_ARM && action_kind <= CA_PERIODIC_CANCEL)) return 0;
    }
    return 1;
}

static int adc_window_cancel(Phrase *f, const Proposal *p, AdcWindowPrompt *window)
{
    static const char *const aborts[] = {"取消ADC转换", "取消ADC采样", NULL};
    Phrase q = *f, start, action;
    ComboRule rule = {0};
    if (!wave_next_clause(&q)) return 1;
    start = q;
    if (!event(&q, &rule, p->external_source)) return 1;
    start.end = q.p;
    take(&q, ",");
    action = q;
    if (!any(&q, adc_window_cancels)) return 1;
    action.end = q.p;
    window->cancel = rule;
    window->cancel_trigger = start;
    window->cancel_action = action;
    window->end = window_sentence_end(q);
    if (take(&q, "并且") || take(&q, "并")) {
        window->abort_action = q;
        if (!any(&q, aborts)) return 0;
        window->abort_action.end = q.p;
    }
    *f = q;
    return wave_boundary(q);
}

static int adc_window_attached_tail(Phrase *f, const Proposal *p)
{
    Phrase q = *f;
    if (!take(&q, ",")) {
        if (q.p == q.end || *q.p != ';' || !continuation_after_semicolon(p, q.p + 1, q.end)) return 0;
        take(&q, ";");
    }
    if (!unresolved_tail(q) && !explicit_guard_intro(q) && !sentence_choice(q) &&
        !take(&q, "到期优先") && !take(&q, "同一轮") && !take(&q, "边界")) return 0;
    *f = q;
    return 1;
}

static int read_adc_window_prompt(Phrase q, const Proposal *p, AdcWindowPrompt *window)
{
    static const char *const limits[] = {"最长等待", "最多等待", NULL};
    ComboAdcBand band;
    int action_kind, operation, rearm;
    memset(window, 0, sizeof(*window));
    optional_item_number(&q);
    window->trigger = q;
    if (!event(&q, &window->start, p->external_source)) return MODE_UNRELATED;
    window->trigger.end = q.p;
    take(&q, ",");
    window->arm = q;
    rearm = adc_session_action(&q, &action_kind, &window->session, &operation) &&
        operation == COMBO_ADC_BAND_SESSION_ARM;
    if (!rearm) {
        q = window->arm;
        if (!adc_window_arm_intent(&q)) return MODE_UNRELATED;
    }
    window->arm.end = q.p;
    take(&q, ",");
    if (!take(&q, "等待期间")) return MODE_UNRELATED;
    window->end = adc_window_scope(q, p);
    if (!rearm) {
        window->issue = "请写明重新开启 ADC 确认等待的事件及 1～4 号会话。";
        return MODE_NEEDS_REVIEW;
    }
    window->issue = "请明确等待期间的 ADC 采样间隔和最长等待时长，均为 1～65535 整毫秒。";
    take(&q, ",");
    window->cadence = q;
    if (!take(&q, "每隔") || !time_ms(&q, &window->period_ms, 0) ||
        (unsigned)window->period_ms > COMBO_PERIODIC_MAX_MS) return MODE_NEEDS_REVIEW;
    window->sample = q;
    if (!take(&q, "启动ADC采样")) return MODE_NEEDS_REVIEW;
    window->sample.end = window->cadence.end = q.p;
    take(&q, ",");
    window->limit = q;
    if (!any(&q, limits) || !time_ms(&q, &window->deadline_ms, 0) ||
        (unsigned)window->deadline_ms > COMBO_DELAY_MAX_MS) return MODE_NEEDS_REVIEW;
    window->limit.end = q.p;

    {
        Phrase batch = q;
        take(&batch, ",");
        window->batch = batch;
        if (take(&batch, "在该会话内")) {
            window->issue = "会话内批次需写明单次或连续方式，以及每批 1～255 个有效样本。";
            if (!adc_bound_batch_size(&batch, &window->batch_samples, &window->batch_repeat))
                return MODE_NEEDS_REVIEW;
            window->batch.end = batch.p;
            q = batch;
        }
    }
    window->issue = "请写明同号 ADC 确认事件、首次确认策略，以及达到要求时结束等待。";
    if (!wave_next_clause(&q)) return MODE_NEEDS_REVIEW;
    window->match = q;
    if (!adc_band_event(&q, &window->match_argument) ||
        !combo_adc_band_decode_confirm(window->match_argument, &band, NULL) ||
        band.session != (unsigned)window->session) return MODE_NEEDS_REVIEW;
    window->match.end = q.p;
    if (!adc_window_finish(&q, p, CE_ADC_BAND, &window->success_end,
                           &window->success, &window->success_source)) return MODE_NEEDS_REVIEW;

    window->issue = "请写明等待超时后结束等待，以及超时时要执行的动作。";
    if (!wave_next_clause(&q)) return MODE_NEEDS_REVIEW;
    window->expiry = q;
    if (!any(&q, adc_window_expires)) return MODE_NEEDS_REVIEW;
    window->expiry.end = q.p;
    if (!adc_window_finish(&q, p, CE_DELAY_DONE, &window->timeout_end,
                           &window->timeout, &window->timeout_source)) return MODE_NEEDS_REVIEW;
    window->end = q.p;

    window->issue = "取消等待时如需中止正在转换的 ADC，请明确写「并取消ADC采样」。";
    if (!adc_window_cancel(&q, p, window)) return MODE_NEEDS_REVIEW;
    window->end = q.p;
    if (window->cancel_trigger.p && window->start.event == window->cancel.event &&
        window->start.event_arg == window->cancel.event_arg) {
        window->issue = "同一个事件同时重新开启和取消等待，请明确各自的触发方式。";
        return MODE_NEEDS_REVIEW;
    }
    if (adc_window_attached_tail(&q, p)) {
        window->end = window_sentence_end(q);
        window->issue = "ADC 确认等待后还有附加条件或同轮规则，请核对整组要求。";
        return MODE_NEEDS_REVIEW;
    }
    window->issue = NULL;
    return MODE_COMPLETE;
}

static unsigned adc_window_event_refs(const AdcWindowPrompt *window, int event_kind)
{
    unsigned refs = 0;
    if (window->start.event == event_kind) refs |= 1u << (window->start.event_arg - 1);
    if (window->cancel_trigger.p && window->cancel.event == event_kind)
        refs |= 1u << (window->cancel.event_arg - 1);
    return refs;
}

static int free_adc_window_periodic(const ComboSpec *spec, unsigned used)
{
    unsigned delays = 0, phase = 0;
    int i;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->event == CE_PERIODIC_SLOT) used |= 1u << (row->event_arg - 1);
        if (row->action >= CA_PERIODIC_ARM && row->action <= CA_PERIODIC_CANCEL)
            used |= 1u << (row->arg - 1);
        runtime_targets(row->condition, row->condition_arg, &used, &delays, &phase);
        runtime_targets(row->condition2, row->condition_arg2, &used, &delays, &phase);
        runtime_targets(row->condition3, row->condition_arg3, &used, &delays, &phase);
    }
    for (i = 1; (unsigned)i <= COMBO_PERIODIC_SLOTS; ++i)
        if (!(used & (1u << (i - 1)))) return i;
    return 0;
}

static int adc_window_session_taken(const ComboSpec *spec, int session)
{
    int i;
    ComboAdcBand band;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *row = &spec->rule[i];
        if (row->action == CA_ADC_BAND_SESSION && row->arg == session) return 1;
        if (row->event == CE_ADC_BAND && combo_adc_band_decode_confirm(row->event_arg, &band, NULL) &&
            band.session == (unsigned)session) return 1;
    }
    return 0;
}

static const char *expand_adc_window(Proposal *p, const AdcWindowPrompt *window)
{
    ComboSpec *spec = &p->draft;
    ComboPlan plan;
    ComboAdcBand predecessor;
    const char *issue;
    int first = spec->rows, session = window->session, cancel = window->cancel_trigger.p != NULL;
    int period = free_adc_window_periodic(spec, adc_window_event_refs(window, CE_PERIODIC_SLOT));
    int delay = free_delay_slot(spec, window_delay_refs(spec) | adc_window_event_refs(window, CE_DELAY_DONE));
    if (!(p->configured & (1u << 8))) return "请明确等待采样使用的 ADC 完成方式。";
    if (!period || !delay) return "ADC 确认等待需要未被引用的周期任务槽和单次延时槽。";
    if (window->start.event == CE_ADC_BAND &&
        combo_adc_band_decode_confirm(window->start.event_arg, &predecessor, NULL) &&
        predecessor.session == (unsigned)session) return "请为 ADC 确认等待提供独立的开启事件。";
    if (adc_completion_event(window->start.event) && !adc_initial_producer(spec))
        return "请补一条独立的初次 ADC 采样规则，才能触发确认等待。";
    if (adc_window_session_taken(spec, session)) return "ADC 确认等待的会话号已被其他规则引用，请选择不同编号。";
    if (first + 9 + (window->batch_samples != 0) + window->success.actions + window->timeout.actions +
        (cancel ? 3 : 0) + (window->abort_action.p ? 1 : 0) > COMBO_LIMIT)
        return "ADC 确认等待的剩余规则位置不足。";

    append_window_row(spec, window->start.event, window->start.event_arg, CA_ADC_BAND_SESSION,
                      session, COMBO_ADC_BAND_SESSION_ARM);
    if (window->batch_samples)
        append_window_row(spec, CE_CHAIN, 0, CA_ADC_BATCH_START, window->batch_samples,
                          combo_adc_batch_options((unsigned)window->batch_repeat, (unsigned)session));
    append_window_row(spec, CE_CHAIN, 0, CA_PERIODIC_ARM, period, window->period_ms);
    append_window_row(spec, CE_CHAIN, 0, CA_DELAY_ARM_FULL, delay, window->deadline_ms);
    append_window_row(spec, CE_PERIODIC_SLOT, period, CA_ADC_START, 0, 0);

    append_window_row(spec, CE_ADC_BAND, window->match_argument, CA_ADC_BAND_SESSION,
                      session, COMBO_ADC_BAND_SESSION_CLOSE);
    append_window_row(spec, CE_CHAIN, 0, CA_PERIODIC_CANCEL, period, 0);
    append_window_row(spec, CE_CHAIN, 0, CA_DELAY_CANCEL, delay, 0);
    append_window_outputs(spec, &window->success);

    append_window_row(spec, CE_DELAY_DONE, delay, CA_ADC_BAND_SESSION, session, COMBO_ADC_BAND_SESSION_CLOSE);
    append_window_row(spec, CE_CHAIN, 0, CA_PERIODIC_CANCEL, period, 0);
    append_window_outputs(spec, &window->timeout);

    if (cancel) {
        append_window_row(spec, window->cancel.event, window->cancel.event_arg, CA_ADC_BAND_SESSION,
                          session, COMBO_ADC_BAND_SESSION_CLOSE);
        append_window_row(spec, CE_CHAIN, 0, CA_PERIODIC_CANCEL, period, 0);
        append_window_row(spec, CE_CHAIN, 0, CA_DELAY_CANCEL, delay, 0);
        if (window->abort_action.p) append_window_row(spec, CE_CHAIN, 0, CA_ADC_CANCEL, 0, 0);
    }
    issue = combo_plan(spec, &plan);
    if (issue) spec->rows = first;
    return issue;
}

static void append_adc_window_prompt(Proposal *p, const AdcWindowPrompt *window)
{
    const Phrase empty = {0};
    int first = p->draft.rows, row = first, i;
    int opening = 3 + (window->batch_samples != 0);
    const char *issue = expand_adc_window(p, window);
    if (issue) {
        unknown(p, window->trigger.p, window->end);
        note(p, issue);
        note(p, "\r\n");
        return;
    }
    if (p->trace) {
        trace_mode_row(p, row++, window->trigger, empty, window->arm);
        if (window->batch_samples) trace_mode_row(p, row++, window->trigger, empty, window->batch);
        trace_mode_row(p, row++, window->trigger, empty, window->cadence);
        trace_mode_row(p, row++, window->trigger, empty, window->limit);
        trace_mode_row(p, row++, window->cadence, empty, window->sample);
        for (i = 0; i < 3; ++i) trace_mode_row(p, row++, window->match, empty, window->success_end);
        for (i = 0; i < window->success.actions; ++i)
            trace_mode_row(p, row++, window->match, empty, window->success_source.action[i]);
        for (i = 0; i < 2; ++i) trace_mode_row(p, row++, window->expiry, empty, window->timeout_end);
        for (i = 0; i < window->timeout.actions; ++i)
            trace_mode_row(p, row++, window->expiry, empty, window->timeout_source.action[i]);
        if (window->cancel_trigger.p) {
            for (i = 0; i < 3; ++i) trace_mode_row(p, row++, window->cancel_trigger, empty, window->cancel_action);
            if (window->abort_action.p)
                trace_mode_row(p, row++, window->cancel_trigger, empty, window->abort_action);
        }
    }
    place_source_group(p, first, opening, window->trigger.p);
    first += opening;
    place_source_group(p, first++, 1, window->cadence.p);
    i = 3 + window->success.actions;
    place_source_group(p, first, i, window->match.p);
    first += i;
    i = 2 + window->timeout.actions;
    place_source_group(p, first, i, window->expiry.p);
    first += i;
    if (window->cancel_trigger.p)
        place_source_group(p, first, 3 + (window->abort_action.p != NULL), window->cancel_trigger.p);
}
