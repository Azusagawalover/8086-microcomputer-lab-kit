#include "taskmodel.h"
#include "taskbuild.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *const phase_names[] = {"待机", "运行", "暂停", "到时"};
static const char *const wave_names[] = {"锯齿波", "方波", "三角波", "阶梯波"};
static const char key_names[] = "0123456789ABCDEF";

static void record(TaskModel *m, const char *format, ...)
{
    va_list args;
    char *line;
    int prefix;
    line = m->log[m->log_next];
    prefix = sprintf(line, "%04lu  ", ++m->event_count);
    va_start(args, format);
#ifdef _WIN32
    _vsnprintf(line + prefix, sizeof(m->log[0]) - (size_t)prefix, format, args);
#else
    vsnprintf(line + prefix, sizeof(m->log[0]) - (size_t)prefix, format, args);
#endif
    va_end(args);
    line[sizeof(m->log[0]) - 1] = '\0';
    m->log_next = (m->log_next + 1u) % TASK_MODEL_HISTORY;
    if (m->log_size < TASK_MODEL_HISTORY) ++m->log_size;
}

static int is_timer(int kind)
{
    return kind == TASK_UP || kind == TASK_DOWN;
}

static int is_adc(int kind)
{
    return kind == TASK_ADC_LED || kind == TASK_ADC_DISPLAY;
}

static unsigned distance_to_end(const TaskModel *m)
{
    unsigned last = (unsigned)m->spec.v[R_LAST];
    return m->value > last ? m->value - last : last - m->value;
}

static int within_flash_range(const TaskModel *m)
{
    unsigned distance = distance_to_end(m);
    return m->flash_ticks && distance && distance <= (unsigned)m->spec.v[R_FLASH_AT];
}

static void clear_phases(TaskModel *m)
{
    m->age = 0;
    m->flash_age = 0;
    m->flash_dark = 0;
}

static void timer_finished(TaskModel *m)
{
    m->phase = TASK_PHASE_DONE;
    m->blank = m->spec.v[R_FINISH];
    clear_phases(m);
}

static void start_timer(TaskModel *m)
{
    m->phase = TASK_PHASE_RUNNING;
    m->value = (unsigned)m->spec.v[R_FIRST];
    m->blank = 0;
    clear_phases(m);
}

static void render_time(const int *v, unsigned value, char *out)
{
    if (v[R_SECONDS]) sprintf(out, "%04u", value);
    else sprintf(out, "%02u:%02u", value / 60, value % 60);
}

static void timer_key(TaskModel *m, int key)
{
    const int *v = m->spec.v;
    char shown[12];
    if (key == v[R_RESET_KEY]) {
        m->phase = TASK_PHASE_IDLE;
        m->value = v[R_RESET] == 1 ? 0u : (unsigned)v[R_FIRST];
        m->blank = v[R_RESET] == 2;
        clear_phases(m);
        render_time(v, m->value, shown);
        record(m, "按 %X → 复位，清理待处理节拍 → %s。", key, m->blank ? "清屏等待" : shown);
    } else if (key == v[R_START_KEY] &&
               (m->phase != TASK_PHASE_RUNNING || v[R_RESTART])) {
        start_timer(m);
        render_time(v, m->value, shown);
        record(m, "按 %X → 从 %s 开始。", key, shown);
    } else if (key == v[R_PAUSE_KEY] && m->phase == TASK_PHASE_RUNNING) {
        m->phase = TASK_PHASE_PAUSED;
        record(m, "按 %X → 暂停；数字可见，屏幕继续刷新。", key);
    } else if (key == v[R_PAUSE_KEY] && m->phase == TASK_PHASE_PAUSED) {
        m->phase = TASK_PHASE_RUNNING;
        if (!v[R_KEEP_PHASE]) clear_phases(m);
        record(m, "按 %X → 继续；%s。", key,
               v[R_KEEP_PHASE] ? "保留已累计的节拍" : "重新累计本次更新的节拍");
    } else record(m, "按 %X → 当前状态下保持原样。", key);
}

