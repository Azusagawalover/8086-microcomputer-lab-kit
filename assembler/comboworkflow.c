#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "comboworkflow.h"
#include "combo.h"
#include "taskmerge.h"

#include <stdlib.h>
#include <string.h>

#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#endif
#ifndef MB_ERR_INVALID_CHARS
#define MB_ERR_INVALID_CHARS 0x00000008
#endif

typedef struct {
    const char *begin, *end;
} HookBody;

typedef struct {
    HookBody body[COMBO_HOOK_LIMIT + 1];
    int order[COMBO_HOOK_LIMIT];
    int count;
} HookMap;

static const char invalid_text[] = "组合工程代码区无效或超出编辑区容量。";
static const char no_memory[] = "内存不足，无法合并组合工程。";

static int horizontal_space(char c)
{
    return c == ' ' || c == '\t';
}

/* A positive result is the hook number, zero is a different line. */
static int marker(const char *begin, const char *end, const char *prefix)
{
    size_t length = strlen(prefix);
    int value = 0, digits = 0;
    while (begin < end && horizontal_space(*begin)) begin++;
    if ((size_t)(end - begin) < length || memcmp(begin, prefix, length)) return 0;
    begin += length;
    if (begin < end && !horizontal_space(*begin)) return 0;
    while (begin < end && horizontal_space(*begin)) begin++;
    while (begin < end && *begin >= '0' && *begin <= '9') {
        if (++digits > 2) return -1;
        value = value * 10 + (*begin++ - '0');
    }
    while (begin < end && horizontal_space(*begin)) begin++;
    return begin == end && value >= 1 && value <= COMBO_HOOK_LIMIT ? value : -1;
}

static int read_hooks(const char *text, HookMap *map)
{
    const char *line, *end, *next;
    int begin_id, end_id, open_id = 0;
    memset(map, 0, sizeof(*map));
    for (line = text; *line; line = next) {
        end = line;
        while (*end && *end != '\r' && *end != '\n') end++;
        next = end;
        if (*next == '\r') next++;
        if (*next == '\n') next++;
        begin_id = marker(line, end, COMBO_HOOK_BEGIN);
        end_id = marker(line, end, COMBO_HOOK_END);
        if (begin_id < 0 || end_id < 0) return 0;
        if (begin_id) {
            if (open_id || map->body[begin_id].begin) return 0;
            open_id = begin_id;
            map->body[begin_id].begin = next;
            map->order[map->count++] = begin_id;
        } else if (end_id) {
            if (open_id != end_id) return 0;
            map->body[end_id].end = line;
            open_id = 0;
        }
    }
    return !open_id;
}

static int same_hook_numbers(const HookMap *left, const HookMap *right)
{
    int i;
    if (left->count != right->count) return 0;
    for (i = 0; i < left->count; i++)
        if (!right->body[left->order[i]].begin) return 0;
    return 1;
}

static int same_body(HookBody left, HookBody right)
{
    size_t length = (size_t)(left.end - left.begin);
    return length == (size_t)(right.end - right.begin) &&
           !memcmp(left.begin, right.begin, length);
}

static int append_span(char *out, size_t *used, const char *first, const char *end)
{
    size_t length = (size_t)(end - first);
    if (length >= EDIT_CAP - *used) return 0;
    memcpy(out + *used, first, length);
    *used += length;
    out[*used] = 0;
    return 1;
}

static int replace_hook_bodies(const char *text, const HookMap *map,
                               const HookBody replacement[], char *out)
{
    const char *first = text;
    size_t used = 0;
    int i, id;
    for (i = 0; i < map->count; i++) {
        id = map->order[i];
        if (!replacement[id].begin) continue;
        if (!append_span(out, &used, first, map->body[id].begin) ||
            !append_span(out, &used, replacement[id].begin, replacement[id].end))
            return 0;
        first = map->body[id].end;
    }
    return append_span(out, &used, first, first + strlen(first));
}

static int same_source(const char *left, const char *right)
{
    while (*left || *right) {
        int a = (unsigned char)*left++, b = (unsigned char)*right++;
        if (a == '\r') {
            a = '\n';
            if (*left == '\n') left++;
        }
        if (b == '\r') {
            b = '\n';
            if (*right == '\n') right++;
        }
        if (a != b) return 0;
    }
    return 1;
}

static int valid_section(const char *text)
{
    const char *end = (const char *)memchr(text, 0, EDIT_CAP);
    int units;
    if (!end) return 0;
    if (end == text) return 1;
    units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text,
                                (int)(end - text), NULL, 0);
    return units > 0 && units < PROJECT_EDITOR_CAP;
}

