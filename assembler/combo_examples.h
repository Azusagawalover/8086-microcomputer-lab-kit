#ifndef MICROASM_COMBO_EXAMPLES_H
#define MICROASM_COMBO_EXAMPLES_H

#include "combo_rules.h"

const char *combo_event_name(int event);
const char *combo_condition_name(int condition);
const char *combo_action_name(int action);
const char *combo_logic_name(int logic);
const char *combo_compare_symbol(unsigned operation);
int combo_compare_parse_text(const char *text, int *argument);
int combo_compare_format(char text[16], int argument);
const char *combo_arith_symbol(unsigned operation);
int combo_arith_parse_text(const char *text, int *argument);
int combo_arith_format(char text[16], int argument);

int combo_profile_count(void);
const char *combo_profile_name(int index);
const char *combo_profile_text(int index);
void combo_profile(int index, ComboSpec *spec);
void combo_empty(ComboSpec *spec);

#endif
