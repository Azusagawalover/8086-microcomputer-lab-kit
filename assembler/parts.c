#include "parts.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const port_names[] = {"PA", "PB", "PC低四位", "PC高四位"};
static char profile_error[192];

#include "part_links.inc"
#include "part_custom.inc"
#include "preset_overlay.inc"

const PartSpec *parts_spec(int part)
{
    switch (part) {
    case PART_PPI:    return &part_specs_io[0];
    case PART_PIT:    return &part_specs_time[0];
    case PART_PIC:    return &part_specs_time[1];
    case PART_SEG:    return &part_specs_display[0];
    case PART_KEY:    return &part_specs_display[1];
    case PART_ADC:    return &part_specs_analog[0];
    case PART_DAC:    return &part_specs_analog[1];
    case PART_SRAM:   return &part_specs_analog[2];
    case PART_SWITCH: return &part_specs_io[1];
    case PART_LED:    return &part_specs_io[2];
    case PART_PULSE:  return &part_specs_io[3];
    case PART_DELAY:  return &part_specs_io[4];
    case PART_TDX:    return &part_specs_analog[3];
    case PART_LINK:   return &part_spec_link;
    }
    return NULL;
}

int parts_active(const PartsProfile *profile)
{
    int i;
    if (!profile) return 0;
    for (i = 0; i < PART_COUNT; ++i)
        if (profile->item[i].mode) return 1;
    return parts_extensions_active(profile);
}

int parts_manual_dac_active(const PartsProfile *profile, const char *name, unsigned mask)
{
    return profile && name && !strcmp(name, "CUSTOM") && (mask & (1u << M_DAC)) &&
           !profile->item[PART_DAC].mode;
}

static int parts_config_active(const PartsProfile *profile, const AsmConfig *cfg)
{
    return parts_active(profile) || (cfg && parts_manual_dac_active(profile, cfg->name, cfg->mask));
}

void parts_defaults(PartsProfile *profile)
{
    int i, j;
    memset(profile, 0, sizeof(*profile));
    for (i = 0; i < PART_COUNT; ++i) {
        const PartSpec *spec = parts_spec(i);
        for (j = 0; j < PART_FIELDS; ++j)
            profile->item[i].value[j] = spec->fields[j].initial;
    }
}

int parts_pit_events_available(const PartsProfile *profile)
{
    const PartChoice *pit = &profile->item[PART_PIT];
    return ((pit->mode >= 1 && pit->mode <= 4) || pit->mode == 6) &&
           pit->value[5] > 0 && pit->value[5] < PART_PIT_OUT_LATCH;
}

static int choice_count(const char *text)
{
    int count = 1;
    while (*text) if (*text++ == '|') ++count;
    return count;
}

