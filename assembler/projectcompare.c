#include "projectcompare.h"
#include "peer_presets.h"
#include "comboruntimestate.h"
#include "combogestures.h"
#include "comboperiodic.h"
#include "comboarith.h"
#include "combocompare.h"
#include "combodacinput.h"
#include "combo_examples.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIFF_LOOKAHEAD 24

typedef struct {
    char *text;
    size_t cap, used;
    int failed;
} Writer;

typedef struct {
    const char *start;
    const char *end;
    const char *next;
} Line;

typedef struct {
    Line line;
    const char *word, *word_end;
    const char *args, *args_end;
    const char *comment;
} AsmLine;

static void start_writer(Writer *w, char *out, size_t cap) {
    w->text=out; w->cap=cap; w->used=0;
    w->failed=out==NULL || cap==0;
    if (!w->failed) out[0]=0;
}

static void add_n(Writer *w, const char *s, size_t n) {
    if (w->failed) return;
    if (n > w->cap-w->used-1u) { w->failed=1; return; }
    if (n) memcpy(w->text+w->used,s,n);
    w->used+=n;
    w->text[w->used]=0;
}

static void add(Writer *w, const char *s) { add_n(w,s,strlen(s)); }

static void number(Writer *w, unsigned long value) {
    char text[32];
    sprintf(text,"%lu",value);
    add(w,text);
}

static int bounded_length(const char *s, size_t *length) {
    size_t n=0;
    while (n<EDIT_CAP && s[n]) n++;
    if (n==EDIT_CAP) return 0;
    *length=n;
    return 1;
}

static int utf8_valid(const char *text, size_t length) {
    size_t i=0, count, j;
    unsigned char c, next;
    while (i<length) {
        c=(unsigned char)text[i];
        if (c<0x80) { i++; continue; }
        if (c>=0xc2 && c<=0xdf) count=2;
        else if (c>=0xe0 && c<=0xef) count=3;
        else if (c>=0xf0 && c<=0xf4) count=4;
        else return 0;
        if (count>length-i) return 0;
        next=(unsigned char)text[i+1];
        if ((c==0xe0 && next<0xa0) || (c==0xed && next>0x9f) ||
            (c==0xf0 && next<0x90) || (c==0xf4 && next>0x8f)) return 0;
        for (j=1;j<count;j++) if (((unsigned char)text[i+j]&0xc0)!=0x80) return 0;
        i+=count;
    }
    return 1;
}

static int irq_valid(int irq) { return irq==0 || irq==6 || irq==7; }

static const char *valid_project(const Project *p) {
    size_t n;
    int i;
    const char *end;
    if (!p) return "工程数据为空。";
    if (p->preset<0 || p->preset>=PEER_PRESET_LIMIT || p->section<0 || p->section>2 ||
        (p->mask & ~((1u<<M_COUNT)-1u)) || (p->irq & ~3u))
        return "工程中含有无效的选择编号。";
    for(i=0;i<4;i++) if(p->io[i]<0 || p->io[i]>3) return "工程中的IOY编号无效。";
    if (p->ppi!=0x80 && p->ppi!=0x81 && p->ppi!=0x89 && p->ppi!=0x90)
        return "工程中的8255控制字无效。";
    if (!irq_valid(p->wire.pit_irq) || !irq_valid(p->wire.adc_irq) ||
        !irq_valid(p->wire.kk1_irq) || !irq_valid(p->wire.kk2_irq) ||
        p->wire.pit_clock<0 || p->wire.pit_clock>2)
        return "工程中的连线设置无效。";
    for(i=0;i<3;i++) {
        if(!bounded_length(p->code[i],&n)) return "工程中的代码没有在容量内结束。";
        if(!utf8_valid(p->code[i],n)) return "工程代码不是有效的UTF-8文本。";
    }
    if (p->task.active && p->combo.active) return "题目工程和组合工程必须分别保存。";
    if (p->task.active) {
        if (p->task.active != 1 || p->task.variant < 0 || p->task.variant > 2)
            return "工程中的题目配置标记无效。";
        end = (const char *)memchr(p->task.question, 0, TASK_TEXT_CAP);
        if (!end || !utf8_valid(p->task.question, (size_t)(end - p->task.question)))
            return "工程的题目原文超过容量或文本格式无效。";
    }
    if (p->combo.active) {
        if (p->combo.active != 1 || p->combo.rows < 1 || p->combo.rows > COMBO_LIMIT)
            return "组合工程标记或规则行数无效。";
        if (p->combo.dac_sample_count > COMBO_DAC_TABLE_LIMIT)
            return "组合工程的 DAC 样点数量超过容量。";
        end = (const char *)memchr(p->combo.question, 0, COMBO_TEXT_CAP);
        if (!end || !utf8_valid(p->combo.question, (size_t)(end - p->combo.question)))
            return "组合题目原文超过容量或文本格式无效。";
        for (i = 0; i < COMBO_VAR_LIMIT; i++) {
            const char *name = p->combo.var_name[i];
            end = (const char *)memchr(name, 0, COMBO_VAR_NAME_CAP);
            if (!end || !utf8_valid(name, (size_t)(end - name)))
                return "组合变量名称超过容量或文本格式无效。";
        }
    }
    return NULL;
}

static int read_line(const char *s, Line *line) {
    const char *p;
    if (!*s) return 0;
    line->start=s;
    p=s;
    while(*p && *p!='\n' && *p!='\r') p++;
    line->end=p;
    if(*p=='\r') { p++; if(*p=='\n') p++; }
    else if(*p=='\n') p++;
    line->next=p;
    return 1;
}

static int same_line(const Line *a, const Line *b) {
    size_t n=(size_t)(a->end-a->start);
    return n==(size_t)(b->end-b->start) && !memcmp(a->start,b->start,n);
}

static void diff_line(Writer *w, const char *prefix, const Line *line) {
    add(w,prefix);
    add_n(w,line->start,(size_t)(line->end-line->start));
    add(w,"\n");
}

/* Bounded forward synchronization avoids an input-size-squared LCS matrix.
 * Completely different regions are emitted in fixed-size hunks.
 */
