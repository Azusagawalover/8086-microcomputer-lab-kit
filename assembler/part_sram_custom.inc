enum {
    SRAM_SEQUENCE_RAMP, SRAM_SEQUENCE_TABLE, SRAM_SEQUENCE_ADC, SRAM_SEQUENCE_VARIABLE
};
enum {
    SRAM_SEQUENCE_WRITE, SRAM_SEQUENCE_READ, SRAM_SEQUENCE_VERIFY
};

#define SRAM_SEQUENCE_TABLE_LIMIT 256

typedef struct {
    int width, address_step, data_step, source;
} SramSequence;

static int sram_sequence_token(const char **next, char *value, size_t capacity)
{
    const char *begin = *next, *end = strchr(begin, ',');
    size_t length;
    if (end)
        *next = end + 1;
    else {
        end = begin + strlen(begin);
        *next = NULL;
    }
    while (begin < end && isspace((unsigned char)*begin)) ++begin;
    while (begin < end && isspace((unsigned char)end[-1])) --end;
    length = (size_t)(end - begin);
    if (!length || length >= capacity) return 0;
    memcpy(value, begin, length);
    value[length] = 0;
    return 1;
}

static int sram_sequence_number(const char **next, unsigned limit, int *value)
{
    char token[32];
    unsigned magnitude;
    const char *p = token;
    int sign = 1;
    if (!*next || !sram_sequence_token(next, token, sizeof(token))) return 0;
    if (*p == '+' || *p == '-') {
        if (*p == '-') sign = -1;
        ++p;
    }
    if (parse_values(p, &magnitude, 1, limit) != 1) return 0;
    *value = sign < 0 ? -(int)magnitude : (int)magnitude;
    return 1;
}

static int sram_sequence_options(const char *text, SramSequence *options)
{
    char type[32];
    int bits;
    const char *next = *text ? text : "16,2,1,递增";
    if (!sram_sequence_number(&next, 16u, &bits) || (bits != 8 && bits != 16) ||
        !sram_sequence_number(&next, 16383u, &options->address_step) || !options->address_step ||
        !sram_sequence_number(&next, 65535u, &options->data_step)) return 0;
    options->width = bits / 8;
    options->source = SRAM_SEQUENCE_RAMP;
    if (!next) return 1;
    if (!sram_sequence_token(&next, type, sizeof(type)) || next) return 0;
    if (strcmp(type, "递增") == 0 || ascii_equal(type, "RAMP") || strcmp(type, "0") == 0)
        return 1;
    if (strcmp(type, "表") == 0 || ascii_equal(type, "TABLE") || strcmp(type, "1") == 0)
        options->source = SRAM_SEQUENCE_TABLE;
    else if (ascii_equal(type, "ADC") || strcmp(type, "2") == 0)
        options->source = SRAM_SEQUENCE_ADC;
    else if (strcmp(type, "变量") == 0 || ascii_equal(type, "VAR") || strcmp(type, "3") == 0)
        options->source = SRAM_SEQUENCE_VARIABLE;
    else
        return 0;
    return 1;
}

static int sram_sequence_range(const SramSequence *seq, int start, int count, int *low, int *high)
{
    long last = start + (long)(count - 1) * seq->address_step;
    long first = start;
    if (last < first) {
        first = last;
        last = start;
    }
    last += seq->width - 1;
    if (first < 0 || last > 0x3FFF) return 0;
    if (count > 1 && seq->address_step > -seq->width && seq->address_step < seq->width) return 0;
    *low = (int)first;
    *high = (int)last;
    return 1;
}

static void sram_sequence_table(PartOutput *out, const unsigned *values, int count)
{
    int i;
    parts_put(out, PART_DATA, "PART_SRAM_SEQUENCE_TABLE LABEL WORD\n");
    for (i = 0; i < count; ++i) {
        if ((i & 15) == 0) parts_put(out, PART_DATA, "    DW ");
        parts_put(out, PART_DATA, "%u", values[i]);
        parts_put(out, PART_DATA, ((i & 15) == 15 || i + 1 == count) ? "\n" : ",");
    }
}