static unsigned wave_sample(TaskModel *m)
{
    static const unsigned lengths[] = {256, 2, 510, 6};
    unsigned index = m->wave_position[m->wave];
    m->wave_position[m->wave] = (index + 1u) % lengths[m->wave];
    if (m->wave == 0u) return index;
    if (m->wave == 1u) return index * 255u;
    if (m->wave == 2u) return index < 256u ? index : 510u - index;
    return index * 51u;
}

static void timer_tick(TaskModel *m)
{
    const int *v = m->spec.v;
    int already_flashing;
    char shown[12];
    if (m->phase != TASK_PHASE_RUNNING) return;
    already_flashing = within_flash_range(m);
    if (v[R_AUX_DAC]) {
        m->sample = wave_sample(m);
        m->sample_valid = 1;
    }
    if (++m->age == m->period_ticks) {
        m->age = 0;
        if (v[R_KIND] == TASK_DOWN) --m->value;
        else ++m->value;
        render_time(v, m->value, shown);
        if (!distance_to_end(m)) {
            timer_finished(m);
            record(m, "OUT0 → MIR%d → %s 到时，%s。", v[R_IRQ], shown,
                   m->blank ? "清屏" : "保持显示");
            return;
        }
        record(m, "OUT0 → MIR%d → 更新 %s%s。", v[R_IRQ], shown,
               !already_flashing && within_flash_range(m) ? "，进入闪烁范围" : "");
    }
    if (already_flashing && ++m->flash_age == m->flash_ticks) {
        m->flash_age = 0;
        m->flash_dark = !m->flash_dark;
    }
}

static void digital_event(TaskModel *m)
{
    const int *v = m->spec.v;
    unsigned first, last, step, remaining;
    int ascending;
    step = (unsigned)v[R_STEP];
    if (v[R_KIND] == TASK_SCROLL && v[R_DIGIT_LEN] == 6) {
        if (v[R_WRAP]) m->position = (m->position + step) % 6u;
        return;
    }
    if (v[R_KIND] == TASK_LED) {
        first = (unsigned)v[R_FIRST];
        last = (unsigned)v[R_LAST];
    } else {
        first = v[R_RIGHT] ? 0u : 6u - (unsigned)v[R_DIGIT_LEN];
        last = v[R_RIGHT] ? 6u - (unsigned)v[R_DIGIT_LEN] : 0u;
    }
    if (m->position == last) {
        if (v[R_WRAP]) m->position = first;
        return;
    }
    ascending = last > m->position;
    remaining = ascending ? last - m->position : m->position - last;
    if (step >= remaining) m->position = last;
    else if (ascending) m->position += step;
    else m->position -= step;
}

static void adc_sample(TaskModel *m)
{
    const int *v = m->spec.v;
    const char *method;
    m->sample = m->input;
    m->blank = 0;
    if (v[R_THRESHOLD] >= 0) {
        if (v[R_ADC_ACTION] == 0) m->blank = m->sample < (unsigned)v[R_THRESHOLD];
        else if (v[R_ADC_ACTION] == 1) m->blank = m->sample >= (unsigned)v[R_THRESHOLD];
        else if (m->sample > (unsigned)v[R_THRESHOLD]) m->sample = (unsigned)v[R_THRESHOLD];
    }
    m->sample_valid = 1;
    if (v[R_ADC_WAIT] == TASK_ADC_POLL) method = "PA7 查询";
    else if (v[R_ADC_WAIT] == TASK_ADC_DELAY) method = "软件延时";
    else method = "EOC 中断完成";
    record(m, "%s → 采样 %u → %s。", method, m->input,
           m->blank ? "阈值动作熄灭输出" : "更新显示或 LED");
}

static void adc_period(TaskModel *m)
{
    const int *v = m->spec.v;
    if (v[R_ADC_WAIT] != TASK_ADC_IRQ) {
        adc_sample(m);
    } else if (m->adc_busy) {
        if (!m->adc_requested) record(m, "采样尚在进行，合并后续节拍为一次待处理采样。");
        m->adc_requested = 1;
    } else {
        m->adc_busy = 1;
        record(m, "OUT0 → MIR%d → 启动 ADC，等待 EOC。", v[R_IRQ]);
    }
}

