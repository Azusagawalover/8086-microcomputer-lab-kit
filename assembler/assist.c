#include "assist.h"
#include "task_rules.h"
#include "combo_rules.h"

#include <stdio.h>
#include <string.h>

#define ASSIST_MASK ((1u << M_COUNT) - 1u)
#define HAS_MODULE(mask, id) (((mask) & (1u << (id))) != 0u)

typedef struct {
    char *text;
    size_t capacity;
    size_t length;
    int failed;
} TextWriter;

typedef struct {
    const char *text;
    size_t length;
} Token;

static char assist_error[512];

static const char *safe_text(const char *text)
{
    return text != NULL ? text : "";
}

static void writer_init(TextWriter *writer, char *text, size_t capacity)
{
    writer->text = text;
    writer->capacity = capacity;
    writer->length = 0u;
    writer->failed = text == NULL || capacity == 0u;
    if (!writer->failed) text[0] = '\0';
}

static void writer_n(TextWriter *writer, const char *text, size_t length)
{
    if (writer->failed) return;
    if (length > writer->capacity - writer->length - 1u) {
        writer->failed = 1;
        return;
    }
    if (length != 0u) {
        memcpy(writer->text + writer->length, text, length);
        writer->length += length;
    }
    writer->text[writer->length] = '\0';
}

static void writer_text(TextWriter *writer, const char *text)
{
    writer_n(writer, text, strlen(text));
}

static int valid_irq(int irq)
{
    return irq == 0 || irq == 6 || irq == 7;
}

static int name_is(const AsmConfig *cfg, const char *name)
{
    return strcmp(safe_text(cfg->name), name) == 0;
}

static int led_preset(const AsmConfig *cfg)
{
    return name_is(cfg, "S01_SWITCH_LED") || name_is(cfg, "S02_IRQ_LED") ||
           name_is(cfg, "S03_PIT_LED") || name_is(cfg, "S08_ADC_DELAY_LED") ||
           name_is(cfg, "S09_ADC_POLL_LED") || name_is(cfg, "S10_ADC_IRQ_LED");
}

static int generated_main(const AsmConfig *cfg)
{
    return strncmp(safe_text(cfg->main), TASK_GENERATED_MARKER,
                   sizeof(TASK_GENERATED_MARKER) - 1u) == 0;
}

static int combo_main(const AsmConfig *cfg)
{
    const char *main_code = safe_text(cfg->main);
    return generated_main(cfg) && strstr(main_code, COMBO_MARKER) != NULL;
}


/* Match the original preset's event source. Edited user code may differ. */
static int preset_route(const AsmConfig *cfg, int *expected_irq)
{
    if (name_is(cfg, "S02_IRQ_LED") || name_is(cfg, "S11_DAC_WAVES")) {
        *expected_irq = 7;
        return 2;
    }
    if (name_is(cfg, "S03_PIT_LED") || name_is(cfg, "S06_COUNTDOWN") ||
        name_is(cfg, "S07_COUNTUP")) {
        *expected_irq = 6;
        return 0;
    }
    if (name_is(cfg, "S10_ADC_IRQ_LED") || name_is(cfg, "S13_ADC_DISPLAY")) {
        *expected_irq = 6;
        return 1;
    }
    return -1;
}

