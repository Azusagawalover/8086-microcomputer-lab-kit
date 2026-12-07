#ifndef MICROASM_COMBO_DISPLAY_FORMS_H
#define MICROASM_COMBO_DISPLAY_FORMS_H

#include "combomodel.h"

enum ComboScrollMode { COMBO_SCROLL_HOLD, COMBO_SCROLL_LOOP, COMBO_SCROLL_BOUNCE };

typedef struct {
    int content, content_width;
    int first, width; /* One-based first position, with width through X6. */
    int period_ms, direction, mode;
    int reset_key; /* -1 disables the reset key. */
} ComboDisplayScroll;

typedef struct {
    int first, width, maximum;
    int confirm_key, clear_key; /* Distinct A..F keys. */
    int require_full;
    int result_slot; /* 0 allocates a slot. An explicit slot can be shared. */
} ComboDigitForm;

enum { COMBO_DISPLAY_DIGIT_MASK = 0x3F, COMBO_VAR_DISPLAY_HEX = 0x40, COMBO_WINDOW_HEX = 0x1000 };

/* DISPLAY_WINDOW: first0 | width<<3 | offset<<6 | content_width<<9, plus COMBO_WINDOW_HEX. */
/* Zero content_width clears the selected digits and requires zero offset and value. */
int combo_display_window_layout(int first, int width, int offset, int digits);
const char *combo_display_window_validate(const ComboRule *rule);
void combo_display_window_data(const ComboRule *rule, int index, TaskWriter *data);
void combo_display_window_emit(int index, TaskWriter *code);
void combo_display_window_helper(TaskWriter *code);
void combo_display_window_apply(ComboModel *model, const ComboRule *rule);
void combo_display_window_describe(const ComboRule *rule, TaskWriter *report);

/* VAR_SHOW uses a contiguous digit mask plus optional COMBO_VAR_DISPLAY_HEX. */
int combo_var_display_range(int format, int *first, int *width, int *radix);

void combo_display_hold_action(const ComboRule *rule, TaskWriter *code);
void combo_display_hold_data(ComboAsm *assembly);
void combo_display_hold_helpers(const ComboPlan *plan, TaskWriter *code);
void combo_display_hold_apply(ComboModel *model, unsigned mask, int operation);

/* DIGIT_INPUT: value_slot | length_slot<<4 | width<<8. Extra is an unsigned word limit. */
const char *combo_digit_input_validate(const ComboRule *rule);
unsigned combo_digit_input_slots(const ComboRule *rule);
void combo_digit_input_emit(const ComboRule *rule, int index, TaskWriter *code);
void combo_digit_input_apply(ComboModel *model, const ComboRule *rule);
void combo_digit_input_describe(const ComboRule *rule, TaskWriter *report);

/* Expand preserves an editable draft. Append also validates resource allocation.
 * Both leave the input and output slot parameters unchanged on failure. */
const char *combo_display_scroll_expand(ComboSpec*, const ComboDisplayScroll*, int*);
const char *combo_display_scroll_append(ComboSpec*, const ComboDisplayScroll*, int*);
const char *combo_digit_form_expand(ComboSpec*, const ComboDigitForm*, int*, int*, int*);
const char *combo_digit_form_append(ComboSpec*, const ComboDigitForm*, int*, int*, int*);

#endif
