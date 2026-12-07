typedef struct {
    ComboKeySequence sequence;
    Phrase heading, origin, duration, key[COMBO_KEY_SEQUENCE_LIMIT], wrong, success, timeout;
    ModeStepSource success_source, timeout_source;
    const char *end, *issue;
} KeySequencePrompt;

static int sequence_key(Phrase *f, int *key) {
    Phrase q = *f;
    int selected;
    if (!key_event(&q, &selected)) {
        if (!resolved_name(&q, COMBO_NAME_KEY, &selected)) {
            if (q.p == q.end || (selected = key_value(*q.p)) < 0) return 0;
            ++q.p;
            if (q.p < q.end && ((*q.p >= 'A' && *q.p <= 'Z') || digit(*q.p))) return 0;
            trim(&q);
        }
        take(&q, "键");
    }
    *key = selected;
    *f = q;
    return 1;
}

static int sequence_list_join(Phrase *f) {
    static const char *const follow[] = {"然后按下", "再按下", "接着按下", "最后按下",
        "然后按", "再按", "接着按", "最后按", "按下", "按", NULL};
    static const char *const separators[] = {"、", ",", "→", "->", NULL};
    if (any(f, separators)) { any(f, follow); return 1; }
    return any(f, follow);
}

static int sequence_origin(Phrase *f) {
    static const char *const first[] = {"从按下第一键开始计时", "从按下首键开始计时", "从第一键开始计时",
        "从首键开始计时", "从第一个键开始计时", "第一键按下后", "首键按下后",
        "从第一键起", "从首键起", "首键起", NULL};
    return any(f, first);
}

static int sequence_header(Phrase *f, KeySequencePrompt *prompt) {
    static const char *const order[] = {"依次按下", "依次按键", "依次按", "依次输入", "顺序按下", "顺序按", NULL};
    static const char *const per_key[] = {"相邻两键间隔", "相邻按键间隔", "每两键间隔", "每键间隔", NULL};
    ComboKeySequence *sequence = &prompt->sequence;
    Phrase q = *f, from, next, source;
    int duration, selected, anchored, timed, unsupported;
    optional_item_number(&q);
    prompt->heading.p = q.p;
    from = q;
    take(&q, "在");
    source = q;
    anchored = sequence_origin(&q);
    if (anchored) {
        prompt->origin = source;
        prompt->origin.end = q.p;
        mode_separator(&q);
        take(&q, "在");
    }
    unsupported = any(&q, per_key);
    source = q;
    timed = time_ms(&q, &duration, 0) && (take(&q, "以内") || take(&q, "之内") || take(&q, "内"));
    if (timed) {
        prompt->duration = source;
        prompt->duration.end = q.p;
        if ((unsigned)duration <= COMBO_DELAY_MAX_MS) sequence->duration_ms = (unsigned)duration;
    } else if (!unsupported) q = source;
    if (!any(&q, order)) {
        if (!anchored && !unsupported) return 0;
        prompt->issue = "请给出首键起算的总时限，以及依次按下的键。";
        q = from;
        prompt->heading.end = q.p;
        *f = q;
        return 1;
    }
    if (unsupported) prompt->issue = "相邻按键各自计时的要求需要单独核对。";
    else if (!anchored) prompt->issue = "请明确时限由第一键起算。";
    else if (!timed || !sequence->duration_ms) prompt->issue = "首键起算的总时限须为 1～65535 整毫秒。";

    next = q;
    while (sequence_key(&next, &selected)) {
        unsigned index = sequence->key_count;
        if (index < COMBO_KEY_SEQUENCE_LIMIT) {
            sequence->key[index] = (unsigned)selected;
            prompt->key[index] = q;
            prompt->key[index].end = next.p;
            ++sequence->key_count;
        } else if (!prompt->issue) prompt->issue = "请列出 2～8 个有明确顺序的按键。";
        q = next;
        if (!sequence_list_join(&next)) break;
        q = next;
    }
    /* Leave the separator before a policy or an output clause available to the body parser. */
    if (sequence->key_count) q.p = prompt->key[sequence->key_count-1].end;
    prompt->heading.end = q.p;
    if (sequence->key_count < 2u && !prompt->issue)
        prompt->issue = "请列出 2～8 个有明确顺序的按键。";
    *f = q;
    return 1;
}

