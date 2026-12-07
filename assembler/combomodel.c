#include "combomodel.h"
#include "comboruntimestate.h"
#include "comboarith.h"
#include "combocompare.h"
#include "combo_examples.h"
#include "comboclocks.h"
#include "combodisplayforms.h"
#include "combovars.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *const waves[] = {"锯齿波", "方波", "三角波", "阶梯波"};
static const char *const phases[] = {"待机", "运行", "暂停", "到时"};
static const char digits_hex[] = "0123456789ABCDEF";
enum { SRAM_IDLE, SRAM_WRITING, SRAM_READING };

static void record(ComboModel *m, const char *format, ...)
{
    char *line = m->log[m->log_next];
    int prefix = sprintf(line, "%04lu  ", ++m->event_count);
    size_t remaining = sizeof(m->log[0]) - (size_t)prefix;
    va_list args;
    va_start(args, format);
#ifdef _WIN32
    _vsnprintf(line + prefix, remaining, format, args);
#else
    vsnprintf(line + prefix, remaining, format, args);
#endif
    va_end(args);
    line[sizeof(m->log[0]) - 1u] = '\0';
    m->log_next = (m->log_next + 1u) % COMBO_MODEL_HISTORY;
    if (m->log_size < COMBO_MODEL_HISTORY) ++m->log_size;
}

static int runtime_met(const ComboModel *model, int condition, int argument)
{
    const ComboPeriodicSlot *periodic;
    unsigned number, state, index;
    int negate, matches;
    if (!combo_runtime_state_unpack(condition, argument, &number, &state, &negate)) return 0;
    index = number - 1u;
    if (condition == CC_PERIODIC_STATE) {
        periodic = &model->periodic.slot[index];
        matches = state == COMBO_RUNTIME_PERIOD_PHASE ? periodic->phase != 0u : periodic->status == state;
    } else if (state == COMBO_RUNTIME_DELAY_PHASE) matches = (model->delays.phase & (1u << index)) != 0u;
    else matches = (model->delays.left[index] != 0u) == (state == COMBO_RUNTIME_DELAY_ACTIVE);
    return matches != negate;
}

static int condition_met(const ComboModel *m, int condition, unsigned arg)
{
    unsigned last, distance;
    switch (condition) {
    case CC_ALWAYS: return 1;
    case CC_RUNNING: return m->running == COMBO_TIMER_RUNNING;
    case CC_PAUSED: return m->running == COMBO_TIMER_PAUSED;
    case CC_ADC_GE: return m->adc_valid && m->adc >= arg;
    case CC_ADC_LT: return m->adc_valid && m->adc < arg;
    case CC_TIME_GE: return m->timer >= arg;
    case CC_TIME_LE: return m->timer <= arg;
    case CC_TIME_LEFT_LE:
    case CC_TIME_LEFT_GE:
        last = (unsigned)m->spec.timer_last;
        distance = m->timer >= last ? m->timer - last : last - m->timer;
        return condition == CC_TIME_LEFT_LE ? distance <= arg : distance >= arg;
    case CC_VALUE_GE: return m->value >= arg;
    case CC_VALUE_LT: return m->value < arg;
    case CC_FLAG_SET: return m->flag;
    case CC_FLAG_CLEAR: return !m->flag;
    case CC_SW_MASK: return (m->switches & arg) == arg;
    case CC_SRAM_OK: return m->sram_verify_status == 1u;
    case CC_SRAM_BAD: return m->sram_verify_status == 2u;
    case CC_ADC_VALID: return m->adc_valid;
    case CC_ADC_BUSY: return m->adc_busy;
    case CC_ADC_FAILED: return m->adc_timeout;
    case CC_ADC_BATCH_ACTIVE: return m->adc_batch.target != 0u;
    case CC_COMPARE_OPERANDS: return combo_compare_matches((int)arg, m->values, m->adc_valid, m->adc);
    case CC_PERIODIC_STATE: case CC_DELAY_STATE: return runtime_met(m, condition, (int)arg);
    case CC_TIMER_IDLE: return m->running == COMBO_TIMER_IDLE;
    case CC_TIMER_DONE: return m->running == COMBO_TIMER_DONE;
    case CC_SW_CLEAR: return (m->switches & arg) == 0u;
    case CC_KEY_IS: return m->last_key == arg;
    case CC_LED_MASK: return (m->led & arg) == arg;
    case CC_VALUE_EQ: return m->value == arg;
    case CC_VALUE_NE: return m->value != arg;
    case CC_DISPLAY_FROZEN: return m->freeze;
    case CC_SRAM_BUSY: return m->sram_phase != SRAM_IDLE;
    case CC_DAC_WAVE: return m->wave_selected == arg;
    case CC_VAR_EQ: return m->values[(arg >> 16) - 1] == (arg & 65535u);
    case CC_VAR_NE: return m->values[(arg >> 16) - 1] != (arg & 65535u);
    case CC_VAR_GE: return m->values[(arg >> 16) - 1] >= (arg & 65535u);
    case CC_VAR_LT: return m->values[(arg >> 16) - 1] < (arg & 65535u);
    case CC_CLOCK_RUNNING: return m->clock_states[arg - 2] == COMBO_TIMER_RUNNING;
    case CC_CLOCK_PAUSED: return m->clock_states[arg - 2] == COMBO_TIMER_PAUSED;
    case CC_CLOCK_DONE: return m->clock_states[arg - 2] == COMBO_TIMER_DONE;
    }
    return 0;
}

static void show_slots(ComboModel *m, unsigned value, unsigned start,
                       unsigned width, unsigned radix)
{
    if (m->freeze) return;
    while (width > 0) {
        --width;
        if (!(m->zone_frozen & (1u << (start + width))))
            m->digits[start + width] = digits_hex[value % radix];
        value /= radix;
    }
}

static void clear_display(ComboModel *m)
{
    unsigned i;
    if (m->freeze) return;
    for (i = 0; i < 6; i++)
        if (!(m->zone_frozen & (1u << i))) m->digits[i] = ' ';
}

static void show_number(ComboModel *m, unsigned value, unsigned width)
{
    if (m->freeze) return;
    clear_display(m);
    show_slots(m, value, 0, width, 10u);
}

static unsigned packed_time(const ComboModel *m)
{
    return (m->timer / 60u) * 100u + m->timer % 60u;
}

static void show_time(ComboModel *m)
{
    show_number(m, packed_time(m), 4u);
}

static void shift_display(ComboModel *m, int steps, int wrap)
{
    char digits[7];
    int i, from;
    if (m->freeze) return;
    for (i = 0; i < 6; ++i) {
        from = i - steps;
        if (wrap) from = (from + 6) % 6;
        if (m->zone_frozen & (1u << i)) digits[i] = m->digits[i];
        else digits[i] = from >= 0 && from < 6 ? m->digits[from] : ' ';
    }
    digits[6] = '\0';
    memcpy(m->digits, digits, sizeof(digits));
}

static void timer_step(ComboModel *m)
{
    unsigned last = (unsigned)m->spec.timer_last;
    if (m->running != COMBO_TIMER_RUNNING) return;
    if (m->timer < last) ++m->timer;
    else if (m->timer > last) --m->timer;
    if (m->timer == last) {
        m->running = COMBO_TIMER_DONE;
        m->done_timer = 1;
    }
}

static unsigned rotate_led(unsigned led, int count)
{
    unsigned steps = (unsigned)(count > 0 ? count : -count) % 8u;
    if (!steps) return led;
    if (count > 0) return ((led << steps) | (led >> (8u - steps))) & 0xFFu;
    return ((led >> steps) | (led << (8u - steps))) & 0xFFu;
}

static unsigned adjusted_word(unsigned value, int delta)
{
    long result = (long)value + (long)delta;
    if (result < 0) return 0u;
    if (result > 65535L) return 65535u;
    return (unsigned)result;
}

static unsigned dac_step(ComboModel *m, unsigned wave)
{
    static const unsigned lengths[] = {256u, 2u, 510u, 6u};
    unsigned pos = m->wave_position[wave];
    m->wave_position[wave] = (pos + 1u) % lengths[wave];
    switch (wave) {
    case 0: return pos;
    case 1: return pos * 255u;
    case 2: return pos < 256u ? pos : 510u - pos;
    }
    return pos * 51u;
}

static unsigned sram_word(unsigned pattern, unsigned index)
{
    if (pattern == 1u) return index & 1u ? 0xAA55u : 0x55AAu;
    if (pattern == 2u) return 0xFFFFu;
    return index;
}

static void count_event(ComboCount *counter);

static void sram_write_note(ComboModel *m, unsigned address, unsigned width, unsigned value)
{
    ComboSramHistory *history = &m->sram_history;
    m->sram_write_addr = address;
    m->sram_write_width = width;
    m->sram_write_word = width == 1u ? value & 0xFFu : value & 0xFFFFu;
    m->sram_written = 1;
    m->sram_write_from_verify = 0;
    if (history->writes.count < COMBO_MODEL_SRAM_HISTORY) {
        ComboSramWrite *entry = &history->first[history->writes.count];
        entry->offset = (unsigned short)address;
        entry->width = (unsigned char)width;
        entry->value = (unsigned short)m->sram_write_word;
    }
    count_event(&history->writes);
}

static unsigned sram_word_address(const ComboModel *m, unsigned index)
{
    return (unsigned)m->spec.sram_offset + index * 2u;
}

static void sram_write(ComboModel *m, unsigned index, unsigned value)
{
    unsigned address = sram_word_address(m, index);
    combo_sram_write(m->sram_memory, address, 2u, value);
    sram_write_note(m, address, 2u, value);
}

static void sram_record(ComboModel *m, const ComboRule *row)
{
    ComboSramAccess access;
    unsigned value, address, slot;
    if (combo_sram_record_access(&m->plan.records, row->action, row->arg, row->extra, &access)) return;
    if (row->action == CA_SRAM_RECORD_REWIND) combo_sram_valid_rewind(&m->sram_valid, access.record);
    slot = access.value_slot;
    value = slot == COMBO_SRAM_VALUE_ADC ? m->adc : slot ? m->values[slot - 1u] : m->value;
    if (!combo_sram_record_run(&m->plan.records, &m->records, &access, m->sram_memory,
                              &value, m->adc_valid, &address)) return;
    if (row->action == CA_SRAM_RECORD_LOAD || row->action == CA_SRAM_RECORD_NEXT) {
        if (slot) m->values[slot - 1u] = value;
        else m->value = value;
    } else {
        if (m->plan.sram_sparse.tracked & (1u << (access.record - 1u)))
            combo_sram_valid_mark(&m->sram_valid, access.record, address);
        sram_write_note(m, address, m->plan.records.record[access.record - 1u].width, value);
    }
}

static void sram_indexed(ComboModel *m, const ComboRule *row)
{
    ComboSramIndexedAccess access;
    unsigned value, address, slot, index;
    int result;
    if (combo_sram_indexed_access(&m->plan.records, row->action - CA_SRAM_RECORD_LOAD_VAR,
                                 row->arg, row->extra, &access)) return;
    slot = access.value_slot;
    index = access.index_slot ? m->values[access.index_slot - 1u] : 0;
    value = slot == COMBO_SRAM_VALUE_ADC ? m->adc : slot ? m->values[slot - 1u] : m->value;
    result = combo_sram_indexed_run(&m->plan.records, &m->plan.sram_sparse, &m->sram_valid, &m->records,
                                    &access, m->sram_memory, index, &value, m->adc_valid, &address);
    if (result == COMBO_SRAM_READ || result == COMBO_SRAM_COUNTED) {
        if (slot) m->values[slot - 1u] = value;
        else m->value = value;
    } else if (result == COMBO_SRAM_WRITTEN) {
        sram_write_note(m, address, m->plan.records.record[access.record - 1u].width, value);
    }
}

