#define WIN32_LEAN_AND_MEAN
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include "wireview.h"
#include "combo_rules.h"
#include "theme.h"

#include <stdio.h>
#include <string.h>

#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#endif

#define WIRE_MAX_EDGES 192
#define WIRE_TEXT_SIZE 16384
#define HAS(mask, id) (((mask) & (1u << (id))) != 0u)

enum { PERIPHERAL_NONE = 0, PERIPHERAL_LED, PERIPHERAL_SWITCH };

typedef struct {
    char from[64];
    char to[64];
    int module;
    int peripheral;
} PhysicalWire;

typedef struct {
    PhysicalWire edges[WIRE_MAX_EDGES];
    int count;
    unsigned mask;
} PhysicalWires;

typedef struct {
    char *out;
    size_t capacity;
    size_t used;
    int failed;
} WireWriter;

static char wire_error[768];

static void text_init(WireWriter *writer, char *out, size_t capacity)
{
    writer->out = out;
    writer->capacity = capacity;
    writer->used = 0u;
    writer->failed = out == NULL || capacity == 0u;
    if (!writer->failed) out[0] = '\0';
}

static void text_add(WireWriter *writer, const char *text)
{
    size_t length;
    if (writer->failed) return;
    length = strlen(text);
    if (length > writer->capacity - writer->used - 1u) {
        writer->failed = 1;
        return;
    }
    memcpy(writer->out + writer->used, text, length);
    writer->used += length;
    writer->out[writer->used] = '\0';
}

static const char *project_name(const Project *project)
{
    if (project->preset >= 0 && project->preset < 13)
        return asm_presets[project->preset].id;
    return "CUSTOM";
}

static void project_config(const Project *project, AsmConfig *cfg)
{
    int index;
    memset(cfg, 0, sizeof(*cfg));
    cfg->mask = project->mask;
    for (index = 0; index < 4; ++index) cfg->io[index] = project->io[index];
    cfg->ppi = project->ppi;
    cfg->irq = project->irq;
    cfg->pic_eoi = project->pic_eoi;
    cfg->name = project_name(project);
    cfg->main = project->code[0];
    cfg->data = project->code[1];
    cfg->init = project->code[2];
}

static int has_part_wiring(const Project *project)
{
    return project && (parts_active(&project->parts) ||
        (project->preset == 13 && !project->task.active && !project->combo.active &&
         parts_manual_dac_active(&project->parts, "CUSTOM", project->mask)));
}

static const char *project_wiring(const Project *project, char *out, size_t capacity)
{
    AsmConfig cfg;
    project_config(project, &cfg);
    if (has_part_wiring(project))
        return parts_wiring(&project->parts, &cfg, &project->wire, out, capacity);
    return wire_build(&cfg, &project->wire, out, capacity);
}

static int same_edge(const PhysicalWire *left, const PhysicalWire *right)
{
    return strcmp(left->from, right->from) == 0 && strcmp(left->to, right->to) == 0;
}

static int contains_edge(const PhysicalWires *wires, const PhysicalWire *edge)
{
    int index;
    for (index = 0; index < wires->count; ++index)
        if (same_edge(&wires->edges[index], edge)) return 1;
    return 0;
}

static int edge_add(PhysicalWires *wires, const char *from, const char *to,
                     int module, int peripheral)
{
    PhysicalWire *edge;
    int index;
    for (index = 0; index < wires->count; ++index) {
        edge = &wires->edges[index];
        if (strcmp(edge->from, from) == 0 && strcmp(edge->to, to) == 0) return 1;
    }
    if (wires->count >= WIRE_MAX_EDGES || strlen(from) >= sizeof(edge->from) ||
        strlen(to) >= sizeof(edge->to)) return 0;
    edge = &wires->edges[wires->count++];
    strcpy(edge->from, from);
    strcpy(edge->to, to);
    edge->module = module;
    edge->peripheral = peripheral;
    return 1;
}

static int pin_group(PhysicalWires *wires, const char *from, int from_first,
                      const char *to, int to_first, int count, int module,
                      int peripheral)
{
    int index;
    char source[64];
    char target[64];
    for (index = 0; index < count; ++index) {
        sprintf(source, "%s%d", from, from_first + index);
        sprintf(target, "%s%d", to, to_first + index);
        if (!edge_add(wires, source, target, module, peripheral)) return 0;
    }
    return 1;
}

