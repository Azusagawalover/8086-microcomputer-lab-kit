typedef struct {
    const char *marker[COMBO_BRANCH_LIMIT - 1], *end;
    int count;
} ElseMarkers;

typedef struct {
    ComboRule row[COMBO_LIMIT];
    ComboRuleSource source[COMBO_LIMIT];
    int count;
} ElseRows;

enum BranchChoice { BRANCH_UNSPECIFIED, BRANCH_INDEPENDENT, BRANCH_EXCLUSIVE };

static int branch_guard_intro(Phrase f)
{
    return take(&f, "若") || take(&f, "如果");
}

static void find_else_markers(Phrase fragment, ElseMarkers *markers)
{
    static const char otherwise[] = "否则";
    const char *cursor;
    int quoted = 0, parens = 0;
    for (cursor = fragment.p; cursor < fragment.end; ++cursor) {
        if (*cursor == '"') quoted = !quoted;
        else if (!quoted && *cursor == '(') ++parens;
        else if (!quoted && *cursor == ')' && parens) --parens;
        else if (!quoted && !parens &&
                 fragment.end - cursor >= (int)sizeof otherwise - 1 &&
                 !memcmp(cursor, otherwise, sizeof otherwise - 1)) {
            if (markers->count < COMBO_BRANCH_LIMIT - 1) markers->marker[markers->count] = cursor;
            ++markers->count;
            cursor += sizeof otherwise - 2;
        }
    }
}

static int stop_before_else(const Proposal *proposal, const char **after, const char *end)
{
    const char *punctuation = proposal->norm.input +
        proposal->norm.original[*after - 1 - proposal->norm.text];
    const char *start;
    Phrase next = {*after, end, NULL};
    /* A directly following alternative may begin on the next nonblank line. */
    if (*punctuation != ';' && strncmp(punctuation, "；", strlen("；")) &&
        strncmp(punctuation, "。", strlen("。"))) return 0;
    trim(&next);
    if (take(&next, "\r")) take(&next, "\n");
    else take(&next, "\n");
    start = next.p;
    if (!take(&next, "否则")) return 0;
    *after = start;
    return 1;
}

static int marked_guard(Phrase after)
{
    if (!take(&after, "否则")) return 0;
    take(&after, ",");
    return branch_guard_intro(after);
}

static int has_guarded_marker(const ElseMarkers *markers, const char *end)
{
    int i;
    for (i = 0; i < markers->count && i < COMBO_BRANCH_LIMIT - 1; ++i) {
        Phrase marker = {markers->marker[i], end, NULL};
        if (marked_guard(marker)) return 1;
    }
    return 0;
}

static int next_else_line(const ElseMarkers *markers, const char **cursor, const char *end)
{
    Phrase next = {*cursor, end, NULL}, prefix;
    trim(&next);
    while (take(&next, "\r") || take(&next, "\n")) {}
    prefix = next;
    if (!take(&prefix, "否则") || (!marked_guard(next) && !has_guarded_marker(markers, end))) return 0;
    *cursor = next.p;
    return 1;
}

static ElseMarkers locate_else(const Proposal *proposal, Phrase statement)
{
    ElseMarkers result = {{NULL}, statement.p, 0};
    const char *cursor = statement.p;
    Phrase fragment = statement;
    char delimiter;
    while (next_fragment(&cursor, statement.end, &fragment, &delimiter)) {
        find_else_markers(fragment, &result);
        result.end = fragment.end;
        if (delimiter == ',') continue;
        if (delimiter == ';' && stop_before_else(proposal, &cursor, statement.end)) continue;
        if ((delimiter == '\r' || delimiter == '\n') && next_else_line(&result, &cursor, statement.end))
            continue;
        break;
    }
    return result;
}

static int read_else_arm(const Proposal *p, Phrase arm, const ComboRule *head, int branch_event,
                         ComboSourceSpan event_source, ComboSourceSpan guard_source, ElseRows *rows)
{
    static const char *const links[] = {"并且", "同时", "并", "且", "然后", "随后", "再", "以及", "、", NULL};
    const char *cursor = arm.p, *start;
    int first = rows->count;
    char delimiter;
    Phrase fragment = arm;
    ComboRule row;
    while (next_fragment(&cursor, arm.end, &fragment, &delimiter)) {
        if (fragment.p == fragment.end) continue;
        if (rows->count != first && any(&fragment, links) && fragment.p == fragment.end) return 0;
        while (fragment.p < fragment.end) {
            start = fragment.p;
            row = *head;
            if (!action(&fragment, &row, p) || !same_branch_guard(head, &row)) return 0;
            if (rows->count == COMBO_LIMIT) return 0;
            if (branch_event != head->event || rows->count != first) {
                row.event = rows->count == first ? branch_event : CE_CHAIN;
                row.event_arg = 0;
                if (row.event != CE_ELSE_IF) clear_guard(&row);
            }
            rows->row[rows->count] = row;
            rows->source[rows->count].event = event_source;
            rows->source[rows->count].condition = guard_source;
            rows->source[rows->count].action = original_span(p, start, fragment.p);
            ++rows->count;
            if (fragment.p < fragment.end && (!any(&fragment, links) || fragment.p == fragment.end)) return 0;
        }
    }
    return rows->count > first;
}