static int diff_section(Writer *w, const char *name, const char *a, const char *b) {
    const char *pa=a, *pb=b, *scan;
    Line la[DIFF_LOOKAHEAD+1], lb[DIFF_LOOKAHEAD+1], current_a, current_b;
    unsigned long line_a=1, line_b=1;
    int na,nb,i,j,best_a,best_b,best_score,changes=0,have_a,have_b;
    add(w,"\n"); add(w,name); add(w,"\n");
    while (!w->failed) {
        have_a=read_line(pa,&current_a);
        have_b=read_line(pb,&current_b);
        if (!have_a && !have_b) break;
        if (have_a && have_b && same_line(&current_a,&current_b)) {
            pa=current_a.next; pb=current_b.next; line_a++; line_b++; continue;
        }
        changes++;
        add(w,"@@ A第"); number(w,line_a); add(w,"行 / B第"); number(w,line_b); add(w,"行 @@\n");
        na=0; scan=pa;
        while(na<=DIFF_LOOKAHEAD && read_line(scan,&la[na])) { scan=la[na].next; na++; }
        nb=0; scan=pb;
        while(nb<=DIFF_LOOKAHEAD && read_line(scan,&lb[nb])) { scan=lb[nb].next; nb++; }
        best_a=best_b=-1; best_score=100000;
        for(i=0;i<na;i++) for(j=0;j<nb;j++) {
            if(i+j==0 || i+j>=best_score) continue;
            /* An empty line alone is a weak synchronization point. */
            if(la[i].start==la[i].end) continue;
            if(same_line(&la[i],&lb[j])) { best_a=i; best_b=j; best_score=i+j; }
        }
        if(best_a<0) {
            best_a=na>DIFF_LOOKAHEAD ? DIFF_LOOKAHEAD : na;
            best_b=nb>DIFF_LOOKAHEAD ? DIFF_LOOKAHEAD : nb;
        }
        for(i=0;i<best_a;i++) { diff_line(w,"- ",&la[i]); pa=la[i].next; line_a++; }
        for(i=0;i<best_b;i++) { diff_line(w,"+ ",&lb[i]); pb=lb[i].next; line_b++; }
        if(best_a<na && best_b<nb && same_line(&la[best_a],&lb[best_b])) {
            diff_line(w,"  ",&la[best_a]);
            pa=la[best_a].next; pb=lb[best_b].next; line_a++; line_b++;
        }
    }
    if(!changes) {
        if(strcmp(a,b)) add(w,"内容相同，仅换行形式或末尾换行不同。\n");
        else add(w,"无差异。\n");
    }
    return changes;
}

static const char *preset_name(int preset) {
    const PeerPreset *peer = peer_preset_at(preset);
    if (peer) return peer->title;
    if (preset < 13) return asm_presets[preset].title;
    return preset == 13 ? "自定义部件组合" : "平时实验基础例程";
}

static const char *route_name(int irq) {
    return irq==6 ? "系统MIR6" : irq==7 ? "系统MIR7" : "未接系统中断";
}

static void change_text(Writer *w, const char *name, const char *a, const char *b) {
    add(w,"  "); add(w,name); add(w,"："); add(w,a); add(w," -> "); add(w,b); add(w,"\n");
}

static void irq_text(Writer *w, unsigned irq) {
    if(!irq) add(w,"只保留系统IR4");
    if(irq&1u) add(w,"MIR6");
    if(irq==3u) add(w,"、");
    if(irq&2u) add(w,"MIR7");
}

typedef struct {
    const char *label;
    const char *choices[4];
} RuleDisplay;

/* Array order follows TaskField. Numeric values are shown with their units
 * in the label, even for unresolved drafts.
 */
static const RuleDisplay rule_display[] = {
    {"题型", {NULL}},
    {"起始值", {NULL}},
    {"终点", {NULL}},
    {"更新间隔 ms", {NULL}},
    {"启动或触发键", {NULL}},
    {"暂停继续键", {NULL}},
    {"复位键", {NULL}},
    {"复位显示", {"回初值", "回零", "清屏", NULL}},
    {"到时显示", {"保持终值", "清屏", NULL, NULL}},
    {"运行中启动键", {"忽略", "重新开始", NULL, NULL}},
    {"暂停时余拍", {"丢弃", "保留", NULL, NULL}},
    {"闪烁距终点秒数", {NULL}},
    {"闪烁半周期 ms", {NULL}},
    {"闪烁位掩码", {NULL}},
    {"计时显示单位", {"分秒", "秒", NULL, NULL}},
    {"触发来源", {"板载时钟", "KK1+", "KK2+", "键盘"}},
    {"系统中断", {NULL}},
    {"移动方向", {"左", "右", NULL, NULL}},
    {"每次移动位数", {NULL}},
    {"到边界动作", {"保持", "循环", NULL, NULL}},
    {"数码管内容", {NULL}},
    {"内容位数", {NULL}},
    {"ADC 等待方式", {"软件延时", "PA7 查询", "EOC 中断", NULL}},
    {"ADC 阈值", {NULL}},
    {"ADC 阈值动作", {"低于阈值消隐", "达到阈值消隐", "上限钳位", NULL}},
    {"DAC 波形", {"锯齿", "方波", "三角", "阶梯"}},
    {"DAC 切换键", {NULL}},
    {"SRAM 起始偏移", {NULL}},
    {"SRAM 字数", {NULL}},
    {"SRAM 写入模式", {"递增", "交替 55AA/AA55", "全 FFFF", NULL}},
    {"8255 片选", {NULL}},
    {"8254 片选", {NULL}},
    {"ADC 片选", {NULL}},
    {"DAC 片选", {NULL}},
    {"计时同时输出 DAC", {"关", "开", NULL, NULL}}
};
typedef char RuleDisplayCountMustMatch[(sizeof(rule_display) / sizeof(rule_display[0]) == R_COUNT) ? 1 : -1];

static const char *task_family(const TaskMeta *t, int is_combo) {
    static const char *families[] = {
        "正计时", "倒计时", "开关跟随 LED", "流水灯", "数码管显示与滚动",
        "ADC 采样到 LED", "ADC 采样数码管显示", "DAC 波形", "SRAM 写入回读"
    };
    int kind;
    if (!t->active) return is_combo ? "组合工程" : "普通工程";
    kind = t->spec.v[R_KIND];
    return kind >= 0 && (size_t)kind < sizeof(families) / sizeof(families[0]) ? families[kind] : "待确认";
}

static const char *rule_value(const TaskMeta *task, int field, char *formatted) {
    int v = task->spec.v[field];
    if (v >= 0 && v < 4 && rule_display[field].choices[v])
        return rule_display[field].choices[v];
    switch (field) {
    case R_START_KEY:
    case R_PAUSE_KEY:
    case R_RESET_KEY:
    case R_WAVE_KEY:
        if (v == -1) return field == R_START_KEY ? "自动或任意键" : "关闭";
        if (v >= 0 && v <= 15) {
            sprintf(formatted, "%X 键", (unsigned)v);
            return formatted;
        }
        break;
    case R_FLASH_AT:
    case R_THRESHOLD:
        if (v == -1) return "关闭";
        break;
    case R_IRQ:
        if (v == 6 || v == 7) return route_name(v);
        break;
    case R_PPI:
    case R_PIT:
    case R_ADC:
    case R_DAC:
        if (v >= 0 && v <= 3) {
            sprintf(formatted, "IOY%d", v);
            return formatted;
        }
        break;
    case R_MEM_ADDR:
        if (v >= 0 && v <= 0xffff) {
            sprintf(formatted, "%04XH", (unsigned)v);
            return formatted;
        }
        break;
    case R_DIGITS:
        if (v >= 0 && task->spec.v[R_DIGIT_LEN] >= 1 && task->spec.v[R_DIGIT_LEN] <= 6) {
            sprintf(formatted, "%0*d", task->spec.v[R_DIGIT_LEN], v);
            return formatted;
        }
        break;
    }
    sprintf(formatted, "%d", v);
    return formatted;
}