static int led_preset(int preset)
{
    return preset == 0 || preset == 1 || preset == 2 ||
           preset == 7 || preset == 8 || preset == 9;
}

static int uses_led(const Project *project, unsigned mask)
{
    return !HAS(mask, M_SEG) && led_preset(project->preset) &&
           (!HAS(mask, M_KEY) || strncmp(project->code[0], TASK_GENERATED_MARKER,
                                         sizeof(TASK_GENERATED_MARKER) - 1u) == 0);
}

static int is_combo(const Project *project)
{
    return strncmp(project->code[0], TASK_GENERATED_MARKER,
                   sizeof(TASK_GENERATED_MARKER) - 1u) == 0 &&
           strstr(project->code[0], COMBO_MARKER) != NULL;
}

static int uses_switches(const Project *project)
{
    return is_combo(project) ? strstr(project->code[0], COMBO_SWITCH_MARKER) != NULL
                             : project->preset == 0;
}

static int bus_chip(PhysicalWires *wires, const Project *project,
                     int index, const char *chip, int module, int address_bits)
{
    char target[64];
    char source[64];
    int bit;
    if (!pin_group(wires, "系统XD", 0, chip, 0, 8, module, PERIPHERAL_NONE)) return 0;
    for (bit = 0; bit < address_bits; ++bit) {
        sprintf(source, "系统XA%d", bit + 1);
        if (module == M_PPI) sprintf(target, "8255 A%d", bit);
        else sprintf(target, "8254 A%d", bit);
        if (!edge_add(wires, source, target, module, PERIPHERAL_NONE)) return 0;
    }
    if (module == M_PPI) strcpy(target, "8255 WR");
    else if (module == M_PIT) strcpy(target, "8254 WR");
    else if (module == M_ADC) strcpy(target, "ADC WR");
    else strcpy(target, "DAC WR");
    if (!edge_add(wires, "系统IOW#", target, module, PERIPHERAL_NONE)) return 0;
    if (module != M_DAC) {
        if (module == M_PPI) strcpy(target, "8255 RD");
        else if (module == M_PIT) strcpy(target, "8254 RD");
        else strcpy(target, "ADC RD");
        if (!edge_add(wires, "系统IOR#", target, module, PERIPHERAL_NONE)) return 0;
    }
    sprintf(source, "系统IOY%d", project->io[index]);
    if (module == M_PPI) strcpy(target, "8255 CS");
    else if (module == M_PIT) strcpy(target, "8254 CS");
    else if (module == M_ADC) strcpy(target, "ADC CS");
    else strcpy(target, "DAC CS");
    return edge_add(wires, source, target, module, PERIPHERAL_NONE);
}

