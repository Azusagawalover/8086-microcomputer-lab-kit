#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "taskmerge.h"

#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#endif
#ifndef MB_ERR_INVALID_CHARS
#define MB_ERR_INVALID_CHARS 0x00000008
#endif

#define ASM_IMPORT_CAP (6u * EDIT_CAP + 80000u)
#define DIFF_WINDOW 24

typedef struct {
    const char *text;
    size_t length;
} Line;

typedef struct {
    Line *line;
    int count;
} Lines;

typedef struct {
    int first, end;
    int new_first, new_end;
} Delta;

static const char invalid_section[] = "代码区超出容量或不是有效的 UTF-8 文本。";
static const char no_memory[] = "内存不足，无法处理代码。";
static const char framework_changed[] =
    "无法回读：ASM 生成框架已修改，或部件、片选与当前工程不同。请核对端口或使用旧 ASM 导入。";

static size_t bounded_length(const char *text, size_t cap) {
    size_t length = 0;
    while (length < cap && text[length]) length++;
    return length;
}

static int valid_section(const char *text) {
    size_t length = bounded_length(text, EDIT_CAP);
    int units;
    if (length == EDIT_CAP) return 0;
    if (!length) return 1;
    units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text,
                                (int)length, NULL, 0);
    return units > 0 && units < PROJECT_EDITOR_CAP;
}

static const char *next_line(const char *start, Line *line) {
    const char *end = start;
    while (*end && *end != '\r' && *end != '\n') end++;
    line->text = start;
    line->length = (size_t)(end - start);
    if (*end == '\r') end++;
    if (*end == '\n') end++;
    return end;
}

static int split_lines(const char *text, Lines *out) {
    Line scan;
    const char *p;
    int i = 0;
    out->count = 0;
    for (p = text; *p; p = next_line(p, &scan)) out->count++;
    out->line = (Line *)malloc(((size_t)out->count + 1) * sizeof(Line));
    if (!out->line) return 0;
    for (p = text; *p; i++) p = next_line(p, &out->line[i]);
    return 1;
}

static int same_line(const Line *a, const Line *b) {
    return a->length == b->length && !memcmp(a->text, b->text, a->length);
}

static int same_span(const Lines *a, int first, int end,
                     const Lines *b, int other, int other_end) {
    if (end - first != other_end - other) return 0;
    while (first < end)
        if (!same_line(&a->line[first++], &b->line[other++])) return 0;
    return 1;
}

static int logical_equal(const char *a, const char *b) {
    Line left, right;
    while (*a && *b) {
        a = next_line(a, &left);
        b = next_line(b, &right);
        if (!same_line(&left, &right)) return 0;
    }
    return !*a && !*b;
}

static int anchor_matches(const Lines *lines, int first, int end,
                          const Line *left, const Line *right) {
    int count = 0;
    for (; first + 1 < end; first++)
        if (same_line(&lines->line[first], left) &&
            same_line(&lines->line[first + 1], right)) count++;
    return count;
}

/* Use unique pairs as anchors for nearby changes. For large or repetitive
 * edits with no distinct anchor, keep the remainder as one change.
 */
static void align_change(const Lines *base, const Lines *target, int a, int b,
                         int a_end, int b_end, int *next_a, int *next_b) {
    int a_limit = a_end < a + DIFF_WINDOW ? a_end : a + DIFF_WINDOW;
    int b_limit = b_end < b + DIFF_WINDOW ? b_end : b + DIFF_WINDOW;
    int i, j, best = DIFF_WINDOW * 2;
    *next_a = a_end;
    *next_b = b_end;
    for (i = a; i + 1 < a_limit; i++) {
        const Line *left = &base->line[i], *right = &base->line[i + 1];
        if ((!left->length && !right->length) ||
            anchor_matches(base, a, a_limit, left, right) != 1) continue;
        for (j = b; j + 1 < b_limit; j++) {
            int distance = i - a + j - b;
            if (!distance || distance >= best) continue;
            if (same_line(left, &target->line[j]) &&
                same_line(right, &target->line[j + 1]) &&
                anchor_matches(target, b, b_limit, left, right) == 1) {
                best = distance;
                *next_a = i;
                *next_b = j;
                break;
            }
        }
    }
}

