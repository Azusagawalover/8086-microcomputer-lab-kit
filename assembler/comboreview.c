#include "comboreview.h"
#include "combo.h"
#include "combo_examples.h"
#include "combodisplayforms.h"

static int reads_record(const ComboRule *row) {
    return row->action == CA_SRAM_RECORD_LOAD || row->action == CA_SRAM_RECORD_NEXT;
}

static int mutates_value(const ComboRule *row) {
    int action = row->action;
    return action == CA_VALUE_SET || action == CA_VALUE_ADD ||
           action == CA_VALUE_ADC || action == CA_VALUE_SWITCH ||
           action == CA_SRAM_LOAD_VALUE || action == CA_VAR_EXPORT ||
           (reads_record(row) && !row->extra);
}

static unsigned named_writes_mask(const ComboRule *r) {
    int slot = r->arg;
    switch (r->action) {
    case CA_VAR_SET: case CA_VAR_ADC: case CA_VAR_MAX_ADC: case CA_VAR_ACC_ADC:
    case CA_VAR_STEP_LIMIT: case CA_ADC_BATCH_STORE:
        break;
    case CA_VAR_DIV:
        if (r->extra == 1) return 0;
        break;
    case CA_VAR_ADD:
        if (r->extra == 0) return 0;
        break;
    case CA_VAR_COPY:
        if (r->arg == r->extra) return 0;
        break;
    case CA_DIGIT_INPUT:
        return combo_digit_input_slots(r);
    case CA_SRAM_RECORD_LOAD: case CA_SRAM_RECORD_NEXT:
        slot = r->extra;
        break;
    default:
        return 0;
    }
    return slot ? 1u << (slot - 1) : 0;
}

static int writes_dac(const ComboRule *r) {
    return r->action == CA_DAC_SET || r->action == CA_DAC_ADC ||
           r->action == CA_DAC_STEP || r->action == CA_DAC_NEXT ||
           r->action == CA_VAR_TO_DAC || r->action == CA_DAC_TABLE_STEP ||
           (r->action == CA_DAC_TABLE_STOP && r->arg >= 0);
}

static int phase(int condition) {
    if (condition == CC_TIMER_IDLE) return 0;
    if (condition == CC_RUNNING) return 1;
    if (condition == CC_PAUSED) return 2;
    if (condition == CC_TIMER_DONE) return 3;
    return -1;
}

static int conflicting_guards(int a, int av, int b, int bv) {
    int tmp;
    if (phase(a) >= 0 && phase(b) >= 0) return phase(a) != phase(b);
    if (a > b) {
        tmp = a; a = b; b = tmp;
        tmp = av; av = bv; bv = tmp;
    }
    if ((a == CC_ADC_GE && b == CC_ADC_LT) || (a == CC_VALUE_GE && b == CC_VALUE_LT))
        return av >= bv;
    if (a == CC_TIME_GE && b == CC_TIME_LE) return av > bv;
    if (a == CC_TIME_LEFT_LE && b == CC_TIME_LEFT_GE) return av < bv;
    if (a == CC_SW_MASK && b == CC_SW_CLEAR) return (av & bv) != 0;
    if (a == CC_FLAG_SET && b == CC_FLAG_CLEAR) return 1;
    if (a == CC_VALUE_EQ && b == CC_VALUE_NE) return av == bv;
    if (a == b && (a == CC_VALUE_EQ || a == CC_KEY_IS || a == CC_DAC_WAVE)) return av != bv;
    if (a >= CC_CLOCK_RUNNING && b <= CC_CLOCK_DONE && av == bv) return a != b;
    if (a >= CC_VAR_EQ && b <= CC_VAR_LT && (av >> 16) == (bv >> 16)) {
        av &= 65535;
        bv &= 65535;
        if (a == CC_VAR_EQ) {
            if (b == CC_VAR_EQ) return av != bv;
            if (b == CC_VAR_NE) return av == bv;
            if (b == CC_VAR_GE) return av < bv;
            if (b == CC_VAR_LT) return av >= bv;
        }
        if (a == CC_VAR_GE && b == CC_VAR_LT) return av >= bv;
    }
    return 0;
}