static const char *collect_wires(const Project *project, PhysicalWires *wires)
{
    static const char *segments[8] = {"显示单元A", "显示单元B", "显示单元C", "显示单元D",
                                      "显示单元E", "显示单元F", "显示单元G", "显示单元Dp"};
    static const char *clocks[3] = {"系统18.432kHz", "单脉冲KK1+", "单脉冲KK2+"};
    AsmConfig cfg;
    const char *error;
    char validation[WIRE_TEXT_SIZE];
    char source[64];
    char target[64];
    int routes[4];
    const char *route_sources[4];
    int route_modules[4];
    int index;
    int good;
    memset(wires, 0, sizeof(*wires));
    if (project == NULL) return NULL;
    project_config(project, &cfg);
    error = wire_build(&cfg, &project->wire, validation, sizeof(validation));
    if (error != NULL) return error;
    wires->mask = asm_expand(project->mask);
    good = 1;
    if (HAS(wires->mask, M_PPI))
        good &= bus_chip(wires, project, 0, "8255 D", M_PPI, 2);
    if (HAS(wires->mask, M_PIT)) {
        good &= bus_chip(wires, project, 1, "8254 D", M_PIT, 2);
        good &= edge_add(wires, clocks[project->wire.pit_clock], "8254 CLK0", M_PIT, PERIPHERAL_NONE);
    }
    if (HAS(wires->mask, M_SEG)) {
        good &= pin_group(wires, "8255 PA", 0, "显示单元X", 1, 6, M_PPI, PERIPHERAL_NONE);
        for (index = 0; index < 8; ++index) {
            sprintf(source, "8255 PB%d", index);
            good &= edge_add(wires, source, segments[index], M_PPI, PERIPHERAL_NONE);
        }
    }
    if (HAS(wires->mask, M_KEY)) {
        good &= pin_group(wires, "8255 PA", 0, "显示单元X", 1, 4, M_PPI, PERIPHERAL_NONE);
        good &= pin_group(wires, "键盘Y", 1, "8255 PC", 0, 4, M_PPI, PERIPHERAL_NONE);
    }
    if (HAS(wires->mask, M_ADC)) {
        good &= bus_chip(wires, project, 2, "ADC D", M_ADC, 0);
        good &= edge_add(wires, "系统1MHz", "ADC CLK", M_ADC, PERIPHERAL_NONE);
        good &= edge_add(wires, "ADC A", "GND", M_ADC, PERIPHERAL_NONE);
        good &= edge_add(wires, "ADC B", "GND", M_ADC, PERIPHERAL_NONE);
        good &= edge_add(wires, "ADC C", "GND", M_ADC, PERIPHERAL_NONE);
        good &= edge_add(wires, "电位器ADJ", "ADC IN0", M_ADC, PERIPHERAL_NONE);
        if (HAS(wires->mask, M_ADC_POLL))
            good &= edge_add(wires, "ADC EOC", "8255 PA7", M_ADC, PERIPHERAL_NONE);
    }
    if (HAS(wires->mask, M_DAC))
        good &= bus_chip(wires, project, 3, "DAC D", M_DAC, 0);
    if (HAS(wires->mask, M_SRAM)) {
        good &= pin_group(wires, "系统XA", 1, "SRAM A", 0, 15, M_SRAM, PERIPHERAL_NONE);
        good &= pin_group(wires, "系统XD", 0, "SRAM D", 0, 16, M_SRAM, PERIPHERAL_NONE);
        good &= edge_add(wires, "系统BLE#", "SRAM BLE#", M_SRAM, PERIPHERAL_NONE);
        good &= edge_add(wires, "系统BHE#", "SRAM BHE#", M_SRAM, PERIPHERAL_NONE);
        good &= edge_add(wires, "系统MWR#", "SRAM WR", M_SRAM, PERIPHERAL_NONE);
        good &= edge_add(wires, "系统MRD#", "SRAM RD", M_SRAM, PERIPHERAL_NONE);
        good &= edge_add(wires, "系统MY0", "SRAM CS", M_SRAM, PERIPHERAL_NONE);
    }
    routes[0] = HAS(wires->mask, M_PIT) ? project->wire.pit_irq : 0;
    routes[1] = HAS(wires->mask, M_ADC) ? project->wire.adc_irq : 0;
    routes[2] = project->wire.kk1_irq;
    routes[3] = project->wire.kk2_irq;
    route_sources[0] = "8254 OUT0";
    route_sources[1] = "ADC EOC";
    route_sources[2] = "单脉冲KK1+";
    route_sources[3] = "单脉冲KK2+";
    route_modules[0] = M_PIT;
    route_modules[1] = M_ADC;
    route_modules[2] = route_modules[3] = M_PIC;
    for (index = 0; index < 4; ++index) {
        if (routes[index] == 0) continue;
        sprintf(target, "系统MIR%d", routes[index]);
        good &= edge_add(wires, route_sources[index], target, route_modules[index], PERIPHERAL_NONE);
    }
    if (HAS(wires->mask, M_PPI) && uses_led(project, wires->mask)) {
        good &= pin_group(wires, "8255 PB", 0, "LED D", 0, 8, M_PPI, PERIPHERAL_LED);
    }
    if (HAS(wires->mask, M_PPI) && uses_switches(project) &&
        (is_combo(project) || (!HAS(wires->mask, M_SEG) && !HAS(wires->mask, M_KEY))))
        good &= pin_group(wires, "逻辑开关K", 0, "8255 PA", 0,
                          HAS(wires->mask, M_ADC_POLL) ? 7 : 8, M_PPI, PERIPHERAL_SWITCH);
    if (!good) return "规范化接线条目超出内部容量。";
    return NULL;
}

static const char *labeled_error(const char *label, const char *error)
{
    WireWriter writer;
    text_init(&writer, wire_error, sizeof(wire_error));
    text_add(&writer, label);
    text_add(&writer, "接线配置需要先修正：");
    text_add(&writer, error);
    return writer.failed ? "接线配置无效。" : wire_error;
}

/* A custom GPIO project does not declare whether old optional devices
 * remain connected. Keep that uncertainty out of the mandatory removal list.
 */
