#include "comboadcbatch.h"
#include "comboadctime.h"

enum AdcPromptDestination { ADC_PROMPT_VAR, ADC_PROMPT_DAC, ADC_PROMPT_DISPLAY };
#define ADC_PROMPT_PEAK (-1)

typedef struct {
    Phrase event, action;
    int statistic, destination, target;
} AdcPromptOutput;

typedef struct {
    Phrase definition, continuation;
    int samples, repeat, outputs;
    AdcPromptOutput output[COMBO_LIMIT];
} AdcPrompt;

static int adc_prompt_timeout(Proposal *proposal, Phrase phrase)
{
    Phrase q = phrase;
    int duration;
    if (!take(&q, "ADC") || (!take(&q, "转换超时时间") && !take(&q, "超时时间") &&
        !take(&q, "超时"))) return 0;
    if (!take(&q, "设为")) take(&q, "为");
    take(&q, ":");
    if (!time_ms(&q, &duration, 0) || q.p != q.end) return 0;
    reset_event(proposal, phrase.p);
    if (duration > (int)COMBO_ADC_TIMEOUT_MAX_MS ||
        !assign_setting(proposal, 16, &proposal->draft.adc_timeout_ms, duration,
                        COMBO_SETTING_ADC_TIMEOUT, phrase)) {
        unknown(proposal, phrase.p, phrase.end);
        note(proposal, "ADC 超时需给出一个 1～65535 毫秒内的统一时长。\r\n");
    } else if (proposal->trace) {
        ComboParseTrace *trace = proposal->trace;
        trace_fragment(trace->hardware, &trace->hardware_count, &trace->hardware_omitted,
                       original_span(proposal, phrase.p, phrase.end));
    }
    return 1;
}

static int adc_prompt_batch_head(Phrase *phrase, int *samples, int *repeat)
{
    static const char *const looping[] = {"每凑满", "每收满", "每累计", "每批采集", "每批收集", NULL};
    static const char *const once[] = {"单次采集", "单次收集", "只采集", "只收集", NULL};
    Phrase q = *phrase;
    int count, continuous;
    if (!take(&q, "上电后") && !take(&q, "开机后")) {
        if (!take(&q, "上电")) take(&q, "开机");
    }
    take(&q, "ADC");
    if (any(&q, once)) continuous = 0;
    else {
        take(&q, "连续");
        if (!any(&q, looping)) return 0;
        continuous = 1;
    }
    if (!decimal(&q, &count, NULL) || count < 1 || count > (int)COMBO_ADC_BATCH_MAX) return 0;
    take(&q, "个");
    if (!take(&q, "有效")) return 0;
    take(&q, "ADC");
    if (!take(&q, "采样值") && !take(&q, "样本")) return 0;
    if (!continuous && !take(&q, "后停止采样")) take(&q, "后停止");
    if (!take(&q, "之后")) take(&q, "后");
    *samples = count;
    *repeat = continuous;
    *phrase = q;
    return 1;
}

static int adc_prompt_statistic(Phrase *phrase, int *statistic)
{
    Phrase q = *phrase;
    int item;
    if (!take(&q, "本次运行内的")) take(&q, "本次运行内");
    if (take(&q, "历史最大采样值") || take(&q, "历史最大值")) item = ADC_PROMPT_PEAK;
    else {
        if (!take(&q, "本批")) take(&q, "当前批次");
        if (!take(&q, "向下取整的")) take(&q, "整数");
        if (take(&q, "平均值") || take(&q, "均值")) item = COMBO_ADC_BATCH_MEAN;
        else if (take(&q, "最小值")) item = COMBO_ADC_BATCH_MIN;
        else if (take(&q, "最大值")) item = COMBO_ADC_BATCH_MAXIMUM;
        else if (take(&q, "总和")) item = COMBO_ADC_BATCH_SUM;
        else if (take(&q, "样本数")) item = COMBO_ADC_BATCH_COUNT;
        else return 0;
    }
    *phrase = q;
    *statistic = item;
    return 1;
}