static void sram_sequence_initial(PartOutput *out, const SramSequence *seq, int initial,
                                  const char *variable)
{
    if (seq->source == SRAM_SEQUENCE_RAMP) {
        parts_put(out, PART_PROC, "    MOV BP,%d\n", initial);
    } else if (seq->source != SRAM_SEQUENCE_TABLE) {
        if (seq->source == SRAM_SEQUENCE_ADC || seq->width == 1) {
            parts_put(out, PART_PROC, "    XOR AX,AX\n    MOV AL,BYTE PTR %s\n    MOV BP,AX\n",
                      seq->source == SRAM_SEQUENCE_ADC ? "PART_ADC_VALUE" : variable);
        } else {
            parts_put(out, PART_PROC, "    MOV BP,WORD PTR %s\n", variable);
        }
    }
}

static void sram_sequence_next(PartOutput *out, const SramSequence *seq, int entries)
{
    parts_put(out, PART_PROC, "; 返回下一项数据到 AX；BX 保存表内字节偏移或递增序列的当前值。\n"
                              "PART_SRAM_SEQUENCE_NEXT:\n");
    if (seq->source == SRAM_SEQUENCE_TABLE) {
        parts_put(out, PART_PROC,
                  "    MOV AX,PART_SRAM_SEQUENCE_TABLE[BX]\n"
                  "    ADD BX,2\n"
                  "    CMP BX,%d\n"
                  "    JB PART_SRAM_SEQUENCE_NEXT_RET\n"
                  "    XOR BX,BX\n"
                  "PART_SRAM_SEQUENCE_NEXT_RET:\n", entries * 2);
    } else {
        parts_put(out, PART_PROC, "    MOV AX,BX\n");
        if (seq->data_step)
            parts_put(out, PART_PROC, "    ADD BX,%u\n", (unsigned)seq->data_step & 0xFFFFu);
        if (seq->width == 1)
            parts_put(out, PART_PROC, "    XOR AH,AH\n");
    }
    parts_put(out, PART_PROC, "    RET\n");
}

static void sram_sequence_write(PartOutput *out, const SramSequence *seq, int start, int count)
{
    parts_put(out, PART_PROC,
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "    %s\n"
              "; SI 是 SRAM 偏移，CX 是剩余项数。每写一项，SI 加配置的地址步长。\n"
              "PART_SRAM_SEQUENCE_WRITE:\n"
              "    CALL PART_SRAM_SEQUENCE_NEXT\n"
              "    MOV ES:[SI],%s\n"
              "    ADD SI,%d\n"
              "    LOOP PART_SRAM_SEQUENCE_WRITE\n", start, count,
              seq->source == SRAM_SEQUENCE_TABLE ? "XOR BX,BX" : "MOV BX,BP",
              seq->width == 1 ? "AL" : "AX", seq->address_step);
}

static void sram_sequence_read(PartOutput *out, const SramSequence *seq, int start, int count,
                              int verify)
{
    parts_put(out, PART_PROC,
              "    MOV SI,%d\n"
              "    MOV CX,%d\n"
              "    XOR DI,DI\n", start, count);
    if (verify) {
        parts_put(out, PART_PROC, "    %s\n",
                  seq->source == SRAM_SEQUENCE_TABLE ? "XOR BX,BX" : "MOV BX,BP");
    }
    parts_put(out, PART_PROC, "; DI 是 DATA 缓冲的字节偏移，顺序保存从 ES:SI 读回的数据。\n"
                              "PART_SRAM_SEQUENCE_READ:\n");
    if (seq->width == 1) {
        parts_put(out, PART_PROC, "    XOR DX,DX\n    MOV DL,ES:[SI]\n"
                                 "    MOV PART_SRAM_READBACK[DI],DL\n");
    } else {
        parts_put(out, PART_PROC, "    MOV DX,ES:[SI]\n"
                                 "    MOV PART_SRAM_READBACK[DI],DX\n");
    }
    parts_put(out, PART_PROC, "    MOV PART_SRAM_VALUE,DX\n");
    if (verify) {
        parts_put(out, PART_PROC,
                  "    CALL PART_SRAM_SEQUENCE_NEXT\n"
                  "    CMP DX,AX\n"
                  "    JNE PART_SRAM_SEQUENCE_FAIL\n");
    }
    parts_put(out, PART_PROC,
              "    ADD DI,%d\n"
              "    ADD SI,%d\n"
              "    LOOP PART_SRAM_SEQUENCE_READ\n", seq->width, seq->address_step);
}