static void sram_capture(ComboModel *m, const ComboRule *row)
{
    ComboSramCapture access;
    ComboSramCaptureResult result;
    unsigned values[COMBO_SRAM_VALUE_ADC + 1u], i;
    if (combo_sram_capture_access(&m->plan.records, row->arg, row->extra, &access)) return;
    values[0] = m->value;
    memcpy(values + 1, m->values, sizeof(m->values));
    values[COMBO_SRAM_VALUE_ADC] = m->adc;
    if (!combo_sram_capture_run(&m->plan.records, &m->plan.sram_sparse, &m->sram_valid,
                                &access, values, m->adc_valid, m->sram_memory, &result)) return;
    if (access.advance) m->values[access.index_slot - 1u] = result.next_index;
    for (i = 0; i < result.write_count; ++i) {
        const ComboSramWrite *entry = &result.writes[i];
        sram_write_note(m, entry->offset, entry->width, entry->value);
    }
}

static void sram_group_read(ComboModel *m, const ComboRule *row)
{
    ComboSramGroupRead access;
    unsigned values[COMBO_VAR_LIMIT + 1u];
    if (combo_sram_group_read_access(&m->plan.records, row->arg, row->extra, &access)) return;
    values[0] = m->value;
    memcpy(values + 1, m->values, sizeof(m->values));
    if (!combo_sram_group_read_run(&m->plan.records, &m->sram_valid, &access, values, m->sram_memory)) return;
    m->value = values[0];
    memcpy(m->values, values + 1, sizeof(m->values));
}

static void sram_flush(ComboModel *m)
{
    if (!m->sram_pending_log) return;
    m->sram_pending_log = 0;
    sram_write(m, m->sram_cursor, m->sram_pending_adc);
    m->sram_cursor = (m->sram_cursor + 1u) % (unsigned)m->spec.sram_words;
}

static void sram_log(ComboModel *m, unsigned value)
{
    if (m->sram_phase != SRAM_IDLE) {
        m->sram_pending_log = 1;
        m->sram_pending_adc = value;
    } else {
        sram_flush(m);
        sram_write(m, m->sram_cursor, value);
        m->sram_cursor = (m->sram_cursor + 1u) % (unsigned)m->spec.sram_words;
    }
}

static void sram_start(ComboModel *m, unsigned pattern)
{
    if (m->sram_phase != SRAM_IDLE) return;
    m->sram_verify_pattern = pattern;
    m->sram_verify_status = 0;
    m->sram_index = 0;
    m->sram_cursor = 0;
    m->sram_phase = SRAM_WRITING;
    m->sram_expected = 0;
    m->sram_actual = 0;
    m->done_sram = 0;
}

static void sram_step(ComboModel *m)
{
    unsigned words, offset, expected, actual;
    if (m->sram_phase == SRAM_IDLE) {
        sram_flush(m);
        return;
    }
    words = (unsigned)m->spec.sram_words;
    expected = sram_word(m->sram_verify_pattern, m->sram_index);
    if (m->sram_phase == SRAM_WRITING) {
        sram_write(m, m->sram_index, expected);
        m->sram_write_from_verify = 1;
        if (++m->sram_index == words) {
            m->sram_index = 0;
            m->sram_phase = SRAM_READING;
        }
        return;
    }
    offset = sram_word_address(m, m->sram_index);
    actual = combo_sram_read(m->sram_memory, offset, 2u);
    if (m->sram_failure_armed && offset == m->sram_failure_at) {
        actual ^= 1u;
        m->sram_failure_armed = 0;
    }
    if (actual != expected) {
        m->sram_verify_status = 2;
        m->sram_expected = expected;
        m->sram_actual = actual;
        record(m, "SRAM 8000:%04X 回读值 %04XH，期望 %04XH。", offset, actual, expected);
    } else if (++m->sram_index == words) {
        m->sram_verify_status = 1;
        record(m, "SRAM 已回读 %u 个字，校验通过。", words);
    } else return;
    m->done_sram = 1;
    m->sram_phase = SRAM_IDLE;
}

static void adc_start(ComboModel *m)
{
    if (m->adc_busy || m->adc_time.hold) return;
    if (m->plan.adc_timeout_ticks) {
        if (!combo_adc_time_arm(&m->adc_time, m->plan.adc_timeout_ticks)) return;
        combo_adc_time_sync(&m->adc_time, m->frame_old_tick);
    }
    ++m->adc_epoch;
    m->adc_busy = 1;
    if (m->plan.adc_bands.managed) combo_adc_band_begin(&m->adc_bands);
    if (m->plan.adc_batch_sessions) combo_adc_batch_begin(&m->adc_batch, m->adc_bands.eligible);
    m->adc_timeout = 0;
    if (m->spec.adc_mode == 0)
        m->adc_delay = m->plan.reload >= 19u ? 3u : 4u;
    if (m->spec.adc_mode != 0 && !m->plan.adc_timeout_ticks)
        m->adc_polls = m->spec.adc_mode == 1 ? 4096u : 65535u;
}

static void adc_complete(ComboModel *m)
{
    if (!m->adc_busy) return;
    m->adc = m->analog_input;
    m->adc_valid = 1;
    m->adc_busy = 0;
    m->adc_delay = 0;
    m->adc_polls = 0;
    m->adc_timeout = 0;
    m->done_adc = 1;
    if (m->plan.adc_bands.count) combo_adc_band_capture(&m->plan.adc_bands, &m->adc_bands, m->adc);
    if (m->plan.adc_batch) combo_adc_batch_capture(&m->adc_batch, m->adc);
    if (m->plan.adc_timeout_ticks) combo_adc_time_stop(&m->adc_time);
    record(m, "ADC 完成，采样 %u（%02XH）。", m->adc, m->adc);
}

static void adc_evidence(ComboModel *m)
{
    int stale = 0;
    if (m->plan.adc_guard) {
        if (m->spec.adc_mode == 2)
            stale = combo_adc_time_observe(&m->adc_time, COMBO_ADC_TIME_EOC_IRQ);
        else {
            stale = combo_adc_time_observe(&m->adc_time, COMBO_ADC_TIME_PA7_LOW);
            combo_adc_time_observe(&m->adc_time, COMBO_ADC_TIME_PA7_HIGH);
        }
    }
    if (stale) record(m, "丢弃上一轮转换迟到的 EOC。");
    else adc_complete(m);
}

static void adc_expire(ComboModel *m)
{
    m->adc_batch.in_flight = 0;
    if (m->adc_busy && (m->plan.adc_bands.confirmation || m->plan.adc_bands.managed))
        combo_adc_band_break(&m->plan.adc_bands, &m->adc_bands);
    if (m->plan.adc_guard && !m->plan.adc_timeout_ticks)
        combo_adc_time_abandon(&m->adc_time, m->spec.adc_mode, m->adc_busy);
    m->adc_busy = 0;
    m->adc_timeout = 1;
    m->done_adc_timeout = 1;
    record(m, "%s等待超时，保留上一份采样。",
           m->spec.adc_mode == 1 ? "PA7 查询" : "EOC 中断");
}

static void reset_clock(ComboModel *m, unsigned id, int running)
{
    unsigned index = id - 2;
    int first, last;
    combo_clock_range(&m->spec, (int)id, &first, &last);
    m->clock_values[index] = (unsigned)first;
    m->clock_ticks[index] = 1000u / m->plan.tick_ms;
    m->clock_states[index] = running ? COMBO_TIMER_RUNNING : COMBO_TIMER_IDLE;
    m->clock_pending &= ~(1u << index);
}

static void pit_wave(ComboModel *m, unsigned ms)
{
    const unsigned reload = combo_pit_reload(ms);
    m->pit_wave_ms = ms;
    m->pit_wave_reload = reload;
    if (m->pit_wave_writes < COMBO_MODEL_PIT_HISTORY)
        m->pit_wave_history[m->pit_wave_writes] = (unsigned short)reload;
    if (m->pit_wave_writes < UINT_MAX) ++m->pit_wave_writes;
    record(m, "8254 OUT0 重装 %04XH，目标周期 %u ms。", reload, ms);
}

static void count_event(ComboCount *counter)
{
    if (counter->count == UINT_MAX) counter->overflow = 1;
    else ++counter->count;
}

static void history_write(ComboOutputHistory *history, unsigned value)
{
    if (history->writes.count < COMBO_MODEL_OUTPUT_HISTORY)
        history->bytes[history->writes.count] = (unsigned char)value;
    count_event(&history->writes);
}

static void model_led_write(ComboModel *m, unsigned value)
{
    m->led = value;
    history_write(&m->led_history, value);
}

static void model_dac_write(ComboModel *m, unsigned value)
{
    m->dac = value;
    m->dac_valid = 1;
    history_write(&m->dac_history, value);
}