static int diff_sections(const Lines *base, const Lines *target, Delta *deltas) {
    int a = 0, b = 0, count = 0;
    int a_end = base->count, b_end = target->count;
    while (a_end && b_end && same_line(&base->line[a_end - 1], &target->line[b_end - 1])) {
        a_end--;
        b_end--;
    }
    while (a < a_end || b < b_end) {
        int next_a, next_b;
        if (a < a_end && b < b_end && same_line(&base->line[a], &target->line[b])) {
            a++;
            b++;
            continue;
        }
        align_change(base, target, a, b, a_end, b_end, &next_a, &next_b);
        deltas[count].first = a;
        deltas[count].end = next_a;
        deltas[count].new_first = b;
        deltas[count++].new_end = next_b;
        a = next_a;
        b = next_b;
    }
    return count;
}

static int overlap(const Delta *a, const Delta *b) {
    if (a->first == a->end && b->first == b->end)
        return a->first == b->first;
    if (a->first == a->end) return b->first < a->first && a->first < b->end;
    if (b->first == b->end) return a->first < b->first && b->first < a->end;
    return a->first < b->end && b->first < a->end;
}

static int precedes(const Delta *a, const Delta *b) {
    return a->first < b->first || (a->first == b->first && a->end <= b->end);
}

static int append_lines(char *out, size_t *used, const Lines *lines, int first, int end) {
    for (; first < end; first++) {
        const Line *line = &lines->line[first];
        if (line->length + 2 > EDIT_CAP - 1 - *used) return 0;
        memcpy(out + *used, line->text, line->length);
        *used += line->length;
        out[(*used)++] = '\r';
        out[(*used)++] = '\n';
    }
    return 1;
}

/* Return 1 for an automatic merge, 0 for an overlap, and -1 on error. */
static int merge_section(const char *base_text, const char *edit_text,
                         const char *new_text, char *out) {
    Lines base = {NULL, 0}, edit = {NULL, 0}, fresh = {NULL, 0};
    Delta *manual = NULL, *generated = NULL;
    int m, n, i = 0, j = 0, pos = 0, result = -1;
    size_t used = 0;
    if (!split_lines(base_text, &base) || !split_lines(edit_text, &edit) ||
        !split_lines(new_text, &fresh)) goto done;
    manual = (Delta *)malloc(((size_t)base.count + edit.count + 1) * sizeof(Delta));
    generated = (Delta *)malloc(((size_t)base.count + fresh.count + 1) * sizeof(Delta));
    if (!manual || !generated) goto done;
    m = diff_sections(&base, &edit, manual);
    n = diff_sections(&base, &fresh, generated);
    while (i < m || j < n) {
        const Delta *change;
        const Lines *from;
        if (i < m && j < n && overlap(&manual[i], &generated[j])) {
            if (manual[i].first != generated[j].first || manual[i].end != generated[j].end ||
                !same_span(&edit, manual[i].new_first, manual[i].new_end,
                           &fresh, generated[j].new_first, generated[j].new_end)) {
                result = 0;
                goto done;
            }
            j++;
            from = &edit;
            change = &manual[i++];
        } else if (j == n || (i < m && precedes(&manual[i], &generated[j]))) {
            from = &edit;
            change = &manual[i++];
        } else {
            from = &fresh;
            change = &generated[j++];
        }
        if (change->first < pos) {
            result = 0;
            goto done;
        }
        if (!append_lines(out, &used, &base, pos, change->first) ||
            !append_lines(out, &used, from, change->new_first, change->new_end))
            goto done;
        pos = change->end;
    }
    if (!append_lines(out, &used, &base, pos, base.count)) goto done;
    if (used) used -= 2;
    out[used] = 0;
    result = valid_section(out) ? 1 : -1;
done:
    free(generated);
    free(manual);
    free(fresh.line);
    free(edit.line);
    free(base.line);
    return result;
}

static const char *current_baseline(const Project *p, int section) {
    const AsmConfig *cfg;
    if (p->task.active) return p->task.base[section];
    if (p->preset < 0 || p->preset >= 13) return "";
    cfg = &asm_presets[p->preset].cfg;
    if (section == 0) return cfg->main;
    if (section == 1) return cfg->data;
    return cfg->init;
}

