static const char *const adc_session_names[] = {"ADC确认会话", "ADC阈值确认", "ADC确认", NULL};
static const char *const adc_session_arms[] = {"重新开启", "重新启动", "重启", NULL};
static const char *const adc_session_closes[] = {"关闭", "结束", "取消", NULL};
static const char *const adc_mean_dac_prefix[] = {"DAC输出", "向DAC输出", NULL};

static int adc_band_mean_source(Phrase *f) {
    Phrase q = *f;
    if (!take(&q, "本次确认样本")) return 0;
    take(&q, "的");
    if (!take(&q, "均值") && !take(&q, "平均值")) return 0;
    *f = q;
    return 1;
}

static int adc_band_mean_action(Phrase *f, int event_kind, int *kind, int *argument) {
    static const char *const dac[] = {"输出到DAC", "送到DAC", "送入DAC", "送DAC", NULL};
    static const char *const variable[] = {"写入", "存入", "赋给", NULL};
    Phrase q = *f;
    int destination = 0;
    if (event_kind != CE_ADC_BAND) return 0;
    if (any(&q, adc_mean_dac_prefix)) {
        if (!adc_band_mean_source(&q)) return 0;
    } else {
        if (!adc_band_mean_source(&q)) return 0;
        if (!any(&q, dac) && (!any(&q, variable) || !named_variable(&q, &destination))) return 0;
    }
    *kind = CA_ADC_BAND_MEAN;
    *argument = destination;
    *f = q;
    return 1;
}

static int adc_band_mean_intent(Phrase f) {
    if (!take(&f, "将")) take(&f, "把");
    any(&f, adc_mean_dac_prefix);
    return adc_band_mean_source(&f);
}

static int adc_session_number(Phrase *f, int *id) {
    Phrase q = *f;
    int n;
    take(&q, "第");
    if (!decimal(&q, &n, NULL) || n < 1 || (unsigned)n > COMBO_ADC_BAND_SESSION_LIMIT) return 0;
    take(&q, "号");
    *id = n;
    *f = q;
    return 1;
}

static int adc_session_action(Phrase *f, int *kind, int *id, int *operation) {
    Phrase q = *f;
    int op;
    if (any(&q, adc_session_arms)) op = COMBO_ADC_BAND_SESSION_ARM;
    else if (any(&q, adc_session_closes)) op = COMBO_ADC_BAND_SESSION_CLOSE;
    else return 0;
    if (!any(&q, adc_session_names) || !adc_session_number(&q, id)) return 0;
    *kind = CA_ADC_BAND_SESSION;
    *operation = op;
    *f = q;
    return 1;
}

static int adc_session_action_intent(Phrase f) {
    static const char *const open[] = {"开启", "启动", "开始", NULL};
    return (any(&f, adc_session_arms) || any(&f, adc_session_closes) || any(&f, open)) &&
        any(&f, adc_session_names);
}

static int adc_session_event_intent(Phrase f) {
    take(&f, "当");
    take(&f, "每次");
    return any(&f, adc_session_names);
}

static int adc_cut(Phrase *f, int *value, int *upper) {
    static const char *const at_least[] = {"大于等于", "不低于", "不小于", "至少", ">=", "≥", NULL};
    static const char *const at_most[] = {"小于等于", "不高于", "不大于", "至多", "<=", "≤", NULL};
    static const char *const above[] = {"大于", "高于", "超过", ">", NULL};
    static const char *const below[] = {"小于", "低于", "不足", "<", NULL};
    Phrase q = *f;
    int n, step = 0, high;
    if (any(&q, at_least)) high = 1;
    else if (any(&q, at_most)) high = 0;
    else if (any(&q, above)) { high = 1; step = 1; }
    else if (any(&q, below)) { high = 0; step = -1; }
    else return 0;
    if (!number(&q, &n) || n < 0 || n > 255 || n + step < 0 || n + step > 255) return 0;
    take(&q, "码");
    *upper = high;
    *value = n + step;
    *f = q;
    return 1;
}