static void adc_input(TaskModel *m, unsigned sample)
{
    const int *v = m->spec.v;
    m->input = sample;
    if (v[R_ADC_WAIT] != TASK_ADC_IRQ) {
        if (v[R_MS]) record(m, "输入改为 %u。下一个采样节拍读取。", sample);
        else adc_sample(m);
    } else if (m->adc_busy) {
        adc_sample(m);
        m->adc_busy = !v[R_MS] || m->adc_requested;
        m->adc_requested = 0;
        if (m->adc_busy) record(m, "启动下一次转换。");
    } else record(m, "输入改为 %u。先推进一次计时节拍启动 ADC。", sample);
}

const char *task_model_init(TaskModel *m, const TaskSpec *s)
{
    const char *error;
    const int *v;
    if (!m || !s) return "请先确认题目规则。";
    memset(m, 0, sizeof(*m));
    error = task_validate(s);
    if (error) return error;
    error = task_tick(s, &m->base_ms, &m->reload);
    if (error) return error;
    m->spec = *s;
    m->ready = 1;
    m->phase = TASK_PHASE_RUNNING;
    v = s->v;
    if (is_timer(v[R_KIND])) {
        m->phase = TASK_PHASE_IDLE;
        m->value = (unsigned)v[R_FIRST];
        if (v[R_AUX_DAC]) m->wave = (unsigned)v[R_WAVE];
        m->period_ticks = (unsigned)v[R_MS] / m->base_ms;
        m->flash_ticks = v[R_FLASH_AT] < 0 ? 0u : (unsigned)v[R_FLASH_MS] / m->base_ms;
        if (v[R_START_KEY] < 0) {
            start_timer(m);
            record(m, "自动启动，显示起始值。");
        } else record(m, "待机，显示起始值。按启动键后开始计时。");
    } else if (v[R_KIND] == TASK_LED) {
        m->position = (unsigned)v[R_FIRST];
        record(m, "初始灯位 D%u。", m->position);
    } else if (v[R_KIND] == TASK_SCROLL) {
        m->position = v[R_RIGHT] ? 0u : 6u - (unsigned)v[R_DIGIT_LEN];
        record(m, "初始内容已装入数码管缓冲。");
    } else if (is_adc(v[R_KIND])) {
        m->adc_busy = !v[R_MS] && v[R_ADC_WAIT] == TASK_ADC_IRQ;
        record(m, "%s", m->adc_busy ? "ADC 开始转换，输入采样值可触发 EOC 完成。" :
               v[R_MS] ? "等待第一个采样节拍。" : "输入采样值以观察采样结果。");
    } else if (v[R_KIND] == TASK_DAC) {
        m->wave = (unsigned)v[R_WAVE];
        record(m, "起始波形为%s，推进输入可查看样点。", wave_names[m->wave]);
    } else if (v[R_KIND] == TASK_SRAM) {
        m->phase = TASK_PHASE_DONE;
        record(m, "模型按规则完成写入与回读，预计停在 INT 3。");
    } else record(m, "改变 PA 开关值可观察 PB 的跟随状态。");
    return NULL;
}

static void scroll_display(const TaskModel *m, char *out)
{
    const int *v = m->spec.v;
    char digits[7];
    unsigned i, slot, value, len;
    len = (unsigned)v[R_DIGIT_LEN];
    value = (unsigned)v[R_DIGITS];
    strcpy(out, "      ");
    for (i = len; i > 0; --i) {
        digits[i - 1] = (char)('0' + value % 10u);
        value /= 10u;
    }
    for (i = 0; i < len; ++i) {
        slot = m->position + i;
        if (len == 6u) slot = (i + (v[R_RIGHT] ? m->position : 6u - m->position)) % 6u;
        out[slot] = digits[i];
    }
}