const char *wire_build(const AsmConfig *cfg, const WireConfig *wire,
                       char *out, size_t capacity)
{
    static const int address_modules[4] = {M_PPI, M_PIT, M_ADC, M_DAC};
    static const char *address_names[4] = {"8255", "8254", "ADC0809", "DAC"};
    static const char *clock_names[3] = {"系统18.432kHz时钟输出", "单脉冲KK1+", "单脉冲KK2+"};
    static const char *source_names[4] = {"8254 OUT0", "ADC EOC", "单脉冲KK1+", "单脉冲KK2+"};
    static const int bases[4] = {0x600, 0x640, 0x680, 0x6C0};
    const char *allocated[4];
    const char *mir_sources[2];
    WireConfig defaults;
    unsigned mask;
    unsigned irq_bit;
    int routes[4];
    int index;
    int io;
    int target;
    int route_count;
    int expected_source;
    int expected_irq;
    char line[256];
    TextWriter writer;

    writer_init(&writer, out, capacity);
    if (cfg == NULL) return "配置为空。";
    if (writer.failed) return "接线清单缓冲区不足。";
    if ((cfg->mask & ~ASSIST_MASK) != 0u) return "模块选择无效。";
    mask = asm_expand(cfg->mask);
    memset(&defaults, 0, sizeof(defaults));
    if (wire == NULL) wire = &defaults;
    for (index = 0; index < 4; ++index) allocated[index] = NULL;
    for (index = 0; index < 4; ++index) {
        if (!HAS_MODULE(mask, address_modules[index])) continue;
        io = cfg->io[index];
        if (io < 0 || io > 3) {
            sprintf(assist_error, "请为 %s 选择 IOY0～IOY3。", address_names[index]);
            return assist_error;
        }
        if (allocated[io] != NULL) {
            sprintf(assist_error, "%s 和 %s 同时占用 IOY%d，请修改片选配置。",
                    allocated[io], address_names[index], io);
            return assist_error;
        }
        allocated[io] = address_names[index];
    }
    if (HAS_MODULE(mask, M_PPI)) {
        if ((cfg->ppi & ~0x1B) != 0x80)
            return "请选择有效的8255控制字80H、81H、89H或90H。";
        if ((HAS_MODULE(mask, M_SEG) || HAS_MODULE(mask, M_KEY)) && (cfg->ppi & 0x12))
            return "数码管和键盘需要PA输出，当前90H把PA配置为输入。";
        if (HAS_MODULE(mask, M_KEY) && !(cfg->ppi & 0x01))
            return "键盘需要PC0～PC3输入，请选择81H或89H。";
        if (HAS_MODULE(mask, M_ADC_POLL) && !(cfg->ppi & 0x10))
            return "ADC查询需要PA7输入，请选择8255控制字90H。";
    }
    if (HAS_MODULE(mask, M_PIC) &&
        (cfg->irq == 0u || (cfg->irq & ~3u) != 0u))
        return "请为8259放行实际使用的MIR6或MIR7。";
    if (HAS_MODULE(mask, M_PIT) && (wire->pit_clock < 0 || wire->pit_clock > 2))
        return "8254时钟应选择18.432kHz、KK1+或KK2+。";
    routes[0] = HAS_MODULE(mask, M_PIT) ? wire->pit_irq : 0;
    routes[1] = HAS_MODULE(mask, M_ADC) ? wire->adc_irq : 0;
    routes[2] = wire->kk1_irq;
    routes[3] = wire->kk2_irq;
    mir_sources[0] = mir_sources[1] = NULL;
    route_count = 0;
    for (index = 0; index < 4; ++index) {
        if (!valid_irq(routes[index])) {
            sprintf(assist_error, "%s的中断连接应选不接、MIR6或MIR7。", source_names[index]);
            return assist_error;
        }
        if (routes[index] == 0) continue;
        if (!HAS_MODULE(mask, M_PIC)) {
            sprintf(assist_error, "%s已选择接MIR%d，请先勾选8259模块。",
                    source_names[index], routes[index]);
            return assist_error;
        }
        irq_bit = 1u << (routes[index] - 6);
        if ((cfg->irq & irq_bit) == 0u) {
            sprintf(assist_error, "%s接MIR%d，但当前8259配置没有放行MIR%d。",
                    source_names[index], routes[index], routes[index]);
            return assist_error;
        }
        target = routes[index] - 6;
        if (mir_sources[target] != NULL) {
            sprintf(assist_error, "%s和%s同时驱动MIR%d，请把它们分配到不同MIR或断开其中一路。",
                    mir_sources[target], source_names[index], routes[index]);
            return assist_error;
        }
        mir_sources[target] = source_names[index];
        ++route_count;
    }

    writer_text(&writer, "实验箱接线清单\n\n");
    writer_text(&writer, "按当前勾选模块、IOY片选和外部来源选项生成。断电后接线，CPU选择386档。\n");
    writer_text(&writer, "同一总线信号可通过转换单元分接到多个器件；不同信号各用独立转换组。\n");
    expected_irq = 0;
    expected_source = generated_main(cfg) ? -1 : preset_route(cfg, &expected_irq);
    if (HAS_MODULE(mask, M_PIC) && expected_source >= 0) {
        if (routes[expected_source] == 0) {
            sprintf(line, "待确认：此起始例程原使用%s -> MIR%d产生事件，但当前来源尚未指定MIR路由。请完成实际连接，并核对主循环PIC_TAKE%d。\n",
                    source_names[expected_source], expected_irq, expected_irq);
            writer_text(&writer, line);
        } else if (routes[expected_source] != expected_irq) {
            sprintf(line, "路由已改变：此起始例程原消费MIR%d事件，当前%s接MIR%d。请确认主循环已使用PIC_TAKE%d读取相应事件。\n",
                    expected_irq, source_names[expected_source], routes[expected_source],
                    routes[expected_source]);
            writer_text(&writer, line);
        }
    }
    if (HAS_MODULE(mask, M_PPI)) {
        writer_text(&writer, "\n【8255并行接口】\n");
        writer_text(&writer, "系统XD0～XD7 -> 8255 D0～D7，同序连接。\n");
        writer_text(&writer, "系统XA1 -> 8255 A0；系统XA2 -> 8255 A1。\n");
        writer_text(&writer, "系统IOW# -> 8255 WR；系统IOR# -> 8255 RD。\n");
        sprintf(line, "系统IOY%d -> 8255 CS，基址%04XH。\n",
                cfg->io[0], (unsigned)bases[cfg->io[0]]);
        writer_text(&writer, line);
        sprintf(line, "当前方式控制字%02XH。", (unsigned)cfg->ppi);
        writer_text(&writer, line);
        if (cfg->ppi == 0x80)
            writer_text(&writer, "PA、PB、PC均输出。\n");
        else if (cfg->ppi == 0x81)
            writer_text(&writer, "PA、PB、PC高四位输出，PC低四位输入。\n");
        else if (cfg->ppi == 0x89)
            writer_text(&writer, "PA、PB输出，PC全部输入。\n");
        else if (cfg->ppi == 0x90) writer_text(&writer, "PA输入，PB、PC输出。\n");
        else {
            sprintf(line, "PA%s、PB%s、PC高四位%s、PC低四位%s。\n",
                    cfg->ppi & 0x10 ? "输入" : "输出",
                    cfg->ppi & 0x02 ? "输入" : "输出",
                    cfg->ppi & 0x08 ? "输入" : "输出",
                    cfg->ppi & 0x01 ? "输入" : "输出");
            writer_text(&writer, line);
        }
    }
    if (HAS_MODULE(mask, M_PIT)) {
        writer_text(&writer, "\n【8254定时/计数器】\n");
        writer_text(&writer, "系统XD0～XD7 -> 8254 D0～D7，同序连接。\n");
        writer_text(&writer, "系统XA1 -> 8254 A0；系统XA2 -> 8254 A1。\n");
        writer_text(&writer, "系统IOW# -> 8254 WR；系统IOR# -> 8254 RD。\n");
        sprintf(line, "系统IOY%d -> 8254 CS，计数器0端口%04XH，控制端口%04XH。\n",
                cfg->io[1], (unsigned)bases[cfg->io[1]],
                (unsigned)(bases[cfg->io[1]] + 6));
        writer_text(&writer, line);
        writer_text(&writer, clock_names[wire->pit_clock]);
        writer_text(&writer, " -> 8254 CLK0。\n");
        writer_text(&writer, "8254 GATE0已有上拉，可保持不接；移除把它拉低的旧线。\n");
        if (wire->pit_clock == 0)
            writer_text(&writer, "18.432kHz配初值4800H时，方式3输出周期1秒；方式0按初值计时一次，需软件重装才会再次计时。\n");
        else writer_text(&writer, "当前为人工脉冲计数，初值由题目要求的脉冲次数和工作方式决定。\n");
        if (routes[0] == 0)
            writer_text(&writer, "OUT0当前未指定接入MIR；PIT_OUT0读回查询无需额外OUT0接线。\n");
    }
    if (HAS_MODULE(mask, M_SEG)) {
        writer_text(&writer, "\n【数码管显示】\n");
        writer_text(&writer, "8255 PA0～PA5 -> 显示单元X1～X6，同序连接。\n");
        writer_text(&writer, "8255 PB0～PB7 -> 显示单元A、B、C、D、E、F、G、Dp。\n");
        writer_text(&writer, "本模块显示缓冲区DIGITS[0]对应硬件X1，按X1～X6顺序排列。\n");
    }
    if (HAS_MODULE(mask, M_KEY)) {
        writer_text(&writer, "\n【4×4键盘】\n");
        if (!HAS_MODULE(mask, M_SEG)) {
            writer_text(&writer, "8255 PA0～PA3 -> 键盘/显示单元X1～X4，同序连接。\n");
            if (!generated_main(cfg) || !led_preset(cfg))
                writer_text(&writer, "键盘模块会通过PB输出00H消隐共享数码管；键盘单用无需额外段选连线。\n");
        }
        writer_text(&writer, "键盘Y1～Y4 -> 8255 PC0～PC3，同序连接。\n");
        writer_text(&writer, "X1～X4兼作列扫描。移除PC0～PC3到K开关的旧线。\n");
        writer_text(&writer, "按键编号按行排列为0 1 2 3 / 4 5 6 7 / 8 9 A B / C D E F。\n");
    }
    if (HAS_MODULE(mask, M_ADC)) {
        writer_text(&writer, "\n【ADC0809模数转换】\n");
        writer_text(&writer, "系统XD0～XD7 -> ADC D0～D7，同序连接。\n");
        writer_text(&writer, "系统IOW# -> ADC WR；系统IOR# -> ADC RD。\n");
        sprintf(line, "系统IOY%d -> ADC CS，启动/读取端口%04XH。\n",
                cfg->io[2], (unsigned)bases[cfg->io[2]]);
        writer_text(&writer, line);
        writer_text(&writer, "系统1MHz时钟输出 -> ADC CLK；ADC A、B、C -> GND，选择IN0。\n");
        writer_text(&writer, "电位器ADJ -> ADC IN0，用旋钮改变输入电压。\n");
        if (HAS_MODULE(mask, M_ADC_POLL))
            writer_text(&writer, "ADC EOC -> 8255 PA7，先等待低电平再等待高电平。\n");
        else if (routes[1] == 0)
            writer_text(&writer, "EOC当前未指定接入PA7或MIR；ADC_SAMPLE_DELAY使用软件等待。\n");
    }
    if (HAS_MODULE(mask, M_DAC)) {
        writer_text(&writer, "\n【DAC数模转换】\n");
        writer_text(&writer, "系统XD0～XD7 -> DAC D0～D7，同序连接；系统IOW# -> DAC WR。\n");
        sprintf(line, "系统IOY%d -> DAC CS，样点输出端口%04XH。\n",
                cfg->io[3], (unsigned)bases[cfg->io[3]]);
        writer_text(&writer, line);
        writer_text(&writer, "DAC OUT为模拟波形输出，可接外部示波器测量。\n");
        writer_text(&writer, "仅使用TDX软件示波器时，另接辅助 ADC：ADC CS -> IOY3，CLK -> 1MHz，A/B/C -> GND，数据及WR/RD接系统总线。\n");
        writer_text(&writer, "软件示波器观察DAC时，移除ADJ到ADC IN0的线，改为DAC OUT -> ADC IN0；勿将两路模拟输出并接。\n");
        writer_text(&writer, "若同时勾选ADC模块，需统一ADC_BASE与实际片选并协调采样控制。IOY3已被其他器件占用时应先解决片选冲突。\n");
    }
    if (HAS_MODULE(mask, M_SRAM)) {
        writer_text(&writer, "\n【16位SRAM存储器】\n");
        writer_text(&writer, "系统XA1～XA15 -> SRAM A0～A14；系统XD0～XD15 -> SRAM D0～D15，同序连接。\n");
        writer_text(&writer, "系统BLE# -> SRAM BLE#；系统BHE# -> SRAM BHE#。\n");
        writer_text(&writer, "系统MWR# -> SRAM WR；系统MRD# -> SRAM RD；系统MY0 -> SRAM CS。\n");
        writer_text(&writer, "模板以8000:0000为起点。这里使用存储器读写控制线MWR#/MRD#。\n");
    }
    if (HAS_MODULE(mask, M_PIC)) {
        writer_text(&writer, "\n【系统8259与中断来源】\n");
        writer_text(&writer, "使用实验箱的系统主8259，外部信号接系统MIR输入。\n");
        writer_text(&writer, "系统IR4用于TDX通信，本生成器保留IR4。\n");
        writer_text(&writer, cfg->pic_eoi == ASM_EOI_MANUAL ?
            "EOI模式：手动（ICW4=01H）。中断服务完成后向主8259发送EOI。\n" :
            "EOI模式：自动（ICW4=03H）。主8259在中断确认时自动结束服务状态。\n");
        if ((cfg->irq & 1u) != 0u) writer_text(&writer, "当前放行系统MIR6。\n");
        if ((cfg->irq & 2u) != 0u) writer_text(&writer, "当前放行系统MIR7。\n");
        for (index = 0; index < 4; ++index) {
            if (routes[index] == 0) continue;
            sprintf(line, "%s -> 系统MIR%d。\n", source_names[index], routes[index]);
            writer_text(&writer, line);
        }
        if (generated_main(cfg)) {
            unsigned calls = main_irq_calls(cfg->main);
            for (index = 0; index < 2; ++index) {
                if (mir_sources[index] != NULL && !(calls & (1u << index))) {
                    sprintf(line, "待确认：MIR%d 已接线，当前主循环未调用 PIC_TAKE%d。\n",
                            index + 6, index + 6);
                    writer_text(&writer, line);
                } else if (mir_sources[index] == NULL && (calls & (1u << index))) {
                    sprintf(line, "待确认：主循环使用 PIC_TAKE%d，MIR%d 尚未指定物理事件来源。\n",
                            index + 6, index + 6);
                    writer_text(&writer, line);
                }
            }
        }
        if (route_count == 0)
            writer_text(&writer, "当前未指定外部中断来源。可在接线设置中选择OUT0、EOC、KK1+或KK2+的实际连接。\n");
        writer_text(&writer, "修改MIR路由后，同步检查主循环CALL PIC_TAKE6 / CALL PIC_TAKE7，读取实际接入那一路的事件。\n");
    }
    if (HAS_MODULE(mask, M_PPI) && !HAS_MODULE(mask, M_SEG) &&
        (!HAS_MODULE(mask, M_KEY) || (generated_main(cfg) && led_preset(cfg)))) {
        if (led_preset(cfg)) {
            writer_text(&writer, "\n【当前例程的LED与开关】\n");
            writer_text(&writer, "8255 PB0～PB7 -> LED D0～D7，同序连接。\n");
            if (name_is(cfg, "S01_SWITCH_LED") && !combo_main(cfg)) {
                if (HAS_MODULE(mask, M_ADC_POLL))
                    writer_text(&writer, "逻辑开关K0～K6 -> 8255 PA0～PA6，同序连接。PA7保留给ADC EOC。\n");
                else writer_text(&writer, "逻辑开关K0～K7 -> 8255 PA0～PA7，同序连接。\n");
                if (cfg->ppi != 0x90)
                    writer_text(&writer, "待确认：拨开关例程需要PA输入，通常使用90H；当前控制字已改变。\n");
            }
        } else if (!combo_main(cfg)) {
            writer_text(&writer, "\n【按主程序选用的LED与开关】\n");
            writer_text(&writer, "若主程序通过PB驱动LED，可接8255 PB0～PB7 -> LED D0～D7。\n");
            if (cfg->ppi == 0x90) {
                if (HAS_MODULE(mask, M_ADC_POLL))
                    writer_text(&writer, "若还需读开关，可接K0～K6 -> PA0～PA6；PA7已留给EOC。\n");
                else writer_text(&writer, "若主程序读取PA开关，可接K0～K7 -> PA0～PA7。\n");
            }
            writer_text(&writer, "以上外设按主程序用途选择，未使用的端口可保持不接。\n");
        }
    }
    if (combo_main(cfg) && strstr(safe_text(cfg->main), COMBO_SWITCH_MARKER) != NULL) {
        writer_text(&writer, "\n【组合规则的逻辑开关】\n");
        if (HAS_MODULE(mask, M_ADC_POLL))
            writer_text(&writer, "逻辑开关K0～K6 -> 8255 PA0～PA6，同序连接。PA7保留给ADC EOC。\n");
        else writer_text(&writer, "逻辑开关K0～K7 -> 8255 PA0～PA7，同序连接。\n");
    }
    if (HAS_MODULE(mask, M_PIT) &&
        ((wire->pit_clock == 1 && routes[2] != 0) ||
         (wire->pit_clock == 2 && routes[3] != 0)))
        writer_text(&writer, "\n同一单脉冲已同时选择为CLK0时钟和直接MIR来源，需通过转换单元分线，并核对题目是否需要这两种动作。\n");
    if (writer.failed) return "接线清单缓冲区不足。";
    return NULL;
}

