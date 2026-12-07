static void sram_word_sequence(PartOutput *out)
{
    parts_put(out, PART_PROC,
              "; 每次写一个 16 位字。SI 加 2 字节，AX 按 BX 的增量更新。奇地址的一个字分两个总线周期写入。\n"
              "PART_SRAM_WRITE_WORDS: ; SI 偏移，CX 字数，AX 初值，BX 增量\n"
              "    CALL SRAM_WRITE_WORD\n"
              "    ADD AX,BX\n"
              "    ADD SI,2\n"
              "    LOOP PART_SRAM_WRITE_WORDS\n"
              "    RET\n");
}

static void sram_byte_sequence(PartOutput *out)
{
    parts_put(out, PART_PROC,
              "; 每组故意分两次写一个字节，用于观察两个字节写周期。\n"
              "PART_SRAM_WRITE_BYTE_PAIRS: ; SI 偏移，CX 组数，AL 初值\n"
              "    PUSH ES\n"
              "    PUSH DX\n"
              "    MOV DX,SRAM_SEG\n"
              "    MOV ES,DX\n"
              "PART_SRAM_BYTE_NEXT:\n"
              "    MOV ES:[SI],AL ; 偶偏移字节写递增值\n"
              "    INC SI\n"
              "    MOV BYTE PTR ES:[SI],0 ; 奇偏移另发一个字节写周期\n"
              "    INC SI\n"
              "    INC AL\n"
              "    LOOP PART_SRAM_BYTE_NEXT\n"
              "    POP DX\n"
              "    POP ES\n"
              "    RET\n");
}

static void sram_switch_sequence(PartOutput *out, const PartChoice *item)
{
    const unsigned offset = (unsigned)item->value[0];
    const unsigned groups = (unsigned)item->value[1];
    const char *text = item->text[0][0] ? item->text[0] : "10H,0,20H";
    unsigned initial[3];

    if (parse_values(text, initial, 3, 65535u) != 3 || initial[2] > 255u) {
        out->error = "开关选择写法须依次填写偶址字、奇址字、偶址字节的三个初值，最后一项最多 255。";
        return;
    }
    if (out->cfg.mask & (1u << M_ADC_POLL)) {
        out->error = "SRAM 开关选择使用 PA0～PA7。请选择 ADC 软件延时或中断，以释放 PA7。";
        return;
    }
    parts_direction(out, PART_PA, PART_INPUT);
    parts_put(out, PART_MAIN, "    CALL PART_SRAM_RUN\n");
    parts_put(out, PART_DATA, "PART_SRAM_SWITCH_DONE DB 0\n");
    parts_put(out, PART_PROC,
              "\n; MAIN 反复读 PA。选中一种写法后执行一次并退出。\n"
              "PART_SRAM_RUN:\n"
              "    PUSHF\n"
              "    CMP PART_SRAM_SWITCH_DONE,0\n"
              "    JE PART_SRAM_SWITCH_READ\n"
              "    POPF\n"
              "    RET\n"
              "PART_SRAM_SWITCH_READ:\n"
              "    PUSH AX\n"
              "    PUSH BX\n"
              "    PUSH CX\n"
              "    PUSH DX\n"
              "    PUSH SI\n"
              "    CALL PPI_READ_PA\n"
              "    CMP AL,0FFH ; 全部八位为 1 时直接退出\n"
              "    JE PART_SRAM_SWITCH_FINISH\n"
              "    ; PA 低三位只允许有一个 1。K0、K1、K2 分别选偶址写字、奇址写字、分开写字节。\n"
              "    AND AL,07H\n"
              "    CMP AL,01H\n"
              "    JE PART_SRAM_SWITCH_EVEN\n"
              "    CMP AL,02H\n"
              "    JE PART_SRAM_SWITCH_ODD\n"
              "    CMP AL,04H\n"
              "    JNE PART_SRAM_SWITCH_RETURN ; 低三位全 0 或多个开关闭合时继续等\n"
              "    MOV SI,%u\n"
              "    MOV CX,%u\n"
              "    MOV AL,%u\n"
              "    CALL PART_SRAM_WRITE_BYTE_PAIRS\n"
              "    JMP PART_SRAM_SWITCH_FINISH\n"
              "PART_SRAM_SWITCH_EVEN:\n"
              "    MOV SI,%u\n"
              "    MOV AX,%u\n"
              "    JMP PART_SRAM_SWITCH_WORDS\n"
              "PART_SRAM_SWITCH_ODD:\n"
              "    MOV SI,%u\n"
              "    MOV AX,%u\n"
              "PART_SRAM_SWITCH_WORDS:\n"
              "    MOV BX,1\n"
              "    MOV CX,%u\n"
              "    CALL PART_SRAM_WRITE_WORDS\n"
              "PART_SRAM_SWITCH_FINISH:\n"
              "    MOV PART_SRAM_SWITCH_DONE,1\n"
              "    MOV AX,4C00H\n"
              "    INT 21H\n"
              "PART_SRAM_SWITCH_RETURN:\n"
              "    POP SI\n"
              "    POP DX\n"
              "    POP CX\n"
              "    POP BX\n"
              "    POP AX\n"
              "    POPF\n"
              "    RET\n", offset, groups, initial[2], offset, initial[0],
              offset + 1u, initial[1], groups);
    sram_word_sequence(out);
    sram_byte_sequence(out);
    parts_put(out, PART_WIRE,
              "SRAM 开关选择：K0～K7 逐位接 8255 PA0～PA7，PA 输入；"
              "8255 片选以接线单为准，原实验使用 IOY1。\n"
              "低三位为 01H、02H、04H 时，分别从 %04XH 偶址写字、从 %04XH 奇址写字、"
              "从 %04XH 按字节交替写数据和零，每种 %u 组，初值依次为 %04XH、%04XH、%02XH。\n"
              "其余低三位组合继续等待；PA 为 FFH 时直接退出。"
              "三种写法都在完成后退出整个程序，重新运行可测下一种。\n",
              offset, offset + 1u, offset, groups, initial[0], initial[1], initial[2]);
}