static void apply_action(ComboModel *m, const ComboRule *r, int index)
{
    int start, width, radix = 10;
    unsigned arg = (unsigned)r->arg;
    unsigned result, value;
    switch (r->action) {
    case CA_TIMER_START:
    case CA_TIMER_RESET:
        m->timer = (unsigned)m->spec.timer_first;
        m->running = r->action == CA_TIMER_START ? COMBO_TIMER_RUNNING : COMBO_TIMER_IDLE;
        m->done_timer = 0;
        ++m->timer_epoch;
        break;
    case CA_TIMER_PAUSE:
        if (m->running == COMBO_TIMER_RUNNING) m->running = COMBO_TIMER_PAUSED;
        else if (m->running == COMBO_TIMER_PAUSED) {
            m->running = COMBO_TIMER_RUNNING;
            ++m->timer_phase;
        }
        break;
    case CA_TIMER_STOP:
        if (m->running == COMBO_TIMER_RUNNING || m->running == COMBO_TIMER_PAUSED) {
            m->running = COMBO_TIMER_DONE;
            m->done_timer = r->arg;
        }
        break;
    case CA_TIMER_STEP: timer_step(m); break;
    case CA_ADC_START: adc_start(m); break;
    case CA_ADC_CANCEL:
        m->adc_batch.in_flight = 0;
        if (m->adc_busy && (m->plan.adc_bands.confirmation || m->plan.adc_bands.managed))
            combo_adc_band_break(&m->plan.adc_bands, &m->adc_bands);
        if (m->plan.adc_guard)
            combo_adc_time_abandon(&m->adc_time, m->spec.adc_mode, m->adc_busy);
        m->adc_busy = 0;
        m->adc_delay = m->adc_polls = 0;
        m->done_adc = m->done_adc_timeout = 0;
        break;
    case CA_ADC_BAND_SESSION:
        combo_adc_band_session_control(&m->plan.adc_bands, &m->adc_bands, arg, (unsigned)r->extra);
        combo_adc_batch_end_session(&m->adc_batch, &m->plan.adc_bands, arg);
        break;
    case CA_ADC_BAND_MEAN:
        value = m->adc_bands.current_mean[m->plan.adc_mean_watch[index] - 1u];
        if (arg) m->values[arg - 1u] = value;
        else model_dac_write(m, value);
        break;
    case CA_ADC_BATCH_START:
        if (!combo_adc_batch_start_scoped(&m->adc_batch, &m->plan.adc_bands, &m->adc_bands, arg, r->extra))
            record(m, "批次对应的 ADC 确认会话尚未开启。");
        break;
    case CA_ADC_BATCH_CANCEL: combo_adc_batch_cancel(&m->adc_batch); break;
    case CA_ADC_BATCH_STORE:
        combo_adc_batch_read(&m->adc_batch, r->extra, &m->values[arg - 1u]);
        break;
    case CA_DAC_TABLE_START:
        combo_dac_play_start(&m->dac_play, arg, r->extra);
        m->dac_dwell_phase = 0;
        m->frame_skip_dac |= m->frame_old_tick;
        break;
    case CA_DAC_TABLE_START_REVERSE:
        combo_dac_play_start_reverse(&m->dac_play, arg, r->extra);
        m->dac_dwell_phase = 0;
        m->frame_skip_dac |= m->frame_old_tick;
        break;
    case CA_DAC_TABLE_PAUSE:
        if (combo_dac_play_pause(&m->dac_play, r->arg) && m->dac_dwell_rule) {
            int step = m->dac_dwell_rule - 1;
            m->period_remaining[step] = (unsigned)m->spec.rule[step].event_arg / m->plan.tick_ms;
            m->dac_dwell_phase = 1;
            m->frame_skip_dac |= m->frame_old_tick;
        }
        break;
    case CA_DAC_TABLE_STEP:
        result = combo_dac_play_step(&m->dac_play, m->spec.dac_samples, m->spec.dac_sample_count, &value);
        if (result & COMBO_DAC_PLAY_WRITE) model_dac_write(m, value);
        break;
    case CA_DAC_TABLE_STOP:
        result = combo_dac_play_stop(&m->dac_play, r->arg, &value);
        if (result & COMBO_DAC_PLAY_WRITE) model_dac_write(m, value);
        break;
    case CA_DISPLAY_TIME: show_time(m); break;
    case CA_DISPLAY_ADC: if (m->adc_valid) show_number(m, m->adc, 3u); break;
    case CA_DISPLAY_VALUE: show_number(m, m->value, 5u); break;
    case CA_DISPLAY_TEXT: show_number(m, arg, (unsigned)r->extra); break;
    case CA_DISPLAY_CLEAR: clear_display(m); break;
    case CA_DISPLAY_FREEZE: m->freeze = arg == 2u ? !m->freeze : (int)arg; break;
    case CA_DISPLAY_BLINK: m->dark = arg == 2u ? !m->dark : (int)arg; break;
    case CA_ZONE_BLINK:
        if (r->extra == 0) m->zone_hidden &= ~arg;
        else if (r->extra == 1) m->zone_hidden |= arg;
        else m->zone_hidden ^= arg;
        break;
    case CA_ZONE_FREEZE:
        if (r->extra == 0) m->zone_frozen &= ~arg;
        else if (r->extra == 1) m->zone_frozen |= arg;
        else m->zone_frozen ^= arg;
        break;
    case CA_ZONE_HOLD_VISIBLE:
        combo_display_hold_apply(m, arg, r->extra);
        break;
    case CA_DISPLAY_TIME_AT: show_slots(m, packed_time(m), arg - 1u, 4u, 10u); break;
    case CA_DISPLAY_SECONDS_AT: show_slots(m, m->timer, arg - 1u, (unsigned)r->extra, 10u); break;
    case CA_DISPLAY_ADC_AT:
        if (m->adc_valid) show_slots(m, m->adc, arg - 1u, (unsigned)r->extra, 10u);
        break;
    case CA_DISPLAY_ADC_HEX_AT:
        if (m->adc_valid) show_slots(m, m->adc, arg - 1u, 2u, 16u);
        break;
    case CA_DISPLAY_VALUE_AT: show_slots(m, m->value, arg - 1u, (unsigned)r->extra, 10u); break;
    case CA_DISPLAY_SHIFT: shift_display(m, r->arg, r->extra); break;
    case CA_LED_SET: model_led_write(m, arg); break;
    case CA_LED_ADC: if (m->adc_valid) model_led_write(m, m->adc); break;
    case CA_LED_SHIFT: model_led_write(m, rotate_led(m->led, r->arg)); break;
    case CA_LED_SHIFT_ZERO:
        if (r->arg > 0) model_led_write(m, (m->led << arg) & 0xFFu);
        else model_led_write(m, m->led >> (unsigned)-r->arg);
        break;
    case CA_LED_BITS:
        if (r->extra == 0) model_led_write(m, m->led & ~arg);
        else if (r->extra == 1) model_led_write(m, m->led | arg);
        else model_led_write(m, m->led ^ arg);
        break;
    case CA_LED_SWITCH: model_led_write(m, m->switches); break;
    case CA_DAC_STEP:
        m->wave_selected = arg;
        model_dac_write(m, dac_step(m, arg));
        break;
    case CA_DAC_SELECT: m->wave_selected = arg; break;
    case CA_DAC_NEXT: model_dac_write(m, dac_step(m, m->wave_selected)); break;
    case CA_DAC_ADC: if (m->adc_valid) model_dac_write(m, m->adc); break;
    case CA_DAC_SET: model_dac_write(m, arg); break;
    case CA_SRAM_VERIFY: sram_start(m, arg); break;
    case CA_SRAM_LOG_ADC: if (m->adc_valid) sram_log(m, m->adc); break;
    case CA_SRAM_LOAD_VALUE:
    case CA_SRAM_STORE_VALUE:
        if (m->sram_phase == SRAM_IDLE) {
            sram_flush(m);
            if (r->action == CA_SRAM_LOAD_VALUE)
                m->value = combo_sram_read(m->sram_memory, sram_word_address(m, arg), 2u);
            else sram_write(m, arg, m->value);
        }
        break;
    case CA_SRAM_RECORD_LOAD:
    case CA_SRAM_RECORD_STORE:
    case CA_SRAM_RECORD_APPEND:
    case CA_SRAM_RECORD_NEXT:
    case CA_SRAM_RECORD_REWIND:
        sram_record(m, r);
        break;
    case CA_SRAM_RECORD_LOAD_VAR:
    case CA_SRAM_RECORD_STORE_VAR:
    case CA_SRAM_RECORD_NEXT_VALID:
    case CA_SRAM_RECORD_VALID_COUNT:
    case CA_SRAM_RECORD_CLEAR_VALID:
        sram_indexed(m, r);
        break;
    case CA_SRAM_CAPTURE_FIELDS:
        sram_capture(m, r);
        break;
    case CA_SRAM_READ_FIELDS:
        sram_group_read(m, r);
        break;
    case CA_VALUE_SET: m->value = arg; break;
    case CA_VALUE_ADD: m->value = adjusted_word(m->value, r->arg); break;
    case CA_VALUE_ADC: if (m->adc_valid) m->value = m->adc; break;
    case CA_VALUE_SWITCH: m->value = m->switches; break;
    case CA_FLAG_SET: m->flag = (int)arg; break;
    case CA_FLAG_TOGGLE: m->flag = !m->flag; break;
    case CA_USER_CALL:
        record(m, "到达 C_USER_%u。具体动作由手写 ASM 实现，请汇编后验收。", arg);
        break;
    case CA_PIT_WAVE: pit_wave(m, arg); break;
    case CA_DELAY_ARM:
        combo_delay_model_arm(&m->delays, arg, (unsigned)r->extra, m->plan.tick_ms);
        break;
    case CA_DELAY_ARM_FULL:
        combo_delay_model_arm_full(&m->delays, arg, (unsigned)r->extra, m->plan.reload, m->frame_old_tick);
        break;
    case CA_DELAY_CANCEL: combo_delay_model_cancel(&m->delays, arg); break;
    case CA_PERIODIC_ARM:
        combo_periodic_arm(&m->periodic, arg, r->extra < 0 ? m->values[-r->extra - 1] : (unsigned)r->extra,
                           m->plan.reload, m->frame_old_tick);
        break;
    case CA_PERIODIC_PAUSE:
        combo_periodic_control(&m->periodic, arg, (unsigned)r->extra, m->frame_old_tick);
        break;
    case CA_PERIODIC_CANCEL: combo_periodic_cancel(&m->periodic, arg); break;
    case CA_DISPLAY_WINDOW: combo_display_window_apply(m, r); break;
    case CA_DIGIT_INPUT: combo_digit_input_apply(m, r); break;
    case CA_EXT_ARM: combo_ext_model_arm(&m->external, arg); break;
    case CA_VAR_STEP_LIMIT: {
        unsigned limit = (unsigned)(r->extra < 0 ? -r->extra : r->extra);
        unsigned *value = &m->values[arg - 1u];
        if (*value < limit) ++*value;
        else *value = r->extra < 0 ? 0u : limit;
        break;
    }
    case CA_VAR_ARITHMETIC:
        combo_arith_eval(r->extra, m->values, m->adc_valid, m->adc, &m->values[arg - 1]);
        break;
    case CA_VAR_SET: m->values[arg - 1] = (unsigned)r->extra; break;
    case CA_VAR_ADD: m->values[arg - 1] = adjusted_word(m->values[arg - 1], r->extra); break;
    case CA_VAR_ADC: if (m->adc_valid) m->values[arg - 1] = m->adc; break;
    case CA_VAR_MAX_ADC:
        if (m->adc_valid && m->adc > m->values[arg - 1]) m->values[arg - 1] = m->adc;
        break;
    case CA_VAR_COPY: m->values[arg - 1] = m->values[r->extra - 1]; break;
    case CA_VAR_ACC_ADC:
        if (m->adc_valid) m->values[arg - 1] = adjusted_word(m->values[arg - 1], (int)m->adc);
        break;
    case CA_VAR_DIV: m->values[arg - 1] /= (unsigned)r->extra; break;
    case CA_VAR_EXPORT: m->value = m->values[arg - 1]; break;
    case CA_VAR_TO_DAC:
        model_dac_write(m, m->values[arg - 1] > 255u ? 255u : m->values[arg - 1]);
        break;
    case CA_VAR_SHOW: case CA_CLOCK_SHOW:
        if (r->action == CA_VAR_SHOW ? combo_var_display_range(r->extra, &start, &width, &radix) :
            combo_display_range(r->extra, &start, &width))
            show_slots(m, r->action == CA_VAR_SHOW ? m->values[arg - 1] : m->clock_values[arg - 2],
                       (unsigned)start, (unsigned)width, (unsigned)radix);
        break;
    case CA_CLOCK_START: case CA_CLOCK_RESET:
        reset_clock(m, arg, r->action == CA_CLOCK_START);
        m->frame_skip_clocks |= m->frame_old_tick << (arg - 2u);
        break;
    case CA_CLOCK_PAUSE:
        if (m->clock_states[arg - 2] == COMBO_TIMER_RUNNING) m->clock_states[arg - 2] = COMBO_TIMER_PAUSED;
        else if (m->clock_states[arg - 2] == COMBO_TIMER_PAUSED) {
            m->clock_states[arg - 2] = COMBO_TIMER_RUNNING;
            m->frame_skip_clocks |= m->frame_old_tick << (arg - 2u);
        }
        break;
    }
}

enum RuleSkip {
    RULE_NO_DISPATCH, RULE_GUARD_FAILED, RULE_OTHER_BRANCH, RULE_DAC_DWELL, RULE_EARLIER_ARM, RULE_SKIP_COUNT
};

static const char *const rule_skip_labels[RULE_SKIP_COUNT] = {
    "未派发到对应触发", "派发时条件未满足", "同组条件成立，跳过否则", "DAC 首样点驻留，跳过本拍推进",
    "前面的分支已选中"
};

static void skipped_rows(ComboModel *model, int begin, int end, enum RuleSkip reason)
{
    for (; begin < end; ++begin) model->last_rule_skip[begin] = (unsigned char)reason;
}

static int observe_condition(ComboModel *model, int row, int kind, int arg, unsigned part)
{
    const int met = condition_met(model, kind, (unsigned)arg);
    model->last_guard[row] |= (unsigned char)((met ? 2u : 1u) << (2u * part));
    return met;
}

static int observe_ordered_triple(ComboModel *m, const ComboRule *row, int index, int first)
{
    int second, require_third;
    switch (row->logic) {
    case CL_AND3: case CL_A_AND_GROUP:
        if (!first) return 0;
        break;
    case CL_OR3: case CL_A_OR_GROUP:
        if (first) return 1;
        break;
    case CL_GROUP_AND_C:
        if (first) return observe_condition(m, index, row->condition3, row->condition_arg3, 2);
        break;
    case CL_GROUP_OR_C:
        if (!first) return observe_condition(m, index, row->condition3, row->condition_arg3, 2);
        break;
    }
    second = observe_condition(m, index, row->condition2, row->condition_arg2, 1);
    require_third = row->logic == CL_AND3 || row->logic == CL_A_OR_GROUP || row->logic == CL_GROUP_AND_C;
    if (require_third) return second && observe_condition(m, index, row->condition3, row->condition_arg3, 2);
    return second || observe_condition(m, index, row->condition3, row->condition_arg3, 2);
}