static int space_character(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f';
}

static int symbol_first(unsigned char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           ch == '_' || ch == '@' || ch == '?' || ch == '$';
}

static int symbol_next(unsigned char ch)
{
    return symbol_first(ch) || (ch >= '0' && ch <= '9');
}

static char upper_ascii(char ch)
{
    if (ch >= 'a' && ch <= 'z') return (char)(ch - 'a' + 'A');
    return ch;
}

static int token_equal(Token token, const char *text)
{
    size_t index;
    if (strlen(text) != token.length) return 0;
    for (index = 0u; index < token.length; ++index)
        if (upper_ascii(token.text[index]) != upper_ascii(text[index])) return 0;
    return 1;
}

static int tokens_equal(Token left, Token right)
{
    size_t index;
    if (left.length != right.length) return 0;
    for (index = 0u; index < left.length; ++index)
        if (upper_ascii(left.text[index]) != upper_ascii(right.text[index])) return 0;
    return 1;
}

static size_t skip_space(const char *line, size_t length, size_t position)
{
    while (position < length && space_character(line[position])) ++position;
    return position;
}

static Token read_token(const char *line, size_t length, size_t *position)
{
    Token result;
    size_t start;
    *position = skip_space(line, length, *position);
    start = *position;
    if (start < length && symbol_first((unsigned char)line[start])) {
        ++*position;
        while (*position < length && symbol_next((unsigned char)line[*position])) ++*position;
    }
    result.text = line + start;
    result.length = *position - start;
    return result;
}

