#include "combonames.h"
#include "combo.h"

#include <stdio.h>
#include <string.h>

static unsigned code_point(const char *text, size_t bytes, unsigned long *value)
{
    const unsigned char *input = (const unsigned char *)text;
    unsigned length, i;
    unsigned long code;
    if (!bytes) return 0;
    if (input[0] < 0x80) {
        *value = input[0];
        return 1;
    }
    if (input[0] >= 0xC2 && input[0] <= 0xDF) {
        length = 2;
        code = input[0] & 0x1Fu;
    } else if (input[0] >= 0xE0 && input[0] <= 0xEF) {
        length = 3;
        code = input[0] & 0x0Fu;
    } else if (input[0] >= 0xF0 && input[0] <= 0xF4) {
        length = 4;
        code = input[0] & 7u;
    } else return 0;
    if (bytes < length) return 0;
    for (i = 1; i < length; ++i) {
        if ((input[i] & 0xC0u) != 0x80u) return 0;
        code = (code << 6) | (input[i] & 0x3Fu);
    }
    if ((length == 3 && code < 0x800UL) || (length == 4 && code < 0x10000UL) ||
        (code >= 0xD800UL && code <= 0xDFFFUL) || code > 0x10FFFFUL) return 0;
    *value = code;
    return length;
}

static unsigned name_space(const char *text, size_t bytes)
{
    unsigned long value;
    unsigned length = code_point(text, bytes, &value);
    if (!length) return 0;
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' ||
           value == 0x3000UL ? length : 0;
}