static int observe_rule_guard(ComboModel *m, const ComboRule *row, int index, int ordered)
{
    int first, pass, second, third;
    m->last_guard[index] = 0;
    first = pass = observe_condition(m, index, row->condition, row->condition_arg, 0);
    if (row->logic == CL_AND)
        pass = first && observe_condition(m, index, row->condition2, row->condition_arg2, 1);
    else if (row->logic == CL_OR)
        pass = first || observe_condition(m, index, row->condition2, row->condition_arg2, 1);
    else if (row->logic >= CL_AND3) {
        if (ordered) return observe_ordered_triple(m, row, index, first);
        second = observe_condition(m, index, row->condition2, row->condition_arg2, 1);
        third = observe_condition(m, index, row->condition3, row->condition_arg3, 2);
        switch (row->logic) {
        case CL_AND3: pass = first && second && third; break;
        case CL_OR3: pass = first || second || third; break;
        case CL_A_AND_GROUP: pass = first && (second || third); break;
        case CL_A_OR_GROUP: pass = first || (second && third); break;
        case CL_GROUP_AND_C: pass = (first || second) && third; break;
        case CL_GROUP_OR_C: pass = (first && second) || third; break;
        }
    }
    return pass;
}

static void execute_actions(ComboModel *m, int index, int end, int *dac_tick_open)
{
    for (; index < end; ++index) {
        const ComboRule *row = &m->spec.rule[index];
        record(m, "第 %d 行 · %s → %s。", index + 1,
            combo_event_name(row->event), combo_action_name(row->action));
        if (!dac_tick_open || *dac_tick_open || row->action != CA_DAC_TABLE_STEP) {
            m->coverage.words[(unsigned)index / 32u] |= 1ul << ((unsigned)index % 32u);
            count_event(&m->rule_counts[index]);
            apply_action(m, row, index);
        } else m->last_rule_skip[index] = RULE_DAC_DWELL;
        if (dac_tick_open && (row->action == CA_DAC_TABLE_START ||
                             row->action == CA_DAC_TABLE_START_REVERSE))
            *dac_tick_open = 0;
    }
}

static void execute_ordered_branches(ComboModel *m, int leader, int end, int *dac_tick_open)
{
    int arm, next;
    for (arm = leader; arm < end; arm = next) {
        const ComboRule *r = &m->spec.rule[arm];
        next = combo_branch_end(&m->spec, arm);
        if (r->event == CE_ELSE || observe_rule_guard(m, r, arm, 1)) {
            memset(m->last_guard + next, 0, (size_t)(end - next));
            skipped_rows(m, next, end, RULE_EARLIER_ARM);
            execute_actions(m, arm, next, dac_tick_open);
            return;
        }
        skipped_rows(m, arm, next, RULE_GUARD_FAILED);
    }
}

static void execute_row(ComboModel *m, const ComboRule *row, int index, int *dac_tick_open)
{
    int otherwise, end = combo_group_end(&m->spec, index, &otherwise);
    if (combo_group_has_else_if(&m->spec, index)) {
        execute_ordered_branches(m, index, end, dac_tick_open);
        return;
    }
    if (observe_rule_guard(m, row, index, 0)) {
        if (otherwise >= 0) {
            skipped_rows(m, otherwise, end, RULE_OTHER_BRANCH);
            end = otherwise;
        }
    } else {
        skipped_rows(m, index, otherwise < 0 ? end : otherwise, RULE_GUARD_FAILED);
        if (otherwise < 0) return;
        index = otherwise;
    }
    execute_actions(m, index, end, dac_tick_open);
}

static void dispatch(ComboModel *m, int event, unsigned arg)
{
    int i;
    for (i = 0; i < m->spec.rows; ++i) {
        const ComboRule *row = &m->spec.rule[i];
        if (row->event != event ||
            ((event == CE_KEY || event == CE_VAR_CHANGED || event == CE_CLOCK_DONE ||
              event == CE_DELAY_DONE || event == CE_PERIODIC_SLOT) &&
                 (unsigned)row->event_arg != arg) ||
            (combo_gesture_event_kind(event) && ((unsigned)row->event_arg & (COMBO_GESTURE_KEYS - 1u)) != arg) ||
            (event == CE_SWITCH_CHANGED && !(arg & (unsigned)row->event_arg)) ||
            (event == CE_ADC_BAND &&
                !(arg & combo_adc_band_mask(&m->plan.adc_bands, row->event_arg)))) continue;
        execute_row(m, row, i, NULL);
    }
}

static void model_press(ComboModel *m, unsigned key)
{
    m->last_key = key;
    dispatch(m, CE_KEY, key);
    dispatch(m, CE_KEY_ANY, key);
}

static void scan_held_keys(ComboModel *m)
{
    unsigned raw = COMBO_KEY_EMPTY, keys = m->held_keys;
    if (keys & (keys - 1u)) raw = COMBO_KEY_AMBIGUOUS;
    else if (keys) {
        raw = 0;
        while (!(keys & 1u)) { keys >>= 1; ++raw; }
    }
    if (m->gesture.raw != raw) m->held_frames = 0;
    if (m->held_frames < COMBO_GESTURE_STABLE_FRAMES) ++m->held_frames;
    combo_gesture_observe(&m->plan.gesture, &m->gesture, raw, m->held_frames, m->frame_old_tick);
    if (m->held_frames < COMBO_GESTURE_STABLE_FRAMES) return;
    if (raw == COMBO_KEY_EMPTY) m->held_lock = 0;
    else if (raw < COMBO_GESTURE_KEYS && !m->held_lock) {
        m->held_lock = 1;
        model_press(m, raw);
    }
}

static void dispatch_gestures(ComboModel *m)
{
    int event;
    unsigned key;
    for (event = CE_KEY_SHORT; event <= CE_KEY_REPEAT; ++event) {
        key = combo_gesture_take(&m->gesture, combo_gesture_event_kind(event));
        if (key >= COMBO_GESTURE_KEYS) continue;
        m->last_key = key;
        dispatch(m, event, key);
    }
}

static void reset_relative_periods(ComboModel *m)
{
    int i;
    if (m->run_epoch == m->timer_epoch) return;
    m->run_epoch = m->timer_epoch;
    for (i = 0; i < m->spec.rows; ++i)
        if (m->spec.rule[i].event == CE_RUN_PERIOD)
            m->period_remaining[i] = (unsigned)m->spec.rule[i].event_arg / m->plan.tick_ms;
}

static void period_event(ComboModel *m, int event, int *dac_tick_open)
{
    int i;
    for (i = 0; i < m->spec.rows; ++i) {
        const ComboRule *row = &m->spec.rule[i];
        if (row->event != event ||
            (m->dac_dwell_phase && m->dac_dwell_rule == i + 1) ||
            --m->period_remaining[i] != 0u) continue;
        m->period_remaining[i] = (unsigned)row->event_arg / m->plan.tick_ms;
        execute_row(m, row, i, dac_tick_open);
    }
}

static void tick_clocks(ComboModel *m)
{
    unsigned i;
    int first, last;
    for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
        if ((m->frame_skip_clocks & (1u << i)) ||
            m->clock_states[i] != COMBO_TIMER_RUNNING || --m->clock_ticks[i]) continue;
        m->clock_ticks[i] = 1000u / m->plan.tick_ms;
        combo_clock_range(&m->spec, (int)i + 2, &first, &last);
        if (first < last) ++m->clock_values[i];
        else --m->clock_values[i];
        if (m->clock_values[i] == (unsigned)last) {
            m->clock_states[i] = COMBO_TIMER_DONE;
            m->clock_pending |= 1u << i;
        }
    }
}

static void tick(ComboModel *m, int fresh_relative)
{
    unsigned epoch = m->timer_epoch, phase = m->timer_phase;
    int dac_tick_open = !m->frame_skip_dac;
    if (!m->frame_skip_dac) {
        if (m->dac_dwell_phase == 1) {
            m->dac_dwell_phase = 2;
            dac_tick_open = 0;
        } else m->dac_dwell_phase = 0;
    }
    tick_clocks(m);
    if (m->plan.delays) combo_delay_model_tick(&m->delays);
    if (m->plan.adc_timeout_ticks) combo_adc_time_tick(&m->adc_time);
    reset_relative_periods(m);
    period_event(m, CE_PERIOD, &dac_tick_open);
    if (fresh_relative && epoch == m->timer_epoch && phase == m->timer_phase &&
        m->running == COMBO_TIMER_RUNNING)
        period_event(m, CE_RUN_PERIOD, &dac_tick_open);
}

static void main_pass(ComboModel *m, const ComboFrame *frame)
{
    unsigned i, finished;
    unsigned inputs = frame->inputs;
    unsigned epoch = m->timer_epoch, phase = m->timer_phase, adc_epoch = m->adc_epoch;
    unsigned changed = m->switches ^ m->switch_snapshot;
    int adc_pending = (inputs & COMBO_FRAME_ADC) && (m->adc_busy || m->adc_time.hold);
    m->frame_old_tick = (inputs & COMBO_FRAME_TICK) && m->plan.tick_ms;
    m->frame_skip_clocks = 0;
    m->frame_skip_dac = 0;
    if (((inputs & COMBO_FRAME_KK1) && m->plan.ext_clock == 1) ||
        ((inputs & COMBO_FRAME_KK2) && m->plan.ext_clock == 2))
        combo_ext_model_pulse(&m->external);
    ++m->passes;
    if (changed) {
        m->switch_snapshot = m->switches;
        dispatch(m, CE_SWITCH_CHANGED, changed);
    }
    if (m->plan.gestures) scan_held_keys(m);
    if (inputs & COMBO_FRAME_KEY) model_press(m, frame->key);
    if (adc_pending && m->spec.adc_mode == 2 && adc_epoch == m->adc_epoch) adc_evidence(m);
    if (m->frame_old_tick) {
        if (m->plan.delays) combo_delay_model_sync(&m->delays, 1u);
        m->frame_old_tick = 0;
        if (m->plan.delay_full) combo_delay_model_collect(&m->delays, 1u);
        if (m->plan.gestures) combo_gesture_collect(&m->gesture, 1u);
        if (m->plan.periodic) combo_periodic_collect(&m->periodic, 1u);
        if (m->adc_busy && m->spec.adc_mode == 0 && m->adc_delay && !--m->adc_delay)
            adc_complete(m);
        tick(m, epoch == m->timer_epoch && phase == m->timer_phase);
    }
    if ((inputs & COMBO_FRAME_KK1) && m->plan.ext_clock != 1) dispatch(m, CE_KK1, 0);
    if ((inputs & COMBO_FRAME_KK2) && m->plan.ext_clock != 2) dispatch(m, CE_KK2, 0);
    if (adc_pending && m->spec.adc_mode == 1 && adc_epoch == m->adc_epoch) adc_evidence(m);
    else if (m->adc_busy && m->adc_polls && !--m->adc_polls) adc_expire(m);
    if (m->plan.adc_timeout_ticks &&
        combo_adc_time_expire(&m->adc_time, m->spec.adc_mode, m->adc_busy)) adc_expire(m);
    if (m->plan.legacy_sram) sram_step(m);
    if (m->done_adc) { m->done_adc = 0; dispatch(m, CE_ADC_DONE, 0); }
    if (m->adc_bands.pending) {
        unsigned accepted = m->adc_bands.pending;
        if (m->plan.adc_bands.mean)
            memcpy(m->adc_bands.current_mean, m->adc_bands.mean, sizeof(m->adc_bands.current_mean));
        m->adc_bands.pending = 0;
        dispatch(m, CE_ADC_BAND, accepted);
    }
    if (m->plan.adc_batch && combo_adc_batch_take(&m->adc_batch)) dispatch(m, CE_ADC_BATCH_DONE, 0);
    if (m->done_adc_timeout) { m->done_adc_timeout = 0; dispatch(m, CE_ADC_TIMEOUT, 0); }
    if (m->done_timer) { m->done_timer = 0; dispatch(m, CE_TIMER_DONE, 0); }
    if (m->done_sram) { m->done_sram = 0; dispatch(m, CE_SRAM_DONE, 0); }
    if (m->plan.ext_clock && combo_ext_model_take(&m->external)) dispatch(m, CE_EXT_DONE, 0);
    if (m->dac_play.done) {
        m->dac_play.done = 0;
        dispatch(m, CE_DAC_TABLE_DONE, 0);
    }
    finished = m->clock_pending;
    m->clock_pending = 0;
    for (i = 0; i < COMBO_AUX_CLOCKS; i++)
        if (finished & (1u << i)) dispatch(m, CE_CLOCK_DONE, i + 2u);
    if (m->plan.delays)
        for (i = 1; i <= COMBO_DELAY_SLOTS; ++i)
            if (combo_delay_model_take(&m->delays, i)) dispatch(m, CE_DELAY_DONE, i);
    if (m->plan.gestures) dispatch_gestures(m);
    if (m->plan.periodic_events)
        for (i = 0; i < COMBO_PERIODIC_SLOTS; ++i)
            if ((m->plan.periodic_events & (1u << i)) && combo_periodic_take(&m->periodic, i + 1u))
                dispatch(m, CE_PERIODIC_SLOT, i + 1u);
    if (m->value_snapshot != m->value) {
        m->value_snapshot = m->value;
        dispatch(m, CE_VALUE_CHANGED, 0);
    }
    for (i = 0; i < COMBO_VAR_LIMIT; i++) {
        if (m->values[i] == m->value_previous[i]) continue;
        m->value_previous[i] = m->values[i];
        dispatch(m, CE_VAR_CHANGED, i + 1u);
    }
    if (m->plan.delays) combo_delay_model_sync(&m->delays, 0);
}