static int needs_confirmation(const PhysicalWire *edge, const Project *target,
                                const PhysicalWires *target_wires)
{
    if (target == NULL || target->preset < 13 || edge->peripheral == PERIPHERAL_NONE)
        return 0;
    if (!HAS(target_wires->mask, M_PPI)) return 0;
    if (HAS(target_wires->mask, M_SEG) || HAS(target_wires->mask, M_KEY)) return 0;
    if (edge->peripheral == PERIPHERAL_SWITCH && target->ppi != 0x90) return 0;
    return 1;
}

static void print_edge(WireWriter *writer, const char *action, const PhysicalWire *edge)
{
    text_add(writer, action);
    text_add(writer, edge->from);
    text_add(writer, " -> ");
    text_add(writer, edge->to);
    text_add(writer, "\n");
}

static const char *direction_name(int mode)
{
    if (mode == 0x80) return "PA/PB/PC输出";
    if (mode == 0x81) return "PA/PB和PC高位输出，PC低位输入";
    if (mode == 0x89) return "PA/PB输出，PC输入";
    return "PA输入，PB/PC输出";
}

static const char *part_wire_changes(const Project *a, const Project *b, WireWriter *writer)
{
    char wiring[WIRE_TEXT_SIZE + PART_WIRE_CAP];
    const char *error;
    text_add(writer, "部件接线对照\n");
    if (a) {
        error = project_wiring(a, wiring, sizeof(wiring));
        if (error) return labeled_error("原工程", error);
        text_add(writer, "\n【原工程接线】\n");
        text_add(writer, wiring);
    }
    error = project_wiring(b, wiring, sizeof(wiring));
    if (error) return labeled_error("目标工程", error);
    text_add(writer, "\n【目标工程接线】\n");
    text_add(writer, wiring);
    return writer->failed ? "接线对照缓冲区不足。" : NULL;
}