static void compare_tasks(Writer *w, const Project *old, const Project *newer) {
    static const char *variants[] = {"整题或手填", "A 卷", "B 卷"};
    const TaskMeta *a = &old->task, *b = &newer->task;
    char old_number[32], new_number[32];
    const char *old_value, *new_value;
    int i, changes = 0;
    if (!a->active && !b->active) return;
    add(w, "\n题目规则差异\n");
    if (a->active != b->active || a->spec.v[R_KIND] != b->spec.v[R_KIND]) {
        change_text(w, "题型", task_family(a, old->combo.active), task_family(b, newer->combo.active));
        changes++;
    }
    if (a->active != b->active || a->variant != b->variant) {
        change_text(w, "题目版本", a->active ? variants[a->variant] : "无题目",
                    b->active ? variants[b->variant] : "无题目");
        changes++;
    }
    if (a->active && b->active) {
        for (i = 1; i < R_COUNT; i++) {
            if (a->spec.v[i] == b->spec.v[i]) continue;
            old_value = rule_value(a, i, old_number);
            new_value = rule_value(b, i, new_number);
            change_text(w, rule_display[i].label, old_value, new_value);
            changes++;
        }
    }
    if (!changes) add(w, "  题型、版本和规则相同。\n");
    old_value = a->active ? a->question : "";
    new_value = b->active ? b->question : "";
    if (strcmp(old_value, new_value)) diff_section(w, "题目原文", old_value, new_value);
}

static const char *combo_name(const char *const names[], size_t count, int value) {
    return value >= 0 && (size_t)value < count ? names[value] : NULL;
}

static void signed_number(Writer *w, int value) {
    char text[32];
    sprintf(text, "%d", value);
    add(w, text);
}

static void combo_slot(Writer *w, const char *name, int id, int value) {
    if (name) add(w, name);
    else { add(w, "编号 "); signed_number(w, id); }
    add(w, "（"); signed_number(w, value); add(w, "）");
}

static void combo_named_slot(Writer *w, const ComboSpec *spec, int slot) {
    add(w, "V"); signed_number(w, slot);
    if (slot > 0 && slot <= COMBO_VAR_LIMIT && spec->var_name[slot - 1][0]) {
        add(w, "「"); add(w, spec->var_name[slot - 1]); add(w, "」");
    }
}

static void combo_operand(Writer *w, const ComboSpec *spec, unsigned operand) {
    if (operand == COMBO_OPERAND_ADC) add(w, "ADC");
    else combo_named_slot(w, spec, (int)operand);
}

static void combo_clock_slot(Writer *w, int slot) {
    add(w, "T"); signed_number(w, slot);
}

static void combo_digit_mask(Writer *w, int mask) {
    int i, first = 1;
    if (mask < 1 || mask > 63) {
        add(w, "位掩码 "); signed_number(w, mask);
        return;
    }
    for (i = 0; i < 6; i++) {
        if (!(mask & (1 << i))) continue;
        if (!first) add(w, "、");
        add(w, "X"); signed_number(w, i + 1);
        first = 0;
    }
}

static void combo_guard(Writer *w, const ComboSpec *spec, int condition, int argument) {
    static const char *conditions[] = {
        "总是", "计时运行中", "计时暂停", "ADC ≥", "ADC <", "时间 ≥", "时间 ≤",
        "变量 ≥", "变量 <", "标志置位", "标志清零", "开关掩码", "SRAM 正常", "SRAM 失败",
        "ADC 有效", "ADC 忙", "ADC 已超时", "计时待机", "计时到时", "开关全部为低",
        "最近按键", "灯位全亮", "变量等于", "变量不等于", "显示冻结", "SRAM 忙", "DAC 当前波形"
    };
    static const char *relations[] = {" = ", " ≠ ", " ≥ ", " < "};
    static const char *clock_states[] = {" 运行中", " 已暂停", " 已到时"};
    ComboComparison comparison;
    char state[COMBO_RUNTIME_STATE_TEXT_CAP];
    if (combo_runtime_state_format(state, condition, argument)) {
        add(w, state);
    } else if (condition == CC_COMPARE_OPERANDS && combo_compare_unpack(argument, &comparison)) {
        combo_operand(w, spec, comparison.left);
        add(w, " ");
        add(w, combo_compare_symbol(comparison.operation));
        add(w, " ");
        combo_operand(w, spec, comparison.right);
    } else if (condition >= CC_VAR_EQ && condition <= CC_VAR_LT) {
        combo_named_slot(w, spec, (int)((unsigned)argument >> 16));
        add(w, relations[condition - CC_VAR_EQ]);
        signed_number(w, argument & 65535);
    } else if (condition >= CC_CLOCK_RUNNING && condition <= CC_CLOCK_DONE) {
        combo_clock_slot(w, argument);
        add(w, clock_states[condition - CC_CLOCK_RUNNING]);
    } else if (condition == CC_TIME_LEFT_LE || condition == CC_TIME_LEFT_GE) {
        add(w, condition == CC_TIME_LEFT_LE ? "距终点不超过 " : "距终点至少 ");
        signed_number(w, argument); add(w, " 秒");
    } else {
        combo_slot(w, combo_name(conditions, sizeof(conditions) / sizeof(conditions[0]), condition),
                   condition, argument);
    }
}

