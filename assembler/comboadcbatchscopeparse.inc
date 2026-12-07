typedef struct {
    Phrase source, event;
    int session, first, count;
} AdcBoundClause;

typedef struct {
    AdcBoundClause clause[COMBO_LIMIT];
    AdcPromptOutput outputs[COMBO_LIMIT];
    int clauses, count;
} AdcBoundResults;

static void adc_bound_pending(Proposal *p, Phrase source, const char *reason)
{
    unknown(p, source.p, source.end);
    note(p, reason);
    note(p, "\r\n");
}

static int adc_bound_completion(Phrase input, Proposal *p, AdcBoundResults *results,
                                const char **end)
{
    static const char *const links[] = {"同时", "并且", "并", "然后", NULL};
    AdcBoundClause clause;
    AdcPromptOutput *output;
    Phrase q = input;
    int session, count = 0;
    take(&q, "当");
    if (!any(&q, adc_session_names)) return 0;
    take(&q, "第");
    if (!decimal(&q, &session, NULL)) return 0;
    take(&q, "号");
    take(&q, "的");
    if (!take(&q, "批次完成")) return 0;
    *end = input.end = window_sentence_end(input);
    q.end = input.end;
    if (retain_attached_structure(p, input.p, input.end)) return 1;
    if (session < 1 || (unsigned)session > COMBO_ADC_BAND_SESSION_LIMIT ||
        (!take(&q, "后") && !take(&q, "时"))) goto pending;
    clause.event = input;
    clause.event.end = q.p;
    take(&q, ",");
    do {
        const char *whole_run;
        if (results->count + count == COMBO_LIMIT) goto pending;
        output = &results->outputs[results->count + count];
        if (!adc_prompt_output(&q, output) || output->statistic == ADC_PROMPT_PEAK) goto pending;
        whole_run = strstr(output->action.p, "本次运行内");
        if (whole_run && whole_run < output->action.end) goto pending;
        ++count;
        if (q.p == q.end) break;
        if (!take(&q, ",") && !any(&q, links)) goto pending;
        if (q.p == q.end) goto pending;
    } while (q.p < q.end);
    clause.source = input;
    clause.session = session;
    clause.first = results->count;
    clause.count = count;
    results->clause[results->clauses++] = clause;
    results->count += count;
    return 1;

pending:
    adc_bound_pending(p, input, "会话批次完成规则需指定 1～4 号会话、批次统计值和输出位置。");
    return 1;
}

/* Bit 0 represents the existing global collector. Session IDs are 1..4. */
static unsigned adc_batch_collector_scopes(const ComboSpec *spec)
{
    unsigned scope, used = 0;
    int i;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *r = &spec->rule[i];
        if (r->action == CA_ADC_BATCH_START &&
            combo_adc_batch_decode_options(r->extra, NULL, &scope)) used |= 1u << scope;
    }
    return used;
}

static unsigned ready_adc_batch_scopes(const ComboSpec *spec)
{
    ComboAdcBand band;
    unsigned armed = 0, watched = 0;
    int i, producer = 0;
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *r = &spec->rule[i];
        if (r->action == CA_ADC_START) producer = 1;
        if (r->action == CA_ADC_BAND_SESSION && r->extra == COMBO_ADC_BAND_SESSION_ARM &&
            r->arg > 0 && (unsigned)r->arg <= COMBO_ADC_BAND_SESSION_LIMIT)
            armed |= 1u << r->arg;
        if (r->event == CE_ADC_BAND && combo_adc_band_decode_confirm(r->event_arg, &band, NULL))
            watched |= 1u << band.session;
    }
    return producer ? armed & watched : 0;
}

static int adc_batch_rearmed_after(const ComboSpec *spec, int row, int after, unsigned session)
{
    int i, leader = row;
    while (leader > 0 && combo_group_member(spec->rule[leader].event)) --leader;
    for (i = row + 1; i < after; ++i) {
        const ComboRule *r = &spec->rule[i];
        if (r->event != CE_CHAIN && (r->event != spec->rule[leader].event ||
            r->event_arg != spec->rule[leader].event_arg)) break;
        if (r->action == CA_ADC_BAND_SESSION && r->arg == (int)session && r->extra == COMBO_ADC_BAND_SESSION_ARM)
            return 1;
    }
    return 0;
}

static void discard_adc_bound_group(Proposal *p, int first, int after, const char *reason)
{
    int tail = p->draft.rows - after, count = after - first;
    Phrase source;
    source.p = p->rule_anchor[first] ? p->rule_anchor[first] : p->norm.text;
    source.end = p->norm.text + strlen(p->norm.text);
    source.names = &p->names;
    source.end = window_sentence_end(source);
    adc_bound_pending(p, source, reason);
    memmove(&p->draft.rule[first], &p->draft.rule[after], (size_t)tail * sizeof(p->draft.rule[0]));
    memmove(&p->rule_anchor[first], &p->rule_anchor[after], (size_t)tail * sizeof(p->rule_anchor[0]));
    p->draft.rows -= count;
    memset(&p->rule_anchor[p->draft.rows], 0, (size_t)count * sizeof(p->rule_anchor[0]));
    if (p->trace) {
        memmove(&p->trace->rule[first], &p->trace->rule[after], (size_t)tail * sizeof(p->trace->rule[0]));
        memset(&p->trace->rule[p->draft.rows], 0, (size_t)count * sizeof(p->trace->rule[0]));
    }
}