static int contradictory(const ComboRule *r) {
    if (r->logic != CL_AND && r->logic != CL_AND3) return 0;
    if (conflicting_guards(r->condition, r->condition_arg, r->condition2, r->condition_arg2)) return 1;
    if (r->logic != CL_AND3) return 0;
    return conflicting_guards(r->condition, r->condition_arg, r->condition3, r->condition_arg3) ||
           conflicting_guards(r->condition2, r->condition_arg2, r->condition3, r->condition_arg3);
}

static unsigned display_mask(const ComboRule *r) {
    int width;
    switch (r->action) {
    case CA_DISPLAY_TIME: case CA_DISPLAY_ADC: case CA_DISPLAY_VALUE:
    case CA_DISPLAY_TEXT: case CA_DISPLAY_CLEAR: case CA_DISPLAY_SHIFT: return 63;
    case CA_DISPLAY_TIME_AT: width = 4; break;
    case CA_DISPLAY_ADC_HEX_AT: width = 2; break;
    case CA_DISPLAY_ADC_AT: case CA_DISPLAY_VALUE_AT: case CA_DISPLAY_SECONDS_AT:
        width = r->extra; break;
    case CA_VAR_SHOW: return (unsigned)r->extra & COMBO_DISPLAY_DIGIT_MASK;
    case CA_CLOCK_SHOW:
        return (unsigned)r->extra;
    case CA_DISPLAY_WINDOW:
        return ((1u << ((r->extra >> 3) & 7)) - 1u) << (r->extra & 7);
    default: return 0;
    }
    /* combo_plan validates positions and widths. */
    return ((1u << width) - 1u) << (r->arg - 1);
}

static int same_trigger_and_guard(const ComboRule *a, const ComboRule *b,
                                  const ComboRule *guard_a, const ComboRule *guard_b) {
    if (a->event != b->event || guard_a->condition != guard_b->condition ||
        guard_a->logic != guard_b->logic || guard_a->condition_arg != guard_b->condition_arg) return 0;
    if ((a->event == CE_KEY || a->event == CE_PERIOD || a->event == CE_RUN_PERIOD ||
         a->event == CE_SWITCH_CHANGED || a->event == CE_VAR_CHANGED ||
         a->event == CE_CLOCK_DONE || a->event == CE_DELAY_DONE || a->event == CE_PERIODIC_SLOT ||
         combo_gesture_event_kind(a->event)) &&
        a->event_arg != b->event_arg) return 0;
    if (guard_a->logic == CL_SINGLE) return 1;
    if (guard_a->condition2 != guard_b->condition2 || guard_a->condition_arg2 != guard_b->condition_arg2) return 0;
    return guard_a->logic < CL_AND3 || (guard_a->condition3 == guard_b->condition3 &&
                                       guard_a->condition_arg3 == guard_b->condition_arg3);
}