const char *wire_changes(const Project *a, const Project *b,
                          char *out, size_t capacity)
{
    PhysicalWires before;
    PhysicalWires after;
    const char *error;
    WireWriter writer;
    char line[256];
    int removed;
    int added;
    int uncertain;
    int index;
    text_init(&writer, out, capacity);
    if (writer.failed) return "接线差异缓冲区不足。";
    if (b == NULL) return "请先选择目标工程。";
    if (has_part_wiring(a) || has_part_wiring(b)) return part_wire_changes(a, b, &writer);
    error = collect_wires(a, &before);
    if (error != NULL) return labeled_error("原工程", error);
    error = collect_wires(b, &after);
    if (error != NULL) return labeled_error("目标工程", error);
    removed = added = uncertain = 0;
    for (index = 0; index < before.count; ++index) {
        if (contains_edge(&after, &before.edges[index])) continue;
        if (needs_confirmation(&before.edges[index], b, &after)) ++uncertain;
        else ++removed;
    }
    for (index = 0; index < after.count; ++index)
        if (!contains_edge(&before, &after.edges[index])) ++added;
    text_add(&writer, "接线变更清单\n\n");
    sprintf(line, "原工程 -> 目标工程：拔除%d根，新增%d根。\n", removed, added);
    text_add(&writer, line);
    text_add(&writer, "先断电，按下面的物理端点逐根修改；共用总线的其他分支继续保留。\n");
    text_add(&writer, "\n【先拔除】\n");
    if (removed == 0) text_add(&writer, "无确定需要拔除的线。\n");
    for (index = 0; index < before.count; ++index) {
        if (!contains_edge(&after, &before.edges[index]) &&
            !needs_confirmation(&before.edges[index], b, &after))
            print_edge(&writer, "- ", &before.edges[index]);
    }
    text_add(&writer, "\n【再新增】\n");
    if (added == 0) text_add(&writer, "无确定需要新增的线。\n");
    for (index = 0; index < after.count; ++index)
        if (!contains_edge(&before, &after.edges[index]))
            print_edge(&writer, "+ ", &after.edges[index]);
    if (uncertain != 0) {
        text_add(&writer, "\n【目标为自定义GPIO，以下旧线需按代码确认保留】\n");
        for (index = 0; index < before.count; ++index)
            if (!contains_edge(&after, &before.edges[index]) &&
                needs_confirmation(&before.edges[index], b, &after))
                print_edge(&writer, "? ", &before.edges[index]);
    }
    text_add(&writer, "\n【配置与运行核对】\n");
    if (HAS(after.mask, M_PPI)) {
        if (a != NULL && HAS(before.mask, M_PPI) && a->ppi != b->ppi) {
            sprintf(line, "8255控制字由%02XH改为%02XH，方向由“%s”改为“%s”。\n",
                    (unsigned)a->ppi, (unsigned)b->ppi, direction_name(a->ppi), direction_name(b->ppi));
            text_add(&writer, line);
            text_add(&writer, "确认输入脚接开关/EOC，输出脚接LED/位选/段选，避免保留冲突的旧线。\n");
        } else {
            sprintf(line, "目标8255控制字%02XH，%s。\n", (unsigned)b->ppi, direction_name(b->ppi));
            text_add(&writer, line);
        }
    }
    if (HAS(after.mask, M_PIT)) {
        if (b->wire.pit_clock == 0)
            text_add(&writer, "目标CLK0使用18.432kHz。4800H对应1秒计数；方式0需要重装，方式3周期输出。\n");
        else if (b->wire.pit_irq && is_combo(b) && strstr(b->code[0], "\nC_EXT_ARM:")) {
            sprintf(line, "目标用方式0计数，KK%d+接CLK0，OUT0接MIR%d。\n",
                    b->wire.pit_clock, b->wire.pit_irq);
            text_add(&writer, line);
            text_add(&writer, "IOR#接8254 RD，程序通过读回状态确认计满。\n");
            text_add(&writer, "启动后首个CLK只装载，N个实际脉冲对应初值N−1。计满触发一次，重新启动后重新计数。\n");
        }
        else text_add(&writer, "目标CLK0使用单脉冲，按题目脉冲次数设初值。\n");
        text_add(&writer, "GATE0已有内部上拉，可不接；先拔掉把GATE0拉低的旧线。\n");
    }
    if (HAS(after.mask, M_PIC)) {
        sprintf(line, "目标放行MIR6=%s，MIR7=%s，保留系统IR4通信。\n",
                (b->irq & 1u) != 0u ? "是" : "否", (b->irq & 2u) != 0u ? "是" : "否");
        text_add(&writer, line);
        text_add(&writer, "修改MIR接线后，同步检查CALL PIC_TAKE6 / PIC_TAKE7，读取实际路由。\n");
        if (a != NULL && a->irq != b->irq)
            text_add(&writer, "中断放行设置已变化，重新生成、编译并加载程序后再测试。\n");
    }
    if (HAS(after.mask, M_DAC))
        text_add(&writer, "DAC软件示波器的辅助ADC接IOY3属于可选电路，未自动计入上述差异。若使用，应移除ADJ到IN0的线，改接DAC OUT到ADC IN0，并检查IOY3占用。\n");
    if (b->preset >= 13)
        text_add(&writer, "自定义工程的LED/开关用途由主程序决定，完整接线单中的可选提示需自行确认。\n");
    if (removed == 0 && added == 0 && uncertain == 0)
        text_add(&writer, "两份配置的确定物理接线相同；仍请核对端口方向、中断放行和程序参数。\n");
    if (writer.failed) return "接线差异缓冲区不足。";
    return NULL;
}

static COLORREF mix_color(COLORREF a, COLORREF b, int weight)
{
    return RGB((GetRValue(a) * (100 - weight) + GetRValue(b) * weight) / 100,
               (GetGValue(a) * (100 - weight) + GetGValue(b) * weight) / 100,
               (GetBValue(a) * (100 - weight) + GetBValue(b) * weight) / 100);
}

static void fill_rect_color(HDC dc, const RECT *rect, COLORREF fill)
{
    HBRUSH brush;
    brush = CreateSolidBrush(fill);
    if (brush == NULL) return;
    FillRect(dc, rect, brush);
    DeleteObject(brush);
}

static void box(HDC dc, const RECT *rect, COLORREF fill, COLORREF border)
{
    HBRUSH brush;
    HBRUSH old_brush;
    HPEN pen;
    HPEN old_pen;
    brush = CreateSolidBrush(fill);
    pen = CreatePen(PS_SOLID, 1, border);
    if (brush == NULL || pen == NULL) {
        if (brush != NULL) DeleteObject(brush);
        if (pen != NULL) DeleteObject(pen);
        return;
    }
    old_brush = (HBRUSH)SelectObject(dc, brush);
    old_pen = (HPEN)SelectObject(dc, pen);
    RoundRect(dc, rect->left, rect->top, rect->right, rect->bottom, 7, 7);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
}