const char *combo_model_init(ComboModel *m, const ComboSpec *spec)
{
    const ComboFrame empty = {0, 0, 0, 0};
    const char *error;
    int i, dac_pause = 0;
    if (!m || !spec) return "请先确认组合规则。";
    memset(m, 0, sizeof(*m));
    error = combo_plan(spec, &m->plan);
    if (error) return error;
    m->spec = *spec;
    m->ready = 1;
    m->timer = (unsigned)spec->timer_first;
    m->last_key = 0xFFu;
    if (m->plan.gestures) combo_gesture_init(&m->gesture);
    strcpy(m->digits, "      ");
    for (i = 0; i < COMBO_AUX_CLOCKS; i++)
        if (m->plan.clocks & (1u << i)) reset_clock(m, (unsigned)i + 2u, 0);
    for (i = 0; i < spec->rows; ++i) {
        if (spec->rule[i].event == CE_PERIOD || spec->rule[i].event == CE_RUN_PERIOD) {
            m->period_remaining[i] = (unsigned)spec->rule[i].event_arg / m->plan.tick_ms;
            if (spec->rule[i].action == CA_DAC_TABLE_STEP) m->dac_dwell_rule = i + 1;
        }
        if (spec->rule[i].action == CA_DAC_TABLE_PAUSE) dac_pause = 1;
    }
    if (!dac_pause) m->dac_dwell_rule = 0;
    record(m, "模型启动。");
    dispatch(m, CE_BOOT, 0);
    main_pass(m, &empty);
    return NULL;
}

const char *combo_model_input(ComboModel *m, int kind, unsigned value)
{
    ComboFrame frame = {0, 0, 0, 0};
    unsigned i, count = 1;
    if (!m || !m->ready) return "请先初始化组合规则模型。";
    switch (kind) {
    case COMBO_INPUT_KEY:
        if (value > 15u) return "键码应为 0～F。";
        if (!m->plan.key) return "当前规则未配置矩阵键盘。";
        if (m->held_keys) return "请先松开已按住的键，然后再模拟一次普通按键。";
        frame.inputs = COMBO_FRAME_KEY;
        frame.key = value;
        record(m, "按下 %c。", digits_hex[value]);
        break;
    case COMBO_INPUT_KEY_DOWN:
    case COMBO_INPUT_KEY_UP:
        if (!m->plan.gestures) return "当前规则未配置短按、长按或连发。";
        if (value >= COMBO_GESTURE_KEYS && (kind != COMBO_INPUT_KEY_UP || value != COMBO_KEY_EMPTY))
            return "键码应为 0～F。";
        if (kind == COMBO_INPUT_KEY_DOWN) {
            m->held_keys |= 1u << value;
            record(m, "按住 %c。", digits_hex[value]);
        } else if (value < COMBO_GESTURE_KEYS) {
            m->held_keys &= ~(1u << value);
            record(m, "松开 %c。", digits_hex[value]);
        } else {
            m->held_keys = 0;
            record(m, "松开全部按键。");
        }
        count = COMBO_GESTURE_STABLE_FRAMES;
        break;
    case COMBO_INPUT_TICK:
    case COMBO_INPUT_KK1:
    case COMBO_INPUT_KK2:
        if (!value || value > COMBO_MODEL_MAX_STEP) return "推进次数应为 1～1000。";
        if ((kind == COMBO_INPUT_KK1 && !m->plan.wire.kk1_irq && m->plan.ext_clock != 1) ||
            (kind == COMBO_INPUT_KK2 && !m->plan.wire.kk2_irq && m->plan.ext_clock != 2))
            return "当前规则未配置该 KK 脉冲。";
        count = value;
        frame.inputs = kind == COMBO_INPUT_TICK ? COMBO_FRAME_TICK :
            kind == COMBO_INPUT_KK1 ? COMBO_FRAME_KK1 : COMBO_FRAME_KK2;
        break;
    case COMBO_INPUT_ADC:
        if (!m->plan.adc) return "当前规则未使用 ADC。";
        if (value > 255u) return "ADC 输入应为 0～255。";
        m->analog_input = value;
        frame.inputs = COMBO_FRAME_ADC;
        record(m, "ADC 模拟输入设为 %u。", value);
        break;
    case COMBO_INPUT_SWITCH:
        if (!m->plan.switches) return "当前规则未使用开关。";
        if (value > 255u) return "开关掩码应为 0～255。";
        m->switches = value;
        record(m, "开关状态设为 %02XH。", value);
        break;
    case COMBO_INPUT_FAIL_SRAM:
        if (!m->plan.verify_words) return "当前规则未安排 SRAM 校验。";
        if (value < (unsigned)m->spec.sram_offset ||
            value >= (unsigned)m->spec.sram_offset + 2u * (unsigned)m->spec.sram_words ||
            (value - (unsigned)m->spec.sram_offset) % 2u)
            return "填写校验范围内的字首字节偏移。";
        m->sram_failure_at = value;
        m->sram_failure_armed = 1;
        record(m, "在 8000:%04X 的下次回读中注入一次差异。", value);
        break;
    default: return "请选择有效的模型输入。";
    }
    for (i = 0; i < count; ++i) main_pass(m, &frame);
    if (kind == COMBO_INPUT_TICK || kind == COMBO_INPUT_KK1 || kind == COMBO_INPUT_KK2)
        record(m, "%s %u 次。", kind == COMBO_INPUT_KK1 ? "送入 KK1" :
               kind == COMBO_INPUT_KK2 ? "送入 KK2" : m->plan.tick_ms ? "送入基准节拍" : "推进主循环", count);
    return NULL;
}

const char *combo_model_frame(ComboModel *m, const ComboFrame *frame)
{
    unsigned inputs;
    if (!m || !m->ready) return "请先初始化组合规则模型。";
    if (!frame || !frame->inputs || (frame->inputs & ~(unsigned)COMBO_FRAME_ALL))
        return "同轮输入缺少有效事件。";
    inputs = frame->inputs;
    if ((inputs & COMBO_FRAME_KEY) && (!m->plan.key || frame->key > 15u))
        return "同轮按键需启用键盘，键码应为 0～F。";
    if ((inputs & COMBO_FRAME_KEY) && m->held_keys)
        return "请先松开已按住的键，然后再模拟同轮按键。";
    if ((inputs & COMBO_FRAME_TICK) && !m->plan.tick_ms)
        return "同轮节拍需有 8254 固定节拍。";
    if ((inputs & COMBO_FRAME_ADC) && (!m->plan.adc || frame->adc > 255u))
        return "同轮 ADC 需启用采样，输入应为 0～255。";
    if ((inputs & COMBO_FRAME_SWITCH) && (!m->plan.switches || frame->switches > 255u))
        return "同轮 PA 需启用开关读取，输入应为 0～255。";
    if (((inputs & COMBO_FRAME_KK1) && !m->plan.wire.kk1_irq && m->plan.ext_clock != 1) ||
        ((inputs & COMBO_FRAME_KK2) && !m->plan.wire.kk2_irq && m->plan.ext_clock != 2))
        return "当前规则未配置同轮输入中的 KK 脉冲。";
    if (inputs & COMBO_FRAME_ADC) m->analog_input = frame->adc;
    if (inputs & COMBO_FRAME_SWITCH) m->switches = frame->switches;
    record(m, "同一轮处理已到达的输入。");
    main_pass(m, frame);
    return NULL;
}

int combo_rule_covered(const ComboModel *model, unsigned row)
{
    if (!model || !model->ready || row >= COMBO_LIMIT || row >= (unsigned)model->spec.rows) return 0;
    return (model->coverage.words[row / 32u] & (1ul << (row % 32u))) != 0ul;
}

unsigned combo_rule_covered_count(const ComboModel *model)
{
    unsigned row, covered = 0;
    if (!model || !model->ready) return 0;
    for (row = 0; row < COMBO_LIMIT && row < (unsigned)model->spec.rows; ++row)
        covered += (unsigned)combo_rule_covered(model, row);
    return covered;
}

static void write_coverage_rows(const ComboModel *model, TaskWriter *writer, int covered)
{
    unsigned row;
    int any = 0;
    task_write(writer, "%s", covered ? "已执行行" : "未执行行");
    for (row = 0; row < COMBO_LIMIT && row < (unsigned)model->spec.rows; ++row) {
        if (combo_rule_covered(model, row) != covered) continue;
        task_write(writer, " %u", row + 1u);
        any = 1;
    }
    task_write(writer, "%s\n", any ? "" : " 无");
}

static void write_uncovered_reasons(const ComboModel *model, TaskWriter *writer)
{
    unsigned row, reason;
    int listed;
    for (reason = 0; reason < RULE_SKIP_COUNT; ++reason) {
        listed = 0;
        for (row = 0; row < (unsigned)model->spec.rows; ++row) {
            if (model->last_rule_skip[row] != reason || combo_rule_covered(model, row)) continue;
            if (!listed) task_write(writer, "  %s · 行", rule_skip_labels[reason]);
            task_write(writer, " %u", row + 1u);
            listed = 1;
        }
        if (listed) task_write(writer, "\n");
    }
}

void combo_rule_explain_missing(const ComboModel *model, unsigned row, TaskWriter *writer)
{
    static const char *const values[] = {"未检查", "不成立", "成立"};
    unsigned reason, head, parts, part, snapshot;
    int logic;
    if (!model || !model->ready || row >= COMBO_LIMIT || row >= (unsigned)model->spec.rows ||
        combo_rule_covered(model, row)) return;
    reason = model->last_rule_skip[row];
    task_write(writer, "  规则 %u · %s。", row + 1u, rule_skip_labels[reason]);
    if (reason == RULE_GUARD_FAILED || reason == RULE_OTHER_BRANCH) {
        if (reason == RULE_GUARD_FAILED) head = (unsigned)combo_branch_start(&model->spec, (int)row);
        else for (head = row; head && combo_group_member(model->spec.rule[head].event); --head) {}
        logic = model->spec.rule[head].logic;
        parts = logic == CL_SINGLE ? 1u : logic < CL_AND3 ? 2u : 3u;
        snapshot = model->last_guard[head];
        for (part = 0; part < parts; ++part) {
            task_write(writer, "%s条件 %c %s", part ? "，" : " ", 'A' + (int)part, values[snapshot & 3u]);
            snapshot >>= 2u;
        }
        task_write(writer, "。");
    } else if (reason == RULE_EARLIER_ARM) {
        head = (unsigned)combo_branch_start(&model->spec, (int)row);
        if (model->spec.rule[head].event == CE_ELSE_IF) task_write(writer, " 本分支条件未检查。");
    }
    task_write(writer, "\n");
}