static int adc_band_edges(Phrase *f) {
    static const char *const rise[] = {"上升沿", "上升触发", "向上跨过", "向上越过", "上升", "上穿", NULL};
    static const char *const fall[] = {"下降沿", "下降触发", "向下跨过", "向下越过", "下降", "下穿", NULL};
    static const char *const either[] = {"任一方向跨过", "任一方向越过", "双向跨过", "双向越过", "双向", NULL};
    if (any(f, rise)) return COMBO_ADC_BAND_RISE;
    if (any(f, fall)) return COMBO_ADC_BAND_FALL;
    if (any(f, either)) return COMBO_ADC_BAND_EITHER;
    return 0;
}

static const char *const adc_band_sample[] = {
    "ADC采样值", "ADC采样码", "ADC读数", "ADC采样", "ADC值", "ADC", "采样值", NULL
};

static int adc_confirm_count(Phrase *f, int *count) {
    Phrase q = *f;
    int n;
    if (!take(&q, "连续") || !decimal(&q, &n, NULL) || !take(&q, "次") ||
        n < 1 || n > (int)COMBO_ADC_BAND_SAMPLE_LIMIT) return 0;
    if (!take(&q, "有效采样")) take(&q, "采样");
    *f = q;
    *count = n;
    return 1;
}

static int adc_confirm_startup(Phrase *f) {
    static const char *const silent[] = {
        "首次确认只建立状态", "首次只建立状态", "首次确认不触发", "首次不触发", NULL
    };
    static const char *const both[] = {"首次确认也触发", "首次也触发", NULL};
    if (any(f, silent)) return 0;
    if (any(f, both)) return COMBO_ADC_BAND_EITHER;
    if (take(f, "首个高侧也触发")) return COMBO_ADC_BAND_RISE;
    if (take(f, "首个低侧也触发")) return COMBO_ADC_BAND_FALL;
    return -1;
}

static void adc_confirm_separator(Phrase *f) {
    if (!take(f, ",")) take(f, "、");
}

static int adc_confirm_options(Phrase *f, ComboAdcBand *band, int *have_initial) {
    static const char *const upper[] = {"上穿", "上升", NULL};
    static const char *const lower[] = {"下穿", "下降", NULL};
    static const char *const both[] = {"双向均", "两侧均", NULL};
    static const char *const require[] = {"需要", "要求", "需", "要", NULL};
    Phrase q;
    int direction, count, initial, seen = 0;
    for (;;) {
        q = *f;
        adc_confirm_separator(&q);
        initial = adc_confirm_startup(&q);
        if (initial >= 0) {
            if (*have_initial) return 0;
            band->initial_edges = (unsigned char)initial;
            *have_initial = 1;
        } else {
            if (any(&q, upper)) direction = COMBO_ADC_BAND_RISE;
            else if (any(&q, lower)) direction = COMBO_ADC_BAND_FALL;
            else if (any(&q, both)) direction = COMBO_ADC_BAND_EITHER;
            else break;
            any(&q, require);
            if (!adc_confirm_count(&q, &count)) break;
            if (seen & direction) return 0;
            seen |= direction;
            if (direction & COMBO_ADC_BAND_RISE) band->rise_samples = (unsigned char)count;
            if (direction & COMBO_ADC_BAND_FALL) band->fall_samples = (unsigned char)count;
        }
        *f = q;
    }
    return 1;
}

static int adc_confirm_short(Phrase *f, ComboAdcBand *band, int *low, int *high, int *edges, int *have_initial) {
    static const char *const confirm[] = {"判定为", "确认为", "确认", "判定", NULL};
    Phrase q = *f, with_startup;
    int count, cutoff, upward, initial, edge;
    if (!adc_confirm_count(&q, &count) || !adc_cut(&q, &cutoff, &upward)) return 0;
    adc_confirm_separator(&q);
    with_startup = q;
    initial = adc_confirm_startup(&with_startup);
    if (initial >= 0) {
        q = with_startup;
        adc_confirm_separator(&q);
    }
    take(&q, "才");
    if (!any(&q, confirm)) return 0;
    edge = adc_band_edges(&q);
    if (edge != (upward ? COMBO_ADC_BAND_RISE : COMBO_ADC_BAND_FALL)) return 0;
    *low = upward ? cutoff - 1 : cutoff;
    *high = *low + 1;
    if (upward) band->rise_samples = (unsigned char)count;
    else band->fall_samples = (unsigned char)count;
    if (initial >= 0) {
        band->initial_edges = (unsigned char)initial;
        *have_initial = 1;
    }
    *edges = edge;
    *f = q;
    return 1;
}