static void visible_timer(const TaskModel *m, const char *time, char *out)
{
    unsigned i, n = 0;
    strcpy(out, "      ");
    if (m->blank) return;
    for (i = 0; time[i]; ++i) if (time[i] != ':') out[n++] = time[i];
    if (m->flash_dark && m->phase == TASK_PHASE_RUNNING) {
        for (i = 0; i < 6; ++i) {
            if ((unsigned)m->spec.v[R_FLASH_MASK] & (1u << i)) out[i] = ' ';
        }
    }
}

static unsigned sram_word(const int *v, unsigned index)
{
    if (v[R_PATTERN] == 1) return index & 1u ? 0xAA55u : 0x55AAu;
    if (v[R_PATTERN] == 2) return 0xFFFFu;
    return index;
}

const char *task_model_report(const TaskModel *m, char *out, size_t cap)
{
    TaskWriter r;
    const int *v;
    unsigned i, index, last;
    char time[12], digits[7];
    if (!out || !cap) return "显示缓冲区不足。";
    *out = '\0';
    if (!m || !m->ready) return "请先用已确认的规则初始化模型。";
    task_writer_init(&r, out, cap);
    v = m->spec.v;
    task_write(&r, "%s · 题目规则模型\n", task_name(v[R_KIND]));
    switch (v[R_KIND]) {
    case TASK_UP:
    case TASK_DOWN:
        render_time(v, m->value, time);
        visible_timer(m, time, digits);
        task_write(&r, "数码管 %s · %s%s\n当前可见位 [%s]（X1～X6）\n", time,
                     phase_names[m->phase], m->blank ? "，清屏" : "", digits);
        task_write(&r, "已累计 %u / %u 拍，距终点还需更新 %u 次。\n", m->age,
                     m->period_ticks, distance_to_end(m));
        if (m->flash_ticks) task_write(&r, "闪烁阈值 %d；相位每 %u 拍切换。\n", v[R_FLASH_AT], m->flash_ticks);
        if (v[R_AUX_DAC]) {
            if (m->sample_valid) task_write(&r, "DAC %s最新样点 %02XH。\n", wave_names[m->wave], m->sample);
            else task_write(&r, "DAC %s等待第一个运行节拍。\n", wave_names[m->wave]);
        }
        break;
    case TASK_SWITCH:
        task_write(&r, "PA %02XH → PB %02XH。输入开关即可观察。\n", m->input, m->input);
        break;
    case TASK_LED:
        task_write(&r, "当前灯位 D%u · PB %02XH。\n", m->position, 1u << m->position);
        break;
    case TASK_SCROLL:
        scroll_display(m, digits);
        task_write(&r, "数码管可见位 [%s]（X1～X6）。\n", digits);
        break;
    case TASK_ADC_LED:
    case TASK_ADC_DISPLAY:
        task_write(&r, "ADC 输入 %u。%s\n", m->input, m->adc_busy ? "等待转换完成。" : "");
        if (!m->sample_valid) task_write(&r, "等待读取第一份采样结果。\n");
        else if (v[R_KIND] == TASK_ADC_LED) task_write(&r, "PB %02XH。\n", m->blank ? 0u : m->sample);
        else if (m->blank) task_write(&r, "数码管熄灭。\n");
        else task_write(&r, "数码管 [%03u   ]。\n", m->sample);
        break;
    case TASK_DAC:
        task_write(&r, "当前波形 %s。\n", wave_names[m->wave]);
        if (m->sample_valid) task_write(&r, "最新样点 %02XH。\n", m->sample);
        break;
    case TASK_SRAM:
        last = (unsigned)v[R_MEM_COUNT] - 1u;
        task_write(&r, "预计写入并回读 %d 个字。\n", v[R_MEM_COUNT]);
        task_write(&r, "8000:%04X 写 %04XH，末字 8000:%04X 写 %04XH。\n",
                     (unsigned)v[R_MEM_ADDR], sram_word(v, 0),
                     (unsigned)v[R_MEM_ADDR] + 2u * last, sram_word(v, last));
        task_write(&r, "模拟成功时状态为 1，程序停在 INT 3。\n");
        break;
    }
    if (m->base_ms) task_write(&r, "每拍设定 %u ms；CLK0 18.432 kHz，初值 %u（%.3f ms）。\n",
                                 m->base_ms, m->reload, m->reload / 18.432);
    else if (v[R_KIND] == TASK_DAC) task_write(&r, "推进一次表示主循环输出一个样点。\n");
    if (v[R_TRIGGER] == TASK_KK1 || v[R_TRIGGER] == TASK_KK2)
        task_write(&r, "单脉冲来源为 KK%d。\n", v[R_TRIGGER]);
    task_write(&r, "以下是规则推演。汇编后的程序与实验箱分别验证。\n\n");
    if (m->event_count > TASK_MODEL_HISTORY) task_write(&r, "最近 %u 条事件\n", TASK_MODEL_HISTORY);
    for (i = 0; i < m->log_size; ++i) {
        index = (m->log_next + TASK_MODEL_HISTORY - m->log_size + i) % TASK_MODEL_HISTORY;
        task_write(&r, "%s\n", m->log[index]);
    }
    return !r.ok ? "显示缓冲区不足。请缩短输出。": NULL;
}