static int next_line(const char **cursor, const char **line, size_t *length)
{
    const char *end;
    if (**cursor == '\0') return 0;
    *line = *cursor;
    end = *cursor;
    while (*end != '\0' && *end != '\r' && *end != '\n') ++end;
    *length = (size_t)(end - *line);
    if (*end == '\r') {
        ++end;
        if (*end == '\n') ++end;
    } else if (*end == '\n') ++end;
    *cursor = end;
    return 1;
}

static size_t without_comment(const char *line, size_t length)
{
    size_t index;
    char quote;
    quote = '\0';
    for (index = 0u; index < length; ++index) {
        if (quote != '\0') {
            if (line[index] == quote) {
                if (index + 1u < length && line[index + 1u] == quote) ++index;
                else quote = '\0';
            }
        } else if (line[index] == '\'' || line[index] == '"') quote = line[index];
        else if (line[index] == ';') return index;
    }
    return length;
}

static int defines_symbol(const char *source, Token name)
{
    const char *line;
    const char *cursor;
    size_t length;
    size_t position;
    Token first;
    Token second;
    cursor = safe_text(source);
    while (next_line(&cursor, &line, &length)) {
        length = without_comment(line, length);
        position = 0u;
        first = read_token(line, length, &position);
        if (!tokens_equal(first, name)) continue;
        position = skip_space(line, length, position);
        if (position < length && (line[position] == ':' || line[position] == '=')) return 1;
        second = read_token(line, length, &position);
        if (token_equal(second, "PROC") || token_equal(second, "LABEL") ||
            token_equal(second, "EQU") || token_equal(second, "DB") ||
            token_equal(second, "DW") || token_equal(second, "DD") ||
            token_equal(second, "DQ") || token_equal(second, "DT")) return 1;
    }
    return 0;
}

