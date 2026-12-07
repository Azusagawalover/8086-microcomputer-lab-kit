typedef struct {
    const char *start, *end;
} TimerField;

typedef struct {
    unsigned channel, mode, clock, gate, source, line;
    unsigned state;
    int read_count;
    double frequency;
    unsigned long count;
    TimerField period;
} TimerChannel;

enum { CHANNEL_SYSTEM_CLOCK, CHANNEL_EXTERNAL_CLOCK, CHANNEL_KK1, CHANNEL_KK2, CHANNEL_CASCADE };
enum { CHANNEL_GATE_HIGH, CHANNEL_GATE_EXTERNAL, CHANNEL_GATE_KK1, CHANNEL_GATE_KK2, CHANNEL_GATE_K0 };
enum { CHANNEL_UNRESOLVED, CHANNEL_RESOLVING, CHANNEL_RESOLVED };
static char channel_error[224];

static unsigned channel_number(TimerField field, unsigned maximum)
{
    unsigned number = 0, digit;
    if (field.start == field.end) return maximum + 1;
    while (field.start < field.end) {
        if (!isdigit((unsigned char)*field.start)) return maximum + 1;
        digit = (unsigned)(*field.start++ - '0');
        if (digit > maximum || number > (maximum - digit) / 10u) return maximum + 1;
        number = number * 10u + digit;
    }
    return number;
}

static int channel_field_is(TimerField field, const char *word)
{
    return token_equals(field.start, field.end, word);
}

static int split_channel_line(const char *start, const char *end, TimerField field[6])
{
    const char *p;
    int i;
    for (i = 0; i < 6; ++i) {
        while (start < end && isspace((unsigned char)*start)) ++start;
        p = start;
        while (p < end && *p != ',') ++p;
        field[i].start = start;
        field[i].end = p;
        while (field[i].end > start && isspace((unsigned char)field[i].end[-1])) --field[i].end;
        if (field[i].end == start) return 0;
        if (p == end) return i >= 4 ? i + 1 : 0;
        start = p + 1;
    }
    return 0;
}

static int channel_clock(TimerChannel *channel, TimerField field)
{
    if (channel_field_is(field, "SYS")) {
        channel->clock = CHANNEL_SYSTEM_CLOCK;
        channel->frequency = 18432;
        return 1;
    }
    if (channel_field_is(field, "KK1") || channel_field_is(field, "KK2")) {
        channel->clock = channel_field_is(field, "KK1") ? CHANNEL_KK1 : CHANNEL_KK2;
        channel->frequency = 0;
        return 1;
    }
    if (field.end - field.start == 4 && token_equals(field.start, field.start + 3, "OUT") &&
        field.start[3] >= '0' && field.start[3] <= '2') {
        channel->clock = CHANNEL_CASCADE;
        channel->source = (unsigned)(field.start[3] - '0');
        return 1;
    }
    if (field.end - field.start >= 2 && token_equals(field.end - 2, field.end, "HZ")) field.end -= 2;
    channel->clock = CHANNEL_EXTERNAL_CLOCK;
    channel->frequency = channel_number(field, 10000000u);
    return channel->frequency >= 1u && channel->frequency <= 10000000u;
}

static int channel_gate(TimerChannel *channel, TimerField field)
{
    if (channel_field_is(field, "HIGH")) channel->gate = CHANNEL_GATE_HIGH;
    else if (channel_field_is(field, "EXT")) channel->gate = CHANNEL_GATE_EXTERNAL;
    else if (channel_field_is(field, "KK1")) channel->gate = CHANNEL_GATE_KK1;
    else if (channel_field_is(field, "KK2")) channel->gate = CHANNEL_GATE_KK2;
    else if (field.end - field.start == 2 && toupper((unsigned char)field.start[0]) == 'K' &&
             field.start[1] >= '0' && field.start[1] <= '7')
        channel->gate = CHANNEL_GATE_K0 + (unsigned)(field.start[1] - '0');
    else return 0;
    return 1;
}

static unsigned long channel_count(TimerField field, double frequency, unsigned mode, int micros)
{
    int last = toupper((unsigned char)field.end[-1]);
    unsigned minimum = mode == 0 ? 1u : 2u;
    unsigned long count;
    if (last == 'N') {
        --field.end;
        count = channel_number(field, 65536u);
    } else {
        if (!frequency && last != 'H') return 0;
        count = parse_period(field.start, field.end, frequency, micros, (int)minimum);
    }
    return count >= minimum && count <= 65536UL ? count : 0;
}