static void combo_action_row(Writer *w, const ComboSpec *spec, const ComboRule *r) {
    static const char *actions[] = {
        "开始计时", "暂停或继续", "复位计时", "推进一秒", "启动 ADC",
        "显示时间", "显示 ADC", "显示变量", "显示数字", "清屏", "冻结显示", "闪烁显示",
        "设置 LED", "LED 显示 ADC", "LED 移位", "开关直连 LED", "更新 DAC 波形",
        "ADC 送 DAC", "DAC 输出数值", "校验 SRAM", "ADC 写入 SRAM",
        "设置变量", "增减变量", "设置标志", "切换标志",
        "停止计时", "取消采样", "分区显示分秒", "分区显示 ADC", "分区显示变量",
        "移位显示", "LED 移位补零", "修改灯位", "选择 DAC 波形", "推进当前波形",
        "SRAM 读取到变量", "变量写入 SRAM", "ADC 保存到变量", "开关保存到变量",
        "分区显示秒数", "分区显示 ADC 十六进制", "调用手写子程序"
    };
    static const char *blink_ops[] = {"显示 ", "熄灭 ", "切换亮灭 "};
    static const char *freeze_ops[] = {"恢复更新 ", "冻结 ", "切换冻结 "};
    static const char *var_ops[] = {"赋值 ", "增减 ", "ADC 写入 ", "ADC 最大值写入 ", "复制到 ", "显示 "};
    static const char *clock_ops[] = {"启动 ", "暂停或继续 ", "复位 ", "显示 "};
    static const char *const dac_pause_ops[] = {"暂停 DAC 样点表", "续播 DAC 样点表", "切换 DAC 样点表暂停状态"};
    ComboArithmetic arithmetic;

    if (r->action == CA_VAR_ARITHMETIC && combo_arith_unpack(r->extra, &arithmetic)) {
        combo_named_slot(w, spec, r->arg);
        add(w, " = ");
        combo_operand(w, spec, arithmetic.left);
        add(w, " ");
        add(w, combo_arith_symbol(arithmetic.operation));
        add(w, " ");
        combo_operand(w, spec, arithmetic.right);
    } else if ((r->action == CA_ZONE_BLINK || r->action == CA_ZONE_FREEZE) && r->extra >= 0 && r->extra <= 2) {
        add(w, r->action == CA_ZONE_BLINK ? blink_ops[r->extra] : freeze_ops[r->extra]);
        combo_digit_mask(w, r->arg);
    } else if (r->action >= CA_VAR_SET && r->action <= CA_VAR_SHOW) {
        add(w, var_ops[r->action - CA_VAR_SET]); combo_named_slot(w, spec, r->arg);
        if (r->action == CA_VAR_SET || r->action == CA_VAR_ADD) {
            add(w, r->action == CA_VAR_SET ? " 为 " : " 加 ");
            signed_number(w, r->extra);
        } else if (r->action == CA_VAR_COPY) {
            add(w, "，来源 ");
            combo_named_slot(w, spec, r->extra);
        } else if (r->action == CA_VAR_SHOW) {
            add(w, " 到 "); combo_digit_mask(w, r->extra);
        }
    } else if (r->action >= CA_CLOCK_START && r->action <= CA_CLOCK_SHOW) {
        add(w, clock_ops[r->action - CA_CLOCK_START]); combo_clock_slot(w, r->arg);
        if (r->action == CA_CLOCK_SHOW) {
            add(w, " 秒数到 "); combo_digit_mask(w, r->extra);
        }
    } else if (r->action >= CA_VAR_ACC_ADC && r->action <= CA_VAR_TO_DAC) {
        static const char *const operations[] = {
            "将有效采样累加到 ", "整数除法 ", "将值送入通用值 ", "DAC 输出 "
        };
        add(w, operations[r->action - CA_VAR_ACC_ADC]);
        combo_named_slot(w, spec, r->arg);
        if (r->action == CA_VAR_DIV) {
            add(w, " ÷ ");
            signed_number(w, r->extra);
        }
    } else if (r->action == CA_DAC_TABLE_START || r->action == CA_DAC_TABLE_START_REVERSE ||
               r->action == CA_DAC_TABLE_STOP) {
        const int is_start = r->action != CA_DAC_TABLE_STOP;
        const int stop_value = is_start ? r->extra : r->arg;
        if (is_start) {
            add(w, r->action == CA_DAC_TABLE_START_REVERSE ? "倒放 DAC 样点表 " : "播放 DAC 样点表 ");
            signed_number(w, r->arg); add(w, " 轮，结束时");
        } else add(w, "停止 DAC 样点表，");
        if (stop_value == -1) add(w, "保持末值");
        else {
            add(w, "输出 ");
            signed_number(w, stop_value);
        }
    } else if (r->action == CA_DAC_TABLE_STEP) {
        add(w, "推进一个 DAC 样点");
    } else if (r->action == CA_DELAY_ARM || r->action == CA_DELAY_CANCEL || r->action == CA_DELAY_ARM_FULL) {
        add(w, r->action == CA_DELAY_CANCEL ? "取消延时槽 " : "启动延时槽 ");
        signed_number(w, r->arg);
        if (r->action != CA_DELAY_CANCEL) {
            add(w, r->action == CA_DELAY_ARM_FULL ? "，至少等待 " : "，等待 ");
            signed_number(w, r->extra); add(w, " ms");
        }
    } else if (r->action == CA_PERIODIC_ARM || r->action == CA_PERIODIC_PAUSE || r->action == CA_PERIODIC_CANCEL) {
        static const char *const operations[] = {"暂停", "继续", "切换"};
        if (r->action == CA_PERIODIC_ARM) add(w, "启动或重启");
        else if (r->action == CA_PERIODIC_CANCEL) add(w, "取消");
        else if (r->extra >= COMBO_PERIODIC_PAUSE && r->extra <= COMBO_PERIODIC_TOGGLE)
            add(w, operations[r->extra]);
        else { add(w, "周期任务操作 "); signed_number(w, r->extra); add(w, "，"); }
        add(w, "周期任务 "); signed_number(w, r->arg);
        if (r->action == CA_PERIODIC_PAUSE && r->extra == COMBO_PERIODIC_TOGGLE)
            add(w, " 的暂停状态");
        if (r->action == CA_PERIODIC_ARM) {
            add(w, "，间隔 ");
            if (r->extra < 0 && r->extra >= -COMBO_VAR_LIMIT) {
                combo_named_slot(w, spec, -r->extra);
                add(w, " 启动时取值（ms，0 停止）");
            } else { signed_number(w, r->extra); add(w, " ms"); }
        }
    } else if (r->action == CA_DAC_TABLE_PAUSE) {
        if (r->arg >= 0 && r->arg <= 2) add(w, dac_pause_ops[r->arg]);
        else combo_slot(w, "DAC 样点表暂停控制", r->action, r->arg);
        if (r->extra) {
            add(w, " / 附加值 "); signed_number(w, r->extra);
        }
    } else {
        combo_slot(w, combo_name(actions, sizeof(actions) / sizeof(actions[0]), r->action),
                   r->action, r->arg);
        add(w, " / 附加值 "); signed_number(w, r->extra);
    }
}

static int combo_has_third(int logic) {
    return logic >= CL_AND3 && logic <= CL_GROUP_OR_C;
}

static void combo_guards(Writer *w, const ComboSpec *spec, const ComboRule *r) {
    const char *left = NULL, *right = NULL;
    int left_group = r->logic == CL_GROUP_AND_C || r->logic == CL_GROUP_OR_C;
    int right_group = r->logic == CL_A_AND_GROUP || r->logic == CL_A_OR_GROUP;
    switch (r->logic) {
    case CL_AND: left = " 且 "; break;
    case CL_OR: left = " 或 "; break;
    case CL_AND3: left = right = " 且 "; break;
    case CL_OR3: left = right = " 或 "; break;
    case CL_A_AND_GROUP: case CL_GROUP_OR_C: left = " 且 "; right = " 或 "; break;
    case CL_A_OR_GROUP: case CL_GROUP_AND_C: left = " 或 "; right = " 且 "; break;
    }
    if (r->logic != CL_SINGLE) add(w, "[");
    if (left_group) add(w, "(");
    combo_guard(w, spec, r->condition, r->condition_arg);
    if (r->logic == CL_SINGLE) return;
    if (left) add(w, left);
    else { add(w, " 逻辑编号 "); signed_number(w, r->logic); add(w, " "); }
    if (right_group) add(w, "(");
    combo_guard(w, spec, r->condition2, r->condition_arg2);
    if (left_group) add(w, ")");
    if (right) {
        add(w, right);
        combo_guard(w, spec, r->condition3, r->condition_arg3);
    }
    if (right_group) add(w, ")");
    add(w, "]");
}

static void combo_key_gesture(Writer *w, int event, int argument) {
    static const char *const names[] = {"短按", "长按", "长按连发"};
    unsigned offset = (unsigned)(event - CE_KEY_SHORT), key, hold, gap;
    char label[40];
    if (!combo_gesture_unpack(1u << offset, argument, &key, &hold, &gap)) {
        add(w, "键盘手势参数无效");
        return;
    }
    sprintf(label, "%X 键%s，阈值 ", key, names[offset]);
    add(w, label);
    number(w, hold);
    add(w, " ms");
    if (gap) {
        add(w, "，连发间隔 ");
        number(w, gap);
        add(w, " ms");
    }
}