int user_defines_symbol(const AsmConfig *cfg, const char *symbol)
{
    Token name;
    name.text = symbol;
    name.length = strlen(symbol);
    return defines_symbol(cfg->data, name) || defines_symbol(cfg->init, name) ||
           defines_symbol(cfg->main, name);
}

static Token called_symbol(const char *line, size_t length)
{
    Token opcode;
    Token operand;
    size_t position;
    position = 0u;
    length = without_comment(line, length);
    opcode = read_token(line, length, &position);
    while (opcode.length != 0u) {
        position = skip_space(line, length, position);
        if (position >= length || line[position] != ':') break;
        ++position;
        opcode = read_token(line, length, &position);
    }
    operand.text = line;
    operand.length = 0u;
    if (!token_equal(opcode, "CALL") && !token_equal(opcode, "JMP")) return operand;
    operand = read_token(line, length, &position);
    while (token_equal(operand, "NEAR") || token_equal(operand, "FAR") ||
           token_equal(operand, "PTR") || token_equal(operand, "SHORT"))
        operand = read_token(line, length, &position);
    position = skip_space(line, length, position);
    if (position < length && line[position] == ':' &&
        (token_equal(operand, "CS") || token_equal(operand, "DS") ||
         token_equal(operand, "ES") || token_equal(operand, "SS"))) {
        ++position;
        operand = read_token(line, length, &position);
    }
    return operand;
}