const char *combo_review(const ComboSpec *spec, char *out, size_t cap) {
    ComboPlan plan;
    TaskWriter report;
    int events[CE_COUNT] = {0}, actions[CA_COUNT] = {0};
    int parent[COMBO_LIMIT], branch[COMBO_LIMIT], guard[COMBO_LIMIT];
    int timed_steps[COMBO_LIMIT] = {0}, group_peak[COMBO_LIMIT] = {0};
    int i, j, producer, notes = 0, overlaps = 0, dac_overlaps = 0, dac_timed_steps = 0;
    int value_writes = 0;
    unsigned named_writes = 0, clock_starts = 0, reported_named = 0, reported_clocks = 0, bit;
    const char *error = combo_plan(spec, &plan);
    if (error) return error;
    task_writer_init(&report, out, cap);
    if (!report.ok) return "巡检区容量不足。";
    for (i = 0; i < spec->rows; i++) {
        const ComboRule *row = &spec->rule[i];
        events[row->event]++;
        actions[row->action]++;
        parent[i] = combo_group_member(row->event) ? parent[i - 1] : i;
        branch[i] = row->event == CE_CHAIN ? branch[i - 1] : i;
        guard[i] = spec->rule[branch[i]].event == CE_ELSE_IF ? branch[i] : parent[i];
        named_writes |= named_writes_mask(row);
        value_writes |= mutates_value(row);
        if (row->action == CA_CLOCK_START) clock_starts |= 1u << (row->arg - 2);
    }
    task_write(&report, "组合规则巡检\n\n%d 条规则通过资源和数值范围检查。\n", spec->rows);
    if (plan.tick_ms)
        task_write(&report, "板载基础节拍约 %.3f ms。周期行、运行态周期行%s共享这一路 OUT0。\n",
                   plan.reload / 18.432, plan.clocks ? "和附加计时器" : "");
    for (i = 0; i < CE_COUNT; i++)
        if (events[i]) task_write(&report, "%s  %d 条\n", combo_event_name(i), events[i]);
    task_write(&report, "\n需要核对的规则\n");
    if ((events[CE_ADC_DONE] || events[CE_ADC_TIMEOUT]) && !actions[CA_ADC_START]) {
        task_write(&report, "- 已写 ADC 结束规则。添加启动采样的动作后才会产生完成或超时事件。\n");
        notes++;
    }
    if (events[CE_ADC_BAND]) {
        if (plan.adc_bands.confirmation) {
            task_write(&report, "- ADC 确认只累计同侧连续有效样本。中间带、另一侧或已取消和超时的转换会打断累计。\n");
            task_write(&report, "  各规则可选择首次确认是否触发。未设置确认的阈值规则沿用首次只记录状态。\n");
        } else {
            task_write(&report, "- ADC 首次到达一侧只记录状态。随后从低侧达到高阈值或从高侧达到低阈值时触发。\n");
        }
        if (!actions[CA_ADC_START]) task_write(&report, "  添加启动采样的动作，以便检测 ADC 穿越。\n");
        if (plan.adc_bands.managed)
            task_write(&report, "  确认会话初始关闭，只接收开始会话之后才启动的有效转换。重启会话清除此前的确认进度。\n");
        if (plan.adc_guard)
            task_write(&report, "  已取消或超时的转换需等旧 EOC 到达，程序会丢弃该次转换再允许重新采样。\n");
        notes++;
    }
    if (plan.adc_batch_sessions) {
        task_write(&report, "- 会话批次在开启会话后启动，只收集批次启动后开始的有效转换。结束或重启会话时丢弃未凑满的一批。\n");
        notes++;
    }
    if (plan.adc_bands.mean) {
        task_write(&report, "- 确认均值只累计触发这次上穿或下穿的连续有效样本，取整后在对应动作组使用。\n");
        notes++;
    }
    if ((events[CE_RUN_PERIOD] || actions[CA_TIMER_STEP]) && !actions[CA_TIMER_START]) {
        task_write(&report, "- 已写计时推进。添加启动计时的动作后，运行态的规则才会执行。\n");
        notes++;
    }
    producer = actions[CA_TIMER_STEP] != 0;
    for (i = 0; i < spec->rows; i++)
        if (spec->rule[i].action == CA_TIMER_STOP && spec->rule[i].arg == 1) producer = 1;
    if (events[CE_TIMER_DONE] && !producer) {
        task_write(&report, "- 计时完成需要走到终点，或由“停止计时”动作主动发出。\n");
        notes++;
    }
    if (events[CE_SRAM_DONE] && !actions[CA_SRAM_VERIFY]) {
        task_write(&report, "- SRAM 完成事件来自验证操作，可补一条启动校验规则。\n");
        notes++;
    }
    if (events[CE_VALUE_CHANGED] && !value_writes) {
        task_write(&report, "- 用户变量从 0 开始。添加赋值、累加或 SRAM 读入等动作以触发变化。\n");
        notes++;
    }
    for (i = 0; i < spec->rows; i++) {
        const ComboRule *r = &spec->rule[i];
        const ComboRule *trigger = &spec->rule[parent[i]];
        if (r->event == CE_VAR_CHANGED) {
            bit = 1u << (r->event_arg - 1);
            if (!((named_writes | reported_named) & bit)) {
                task_write(&report, "- 已监听 V%d 变化。请核对哪个动作或手写段会写入该变量。\n", r->event_arg);
                reported_named |= bit;
                notes++;
            }
        } else if (r->event == CE_CLOCK_DONE) {
            bit = 1u << (r->event_arg - 2);
            if (!((clock_starts | reported_clocks) & bit)) {
                task_write(&report, "- 已填写 T%d 到时规则。请核对该计时器的启动动作。\n", r->event_arg);
                reported_clocks |= bit;
                notes++;
            }
        }
        if (contradictory(r)) {
            task_write(&report, r->logic == CL_AND3
                ? "- 第 %d 条的三个条件中有一对互斥，条件成立时的动作无法触发。\n"
                : "- 第 %d 条的两个条件互斥，这行的动作无法触发。\n", i + 1);
            notes++;
        }
        if (trigger->event == CE_VALUE_CHANGED && mutates_value(r)) {
            task_write(&report, "- 第 %d 条由变量变化触发，又会修改变量。核对后续循环的停止条件。\n", i + 1);
            notes++;
        }
        if (trigger->event == CE_VAR_CHANGED &&
            (named_writes_mask(r) & (1u << (trigger->event_arg - 1)))) {
            task_write(&report, "- 第 %d 条在 V%d 变化后又写入 V%d。核对是否需要阻止重复响应。\n",
                       i + 1, trigger->event_arg, trigger->event_arg);
            notes++;
        }
        for (j = i + 1; j < spec->rows; j++) {
            if (parent[i] == parent[j] && branch[i] != branch[j]) continue;
            if ((display_mask(r) & display_mask(&spec->rule[j])) &&
                same_trigger_and_guard(trigger, &spec->rule[parent[j]],
                                       &spec->rule[guard[i]], &spec->rule[guard[j]])) {
                if (overlaps < 8) task_write(&report,
                    "- 第 %d 与第 %d 条同时写入时会覆盖重叠的数码位。\n", i + 1, j + 1);
                overlaps++;
            }
        }
        if (r->action == CA_DAC_TABLE_STEP &&
            (trigger->event == CE_PERIOD || trigger->event == CE_RUN_PERIOD)) {
            int steps = ++timed_steps[branch[i]];
            if (steps > group_peak[parent[i]]) group_peak[parent[i]] = steps;
        }
        if (!writes_dac(r)) continue;
        for (j = i + 1; j < spec->rows; j++) {
            if (parent[i] == parent[j] && branch[i] != branch[j]) continue;
            if (!writes_dac(&spec->rule[j]) ||
                !same_trigger_and_guard(trigger, &spec->rule[parent[j]],
                                        &spec->rule[guard[i]], &spec->rule[guard[j]])) continue;
            if (dac_overlaps < 8) task_write(&report,
                "- 第 %d 与第 %d 条能在相同条件下写 DAC，后写的值会覆盖前值。\n", i + 1, j + 1);
            ++dac_overlaps;
        }
    }
    for (i = 0; i < spec->rows; ++i) dac_timed_steps += group_peak[i];
    if (overlaps > 8) task_write(&report, "- 另有 %d 组同触发条件的显示位重叠。\n", overlaps-8);
    if (dac_overlaps > 8) task_write(&report, "- 另有 %d 组同触发条件的 DAC 写入。\n", dac_overlaps-8);
    if (dac_timed_steps > 1) {
        task_write(&report, "- 有 %d 条周期规则推进同一 DAC 样点表。核对是否会在同一节拍推进多次。\n", dac_timed_steps);
        ++notes;
    }
    if (!notes && !overlaps && !dac_overlaps)
        task_write(&report, "未发现触发源缺失、明显的矛盾条件或同条件下的输出覆盖。\n");
    return report.ok ? NULL : "巡检区容量不足。";
}