const PartField *parts_field(int part, int field, int mode)
{
    enum { MOTION_MODES = (1u << PART_SEG_RING) | (1u << PART_SEG_BOUNCE) };
    static const PartField motion_direction = {"初始移动方向", "向右|向左", 0, 1, 0, MOTION_MODES};
    static const PartField motion_source = {
        "移动时基", "软件刷新帧|8254 独立节拍|复用 8254 事件|代码调用／联动",
        0, 3, 0, MOTION_MODES
    };
    static const PartField motion_interval = {"移动间隔（帧数／毫秒，0=默认）", NULL, 0, 65535, 0, MOTION_MODES};
    static const PartField motion_hold = {"往返端点", "到端点后下一拍折返|两端各额外停一拍", 0, 1, 0, 1u << PART_SEG_BOUNCE};
    static const PartField pulse = {"锁存触发源", "KK1|KK2", 0, 1, 0, 1u << PART_SEG_PC_LATCH};
    static const PartField initial = {"初始锁存值（0～255）", NULL, 0, 255, 0, 1u << PART_SEG_PC_LATCH};
    static const PartField format = {
        "锁存值显示格式", "原始段码（1 位）|十进制（3 位）|十六进制（2 位）",
        0, 2, 0, 1u << PART_SEG_PC_LATCH
    };
    static const PartField voltage_start = {
        "起始显示位（X1～X4）", NULL, 1, 4, 4, 1u << PART_SEG_ADC_VOLTAGE
    };
    static const PartField voltage_reference = {
        "ADC 参考电压（0.01 V，500 = 5 V）", NULL, 1, 999, 500, 1u << PART_SEG_ADC_VOLTAGE
    };
    static const PartField dac_switch_fields[PART_FIELDS] = {
        {"空闲输出码（0～255）", NULL, 0, 255, 0, 1u << PART_DAC_SWITCH_MAP},
        {0}, {0}, {0}, {0}, {0},
        {"拨码输入端口", "PA|PC", 0, 1, 0, 1u << PART_DAC_SWITCH_MAP},
        {"KK1+ 中断线", "MIR7|MIR6", 0, 1, 0, 1u << PART_DAC_SWITCH_MAP},
        {"8254 样点定时通道", "自动（优先通道 1）|通道 0|通道 1|通道 2",
         0, 3, 0, 1u << PART_DAC_SWITCH_MAP},
        {"拨码有效电平", "高电平有效|低电平有效", 0, 1, 0, 1u << PART_DAC_SWITCH_MAP}
    };
    if (part == PART_DAC && mode == PART_DAC_SWITCH_MAP)
        return &dac_switch_fields[field];
    if (part == PART_SEG && (mode == PART_SEG_RING || mode == PART_SEG_BOUNCE)) {
        if (field == 2) return &motion_direction;
        if (field == 3) return &motion_source;
        if (field == 5) return &motion_interval;
        if (field == 6 && mode == PART_SEG_BOUNCE) return &motion_hold;
    }
    if (part == PART_SEG && mode == PART_SEG_ADC_VOLTAGE) {
        if (field == 0) return &voltage_start;
        if (field == 5) return &voltage_reference;
    }
    if (part == PART_SEG && mode == PART_SEG_PC_LATCH) {
        if (field == 3) return &pulse;
        if (field == 5) return &initial;
        if (field == 9) return &format;
    }
    return &parts_spec(part)->fields[field];
}

const char *parts_validate(const PartsProfile *profile)
{
    int i, j;
    if (!profile) return NULL;
    for (i = 0; i < PART_COUNT; ++i) {
        const PartSpec *spec = parts_spec(i);
        const PartChoice *choice = &profile->item[i];
        if (choice->mode < 0 || choice->mode >= choice_count(spec->modes)) {
            sprintf(profile_error, "%s 的工作方式无效。", spec->name);
            return profile_error;
        }
        if (!choice->mode) continue;
        for (j = 0; j < PART_FIELDS; ++j) {
            const PartField *field = parts_field(i, j, choice->mode);
            int value = choice->value[j];
            if (!field->label || !(field->modes & (1u << choice->mode))) continue;
            if (value < field->min || value > field->max) {
                sprintf(profile_error, "%s 的参数超出范围：%s。", spec->name, field->label);
                return profile_error;
            }
        }
        for (j = 0; j < 2; ++j)
            if (!memchr(choice->text[j], 0, PART_TEXT_CAP))
                return "部件文本参数超过容量。";
    }
    return validate_custom_parts(profile);
}

void parts_put(PartOutput *out, int zone, const char *format, ...)
{
    int length;
    va_list ap;
    size_t room = sizeof(out->zone[zone]) - out->used[zone];
    if (out->error) return;
    va_start(ap, format);
    length = _vsnprintf(out->zone[zone] + out->used[zone], room, format, ap);
    va_end(ap);
    if (length < 0 || (size_t)length >= room) {
        out->zone[zone][PART_ZONE_CAP - 1] = '\0';
        out->error = "部件生成内容超过容量。";
    } else out->used[zone] += (size_t)length;
}

void parts_use(PartOutput *out, int module)
{
    out->cfg.mask |= 1u << module;
}