static const char *merge_sections(const char *const baseline[3],
                                  const Project *current, Project *generated,
                                  char (*new_baseline)[EDIT_CAP],
                                  unsigned keep, unsigned *conflicts) {
    char (*merged)[EDIT_CAP];
    unsigned overlaps = 0;
    int i;
    if (!current || !generated || current == generated) return "需要两个独立的工程才能合并。";
    merged = (char (*)[EDIT_CAP])malloc(sizeof(generated->code));
    if (!merged) return no_memory;
    for (i = 0; i < 3; i++) {
        const char *base = baseline[i];
        const char *edited = current->code[i], *fresh = generated->code[i];
        unsigned bit = 1u << i;
        int result;
        if (!valid_section(base) || !valid_section(edited) || !valid_section(fresh)) {
            free(merged);
            return invalid_section;
        }
        if (logical_equal(base, edited)) strcpy(merged[i], fresh);
        else if (logical_equal(base, fresh) || logical_equal(edited, fresh))
            strcpy(merged[i], edited);
        else {
            result = merge_section(base, edited, fresh, merged[i]);
            if (result < 0) {
                free(merged);
                return "合并需要更多空间。可缩短代码或分别保存两份工程。";
            }
            if (!result) {
                overlaps |= bit;
                strcpy(merged[i], keep & bit ? edited : fresh);
            }
        }
    }
    for (i = 0; i < 3; i++) {
        if (new_baseline) strcpy(new_baseline[i], generated->code[i]);
        strcpy(generated->code[i], merged[i]);
    }
    free(merged);
    if (conflicts) *conflicts = overlaps;
    return NULL;
}

const char *project_merge_sections(const char baseline[3][EDIT_CAP],
                                   const Project *current, Project *generated,
                                   unsigned keep, unsigned *conflicts) {
    const char *sections[3];
    int i;
    if (!baseline) return "需要生成代码的原始基线。";
    for (i = 0; i < 3; i++) sections[i] = baseline[i];
    return merge_sections(sections, current, generated, NULL, keep, conflicts);
}

const char *task_merge(const Project *current, Project *generated,
                       unsigned keep, unsigned *conflicts) {
    const char *sections[3], *error;
    int i;
    if (!current) return "需要两个独立的工程才能合并。";
    for (i = 0; i < 3; i++) sections[i] = current_baseline(current, i);
    error = merge_sections(sections, current, generated,
                           generated ? generated->task.base : NULL, keep, conflicts);
    if (!error && (asm_expand(current->mask) & asm_expand(generated->mask) & (1u << M_PIC)))
        generated->pic_eoi = current->pic_eoi;
    return error;
}

/* The sentinels are used solely to find the boundary between current engine
 * code and editable code. The saved ASM needs only the existing framework.
 */
static const char *slot_markers[3] = {
    "; ASMGUIMERGE_USER_DATA_24",
    "; ASMGUIMERGE_USER_INIT_24",
    "; ASMGUIMERGE_USER_MAIN_24"
};

static void import_config(const Project *p, AsmConfig *cfg) {
    cfg->mask = p->mask;
    memcpy(cfg->io, p->io, sizeof(cfg->io));
    cfg->ppi = p->ppi;
    cfg->irq = p->irq;
    cfg->pic_eoi = p->pic_eoi;
    cfg->name = "IMPORT";
    cfg->data = slot_markers[0];
    cfg->init = slot_markers[1];
    cfg->main = slot_markers[2];
}

static void normalize_source(const char *from, char *to) {
    char *start = to;
    while (*from) {
        if (*from == '\r') {
            *to++ = '\n';
            from++;
            if (*from == '\n') from++;
        } else *to++ = *from++;
    }
    while (to > start && (to[-1] == '\n' || to[-1] == ' ' || to[-1] == '\t')) to--;
    *to++ = '\n';
    *to = 0;
}

static const char *header_end(const char *text) {
    static const char prefix[] = "; TDX-PITE 8086 实验例程  ";
    const char *p;
    if (strncmp(text, prefix, sizeof(prefix) - 1)) return NULL;
    p = text + sizeof(prefix) - 1;
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
           (*p >= '0' && *p <= '9') || *p == '_') p++;
    return *p == '\n' ? p : NULL;
}