static void validate_adc_bound_starts(Proposal *p)
{
    unsigned ready, session;
    int row, first, after;
    const char *anchor, *reason;
    if (!(adc_batch_collector_scopes(&p->draft) & ~1u)) return;
    ready = ready_adc_batch_scopes(&p->draft);
    for (row = 0; row < p->draft.rows; ++row) {
        const ComboRule *r = &p->draft.rule[row];
        if (r->action != CA_ADC_BATCH_START ||
            !combo_adc_batch_decode_options(r->extra, NULL, &session) || !session) continue;
        anchor = p->rule_anchor[row];
        first = row;
        while (first > 0 && ((anchor && p->rule_anchor[first - 1] == anchor) ||
                             combo_group_member(p->draft.rule[first].event))) --first;
        after = combo_group_end(&p->draft, first, NULL);
        while (anchor && after < p->draft.rows && p->rule_anchor[after] == anchor) ++after;
        if (!(ready & (1u << session)))
            reason = "会话批次需提供同号确认条件、开启会话的动作及 ADC 采样触发。";
        else if (adc_batch_rearmed_after(&p->draft, row, after, session))
            reason = "同一组动作应先开启会话，再启动会话内批次。";
        else continue;
        discard_adc_bound_group(p, first, after, reason);
        ready = ready_adc_batch_scopes(&p->draft);
        row = -1;
    }
}

static int max_adc_batch_count(const ComboSpec *spec)
{
    int i, largest = 0;
    for (i = 0; i < spec->rows; ++i)
        if (spec->rule[i].action == CA_ADC_BATCH_START && spec->rule[i].arg > largest)
            largest = spec->rule[i].arg;
    return largest;
}

static void append_adc_bound_results(Proposal *p, const AdcBoundResults *results, int declared_global)
{
    unsigned scopes, used;
    int i, n, row, temporary, largest;
    if (!results->clauses) return;
    scopes = adc_batch_collector_scopes(&p->draft);
    used = combo_used_vars(&p->draft);
    largest = max_adc_batch_count(&p->draft);
    for (i = 0; i < results->clauses; ++i) {
        const AdcBoundClause *clause = &results->clause[i];
        if (declared_global || scopes != (1u << clause->session)) continue;
        for (n = 0; n < clause->count; ++n) {
            const AdcPromptOutput *output = &results->outputs[clause->first + n];
            if (output->destination == ADC_PROMPT_VAR) used |= 1u << (output->target - 1);
        }
    }
    temporary = adc_prompt_free_slot(&p->draft, used);
    for (i = 0; i < results->clauses; ++i) {
        const AdcBoundClause *clause = &results->clause[i];
        const char *error = NULL;
        int required = 0;
        if (declared_global || scopes != (1u << clause->session)) {
            adc_bound_pending(p, clause->source, "会话批次完成规则需要同号批次启动，并且题面只使用该会话的批次收集。");
            continue;
        }
        for (n = 0; n < clause->count; ++n) {
            const AdcPromptOutput *output = &results->outputs[clause->first + n];
            ++required;
            if (output->destination == ADC_PROMPT_VAR) continue;
            ++required;
            if (output->destination == ADC_PROMPT_DAC && output->statistic == COMBO_ADC_BATCH_SUM && largest > 1)
                error = "批次总和可能超出 DAC 的 8 位范围，请写清转换规则。";
            else if (!temporary) error = "会话批次输出需要一个未使用的变量。";
        }
        if (required > COMBO_LIMIT - p->draft.rows) error = "会话批次输出的剩余规则位置不足。";
        if (error) {
            adc_bound_pending(p, clause->source, error);
            continue;
        }
        row = p->draft.rows;
        for (n = 0; n < clause->count; ++n) {
            const AdcPromptOutput *output = &results->outputs[clause->first + n];
            int destination = output->destination;
            int slot = destination == ADC_PROMPT_VAR ? output->target : temporary;
            adc_prompt_emit(p, n ? CE_CHAIN : CE_ADC_BATCH_DONE, CA_ADC_BATCH_STORE, slot, output->statistic,
                            clause->event, output->action);
            if (destination != ADC_PROMPT_VAR)
                adc_prompt_emit(p, CE_CHAIN, destination == ADC_PROMPT_DAC ? CA_VAR_TO_DAC : CA_VAR_SHOW,
                                slot, output->target, clause->event, output->action);
        }
        place_source_rows(p, row, clause->source.p);
    }
}