void parts_direction(PartOutput *out, int port, int input)
{
    if (out->error) return;
    parts_use(out, M_PPI);
    if (out->direction[port] != -1 && out->direction[port] != input) {
        sprintf(profile_error, "8255 %s 同时被配置为输入和输出，请核对部件模式与接线。", port_names[port]);
        out->error = profile_error;
        return;
    }
    out->direction[port] = input;
}

static int *route_slot(PartOutput *out, int source)
{
    switch (source) {
    case PART_ROUTE_PIT: return &out->wire.pit_irq;
    case PART_ROUTE_ADC: return &out->wire.adc_irq;
    case PART_ROUTE_KK1: return &out->wire.kk1_irq;
    default: return &out->wire.kk2_irq;
    }
}

static int source_active(const PartOutput *out, int source)
{
    if (source == PART_ROUTE_PIT) return !!(out->cfg.mask & (1u << M_PIT));
    if (source == PART_ROUTE_ADC) return !!(out->cfg.mask & (1u << M_ADC));
    return 1;
}

void parts_route(PartOutput *out, int source, int mir)
{
    if (out->error) return;
    if (mir != 0 && mir != 6 && mir != 7) {
        out->error = "请选择 MIR6 或 MIR7。";
        return;
    }
    if ((out->claimed_routes & (1u << source)) && *route_slot(out, source) != mir) {
        out->error = "同一个中断信号源被分配了两种路由。";
        return;
    }
    out->claimed_routes |= 1u << source;
    *route_slot(out, source) = mir;
    if (mir) {
        parts_use(out, M_PIC);
        out->cfg.irq |= 1u << (mir - 6);
    }
}

void parts_claim_channel(PartOutput *out, int channel)
{
    if (out->error) return;
    if (channel < 0 || channel > 2 || (out->claimed_channels & (1u << channel))) {
        out->error = "8254 同一个通道重复配置。";
        return;
    }
    parts_use(out, M_PIT);
    out->claimed_channels |= 1u << channel;
}

unsigned long parts_counts_ms(int ms)
{
    return ms > 0 ? (unsigned long)((double)ms * 18.432 + 0.5) : 0;
}

void parts_schedule(PartOutput *out, unsigned long counts, const char *procedure)
{
    if (out->error) return;
    if (counts < 2 || out->job_count >= PART_JOBS) {
        out->error = "8254 周期要求至少两个输入时钟，或定时动作数量已达上限。";
        return;
    }
    out->jobs[out->job_count].counts = counts;
    out->jobs[out->job_count++].procedure = procedure;
}

int parts_name_ok(const char *name)
{
    const unsigned char *p = (const unsigned char *)name;
    if (!p[0] || strlen(name) > 40 || !(isalpha(*p) || *p == '_')) return 0;
    for (; *p; ++p) if (*p > 127 || !(isalnum(*p) || *p == '_')) return 0;
    return 1;
}