static int match_start(char **source, const char *skeleton, size_t length) {
    static const char anchor[] = "CORE_ANCHOR DB 0\n";
    char *optional;
    if (!strncmp(*source, skeleton, length)) {
        *source += length;
        return 1;
    }
    /* An empty data region can cause the engine to add this placeholder. */
    optional = strstr(*source, "\nDATA SEGMENT\n" "CORE_ANCHOR DB 0\n");
    if (!optional || (size_t)(optional - *source) >= length) return 0;
    optional += strlen("\nDATA SEGMENT\n");
    memmove(optional, optional + sizeof(anchor) - 1,
            strlen(optional + sizeof(anchor) - 1) + 1);
    if (strncmp(*source, skeleton, length)) return 0;
    *source += length;
    return 1;
}

static const char *extract_slot(const char *first, const char *end, char *out, int main) {
    size_t used = 0;
    static const char empty_main[] = "    ; 在这里写主循环。";
    if (main && (size_t)(end - first) == sizeof(empty_main) - 1 &&
        !memcmp(first, empty_main, sizeof(empty_main) - 1)) first = end;
    while (first < end) {
        if (used + (*first == '\n' ? 2 : 1) >= EDIT_CAP) return invalid_section;
        if (*first == '\n') out[used++] = '\r';
        out[used++] = *first++;
    }
    out[used] = 0;
    return valid_section(out) ? NULL : invalid_section;
}

const char *project_import_edits(const char *full, Project *draft) {
    static const int target[] = {1, 2, 0};
    AsmConfig cfg;
    char *input = NULL, *skeleton = NULL, *marker, *cursor, *after, *end;
    char (*slots)[EDIT_CAP] = NULL;
    char *marks[3], *first[3];
    const char *source_head, *skeleton_head, *error = NULL;
    size_t total, length;
    int i;
    if (!full || !draft) return "需要一个 ASM 文件和当前工程。";
    total = bounded_length(full, ASM_IMPORT_CAP + ASM_TEACHING_ALLOWANCE);
    if (total >= ASM_IMPORT_CAP + ASM_TEACHING_ALLOWANCE)
        return "ASM 文件超出可回读的大小。";
    if (total >= 3 && !memcmp(full, "\xef\xbb\xbf", 3)) full += 3;
    input = (char *)malloc(total + 2);
    skeleton = (char *)malloc(ASM_IMPORT_CAP);
    slots = (char (*)[EDIT_CAP])malloc(sizeof(draft->code));
    if (!input || !skeleton || !slots) { error = no_memory; goto done; }
    normalize_source(full, input);
    asm_remove_teaching_notes(input);
    if (bounded_length(input, ASM_IMPORT_CAP) >= ASM_IMPORT_CAP) {
        error = "ASM 文件超出可回读的大小。";
        goto done;
    }
    import_config(draft, &cfg);
    error = asm_build(&cfg, skeleton, ASM_IMPORT_CAP);
    if (error) goto done;
    error = framework_changed;
    source_head = header_end(input);
    skeleton_head = header_end(skeleton);
    if (!source_head || !skeleton_head) goto done;
    for (i = 0; i < 3; i++) {
        marks[i] = strstr(skeleton, slot_markers[i]);
        if (!marks[i]) goto done;
        first[i] = marks[i] + strlen(slot_markers[i]);
    }
    cursor = (char *)source_head;
    if (!match_start(&cursor, skeleton_head, (size_t)(marks[0] - skeleton_head))) goto done;
    for (i = 0; i < 3; i++) {
        marker = i < 2 ? marks[i + 1] : first[i] + strlen(first[i]);
        length = (size_t)(marker - first[i]);
        if (i < 2) {
            char saved = *marker;
            *marker = 0;
            end = strstr(cursor, first[i]);
            after = end ? strstr(end + length, first[i]) : NULL;
            *marker = saved;
            if (!end || after) goto done;
        } else {
            total = strlen(cursor);
            if (total < length) goto done;
            end = cursor + total - length;
            if (memcmp(end, first[i], length)) goto done;
        }
        error = extract_slot(cursor, end, slots[target[i]], i == 2);
        if (error) goto done;
        error = framework_changed;
        cursor = end + length;
    }
    cfg.main = slots[0];
    cfg.data = slots[1];
    cfg.init = slots[2];
    error = asm_build(&cfg, skeleton, ASM_IMPORT_CAP);
    if (error) goto done;
    for (i = 0; i < 3; i++)
        if (!logical_equal(draft->code[i], slots[i])) strcpy(draft->code[i], slots[i]);
done:
    free(slots);
    free(skeleton);
    free(input);
    return error;
}

const char *task_import_edits(const char *full, Project *draft) {
    return project_import_edits(full, draft);
}