static void combo_row(Writer *w, const char *prefix, const ComboSpec *spec, const ComboRule *r) {
    static const char *events[] = {
        "启动", "按键", "定时", "KK1+", "KK2+", "ADC 完成", "计时结束", "SRAM 完成",
        "运行态定时", "开关变化", "ADC 超时", "变量变化", "任意键"
    };
    add(w, prefix);
    if (r->event == CE_KEY && r->event_arg >= 0 && r->event_arg <= 15) {
        char key[24];
        sprintf(key, "按 %X 键", (unsigned)r->event_arg);
        add(w, key);
    } else if (r->event >= CE_KEY_SHORT && r->event <= CE_KEY_REPEAT) {
        combo_key_gesture(w, r->event, r->event_arg);
    } else if (r->event == CE_PERIOD || r->event == CE_RUN_PERIOD) {
        add(w, r->event == CE_RUN_PERIOD ? "运行中每 " : "每 ");
        signed_number(w, r->event_arg); add(w, " ms");
    } else if (r->event == CE_VAR_CHANGED) {
        combo_named_slot(w, spec, r->event_arg); add(w, " 变化");
    } else if (r->event == CE_CLOCK_DONE) {
        combo_clock_slot(w, r->event_arg); add(w, " 到时");
    } else if (r->event == CE_DAC_TABLE_DONE) {
        add(w, "DAC 样点表播完");
    } else if (r->event == CE_DELAY_DONE) {
        add(w, "延时槽 "); signed_number(w, r->event_arg); add(w, " 到时");
    } else if (r->event == CE_PERIODIC_SLOT) {
        add(w, "周期任务 "); signed_number(w, r->event_arg); add(w, " 到期");
    } else if (r->event == CE_CHAIN || r->event == CE_ELSE) {
        add(w, r->event == CE_ELSE ? "否则执行 / " : "接续上一动作 / ");
        combo_action_row(w, spec, r);
        add(w, "\n");
        return;
    } else if (r->event == CE_ELSE_IF) {
        add(w, "否则若");
    } else {
        combo_slot(w, combo_name(events, sizeof(events) / sizeof(events[0]), r->event),
                   r->event, r->event_arg);
    }
    add(w, " / ");
    combo_guards(w, spec, r);
    add(w, " / ");
    combo_action_row(w, spec, r);
    add(w, "\n");
}

static int same_combo_row(const ComboRule *a, const ComboRule *b) {
    int ignore_extra = a->action == CA_VAR_ADC || a->action == CA_VAR_MAX_ADC ||
                       (a->action >= CA_CLOCK_START && a->action <= CA_CLOCK_RESET) ||
                       a->action == CA_VAR_ACC_ADC || a->action == CA_VAR_EXPORT ||
                       a->action == CA_VAR_TO_DAC;
    return a->event == b->event && (a->event == CE_CHAIN || a->event_arg == b->event_arg) &&
           a->condition == b->condition && a->condition_arg == b->condition_arg &&
           a->action == b->action && a->arg == b->arg && (ignore_extra || a->extra == b->extra) &&
           a->logic == b->logic &&
           (a->logic == CL_SINGLE ||
            (a->condition2 == b->condition2 && a->condition_arg2 == b->condition_arg2)) &&
           (!combo_has_third(a->logic) ||
            (a->condition3 == b->condition3 && a->condition_arg3 == b->condition_arg3));
}

static int combo_group_starts(const ComboSpec *spec, int rows, int starts[]) {
    int i, count = 0;
    if (rows) starts[count++] = 0;
    for (i = 1; i < rows; i++) {
        int event = spec->rule[i].event;
        if (event != CE_CHAIN && event != CE_ELSE && event != CE_ELSE_IF) starts[count++] = i;
    }
    starts[count] = rows;
    return count;
}

static int same_combo_group(const ComboSpec *a, const int *ar,
                            const ComboSpec *b, const int *br) {
    int i, rows = ar[1] - ar[0];
    if (rows != br[1] - br[0]) return 0;
    for (i = 0; i < rows; i++) {
        if (!same_combo_row(&a->rule[ar[0] + i], &b->rule[br[0] + i])) return 0;
    }
    return 1;
}

static void combo_diff_range(Writer *w, int first, int end, const char *suffix) {
    add(w, "第 "); number(w, (unsigned long)first + 1u);
    if (first + 1 < end) { add(w, "～"); number(w, (unsigned long)end); }
    add(w, " 行"); add(w, suffix);
}

static int diff_combo_rows(Writer *w, const ComboSpec *a, int a_first, int a_end,
                           const ComboSpec *b, int b_first, int b_end) {
    int i;
    if (a_first == a_end && b_first == b_end) return 0;
    add(w, "规则");
    if (a_first < a_end) {
        combo_diff_range(w, a_first, a_end, "（-）");
        if (b_first < b_end) add(w, " / ");
    }
    if (b_first < b_end) combo_diff_range(w, b_first, b_end, "（+）");
    add(w, "\n");
    for (i = a_first; i < a_end; i++) combo_row(w, "- ", a, &a->rule[i]);
    for (i = b_first; i < b_end; i++) combo_row(w, "+ ", b, &b->rule[i]);
    return 1;
}

/* Align whole groups so a branch or continuation keeps its event context.
 * Each LCS score counts groups and is bounded by COMBO_LIMIT (64).
 */
static int compare_combo_groups(Writer *w, const ComboSpec *a, int ar,
                                const ComboSpec *b, int br) {
    unsigned char lcs[COMBO_LIMIT + 1][COMBO_LIMIT + 1];
    int a_start[COMBO_LIMIT + 1], b_start[COMBO_LIMIT + 1];
    int a_count = combo_group_starts(a, ar, a_start);
    int b_count = combo_group_starts(b, br, b_start);
    int i, j, a_first = 0, b_first = 0, changes = 0;

    memset(lcs, 0, sizeof(lcs));
    for (i = a_count - 1; i >= 0; i--) {
        for (j = b_count - 1; j >= 0; j--) {
            if (same_combo_group(a, a_start + i, b, b_start + j))
                lcs[i][j] = (unsigned char)(lcs[i + 1][j + 1] + 1);
            else if (lcs[i + 1][j] >= lcs[i][j + 1])
                lcs[i][j] = lcs[i + 1][j];
            else
                lcs[i][j] = lcs[i][j + 1];
        }
    }

    i = j = 0;
    while (i < a_count && j < b_count) {
        if (same_combo_group(a, a_start + i, b, b_start + j)) {
            changes += diff_combo_rows(w, a, a_start[a_first], a_start[i],
                                       b, b_start[b_first], b_start[j]);
            a_first = ++i;
            b_first = ++j;
        } else if (lcs[i + 1][j] >= lcs[i][j + 1]) {
            /* For equal scores, advance the old sequence first. */
            i++;
        } else {
            j++;
        }
    }
    return changes + diff_combo_rows(w, a, a_start[a_first], ar, b, b_start[b_first], br);
}

static int combo_number_change(Writer *w, const char *name, int a, int b) {
    char old_value[32], new_value[32];
    if (a == b) return 0;
    sprintf(old_value, "%d", a);
    sprintf(new_value, "%d", b);
    change_text(w, name, old_value, new_value);
    return 1;
}

static void describe_samples(Writer *w, const char *prefix, const ComboSpec *spec, unsigned count) {
    char text[COMBO_DAC_INPUT_TEXT_CAPACITY];
    add(w, prefix);
    number(w, count);
    add(w, " 个样点\n");
    if (count && combo_dac_input_format(text, sizeof(text), spec->dac_samples, count)) {
        add(w, text);
        add(w, "\n");
    }
}

