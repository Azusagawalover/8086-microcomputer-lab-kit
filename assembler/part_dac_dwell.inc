/* Advanced DAC profile. The old waveform generators retain their original entry points. */
#define DAC_GROUP_LIMIT 8
#define DAC_POINT_LIMIT 256

static int dac_group_values(const char *input, unsigned *values, int *ends, unsigned maximum)
{
    char group[PART_TEXT_CAP];
    const char *start = input, *end;
    size_t length;
    int groups = 0, used = 0, count;
    do {
        end = strchr(start, ';');
        length = end ? (size_t)(end - start) : strlen(start);
        if (groups == DAC_GROUP_LIMIT || length >= sizeof(group)) return 0;
        memcpy(group, start, length);
        group[length] = 0;
        count = parse_values(group, values + used, DAC_POINT_LIMIT - used, maximum);
        if (!count) return 0;
        used += count;
        ends[groups++] = used;
        start = end ? end + 1 : start;
    } while (end);
    return groups;
}

static void dac_word_table(PartOutput *out, const char *name, const unsigned *values, int count)
{
    int index;
    parts_put(out, PART_DATA, "%s LABEL WORD\n", name);
    for (index = 0; index < count; ++index) {
        if ((index & 15) == 0) parts_put(out, PART_DATA, "    DW ");
        parts_put(out, PART_DATA, "%u", values[index]);
        parts_put(out, PART_DATA, (index & 15) == 15 || index + 1 == count ? "\n" : ",");
    }
}

static void dac_dwell_steps(PartOutput *out, int groups, int once)
{
    parts_put(out, PART_PROC,
              "\nPART_DAC_SELECT: ; AL 为从 0 开始的波形号\n"
              "    CMP AL,%d\n"
              "    JAE PART_DAC_SELECT_DONE\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    MOV PART_DAC_GROUP,AL\n"
              "    XOR AH,AH\n"
              "    MOV BX,AX\n"
              "    SHL BX,1\n"
              "    ; 把本组起始索引和结束索引装入状态变量，结束索引指向组尾后一项。\n"
              "    MOV AX,PART_DAC_STARTS[BX]\n"
              "    MOV PART_DAC_FIRST,AX\n"
              "    MOV AX,PART_DAC_ENDS[BX]\n"
              "    MOV PART_DAC_LIMIT,AX\n"
              "    CALL PART_DAC_RESTART\n"
              "    POP BX\n"
              "    POP AX\n"
              "PART_DAC_SELECT_DONE:\n"
              "    RET\n"
              "; 选择下一组，最后一组之后回到第 0 组。\n"
              "PART_DAC_NEXT_WAVE:\n"
              "    PUSH AX\n"
              "    MOV AL,PART_DAC_GROUP\n"
              "    INC AL\n"
              "    CMP AL,%d\n"
              "    JB PART_DAC_NEXT_VALID\n"
              "    XOR AL,AL\n"
              "PART_DAC_NEXT_VALID:\n"
              "    CALL PART_DAC_SELECT\n"
              "    POP AX\n"
              "    RET\n"
              "; 还原本组起点，清除已经播完的状态。\n"
              "PART_DAC_RESTART:\n"
              "    PUSH AX\n"
              "    MOV AX,PART_DAC_FIRST\n"
              "    MOV PART_DAC_INDEX,AX\n"
              "    MOV PART_DAC_LEFT,1\n"
              "    MOV PART_DAC_FINISHED,0\n"
              "    POP AX\n"
              "    RET\n"
              "; 暂停与恢复沿用现有样点索引和剩余停留时间。\n"
              "PART_DAC_PAUSE:\n"
              "    MOV PART_DAC_PAUSED,1\n"
              "    RET\n"
              "PART_DAC_RESUME:\n"
              "    MOV PART_DAC_PAUSED,0\n"
              "    RET\n",
              groups, groups);
    parts_put(out, PART_PROC,
              "\nPART_DAC_RUN_TICK: ; 消耗一个基本间隔，到期才写下一个样点\n"
              "    CMP PART_DAC_PAUSED,0\n"
              "    JNE PART_DAC_TICK_DONE\n"
              "    CMP PART_DAC_FINISHED,0\n"
              "    JNE PART_DAC_TICK_DONE\n"
              "    DEC PART_DAC_LEFT\n"
              "    JNZ PART_DAC_TICK_DONE\n"
              "    CALL PART_DAC_STEP\n"
              "PART_DAC_TICK_DONE:\n"
              "    RET\n"
              "PART_DAC_STEP: ; 手动步进一次，或由定时服务调用\n"
              "    CMP PART_DAC_PAUSED,0\n"
              "    JNE PART_DAC_STEP_DONE\n"
              "    CMP PART_DAC_FINISHED,0\n"
              "    JNE PART_DAC_STEP_DONE\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    MOV BX,PART_DAC_INDEX\n"
              "    MOV AL,PART_DAC_TABLE[BX]\n"
              "    CALL DAC_WRITE\n"
              "    PUSH BX\n"
              "    SHL BX,1\n"
              "    ; 同一个样点在字表中有一项停留倍数，存到 LEFT 供节拍递减。\n"
              "    MOV AX,PART_DAC_DWELLS[BX]\n"
              "    MOV PART_DAC_LEFT,AX\n"
              "    POP BX\n"
              "    INC BX\n"
              "    CMP BX,PART_DAC_LIMIT\n"
              "    JB PART_DAC_DWELL_SAVE\n");
    if (once)
        parts_put(out, PART_PROC, "    MOV PART_DAC_FINISHED,1\n");
    else
        parts_put(out, PART_PROC, "    MOV BX,PART_DAC_FIRST\n");
    parts_put(out, PART_PROC,
              "PART_DAC_DWELL_SAVE:\n"
              "    MOV PART_DAC_INDEX,BX\n"
              "    POP BX\n"
              "    POP AX\n"
              "PART_DAC_STEP_DONE:\n"
              "    RET\n");
}