static void describe_setup(TaskWriter *r, const Project *p, unsigned module_mask)
{
    static const int modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *const devices[] = {"8255", "8254", "ADC0809", "DAC"};
    static const char *const signal_names[] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    int routes[4], i;
    routes[0] = module_mask & (1u << M_PIT) ? p->wire.pit_irq : 0;
    routes[1] = module_mask & (1u << M_ADC) ? p->wire.adc_irq : 0;
    routes[2] = p->wire.kk1_irq;
    routes[3] = p->wire.kk2_irq;
    task_write(r, "上电前核对当前工程\n");
    for (i = 0; i < 4; ++i) {
        if (module_mask & (1u << modules[i]))
            task_write(r, "• %s CS → IOY%d，基址 %04XH。\n", devices[i], p->io[i],
                         (unsigned)(0x600 + 0x40 * p->io[i]));
    }
    if (module_mask & (1u << M_PPI)) task_write(r, "• 8255 控制字 %02XH。\n", (unsigned)p->ppi);
    if (module_mask & (1u << M_PIT)) {
        task_write(r, "• CLK0 使用 %s，确认 GATE0 有效，OUT0 接中断。\n",
                     p->wire.pit_clock == 0 ? "板载 18.432 kHz" :
                     p->wire.pit_clock == 1 ? "KK1+" : "KK2+");
    }
    if (module_mask & (1u << M_PIC)) {
        for (i = 0; i < 4; ++i) {
            if (routes[i] == 6 || routes[i] == 7) task_write(r, "• %s → MIR%d。\n", signal_names[i], routes[i]);
        }
        task_write(r, "• 8259 放行 %s%s。\n", p->irq & 1u ? "MIR6 " : "", p->irq & 2u ? "MIR7" : "");
    }
    if (module_mask & (1u << M_SEG)) task_write(r, "• PA0～PA5 接位选，PB0～PB7 接段选。\n");
    if (module_mask & (1u << M_KEY)) task_write(r, "• PC0～PC3 接键盘行，核对列扫描。\n");
    if (module_mask & (1u << M_ADC_POLL)) task_write(r, "• EOC 接 PA7，PA 配置为输入。\n");
    if (module_mask & (1u << M_SRAM)) task_write(r, "• SRAM CS 接 MY0，检查 8000 段。\n");
    task_write(r, "\n");
}