static int compare_combos(Writer *w, const ComboSpec *a, const ComboSpec *b) {
    static const char *io_names[] = {"8255 IOY", "8254 IOY", "ADC IOY", "DAC IOY"};
    static const char *route_names[] = {"PIT OUT0", "ADC EOC", "KK1+", "KK2+"};
    const char *old_question, *new_question;
    char name[40], old_value[40], new_value[40];
    int i, ar, br, changed = 0;
    unsigned a_samples = a->active ? a->dac_sample_count : 0;
    unsigned b_samples = b->active ? b->dac_sample_count : 0;
    if (!a->active && !b->active) return 0;
    add(w, "\n组合规则差异\n");
    ar = a->active ? a->rows : 0;
    br = b->active ? b->rows : 0;
    changed += combo_number_change(w, "规则行数", ar, br);
    changed += combo_number_change(w, "ADC 超时毫秒",
                                   a->active ? a->adc_timeout_ms : 0,
                                   b->active ? b->adc_timeout_ms : 0);
    if (a_samples != b_samples || memcmp(a->dac_samples, b->dac_samples, a_samples)) {
        add(w, "DAC 样点表\n");
        describe_samples(w, "- ", a, a_samples);
        describe_samples(w, "+ ", b, b_samples);
        changed++;
    }
    if (a->active && b->active) {
        for (i = 0; i < 4; i++) {
            changed += combo_number_change(w, io_names[i], a->io[i], b->io[i]);
            changed += combo_number_change(w, route_names[i], a->route[i], b->route[i]);
        }
        changed += combo_number_change(w, "ADC 等待方式", a->adc_mode, b->adc_mode);
        changed += combo_number_change(w, "计时起点秒数", a->timer_first, b->timer_first);
        changed += combo_number_change(w, "计时终点秒数", a->timer_last, b->timer_last);
        changed += combo_number_change(w, "SRAM 字节偏移", a->sram_offset, b->sram_offset);
        changed += combo_number_change(w, "SRAM 字数", a->sram_words, b->sram_words);
    }
    for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
        int a_start = a->active ? a->aux_first[i] : 0;
        int b_start = b->active ? b->aux_first[i] : 0;
        int a_end = a->active ? a->aux_last[i] : 0;
        int b_end = b->active ? b->aux_last[i] : 0;
        if (!a_start && !a_end) a_start = 10;
        if (!b_start && !b_end) b_start = 10;
        if (a_start == b_start && a_end == b_end) continue;
        sprintf(name, "T%d 起止秒数", i + 2);
        sprintf(old_value, "%d～%d", a_start, a_end);
        sprintf(new_value, "%d～%d", b_start, b_end);
        change_text(w, name, old_value, new_value);
        changed++;
    }
    for (i = 0; i < COMBO_VAR_LIMIT; i++) {
        const char *old_name = a->active ? a->var_name[i] : "";
        const char *new_name = b->active ? b->var_name[i] : "";
        if (!strcmp(old_name, new_name)) continue;
        sprintf(name, "V%d 名称", i + 1);
        sprintf(old_value, "V%d", i + 1);
        change_text(w, name, *old_name ? old_name : old_value, *new_name ? new_name : old_value);
        changed++;
    }
    changed += compare_combo_groups(w, a, ar, b, br);
    if (!changed) add(w, "  组合设置和规则相同。\n");
    old_question = a->active ? a->question : "";
    new_question = b->active ? b->question : "";
    if (strcmp(old_question, new_question)) diff_section(w, "组合题目原文", old_question, new_question);
    return changed;
}

const char *project_compare_combination(const ComboSpec *a, const ComboSpec *b,
                                       char *out, size_t cap, int *changed) {
    Writer w;
    int count;
    start_writer(&w, out, cap);
    if (w.failed) return "请提供可写的对比结果缓冲区。";
    count = compare_combos(&w, a, b);
    if (changed) *changed = count != 0;
    return w.failed ? "部分差异超过结果区容量。" : NULL;
}

const char *project_compare(const Project *a, const Project *b, char *out, size_t cap) {
    static const char *io_names[]={"8255 PPI片选","8254 PIT片选","ADC片选","DAC片选"};
    static const char *clocks[]={"系统18.432kHz","KK1+单次脉冲","KK2+单次脉冲"};
    static const char *sections[]={"MAIN主循环","DATA变量","INIT初始化"};
    Writer w;
    const char *error;
    int i,settings=0;
    char old_value[32],new_value[32];
    start_writer(&w,out,cap);
    if(w.failed) return "请提供可写的对比结果缓冲区。";
    error=valid_project(a); if(error) return error;
    error=valid_project(b); if(error) return error;
    add(&w,"工程A / 工程B对比\n配置与接线变化\n");
    if(a->preset!=b->preset) { change_text(&w,"起始例程",preset_name(a->preset),preset_name(b->preset)); settings++; }
    for(i=0;i<M_COUNT;i++) if((a->mask^b->mask)&(1u<<i)) {
        add(&w,(b->mask&(1u<<i)) ? "  + 部件：" : "  - 部件：");
        add(&w,asm_modules[i].title); add(&w,"\n"); settings++;
    }
    for(i=0;i<4;i++) if(a->io[i]!=b->io[i]) {
        sprintf(old_value,"IOY%d / %04XH",a->io[i],0x600+a->io[i]*0x40);
        sprintf(new_value,"IOY%d / %04XH",b->io[i],0x600+b->io[i]*0x40);
        change_text(&w,io_names[i],old_value,new_value); settings++;
    }
    if(a->ppi!=b->ppi) {
        sprintf(old_value,"%02XH",a->ppi); sprintf(new_value,"%02XH",b->ppi);
        change_text(&w,"8255控制字",old_value,new_value); settings++;
    }
    if(a->irq!=b->irq) {
        add(&w,"  IRQ放行："); irq_text(&w,a->irq); add(&w," -> "); irq_text(&w,b->irq); add(&w,"\n"); settings++;
    }
    if(a->pic_eoi!=b->pic_eoi) {
        change_text(&w,"8259 EOI",
                    a->pic_eoi==ASM_EOI_MANUAL ? "手动" : "自动",
                    b->pic_eoi==ASM_EOI_MANUAL ? "手动" : "自动");
        settings++;
    }
    for(i=0;i<PART_COUNT;i++) {
        const PartChoice *left=&a->parts.item[i], *right=&b->parts.item[i];
        if(left->mode!=right->mode ||
           (left->mode && (memcmp(left->value,right->value,sizeof(left->value)) ||
              strncmp(left->text[0],right->text[0],PART_TEXT_CAP) ||
              strncmp(left->text[1],right->text[1],PART_TEXT_CAP)))) {
            add(&w,"  自定义部件模式或参数有变化。\n");
            settings++;
            break;
        }
    }
    if(a->wire.pit_irq!=b->wire.pit_irq) { change_text(&w,"PIT OUT0",route_name(a->wire.pit_irq),route_name(b->wire.pit_irq)); settings++; }
    if(a->wire.adc_irq!=b->wire.adc_irq) { change_text(&w,"ADC EOC",route_name(a->wire.adc_irq),route_name(b->wire.adc_irq)); settings++; }
    if(a->wire.kk1_irq!=b->wire.kk1_irq) { change_text(&w,"KK1+",route_name(a->wire.kk1_irq),route_name(b->wire.kk1_irq)); settings++; }
    if(a->wire.kk2_irq!=b->wire.kk2_irq) { change_text(&w,"KK2+",route_name(a->wire.kk2_irq),route_name(b->wire.kk2_irq)); settings++; }
    if(a->wire.pit_clock!=b->wire.pit_clock) { change_text(&w,"PIT CLK0",clocks[a->wire.pit_clock],clocks[b->wire.pit_clock]); settings++; }
    if(!settings) add(&w,"  部件、片选、控制字和路由设置相同。\n");
    if(a->section!=b->section) change_text(&w,"当前编辑页",sections[a->section],sections[b->section]);
    compare_tasks(&w, a, b);
    compare_combos(&w, &a->combo, &b->combo);
    add(&w,"\n代码差异：- 为A，+ 为B；上下文行以两个空格开头。\n");
    for(i=0;i<3;i++) diff_section(&w,sections[i],a->code[i],b->code[i]);
    return w.failed ? "对比内容超过结果区容量，请缩短代码或扩大结果缓冲区。" : NULL;
}