static const char *channel_problem(unsigned line, const char *reason)
{
    sprintf(channel_error, "8254 多通道表第 %u 行%s", line, reason);
    return channel_error;
}

static const char *resolve_channel(TimerChannel *channel, TimerChannel *configured[3], int micros)
{
    TimerChannel *source;
    const char *error;
    int last = toupper((unsigned char)channel->period.end[-1]);
    if (channel->state == CHANNEL_RESOLVED) return NULL;
    if (channel->state == CHANNEL_RESOLVING)
        return channel_problem(channel->line, "参与了 OUT 到 CLK 的循环级联。");
    channel->state = CHANNEL_RESOLVING;
    if (channel->clock == CHANNEL_CASCADE) {
        source = configured[channel->source];
        if (!source) return channel_problem(channel->line, "引用的 OUT 通道未配置。");
        if (source == channel) return channel_problem(channel->line, "不能把自己的 OUT 接回 CLK。");
        if (source->mode == 0)
            return channel_problem(channel->line, "的上游需用方式 2 或方式 3 输出连续时钟。");
        error = resolve_channel(source, configured, micros);
        if (error) return error;
        channel->frequency = source->frequency / source->count;
        if (!channel->frequency && last != 'N' && last != 'H')
            return channel_problem(channel->line, "的级联时钟频率未知，请填直接计数，如 4N 或 0004H。");
    }
    channel->count = channel_count(channel->period, channel->frequency, channel->mode, micros);
    if (!channel->count)
        return channel_problem(channel->line,
            "无效。每行可填 0,3,1s,SYS,HIGH，通道不能重复。");
    channel->state = CHANNEL_RESOLVED;
    return NULL;
}

static void emit_channel_init(PartOutput *out, const TimerChannel *channel,
                              const TimerChannel table[3], unsigned count, unsigned *initialized)
{
    unsigned i, mask = 1u << channel->channel;
    if (*initialized & mask) return;
    /* Arm the downstream counters before their clock source can start. */
    for (i = 0; i < count; ++i)
        if (table[i].clock == CHANNEL_CASCADE && table[i].source == channel->channel)
            emit_channel_init(out, &table[i], table, count, initialized);
    parts_put(out, PART_INIT, "    CALL PART_PIT_RELOAD%u\n", channel->channel);
    *initialized |= mask;
}

static void emit_channel_output(PartOutput *out, const TimerChannel *channel)
{
    unsigned index = channel->channel;
    unsigned control = (index << 6) | 0x30u | (channel->mode << 1);
    unsigned low = (unsigned)(channel->count & 255UL), high = (unsigned)((channel->count >> 8) & 255UL);
    char clock_name[36], gate_name[24];
    static const char *const gates[] = {"保持高", "外部信号", "KK1+", "KK2+"};
    if (channel->clock == CHANNEL_SYSTEM_CLOCK) strcpy(clock_name, "系统 18.432 kHz");
    else if (channel->clock == CHANNEL_EXTERNAL_CLOCK)
        sprintf(clock_name, "外部 %u Hz", (unsigned)channel->frequency);
    else if (channel->clock == CHANNEL_CASCADE)
        sprintf(clock_name, "OUT%u", channel->source);
    else strcpy(clock_name, channel->clock == CHANNEL_KK1 ? "KK1+" : "KK2+");
    if (channel->gate < CHANNEL_GATE_K0) strcpy(gate_name, gates[channel->gate]);
    else sprintf(gate_name, "K%u", channel->gate - CHANNEL_GATE_K0);

    parts_put(out, PART_PROC,
        "\n; 初始化通道 %u，保持 AX、DX 和 FLAGS。\n"
        "PART_PIT_RELOAD%u:\n"
        "    PUSHF\n"
        "    PUSH AX\n"
        "    PUSH DX\n"
        "    CLI\n"
        "    ; · 控制字选定通道和工作方式，并指定低字节、高字节顺序。\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    ; · 写入该通道初值，两个字节共用同一数据端口。\n"
        "    MOV DX,PIT_BASE+%u\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    POP DX\n"
        "    POP AX\n"
        "    POPF\n"
        "    RET\n"
        "\n; 读回通道 %u 状态，AL 位 7 是 OUT 电平。\n"
        "PART_PIT_READ%u:\n"
        "    ; · 先向控制口发状态读回命令，随后从该通道口读 AL。\n"
        "    PUSHF\n"
        "    PUSH DX\n"
        "    CLI\n"
        "    MOV DX,PIT_CTRL\n"
        "    MOV AL,0%02XH\n"
        "    OUT DX,AL\n"
        "    MOV DX,PIT_BASE+%u\n"
        "    IN AL,DX\n"
        "    POP DX\n"
        "    POPF\n"
        "    RET\n", index, index, control, 2u * index, low, high,
        index, index, 0xE0u | (2u << index), 2u * index);
    parts_put(out, PART_WIRE,
        "通道 %u：%s → CLK%u，GATE%u %s%s。方式 %u，控制字 %02XH，初值 %lu（低 %02XH，高 %02XH）。\n",
        index, clock_name, index, index,
        channel->gate == CHANNEL_GATE_HIGH ? "" : "接 ", gate_name,
        channel->mode, control, channel->count, low, high);
    if (channel->clock == CHANNEL_CASCADE && channel->frequency)
        parts_put(out, PART_WIRE, "CLK%u 的标称频率为 %.9g Hz。\n", index, channel->frequency);
    if (channel->frequency)
        parts_put(out, PART_WIRE, "按配置时钟计算 %s %.4f ms。在 OUT%u 观察输出。\n",
            channel->mode == 0 ? "到时约" : "周期约",
            (double)channel->count * 1000.0 / channel->frequency, index);
    else
        parts_put(out, PART_WIRE, "按 %lu 次 CLK 计数。在 OUT%u 观察输出。\n", channel->count, index);
}