static void timer_accept(TaskWriter *r, const int *v, unsigned tick, unsigned reload)
{
    char start[12], end[12], reset[12];
    unsigned step = 3;
    render_time(v, (unsigned)v[R_FIRST], start);
    render_time(v, (unsigned)v[R_LAST], end);
    render_time(v, v[R_RESET] == 1 ? 0u : (unsigned)v[R_FIRST], reset);
    if (v[R_START_KEY] >= 0) {
        task_write(r, "1. 运行后显示 %s。按 %c 启动，观察数值向 %s 更新。\n",
                     start, key_names[v[R_START_KEY]], end);
    } else task_write(r, "1. 自动启动后显示 %s，观察数值向 %s 更新。\n", start, end);
    task_write(r, "2. 8254 每 %.3f ms 产生一拍（初值 %u）。累计 %u 拍%s 1。\n",
                 reload / 18.432, reload, (unsigned)v[R_MS] / tick, v[R_KIND] == TASK_DOWN ? "减" : "加");
    if (v[R_PAUSE_KEY] >= 0) task_write(r, "%u. 运行中按 %c，等两次更新时间，数字应保持。再次按 %c 继续，核对%s。\n",
                  step++, key_names[v[R_PAUSE_KEY]], key_names[v[R_PAUSE_KEY]],
                  v[R_KEEP_PHASE] ? "已累计节拍保留" : "本次更新时间重新累计");
    if (v[R_FLASH_AT] >= 0) task_write(r, "%u. 距终点剩 %d 次更新以内时，掩码 %02XH 对应的 X 位每 %d ms 切换亮灭。\n",
                                        step++, v[R_FLASH_AT], (unsigned)v[R_FLASH_MASK], v[R_FLASH_MS]);
    task_write(r, "%u. 到达 %s 后%s。\n", step++, end, v[R_FINISH] ? "清屏" : "保持终值");
    if (v[R_RESET_KEY] >= 0) {
        task_write(r, "%u. 在临近到时处按 %c。按键与节拍同轮读取时优先复位，%s%s。\n", step++, key_names[v[R_RESET_KEY]],
                    v[R_RESET] == 2 ? "清屏等待" : "显示 ", v[R_RESET] == 2 ? "" : reset);
    }
    if (v[R_AUX_DAC]) task_write(r, "%u. 计时期间观察 DAC 的%s样点变化，暂停后样点保持。\n",
                                 step, wave_names[v[R_WAVE]]);
}

static void show_action(TaskWriter *r, const int *v)
{
    if (v[R_TRIGGER] == TASK_CLOCK) task_write(r, "等待 %d ms 的计时事件", v[R_MS]);
    else if (v[R_TRIGGER] == TASK_KEY) {
        if (v[R_START_KEY] < 0) task_write(r, "按任意一个新键");
        else task_write(r, "按 %c 键", key_names[v[R_START_KEY]]);
    } else task_write(r, "给 KK%d+ 一个完整脉冲", v[R_TRIGGER]);
}

