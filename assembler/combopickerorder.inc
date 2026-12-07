/* Display order is independent of the rule IDs stored in .MASMSET files.
 * A -1 starts a group on the next visible row. */
static const int workbench_events[] = {
    CE_BOOT,
    -1, CE_KEY, CE_KEY_ANY, CE_KEY_SHORT, CE_KEY_LONG, CE_KEY_REPEAT,
    CE_KK1, CE_KK2, CE_SWITCH_CHANGED,
    -1, CE_PERIOD, CE_RUN_PERIOD, CE_TIMER_DONE, CE_CLOCK_DONE, CE_DELAY_DONE,
    CE_PERIODIC_SLOT, CE_EXT_DONE,
    -1, CE_ADC_DONE, CE_ADC_TIMEOUT, CE_ADC_BATCH_DONE, CE_ADC_BAND,
    -1, CE_DAC_TABLE_DONE, CE_SRAM_DONE,
    -1, CE_VALUE_CHANGED, CE_VAR_CHANGED,
    -1, CE_CHAIN, CE_ELSE_IF, CE_ELSE
};

static const int workbench_conditions[] = {
    CC_ALWAYS,
    -1, CC_TIMER_IDLE, CC_RUNNING, CC_PAUSED, CC_TIMER_DONE, CC_TIME_GE,
    CC_TIME_LE, CC_TIME_LEFT_LE, CC_TIME_LEFT_GE, CC_CLOCK_RUNNING,
    CC_CLOCK_PAUSED, CC_CLOCK_DONE, CC_PERIODIC_STATE, CC_DELAY_STATE,
    -1, CC_ADC_GE, CC_ADC_LT, CC_ADC_VALID, CC_ADC_BUSY, CC_ADC_FAILED,
    CC_ADC_BATCH_ACTIVE,
    -1, CC_KEY_IS, CC_SW_MASK, CC_SW_CLEAR, CC_LED_MASK, CC_DISPLAY_FROZEN,
    CC_DAC_WAVE, CC_SRAM_BUSY, CC_SRAM_OK, CC_SRAM_BAD,
    -1, CC_VALUE_EQ, CC_VALUE_NE, CC_VALUE_GE, CC_VALUE_LT, CC_VAR_EQ,
    CC_VAR_NE, CC_VAR_GE, CC_VAR_LT, CC_COMPARE_OPERANDS, CC_FLAG_SET,
    CC_FLAG_CLEAR
};

static const int workbench_actions[] = {
    CA_TIMER_START, CA_TIMER_PAUSE, CA_TIMER_STOP, CA_TIMER_RESET, CA_TIMER_STEP,
    CA_CLOCK_START, CA_CLOCK_PAUSE, CA_CLOCK_RESET,
    CA_PERIODIC_ARM, CA_PERIODIC_PAUSE, CA_PERIODIC_CANCEL, CA_DELAY_ARM,
    CA_DELAY_ARM_FULL, CA_DELAY_CANCEL, CA_EXT_ARM, CA_PIT_WAVE,
    -1, CA_ADC_START, CA_ADC_CANCEL, CA_ADC_BATCH_START, CA_ADC_BATCH_CANCEL,
    CA_ADC_BATCH_STORE, CA_ADC_BAND_SESSION, CA_ADC_BAND_MEAN,
    -1, CA_DISPLAY_TIME, CA_DISPLAY_SECONDS_AT, CA_DISPLAY_TIME_AT, CA_CLOCK_SHOW,
    CA_DISPLAY_ADC, CA_DISPLAY_ADC_AT, CA_DISPLAY_ADC_HEX_AT,
    CA_DISPLAY_VALUE, CA_DISPLAY_VALUE_AT, CA_VAR_SHOW,
    CA_DISPLAY_TEXT, CA_DISPLAY_WINDOW, CA_DISPLAY_SHIFT, CA_DISPLAY_CLEAR,
    CA_DISPLAY_FREEZE, CA_DISPLAY_BLINK, CA_ZONE_FREEZE, CA_ZONE_BLINK,
    CA_ZONE_HOLD_VISIBLE, CA_DIGIT_INPUT,
    -1, CA_LED_SET, CA_LED_ADC, CA_LED_SWITCH, CA_LED_SHIFT, CA_LED_SHIFT_ZERO,
    CA_LED_BITS,
    -1, CA_DAC_SET, CA_DAC_ADC, CA_VAR_TO_DAC, CA_DAC_SELECT, CA_DAC_STEP,
    CA_DAC_NEXT, CA_DAC_TABLE_START, CA_DAC_TABLE_START_REVERSE,
    CA_DAC_TABLE_STEP, CA_DAC_TABLE_PAUSE, CA_DAC_TABLE_STOP,
    -1, CA_SRAM_VERIFY, CA_SRAM_LOAD_VALUE, CA_SRAM_STORE_VALUE, CA_SRAM_LOG_ADC,
    CA_SRAM_RECORD_DEFINE, CA_SRAM_RECORD_LOAD, CA_SRAM_RECORD_STORE,
    CA_SRAM_RECORD_LOAD_VAR, CA_SRAM_RECORD_STORE_VAR, CA_SRAM_RECORD_APPEND,
    CA_SRAM_RECORD_NEXT, CA_SRAM_RECORD_NEXT_VALID, CA_SRAM_RECORD_REWIND,
    CA_SRAM_RECORD_VALID_COUNT, CA_SRAM_RECORD_CLEAR_VALID,
    CA_SRAM_CAPTURE_FIELDS, CA_SRAM_READ_FIELDS,
    -1, CA_VALUE_SET, CA_VALUE_ADD, CA_VALUE_ADC, CA_VALUE_SWITCH,
    CA_VAR_SET, CA_VAR_ADD, CA_VAR_STEP_LIMIT, CA_VAR_COPY, CA_VAR_EXPORT,
    CA_VAR_ADC, CA_VAR_MAX_ADC, CA_VAR_ACC_ADC, CA_VAR_DIV, CA_VAR_ARITHMETIC,
    CA_FLAG_SET, CA_FLAG_TOGGLE,
    -1, CA_USER_CALL
};