static void dac_dwell_emit(PartOutput *out, const PartChoice *item)
{
    const int clock = item->value[3], whole_cycle = item->value[4], once = item->value[9];
    const char *samples_text = item->text[0][0] ? item->text[0] : "0,64,128,255,128,64";
    unsigned raw[DAC_POINT_LIMIT], dwells[DAC_POINT_LIMIT], starts[DAC_GROUP_LIMIT];
    unsigned ends[DAC_GROUP_LIMIT];
    unsigned char samples[DAC_POINT_LIMIT];
    int sample_ends[DAC_GROUP_LIMIT], dwell_ends[DAC_GROUP_LIMIT];
    int groups, index, total, start;
    unsigned long counts = 0, weight;

    groups = dac_group_values(samples_text, raw, sample_ends, 255u);
    if (!groups) {
        out->error = "DAC 须填写 1～8 组样点，总数为 1～256。每个样点为 0～255，组间用分号。";
        return;
    }
    total = sample_ends[groups - 1];
    for (index = 0; index < total; ++index) {
        samples[index] = (unsigned char)raw[index];
        dwells[index] = 1u;
    }
    if (item->text[1][0]) {
        if (dac_group_values(item->text[1], dwells, dwell_ends, 65535u) != groups) {
            out->error = "DAC 停留倍数须与样点按相同的分号分组，或留空全部使用 1。";
            return;
        }
        for (index = 0; index < groups; ++index) {
            if (dwell_ends[index] != sample_ends[index]) {
                out->error = "DAC 每组停留倍数的个数须等于对应的样点数。";
                return;
            }
        }
        for (index = 0; index < total; ++index) {
            if (!dwells[index]) {
                out->error = "每个 DAC 停留倍数须为 1～65535。";
                return;
            }
        }
    }
    if (clock == 1) {
        counts = parts_counts_ms(item->value[5]);
        if (whole_cycle) {
            if (groups != 1) {
                out->error = "多组自定义波形共用基本停留间隔。若要按整波周期换算，请填写一组波形。";
                return;
            }
            weight = 0;
            for (index = 0; index < total; ++index) weight += dwells[index];
            counts = (counts + weight / 2ul) / weight;
            if (counts < 2ul) {
                out->error = "DAC 整波周期太短，无法给每个基本间隔分配至少两个输入时钟。";
                return;
            }
        }
    }
    for (index = 0; index < groups; ++index) {
        starts[index] = index ? (unsigned)sample_ends[index - 1] : 0u;
        ends[index] = (unsigned)sample_ends[index];
    }
    parts_use(out, M_DAC);
    parts_put(out, PART_DATA,
              "PART_DAC_GROUP DB 0\n"
              "PART_DAC_INDEX DW 0\n"
              "PART_DAC_FIRST DW 0\n"
              "PART_DAC_LIMIT DW %d\n"
              "PART_DAC_LEFT DW 1\n"
              "PART_DAC_PAUSED DB 0\n"
              "PART_DAC_FINISHED DB 0\n", sample_ends[0]);
    byte_table(out, "PART_DAC_TABLE", samples, total);
    dac_word_table(out, "PART_DAC_DWELLS", dwells, total);
    dac_word_table(out, "PART_DAC_STARTS", starts, groups);
    dac_word_table(out, "PART_DAC_ENDS", ends, groups);
    dac_dwell_steps(out, groups, once);
    if (clock == 0) {
        parts_put(out, PART_MAIN, "    CALL PART_DAC_RUN_TICK\n"
                  "    PUSH CX\n"
                  "    MOV CX,%d\n"
                  "PART_DAC_DWELL_WAIT:\n"
                  "    LOOP PART_DAC_DWELL_WAIT\n"
                  "    POP CX\n", item->value[6]);
        parts_put(out, PART_WIRE, "DAC 每个基本间隔软件等待 %d 次循环。\n", item->value[6]);
    } else if (clock == 1) {
        parts_put(out, PART_INIT, "    CALL PART_DAC_STEP\n");
        parts_schedule(out, counts, "PART_DAC_RUN_TICK");
        start = 0;
        for (index = 0; index < groups; ++index) {
            weight = 0;
            while (start < sample_ends[index]) weight += dwells[start++];
            parts_put(out, PART_WIRE,
                      "DAC 第 %d 组的总停留倍数为 %lu，8254 基本间隔 %lu 拍，整组目标约 %.3f ms。\n",
                      index + 1, weight, counts, (double)weight * (double)counts / 18.432);
        }
    }
    parts_put(out, PART_WIRE,
              "DAC OUT 接示波器。共 %d 组、%d 点，%s。AL 填 0 起的组号后 CALL PART_DAC_SELECT，"
              "或 CALL PART_DAC_NEXT_WAVE 切换；手动每次 CALL PART_DAC_STEP 走一个点。\n",
              groups, total, once ? "播完保持末值" : "循环当前组");
}