static int read_guarded_arm(const Proposal *p, Phrase actions, ComboRule head, int branch_event,
                           ComboSourceSpan trigger, ElseRows *rows)
{
    ComboSourceSpan predicate;
    const char *guard_start = actions.p;
    int grouped;
    if (guard(&actions, &head, &grouped) != GUARD_VALID) return 0;
    predicate = original_span(p, guard_start, actions.p);
    take(&actions, ",");
    if (!take(&actions, "则") && !take(&actions, "就")) take(&actions, "那么");
    return read_else_arm(p, actions, &head, branch_event, trigger, predicate, rows);
}

static int read_else_rows(const Proposal *p, Phrase actions, ElseMarkers markers, ComboRule head,
                          ComboSourceSpan trigger, ElseRows *rows)
{
    ComboSourceSpan alternate, empty = {0, 0};
    Phrase alternative = actions;
    int i;
    if (!markers.count || markers.count >= COMBO_BRANCH_LIMIT) return 0;
    actions.end = markers.marker[0];
    if (!read_guarded_arm(p, actions, head, head.event, trigger, rows)) return 0;
    for (i = 0; i < markers.count; ++i) {
        alternative.p = markers.marker[i];
        alternative.end = i + 1 < markers.count ? markers.marker[i + 1] : markers.end;
        take(&alternative, "否则");
        alternate = original_span(p, markers.marker[i], markers.marker[i] + strlen("否则"));
        take(&alternative, ",");
        if (branch_guard_intro(alternative)) {
            if (!read_guarded_arm(p, alternative, head, CE_ELSE_IF, alternate, rows)) return 0;
        } else {
            if (i + 1 != markers.count) return 0;
            if (!take(&alternative, "则")) take(&alternative, "就");
            clear_guard(&head);
            return read_else_arm(p, alternative, &head, CE_ELSE, alternate, empty, rows);
        }
    }
    return 1;
}

static void append_branch_rows(Proposal *p, const ElseRows *rows, const char *start)
{
    int i;
    if (rows->count > COMBO_LIMIT - p->draft.rows) {
        p->overflow = 1;
        return;
    }
    memcpy(&p->draft.rule[p->draft.rows], rows->row, (size_t)rows->count * sizeof rows->row[0]);
    if (p->trace)
        memcpy(&p->trace->rule[p->draft.rows], rows->source, (size_t)rows->count * sizeof rows->source[0]);
    for (i = 0; i < rows->count; ++i) p->rule_anchor[p->draft.rows + i] = start;
    p->draft.rows += rows->count;
}

static int branch_choice(Phrase *f)
{
    static const char *const independent[] = {"各条件独立判断", "分别判断", "独立判断", NULL};
    static const char *const exclusive[] = {"择一判断", "互斥判断", "按顺序择一", NULL};
    int kind;
    if (any(f, independent)) kind = BRANCH_INDEPENDENT;
    else if (any(f, exclusive)) kind = BRANCH_EXCLUSIVE;
    else return BRANCH_UNSPECIFIED;
    take(f, "以下条件");
    if (!take(f, ":")) take(f, ",");
    while (take(f, "\r") || take(f, "\n")) {}
    return kind;
}

static int branch_next_intro(Phrase *f)
{
    Phrase next;
    trim(f);
    while (take(f, "\r") || take(f, "\n")) {}
    next = *f;
    return branch_guard_intro(next) || take(&next, "否则");
}

static int branch_continuation(const Proposal *p, const char *after, char delimiter)
{
    const char *original;
    if (delimiter == '\n' || delimiter == '\r') return 1;
    if (delimiter != ';') return 0;
    original = p->norm.input + p->norm.original[after - 1 - p->norm.text];
    return *original == ';' || !strncmp(original, "；", strlen("；"));
}