static int sequence_wrong(Phrase f, int *reset) {
    static const char *const clear[] = {"立即清空进度", "清空进度", "取消本次输入", "取消本次尝试", "清零", "复位", NULL};
    static const char *const ignore[] = {"保持进度", "忽略", "不影响进度", NULL};
    if (!take(&f, "按错") && !take(&f, "错键")) return 0;
    if (any(&f, clear)) *reset = 1;
    else if (any(&f, ignore)) *reset = 0;
    else return -1;
    return f.p == f.end ? 1 : -1;
}

static int sequence_output(Phrase f, const Proposal *p, ComboModeAction *output, unsigned *count,
                           ModeStepSource *source) {
    ComboModeStep step = {0};
    if (!take(&f, "则")) take(&f, "就");
    if (!mode_actions(f, p, CE_KEY_ANY, &step, source)) return 0;
    *count = (unsigned)step.actions;
    memcpy(output, step.action, *count * sizeof output[0]);
    return 1;
}

static int read_key_sequence_prompt(Phrase q, const Proposal *p, KeySequencePrompt *prompt) {
    static const char *const success[] = {"顺序正确后", "匹配成功后", "输入正确后", "成功后", "完成后", NULL};
    static const char *const timeout[] = {"超时后", "超时", "到期后", NULL};
    static const char *const discard[] = {"清空进度", "清零", "复位", "清除进度", "取消本次输入", NULL};
    static const char *const alterations[] = {"相邻两键间隔", "相邻按键间隔", "允许插入", "可以插入", "插入额外按键",
        "中途插入", "允许在序列中", "可以在序列中", "第一键重新计时", "从上电开始计时", "截止时间", NULL};
    ComboKeySequence *sequence = &prompt->sequence;
    Phrase item, body;
    const char *boundary, *consumed;
    int more, result, wrong, direct = 0, joined;
    memset(prompt, 0, sizeof(*prompt));
    sequence->reset_wrong = -1;
    if (!sequence_header(&q, prompt)) return MODE_UNRELATED;
    consumed = q.p;
    if (!wave_boundary(q)) {
        body = q;
        if (any(&body, success) || any(&body, timeout) || take(&body, "按错") || take(&body, "错键")) direct = 1;
        else {
            if (!prompt->issue) prompt->issue = "请用按键顺序及唯一时限描述输入流程。";
            if (mode_item(q, &item, &boundary, &more)) q.p = consumed = boundary;
        }
    }
    for (;;) {
        body = q;
        joined = take(&body, ",") || take(&body, "、");
        if ((!direct && !mode_separator(&q)) || !mode_item(q, &item, &boundary, &more)) break;
        direct = 0;
        body = item;
        result = sequence_wrong(item, &wrong);
        if (result) {
            if (result < 0 || (sequence->reset_wrong >= 0 && sequence->reset_wrong != wrong)) {
                if (!prompt->issue) prompt->issue = "请明确错键忽略或取消本次输入，两种只能选一种。";
            } else {
                sequence->reset_wrong = wrong;
                prompt->wrong = item;
            }
        } else if (any(&body, success)) {
            if (prompt->success.p || !sequence_output(body, p, sequence->success, &sequence->success_count,
                                                      &prompt->success_source)) {
                if (!prompt->issue) prompt->issue = "请写清成功后的动作，多项用“并”连接。";
            }
            prompt->success = item;
        } else if (any(&body, timeout)) {
            result = any(&body, discard) && body.p == body.end;
            if (prompt->timeout.p || (!result && !sequence_output(body, p, sequence->timeout,
                    &sequence->timeout_count, &prompt->timeout_source))) {
                if (!prompt->issue) prompt->issue = "请写清超时动作，或只写“超时清空进度”。";
            }
            prompt->timeout = item;
        } else if (any(&body, alterations)) {
            if (!prompt->issue) prompt->issue = "请核对插入按键与时限要求。当前语法使用首键起算的一次时限。";
        } else if (joined && (unresolved_tail(item) || sentence_choice(item) || explicit_guard_intro(item))) {
            if (!prompt->issue) prompt->issue = "顺序按键带有未解决的备选动作或条件，请核对整组要求。";
        } else break;
        q.p = consumed = boundary;
    }
    if (!prompt->issue && sequence->reset_wrong < 0)
        prompt->issue = "请明确按错时忽略，还是取消本次输入。";
    if (!prompt->issue && !sequence->success_count)
        prompt->issue = "请写清完成全部按键后的动作。";
    prompt->end = consumed;
    return prompt->issue ? MODE_NEEDS_REVIEW : MODE_COMPLETE;
}