static int changes_contract(const Project *current, const Project *draft)
{
    static const unsigned port_modules[] = {M_PPI, M_PIT, M_ADC, M_DAC};
    unsigned active = asm_expand(draft->mask);
    int i;
    if (active != asm_expand(current->mask)) return 1;
    for (i = 0; i < 4; i++)
        if ((active & (1u << port_modules[i])) && current->io[i] != draft->io[i])
            return 1;
    if ((active & (1u << M_PPI)) && current->ppi != draft->ppi) return 1;
    if ((active & (1u << M_PIC)) &&
        (current->irq != draft->irq || current->wire.kk1_irq != draft->wire.kk1_irq ||
         current->wire.kk2_irq != draft->wire.kk2_irq)) return 1;
    if ((active & (1u << M_PIT)) &&
        (current->wire.pit_irq != draft->wire.pit_irq ||
         current->wire.pit_clock != draft->wire.pit_clock)) return 1;
    if ((active & (1u << M_ADC)) &&
        (current->wire.adc_irq != draft->wire.adc_irq ||
         current->combo.adc_mode != draft->combo.adc_mode)) return 1;
    return (active & (1u << M_SRAM)) &&
           (current->combo.sram_offset != draft->combo.sram_offset ||
            current->combo.sram_words != draft->combo.sram_words);
}

static const char *merge_active(const Project *current, const Project *fresh,
                                const char baseline[3][EDIT_CAP], Project *candidate,
                                unsigned *conflicts, int *review)
{
    HookMap previous, edited, generated, merged;
    HookBody saved[COMBO_HOOK_LIMIT + 1] = {{0, 0}};
    HookBody normalized[COMBO_HOOK_LIMIT + 1] = {{0, 0}};
    Project *work = NULL;
    const char *error = NULL;
    const char *merged_source;
    int i, id, has_edits = 0, force_main = 0;
    unsigned flags = 0;
    for (i = 0; i < 3; i++) {
        if (!valid_section(current->code[i]) || !valid_section(baseline[i]))
            return invalid_text;
        if (!same_source(current->code[i], baseline[i])) has_edits = 1;
    }
    if (!read_hooks(baseline[0], &previous) || !read_hooks(fresh->code[0], &generated))
        return "已生成的代码含有无效的手写区标记。";
    if (!read_hooks(current->code[0], &edited) || !same_hook_numbers(&previous, &edited))
        force_main = 1;
    else {
        for (i = 0; i < edited.count; i++) {
            id = edited.order[i];
            if (same_body(edited.body[id], previous.body[id])) continue;
            normalized[id] = previous.body[id];
            if (generated.body[id].begin) saved[id] = edited.body[id];
            else force_main = 1;
        }
    }

    work = (Project *)malloc(sizeof(*work));
    if (!work) return no_memory;
    *work = *current;
    if (force_main) strcpy(work->code[0], baseline[0]);
    else if (!replace_hook_bodies(current->code[0], &edited, normalized, work->code[0])) {
        error = invalid_text;
        goto done;
    }
    error = project_merge_sections(baseline, work, candidate, 0, &flags);
    if (error) goto done;
    merged_source = candidate->code[0];
    if (force_main || !read_hooks(merged_source, &merged) ||
        !same_hook_numbers(&generated, &merged)) {
        flags |= 1u;
        merged_source = fresh->code[0];
        merged = generated;
    }
    if (!replace_hook_bodies(merged_source, &merged, saved, work->code[0])) {
        error = invalid_text;
        goto done;
    }
    strcpy(candidate->code[0], work->code[0]);
    for (i = 0; i < 3; i++) {
        if (!valid_section(candidate->code[i])) {
            error = invalid_text;
            goto done;
        }
    }
    *conflicts = flags;
    *review = has_edits && changes_contract(current, fresh);
done:
    free(work);
    return error;
}

const char *combo_workflow_merge(const Project *current, Project *draft,
                                 unsigned *conflicts, int *review)
{
    Project *legacy = NULL, *candidate;
    const char (*baseline)[EDIT_CAP];
    const char *error = NULL;
    unsigned flags = 0;
    int i, needs_review = 0;
    if (!current || !draft || current == draft || !draft->combo.active)
        return "请选择原组合工程与新生成的草稿。";
    for (i = 0; i < 3; i++)
        if (!valid_section(draft->code[i])) return invalid_text;
    candidate = (Project *)malloc(sizeof(*candidate));
    if (!candidate) return no_memory;
    *candidate = *draft;
    if (asm_expand(current->mask) & asm_expand(candidate->mask) & (1u << M_PIC))
        candidate->pic_eoi = current->pic_eoi;
    candidate->combo_meta.has_base = 1;
    memcpy(candidate->combo_meta.base, draft->code, sizeof(draft->code));
    if (current->combo.active) {
        baseline = current->combo_meta.base;
        if (!current->combo_meta.has_base) {
            legacy = (Project *)malloc(sizeof(*legacy));
            if (!legacy) {
                error = no_memory;
                goto done;
            }
            error = combo_build(&current->combo, legacy);
            if (error) goto done;
            baseline = (const char (*)[EDIT_CAP])legacy->code;
        }
        error = merge_active(current, draft, baseline, candidate, &flags, &needs_review);
        if (error) goto done;
    }
    *draft = *candidate;
    if (conflicts) *conflicts = flags;
    if (review) *review = needs_review;
done:
    free(legacy);
    free(candidate);
    return error;
}