static const char *explicit_branch_end(const Proposal *p, Phrase statement, int choice)
{
    const char *cursor = statement.p, *end = cursor;
    Phrase fragment = statement, next;
    char delimiter;
    while (next_fragment(&cursor, statement.end, &fragment, &delimiter)) {
        end = fragment.end;
        if (delimiter == ',') continue;
        if (choice == BRANCH_EXCLUSIVE && delimiter == ';' && stop_before_else(p, &cursor, statement.end))
            continue;
        next = statement;
        next.p = cursor;
        if (!branch_continuation(p, cursor, delimiter) || !branch_next_intro(&next)) break;
        cursor = next.p;
    }
    return end;
}

static int read_independent_rows(const Proposal *p, Phrase body, ComboRule head,
                                 ComboSourceSpan trigger, ElseRows *rows)
{
    const char *cursor = body.p;
    Phrase fragment = body, next;
    char delimiter;
    int arms = 0;
    while (next_fragment(&cursor, body.end, &fragment, &delimiter)) {
        next = body;
        next.p = cursor;
        if (delimiter && !branch_next_intro(&next)) continue;
        body.end = fragment.end;
        if (!branch_guard_intro(body) || !read_guarded_arm(p, body, head, head.event, trigger, rows)) return 0;
        ++arms;
        body = next;
        cursor = next.p;
    }
    return arms >= 2;
}

static int consume_explicit_branches(Proposal *p, const char *start, Phrase actions, ComboRule header,
                                     ComboSourceSpan trigger, int choice, const char **next, ElseRows *rows)
{
    ElseMarkers markers = {{NULL}, NULL, 0};
    const char *statement_end = actions.end;
    int valid = 0, attached = attached_requirement(p);
    actions.end = explicit_branch_end(p, actions, choice);
    reset_event(p, start);
    *next = actions.end;
    while (*next < statement_end && spaces(**next)) ++*next;
    if (*next < statement_end && separator(**next)) ++*next;
    rows->count = 0;
    if (!attached && choice == BRANCH_INDEPENDENT)
        valid = read_independent_rows(p, actions, header, trigger, rows);
    else if (!attached) {
        markers.end = actions.end;
        find_else_markers(actions, &markers);
        valid = branch_guard_intro(actions) && read_else_rows(p, actions, markers, header, trigger, rows);
    }
    if (valid) append_branch_rows(p, rows, start);
    else {
        unknown(p, start, actions.end);
        if (choice == BRANCH_INDEPENDENT)
            note(p, "分别判断需要至少两条完整的若…则…，各条按题面顺序检查。\r\n");
        else if (markers.count > 1 || has_guarded_marker(&markers, actions.end))
            note(p, "择一判断可写两到四个分支。若…则…在前，否则若按顺序检查，无条件的否则放在最后。\r\n");
        else note(p, "择一判断需要同一个条件的若…则…和否则两部分。\r\n");
    }
    return 1;
}

static int consume_else_prompt(Proposal *p, Phrase statement, const char **next)
{
    const char *start = statement.p;
    ElseMarkers markers;
    ElseRows rows;
    ComboRule header;
    ComboSourceSpan trigger = {0, 0};
    Phrase actions = statement;
    int orphan, attached, choice;
    memset(&header, 0, sizeof header);
    orphan = take(&actions, "否则");
    if (!orphan) {
        if (!event(&actions, &header, p->external_source)) return 0;
        trigger = original_span(p, start, actions.p);
        take(&actions, ",");
        choice = branch_choice(&actions);
        if (choice != BRANCH_UNSPECIFIED)
            return consume_explicit_branches(p, start, actions, header, trigger, choice, next, &rows);
        if (!branch_guard_intro(actions)) return 0;
    }
    markers = locate_else(p, statement);
    if (!markers.count) return 0;
    attached = attached_requirement(p);
    reset_event(p, start);
    *next = markers.end;
    while (*next < statement.end && spaces(**next)) ++*next;
    if (*next < statement.end && separator(**next)) ++*next;
    rows.count = 0;
    if (orphan || attached || !read_else_rows(p, actions, markers, header, trigger, &rows)) {
        unknown(p, start, markers.end);
        if (markers.count > 1 || has_guarded_marker(&markers, statement.end))
            note(p, "请在同一条触发语句中写两到四个完整分支。否则若分别写明条件和动作，无条件的否则只能放在最后。\r\n");
        else note(p, "请在同一条触发语句中给出一个条件，以及成立和否则时各自要做的动作。\r\n");
        return 1;
    }
    append_branch_rows(p, &rows, start);
    return 1;
}