void combo_rule_coverage_report(const ComboModel *model, TaskWriter *writer)
{
    if (!model || !model->ready) return;
    task_write(writer, "规则覆盖（软件模型）\n本次进入 %u/%d 条规则的动作。\n",
        combo_rule_covered_count(model), model->spec.rows);
    write_coverage_rows(model, writer, 1);
    write_coverage_rows(model, writer, 0);
    write_uncovered_reasons(model, writer);
    task_write(writer, "记录的是模型动作入口。实验箱的接线、波形、时序和手写 ASM 需实测。\n\n");
}

static void write_history_summary(TaskWriter *writer, const char *label, const ComboOutputHistory *history)
{
    const ComboCount *count = &history->writes;
    task_write(writer, "%s 规则写入%s %u 次", label, count->overflow ? "超过" : "", count->count);
    if (count->count > COMBO_MODEL_OUTPUT_HISTORY)
        task_write(writer, "（保留前 %u 次写入）", COMBO_MODEL_OUTPUT_HISTORY);
    task_write(writer, "。\n");
}

const char *combo_model_report(const ComboModel *m, char *out, size_t capacity)
{
    TaskWriter w;
    unsigned i, index;
    char fallback[8];
    if (!out || !capacity) return "时间线显示缓冲区不足。";
    task_writer_init(&w, out, capacity);
    if (!m || !m->ready) return "请先初始化组合规则模型。";
    task_write(&w, "组合实验 · 规则时间线\n");
    if (m->plan.tick_ms) {
        task_write(&w, "8254 基准 %u ms，初值 %u（约 %.3f ms），OUT0 → MIR%d。\n",
            m->plan.tick_ms, m->plan.reload, m->plan.reload / 18.432, m->plan.wire.pit_irq);
    } else if (m->plan.ext_clock) {
        task_write(&w, "KK%d+ → CLK0，OUT0 → MIR%d。", m->plan.ext_clock, m->plan.wire.pit_irq);
        if (m->external.load_pending)
            task_write(&w, "等待首个装载脉冲，再计 %u 个脉冲。\n", m->external.left);
        else if (m->external.left)
            task_write(&w, "距计满还需 %u 个脉冲。\n", m->external.left);
        else task_write(&w, "当前计数已结束或尚未启动。\n");
    } else task_write(&w, "推进一次表示执行一轮主循环。\n");
    if (m->plan.gestures && m->gesture.key < COMBO_GESTURE_KEYS)
        task_write(&w, "按键 %c · %s · 剩余 %u 拍，待连发 %u 次。\n", digits_hex[m->gesture.key],
                   m->gesture.phase ? "等待新边沿" : m->gesture.qualified ? "已确认长按" : "等待长按界限",
                   m->gesture.remaining, m->gesture.repeats);
    else if (m->plan.gestures && m->gesture.blocked) task_write(&w, "等待全部按键稳定松开。\n");
    if (m->plan.pit_wave) {
        if (m->pit_wave_writes)
            task_write(&w, "8254 OUT0 方波，目标周期 %u ms，初值 %04XH（约 %.3f ms），共装载 %u 次。\n",
                m->pit_wave_ms, m->pit_wave_reload, m->pit_wave_reload / 18.432, m->pit_wave_writes);
        else task_write(&w, "8254 OUT0 方波等待规则首次装载。\n");
    }
    for (i = 0; i < COMBO_DELAY_SLOTS; ++i) {
        if (!(m->plan.delays & (1u << i))) continue;
        if (m->delays.left[i] && (m->delays.full & (1u << i)))
            task_write(&w, "单次延时槽 %u · 完整时长 · 剩余 %u 拍%s。\n", i + 1u,
                       m->delays.left[i], m->delays.phase & (1u << i) ? "，等待首个新边沿" : "");
        else task_write(&w, "单次延时槽 %u · 剩余 %u 拍。\n", i + 1u, m->delays.left[i]);
    }
    for (i = 0; i < COMBO_PERIODIC_SLOTS; ++i) {
        const ComboPeriodicSlot *slot = &m->periodic.slot[i];
        if (!(m->plan.periodic & (1u << i))) continue;
        task_write(&w, "周期任务 %u · %s，周期 %lu 拍，剩余 %lu 拍%s。\n", i + 1u,
                   combo_periodic_status_name(slot->status), slot->period, slot->remaining,
                   slot->phase ? "，等待首个新边沿" : "");
    }
    task_write(&w, "变量 %u（%04XH），标志 %d。\n", m->value, m->value, m->flag);
    for (i = 0; i < COMBO_VAR_LIMIT; i++) {
        if (m->plan.vars & (1u << i))
            task_write(&w, "V%u · %s = %u（%04XH）。\n", i+1,
                combo_var_name(&m->spec, (int)i+1, fallback), m->values[i], m->values[i]);
    }
    if (m->plan.timer) {
        task_write(&w, "计时 %02u:%02u · %s。\n", m->timer / 60u, m->timer % 60u, phases[m->running]);
    }
    for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
        if (m->plan.clocks & (1u << i))
            task_write(&w, "T%u %u 秒 · %s。\n", i+2, m->clock_values[i], phases[m->clock_states[i]]);
    }
    if (m->plan.display) {
        char frame[7];
        combo_model_visible_frame(m, frame);
        task_write(&w, "数码管 [%s]%s%s。\n", frame,
            m->freeze ? " · 内容冻结" : "", m->dark ? " · 当前熄灭" : "");
        if (m->zone_hidden || m->zone_frozen)
            task_write(&w, "局部熄灭 %02XH，局部冻结 %02XH（位 0 对应 X1）。\n",
                m->zone_hidden, m->zone_frozen);
        if (m->zone_held)
            task_write(&w, "保持画面 %02XH（位 0 对应 X1），内容继续更新。\n", m->zone_held);
    }
    if (m->plan.led) {
        char bits[9];
        for (i = 0; i < 8; ++i) bits[i] = (m->led & (0x80u >> i)) ? '1' : '0';
        bits[8] = '\0';
        task_write(&w, "LED D7～D0 [%s]，PB %02XH。\n", bits, m->led);
        write_history_summary(&w, "LED", &m->led_history);
    }
    if (m->plan.switches) task_write(&w, "开关状态 %02XH（模型启动初值 00H）。\n", m->switches);
    if (m->plan.adc) {
        task_write(&w, "ADC 输入 %u", m->analog_input);
        if (m->adc_valid) task_write(&w, "，最近采样 %u（%02XH）", m->adc, m->adc);
        if (m->adc_busy) task_write(&w, "，转换中");
        if (m->adc_busy && m->spec.adc_mode == 0) task_write(&w, "（待推进 %u 拍）", m->adc_delay);
        if (m->adc_busy && m->plan.adc_timeout_ticks)
            task_write(&w, "（超时剩余 %lu 拍）", m->adc_time.left);
        if (m->adc_timeout)
            task_write(&w, "，%s超时", m->spec.adc_mode == 1 ? "PA7 查询" : "EOC 中断等待");
        task_write(&w, "。\n");
        if (m->adc_time.hold) task_write(&w, "ADC 等待上一轮转换的 EOC，随后允许重新采样。\n");
        if (m->plan.adc_batch) {
            if (m->adc_batch.target)
                task_write(&w, "ADC 当前已收集 %u / %u 个样本。\n", m->adc_batch.count, m->adc_batch.target);
            if (m->adc_batch.ready)
                task_write(&w, "上一批 %u 个样本，均值 %u，最小 %u，最大 %u，总和 %u。\n",
                    m->adc_batch.last[COMBO_ADC_BATCH_COUNT], m->adc_batch.last[COMBO_ADC_BATCH_MEAN],
                    m->adc_batch.last[COMBO_ADC_BATCH_MIN], m->adc_batch.last[COMBO_ADC_BATCH_MAXIMUM],
                    m->adc_batch.last[COMBO_ADC_BATCH_SUM]);
        }
    }
    if (m->plan.dac) {
        if (m->dac_valid) task_write(&w, "DAC 最新样点 %u（%02XH）。\n", m->dac, m->dac);
        else task_write(&w, "DAC 等待规则输出样点。\n");
        write_history_summary(&w, "DAC", &m->dac_history);
        if (m->plan.dac_table)
            task_write(&w, "DAC 样点表 %u 项，%s，剩余 %u 轮。\n", m->spec.dac_sample_count,
                m->dac_play.paused ? "已暂停" : m->dac_play.playing ?
                    (m->dac_play.reverse ? "反向播放中" : "播放中") : "已停止",
                m->dac_play.remaining_cycles);
    }
    if (m->plan.sram) {
        if (m->sram_phase != SRAM_IDLE) {
            task_write(&w, "SRAM 校验正在%s，%u / %d 字。\n",
                m->sram_phase == SRAM_WRITING ? "写入" : "回读", m->sram_index, m->spec.sram_words);
        } else if (m->sram_verify_status == 2u) {
            task_write(&w, "SRAM 校验失败，期望 %04XH，回读 %04XH。\n", m->sram_expected, m->sram_actual);
        } else if (m->sram_verify_status == 1u) task_write(&w, "SRAM 校验通过。\n");
        if (m->sram_written)
            task_write(&w, m->sram_write_width == 1u ? "SRAM 最近写入 8000:%04X = %02XH。\n"
                                                    : "SRAM 最近写入 8000:%04X = %04XH。\n",
                m->sram_write_addr, m->sram_write_word);
        for (i = 0; i < COMBO_SRAM_RECORDS; ++i) {
            if (!m->plan.records.record[i].count) continue;
            task_write(&w, "SRAM R%u 读索引 %u，写索引 %u（首条为 0）。\n",
                i + 1u, m->records.read[i], m->records.write[i]);
            if (m->plan.sram_sparse.tracked & (1u << i))
                task_write(&w, "  有效记录 %u 条。\n", m->sram_valid.count[i]);
        }
    }
    task_write(&w, "模型已推进 %lu 轮。以下为规则推演，汇编输出和实验箱分别验证。\n\n", m->passes);
    if (m->event_count > COMBO_MODEL_HISTORY) task_write(&w, "最近 %u 条事件\n", COMBO_MODEL_HISTORY);
    for (i = 0; i < m->log_size; ++i) {
        index = (m->log_next + COMBO_MODEL_HISTORY - m->log_size + i) % COMBO_MODEL_HISTORY;
        task_write(&w, "%s\n", m->log[index]);
    }
    return w.ok ? NULL : "时间线显示缓冲区不足。";
}

static void describe_condition(TaskWriter *w, int condition, int arg)
{
    char state[COMBO_RUNTIME_STATE_TEXT_CAP];
    char expression[16];
    if (combo_runtime_state_format(state, condition, arg)) {
        task_write(w, "%s", state);
        return;
    }
    if (condition == CC_COMPARE_OPERANDS && combo_compare_format(expression, arg)) {
        task_write(w, "%s", expression);
        return;
    }
    task_write(w, "%s", combo_condition_name(condition));
    switch (condition) {
    case CC_ADC_GE: case CC_ADC_LT:
    case CC_VALUE_GE: case CC_VALUE_LT: case CC_VALUE_EQ: case CC_VALUE_NE:
        task_write(w, " %d", arg);
        break;
    case CC_TIME_GE: case CC_TIME_LE:
    case CC_TIME_LEFT_LE: case CC_TIME_LEFT_GE:
        task_write(w, " %d 秒", arg);
        break;
    case CC_SW_MASK: case CC_SW_CLEAR: case CC_LED_MASK:
        task_write(w, "（掩码 %02XH）", (unsigned)arg);
        break;
    case CC_KEY_IS: task_write(w, " %c", digits_hex[arg]); break;
    case CC_DAC_WAVE: task_write(w, " %d（%s）", arg, waves[arg]); break;
    case CC_VAR_EQ: case CC_VAR_NE: case CC_VAR_GE: case CC_VAR_LT:
        task_write(w, "（V%u，比较值 %u）", (unsigned)arg >> 16, (unsigned)arg & 65535u); break;
    case CC_CLOCK_RUNNING: case CC_CLOCK_PAUSED: case CC_CLOCK_DONE:
        task_write(w, "（T%d）", arg); break;
    }
}