static unsigned long gcd(unsigned long a, unsigned long b)
{
    while (b) {
        unsigned long remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

static void build_scheduler(PartOutput *out)
{
    unsigned long clocks, counts, reload;
    unsigned occupied = out->reserved_mir | main_irq_calls(out->cfg.main);
    int channel, irq, index, route, selected_route = 0;
    if (out->error || !out->job_count) return;
    if (!(out->claimed_channels & 1u) && out->cfg.init &&
        (strstr(out->cfg.init, "PIT_MODE") || strstr(out->cfg.init, "PIT_CNT0"))) {
        out->raw_pit_wiring = 1;
        out->claimed_channels |= 1u;
    }
    for (channel = 0; channel < 3; ++channel)
        if (!(out->claimed_channels & (1u << channel))) break;
    if (channel == 3) {
        out->error = "没有空闲的 8254 通道用于公共节拍。";
        return;
    }
    /* A route for an unclaimed counter 0 belongs to the scheduler that
       will program it. Leave a separately configured PIT source reserved. */
    route = out->wire.pit_irq;
    if (channel == 0 && !out->claimed_channels && (route == 6 || route == 7))
        selected_route = route;
    for (index = 0; index < 4; ++index) {
        if (index == PART_ROUTE_PIT && selected_route) continue;
        route = *route_slot(out, index);
        if (source_active(out, index) && (route == 6 || route == 7))
            occupied |= 1u << (route - 6);
    }
    irq = selected_route ? selected_route : ((occupied & 1u) ? 7 : 6);
    if (occupied & (1u << (irq - 6))) {
        out->error = "定时部件需要一个空闲 MIR。请释放 MIR6/MIR7 之一，或改用查询或软件延时。";
        return;
    }
    clocks = out->jobs[0].counts;
    for (index = 1; index < out->job_count; ++index)
        clocks = gcd(clocks, out->jobs[index].counts);
    if (clocks < 2) clocks = 2;
    if (clocks > 65536UL) {
        unsigned long divider = (clocks - 1) / 65536UL + 1;
        clocks /= divider;
    }
    for (index = 0; index < out->job_count; ++index) {
        reload = (out->jobs[index].counts + clocks / 2) / clocks;
        if (!reload || reload > 65535UL) {
            out->error = "多项定时的周期差过大，公共节拍无法容纳，请调整周期或改用软件延时。";
            return;
        }
    }
    out->effective_tick_irq = irq;
    out->timer_profile = 1;
    parts_claim_channel(out, channel);
    parts_use(out, M_PIC);
    out->cfg.irq |= 1u << (irq - 6);
    counts = clocks & 65535UL;
    parts_put(out, PART_INIT,
        "    ; 公共定时节拍，使用 8254 通道 %d，输入 18.432 kHz。\n"
        "    MOV DX,PIT_CTRL\n    MOV AL,0%02XH\n    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+%d\n    MOV AL,0%02lXH\n    OUT DX,AL\n"
        "    MOV AL,0%02lXH\n    OUT DX,AL\n",
        channel, 0x36 + channel * 64, channel * 2, counts & 255UL, counts >> 8);
    parts_put(out, PART_MAIN, "    CALL PART_TICK_SERVICE\n");
    parts_put(out, PART_PROC,
        "\n; 取走 8254 的累计节拍，逐拍更新各动作的分频计数。\n"
        "PART_TICK_SERVICE:\n"
        "    CALL PIC_TAKE%d\n    XOR CH,CH\n    MOV CL,AL\n    OR CX,CX\n"
        "    JNZ PART_TICK_RUN\n    RET\nPART_TICK_RUN:\n    PUSH CX\n", irq);
    parts_put(out, PART_WIRE,
        "公共节拍：系统 18.432 kHz -> CLK%d，GATE%d 保持高，OUT%d -> MIR%d。初值 %lu。\n",
        channel, channel, channel, irq, clocks);
    for (index = 0; index < out->job_count; ++index) {
        reload = (out->jobs[index].counts + clocks / 2) / clocks;
        parts_put(out, PART_DATA, "PART_TICK_%d DW %lu\n", index, reload);
        parts_put(out, PART_PROC,
            "    ; 分频数减到零时执行该动作，随后从初值重新计拍。\n"
            "    DEC PART_TICK_%d\n    JNZ PART_TICK_NEXT_%d\n"
            "    MOV PART_TICK_%d,%lu\n    CALL %s\nPART_TICK_NEXT_%d:\n",
            index, index, index, reload, out->jobs[index].procedure, index);
        if (reload * clocks != out->jobs[index].counts)
            parts_put(out, PART_WIRE, "  %s：实际分频 %lu 拍，目标 %lu 拍。\n",
                      out->jobs[index].procedure, reload * clocks, out->jobs[index].counts);
    }
    parts_put(out, PART_PROC,
        "    ; 恢复还没处理的硬件节拍数，再处理下一拍。\n"
        "    POP CX\n    DEC CX\n    JZ PART_TICK_RETURN\n"
        "    JMP PART_TICK_RUN\nPART_TICK_RETURN:\n    RET\n\n");
}

static const char *prepare(const PartsProfile *profile, const AsmConfig *cfg,
                           const WireConfig *wire, PartOutput *out)
{
    static const int direction_bits[] = {0x10, 0x02, 0x01, 0x08};
    const PartChoice *led = &profile->item[PART_LED];
    const PartChoice *adc = &profile->item[PART_ADC];
    int pic_mode = profile->item[PART_PIC].mode;
    int i, route;
    unsigned occupied = 0, bit;
    const char *error = parts_validate(profile);
    if (error) return error;
    if ((pic_mode == 4 || pic_mode == 5) &&
        ((cfg->mask & ((1u << M_SEG) | (1u << M_KEY))) ||
         profile->item[PART_SEG].mode || profile->item[PART_KEY].mode ||
         profile->item[PART_PIT].mode == 5 || (led->mode && led->value[0] == 0) ||
         (adc->mode && adc->value[8])))
        return "实验三的中断灯模式需要独占 PB。请改用其他端口驱动数据灯，或关闭数码管、键盘和 ADC 的 PB 显示。";
    if (pic_mode == 5 && (adc->mode == 2 || (!adc->mode && (cfg->mask & (1u << M_ADC_POLL)))))
        return "实验三双向流水灯已把 K7 接到 PA7，ADC EOC 请改用中断或软件延时。";
    out->cfg = *cfg;
    out->wire = *wire;
    for (i = 0; i < 4; ++i) out->direction[i] = -1;
    if (cfg->mask & ((1u << M_SEG) | (1u << M_KEY))) {
        parts_direction(out, PART_PA, PART_OUTPUT);
        parts_direction(out, PART_PB, PART_OUTPUT);
    }
    if (cfg->mask & (1u << M_KEY)) parts_direction(out, PART_PCL, PART_INPUT);
    if ((cfg->mask & (1u << M_ADC_POLL)) && !adc->mode)
        parts_direction(out, PART_PA, PART_INPUT);
    preset_overlay_prepare(out, profile);
    if (out->error) return out->error;
    parts_time(out, profile);
    parts_analog(out, profile);
    parts_io(out, profile);
    parts_display(out, profile);
    parts_time_main(out, profile);
    parts_tdx(out, profile);
    preset_overlay_finish(out, profile);
    parts_dac_background(out, profile);
    emit_part_links(out, profile);
    emit_custom_parts(out, profile);
    if (!out->error) parts_key_finish(out, profile);
    if (out->error) return out->error;
    out->cfg.mask = asm_expand(out->cfg.mask);
    for (i = 0; i < 4; ++i) {
        if (out->direction[i] == PART_INPUT) out->cfg.ppi |= direction_bits[i];
        if (out->direction[i] == PART_OUTPUT) out->cfg.ppi &= ~direction_bits[i];
        if (!source_active(out, i)) continue;
        route = *route_slot(out, i);
        if (route != 6 && route != 7) continue;
        bit = 1u << (route - 6);
        if (occupied & bit) return "有两个信号源接到同一 MIR，请重新分配。";
        occupied |= bit;
    }
    build_scheduler(out);
    if (!out->error && parts_manual_dac_active(profile, cfg->name, cfg->mask))
        parts_dac_manual_emit(out, profile, cfg->mask);
    return out->error;
}

const char *parts_resolve(const PartsProfile *profile, const AsmConfig *cfg,
                          const WireConfig *wire, AsmConfig *resolved, WireConfig *routes)
{
    PartOutput *out;
    const char *error;
    *resolved = *cfg;
    *routes = *wire;
    if (!parts_config_active(profile, cfg)) return NULL;
    out = (PartOutput *)calloc(1, sizeof(*out));
    if (!out) return "内存不足，无法配置部件。";
    error = prepare(profile, cfg, wire, out);
    if (!error) {
        *resolved = out->cfg;
        resolved->main = cfg->main;
        resolved->data = cfg->data;
        resolved->init = cfg->init;
        *routes = out->wire;
    }
    free(out);
    return error;
}

static char *join_code(const char *left, const char *right)
{
    size_t a, b;
    char *joined;
    if (!left) left = "";
    if (!right) right = "";
    a = strlen(left);
    b = strlen(right);
    joined = (char *)malloc(a + b + 2);
    if (!joined) return NULL;
    memcpy(joined, left, a);
    joined[a] = '\n';
    memcpy(joined + a + 1, right, b + 1);
    return joined;
}

static int insert_text(char *text, size_t cap, char *position, const char *value)
{
    size_t length = strlen(text), extra = strlen(value);
    if (length + extra >= cap) return 0;
    memmove(position + extra, position, strlen(position) + 1);
    memcpy(position, value, extra);
    return 1;
}

static int apply_template_options(const PartsProfile *profile, const PartOutput *out,
                                  char *code, size_t capacity)
{
    if (profile->item[PART_PIC].mode == 6) {
        char *enable = strstr(code, "    CALL PIC_INSTALL             ;");
        if (!enable || !(enable = strstr(enable, "\n    STI\n")) ||
            !insert_text(code, capacity, enable + 1, "    CALL PART_IRQ_SET_BOOT\n"))
            return 0;
    }
    if (parts_keys_active(profile) && (out->cfg.mask & (1u << M_KEY)) &&
        !(out->cfg.mask & (1u << M_SEG))) {
        static const char prefix[] = "KEY_BLANK_SHARED:\n    MOV AL,0FFH\n    CALL PPI_WRITE_PA\n";
        static const char blank_pb[] = "    XOR AL,AL\n    CALL PPI_WRITE_PB\n";
        char *blank = strstr(code, prefix);
        if (!blank) return 0;
        blank += sizeof(prefix) - 1;
        if (strncmp(blank, blank_pb, sizeof(blank_pb) - 1)) return 0;
        memmove(blank, blank + sizeof(blank_pb) - 1,
                strlen(blank + sizeof(blank_pb) - 1) + 1);
    }
    return 1;
}

static int add_interrupts(PartOutput *out, char *code, size_t cap)
{
    static const char *const labels[] = {"\nPIC_IRQ6:\n", "\nPIC_IRQ7:\n"};
    static const char dac_call[] = "    CALL PART_DAC_ONCE_IRQ\n";
    static const char seg_call[] = "    CALL PART_SEG_CAPTURE_PC\n";
    static const char generic_note[] = "    ; 中断只登记事件，不操作外设；保护本入口使用的通用寄存器与段寄存器。\n";
    static const char wave_note[] = "    ; 保存现场后锁存拨码选择，主循环负责输出。\n";
    static const char seg_note[] = "    ; 保存现场后锁存 PC 输入，显示由主循环刷新。\n";
    static const char combined_note[] = "    ; 保存现场后锁存拨码选择和 PC 显示输入，主循环负责输出。\n";
    int i;
    for (i = 0; i < 2; ++i) {
        char *p, *entry;
        char wrapper[384];
        int dac = out->dac_once_irq == i + 6, seg = out->seg_latch_irq == i + 6;
        const char *note_text = seg ? (dac ? combined_note : seg_note) : NULL;
        if (!out->irq_custom && !dac && !seg) continue;
        entry = strstr(code, labels[i]);
        if (!entry || !(p = strstr(entry, "    MOV DS,AX\n"))) return 0;
        if (!note_text && dac)
            note_text = wave_note;
        if (note_text) {
            char *note = strstr(entry, generic_note);
            if (note && note < p) {
                memmove(note, note + sizeof(generic_note) - 1, strlen(note + sizeof(generic_note) - 1) + 1);
                if (!insert_text(code, cap, note, note_text)) return 0;
                p += (ptrdiff_t)strlen(note_text) - ((ptrdiff_t)sizeof(generic_note) - 1);
            }
        }
        p += strlen("    MOV DS,AX\n");
        if (dac) {
            if (!insert_text(code, cap, p, dac_call)) return 0;
            p += sizeof(dac_call) - 1u;
        }
        if (seg) {
            if (!insert_text(code, cap, p, seg_call)) return 0;
            p += sizeof(seg_call) - 1u;
        }
        if (!out->irq_custom) continue;
        sprintf(wrapper,
            "    PUSH BX\n    PUSH CX\n    PUSH DX\n    PUSH SI\n    PUSH DI\n"
            "    PUSH BP\n    PUSH ES\n    PUSH DS\n%s"
            "    CALL PART_IRQ%d_BODY\n    CLI\n    POP DS\n    POP ES\n"
            "    POP BP\n    POP DI\n    POP SI\n    POP DX\n    POP CX\n    POP BX\n",
            out->irq_sti & (1u << i) ? "    STI\n" : "", i + 6);
        if (!insert_text(code, cap, p, wrapper)) return 0;
        parts_put(out, PART_PROC,
                  "; MIR%d 的动作过程，外层中断入口负责保护现场和 IRET。\n"
                  "PART_IRQ%d_BODY:\n%s\n    RET\n\n", i + 6, i + 6, out->irq_code[i]);
    }
    return !out->error;
}

static void remove_line(char *wiring, const char *start)
{
    char *line = strstr(wiring, start);
    if (line) {
        char *next = strchr(line, '\n');
        if (next) memmove(line, next + 1, strlen(next + 1) + 1);
        else *line = '\0';
    }
}

static void refine_wiring(PartOutput *out, char *wiring)
{
    if (out->timer_profile && !out->raw_pit_wiring) {
        remove_line(wiring, "系统18.432kHz时钟输出 -> 8254 CLK0。");
        remove_line(wiring, "单脉冲KK1+ -> 8254 CLK0。");
        remove_line(wiring, "单脉冲KK2+ -> 8254 CLK0。");
        remove_line(wiring, "8254 GATE0已有上拉");
        remove_line(wiring, "18.432kHz配初值4800H时");
        remove_line(wiring, "当前为人工脉冲计数");
        remove_line(wiring, "OUT0当前未指定接入MIR");
        remove_line(wiring, "8254 OUT0 -> 系统MIR");
    }
    if (out->init_adc) {
        remove_line(wiring, "系统1MHz时钟输出 -> ADC CLK；ADC A、B、C -> GND");
        remove_line(wiring, "电位器ADJ -> ADC IN0");
        remove_line(wiring, "EOC当前未指定接入PA7或MIR");
        parts_put(out, PART_WIRE, "系统 1 MHz -> ADC CLK。\n");
    }
}

static void emit_pit_scope_wiring(PartOutput *out, const PartChoice *pit)
{
    unsigned mask = out->cfg.mask;
    int channel = pit->value[0];

    if (!out->cfg.name || strcmp(out->cfg.name, "LAB06_2") != 0 || pit->mode != 3)
        return;

    parts_put(out, PART_WIRE,
              "实体示波器：探头接 8254 OUT%d，地夹接实验箱 GND。\n", channel);
    if (mask & (1u << M_ADC)) {
        parts_put(out, PART_WIRE,
                  "当前程序已使用 ADC。保留该采样接线时，请用实体示波器观察方波。\n");
        return;
    }
    if (((mask & (1u << M_PPI)) && out->cfg.io[0] == 3) ||
        ((mask & (1u << M_PIT)) && out->cfg.io[1] == 3) ||
        ((mask & (1u << M_DAC)) && out->cfg.io[3] == 3)) {
        parts_put(out, PART_WIRE,
                  "当前工程已占用 IOY3。请用实体示波器，或先释放 IOY3 再接 TDX 软件示波器的辅助 ADC。\n");
        return;
    }
    parts_put(out, PART_WIRE,
              "使用 TDX 软件示波器时另接辅助 ADC0809。"
              "8254 OUT%d -> ADC IN0，移除原来接到 IN0 的 ADJ 或 DAC 输出线。\n"
              "系统 IOY3 -> ADC CS，1 MHz -> ADC CLK，ADC A、B、C -> GND。"
              "系统 XD0～XD7 -> ADC D0～D7，IOW# -> WR，IOR# -> RD。\n"
              "采样由 TDX 软件示波器负责。\n", channel);
    if (pit->value[5] < 2 || pit->value[5] == PART_PIT_OUT_LATCH)
        parts_put(out, PART_WIRE, "当前 OUT%d 无需接 MIR。\n", channel);
}

static const char *emit_wiring(PartOutput *out, const PartsProfile *profile,
                              char *wiring, size_t capacity)
{
    const char *error = wire_build(&out->cfg, &out->wire, wiring, capacity);
    if (error) return error;
    refine_wiring(out, wiring);
    emit_pit_scope_wiring(out, &profile->item[PART_PIT]);
    if (out->error || strlen(wiring) + out->used[PART_WIRE] + 40 >= capacity)
        return "部件接线单超过容量。";
    if (out->used[PART_WIRE]) {
        strcat(wiring, "\n【自定义部件模式】\n");
        strcat(wiring, out->zone[PART_WIRE]);
    }
    return NULL;
}

const char *parts_wiring(const PartsProfile *profile, const AsmConfig *cfg,
                         const WireConfig *wire, char *wiring, size_t capacity)
{
    PartOutput *out;
    const char *error;
    if (!parts_config_active(profile, cfg)) return wire_build(cfg, wire, wiring, capacity);
    out = (PartOutput *)calloc(1, sizeof(*out));
    if (!out) return "内存不足，无法生成部件接线。";
    error = prepare(profile, cfg, wire, out);
    if (!error) error = emit_wiring(out, profile, wiring, capacity);
    free(out);
    if (error && capacity) wiring[0] = '\0';
    return error;
}

const char *parts_build(const PartsProfile *profile, const AsmConfig *cfg,
                        const WireConfig *wire, char *code, size_t code_capacity,
                        char *wiring, size_t wiring_capacity)
{
    PartOutput *out;
    char *data = NULL, *init = NULL, *main = NULL, *end;
    const char *error;
    if (!parts_config_active(profile, cfg)) {
        error = asm_build(cfg, code, code_capacity);
        if (!error) error = check_calls(cfg);
        return error ? error : wire_build(cfg, wire, wiring, wiring_capacity);
    }
    out = (PartOutput *)calloc(1, sizeof(*out));
    if (!out) return "内存不足，无法生成部件。";
    error = prepare(profile, cfg, wire, out);
    if (error) goto done;
    data = join_code(out->cfg.data, out->zone[PART_DATA]);
    init = join_code(out->zone[PART_INIT], out->cfg.init);
    main = join_code(out->zone[PART_MAIN], out->cfg.main);
    if (!data || !init || !main) {
        error = "内存不足，无法拼装部件代码。";
        goto done;
    }
    out->cfg.data = data;
    out->cfg.init = init;
    out->cfg.main = main;
    error = asm_build(&out->cfg, code, code_capacity);
    if (!error) error = check_calls(&out->cfg);
    if (error) goto done;
    if (!apply_template_options(profile, out, code, code_capacity)) {
        error = "无法应用自定义键盘或中断初始化。";
        goto done;
    }
    if (!add_interrupts(out, code, code_capacity)) {
        error = "无法把自定义 ISR 插入通用 8259 模板。";
        goto done;
    }
    end = strstr(code, "\nCODE ENDS\nEND START");
    if (!end || !insert_text(code, code_capacity, end + 1, out->zone[PART_PROC])) {
        error = "部件代码超过预览和导出容量。";
        goto done;
    }
    error = emit_wiring(out, profile, wiring, wiring_capacity);
done:
    if (error) {
        if (code_capacity) code[0] = '\0';
        if (wiring_capacity) wiring[0] = '\0';
    }
    free(data);
    free(init);
    free(main);
    free(out);
    return error;
}