static void sram_sequence_pending(PartOutput *out, int trigger)
{
    if (trigger == 0) {
        parts_put(out, PART_INIT, "    CALL PART_SRAM_RUN\n");
    } else if (trigger == 1) {
        parts_put(out, PART_MAIN,
                  "    CMP PART_ADC_NEW,0\n"
                  "    JE PART_SRAM_SEQUENCE_IDLE\n"
                  "    CALL PART_SRAM_RUN\n"
                  "PART_SRAM_SEQUENCE_IDLE:\n");
    }
    parts_put(out, PART_MAIN, "    CALL PART_SRAM_POLL\n");
    parts_put(out, PART_PROC,
              "\n; 每轮取走待处理事件，供同轮各条联动读取。\n"
              "PART_SRAM_POLL:\n"
              "    PUSH AX\n"
              "    XOR AL,AL\n"
              "    XCHG AL,PART_SRAM_DONE_PENDING\n"
              "    MOV PART_SRAM_DONE_NEW,AL\n"
              "    XOR AL,AL\n"
              "    XCHG AL,PART_SRAM_FAILED_PENDING\n"
              "    MOV PART_SRAM_FAILED_NEW,AL\n"
              "    POP AX\n"
              "    RET\n");
}

static void sram_custom_emit(PartOutput *out, const PartsProfile *profile)
{
    const PartChoice *item = &profile->item[PART_SRAM];
    const int start = item->value[0], count = item->value[1], initial = item->value[2];
    const int trigger = item->value[3], operation = item->value[4];
    const char *custom = item->text[0];
    const int writing = operation != SRAM_SEQUENCE_READ;
    const int reading = operation != SRAM_SEQUENCE_WRITE;
    const int verify = operation == SRAM_SEQUENCE_VERIFY;
    SramSequence seq;
    unsigned values[SRAM_SEQUENCE_TABLE_LIMIT], limit;
    int low, high, entries = 0;
    if (!sram_sequence_options(item->text[1], &seq)) {
        out->error = "SRAM 序列参数依次填位宽、地址步长、数据步长、来源，例 16,2,1,递增。来源可填递增、表、ADC、变量。";
        return;
    }
    if (!sram_sequence_range(&seq, start, count, &low, &high)) {
        out->error = "SRAM 序列必须位于偏移 0000H～3FFFH，每项不得与下一项重叠。";
        return;
    }
    if ((trigger == 1 || (writing && seq.source == SRAM_SEQUENCE_ADC)) &&
        !profile->item[PART_ADC].mode) {
        out->error = "SRAM 使用 ADC 作为触发或数据源时，请先选择 ADC 细分模式。";
        return;
    }
    limit = seq.width == 1 ? 255u : 65535u;
    if (writing && seq.source == SRAM_SEQUENCE_RAMP && (unsigned)initial > limit) {
        out->error = "SRAM 按字节写入时，初值范围是 0～255。";
        return;
    }
    if (writing && seq.source == SRAM_SEQUENCE_TABLE) {
        entries = parse_values(custom, values, SRAM_SEQUENCE_TABLE_LIMIT, limit);
        if (!entries) {
            out->error = "SRAM 数据表须有 1～256 项，且每项符合所选位宽。";
            return;
        }
        sram_sequence_table(out, values, entries);
    }
    if (writing && seq.source == SRAM_SEQUENCE_VARIABLE && !parts_name_ok(custom)) {
        out->error = "SRAM 数据源选变量时，请在数据表框填写 DATA 中的字节或字变量名。";
        return;
    }
    parts_use(out, M_SRAM);
    parts_put(out, PART_DATA,
              "PART_SRAM_VALUE DW 0          ; 最后读回值\n"
              "PART_SRAM_EXPECTED DW 0       ; 校验失败时的预期值\n"
              "PART_SRAM_FAILED_OFFSET DW 0FFFFH\n"
              "PART_SRAM_PASS DB 0\n"
              "PART_SRAM_DONE_PENDING DB 0\n"
              "PART_SRAM_FAILED_PENDING DB 0\n"
              "PART_SRAM_DONE_NEW DB 0\n"
              "PART_SRAM_FAILED_NEW DB 0\n");
    if (reading)
        parts_put(out, PART_DATA, "PART_SRAM_READBACK D%s %d DUP(0)\n",
                  seq.width == 1 ? "B" : "W", count);

    sram_sequence_pending(out, trigger);
    parts_put(out, PART_PROC,
              "\n; SRAM 序列，从选定字节偏移开始访问实验箱外部存储器。\n"
              "PART_SRAM_RUN:\n"
              "    PUSHF\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    PUSH DX\n"
              "    PUSH SI\n"
              "    PUSH DI\n"
              "    PUSH BP\n"
              "    PUSH ES\n"
              "    MOV AX,SRAM_SEG\n"
              "    MOV ES,AX\n"
              "    MOV PART_SRAM_VALUE,0\n"
              "    MOV PART_SRAM_EXPECTED,0\n"
              "    MOV PART_SRAM_FAILED_OFFSET,0FFFFH\n"
              "    MOV PART_SRAM_PASS,0\n");
    if (writing) {
        sram_sequence_initial(out, &seq, initial, custom);
        sram_sequence_write(out, &seq, start, count);
    }
    if (reading) sram_sequence_read(out, &seq, start, count, verify);
    parts_put(out, PART_PROC, "    MOV PART_SRAM_PASS,1\n");
    if (verify) {
        parts_put(out, PART_PROC,
                  "    JMP PART_SRAM_SEQUENCE_END\n"
                  "; 校验遇到第一个不一致时，记录此项的 SRAM 偏移和期望值。\n"
                  "PART_SRAM_SEQUENCE_FAIL:\n"
                  "    MOV PART_SRAM_FAILED_OFFSET,SI\n"
                  "    MOV PART_SRAM_EXPECTED,AX\n"
                  "    CMP PART_SRAM_FAILED_PENDING,0FFH\n"
                  "    JE PART_SRAM_SEQUENCE_END\n"
                  "    INC PART_SRAM_FAILED_PENDING\n");
    }
    parts_put(out, PART_PROC,
              "PART_SRAM_SEQUENCE_END:\n"
              "    CMP PART_SRAM_DONE_PENDING,0FFH\n"
              "    JE PART_SRAM_SEQUENCE_RETURN\n"
              "    INC PART_SRAM_DONE_PENDING\n"
              "PART_SRAM_SEQUENCE_RETURN:\n"
              "    POP ES\n"
              "    POP BP\n"
              "    POP DI\n"
              "    POP SI\n"
              "    POP DX\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    POPF\n"
              "    RET\n");
    if (writing) sram_sequence_next(out, &seq, entries);

    parts_put(out, PART_WIRE,
              "SRAM 自定义序列：8000 段内 %04XH～%04XH，起点 %04XH，%d 项，每项 %d 位，地址步长 %d 字节。%s。\n",
              (unsigned)low, (unsigned)high, (unsigned)start, count, seq.width * 8,
              seq.address_step, verify ? "写满后从头读回校验" : reading ? "只读入缓冲区" : "只写入");
    if (writing && seq.source == SRAM_SEQUENCE_TABLE)
        parts_put(out, PART_WIRE, "数据表 %d 项，循环取值至指定项数。\n", entries);
    if (writing && seq.source != SRAM_SEQUENCE_TABLE)
        parts_put(out, PART_WIRE, "数据步长 %d，按所选位宽自然回绕。%s\n", seq.data_step,
                  seq.source == SRAM_SEQUENCE_ADC ? "每次运行取一次最新 ADC 值作为初值。" :
                  seq.source == SRAM_SEQUENCE_VARIABLE ? "每次运行读取变量作为初值。" : "");
    parts_put(out, PART_WIRE, "CALL PART_SRAM_RUN 执行序列。完成事件保存在 PART_SRAM_DONE_NEW。\n");
    if (reading)
        parts_put(out, PART_WIRE, "读回值按访问顺序依次存入 PART_SRAM_READBACK。\n");
    if (verify)
        parts_put(out, PART_WIRE,
                  "首个校验失败位置保存在 PART_SRAM_FAILED_OFFSET，实际／预期值保存在 PART_SRAM_VALUE／PART_SRAM_EXPECTED，失败事件保存在 PART_SRAM_FAILED_NEW。\n");
}