static int adc_prompt_output(Phrase *phrase, AdcPromptOutput *output)
{
    static const char *const dac_links[] = {"输出到", "送入", "送到", "送给", "送", "到", "至", NULL};
    static const char *const var_links[] = {"存入", "写入", "赋给", NULL};
    Phrase q = *phrase, value;
    int first, width, destination, target, statistic;
    if (!take(&q, "把")) take(&q, "将");
    take(&q, "持续");
    take(&q, "输出");
    if (display_slot(&q, &first, &width)) {
        take(&q, "持续");
        if (!take(&q, "显示") || !adc_prompt_statistic(&q, &statistic)) return 0;
        destination = ADC_PROMPT_DISPLAY;
        target = ((1 << width) - 1) << (first - 1);
    } else if (adc_prompt_statistic(&q, &statistic)) {
        value = q;
        if (any(&q, dac_links) && take(&q, "DAC")) {
            destination = ADC_PROMPT_DAC;
            target = 0;
        } else {
            q = value;
            if (any(&q, var_links) && named_variable(&q, &target)) destination = ADC_PROMPT_VAR;
            else {
                q = value;
                if (!take(&q, "显示") || !display_slot(&q, &first, &width)) return 0;
                destination = ADC_PROMPT_DISPLAY;
                target = ((1 << width) - 1) << (first - 1);
            }
        }
    } else return 0;
    if (statistic == ADC_PROMPT_PEAK && destination != ADC_PROMPT_DISPLAY) return 0;
    output->action = *phrase;
    output->action.end = q.p;
    output->statistic = statistic;
    output->destination = destination;
    output->target = target;
    *phrase = q;
    return 1;
}

static int adc_prompt_fragment(Proposal *proposal, AdcPrompt *batch, Phrase phrase, char delimiter)
{
    static const char *const done[] = {"ADC批次完成后", "ADC 批次完成后", "批次完成后", "每批采满后", "批次完成", NULL};
    static const char *const links[] = {"同时", "并且", "并", "然后", NULL};
    Phrase q = phrase, event = batch->continuation;
    AdcPromptOutput output[COMBO_LIMIT];
    int samples, repeat, defined = 0, count = 0;
    memset(&batch->continuation, 0, sizeof batch->continuation);
    if (adc_prompt_timeout(proposal, phrase)) return 1;
    if (adc_prompt_batch_head(&q, &samples, &repeat)) {
        event = phrase;
        event.end = q.p;
        if (batch->samples && (batch->samples != samples || batch->repeat != repeat)) {
            reset_event(proposal, phrase.p);
            unknown(proposal, phrase.p, phrase.end);
            note(proposal, "同一组合只能设置一组 ADC 批次样本数与收集模式。\r\n");
            return 1;
        }
        defined = 1;
    } else if (any(&q, done)) {
        event = phrase;
        event.end = q.p;
    }
    while (q.p < q.end) {
        any(&q, links);
        if (count == COMBO_LIMIT || !adc_prompt_output(&q, &output[count]) ||
            (!event.p && output[count].statistic != ADC_PROMPT_PEAK)) return 0;
        output[count++].event = event;
        if (q.p < q.end) {
            Phrase link = q;
            if (!any(&link, links)) return 0;
        }
    }
    if (!defined && !count && (!event.p || delimiter != ',')) return 0;
    if (retain_attached_structure(proposal, phrase.p, phrase.end)) return 1;
    reset_event(proposal, phrase.p);
    if (count > COMBO_LIMIT - batch->outputs) {
        unknown(proposal, phrase.p, phrase.end);
        note(proposal, "ADC 统计输出动作过多。\r\n");
        return 1;
    }
    if (defined && !batch->samples) {
        batch->definition = event;
        batch->samples = samples;
        batch->repeat = repeat;
    }
    memcpy(&batch->output[batch->outputs], output, (size_t)count * sizeof output[0]);
    batch->outputs += count;
    if (delimiter == ',') batch->continuation = event;
    return 1;
}

static int adc_prompt_free_slot(const ComboSpec *spec, unsigned used)
{
    int index;
    for (index = 0; index < COMBO_VAR_LIMIT; ++index)
        if (!(used & (1u << index)) && !spec->var_name[index][0]) return index + 1;
    return 0;
}

static void adc_prompt_emit(Proposal *proposal, int event, int action, int arg, int extra,
                            Phrase event_source, Phrase action_source)
{
    int index = proposal->draft.rows++;
    ComboRule *rule = &proposal->draft.rule[index];
    memset(rule, 0, sizeof *rule);
    rule->event = event;
    rule->action = action;
    rule->arg = arg;
    rule->extra = extra;
    if (proposal->trace) {
        ComboRuleSource *source = &proposal->trace->rule[index];
        source->event = wave_span(proposal, event_source);
        source->action = wave_span(proposal, action_source);
    }
}