static void draw_text(HDC dc, RECT area, const char *text, COLORREF color, UINT flags)
{
    WCHAR wide[512];
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, 512)) wide[0] = 0;
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, wide, -1, &area, flags | DT_NOPREFIX | DT_END_ELLIPSIS);
}

static void draw_part_wiring(HDC dc, RECT area, RECT heading, const Project *project,
                             COLORREF foreground, COLORREF muted, COLORREF error_color)
{
    char wiring[WIRE_TEXT_SIZE + PART_WIRE_CAP];
    char preview[480];
    const char *error = project_wiring(project, wiring, sizeof(wiring));
    const char *content;
    size_t length;
    draw_text(dc, heading, "部件接线预览 · 完整接线见文字清单", foreground,
              DT_SINGLELINE | DT_VCENTER);
    area.top = heading.bottom + 5;
    area.left = heading.left;
    area.right = heading.right;
    if (error) {
        draw_text(dc, area, error, error_color, DT_WORDBREAK);
        return;
    }
    content = strstr(wiring, "【自定义部件模式】");
    if (!content) content = wiring;
    length = strlen(content);
    if (length >= sizeof(preview)) {
        length = sizeof(preview) - 1;
        while (((unsigned char)content[length] & 0xC0u) == 0x80u) --length;
    }
    memcpy(preview, content, length);
    preview[length] = '\0';
    draw_text(dc, area, preview, muted, DT_WORDBREAK);
}