static int space_byte(unsigned char c) { return c==' ' || c=='\t' || c=='\v' || c=='\f'; }
static unsigned char upper_byte(unsigned char c) { return c>='a' && c<='z' ? c-'a'+'A' : c; }

static void parse_line(Line line, AsmLine *parsed) {
    const char *p=line.start, *end=line.end;
    unsigned char quote=0;
    parsed->line=line;
    parsed->comment=end;
    while(p<end) {
        if(quote) {
            if((unsigned char)*p==quote) {
                if(p+1<end && p[1]==*p) { p+=2; continue; }
                quote=0;
            }
        } else if(*p=='\'' || *p=='"') quote=(unsigned char)*p;
        else if(*p==';') { parsed->comment=p; break; }
        p++;
    }
    p=line.start;
    end=parsed->comment;
    while(end>p && space_byte((unsigned char)end[-1])) end--;
    while(p<end && space_byte((unsigned char)*p)) p++;
    parsed->word=p;
    while(p<end && !space_byte((unsigned char)*p)) p++;
    parsed->word_end=p;
    while(p<end && space_byte((unsigned char)*p)) p++;
    parsed->args=p;
    parsed->args_end=end;
}

static int token_is(const char *start, const char *end, const char *expected) {
    while(start<end && *expected) {
        if(upper_byte((unsigned char)*start)!=(unsigned char)*expected) return 0;
        start++; expected++;
    }
    return start==end && !*expected;
}

static int operands_are(const AsmLine *line, const char *expected) {
    const char *p=line->args;
    while(p<line->args_end) {
        if(space_byte((unsigned char)*p)) { p++; continue; }
        if(upper_byte((unsigned char)*p)!=(unsigned char)*expected) return 0;
        p++; expected++;
    }
    return !*expected;
}

static int instruction_is(const AsmLine *line, const char *word, const char *operands) {
    return token_is(line->word,line->word_end,word) && operands_are(line,operands);
}

static int next_instruction(const char *text, AsmLine *parsed) {
    Line line;
    while(read_line(text,&line)) {
        parse_line(line,parsed);
        if(parsed->word<parsed->word_end) return 1;
        text=line.next;
    }
    return 0;
}

static int declaration_count(const char *text, const char *name, const char *directive) {
    Line line;
    AsmLine parsed;
    const char *p,*start;
    int count=0;
    while(read_line(text,&line)) {
        parse_line(line,&parsed);
        if(token_is(parsed.word,parsed.word_end,name)) {
            p=parsed.args; start=p;
            while(p<parsed.args_end && !space_byte((unsigned char)*p)) p++;
            if(token_is(start,p,directive) && p<parsed.args_end) count++;
        }
        text=line.next;
    }
    return count;
}

static int zero_operand(const AsmLine *line) {
    const char *p=line->args;
    int zeros=0;
    while(p<line->args_end && *p!=',') p++;
    if(p==line->args_end) return 0;
    p++;
    while(p<line->args_end) {
        if(space_byte((unsigned char)*p)) { p++; continue; }
        if(*p=='0') { zeros++; p++; continue; }
        if(zeros && (upper_byte((unsigned char)*p)=='H' || upper_byte((unsigned char)*p)=='D' || upper_byte((unsigned char)*p)=='B')) {
            p++;
            while(p<line->args_end && space_byte((unsigned char)*p)) p++;
            return p==line->args_end;
        }
        return 0;
    }
    return zeros>0;
}

static int writes_timer_seconds(const AsmLine *line) {
    const char *comma=line->args, *end;
    if(!token_is(line->word,line->word_end,"MOV")) return 0;
    while(comma<line->args_end && *comma!=',') comma++;
    if(comma==line->args_end) return 0;
    end=comma;
    while(end>line->args && space_byte((unsigned char)end[-1])) end--;
    return token_is(line->args,end,"TIM_SECONDS");
}

static size_t wide_units(const char *text) {
    size_t count=0;
    unsigned char c;
    while(*text) {
        c=(unsigned char)*text++;
        if(c<0x80 || c>=0xc0) count+=c>=0xf0 ? 2u : 1u;
    }
    return count;
}

typedef struct {
    const char *from_down, *from_up;
    unsigned roles;
} CommentPair;

enum { ROLE_OTHER=1, ROLE_UPDATE=2, ROLE_START=4, ROLE_DONE=8 };

static int contains_span(const char *start, const char *end, const char *needle) {
    size_t n=strlen(needle);
    while(n<=(size_t)(end-start)) {
        if(!memcmp(start,needle,n)) return 1;
        start++;
    }
    return 0;
}

static void timer_comment(Writer *w, const char *start, const char *end, int to_up, unsigned role) {
    static const CommentPair pairs[]={
        {"倒计时","正计时",15},
        {"countdown","count-up",15},
        {"减一秒","加一秒",ROLE_UPDATE},
        {"减1秒","加1秒",ROLE_UPDATE},
        {"到零停止","达到设定时长停止",ROLE_UPDATE|ROLE_DONE},
        {"到零就停","达到设定时长就停",ROLE_UPDATE|ROLE_DONE},
        {"从设定秒数开始","从零开始",ROLE_START},
        {"从TIM_LIMIT开始","从0开始",ROLE_START},
        {"保留0000","保留设定终值",ROLE_DONE},
        {"显示0000","显示设定终值",ROLE_DONE},
        {"终点为0","终点为TIM_LIMIT",ROLE_DONE}
    };
    size_t i,n;
    int matched;
    const char *from,*to;
    if(role==ROLE_OTHER) {
        if(contains_span(start,end,"终点") || contains_span(start,end,"最终") ||
           contains_span(start,end,"终值") || contains_span(start,end,"到时") ||
           contains_span(start,end,"结束")) role|=ROLE_DONE;
        if(contains_span(start,end,"开始") || contains_span(start,end,"启动")) role|=ROLE_START;
    }
    while(start<end && !w->failed) {
        matched=0;
        for(i=0;i<sizeof(pairs)/sizeof(pairs[0]);i++) {
            if(!(pairs[i].roles&role)) continue;
            from=to_up ? pairs[i].from_down : pairs[i].from_up;
            to=to_up ? pairs[i].from_up : pairs[i].from_down;
            n=strlen(from);
            if(n<=(size_t)(end-start) && !memcmp(start,from,n)) {
                add(w,to); start+=n; matched=1; break;
            }
        }
        if(!matched) { add_n(w,start,1); start++; }
    }
}