static void describe_action(TaskWriter *w, const ComboRule *r)
{
    static const char *const freeze_labels[] = {"继续更新", "冻结内容", "翻转冻结状态"};
    static const char *const blink_labels[] = {"点亮", "熄灭", "翻转亮灭"};
    static const char *const patterns[] = {"从 0000H 递增", "55AAH 与 AA55H 交替", "全 FFFFH"};
    static const char *const led_ops[] = {"熄灭", "点亮", "翻转"};
    int start, width, radix = 10;
    unsigned reload;
    switch (r->action) {
    case CA_DISPLAY_TEXT: task_write(w, "数码管显示 %0*u", r->extra, (unsigned)r->arg); break;
    case CA_DISPLAY_FREEZE: task_write(w, "数码管%s", freeze_labels[r->arg]); break;
    case CA_DISPLAY_BLINK: task_write(w, "数码管%s", blink_labels[r->arg]); break;
    case CA_ZONE_BLINK:
        task_write(w, "数码位掩码 %02XH（位 0 对应 X1）%s", (unsigned)r->arg, blink_labels[r->extra]);
        break;
    case CA_ZONE_FREEZE:
        task_write(w, "数码位掩码 %02XH（位 0 对应 X1）%s", (unsigned)r->arg, freeze_labels[r->extra]);
        break;
    case CA_ZONE_HOLD_VISIBLE:
        task_write(w, "数码位掩码 %02XH（位 0 对应 X1）%s", (unsigned)r->arg,
                   r->extra == 0 ? "恢复实时显示" :
                   r->extra == 1 ? "保持当前画面" : "切换保持画面状态");
        break;
    case CA_DISPLAY_TIME_AT:
        task_write(w, "数码管从 X%d 起显示 4 位分秒（MMSS）", r->arg);
        break;
    case CA_DISPLAY_ADC_HEX_AT:
        task_write(w, "数码管从 X%d 起显示 2 位 ADC 十六进制", r->arg);
        break;
    case CA_DISPLAY_ADC_AT:
    case CA_DISPLAY_VALUE_AT:
    case CA_DISPLAY_SECONDS_AT:
        task_write(w, "数码管从 X%d 起以 %d 位十进制显示%s", r->arg, r->extra,
            r->action == CA_DISPLAY_ADC_AT ? " ADC 值" :
            r->action == CA_DISPLAY_VALUE_AT ? "通用值" : "秒数");
        break;
    case CA_DISPLAY_SHIFT:
        task_write(w, "数码管内容向 X%d 移 %d 位（%s）", r->arg < 0 ? 1 : 6,
            r->arg < 0 ? -r->arg : r->arg, r->extra ? "循环" : "补空");
        break;
    case CA_LED_SET:
    case CA_DAC_SET: task_write(w, "%s为 %02XH", combo_action_name(r->action), (unsigned)r->arg); break;
    case CA_LED_SHIFT:
    case CA_LED_SHIFT_ZERO:
        task_write(w, "LED 向%s移 %d 位（%s）", r->arg < 0 ? " D0 " : " D7 ",
            r->arg < 0 ? -r->arg : r->arg, r->action == CA_LED_SHIFT ? "循环" : "补零");
        break;
    case CA_LED_BITS:
        task_write(w, "%s掩码 %02XH 对应的 LED", led_ops[r->extra], (unsigned)r->arg);
        break;
    case CA_DAC_STEP: task_write(w, "DAC 输出%s的下一样点", waves[r->arg]); break;
    case CA_DAC_SELECT: task_write(w, "将 DAC 波形选为%s", waves[r->arg]); break;
    case CA_TIMER_STOP:
        task_write(w, "停止计时并保留当前值%s", r->arg ? "，随后触发到时事件" : "");
        break;
    case CA_SRAM_VERIFY: task_write(w, "SRAM 写入回读（%s）", patterns[r->arg]); break;
    case CA_SRAM_LOAD_VALUE:
    case CA_SRAM_STORE_VALUE:
        task_write(w, "%s（字索引 %d，校验期间跳过）", combo_action_name(r->action), r->arg);
        break;
    case CA_SRAM_CAPTURE_FIELDS:
        task_write(w, "写入多字段 SRAM 记录。多个字段通过共用索引定位。\n  ");
        combo_sram_capture_describe(r->arg, r->extra, w);
        break;
    case CA_SRAM_READ_FIELDS:
        task_write(w, "从所选 SRAM 记录读取同一索引。\n  ");
        combo_sram_group_read_describe(r->arg, r->extra, w);
        break;
    case CA_VALUE_SET:
    case CA_FLAG_SET: task_write(w, "%s为 %d", combo_action_name(r->action), r->arg); break;
    case CA_VALUE_ADD: task_write(w, "变量 %+d，结果限制在 0～65535", r->arg); break;
    case CA_USER_CALL:
        task_write(w, "调用 C_USER_%d，填写标记内的指令后核对实际输出", r->arg);
        break;
    case CA_PIT_WAVE:
        reload = combo_pit_reload((unsigned)r->arg);
        task_write(w, "8254 OUT0 输出方波，目标周期 %d ms，装入 %04XH（约 %.3f ms）",
            r->arg, reload, reload / 18.432);
        break;
    case CA_VAR_STEP_LIMIT:
        task_write(w, "V%d 加一，%s", r->arg, r->extra < 0 ? "越过上限回到 0" : "到达上限后保持");
        task_write(w, "，上限 %u", (unsigned)(r->extra < 0 ? -r->extra : r->extra));
        break;
    case CA_DELAY_ARM:
        task_write(w, "启动槽 %d 的单次延时，等待 %d ms", r->arg, r->extra);
        break;
    case CA_DELAY_ARM_FULL:
        task_write(w, "启动槽 %d 的单次延时，等待至少 %d ms", r->arg, r->extra);
        break;
    case CA_DELAY_CANCEL: task_write(w, "取消槽 %d 的单次延时", r->arg); break;
    case CA_PERIODIC_ARM:
        task_write(w, "启动或重启周期任务 %d，间隔", r->arg);
        if (r->extra < 0) task_write(w, "取 V%d 的毫秒值，0 表示停止", -r->extra);
        else task_write(w, " %d ms", r->extra);
        break;
    case CA_PERIODIC_PAUSE: {
        static const char *const actions[] = {"暂停", "继续", "切换暂停状态"};
        task_write(w, "%s周期任务 %d", actions[r->extra], r->arg);
        break;
    }
    case CA_PERIODIC_CANCEL: task_write(w, "取消周期任务 %d", r->arg); break;
    case CA_ADC_BAND_SESSION:
        task_write(w, "%s ADC 确认会话 %d",
                   r->extra == COMBO_ADC_BAND_SESSION_ARM ? "开始或重新开始" : "结束", r->arg);
        break;
    case CA_ADC_BAND_MEAN:
        task_write(w, "将本次确认样本的整数均值");
        if (r->arg) task_write(w, "写入 V%d", r->arg);
        else task_write(w, "输出到 DAC");
        break;
    case CA_DISPLAY_WINDOW: combo_display_window_describe(r, w); break;
    case CA_DIGIT_INPUT: combo_digit_input_describe(r, w); break;
    case CA_EXT_ARM:
        task_write(w, "等待 KK%d+ 输入至 CLK0 的 %d 个脉冲，装入初值 %04XH",
                   r->extra, r->arg, combo_ext_preload((unsigned)r->arg));
        break;
    case CA_ADC_BATCH_START: {
        unsigned repeat, session;
        if (!combo_adc_batch_decode_options(r->extra, &repeat, &session)) break;
        task_write(w, "开始%s收集，每批 %d 个有效 ADC 样本", repeat ? "连续" : "一次", r->arg);
        if (session) task_write(w, "，仅收集确认会话 %u 内新启动的转换", session);
        break;
    }
    case CA_ADC_BATCH_STORE:
        task_write(w, "将上一批的%s写入 V%d", combo_adc_batch_stat_name(r->extra), r->arg);
        break;
    case CA_DAC_TABLE_START: case CA_DAC_TABLE_START_REVERSE:
        task_write(w, "从下一次推进%s播放 DAC 样点表，共 %d 轮",
                   r->action == CA_DAC_TABLE_START_REVERSE ? "反向" : "", r->arg);
        if (r->extra < 0) task_write(w, "，最终保持末样点");
        else task_write(w, "，末样点显示一拍后输出 %02XH", (unsigned)r->extra);
        break;
    case CA_DAC_TABLE_PAUSE: {
        static const char *const modes[] = {"暂停", "恢复", "切换暂停或恢复"};
        task_write(w, "%s DAC 播放，保持输出值和样点进度", modes[r->arg]);
        break;
    }
    case CA_DAC_TABLE_STOP:
        task_write(w, "停止 DAC 样点表");
        if (r->arg >= 0) task_write(w, "并输出 %02XH", (unsigned)r->arg);
        break;
    case CA_VAR_SET: task_write(w, "将 V%d 设为 %d", r->arg, r->extra); break;
    case CA_VAR_ADD: task_write(w, "V%d %+d，结果限制在 0～65535", r->arg, r->extra); break;
    case CA_VAR_ADC: task_write(w, "将有效 ADC 采样码写入 V%d", r->arg); break;
    case CA_VAR_MAX_ADC: task_write(w, "将 V%d 更新为它与有效样本的较大值", r->arg); break;
    case CA_VAR_COPY: task_write(w, "将 V%d 复制到 V%d", r->extra, r->arg); break;
    case CA_VAR_ACC_ADC: task_write(w, "将有效 ADC 采样码累加到 V%d，上限 65535", r->arg); break;
    case CA_VAR_DIV: task_write(w, "将 V%d 除以 %d，保留整数商", r->arg, r->extra); break;
    case CA_VAR_ARITHMETIC: {
        char expression[16];
        if (combo_arith_format(expression, r->extra)) task_write(w, "V%d = %s", r->arg, expression);
        else task_write(w, "变量运算参数无效");
        break;
    }
    case CA_VAR_EXPORT: task_write(w, "将 V%d 写入通用值", r->arg); break;
    case CA_VAR_TO_DAC: task_write(w, "DAC 输出 V%d，上限 FFH", r->arg); break;
    case CA_VAR_SHOW: case CA_CLOCK_SHOW:
        if (r->action == CA_VAR_SHOW ? combo_var_display_range(r->extra, &start, &width, &radix) :
            combo_display_range(r->extra, &start, &width))
            task_write(w, "数码管从 X%d 起以 %d 位显示 %s%d%s", start+1, width,
                r->action == CA_VAR_SHOW ? "V" : "T", r->arg,
                r->action == CA_CLOCK_SHOW ? " 的秒数" : (radix == 16 ? " 的十六进制值" : ""));
        break;
    case CA_CLOCK_START: case CA_CLOCK_PAUSE: case CA_CLOCK_RESET:
        task_write(w, "%s T%d", combo_action_name(r->action), r->arg);
        break;
    default: task_write(w, "%s", combo_action_name(r->action)); break;
    }
}