static void connector(HDC dc, int x1, int y, int x2, COLORREF color, int dotted)
{
    HPEN pen;
    HPEN old;
    pen = CreatePen(dotted ? PS_DOT : PS_SOLID, 1, color);
    if (pen == NULL) return;
    old = (HPEN)SelectObject(dc, pen);
    MoveToEx(dc, x1, y, NULL);
    LineTo(dc, x2, y);
    if (!dotted) {
        MoveToEx(dc, x2 - 4, y - 3, NULL);
        LineTo(dc, x2, y);
        LineTo(dc, x2 - 4, y + 3);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

static int module_changed(const PhysicalWires *a, const PhysicalWires *b,
                            const Project *target, int module)
{
    int index;
    for (index = 0; index < a->count; ++index)
        if (a->edges[index].module == module && !contains_edge(b, &a->edges[index]) &&
            !needs_confirmation(&a->edges[index], target, b)) return 1;
    for (index = 0; index < b->count; ++index)
        if (b->edges[index].module == module && !contains_edge(a, &b->edges[index])) return 1;
    return 0;
}

static void chip_label(char *out, int module, const Project *project)
{
    if (module == M_PPI) sprintf(out, "8255  IOY%d / %02XH", project->io[0], (unsigned)project->ppi);
    else if (module == M_PIT) sprintf(out, "8254  IOY%d", project->io[1]);
    else if (module == M_PIC) strcpy(out, "系统内部8259");
    else if (module == M_ADC) sprintf(out, "ADC0809  IOY%d", project->io[2]);
    else if (module == M_DAC) sprintf(out, "DAC  IOY%d", project->io[3]);
    else strcpy(out, "SRAM  MY0");
}

static void endpoint_label(char *out, int module, const Project *project, unsigned mask)
{
    if (module == M_PPI) {
        if (HAS(mask, M_SEG) && HAS(mask, M_KEY)) strcpy(out, "数码管 + 矩阵键盘");
        else if (HAS(mask, M_SEG)) strcpy(out, "X1～X6 / A～Dp");
        else if (HAS(mask, M_KEY)) strcpy(out, uses_led(project, mask) ?
                                          "矩阵键盘 / LED D0～D7" : "X1～X4 / Y1～Y4");
        else if (led_preset(project->preset)) strcpy(out, uses_switches(project) ?
                                                         "逻辑开关 / LED" : "LED D0～D7");
        else if (is_combo(project) && uses_switches(project)) strcpy(out, "逻辑开关输入");
        else strcpy(out, "PA / PB / PC端口");
    } else if (module == M_PIT) {
        if (project->wire.pit_irq != 0)
            sprintf(out, "CLK0 %s / MIR%d", project->wire.pit_clock == 0 ? "18.432kHz" :
                    project->wire.pit_clock == 1 ? "KK1+" : "KK2+", project->wire.pit_irq);
        else sprintf(out, "CLK0 %s", project->wire.pit_clock == 0 ? "18.432kHz" :
                     project->wire.pit_clock == 1 ? "KK1+" : "KK2+");
    } else if (module == M_PIC) {
        if (project->wire.kk1_irq != 0 && project->wire.kk2_irq != 0)
            sprintf(out, "KK1+ M%d / KK2+ M%d", project->wire.kk1_irq, project->wire.kk2_irq);
        else if (project->wire.kk1_irq != 0) sprintf(out, "KK1+ -> MIR%d", project->wire.kk1_irq);
        else if (project->wire.kk2_irq != 0) sprintf(out, "KK2+ -> MIR%d", project->wire.kk2_irq);
        else if ((project->irq & 3u) == 3u) strcpy(out, "放行 MIR6 / MIR7");
        else if (project->irq & 1u) strcpy(out, "放行 MIR6");
        else if (project->irq & 2u) strcpy(out, "放行 MIR7");
        else strcpy(out, "MIR6 / MIR7 未放行");
    } else if (module == M_ADC) {
        if (HAS(mask, M_ADC_POLL)) strcpy(out, "ADJ / EOC -> PA7");
        else if (project->wire.adc_irq != 0) sprintf(out, "ADJ / EOC -> MIR%d", project->wire.adc_irq);
        else strcpy(out, "ADJ -> IN0");
    } else if (module == M_DAC) strcpy(out, "OUT模拟波形");
    else strcpy(out, "8000:0000存储区");
}

void wire_draw(HDC dc, const RECT *rectangle, const Project *a, const Project *b)
{
    static const int order[6] = {M_PPI, M_PIT, M_PIC, M_ADC, M_DAC, M_SRAM};
    PhysicalWires before;
    PhysicalWires after;
    const Project *target;
    const Project *row_project;
    const char *error;
    RECT area;
    RECT heading;
    RECT bus;
    RECT chip;
    RECT endpoint;
    RECT label;
    HFONT font;
    HFONT old_font;
    COLORREF background;
    COLORREF foreground;
    COLORREF muted;
    COLORREF surface;
    COLORREF border;
    COLORREF added_color;
    COLORREF removed_color;
    COLORREF edge_color;
    unsigned union_mask;
    int saved;
    int dark;
    int count;
    int row;
    int index;
    int module;
    int had;
    int has;
    int changed;
    int width;
    int height;
    int row_height;
    int top;
    int left_width;
    int chip_width;
    int end_width;
    int gap;
    int added;
    int removed;
    char text[256];
    if (dc == NULL || rectangle == NULL) return;
    target = b != NULL ? b : a;
    saved = SaveDC(dc);
    area = *rectangle;
    background = theme_background();
    foreground = theme_foreground(THEME_ROLE_DEFAULT);
    muted = theme_foreground(THEME_ROLE_MUTED);
    dark = GetRValue(background) + GetGValue(background) + GetBValue(background) < 384;
    surface = dark ? RGB(24, 33, 45) : RGB(255, 255, 255);
    border = mix_color(background, foreground, dark ? 24 : 22);
    added_color = dark ? RGB(110, 223, 168) : RGB(8, 116, 67);
    removed_color = theme_foreground(THEME_ROLE_ERROR);
    fill_rect_color(dc, &area, background);
    font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
    old_font = NULL;
    if (font != NULL) old_font = (HFONT)SelectObject(dc, font);
    heading = area;
    heading.left += 8;
    heading.right -= 8;
    heading.top += 4;
    heading.bottom = heading.top + 22;
    if (target == NULL) {
        draw_text(dc, heading, "选择工程后显示逻辑接线图", muted, DT_SINGLELINE | DT_VCENTER);
        goto finish;
    }
    if (has_part_wiring(target) || (b && has_part_wiring(a))) {
        draw_part_wiring(dc, area, heading, target, foreground, muted, removed_color);
        goto finish;
    }
    error = collect_wires(b != NULL ? a : NULL, &before);
    if (error == NULL) error = collect_wires(target, &after);
    if (error != NULL) {
        label = area;
        InflateRect(&label, -10, -10);
        draw_text(dc, label, error, removed_color, DT_WORDBREAK);
        goto finish;
    }
    added = removed = 0;
    for (index = 0; index < before.count; ++index)
        if (!contains_edge(&after, &before.edges[index]) &&
            !needs_confirmation(&before.edges[index], target, &after)) ++removed;
    for (index = 0; index < after.count; ++index)
        if (!contains_edge(&before, &after.edges[index])) ++added;
    if (b != NULL && a != NULL) sprintf(text, "目标接线   +%d新增 / -%d移除", added, removed);
    else strcpy(text, "当前逻辑接线");
    draw_text(dc, heading, text, foreground, DT_SINGLELINE | DT_VCENTER);
    if (area.right - area.left >= 600) {
        heading.left = area.right - 250;
        draw_text(dc, heading, "分组示意 · 逐根接线见文字清单", muted,
                   DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    }
    union_mask = before.mask | after.mask;
    count = 0;
    for (index = 0; index < 6; ++index) if (HAS(union_mask, order[index])) ++count;
    if (count == 0) {
        label = area;
        label.top += 35;
        draw_text(dc, label, "当前没有需要外接的硬件模块", muted, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        goto finish;
    }
    width = area.right - area.left - 24;
    height = area.bottom - area.top - 38;
    if (width < 300 || height < 70) {
        label = area;
        label.top += 30;
        draw_text(dc, label, "请扩大窗口查看分组图，或使用文字接线单", muted, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        goto finish;
    }
    left_width = width * 22 / 100;
    chip_width = width * 29 / 100;
    end_width = width * 29 / 100;
    gap = (width - left_width - chip_width - end_width) / 2;
    row_height = (height - (count - 1) * 5) / count;
    if (row_height > 29) row_height = 29;
    top = area.top + 30 + (height - count * row_height - (count - 1) * 5) / 2;
    bus.left = area.left + 12;
    bus.right = bus.left + left_width;
    bus.top = top;
    bus.bottom = top + count * row_height + (count - 1) * 5;
    box(dc, &bus, surface, border);
    label = bus;
    InflateRect(&label, -9, -6);
    if (label.bottom - label.top >= 65)
        draw_text(dc, label, "系统总线\nXD / XA\nIOW / IOR\n时钟 / 存储器", foreground, DT_CENTER | DT_WORDBREAK);
    else draw_text(dc, label, "系统总线", foreground, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    row = 0;
    for (index = 0; index < 6; ++index) {
        module = order[index];
        if (!HAS(union_mask, module)) continue;
        had = HAS(before.mask, module);
        has = HAS(after.mask, module);
        changed = had && has && module_changed(&before, &after, target, module);
        if (had && has && a != NULL && module == M_PPI && a->ppi != target->ppi) changed = 1;
        if (had && has && a != NULL && module == M_PIC && a->irq != target->irq) changed = 1;
        row_project = has ? target : a;
        chip.left = bus.right + gap;
        chip.right = chip.left + chip_width;
        chip.top = top + row * (row_height + 5);
        chip.bottom = chip.top + row_height;
        endpoint.left = chip.right + gap;
        endpoint.right = endpoint.left + end_width;
        endpoint.top = chip.top;
        endpoint.bottom = chip.bottom;
        edge_color = !has ? removed_color : (!had || changed) && a != NULL && b != NULL ? added_color : border;
        if (changed) {
            connector(dc, bus.right + 2, (chip.top + chip.bottom) / 2 - 2,
                       chip.left - 3, removed_color, 1);
            connector(dc, bus.right + 2, (chip.top + chip.bottom) / 2 + 2,
                       chip.left - 3, added_color, 0);
        } else connector(dc, bus.right + 2, (chip.top + chip.bottom) / 2,
                         chip.left - 3, edge_color, module == M_PIC || !has);
        connector(dc, chip.right + 2, (chip.top + chip.bottom) / 2,
                   endpoint.left - 3, edge_color, !has);
        box(dc, &chip, surface, edge_color);
        box(dc, &endpoint, surface, edge_color);
        chip_label(text, module, row_project);
        label = chip;
        InflateRect(&label, -7, -1);
        draw_text(dc, label, text, !has ? removed_color : foreground,
                   DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        endpoint_label(text, module, row_project, has ? after.mask : before.mask);
        label = endpoint;
        InflateRect(&label, -7, -1);
        draw_text(dc, label, text, !has ? removed_color : muted,
                   DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        ++row;
    }
finish:
    if (font != NULL) {
        SelectObject(dc, old_font);
        DeleteObject(font);
    }
    if (saved != 0) RestoreDC(dc, saved);
}