static void expected_steps(TaskWriter *r, const int *v, unsigned tick, unsigned reload)
{
    const char *method;
    unsigned last;
    if (is_timer(v[R_KIND])) {
        timer_accept(r, v, tick, reload);
    } else if (v[R_KIND] == TASK_SWITCH) {
        task_write(r, "1. 拨动 PA0 与 PA7 的开关，核对 PB0 与 PB7 对应的 LED 跟随。\n");
        task_write(r, "2. 再尝试 00H、55H 和 FFH，确认各位方向和高低电平。\n");
    } else if (v[R_KIND] == TASK_LED || v[R_KIND] == TASK_SCROLL) {
        if (v[R_KIND] == TASK_LED) {
            task_write(r, "1. 初始点亮 D%d，目标 D%d。\n2. ", v[R_FIRST], v[R_LAST]);
            show_action(r, v);
            task_write(r, "，亮位向%s移动 %d 位。\n", v[R_RIGHT] ? "低位" : "高位", v[R_STEP]);
        } else {
            task_write(r, "1. %0*u 从%s一端开始显示。\n2. ", v[R_DIGIT_LEN], (unsigned)v[R_DIGITS],
                         v[R_RIGHT] ? "X1" : "X6");
            show_action(r, v);
            task_write(r, "，内容%s移 %d 位。\n", v[R_RIGHT] ? "右" : "左", v[R_STEP]);
        }
        task_write(r, "3. 到终点后再送一次输入，核对%s。\n", v[R_WRAP] ? "循环回起点或循环移位" : "保持终点");
    } else if (is_adc(v[R_KIND])) {
        method = v[R_ADC_WAIT] == TASK_ADC_DELAY ? "软件延时" :
                 v[R_ADC_WAIT] == TASK_ADC_POLL ? "查询 PA7" : "EOC 中断";
        task_write(r, "1. 旋转 ADJ，核对%s对应 0～255 的采样变化。当前方式为%s。\n",
                     v[R_KIND] == TASK_ADC_LED ? "PB 各位 LED" : "数码管左三位", method);
        if (v[R_MS]) task_write(r, "2. 约每 %d ms 启动一次采样，观察低值和高值变化。\n", v[R_MS]);
        if (v[R_THRESHOLD] >= 0) task_write(r, "3. 分别将采样调到 %d 两侧和阈值处，核对%s。\n",
              v[R_THRESHOLD], v[R_ADC_ACTION] == 0 ? "低于阈值时熄灭" :
              v[R_ADC_ACTION] == 1 ? "达到阈值时熄灭" : "超过阈值时钳位");
    } else if (v[R_KIND] == TASK_DAC) {
        task_write(r, "1. 用示波器观察 DAC OUT，核对起始%s。\n", wave_names[v[R_WAVE]]);
        if (v[R_MS]) task_write(r, "2. 观察样点间隔是否接近 %.3f ms。\n", reload / 18.432);
        if (v[R_WAVE_KEY] >= 0)
            task_write(r, "3. 按 %c 切换，检查四种波形循环。\n", key_names[v[R_WAVE_KEY]]);
        if (v[R_TRIGGER] == TASK_KK1 || v[R_TRIGGER] == TASK_KK2)
            task_write(r, "3. 给 KK%d+ 单脉冲，检查四种波形循环。\n", v[R_TRIGGER]);
    } else if (v[R_KIND] == TASK_SRAM) {
        last = (unsigned)v[R_MEM_COUNT] - 1u;
        task_write(r, "1. 运行到 INT 3，查看 8000:%04X 起的 %d 个字。\n",
                     (unsigned)v[R_MEM_ADDR], v[R_MEM_COUNT]);
        task_write(r, "2. 第一个字应为 %04XH，末字应为 %04XH。\n", sram_word(v, 0), sram_word(v, last));
        task_write(r, "3. 检查 Q_SRAM_OK。成功为 1，若为 2，则查 Q_SRAM_FAIL、Q_SRAM_EXPECT 与 Q_SRAM_ACTUAL。\n");
    }
}

const char *task_accept(const TaskSpec *s, const Project *p, char *out, size_t cap)
{
    TaskWriter r;
    AsmConfig cfg;
    unsigned tick, reload, mask;
    const char *error;
    char wiring[16384];
    int i;
    if (!out || !cap) return "验收报告缓冲区不足。";
    *out = '\0';
    if (!s || !p) return "请先确认规则并生成工程。";
    error = task_validate(s);
    if (error) return error;
    error = task_tick(s, &tick, &reload);
    if (error) return error;
    task_writer_init(&r, out, cap);
    task_write(&r, "%s · TDX 与实验箱验收\n", task_name(s->v[R_KIND]));
    task_write(&r, "在 TDX 打开生成的 ASM，依次汇编、链接、下载、运行。以下为题目规则预期，实测结果另记。\n\n");
    task_config(p, &cfg);
    mask = asm_expand(p->mask);
    error = wire_build(&cfg, &p->wire, wiring, sizeof(wiring));
    if (error) task_write(&r, "先核对配线设置。%s\n\n", error);
    else describe_setup(&r, p, mask);
    if (tick && (mask & (1u << M_PIT)) && p->wire.pit_clock != 0) {
        task_write(&r, "当前用单脉冲驱动 CLK0，每个定时事件需累计 %u 个脉冲。以下毫秒值按题目的板载时钟配置计算。\n\n",
                   reload);
    }
    if (p->task.active) {
        for (i = 0; i < 3; ++i) if (strcmp(p->code[i], p->task.base[i]) != 0) break;
        if (i != 3) task_write(&r, "工程含手工修改，现场逐项核对以下规则对应的操作。\n\n");
    }
    task_write(&r, "上箱操作与预期\n");
    expected_steps(&r, s->v, tick, reload);
    task_write(&r, "\n现场记录\n");
    task_write(&r, "□ TDX 汇编与链接　□ 下载运行　□ 台上配线　□ 上述输入与输出\n");
    return !r.ok ? "验收报告缓冲区不足。": NULL;
}

