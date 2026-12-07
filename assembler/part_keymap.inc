/* Shared scan with the optional per-key map. */

static int key_map_trigger(int mode, const PartKeyRule *rule)
{
    if (rule->behavior == PKB_IGNORE) return PKT_PRESS;
    if (rule->trigger) return rule->trigger;
    if (mode == 2) return PKT_RELEASE;
    if (mode == 3) return PKT_LONG;
    if (mode == 4) return PKT_REPEAT;
    return PKT_PRESS;
}

static int key_map_timed(const PartChoice *part, const PartsProfile *profile)
{
    int key;
    for (key = 0; key < PART_KEY_COUNT; ++key)
        if (key_map_trigger(part->mode, &profile->key[key]) >= PKT_LONG) return 1;
    return 0;
}

static void emit_key_map_tables(PartOutput *out, const PartChoice *part,
                                const PartsProfile *profile, int timed)
{
    int key, wait, repeat;
    parts_put(out, PART_DATA, "PART_KEY_SKIP_DEFAULT DB 0\nPART_KEY_TRIGGERS DB ");
    for (key = 0; key < PART_KEY_COUNT; ++key)
        parts_put(out, PART_DATA, "%s%d", key ? "," : "",
                  key_map_trigger(part->mode, &profile->key[key]));
    parts_put(out, PART_DATA, "\nPART_KEY_BEHAVIORS DB ");
    for (key = 0; key < PART_KEY_COUNT; ++key)
        parts_put(out, PART_DATA, "%s%d", key ? "," : "", profile->key[key].behavior);
    parts_put(out, PART_DATA, "\n");
    if (!timed) return;
    parts_put(out, PART_DATA, "PART_KEY_HOLD_TABLE DW ");
    for (key = 0; key < PART_KEY_COUNT; ++key) {
        wait = profile->key[key].hold_ms;
        if (!wait) wait = part->value[1] > 0 ? part->value[1] : 500;
        parts_put(out, PART_DATA, "%s%d", key ? "," : "", (wait + 9) / 10);
    }
    parts_put(out, PART_DATA, "\nPART_KEY_REPEAT_TABLE DW ");
    for (key = 0; key < PART_KEY_COUNT; ++key) {
        repeat = profile->key[key].repeat_ms;
        if (!repeat) repeat = part->value[2] > 0 ? part->value[2] : 200;
        parts_put(out, PART_DATA, "%s%d", key ? "," : "", (repeat + 9) / 10);
    }
    parts_put(out, PART_DATA, "\n");
}

static void emit_key_map_press(PartOutput *out, int timed)
{
    parts_put(out, PART_PROC,
        "    XOR BH,BH\n"
        "    MOV BL,AL\n"
        "    MOV AH,PART_KEY_TRIGGERS[BX]\n");
    if (timed) {
        parts_put(out, PART_PROC,
            "    CMP AH,3\n"
            "    JB PART_KEY_NOT_TIMED\n"
            "    SHL BX,1\n"
            "    MOV CX,PART_KEY_HOLD_TABLE[BX]\n"
            "    MOV PART_KEY_HOLD,CX\n"
            "PART_KEY_NOT_TIMED:\n");
    }
    parts_put(out, PART_PROC,
        "    CMP AH,1\n"
        "    JE PART_KEY_REPORT_PRESS\n"
        "    CMP AH,4\n"
        "    JNE PART_KEY_HANDOFF\n"
        "PART_KEY_REPORT_PRESS:\n"
        "    MOV PART_KEY_EVENT,AL\n");
}

static void emit_key_map_release(PartOutput *out, int timed)
{
    parts_put(out, PART_PROC,
        "    MOV AL,PART_KEY_STABLE\n"
        "    XOR BH,BH\n"
        "    MOV BL,AL\n"
        "    CMP PART_KEY_TRIGGERS[BX],2\n"
        "    JNE PART_KEY_RELEASE_DONE\n"
        "    MOV PART_KEY_EVENT,AL\n"
        "PART_KEY_RELEASE_DONE:\n");
    if (timed) {
        parts_put(out, PART_PROC,
            "    MOV PART_KEY_HOLD,0\n"
            "    MOV PART_KEY_PENDING,0FFH\n");
    }
}

static void emit_key_map_handoff(PartOutput *out)
{
    parts_put(out, PART_PROC,
        "    MOV PART_KEY_SKIP_DEFAULT,0\n"
        "    MOV AL,PART_KEY_EVENT\n"
        "    CMP AL,0FH\n"
        "    JA PART_KEY_RETURN\n"
        "    XOR BH,BH\n"
        "    MOV BL,AL\n"
        "    MOV AH,PART_KEY_BEHAVIORS[BX]\n"
        "    CMP AH,3\n"
        "    JNE PART_KEY_MAP_REPLACE\n"
        "    MOV PART_KEY_EVENT,0FFH\n"
        "    JMP PART_KEY_RETURN\n"
        "PART_KEY_MAP_REPLACE:\n"
        "    CMP AH,1\n"
        "    JNE PART_KEY_MAP_DEFAULT\n"
        "    MOV PART_KEY_SKIP_DEFAULT,1\n"
        "    JMP PART_KEY_RETURN\n"
        "PART_KEY_MAP_DEFAULT:\n");
}

static void emit_key_map_repeat(PartOutput *out)
{
    parts_put(out, PART_PROC,
        "    PUSH BX\n"
        "    XOR BH,BH\n"
        "    MOV BL,AL\n"
        "    CMP PART_KEY_TRIGGERS[BX],4\n"
        "    JNE PART_KEY_MAP_HOLD_DONE\n"
        "    SHL BX,1\n"
        "    MOV AX,PART_KEY_REPEAT_TABLE[BX]\n"
        "    MOV PART_KEY_HOLD,AX\n"
        "PART_KEY_MAP_HOLD_DONE:\n"
        "    POP BX\n");
}