static const char *adc_prompt_validate(const Proposal *proposal, const AdcPrompt *batch,
                                       int *temporary, int *peak)
{
    int index, starts = 0, usable = 0, needs_temp = 0, needs_peak = 0;
    int rows = batch->samples != 0;
    unsigned used = combo_used_vars(&proposal->draft);
    for (index = 0; index < proposal->draft.rows; ++index) {
        const ComboRule *rule = &proposal->draft.rule[index];
        if (rule->action != CA_ADC_START) continue;
        ++starts;
        if (rule->logic == CL_SINGLE && rule->condition == CC_ALWAYS && rule->event != CE_CHAIN) ++usable;
    }
    if (!starts) return "缺少 ADC 采样触发，请注明周期或按键。";
    if (batch->samples && !batch->repeat && starts != usable)
        return "单次批量需要明确的独立采样触发。请核对已有条件或接续动作。";
    for (index = 0; index < batch->outputs; ++index) {
        const AdcPromptOutput *output = &batch->output[index];
        ++rows;
        if (output->event.p && !batch->samples) return "请注明每批收集几个有效 ADC 样本。";
        if (output->destination == ADC_PROMPT_DAC && output->statistic == COMBO_ADC_BATCH_SUM && batch->samples > 1)
            return "DAC 接收 8 位码，请明确大于 255 的总和如何转换。";
        if (output->statistic == ADC_PROMPT_PEAK) needs_peak = 1;
        else if (output->destination == ADC_PROMPT_VAR) used |= 1u << (output->target - 1);
        else { needs_temp = 1; ++rows; }
    }
    if (needs_peak) {
        ++rows;
        *peak = adc_prompt_free_slot(&proposal->draft, used);
        if (!*peak) return "没有空闲变量保存历史最大值。";
        used |= 1u << (*peak - 1);
    }
    if (needs_temp) {
        *temporary = adc_prompt_free_slot(&proposal->draft, used);
        if (!*temporary) return "没有空闲变量存放批次输出值。";
    }
    if (rows > COMBO_LIMIT - proposal->draft.rows) return "ADC 批量统计超出 24 条规则容量。";
    return NULL;
}

static void adc_prompt_pending(Proposal *proposal, const AdcPrompt *batch, const char *error)
{
    int index;
    if (batch->definition.p) unknown(proposal, batch->definition.p, batch->definition.end);
    for (index = 0; index < batch->outputs; ++index) {
        const Phrase source = batch->output[index].action;
        unknown(proposal, source.p, source.end);
    }
    note(proposal, error);
    note(proposal, "\r\n");
}

static void append_adc_prompt(Proposal *proposal, const AdcPrompt *batch)
{
    int index, temporary = 0, peak = 0, peak_tracked = 0;
    const char *error;
    if (!batch->samples && !batch->outputs) return;
    error = adc_prompt_validate(proposal, batch, &temporary, &peak);
    if (error) {
        adc_prompt_pending(proposal, batch, error);
        return;
    }
    if (batch->samples) {
        int before = proposal->draft.rows;
        ComboRule opening;
        if (!batch->repeat)
            for (index = 0; index < proposal->draft.rows; ++index) {
                ComboRule *rule = &proposal->draft.rule[index];
                if (rule->action != CA_ADC_START) continue;
                rule->condition = CC_ADC_BATCH_ACTIVE;
                if (proposal->trace)
                    proposal->trace->rule[index].condition = wave_span(proposal, batch->definition);
            }
        adc_prompt_emit(proposal, CE_BOOT, CA_ADC_BATCH_START, batch->samples, batch->repeat,
                        batch->definition, batch->definition);
        opening = proposal->draft.rule[before];
        memmove(proposal->draft.rule + 1, proposal->draft.rule, (size_t)before * sizeof opening);
        memmove(proposal->rule_anchor + 1, proposal->rule_anchor, (size_t)before * sizeof proposal->rule_anchor[0]);
        proposal->rule_anchor[0] = NULL;
        proposal->draft.rule[0] = opening;
        if (proposal->trace) {
            ComboRuleSource opening_source = proposal->trace->rule[before];
            memmove(proposal->trace->rule + 1, proposal->trace->rule, (size_t)before * sizeof opening_source);
            proposal->trace->rule[0] = opening_source;
        }
    }
    for (index = 0; index < batch->outputs; ++index) {
        const AdcPromptOutput *output = &batch->output[index];
        if (output->statistic == ADC_PROMPT_PEAK) {
            if (!peak_tracked) {
                adc_prompt_emit(proposal, CE_ADC_DONE, CA_VAR_MAX_ADC, peak, 0,
                                output->action, output->action);
                peak_tracked = 1;
            }
            adc_prompt_emit(proposal, output->event.p ? CE_ADC_BATCH_DONE : CE_ADC_DONE,
                            CA_VAR_SHOW, peak, output->target,
                            output->event.p ? output->event : output->action, output->action);
        } else {
            int destination = output->destination, slot = destination == ADC_PROMPT_VAR ? output->target : temporary;
            adc_prompt_emit(proposal, CE_ADC_BATCH_DONE, CA_ADC_BATCH_STORE, slot, output->statistic,
                            output->event, output->action);
            if (destination != ADC_PROMPT_VAR)
                adc_prompt_emit(proposal, CE_CHAIN, destination == ADC_PROMPT_DAC ? CA_VAR_TO_DAC : CA_VAR_SHOW,
                                slot, output->target, output->event, output->action);
        }
    }
}