static void emit_pit_channels(PartOutput *out, const PartChoice *choice)
{
    static const char default_channels[] = "0,3,1s,SYS,HIGH\n1,2,500ms,SYS,HIGH";
    const char *next = choice->text[0][0] ? choice->text[0] : default_channels;
    const char *end, *start;
    TimerField field[6];
    TimerChannel table[3], *channel, *configured[3] = {NULL, NULL, NULL};
    unsigned line = 0, count = 0, initialized = 0, i;
    int invalid = 0, cascade = 0, fields;
    while (*next) {
        ++line;
        start = next;
        end = strchr(start, '\n');
        next = end ? end + 1 : start + strlen(start);
        if (!end) end = next;
        while (start < end && isspace((unsigned char)*start)) ++start;
        if (start == end) continue;
        if (count == 3 || !(fields = split_channel_line(start, end, field))) { invalid = 1; break; }
        if (fields == 6 && !channel_field_is(field[5], "READ")) {
            out->error = channel_problem(line, "的第六栏只接受 READ，或省略该栏。");
            return;
        }
        channel = &table[count];
        channel->channel = channel_number(field[0], 2u);
        channel->mode = channel_number(field[1], 3u);
        if (channel->channel > 2u || channel->mode > 3u || channel->mode == 1 ||
            configured[channel->channel] ||
            !channel_clock(channel, field[3]) || !channel_gate(channel, field[4])) { invalid = 1; break; }
        channel->period = field[2];
        channel->line = line;
        channel->state = CHANNEL_UNRESOLVED;
        channel->read_count = fields == 6;
        if (channel->clock == CHANNEL_CASCADE) cascade = 1;
        configured[channel->channel] = channel;
        ++count;
    }
    if (!count || invalid) {
        out->error = channel_problem(line ? line : 1u,
            "无效。每行可填 0,3,1s,SYS,HIGH，通道不能重复。");
        return;
    }
    for (i = 0; i < count; ++i) {
        out->error = resolve_channel(&table[i], configured, choice->value[7]);
        if (out->error) return;
    }
    for (i = 0; i < count; ++i) parts_claim_channel(out, (int)table[i].channel);
    parts_route(out, PART_ROUTE_PIT, 0);
    if (out->error) return;
    out->timer_profile = 1;
    parts_put(out, PART_WIRE,
        "8254 多通道独立输出：每行填写 通道,方式,初值或周期,CLK,GATE。"
        "如 0,3,1s,SYS,HIGH。纯计数可写 4N 或 0004H。\n");
    for (i = 0; i < count; ++i) emit_channel_init(out, &table[i], table, count, &initialized);
    for (i = 0; i < count; ++i) {
        channel = &table[i];
        emit_channel_output(out, channel);
        if (channel->read_count)
            emit_pit_latched_count(out, channel->channel, channel->count, channel->mode, 1);
    }
    if (cascade) parts_put(out, PART_WIRE,
        "级联时按上面的 OUT 到 CLK 接线。程序先配置下游，再配置上游。"
        "第一次输出的时刻取决于实际初始电平和各级 GATE。\n");
    parts_put(out, PART_WIRE,
        "子程序 PART_PIT_RELOAD0～2、PART_PIT_READ0～2 按启用的通道生成。"
        "多通道独立输出模式用 OUT 观察或调用读回过程。需定时联动时选带事件的模式。\n");
}