static void describe_row(TaskWriter *w, const ComboRule *r, int i, int ordered)
{
    static const char *const before_second[] = {" 且 ", " 或 ", " 且（", " 或（", " 或 ", " 且 "};
    static const char *const before_third[] = {" 且 ", " 或 ", " 或 ", " 且 ", "）且 ", "）或 "};
    unsigned key, hold, gap, gesture = combo_gesture_event_kind(r->event);
    task_write(w, "%d. ", i + 1);
    if (r->event == CE_PERIOD) task_write(w, "每 %d ms", r->event_arg);
    else if (r->event == CE_RUN_PERIOD) task_write(w, "计时运行中累计每 %d ms", r->event_arg);
    else if (r->event == CE_SWITCH_CHANGED)
        task_write(w, "PA 开关位变化（掩码 %02XH）", (unsigned)r->event_arg);
    else if (r->event == CE_KEY) task_write(w, "按键 %c", digits_hex[r->event_arg]);
    else if (gesture && combo_gesture_unpack(gesture, r->event_arg, &key, &hold, &gap)) {
        task_write(w, "%s %c（界限 %u ms", combo_event_name(r->event), digits_hex[key], hold);
        if (gap) task_write(w, "，连发间隔 %u ms", gap);
        task_write(w, "）");
    }
    else if (r->event == CE_VAR_CHANGED) task_write(w, "V%d 变化", r->event_arg);
    else if (r->event == CE_CLOCK_DONE) task_write(w, "T%d 到时", r->event_arg);
    else if (r->event == CE_DELAY_DONE) task_write(w, "单次延时槽 %d 到时", r->event_arg);
    else if (r->event == CE_PERIODIC_SLOT) task_write(w, "周期任务 %d 到期", r->event_arg);
    else if (r->event == CE_CHAIN) task_write(w, "接续所在分支动作");
    else if (r->event == CE_ELSE_IF) task_write(w, "此前各条件均未满足");
    else if (r->event == CE_ELSE)
        task_write(w, "%s", ordered ? "此前各条件均不成立时执行" : "主规则条件不成立时执行");
    else task_write(w, "%s", combo_event_name(r->event));
    if (r->condition != CC_ALWAYS || r->logic != CL_SINGLE) {
        task_write(w, "，当");
        if (r->logic == CL_GROUP_AND_C || r->logic == CL_GROUP_OR_C) task_write(w, "（");
        describe_condition(w, r->condition, r->condition_arg);
        if (r->logic >= CL_AND3) {
            const int branch = r->logic - CL_AND3;
            task_write(w, "%s", before_second[branch]);
            describe_condition(w, r->condition2, r->condition_arg2);
            task_write(w, "%s", before_third[branch]);
            describe_condition(w, r->condition3, r->condition_arg3);
            if (r->logic == CL_A_AND_GROUP || r->logic == CL_A_OR_GROUP) task_write(w, "）");
        } else if (r->logic != CL_SINGLE) {
            task_write(w, " %s ", combo_logic_name(r->logic));
            describe_condition(w, r->condition2, r->condition_arg2);
        }
    }
    task_write(w, " → ");
    describe_action(w, r);
    task_write(w, "。\n");
}

static void describe_setup(TaskWriter *w, const Project *project, const ComboPlan *plan)
{
    static const int module_indices[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *const chips[] = {"8255", "8254", "ADC0809", "DAC"};
    static const char *const triggers[] = {"8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    int i, routes[4];
    unsigned mask = asm_expand(project->mask);
    task_write(w, "上电前核对当前工程\n");
    for (i = 0; i < 4; ++i) {
        int io = project->io[i];
        if (!(mask & (1u << module_indices[i]))) continue;
        if (io >= 0 && io <= 3)
            task_write(w, "- %s CS → IOY%d，基址 %04XH。\n", chips[i], io, (unsigned)(0x600 + io * 0x40));
    }
    if (mask & (1u << M_PPI)) task_write(w, "- 8255 控制字 %02XH。\n", (unsigned)project->ppi);
    if (plan->pit_wave) {
        task_write(w, "- CLK0 接 18.432 kHz，核对 GATE0，用示波器观察 OUT0 方波。\n");
    } else if (plan->ext_clock) {
        task_write(w, "- KK%d+ → CLK0，核对 GATE0 为高电平。首个 CLK 装入初值，后续每个 CLK 递减。\n",
            plan->ext_clock);
    } else if (mask & (1u << M_PIT)) {
        task_write(w, "- CLK0 接%s，核对 GATE0。板载时钟下基准节拍约 %.3f ms。\n",
            project->wire.pit_clock == 1 ? "KK1+" : project->wire.pit_clock == 2 ? "KK2+" : "18.432 kHz",
            plan->reload / 18.432);
    }
    routes[0] = mask & (1u << M_PIT) ? project->wire.pit_irq : 0;
    routes[1] = mask & (1u << M_ADC) ? project->wire.adc_irq : 0;
    routes[2] = project->wire.kk1_irq;
    routes[3] = project->wire.kk2_irq;
    if (mask & (1u << M_PIC)) {
        for (i = 0; i < 4; ++i) {
            if (routes[i] == 6 || routes[i] == 7) {
                task_write(w, "- %s → MIR%d（%s）。\n", triggers[i], routes[i],
                    project->irq & (1u << (routes[i] - 6)) ? "放行" : "屏蔽");
            }
        }
    }
    if (mask & (1u << M_SEG)) task_write(w, "- PA0～PA5 位选，PB0～PB7 段选。\n");
    if (mask & (1u << M_KEY)) {
        task_write(w, "- 键盘 Y1～Y4 → PC0～PC3%s。\n",
            plan->display ? "" : "，PA0～PA3 → 显示单元 X1～X4");
    }
    if (plan->led) task_write(w, "- PB0～PB7 接对应 LED。\n");
    if (plan->switches) task_write(w, "- 核对拨动开关与所用 PA 位的对应关系。\n");
    if (mask & (1u << M_ADC_POLL)) task_write(w, "- ADC EOC → PA7，保持 PA 输入。\n");
    if (plan->adc_timeout_ticks)
        task_write(w, "- ADC 超时阈值 %d ms，计 %lu 个基准节拍，包含启动相位保护。\n",
            project->combo.adc_timeout_ms, plan->adc_timeout_ticks);
    if (mask & (1u << M_SRAM)) task_write(w, "- SRAM CS → MY0，监视 8000 段。\n");
    task_write(w, "\n");
}

const char *combo_accept(const ComboSpec *spec, const Project *project, char *out, size_t capacity)
{
    ComboPlan plan;
    TaskWriter w;
    AsmConfig cfg;
    const char *error;
    char wiring[16384];
    int i, first, last, has_run_period = 0, has_adc_timeout = 0, has_else = 0;
    int ordered = 0, has_ordered = 0;
    if (!out || !capacity) return "组合验收报告缓冲区不足。";
    task_writer_init(&w, out, capacity);
    if (!project) return "请先生成组合工程。";
    error = combo_plan(spec, &plan);
    if (error) return error;
    task_write(&w, "组合实验 · TDX 与实验箱验收\n");
    task_write(&w, "在 TDX 打开导出的 ASM，汇编、链接、下载并运行。以下各步按规则预期填写现场记录。\n\n");
    task_config(project, &cfg);
    error = wire_build(&cfg, &project->wire, wiring, sizeof(wiring));
    if (error) task_write(&w, "上电前处理配线。%s\n\n", error);
    else describe_setup(&w, project, &plan);
    task_write(&w, "触发条件与预期动作\n");
    for (i = 0; i < spec->rows; ++i) {
        const ComboRule *r = &spec->rule[i];
        if (!combo_group_member(r->event)) ordered = combo_group_has_else_if(spec, i);
        describe_row(&w, r, i, ordered);
        if (r->event == CE_RUN_PERIOD) has_run_period = 1;
        if (r->event == CE_ADC_TIMEOUT) has_adc_timeout = 1;
        if (r->event == CE_ELSE && !ordered) has_else = 1;
        if (r->event == CE_ELSE_IF) has_ordered = 1;
    }
    if (plan.timer || plan.clocks || plan.pit_wave || plan.delays || plan.ext_clock || plan.gestures || plan.periodic ||
        plan.adc || plan.dac || plan.sram || has_else || has_ordered)
        task_write(&w, "\n边界检查\n");
    if (has_else)
        task_write(&w, "- 让同一事件分别满足和不满足主条件，核对每次只执行对应分支；再改变事件值，确认输出保持。\n");
    if (has_ordered)
        task_write(&w, "- 让同一事件同时满足多个分支条件，核对只执行最靠前的一支。分别测试每支及都不满足的情况。\n");
    if (plan.gestures)
        task_write(&w, "- 在时间界限前松开，再按住至界限，核对短按与长按各自的动作。\n"
                       "- 保持按下检查连发间隔，松手后看输出是否停止。判定从三帧确认及首个新节拍后开始。\n");
    if (plan.pit_wave)
        task_write(&w, "- 每次换档后观察稳定段，测 OUT0 相邻两个上升沿的间隔。\n");
    if (plan.ext_clock)
        task_write(&w, "- 在最后一次脉冲前检查输出，计满后再按一次，确认完成动作只执行一次。\n");
    if (plan.delays)
        task_write(&w, "- 比对启动、取消、重启及到时输出，按 8254 基准节拍核对等待时长。\n");
    if (plan.periodic)
        task_write(&w, "- 切换周期任务间隔并重启，核对 OUT0 基准保持原值。继续后应走完暂停前的剩余完整拍。\n"
                       "- 启动与继续先等首个新边沿，再累计完整节拍。主循环较忙时，到期动作可能延后执行。\n");
    if (plan.timer) task_write(&w, "- 从 %02d:%02d 到 %02d:%02d 推进，观察到终点后的各条动作。\n",
          spec->timer_first / 60, spec->timer_first % 60, spec->timer_last / 60, spec->timer_last % 60);
    if (has_run_period) task_write(&w, "- 在周期未满时暂停，确认继续后按剩余拍数触发。\n");
    for (i = 0; i < COMBO_AUX_CLOCKS; i++) {
        if (!(plan.clocks & (1u << i))) continue;
        combo_clock_range(spec, i+2, &first, &last);
        task_write(&w, "- 核对 T%d 从 %d 秒走到 %d 秒，检查独立暂停和到时动作。\n", i+2, first, last);
    }
    if (plan.adc) {
        task_write(&w, "- 给 ADC 低值、阈值和高值，观察最近一次采样何时更新以及输出何时变化。\n");
    }
    if (has_adc_timeout) task_write(&w, "- 观察%s超时后的输出，核对上次有效采样码和重试规则。\n",
        spec->adc_mode == 1 ? "PA7 查询" : "EOC 中断等待");
    if (plan.dac) task_write(&w, "- 观察 DAC OUT 的样点和波形。\n");
    if (plan.legacy_sram) {
        task_write(&w, "- 在内存窗口核对 8000:%04X 起 %d 个字。\n",
            (unsigned)spec->sram_offset, spec->sram_words);
        if (plan.verify_words) task_write(&w, "- 校验结果分别为 1（通过）或 2（回读差异）。\n");
        if (plan.verify_words && plan.log_adc) task_write(&w, "- 校验覆盖相同范围，随后从起始位置恢复 ADC 记录。\n");
    }
    for (i = 0; i < (int)COMBO_SRAM_RECORDS; ++i) {
        const ComboSramRecord *record = &plan.records.record[i];
        if (!record->count) continue;
        task_write(&w, "- SRAM R%d 从 8000:%04X 起 %u 条，每条 %u 字节，步长 %u 字节。\n",
            i + 1, record->base, record->count, record->width, record->stride);
        task_write(&w, "  核对首条、末条和相邻字节。顺序读写分别在末条后回到首条。\n");
        if (plan.sram_sparse.tracked & (1u << i))
            task_write(&w, "  测试越界索引、重复写同一条和跳过未写记录。清空标记后检查 SRAM 原值。\n");
    }
    task_write(&w, "\n现场记录\n□ TDX 编译链接　□ 下载运行　□ 配线核对　□ 逐条观察\n");
    return w.ok ? NULL : "组合验收报告缓冲区不足。";
}