static const int workbench_profiles[] = {
    0,                  /* Blank editor */
    -1, 1, 9, 14, 21,    /* ADC sampling and threshold control */
    -1, 2, 13, 11, 12, 22, 23, /* Timers with DAC, display or LED */
    -1, 3, 6, 7, 15, 19, /* Pulse and switch I/O */
    -1, 8, 18, 16,      /* Counter, display and waveform control */
    -1, 4, 5, 10, 17, 20 /* SRAM readback and recording */
};

static const int workbench_blocks[] = {
    COMBO_BLOCK_TIMER, COMBO_BLOCK_AUX_CLOCK, COMBO_BLOCK_CLOCK_PHASE,
    COMBO_BLOCK_DELAY, COMBO_BLOCK_PIT_WAVE, COMBO_BLOCK_EXT_CLOCK,
    COMBO_BLOCK_PULSE_COUNT,
    -1, COMBO_BLOCK_KEY_PHASE, COMBO_BLOCK_KEY_SEQUENCE, COMBO_BLOCK_DIGIT_FORM,
    -1, COMBO_BLOCK_SECONDS, COMBO_BLOCK_AUX_DISPLAY, COMBO_BLOCK_DISPLAY_SCROLL,
    COMBO_BLOCK_DISPLAY_KEY, COMBO_BLOCK_FINISH_BLINK,
    -1, COMBO_BLOCK_LED_FLOW,
    -1, COMBO_BLOCK_ADC_PERIOD, COMBO_BLOCK_ADC_DISPLAY, COMBO_BLOCK_ADC_STATS,
    COMBO_BLOCK_ADC_MEAN, COMBO_BLOCK_ADC_BATCH, COMBO_BLOCK_ADC_BATCH_BIND,
    COMBO_BLOCK_ADC_BAND,
    -1, COMBO_BLOCK_DAC_WAVE, COMBO_BLOCK_DAC_TABLE, COMBO_BLOCK_ADC_DAC,
    -1, COMBO_BLOCK_SRAM_VERIFY, COMBO_BLOCK_SRAM_RESULT, COMBO_BLOCK_ADC_STORE,
    COMBO_BLOCK_SRAM_RECORD, COMBO_BLOCK_SRAM_RECORD_KEYS,
    COMBO_BLOCK_SRAM_CAPTURE, COMBO_BLOCK_SRAM_GROUP_READ
};

static const int workbench_hardware[] = {
    0,                                  /* 8255 IOY */
    -1, 1, 4, 9, 10,                     /* 8254 IOY, OUT, timer range */
    -1, 2, 5, 8, ADC_TIMEOUT_FIELD,      /* ADC IOY, EOC, mode, timeout */
    -1, 3,                              /* DAC IOY */
    -1, 6, 7,                           /* KK1, KK2 */
    -1, 11, 12                          /* SRAM window */
};

static const int workbench_inputs[] = {
    COMBO_INPUT_KEY, COMBO_INPUT_KEY_DOWN, COMBO_INPUT_KEY_UP,
    -1, COMBO_INPUT_TICK, COMBO_INPUT_KK1, COMBO_INPUT_KK2,
    -1, COMBO_INPUT_SWITCH, COMBO_INPUT_ADC, COMBO_INPUT_FAIL_SRAM
};

static const char *workbench_profile_name(int id) {
    return id ? combo_profile_name(id - 1) : "空白规则表";
}

static const char *workbench_block_name(int id) {
    return combo_block_info(id)->name;
}

static const char *workbench_hardware_name(int id) {
    return hardware_names[id];
}

static const char *workbench_input_name(int id) {
    static const char *const names[] = {
        "按键", "推进节拍", "ADC 输入", "PA 开关值", "KK1 脉冲", "KK2 脉冲",
        "SRAM 失败偏移", "按住键", "松开键"
    };
    return names[id];
}

static void ordered_option(HWND box, const char *name, int id, int group) {
    WCHAR wide[400];
    LRESULT row;
    utf8(name, wide, sizeof(wide) / sizeof(wide[0]));
    row = SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)wide);
    if (row >= 0) theme_combo_order_item(box, (int)row, id, group && row > 0);
}

static void ordered_options(HWND box, const int *order, size_t length, int count,
                            const char *(*name)(int), int (*allowed)(int)) {
    size_t i;
    int id, group = 0;
    for (i = 0; i < length; ++i) {
        id = order[i];
        if (id < 0) group = 1;
        else if (id < count && (!allowed || allowed(id))) {
            ordered_option(box, name(id), id, group);
            group = 0;
        }
    }
    /* Newly added values remain usable before their group is assigned. */
    for (id = 0, group = 1; id < count; ++id) {
        if (allowed && !allowed(id)) continue;
        for (i = 0; i < length && order[i] != id; ++i) {}
        if (i < length) continue;
        ordered_option(box, name(id), id, group);
        group = 0;
    }
}
#define OPTION_ORDER(order) (order), sizeof(order) / sizeof((order)[0])