static int adc_band_event(Phrase *f, int *argument) {
    static const char *const ranges[] = {"到", "至", "~", "～", "-", ",", "和", "、", NULL};
    static const char *const rise[] = {"上升到", "上升至", "升到", "升至", NULL};
    static const char *const fall[] = {"下降到", "下降至", "降到", "降至", NULL};
    static const char *const hysteresis[] = {"滞回门限", "滞回阈值", "滞回区间", "滞回", NULL};
    Phrase q = *f;
    ComboAdcBand band;
    int low, high, edges, a, b, from_upper, to_upper, brackets, session = 0, have_initial = 0;
    band.rise_samples = band.fall_samples = 1;
    band.initial_edges = 0;
    take(&q, "每次");
    if (any(&q, adc_session_names)) {
        if (!adc_session_number(&q, &session) || !take(&q, "内")) return 0;
        adc_confirm_separator(&q);
    }
    if (!any(&q, adc_band_sample)) return 0;
    if (adc_confirm_short(&q, &band, &low, &high, &edges, &have_initial)) {
        /* The comparison fixes one side of an adjacent single threshold. */
    } else if (take(&q, "从")) {
        if (!adc_cut(&q, &a, &from_upper)) return 0;
        if (any(&q, rise)) edges = COMBO_ADC_BAND_RISE;
        else if (any(&q, fall)) edges = COMBO_ADC_BAND_FALL;
        else return 0;
        if (!adc_cut(&q, &b, &to_upper) || from_upper == to_upper ||
            (from_upper != (edges == COMBO_ADC_BAND_FALL))) return 0;
        low = from_upper ? b : a;
        high = from_upper ? a : b;
    } else if (any(&q, hysteresis)) {
        brackets = take(&q, "(");
        take(&q, "下限");
        if (!number(&q, &low)) return 0;
        take(&q, "码");
        if (any(&q, ranges)) take(&q, "上限");
        else if (!take(&q, "上限")) return 0;
        if (!number(&q, &high)) return 0;
        take(&q, "码");
        if (brackets && take(&q, ")")) brackets = 0;
        if (!adc_confirm_options(&q, &band, &have_initial)) return 0;
        if (brackets && !take(&q, ")")) return 0;
        adc_confirm_separator(&q);
        take(&q, "的");
        edges = adc_band_edges(&q);
    } else {
        edges = adc_band_edges(&q);
        if (!edges) return 0;
        if (!take(&q, "阈值")) take(&q, "门限");
        if (!number(&q, &high) || high < 1) return 0;
        low = high - 1;
        take(&q, "码");
    }
    if (session && !have_initial) return 0;
    if (!edges || (!take(&q, "时") && !take(&q, "后"))) return 0;
    *argument = combo_adc_band_confirm_arg((unsigned)low, (unsigned)high, (unsigned)edges,
                                           band.rise_samples, band.fall_samples, band.initial_edges);
    if (session) *argument = combo_adc_band_session_arg(*argument, (unsigned)session);
    if (!*argument) return 0;
    *f = q;
    return 1;
}

static int adc_band_intent(Phrase f) {
    static const char *const initial[] = {"第一次", "首次", "初次", NULL};
    static const char *const transition[] = {"滞回", "上穿", "下穿", "越过", "跨过", "跨越", NULL};
    int first, endpoint, upper;
    take(&f, "当");
    take(&f, "每次");
    first = any(&f, initial);
    if (!any(&f, adc_band_sample)) return 0;
    if (take(&f, "连续")) return 1;
    first |= any(&f, initial);
    if (first && (take(&f, "达到") || take(&f, "超过"))) return 1;
    if (any(&f, transition)) return 1;
    return take(&f, "从") && adc_cut(&f, &endpoint, &upper);
}