static void sram_gap_emit(PartOutput *out, const PartChoice *item)
{
    const int odd = item->mode == 5;
    const int byte_pairs = item->mode == 6;
    const int switch_mode = item->mode == 7;
    const int offset = odd ? item->value[6] : item->value[0];
    const int count = odd ? item->value[7] : item->value[1];
    const int initial = item->value[8];
    const int last = offset + 2 * count - (odd || switch_mode ? 0 : 1);

    if ((offset & 1) != odd || count < 1 || (odd && offset < 1) || last >= 16384) {
        out->error = odd ? "SRAM 奇址字写须从奇偏移开始，前后边界字节也须落在 0000H～3FFFH。"
                         : "SRAM 写入须从偶偏移开始，全部写入地址须落在 0000H～3FFFH。";
        return;
    }
    if (byte_pairs && initial > 255) {
        out->error = "SRAM 按字节写入时，序列初值须为 0～255。";
        return;
    }
    parts_use(out, M_SRAM);
    if (switch_mode) {
        sram_switch_sequence(out, item);
        return;
    }

    parts_put(out, PART_INIT, "    CALL PART_SRAM_RUN\n");
    parts_put(out, PART_PROC,
              "\n; 按本例的宽度、起始偏移和项数写 SRAM。SI 为地址，CX 为剩余组数。\n"
              "PART_SRAM_RUN:\n"
              "    PUSHF\n"
              "    PUSH AX\n"
              "    PUSH CX\n"
              "    PUSH SI\n"
              "    MOV SI,%d\n"
              "    MOV CX,%d\n", offset, count);
    if (byte_pairs) {
        parts_put(out, PART_PROC,
                  "    MOV AL,%d\n"
                  "    CALL PART_SRAM_WRITE_BYTE_PAIRS\n", initial);
    } else {
        parts_put(out, PART_PROC, "    PUSH BX\n");
        if (odd) {
            parts_put(out, PART_PROC,
                      "    PUSH ES\n"
                      "    MOV AX,SRAM_SEG\n"
                      "    MOV ES,AX\n"
                      "    MOV BYTE PTR ES:[SI-1],0 ; 写入前边界字节\n");
        }
        parts_put(out, PART_PROC,
                  "    MOV AX,%d\n"
                  "    MOV BX,%d\n"
                  "    CALL PART_SRAM_WRITE_WORDS\n", initial, odd ? item->value[9] : 1);
        if (odd) {
            parts_put(out, PART_PROC,
                      "    MOV BYTE PTR ES:[SI],0 ; 写入后边界字节\n"
                      "    POP ES\n");
        }
        parts_put(out, PART_PROC, "    POP BX\n");
    }
    parts_put(out, PART_PROC,
              "    POP SI\n"
              "    POP CX\n"
              "    POP AX\n"
              "    POPF\n"
              "    RET\n");
    if (byte_pairs) sram_byte_sequence(out);
    else sram_word_sequence(out);
    if (odd) {
        parts_put(out, PART_WIRE,
                  "SRAM 从奇偏移 %04XH 写 %d 个 16 位字，初值 %04XH，步进 %04XH。"
                  "首末边界 %04XH 和 %04XH 单独写 00H。\n",
                  (unsigned)offset, count, (unsigned)initial, (unsigned)item->value[9],
                  (unsigned)(offset - 1), (unsigned)last);
    } else if (byte_pairs) {
        parts_put(out, PART_WIRE,
                  "SRAM %04XH～%04XH 共写 %d 组。偶偏移写递增字节（初值 %02XH），"
                  "紧接着的奇偏移另写 00H。\n",
                  (unsigned)offset, (unsigned)last, count, (unsigned)initial);
    } else {
        parts_put(out, PART_WIRE,
                  "SRAM %04XH～%04XH 共写 %d 个偶址 16 位字，初值 %04XH，每字加 1。"
                  "若需按原实验写完退出，可联用 TDX 的「正常退出」并选择「上电一次」。\n",
                  (unsigned)offset, (unsigned)last, count, (unsigned)initial);
    }
    parts_put(out, PART_WIRE,
              "偏移以 8000:0000 为起点。上电写一次，也可 CALL PART_SRAM_RUN 重写。"
              "可在 Memory 窗口看数据，在时序窗口核对 BLE#／BHE#。\n");
}