static unsigned key_sequence_variables(const ComboKeySequence *sequence) {
    ComboRule row = {0};
    unsigned i, vars = 0;
    for (i = 0; i < sequence->success_count + sequence->timeout_count; ++i) {
        const ComboModeAction *action = i < sequence->success_count ? &sequence->success[i] :
            &sequence->timeout[i - sequence->success_count];
        row.action = action->action;
        row.arg = action->arg;
        row.extra = action->extra;
        vars |= combo_rule_used_vars(&row);
    }
    return vars;
}

static void reserve_key_sequence_variables(Proposal *p, const KeySequencePrompt *prompt, int count) {
    unsigned slots = 0;
    int i;
    for (i = 0; i < count; ++i) slots |= key_sequence_variables(&prompt[i].sequence);
    for (i = 0; i < COMBO_VAR_LIMIT; ++i)
        if ((slots & (1u << i)) && !p->draft.var_name[i][0]) sprintf(p->draft.var_name[i], "V%d", i + 1);
}

static void append_key_sequence_prompt(Proposal *p, const KeySequencePrompt *prompt) {
    const ComboKeySequence *sequence = &prompt->sequence;
    const Phrase empty = {0};
    ComboKeySequenceInfo info;
    unsigned i;
    int first = p->draft.rows, last;
    const char *issue = combo_key_sequence_expand(&p->draft, sequence, &info);
    if (issue) {
        unknown(p, prompt->heading.p, prompt->end);
        note(p, issue);
        note(p, "\r\n");
        return;
    }
    if (p->trace) {
        trace_mode_row(p, info.boot_row, prompt->origin, empty, prompt->heading);
        trace_mode_row(p, info.snapshot_row, prompt->heading, empty, prompt->wrong);
        for (i = 0; i < sequence->key_count; ++i)
            trace_mode_row(p, info.key_row[i], prompt->key[i], empty, prompt->heading);
        trace_mode_row(p, info.key_row[0] + 1, prompt->key[0], empty, prompt->duration);
        last = info.key_row[sequence->key_count - 1u];
        trace_mode_row(p, last + 1, prompt->key[sequence->key_count-1u], empty, prompt->success);
        for (i = 0; i < sequence->success_count; ++i)
            trace_mode_row(p, info.success_row + (int)i, prompt->success, empty, prompt->success_source.action[i]);
        if (info.wrong_row >= 0) {
            trace_mode_row(p, info.wrong_row, prompt->wrong, empty, prompt->wrong);
            trace_mode_row(p, info.wrong_row + 1, prompt->wrong, empty, prompt->wrong);
        }
        trace_mode_row(p, info.timeout_row, prompt->duration, empty,
                       prompt->timeout.p ? prompt->timeout : prompt->duration);
        for (i = 0; i < sequence->timeout_count; ++i)
            trace_mode_row(p, info.timeout_row + 1 + (int)i, prompt->timeout, empty, prompt->timeout_source.action[i]);
    }
    place_source_rows(p, first, prompt->heading.p);
}