unsigned main_irq_calls(const char *main_code)
{
    const char *cursor = safe_text(main_code);
    const char *line;
    size_t length;
    unsigned calls = 0;
    while (next_line(&cursor, &line, &length)) {
        Token target = called_symbol(line, length);
        if (token_equal(target, "PIC_TAKE6")) calls |= 1u;
        if (token_equal(target, "PIC_TAKE7")) calls |= 2u;
    }
    return calls;
}

static const char *missing_call_error(const char *area, unsigned long line,
                                      Token name, int module)
{
    TextWriter writer;
    char number[32];
    writer_init(&writer, assist_error, sizeof(assist_error));
    writer_text(&writer, "USER ");
    writer_text(&writer, area);
    sprintf(number, " 第%lu行", line);
    writer_text(&writer, number);
    writer_text(&writer, "调用或跳转到 ");
    writer_n(&writer, name.text, name.length);
    writer_text(&writer, "，但未勾选模块“");
    writer_text(&writer, safe_text(asm_modules[module].title));
    writer_text(&writer, "”（");
    writer_text(&writer, safe_text(asm_modules[module].id));
    writer_text(&writer, "）。请勾选该模块或改用你自己定义的入口。");
    if (writer.failed) return "用户代码引用了未勾选模块的入口，请检查CALL/JMP。";
    return assist_error;
}