static void converted_line(Writer *w, const AsmLine *line, const char *edit_start,
                           const char *edit_end, const char *replacement,
                           int to_up, unsigned role) {
    if(edit_start) {
        add_n(w,line->line.start,(size_t)(edit_start-line->line.start));
        add(w,replacement);
        add_n(w,edit_end,(size_t)(line->comment-edit_end));
    } else add_n(w,line->line.start,(size_t)(line->comment-line->line.start));
    if(line->comment<line->line.end) {
        add(w,";");
        timer_comment(w,line->comment+1,line->line.end,to_up,role);
    }
    add_n(w,line->line.end,(size_t)(line->line.next-line->line.end));
}

const char *project_flip_timer(Project *p) {
    static const char *labels[]={"TIMER_DONE:","TIMER_KEYS:","TIMER_START:","TIMER_PAUSE:",
                                 "TIMER_PAUSED:","TIMER_RESUME:","TIMER_DRAW:","TIMER_REFRESH:"};
    const char *error,*text,*positions[8],*rhs,*eol;
    AsmLine current, previous[3], update, start, compare, after, done;
    Line raw;
    Writer w;
    char *converted,opcode[4];
    int counts[8],i,updates=0,starts=0,done_states=0,compares=0,mode_calls=0;
    int down=0,to_up,have_previous=0,guard_ok=0;
    unsigned role;
    error=valid_project(p); if(error) return error;
    if (p->combo.active) return "请在“组合生成”中修改计时起止值并重新生成，以同步规则和代码。";
    if (p->task.active) return "请在“按题生成”中修改计时方向并重新生成，以同步规则和代码。";
    if(declaration_count(p->code[1],"TIM_SECONDS","DW")!=1 ||
       declaration_count(p->code[1],"TIM_STATE","DB")!=1 ||
       declaration_count(p->code[1],"TIM_LIMIT","EQU")!=1)
        return "转换需要唯一的TIM_SECONDS DW、TIM_STATE DB和TIM_LIMIT EQU声明。";
    memset(counts,0,sizeof(counts));
    memset(positions,0,sizeof(positions));
    memset(&update,0,sizeof(update)); memset(&start,0,sizeof(start));
    memset(&compare,0,sizeof(compare)); memset(&done,0,sizeof(done));
    memset(previous,0,sizeof(previous));
    text=p->code[0];
    while(read_line(text,&raw)) {
        parse_line(raw,&current);
        if(current.word<current.word_end) {
            for(i=0;i<8;i++) if(token_is(current.word,current.word_end,labels[i]) && current.args==current.args_end) {
                counts[i]++; positions[i]=raw.start;
            }
            if(instruction_is(&current,"DEC","TIM_SECONDS") || instruction_is(&current,"INC","TIM_SECONDS")) {
                updates++; update=current;
                down=instruction_is(&current,"DEC","TIM_SECONDS");
                guard_ok=have_previous>=3 &&
                    instruction_is(&previous[0],"CALL","PIT_OUT0") &&
                    instruction_is(&previous[1],"TEST","AL,80H") &&
                    instruction_is(&previous[2],"JZ","TIMER_KEYS");
            }
            if(instruction_is(&current,"CMP","TIM_SECONDS,TIM_LIMIT")) { compares++; compare=current; }
            if(instruction_is(&current,"MOV","TIM_STATE,3")) { done_states++; done=current; }
            if(instruction_is(&current,"CALL","PIT_MODE0")) mode_calls++;
            previous[0]=previous[1]; previous[1]=previous[2]; previous[2]=current;
            if(have_previous<3) have_previous++;
        }
        text=raw.next;
    }
    for(i=0;i<8;i++) if(counts[i]!=1)
        return "计时标签缺失或重复，无法安全转换这段自定义代码。";
    for(i=1;i<8;i++) if(positions[i]<=positions[i-1])
        return "计时流程顺序已改写，无法自动确认启动、暂停和终点。";
    if(updates!=1 || !guard_ok || update.line.start>=positions[0] ||
       done_states!=1 || done.line.start<=positions[0] || done.line.start>=positions[1] || mode_calls!=2)
        return "计时更新或到时判断已自定义，请保留原工程并手动修改方向。";
    if(!next_instruction(update.line.next,&after)) return "计时更新后缺少终点判断。";
    if(down) {
        if(compares!=0 || !instruction_is(&after,"JE","TIMER_DONE"))
            return "倒计时终点判断与标准结构不一致，未进行转换。";
    } else {
        if(compares!=1 || compare.line.start!=after.line.start ||
           !next_instruction(compare.line.next,&after) || !instruction_is(&after,"JE","TIMER_DONE"))
            return "正计时终点判断与标准结构不一致，未进行转换。";
    }
    text=positions[2];
    while(read_line(text,&raw) && raw.start<positions[3]) {
        parse_line(raw,&current);
        if(writes_timer_seconds(&current)) { starts++; start=current; }
        text=raw.next;
    }
    if(starts!=1 || (down && !instruction_is(&start,"MOV","TIM_SECONDS,TIM_LIMIT")) ||
       (!down && !zero_operand(&start)))
        return "启动初值已自定义或有重复赋值，未进行转换。";
    if(!next_instruction(start.line.next,&after) || !instruction_is(&after,"JMP","TIMER_RESUME"))
        return "启动初值之后的流程已改写，未进行转换。";
    converted=(char *)malloc(EDIT_CAP);
    if(!converted) return "内存不足，无法转换计时方向。";
    start_writer(&w,converted,EDIT_CAP);
    to_up=down;
    text=p->code[0];
    while(read_line(text,&raw)) {
        parse_line(raw,&current);
        if(!down && raw.start==compare.line.start) { text=raw.next; continue; }
        role=ROLE_OTHER;
        if(raw.start==update.line.start) {
            role=ROLE_UPDATE;
            for(i=0;i<3;i++) {
                char c=to_up ? "INC"[i] : "DEC"[i];
                opcode[i]=(current.word[i]>='a' && current.word[i]<='z') ? c-'A'+'a' : c;
            }
            opcode[3]=0;
            converted_line(&w,&current,current.word,current.word_end,opcode,to_up,role);
            if(down) {
                add_n(&w,raw.start,(size_t)(current.word-raw.start));
                add(&w,"CMP TIM_SECONDS,TIM_LIMIT  ; 达到设定时长后停止。");
                eol=raw.end;
                if(eol==raw.next) add(&w,"\n");
                else add_n(&w,eol,(size_t)(raw.next-eol));
            }
        } else if(raw.start==start.line.start) {
            rhs=current.args;
            while(rhs<current.args_end && *rhs!=',') rhs++;
            rhs++;
            while(rhs<current.args_end && space_byte((unsigned char)*rhs)) rhs++;
            converted_line(&w,&current,rhs,current.args_end,to_up ? "0" : "TIM_LIMIT",to_up,ROLE_START);
        } else {
            if(raw.start==done.line.start) role=ROLE_DONE;
            converted_line(&w,&current,NULL,NULL,NULL,to_up,role);
        }
        text=raw.next;
    }
    if(w.failed) { free(converted); return "转换后的MAIN超过编辑区容量，原工程保持原样。"; }
    if(wide_units(converted)>=PROJECT_EDITOR_CAP) {
        free(converted);
        return "转换后的 MAIN 超过编辑区容量，原工程保持原样。";
    }
    memcpy(p->code[0],converted,w.used+1u);
    if(p->preset==5 || p->preset==6) p->preset=to_up ? 6 : 5;
    free(converted);
    return NULL;
}