static char ascii_symbol(unsigned long value)
{
    /* Normalize fullwidth ASCII Latin letters, digits and underscore. */
    if (value >= 0xFF01UL && value <= 0xFF5EUL) value -= 0xFEE0UL;
    if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
    if ((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9') || value == '_')
        return (char)value;
    return 0;
}

static int han_symbol(unsigned long value)
{
    return (value >= 0x3400UL && value <= 0x4DBFUL) ||
           (value >= 0x4E00UL && value <= 0x9FFFUL) ||
           (value >= 0xF900UL && value <= 0xFAFFUL) ||
           (value >= 0x20000UL && value <= 0x2FA1FUL) ||
           (value >= 0x30000UL && value <= 0x323AFUL);
}

static unsigned add_symbol(const char *text, size_t bytes, char key[COMBO_NAME_CAP], size_t *written)
{
    unsigned long value;
    unsigned length = code_point(text, bytes, &value);
    char ascii;
    if (!length) return 0;
    ascii = ascii_symbol(value);
    if (ascii && *written < COMBO_NAME_CAP-1) key[(*written)++] = ascii;
    else if (han_symbol(value) && *written + length < COMBO_NAME_CAP) {
        memcpy(key + *written, text, length);
        *written += length;
    } else return 0;
    key[*written] = '\0';
    return length;
}

static int exact_name(const char *text, size_t bytes, char key[COMBO_NAME_CAP],
                      size_t *begin, size_t *length)
{
    unsigned step;
    size_t pos = 0, written = 0, end;
    if (!text || !bytes) return 0;
    while ((step = name_space(text+pos, bytes-pos)) != 0) pos += step;
    *begin = pos;
    while ((step = add_symbol(text+pos, bytes-pos, key, &written)) != 0) pos += step;
    end = pos;
    while ((step = name_space(text+pos, bytes-pos)) != 0) pos += step;
    *length = end - *begin;
    return pos == bytes && *length > 0 && *length < COMBO_NAME_CAP;
}

static int valid_target(int kind, int target)
{
    switch (kind) {
    case COMBO_NAME_CLOCK: return target >= 1 && target <= 1 + COMBO_AUX_CLOCKS;
    case COMBO_NAME_DISPLAY: return combo_display_range(target, NULL, NULL);
    case COMBO_NAME_KEY: return target >= 0 && target <= 15;
    case COMBO_NAME_VARIABLE: return target >= 1 && target <= COMBO_VAR_LIMIT;
    }
    return 0;
}

static int find_key(const ComboNames *names, int kind, const char *key,
                    const ComboNameBinding **match)
{
    const ComboNameBinding *first = NULL;
    unsigned i;
    for (i = 0; i < names->count; ++i) {
        const ComboNameBinding *binding = &names->binding[i];
        if ((kind != COMBO_NAME_ANY && binding->kind != kind) || strcmp(binding->key, key)) continue;
        if (first) return COMBO_NAME_AMBIGUOUS;
        first = binding;
        *match = first;
    }
    if (!first) return COMBO_NAME_UNKNOWN;
    return first->ambiguous ? COMBO_NAME_AMBIGUOUS : COMBO_NAME_OK;
}

int combo_name_define(ComboNames *names, int kind, const char *name, size_t bytes,
                      int target, ComboSourceSpan source)
{
    char key[COMBO_NAME_CAP];
    ComboNameBinding *binding;
    size_t begin, length;
    unsigned i;
    if (!names || names->count > COMBO_NAME_LIMIT || !valid_target(kind, target) ||
        source.begin > source.end || !exact_name(name, bytes, key, &begin, &length))
        return COMBO_NAME_INVALID;
    for (i = 0; i < names->count; ++i) {
        binding = &names->binding[i];
        if (binding->kind != kind || strcmp(binding->key, key)) continue;
        if (binding->ambiguous) return COMBO_NAME_AMBIGUOUS;
        if (binding->target == target) return COMBO_NAME_OK;
        binding->conflicting_target = target;
        binding->conflict = source;
        binding->ambiguous = 1;
        return COMBO_NAME_AMBIGUOUS;
    }
    if (names->count == COMBO_NAME_LIMIT) return COMBO_NAME_FULL;
    binding = &names->binding[names->count++];
    memset(binding, 0, sizeof(*binding));
    memcpy(binding->name, name+begin, length);
    strcpy(binding->key, key);
    binding->kind = kind;
    binding->target = target;
    binding->source = source;
    return COMBO_NAME_OK;
}

int combo_name_lookup(const ComboNames *names, int kind, const char *name, size_t bytes,
                      const ComboNameBinding **match)
{
    const ComboNameBinding *binding;
    char key[COMBO_NAME_CAP];
    size_t begin, length;
    int status;
    if (!names || names->count > COMBO_NAME_LIMIT || kind < COMBO_NAME_ANY ||
        kind > COMBO_NAME_VARIABLE || !exact_name(name, bytes, key, &begin, &length))
        return COMBO_NAME_INVALID;
    status = find_key(names, kind, key, &binding);
    if (match && status != COMBO_NAME_UNKNOWN) *match = binding;
    return status;
}

int combo_name_prefix(const ComboNames *names, int kind, const char *text, size_t bytes,
                      const ComboNameBinding **match, size_t *used)
{
    const ComboNameBinding *binding, *best = NULL;
    char key[COMBO_NAME_CAP];
    size_t pos = 0, written = 0, best_end = 0;
    unsigned step;
    int status, best_status = COMBO_NAME_UNKNOWN;
    unsigned long next;
    if (!names || names->count > COMBO_NAME_LIMIT || kind < COMBO_NAME_ANY ||
        kind > COMBO_NAME_VARIABLE || !text) return COMBO_NAME_INVALID;
    while ((step = add_symbol(text+pos, bytes-pos, key, &written)) != 0) {
        pos += step;
        if (pos >= COMBO_NAME_CAP) break;
        if (code_point(text+pos, bytes-pos, &next) && ascii_symbol(next)) continue;
        status = find_key(names, kind, key, &binding);
        if (status == COMBO_NAME_UNKNOWN) continue;
        best = binding;
        best_end = pos;
        best_status = status;
    }
    if (best) {
        if (match) *match = best;
        if (used) *used = best_end;
    }
    return best_status;
}

const char *combo_name_kind_label(int kind)
{
    switch (kind) {
    case COMBO_NAME_CLOCK: return "计时器";
    case COMBO_NAME_DISPLAY: return "数码管分区";
    case COMBO_NAME_KEY: return "键盘按键";
    case COMBO_NAME_VARIABLE: return "变量";
    }
    return "名称";
}

int combo_name_target_text(int kind, int target, char text[COMBO_NAME_TARGET_CAP])
{
    int first, width;
    if (!text || !valid_target(kind, target)) return 0;
    switch (kind) {
    case COMBO_NAME_CLOCK: sprintf(text, "T%d", target); break;
    case COMBO_NAME_DISPLAY:
        combo_display_range(target, &first, &width);
        if (width == 1) sprintf(text, "X%d", first+1);
        else sprintf(text, "X%d～X%d", first+1, first+width);
        break;
    case COMBO_NAME_KEY: sprintf(text, "%X", (unsigned)target); break;
    case COMBO_NAME_VARIABLE: sprintf(text, "V%d", target); break;
    }
    return 1;
}