const char *check_calls(const AsmConfig *cfg)
{
    static const char *areas[3] = {"DATA", "INIT", "MAIN"};
    const char *sources[3];
    const char *cursor;
    const char *line;
    size_t length;
    unsigned mask;
    unsigned long line_number;
    int area;
    int module;
    Token target;
    if (cfg == NULL) return "配置为空。";
    if ((cfg->mask & ~ASSIST_MASK) != 0u) return "模块选择无效。";
    mask = asm_expand(cfg->mask);
    sources[0] = safe_text(cfg->data);
    sources[1] = safe_text(cfg->init);
    sources[2] = safe_text(cfg->main);
    for (area = 0; area < 3; ++area) {
        cursor = sources[area];
        line_number = 0ul;
        while (next_line(&cursor, &line, &length)) {
            ++line_number;
            target = called_symbol(line, length);
            if (target.length == 0u) continue;
            for (module = 0; module < M_COUNT; ++module) {
                if (HAS_MODULE(mask, module)) continue;
                if (!defines_symbol(asm_modules[module].code, target)) continue;
                if (defines_symbol(sources[0], target) ||
                    defines_symbol(sources[1], target) ||
                    defines_symbol(sources[2], target)) break;
                return missing_call_error(areas[area], line_number, target, module);
            }
        }
    }
    return NULL;
}
