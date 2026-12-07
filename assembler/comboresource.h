#ifndef MICROASM_COMBO_RESOURCE_H
#define MICROASM_COMBO_RESOURCE_H

enum ComboResource {
    COMBO_RES_NONE, COMBO_RES_PA, COMBO_RES_PA7, COMBO_RES_PB,
    COMBO_RES_COUNTER0, COMBO_RES_CLK0, COMBO_RES_IOY, COMBO_RES_MIR
};

enum ComboSetting {
    COMBO_SETTING_NONE,
    COMBO_SETTING_PPI_IOY, COMBO_SETTING_PIT_IOY, COMBO_SETTING_ADC_IOY, COMBO_SETTING_DAC_IOY,
    COMBO_SETTING_OUT0_MIR, COMBO_SETTING_EOC_MIR, COMBO_SETTING_KK1_MIR, COMBO_SETTING_KK2_MIR,
    COMBO_SETTING_ADC_MODE, COMBO_SETTING_ADC_TIMEOUT, COMBO_SETTING_CLK0_SOURCE,
    COMBO_SETTING_COUNT
};

enum ComboClaimPart {
    COMBO_CLAIM_NONE, COMBO_CLAIM_EVENT, COMBO_CLAIM_CONDITION, COMBO_CLAIM_ACTION
};

enum ComboClaimUse {
    COMBO_USE_LED, COMBO_USE_DISPLAY, COMBO_USE_SWITCH, COMBO_USE_KEY,
    COMBO_USE_ADC_QUERY, COMBO_USE_PPI, COMBO_USE_ADC, COMBO_USE_DAC,
    COMBO_USE_PERIOD, COMBO_USE_DELAY, COMBO_USE_AUX_CLOCK, COMBO_USE_ADC_TIMEOUT, COMBO_USE_ADC_DELAY,
    COMBO_USE_PIT_WAVE, COMBO_USE_CLK_KK1, COMBO_USE_CLK_KK2, COMBO_USE_MIR_KK1, COMBO_USE_MIR_KK2,
    COMBO_USE_GESTURE, COMBO_USE_BASE_TICK, COMBO_USE_PERIODIC_SLOT, COMBO_USE_COUNT
};

typedef struct { int kind, value; } ComboSettingRef;

typedef struct {
    int use, row, part; /* row is zero-based, or -1 if no rule supplies this claim. */
    ComboSettingRef setting[2];
} ComboResourceClaim;

/* Details of the first resource error. A MIR index of zero means both MIR6
 * and MIR7 are occupied. A zero resource means no structured resource error. */
typedef struct {
    int resource, index;
    unsigned count;
    ComboResourceClaim claim[3];
} ComboPlanIssue;

const char *combo_claim_use_name(int use);
const char *combo_setting_name(int setting);

#endif