static void step_input(TaskModel *m, unsigned count)
{
    const int *v = m->spec.v;
    unsigned i;
    switch (v[R_KIND]) {
    case TASK_UP:
    case TASK_DOWN:
        for (i = 0; i < count && m->phase == TASK_PHASE_RUNNING; ++i) timer_tick(m);
        record(m, "推进 %u 拍，%s。", count, phase_names[m->phase]);
        break;
    case TASK_LED:
    case TASK_SCROLL:
        for (i = 0; i < count; ++i) digital_event(m);
        record(m, "收到 %u 个推进事件。", count);
        break;
    case TASK_ADC_LED:
    case TASK_ADC_DISPLAY:
        for (i = 0; i < count; ++i) adc_period(m);
        break;
    case TASK_DAC:
        for (i = 0; i < count; ++i) m->sample = wave_sample(m);
        m->sample_valid = 1;
        record(m, "输出 %u 个%s样点，最后一个为 %02XH。", count, wave_names[m->wave], m->sample);
        break;
    }
}

const char *task_model_input(TaskModel *m, int action, unsigned value)
{
    const int *v;
    int kind;
    if (!m || !m->ready) return "请先初始化题目模型。";
    v = m->spec.v;
    kind = v[R_KIND];
    if (action == TASK_INPUT_KEY) {
        if (value > 15u) return "键码应为 0～F。";
        if (is_timer(kind)) timer_key(m, (int)value);
        else if ((kind == TASK_LED || kind == TASK_SCROLL) && v[R_TRIGGER] == TASK_KEY) {
            if (v[R_START_KEY] < 0 || value == (unsigned)v[R_START_KEY]) step_input(m, 1);
            else record(m, "按 %X → 保持原样。", value);
        } else if (kind == TASK_DAC && v[R_WAVE_KEY] >= 0) {
            if (value == (unsigned)v[R_WAVE_KEY]) {
                m->wave = (m->wave + 1u) % 4u;
                record(m, "按 %X → 切换到%s。", value, wave_names[m->wave]);
            } else record(m, "按 %X → 保持当前波形。", value);
        } else return "此题型使用的输入方式可在报告中查看。";
    } else if (action == TASK_INPUT_ADC || action == TASK_INPUT_SWITCH) {
        if (value > 255u) return "输入值应为 0～255。";
        if (action == TASK_INPUT_ADC && is_adc(kind)) adc_input(m, value);
        else if (action == TASK_INPUT_SWITCH && kind == TASK_SWITCH) {
            m->input = value;
            record(m, "PA 输入 %02XH → PB 输出 %02XH。", value, value);
        } else return "请选择这个题型对应的输入。";
    } else if (action == TASK_INPUT_TICKS || action == TASK_INPUT_KK) {
        if (!value || value > TASK_MODEL_MAX_TICKS) return "推进次数应为 1～1000。";
        if (action == TASK_INPUT_KK) {
            if (v[R_TRIGGER] != TASK_KK1 && v[R_TRIGGER] != TASK_KK2)
                return "该题未配置 KK1／KK2 输入。";
            if (kind == TASK_LED || kind == TASK_SCROLL) step_input(m, value);
            else if (kind == TASK_DAC) {
                m->wave = (m->wave + value) % 4u;
                record(m, "KK%d 输入 %u 个脉冲 → 切换到%s。", v[R_TRIGGER], value, wave_names[m->wave]);
            } else return "该题未配置单脉冲动作。";
        } else {
            if ((kind == TASK_LED || kind == TASK_SCROLL) && v[R_TRIGGER] != TASK_CLOCK)
                return "该题使用按键或 KK 单脉冲推进。";
            if (kind == TASK_SWITCH || kind == TASK_SRAM)
                return "该题没有周期性动作。";
            if (is_adc(kind) && !v[R_MS]) return "该题持续采样，请用 ADC 输入推进转换。";
            step_input(m, value);
        }
    } else return "请选择有效的模型输入。";
    return NULL;
}
