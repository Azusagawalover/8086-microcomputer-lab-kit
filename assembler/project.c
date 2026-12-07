#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "project.h"
#include "peer_presets.h"
#include "comboadctime.h"

/* The bundled Win32 TCC headers omit the NLS declarations. */
#ifndef CP_UTF8
#define CP_UTF8 65001
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
#endif
#ifndef MB_ERR_INVALID_CHARS
#define MB_ERR_INVALID_CHARS 0x00000008
#endif

/* Explicit little-endian fields keep the format independent of C padding.
 * All versions have magic[8], version, payload length and payload CRC32.
 * The v1 payload stores 14 settings, 3 byte lengths and MAIN/DATA/INIT bytes.
 * The v2 payload appends the rule count, signed rules, A/B variant,
 * question and baseline byte lengths, then the corresponding UTF-8 bytes.
 * The v3 payload appends combination settings, rows, the question byte length
 * and the original UTF-8 question directly to the v1 payload.
 * The v4 payload extends each v3 row with the logic and second condition.
 * The v5 payload appends the three baseline byte lengths and UTF-8 sections.
 * The v6 payload adds the third predicate to each v4 row and appends T2/T3
 * endpoint pairs, a baseline flag, variable name lengths and UTF-8 names,
 * then the v5 baseline if present.
 * The v7 payload appends ADC timeout milliseconds, DAC sample count, and
 * that many raw sample bytes to the v6 payload.
 * The IRQ field stores selected lines in bits 0-1 and manual EOI in bit 2.
 * Bit 3 indicates a custom-parts trailer after the usual payload for that version.
 * The trailer is part of the payload CRC. Part schema v1 stores a version and
 * row count, then rows in PART_* order. Each row contains its mode, signed
 * parameter words, two text lengths, and UTF-8 bytes without terminators.
 * Part schema v2 appends countdown keys, key mappings, event rules and hooks
 * after the existing rows. Each action stores its kind, argument and text.
 * Part schema v3 appends action pairs for each pulse and both edges of each
 * switch. The pairs use the same encoding as the v2 actions.
 * The last DWORD gives the full trailer length, including that DWORD.
 * Profiles without extended settings retain their original v1 serialization.
 */
#define PROJECT_VERSION_SOURCE 1u
#define PROJECT_VERSION_TASK 2u
#define PROJECT_VERSION_COMBO_SINGLE 3u
#define PROJECT_VERSION_COMBO 4u
#define PROJECT_VERSION_COMBO_BASE 5u
#define PROJECT_VERSION_COMBO_EXTENDED 6u
#define PROJECT_VERSION_COMBO_SETTINGS 7u
#define HEADER_BYTES 20u
#define FIELD_COUNT 17u
#define FIXED_BYTES (FIELD_COUNT * 4u)
#define PROJECT_IRQ_LINE_MASK 3u
#define PROJECT_IRQ_MANUAL_EOI 4u
#define PROJECT_HAS_PARTS 8u
#define PART_SCHEMA_VERSION 1u
#define PART_SCHEMA_CUSTOM 2u
#define PART_SCHEMA_INPUT_ACTIONS 3u
#define PART_LEGACY_ROWS 13
#define PART_MODE_MAX 31u
#define PART_TRAILER_HEADER_BYTES 8u
#define PART_ROW_BYTES ((1u + PART_FIELDS + 2u) * 4u)
#define PART_TRAILER_FOOTER_BYTES 4u
#define PART_TRAILER_BYTES(rows) (PART_TRAILER_HEADER_BYTES + (rows) * PART_ROW_BYTES + PART_TRAILER_FOOTER_BYTES)
#define PART_TRAILER_MIN_BYTES PART_TRAILER_BYTES(PART_LEGACY_ROWS)
#define PART_ACTION_BYTES (3u * 4u)
#define PART_CUSTOM_ACTIONS (2u * (PART_KEY_COUNT + PART_RULE_COUNT) + PART_COUNT * PART_HOOK_COUNT)
#define PART_CUSTOM_FIXED_BYTES ((3u + PART_KEY_COUNT * 4u + PART_RULE_COUNT * 6u + PART_COUNT * 2u) * 4u + \
                                 PART_CUSTOM_ACTIONS * PART_ACTION_BYTES)
#define PART_CUSTOM_MAX_BYTES (PART_CUSTOM_FIXED_BYTES + PART_CUSTOM_ACTIONS * (PART_ACTION_TEXT_CAP - 1u) + \
                               PART_RULE_COUNT * (PART_RULE_NAME_CAP - 1u))
#define PART_INPUT_ACTIONS (2u * PART_PULSE_COUNT + 4u * PART_SWITCH_COUNT)
#define PART_INPUT_FIXED_BYTES (PART_INPUT_ACTIONS * PART_ACTION_BYTES)
#define PART_INPUT_MAX_BYTES (PART_INPUT_FIXED_BYTES + PART_INPUT_ACTIONS * (PART_ACTION_TEXT_CAP - 1u))
#define PART_TRAILER_MAX_BYTES (PART_TRAILER_BYTES(PART_COUNT) + PART_COUNT * 2u * (PART_TEXT_CAP - 1u) + \
                                PART_CUSTOM_MAX_BYTES + PART_INPUT_MAX_BYTES)
#define TASK_FIXED_BYTES ((1u + R_COUNT + 1u + 4u) * 4u)
#define COMBO_FIXED_BYTES (14u * 4u)
#define COMBO_SINGLE_ROW_BYTES (7u * 4u)
#define COMBO_ROW_BYTES (10u * 4u)
#define COMBO_EXT_ROW_BYTES (12u * 4u)
#define COMBO_BASE_LENGTH_BYTES (3u * 4u)
#define COMBO_EXT_LENGTH_BYTES ((5u + COMBO_VAR_LIMIT) * 4u)
#define COMBO_SETTINGS_BYTES (2u * 4u)
#define MAX_TASK_BYTES (TASK_FIXED_BYTES + 3u * (EDIT_CAP - 1u) + TASK_TEXT_CAP - 1u)
#define MAX_COMBO_BYTES (COMBO_FIXED_BYTES + COMBO_LIMIT * COMBO_EXT_ROW_BYTES + 4u + COMBO_TEXT_CAP - 1u + \
                         COMBO_EXT_LENGTH_BYTES + COMBO_VAR_LIMIT * (COMBO_VAR_NAME_CAP - 1u) + \
                         COMBO_BASE_LENGTH_BYTES + 3u * (EDIT_CAP - 1u) + \
                         COMBO_SETTINGS_BYTES + COMBO_DAC_TABLE_LIMIT)
#define MAX_METADATA_BYTES ((MAX_TASK_BYTES > MAX_COMBO_BYTES) ? MAX_TASK_BYTES : MAX_COMBO_BYTES)
#define MAX_FILE_BYTES (HEADER_BYTES + FIXED_BYTES + 3u * (EDIT_CAP - 1u) + MAX_METADATA_BYTES + PART_TRAILER_MAX_BYTES)

typedef struct {
    DWORD code[3], question, base[3], var_names[COMBO_VAR_LIMIT];
    DWORD parts, part_schema, part_text[PART_COUNT][2];
    int part_rows;
} ProjectLengths;

static const unsigned char project_magic[8] = {'M','I','C','R','O','P','R','J'};

static void put32(unsigned char *p, DWORD value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static DWORD get32(const unsigned char *p) {
    return (DWORD)p[0] | ((DWORD)p[1] << 8) |
           ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24);
}

static int get_signed32(const unsigned char *p) {
    DWORD bits = get32(p);
    /* Avoid implementation-defined conversion of unsigned values over INT_MAX. */
    return bits <= INT_MAX ? (int)bits : -1 - (int)(0xffffffffu - bits);
}

static DWORD crc32_bytes(const unsigned char *p, size_t length) {
    DWORD crc = 0xffffffffu;
    size_t i;
    int bit;
    for (i = 0; i < length; i++) {
        crc ^= p[i];
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
        }
    }
    return crc ^ 0xffffffffu;
}

static int wire_irq_valid(int value) {
    return value == 0 || value == 6 || value == 7;
}

static const char *validate_text(const char *text, size_t capacity, int char_capacity,
                                 DWORD *length) {
    const char *end = (const char *)memchr(text, 0, capacity);
    int characters;
    if (!end) return "工程文本超过容量，或缺少字符串结束标记。";
    *length = (DWORD)(end - text);
    if (!*length) return NULL;
    characters = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)*length, NULL, 0);
    if (!characters) return "工程文本不是有效的 UTF-8。";
    if (characters >= char_capacity) return "工程编辑区超过容量，请先缩短代码。";
    return NULL;
}

static const char *validate_variable_name(const char *name, DWORD *length) {
    const char *end = (const char *)memchr(name, 0, COMBO_VAR_NAME_CAP);
    WCHAR text[COMBO_VAR_NAME_CAP];
    int characters, i;
    if (!end) return "组合工程中的变量名长度超过容量。";
    *length = (DWORD)(end - name);
    if (!*length) return NULL;
    characters = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, (int)*length,
                                     text, COMBO_VAR_NAME_CAP);
    if (!characters) return "组合工程中的变量名不是有效的 UTF-8。";
    for (i = 0; i < characters; i++) {
        if (text[i] < 0x20 || (text[i] >= 0x7f && text[i] <= 0x9f) ||
            text[i] == 0x2028 || text[i] == 0x2029)
            return "组合工程中的变量名含控制字符或换行。";
    }
    return NULL;
}

static const char *validate_part_actions(const PartAction *actions, int count,
                                        DWORD *text_bytes, int *active) {
    const char *error;
    DWORD length;
    int i;
    for (i = 0; i < count; i++) {
        const PartAction *action = &actions[i];
        if (action->kind < PAK_NONE || action->kind >= PAK_COUNT)
            return "工程中的自定义部件动作编号无效。";
        error = validate_text(action->text, sizeof(action->text),
                              PART_ACTION_TEXT_CAP, &length);
        if (error) return error;
        *text_bytes += length;
        if (action->kind || action->value || length) *active = 1;
    }
    return NULL;
}

static const char *validate_part_custom(const PartsProfile *profile, DWORD *bytes) {
    const char *error;
    DWORD text_bytes = 0, length;
    int i, active = 0;
    for (i = 0; i < 3; i++) {
        int key = profile->countdown_key[i];
        if (key && (key < 10 || key >= PART_KEY_COUNT))
            return "工程中的倒计时控制键号码无效。";
        if (key) active = 1;
    }
    for (i = 0; i < PART_KEY_COUNT; i++) {
        const PartKeyRule *key = &profile->key[i];
        if (key->behavior < PKB_INHERIT || key->behavior >= PKB_COUNT ||
            key->trigger < PKT_INHERIT || key->trigger >= PKT_COUNT ||
            key->hold_ms < 0 || key->hold_ms > 60000 ||
            key->repeat_ms < 0 || key->repeat_ms > 60000)
            return "工程中的按键功能设置超出范围。";
        if (key->behavior || key->trigger || key->hold_ms || key->repeat_ms) active = 1;
        error = validate_part_actions(key->action, 2, &text_bytes, &active);
        if (error) return error;
    }
    for (i = 0; i < PART_RULE_COUNT; i++) {
        const PartRule *rule = &profile->rule[i];
        if (rule->event < PEV_NONE || rule->event >= PEV_COUNT ||
            rule->repeat < 0 || rule->repeat > 1 ||
            rule->condition < PCO_ALWAYS || rule->condition >= PCO_COUNT)
            return "工程中的部件联动规则设置超出范围。";
        error = validate_text(rule->variable, sizeof(rule->variable),
                              PART_RULE_NAME_CAP, &length);
        if (error) return error;
        text_bytes += length;
        if (rule->event || rule->argument || rule->repeat || rule->condition ||
            rule->compare || length) active = 1;
        error = validate_part_actions(rule->action, 2, &text_bytes, &active);
        if (error) return error;
    }
    for (i = 0; i < PART_COUNT; i++) {
        const PartHook *hook = &profile->hook[i];
        if (hook->event < PEV_NONE || hook->event >= PEV_COUNT)
            return "工程中的自定义部件事件编号无效。";
        if (hook->event || hook->argument) active = 1;
        error = validate_part_actions(hook->slot, PART_HOOK_COUNT, &text_bytes, &active);
        if (error) return error;
    }
    *bytes = active ? PART_CUSTOM_FIXED_BYTES + text_bytes : 0u;
    return NULL;
}

static const char *validate_part_input_actions(const PartsProfile *profile, DWORD *bytes) {
    const char *error;
    DWORD text_bytes = 0;
    int i, edge, active = 0;
    for (i = 0; i < PART_PULSE_COUNT; i++) {
        error = validate_part_actions(profile->pulse_action[i], 2, &text_bytes, &active);
        if (error) return error;
    }
    for (i = 0; i < PART_SWITCH_COUNT; i++) {
        for (edge = 0; edge < 2; edge++) {
            error = validate_part_actions(profile->switch_action[i][edge], 2, &text_bytes, &active);
            if (error) return error;
        }
    }
    *bytes = active ? PART_INPUT_FIXED_BYTES + text_bytes : 0u;
    return NULL;
}

static const char *validate_parts_profile(const PartsProfile *profile, ProjectLengths *lengths) {
    const char *error;
    DWORD custom_bytes, input_bytes;
    int part, text, active = 0;
    lengths->parts = 0u;
    lengths->part_rows = PART_LEGACY_ROWS;
    for (part = 0; part < PART_COUNT; part++) {
        int mode = profile->item[part].mode;
        if (mode < 0 || (unsigned)mode > PART_MODE_MAX)
            return "工程中的部件模式编号无效。";
        if (mode) {
            active = 1;
            if (part >= PART_LEGACY_ROWS) lengths->part_rows = PART_COUNT;
        }
    }
    error = validate_part_custom(profile, &custom_bytes);
    if (error) return error;
    error = validate_part_input_actions(profile, &input_bytes);
    if (error) return error;
    if (!active && !custom_bytes && !input_bytes) return NULL;
    if (input_bytes) {
        lengths->part_schema = PART_SCHEMA_INPUT_ACTIONS;
        if (!custom_bytes) custom_bytes = PART_CUSTOM_FIXED_BYTES;
    } else {
        lengths->part_schema = custom_bytes ? PART_SCHEMA_CUSTOM : PART_SCHEMA_VERSION;
    }
    lengths->parts = PART_TRAILER_BYTES(lengths->part_rows) + custom_bytes + input_bytes;
    for (part = 0; part < lengths->part_rows; part++) {
        for (text = 0; text < 2; text++) {
            error = validate_text(profile->item[part].text[text], PART_TEXT_CAP,
                                  PART_TEXT_CAP, &lengths->part_text[part][text]);
            if (error) return error;
            lengths->parts += lengths->part_text[part][text];
        }
    }
    return NULL;
}

static const char *validate_project(const Project *p, ProjectLengths *lengths) {
    unsigned allowed = (1u << M_COUNT) - 1u;
    const char *error;
    int i;
    if (!p) return "工程数据为空。";
    if (p->preset < 0 || p->preset >= PEER_PRESET_LIMIT)
        return "工程中的例程编号无效。";
    if (p->mask & ~allowed) return "工程包含未知的部件编号。";
    for (i = 0; i < 4; i++) {
        if (p->io[i] < 0 || p->io[i] > 3) return "工程中的IOY编号无效。";
    }
    if (p->ppi != 0x80 && p->ppi != 0x81 && p->ppi != 0x89 && p->ppi != 0x90)
        return "工程中的8255控制字无效。";
    if (p->irq & ~PROJECT_IRQ_LINE_MASK) return "工程中的系统中断选择无效。";
    if (p->pic_eoi != ASM_EOI_AUTO && p->pic_eoi != ASM_EOI_MANUAL)
        return "工程中的 EOI 模式无效。";
    if (!wire_irq_valid(p->wire.pit_irq) || !wire_irq_valid(p->wire.adc_irq) ||
        !wire_irq_valid(p->wire.kk1_irq) || !wire_irq_valid(p->wire.kk2_irq))
        return "工程中的中断连线编号无效。";
    if (p->wire.pit_clock < 0 || p->wire.pit_clock > 2)
        return "工程中的8254时钟来源无效。";
    if (p->section < 0 || p->section > 2) return "工程中的编辑区编号无效。";
    if (p->preset >= PEER_PRESET_FIRST &&
        (p->section != 0 || !p->code[0][0] || p->code[1][0] || p->code[2][0] ||
         p->task.active || p->combo.active))
        return "题库例程的配置只使用完整 ASM 编辑区。";
    for (i = 0; i < 3; i++) {
        error = validate_text(p->code[i], EDIT_CAP, PROJECT_EDITOR_CAP, &lengths->code[i]);
        if (error) return error;
    }
    if (p->task.active && p->combo.active) return "题目工程和组合工程必须分别保存。";
    if (p->combo_meta.has_base != 0 && (p->combo_meta.has_base != 1 || !p->combo.active))
        return "组合工程中的生成基线标记无效。";
    if (p->task.active) {
        if (p->task.active != 1) return "题目工程标记无效。";
        if (p->task.variant < 0 || p->task.variant > 2) return "题目工程的 A/B 选项无效。";
        error = validate_text(p->task.question, TASK_TEXT_CAP, TASK_TEXT_CAP, &lengths->question);
        if (error) return error;
        for (i = 0; i < 3; i++) {
            error = validate_text(p->task.base[i], EDIT_CAP, PROJECT_EDITOR_CAP, &lengths->base[i]);
            if (error) return error;
        }
    }
    if (p->combo.active) {
        if (p->combo.active != 1) return "组合工程标记无效。";
        if (p->combo.rows < 1 || p->combo.rows > COMBO_LIMIT)
            return "组合工程行数超过范围或未填写规则。";
        if (p->combo.adc_timeout_ms < 0 || (unsigned)p->combo.adc_timeout_ms > COMBO_ADC_TIMEOUT_MAX_MS)
            return "组合工程中的 ADC 超时设置超出范围。";
        if (p->combo.dac_sample_count > COMBO_DAC_TABLE_LIMIT)
            return "组合工程中的 DAC 样点数超过容量。";
        error = validate_text(p->combo.question, COMBO_TEXT_CAP, COMBO_TEXT_CAP, &lengths->question);
        if (error) return error;
        for (i = 0; i < COMBO_VAR_LIMIT; i++) {
            error = validate_variable_name(p->combo.var_name[i], &lengths->var_names[i]);
            if (error) return error;
        }
        if (p->combo_meta.has_base) {
            for (i = 0; i < 3; i++) {
                error = validate_text(p->combo_meta.base[i], EDIT_CAP, PROJECT_EDITOR_CAP, &lengths->base[i]);
                if (error) return error;
            }
        }
    }
    /* Save drafts with unresolved rules, part parameters and hardware conflicts.
     * The generator checks their semantics when producing ASM.
     */
    return validate_parts_profile(&p->parts, lengths);
}

static const char *absolute_path(const wchar_t *path, wchar_t **result) {
    DWORD needed, written;
    size_t length, prefix, skip;
    wchar_t *full, *extended;
    *result = NULL;
    if (!path || !path[0]) return "请选择工程文件的位置。";
    needed = GetFullPathNameW(path, 0, NULL, NULL);
    if (!needed || needed > 32720u) return "工程文件路径无效或过长。";
    full = (wchar_t *)malloc((size_t)needed * sizeof(wchar_t));
    if (!full) return "内存不足，无法处理工程文件。";
    written = GetFullPathNameW(path, needed, full, NULL);
    if (!written || written >= needed) {
        free(full);
        return "无法确定工程文件的完整路径。";
    }
    if (wcsncmp(full, L"\\\\.\\", 4) == 0) {
        free(full);
        return "请选择普通工程文件路径。";
    }
    if (wcsncmp(full, L"\\\\?\\", 4) == 0) {
        *result = full;
        return NULL;
    }
    length = wcslen(full);
    skip = full[0] == L'\\' && full[1] == L'\\' ? 2u : 0u;
    prefix = skip ? 8u : 4u;
    extended = (wchar_t *)malloc((prefix + length - skip + 1u) * sizeof(wchar_t));
    if (!extended) {
        free(full);
        return "内存不足，无法处理工程文件。";
    }
    memcpy(extended, skip ? L"\\\\?\\UNC\\" : L"\\\\?\\", prefix * sizeof(wchar_t));
    memcpy(extended + prefix, full + skip, (length - skip + 1u) * sizeof(wchar_t));
    free(full);
    *result = extended;
    return NULL;
}

static void hex8(wchar_t *out, DWORD value) {
    static const wchar_t digits[] = L"0123456789ABCDEF";
    int i;
    for (i = 7; i >= 0; i--) {
        out[i] = digits[value & 15u];
        value >>= 4;
    }
}

static HANDLE create_sibling(const wchar_t *path, wchar_t **temporary) {
    static volatile LONG serial;
    size_t length = wcslen(path);
    wchar_t *name;
    HANDLE handle;
    DWORD error;
    int attempt;
    *temporary = NULL;
    if (length > 32720u) return INVALID_HANDLE_VALUE;
    name = (wchar_t *)malloc((length + 24u) * sizeof(wchar_t));
    if (!name) return INVALID_HANDLE_VALUE;
    memcpy(name, path, length * sizeof(wchar_t));
    memcpy(name + length, L".tmp-", 5u * sizeof(wchar_t));
    hex8(name + length + 5u, GetCurrentProcessId());
    name[length + 13u] = L'-';
    name[length + 22u] = L'\0';
    for (attempt = 0; attempt < 64; attempt++) {
        hex8(name + length + 14u, GetTickCount() ^ (DWORD)InterlockedIncrement(&serial));
        handle = CreateFileW(name, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
        if (handle != INVALID_HANDLE_VALUE) {
            *temporary = name;
            return handle;
        }
        error = GetLastError();
        if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) break;
    }
    free(name);
    return INVALID_HANDLE_VALUE;
}

static int write_all(HANDLE handle, const unsigned char *data, DWORD length) {
    DWORD position = 0, written;
    while (position < length) {
        if (!WriteFile(handle, data + position, length - position, &written, NULL) || !written)
            return 0;
        position += written;
    }
    return 1;
}

static void write_task(unsigned char *bytes, const TaskMeta *task, const ProjectLengths *lengths) {
    unsigned offset = 0;
    int i;
    put32(bytes + offset, R_COUNT);
    offset += 4;
    for (i = 0; i < R_COUNT; i++, offset += 4)
        put32(bytes + offset, (DWORD)task->spec.v[i]);
    put32(bytes + offset, (DWORD)task->variant);
    offset += 4;
    put32(bytes + offset, lengths->question);
    offset += 4;
    for (i = 0; i < 3; i++, offset += 4)
        put32(bytes + offset, lengths->base[i]);
    memcpy(bytes + offset, task->question, lengths->question);
    offset += lengths->question;
    for (i = 0; i < 3; i++) {
        memcpy(bytes + offset, task->base[i], lengths->base[i]);
        offset += lengths->base[i];
    }
}

static DWORD combo_rule_bytes(DWORD rows, DWORD row_bytes) {
    return COMBO_FIXED_BYTES + rows * row_bytes;
}

static DWORD combo_row_width(DWORD version) {
    if (version == PROJECT_VERSION_COMBO_SINGLE) return COMBO_SINGLE_ROW_BYTES;
    if (version >= PROJECT_VERSION_COMBO_EXTENDED) return COMBO_EXT_ROW_BYTES;
    return COMBO_ROW_BYTES;
}

static int combo_needs_extension(const ComboSpec *combo) {
    const ComboRule *row;
    int i;
    for (i = 0; i < 2; i++)
        if (combo->aux_first[i] || combo->aux_last[i]) return 1;
    for (i = 0; i < COMBO_VAR_LIMIT; i++)
        if (combo->var_name[i][0]) return 1;
    for (i = 0; i < combo->rows; i++) {
        row = &combo->rule[i];
        if ((row->logic >= CL_AND3 && row->logic < CL_COUNT) ||
            (row->event >= CE_VAR_CHANGED && row->event < CE_COUNT) ||
            (row->condition >= CC_TIME_LEFT_LE && row->condition < CC_COUNT) ||
            (row->logic != CL_SINGLE && row->condition2 >= CC_TIME_LEFT_LE && row->condition2 < CC_COUNT) ||
            (row->action >= CA_ZONE_BLINK && row->action < CA_COUNT))
            return 1;
    }
    return 0;
}

static void write_combo(unsigned char *bytes, const ComboSpec *combo, DWORD question_length,
                        DWORD row_bytes) {
    const ComboRule *row;
    int i;
    put32(bytes, (DWORD)combo->rows);
    for (i = 0; i < 4; i++) {
        put32(bytes + 4 + 4 * i, (DWORD)combo->io[i]);
        put32(bytes + 20 + 4 * i, (DWORD)combo->route[i]);
    }
    put32(bytes + 36, (DWORD)combo->adc_mode);
    put32(bytes + 40, (DWORD)combo->timer_first);
    put32(bytes + 44, (DWORD)combo->timer_last);
    put32(bytes + 48, (DWORD)combo->sram_offset);
    put32(bytes + 52, (DWORD)combo->sram_words);
    bytes += COMBO_FIXED_BYTES;
    for (i = 0; i < combo->rows; i++, bytes += row_bytes) {
        row = &combo->rule[i];
        put32(bytes, (DWORD)row->event);
        put32(bytes + 4, (DWORD)row->event_arg);
        put32(bytes + 8, (DWORD)row->condition);
        put32(bytes + 12, (DWORD)row->condition_arg);
        put32(bytes + 16, (DWORD)row->action);
        put32(bytes + 20, (DWORD)row->arg);
        put32(bytes + 24, (DWORD)row->extra);
        put32(bytes + 28, (DWORD)row->logic);
        put32(bytes + 32, (DWORD)row->condition2);
        put32(bytes + 36, (DWORD)row->condition_arg2);
        if (row_bytes == COMBO_EXT_ROW_BYTES) {
            put32(bytes + 40, (DWORD)row->condition3);
            put32(bytes + 44, (DWORD)row->condition_arg3);
        }
    }
    put32(bytes, question_length);
    memcpy(bytes + 4, combo->question, question_length);
}

static unsigned char *write_combo_base(unsigned char *bytes, const ComboMeta *meta,
                                      const DWORD lengths[3]) {
    unsigned char *section = bytes + COMBO_BASE_LENGTH_BYTES;
    int i;
    for (i = 0; i < 3; i++) {
        put32(bytes + i * 4, lengths[i]);
        memcpy(section, meta->base[i], lengths[i]);
        section += lengths[i];
    }
    return section;
}

static unsigned char *write_combo_extension(unsigned char *bytes, const Project *project,
                                            const ProjectLengths *lengths) {
    unsigned char *section = bytes + COMBO_EXT_LENGTH_BYTES;
    int i;
    for (i = 0; i < 2; i++) {
        put32(bytes + i * 8, (DWORD)project->combo.aux_first[i]);
        put32(bytes + i * 8 + 4, (DWORD)project->combo.aux_last[i]);
    }
    put32(bytes + 16, (DWORD)project->combo_meta.has_base);
    for (i = 0; i < COMBO_VAR_LIMIT; i++) {
        put32(bytes + 20 + i * 4, lengths->var_names[i]);
        memcpy(section, project->combo.var_name[i], lengths->var_names[i]);
        section += lengths->var_names[i];
    }
    if (project->combo_meta.has_base) section = write_combo_base(section, &project->combo_meta, lengths->base);
    return section;
}

static void write_combo_settings(unsigned char *bytes, const ComboSpec *combo) {
    put32(bytes, (DWORD)combo->adc_timeout_ms);
    put32(bytes + 4, (DWORD)combo->dac_sample_count);
    memcpy(bytes + COMBO_SETTINGS_BYTES, combo->dac_samples, combo->dac_sample_count);
}

static unsigned char *write_part_text(unsigned char *row, const char *text) {
    DWORD length = (DWORD)strlen(text);
    put32(row, length);
    memcpy(row + 4u, text, length);
    return row + 4u + length;
}

static unsigned char *write_part_actions(unsigned char *row, const PartAction *actions,
                                         int count) {
    int i;
    for (i = 0; i < count; i++) {
        put32(row, (DWORD)actions[i].kind);
        put32(row + 4u, (DWORD)actions[i].value);
        row = write_part_text(row + 8u, actions[i].text);
    }
    return row;
}

static unsigned char *write_part_custom(unsigned char *row, const PartsProfile *profile) {
    int i;
    for (i = 0; i < 3; i++, row += 4u) put32(row, (DWORD)profile->countdown_key[i]);
    for (i = 0; i < PART_KEY_COUNT; i++) {
        const PartKeyRule *key = &profile->key[i];
        put32(row, (DWORD)key->behavior);
        put32(row + 4u, (DWORD)key->trigger);
        put32(row + 8u, (DWORD)key->hold_ms);
        put32(row + 12u, (DWORD)key->repeat_ms);
        row = write_part_actions(row + 16u, key->action, 2);
    }
    for (i = 0; i < PART_RULE_COUNT; i++) {
        const PartRule *rule = &profile->rule[i];
        put32(row, (DWORD)rule->event);
        put32(row + 4u, (DWORD)rule->argument);
        put32(row + 8u, (DWORD)rule->repeat);
        put32(row + 12u, (DWORD)rule->condition);
        put32(row + 16u, (DWORD)rule->compare);
        row = write_part_text(row + 20u, rule->variable);
        row = write_part_actions(row, rule->action, 2);
    }
    for (i = 0; i < PART_COUNT; i++) {
        const PartHook *hook = &profile->hook[i];
        put32(row, (DWORD)hook->event);
        put32(row + 4u, (DWORD)hook->argument);
        row = write_part_actions(row + 8u, hook->slot, PART_HOOK_COUNT);
    }
    return row;
}

static unsigned char *write_part_input_actions(unsigned char *row, const PartsProfile *profile) {
    int i, edge;
    for (i = 0; i < PART_PULSE_COUNT; i++)
        row = write_part_actions(row, profile->pulse_action[i], 2);
    for (i = 0; i < PART_SWITCH_COUNT; i++)
        for (edge = 0; edge < 2; edge++)
            row = write_part_actions(row, profile->switch_action[i][edge], 2);
    return row;
}

static void write_parts_profile(unsigned char *bytes, const PartsProfile *profile,
                                const ProjectLengths *lengths) {
    unsigned char *row = bytes + PART_TRAILER_HEADER_BYTES;
    int part, field, text;
    put32(bytes, lengths->part_schema);
    put32(bytes + 4, (DWORD)lengths->part_rows);
    for (part = 0; part < lengths->part_rows; part++) {
        const PartChoice *choice = &profile->item[part];
        put32(row, (DWORD)choice->mode);
        row += 4;
        for (field = 0; field < PART_FIELDS; field++, row += 4)
            put32(row, (DWORD)choice->value[field]);
        for (text = 0; text < 2; text++, row += 4)
            put32(row, lengths->part_text[part][text]);
        for (text = 0; text < 2; text++) {
            DWORD length = lengths->part_text[part][text];
            memcpy(row, choice->text[text], length);
            row += length;
        }
    }
    if (lengths->part_schema >= PART_SCHEMA_CUSTOM) row = write_part_custom(row, profile);
    if (lengths->part_schema == PART_SCHEMA_INPUT_ACTIONS) row = write_part_input_actions(row, profile);
    put32(row, lengths->parts);
}

const char *project_save(const wchar_t *path, const Project *p) {
    const char *error;
    ProjectLengths lengths;
    DWORD fields[FIELD_COUNT], size, index, position, version, row_bytes;
    unsigned char *bytes = NULL;
    wchar_t *full = NULL, *temporary = NULL;
    HANDLE handle = INVALID_HANDLE_VALUE;
    int i;
    error = validate_project(p, &lengths);
    if (error) return error;
    error = absolute_path(path, &full);
    if (error) return error;
    size = HEADER_BYTES + FIXED_BYTES + lengths.code[0] + lengths.code[1] + lengths.code[2];
    version = PROJECT_VERSION_SOURCE;
    if (p->task.active) {
        version = PROJECT_VERSION_TASK;
        size += TASK_FIXED_BYTES + lengths.question +
                lengths.base[0] + lengths.base[1] + lengths.base[2];
    } else if (p->combo.active) {
        version = PROJECT_VERSION_COMBO;
        if (p->combo_meta.has_base) {
            version = PROJECT_VERSION_COMBO_BASE;
            size += COMBO_BASE_LENGTH_BYTES + lengths.base[0] + lengths.base[1] + lengths.base[2];
        }
        if (p->combo.adc_timeout_ms || p->combo.dac_sample_count ||
            p->combo.rows > COMBO_LEGACY_LIMIT) {
            version = PROJECT_VERSION_COMBO_SETTINGS;
            size += COMBO_SETTINGS_BYTES + p->combo.dac_sample_count;
        } else if (combo_needs_extension(&p->combo)) {
            version = PROJECT_VERSION_COMBO_EXTENDED;
        }
        if (version >= PROJECT_VERSION_COMBO_EXTENDED) {
            size += COMBO_EXT_LENGTH_BYTES;
            for (i = 0; i < COMBO_VAR_LIMIT; i++) size += lengths.var_names[i];
        }
        size += combo_rule_bytes((DWORD)p->combo.rows, combo_row_width(version)) + 4u + lengths.question;
    }
    size += lengths.parts;
    bytes = (unsigned char *)malloc(size);
    if (!bytes) {
        free(full);
        return "内存不足，无法保存工程。";
    }
    index = 0;
    fields[index++] = (DWORD)p->preset;
    fields[index++] = (DWORD)p->mask;
    for (i = 0; i < 4; i++) fields[index++] = (DWORD)p->io[i];
    fields[index++] = (DWORD)p->ppi;
    fields[index++] = (DWORD)p->irq |
        (p->pic_eoi == ASM_EOI_MANUAL ? PROJECT_IRQ_MANUAL_EOI : 0u) |
        (lengths.parts ? PROJECT_HAS_PARTS : 0u);
    fields[index++] = (DWORD)p->wire.pit_irq;
    fields[index++] = (DWORD)p->wire.adc_irq;
    fields[index++] = (DWORD)p->wire.kk1_irq;
    fields[index++] = (DWORD)p->wire.kk2_irq;
    fields[index++] = (DWORD)p->wire.pit_clock;
    fields[index++] = (DWORD)p->section;
    for (i = 0; i < 3; i++) fields[index++] = lengths.code[i];
    memcpy(bytes, project_magic, sizeof(project_magic));
    put32(bytes + 8, version);
    put32(bytes + 12, size - HEADER_BYTES);
    for (index = 0; index < FIELD_COUNT; index++)
        put32(bytes + HEADER_BYTES + index * 4u, fields[index]);
    position = HEADER_BYTES + FIXED_BYTES;
    for (i = 0; i < 3; i++) {
        memcpy(bytes + position, p->code[i], lengths.code[i]);
        position += lengths.code[i];
    }
    if (p->task.active) write_task(bytes + position, &p->task, &lengths);
    else if (p->combo.active) {
        row_bytes = combo_row_width(version);
        write_combo(bytes + position, &p->combo, lengths.question, row_bytes);
        position += combo_rule_bytes((DWORD)p->combo.rows, row_bytes) + 4u + lengths.question;
        if (version == PROJECT_VERSION_COMBO_BASE) {
            write_combo_base(bytes + position, &p->combo_meta, lengths.base);
        } else if (version >= PROJECT_VERSION_COMBO_EXTENDED) {
            unsigned char *settings = write_combo_extension(bytes + position, p, &lengths);
            if (version == PROJECT_VERSION_COMBO_SETTINGS) write_combo_settings(settings, &p->combo);
        }
    }
    if (lengths.parts) write_parts_profile(bytes + size - lengths.parts, &p->parts, &lengths);
    put32(bytes + 16, crc32_bytes(bytes + HEADER_BYTES, size - HEADER_BYTES));
    handle = create_sibling(full, &temporary);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "无法创建临时工程文件，请检查目标文件夹和写入权限。";
        goto done;
    }
    if (!write_all(handle, bytes, size) || !FlushFileBuffers(handle)) {
        error = "工程文件写入失败，原文件保持原样。";
        goto done;
    }
    if (!CloseHandle(handle)) {
        handle = INVALID_HANDLE_VALUE;
        error = "无法完成工程文件写入，原文件保持原样。";
        goto done;
    }
    handle = INVALID_HANDLE_VALUE;
    if (!MoveFileExW(temporary, full, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "无法替换工程文件，请检查文件是否只读或正被其他程序占用。";
        goto done;
    }
    error = NULL;
done:
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    if (temporary) {
        if (error) DeleteFileW(temporary);
        free(temporary);
    }
    free(full);
    free(bytes);
    return error;
}

static int read_all(HANDLE handle, unsigned char *data, DWORD length) {
    DWORD position = 0, got;
    while (position < length) {
        if (!ReadFile(handle, data + position, length - position, &got, NULL) || !got)
            return 0;
        position += got;
    }
    return 1;
}

static int read_text(const unsigned char *bytes, DWORD length, char *target) {
    if (memchr(bytes, 0, length)) return 0;
    memcpy(target, bytes, length);
    target[length] = 0;
    return 1;
}

static const char *read_task(const unsigned char *bytes, DWORD size, TaskMeta *task) {
    DWORD offset, question_length, lengths[3], expected;
    int i;
    if (size < TASK_FIXED_BYTES || get32(bytes) != R_COUNT)
        return "题目规则字段缺失或版本不匹配。";
    for (i = 0, offset = 4; i < R_COUNT; i++, offset += 4)
        task->spec.v[i] = get_signed32(bytes + offset);
    task->variant = get_signed32(bytes + offset);
    offset += 4;
    question_length = get32(bytes + offset);
    offset += 4;
    if (question_length >= TASK_TEXT_CAP) return "题目原文长度超过容量。";
    expected = TASK_FIXED_BYTES + question_length;
    for (i = 0; i < 3; i++, offset += 4) {
        lengths[i] = get32(bytes + offset);
        if (lengths[i] >= EDIT_CAP) return "生成基线长度超过容量。";
        expected += lengths[i];
    }
    if (expected != size) return "题目和基线长度与文件内容不一致。";
    if (!read_text(bytes + offset, question_length, task->question))
        return "题目原文含嵌入的文本结束字符。";
    offset += question_length;
    for (i = 0; i < 3; i++) {
        if (!read_text(bytes + offset, lengths[i], task->base[i]))
            return "生成基线含嵌入的文本结束字符。";
        offset += lengths[i];
    }
    task->active = 1;
    return NULL;
}

static const char *read_combo_base(const unsigned char *bytes, DWORD size, ComboMeta *meta,
                                   DWORD *used) {
    DWORD lengths[3], offset = COMBO_BASE_LENGTH_BYTES;
    int i;
    if (size < offset) return "组合工程缺少生成基线长度字段。";
    for (i = 0; i < 3; i++) {
        lengths[i] = get32(bytes + i * 4);
        if (lengths[i] >= EDIT_CAP) return "组合工程的生成基线长度超过容量。";
        offset += lengths[i];
    }
    if (offset > size || (!used && offset != size))
        return "组合工程的生成基线长度与文件内容不一致。";
    offset = COMBO_BASE_LENGTH_BYTES;
    for (i = 0; i < 3; i++) {
        if (!read_text(bytes + offset, lengths[i], meta->base[i]))
            return "组合工程的生成基线含嵌入的文本结束字符。";
        offset += lengths[i];
    }
    meta->has_base = 1;
    if (used) *used = offset;
    return NULL;
}

static const char *read_combo_settings(const unsigned char *bytes, DWORD size, ComboSpec *combo) {
    DWORD timeout, count;
    if (size < COMBO_SETTINGS_BYTES) return "组合工程缺少 ADC 超时或 DAC 样点设置字段。";
    timeout = get32(bytes);
    count = get32(bytes + 4);
    if (timeout > COMBO_ADC_TIMEOUT_MAX_MS) return "组合工程中的 ADC 超时设置超出范围。";
    if (count > COMBO_DAC_TABLE_LIMIT) return "组合工程中的 DAC 样点数超过容量。";
    if (size != COMBO_SETTINGS_BYTES + count) return "组合工程的 DAC 样点长度与文件内容不一致。";
    combo->adc_timeout_ms = (int)timeout;
    combo->dac_sample_count = (unsigned)count;
    memcpy(combo->dac_samples, bytes + COMBO_SETTINGS_BYTES, count);
    return NULL;
}

static const char *read_combo_extension(const unsigned char *bytes, DWORD size,
                                        ComboSpec *combo, ComboMeta *meta, int has_settings) {
    const char *error;
    DWORD has_base, length, base_bytes, offset = COMBO_EXT_LENGTH_BYTES;
    int i;
    if (size < offset) return "组合工程缺少变量名或辅助计时设置。";
    for (i = 0; i < 2; i++) {
        combo->aux_first[i] = get_signed32(bytes + i * 8);
        combo->aux_last[i] = get_signed32(bytes + i * 8 + 4);
    }
    has_base = get32(bytes + 16);
    if (has_base > 1) return "组合工程中的生成基线标记无效。";
    for (i = 0; i < COMBO_VAR_LIMIT; i++) {
        length = get32(bytes + 20 + i * 4);
        if (length >= COMBO_VAR_NAME_CAP || length > size - offset)
            return "组合工程中的变量名长度无效。";
        if (!read_text(bytes + offset, length, combo->var_name[i]))
            return "组合工程中的变量名含嵌入的文本结束字符。";
        offset += length;
    }
    if (has_base) {
        error = read_combo_base(bytes + offset, size - offset, meta, has_settings ? &base_bytes : NULL);
        if (error || !has_settings) return error;
        offset += base_bytes;
    }
    if (has_settings) return read_combo_settings(bytes + offset, size - offset, combo);
    if (size != offset) return "组合工程的扩展长度与文件内容不一致。";
    return NULL;
}

static const char *read_combo(const unsigned char *bytes, DWORD size, DWORD version,
                              ComboSpec *combo, ComboMeta *meta) {
    const DWORD row_bytes = combo_row_width(version);
    ComboRule *row;
    DWORD rows, question_offset, question_length, base_offset;
    const char *error;
    int i;
    if (size < COMBO_FIXED_BYTES) return "组合工程缺少设置字段。";
    rows = get32(bytes);
    if (rows < 1u || rows > COMBO_LIMIT) return "组合工程中的规则行数无效。";
    if (version < PROJECT_VERSION_COMBO_SETTINGS && rows > COMBO_LEGACY_LIMIT)
        return "此工程格式最多支持 24 条规则。";
    question_offset = combo_rule_bytes(rows, row_bytes);
    if (size < question_offset + 4u) return "组合规则或题目原文长度字段缺失。";
    question_length = get32(bytes + question_offset);
    if (question_length >= COMBO_TEXT_CAP) return "组合题目原文长度超过容量。";
    base_offset = question_offset + 4u + question_length;
    if (size < base_offset || (version < PROJECT_VERSION_COMBO_BASE && size != base_offset))
        return "组合规则及题目原文长度与文件内容不一致。";
    if (!read_text(bytes + question_offset + 4u, question_length, combo->question))
        return "组合题目原文含嵌入的文本结束字符。";
    if (version == PROJECT_VERSION_COMBO_BASE) {
        error = read_combo_base(bytes + base_offset, size - base_offset, meta, NULL);
        if (error) return error;
    } else if (version >= PROJECT_VERSION_COMBO_EXTENDED) {
        error = read_combo_extension(bytes + base_offset, size - base_offset, combo, meta,
                                     version == PROJECT_VERSION_COMBO_SETTINGS);
        if (error) return error;
    }
    combo->rows = (int)rows;
    for (i = 0; i < 4; i++) {
        combo->io[i] = get_signed32(bytes + 4 + 4 * i);
        combo->route[i] = get_signed32(bytes + 20 + 4 * i);
    }
    combo->adc_mode = get_signed32(bytes + 36);
    combo->timer_first = get_signed32(bytes + 40);
    combo->timer_last = get_signed32(bytes + 44);
    combo->sram_offset = get_signed32(bytes + 48);
    combo->sram_words = get_signed32(bytes + 52);
    bytes += COMBO_FIXED_BYTES;
    for (i = 0; i < combo->rows; i++, bytes += row_bytes) {
        row = &combo->rule[i];
        row->event = get_signed32(bytes);
        row->event_arg = get_signed32(bytes + 4);
        row->condition = get_signed32(bytes + 8);
        row->condition_arg = get_signed32(bytes + 12);
        row->action = get_signed32(bytes + 16);
        row->arg = get_signed32(bytes + 20);
        row->extra = get_signed32(bytes + 24);
        if (row_bytes >= COMBO_ROW_BYTES) {
            row->logic = get_signed32(bytes + 28);
            row->condition2 = get_signed32(bytes + 32);
            row->condition_arg2 = get_signed32(bytes + 36);
        } else {
            row->logic = CL_SINGLE;
            row->condition2 = CC_ALWAYS;
            row->condition_arg2 = 0;
        }
        if (row_bytes == COMBO_EXT_ROW_BYTES) {
            row->condition3 = get_signed32(bytes + 40);
            row->condition_arg3 = get_signed32(bytes + 44);
        }
    }
    combo->active = 1;
    return NULL;
}

static int read_part_text(const unsigned char **position, const unsigned char *end,
                          char *text, DWORD capacity) {
    const unsigned char *row = *position;
    DWORD length;
    if ((DWORD)(end - row) < 4u) return 0;
    length = get32(row);
    row += 4u;
    if (length >= capacity || length > (DWORD)(end - row) || !read_text(row, length, text))
        return 0;
    *position = row + length;
    return 1;
}

static int read_part_actions(const unsigned char **position, const unsigned char *end,
                             PartAction *actions, int count) {
    const unsigned char *row = *position;
    int i;
    for (i = 0; i < count; i++) {
        if ((DWORD)(end - row) < PART_ACTION_BYTES) return 0;
        actions[i].kind = get_signed32(row);
        actions[i].value = get_signed32(row + 4u);
        row += 8u;
        if (!read_part_text(&row, end, actions[i].text, sizeof(actions[i].text))) return 0;
    }
    *position = row;
    return 1;
}

static int read_part_custom(const unsigned char **position, const unsigned char *end,
                            PartsProfile *profile) {
    const unsigned char *row = *position;
    int i;
    if ((DWORD)(end - row) < PART_CUSTOM_FIXED_BYTES) return 0;
    for (i = 0; i < 3; i++, row += 4u) profile->countdown_key[i] = get_signed32(row);
    for (i = 0; i < PART_KEY_COUNT; i++) {
        PartKeyRule *key = &profile->key[i];
        if ((DWORD)(end - row) < 16u) return 0;
        key->behavior = get_signed32(row);
        key->trigger = get_signed32(row + 4u);
        key->hold_ms = get_signed32(row + 8u);
        key->repeat_ms = get_signed32(row + 12u);
        row += 16u;
        if (!read_part_actions(&row, end, key->action, 2)) return 0;
    }
    for (i = 0; i < PART_RULE_COUNT; i++) {
        PartRule *rule = &profile->rule[i];
        if ((DWORD)(end - row) < 20u) return 0;
        rule->event = get_signed32(row);
        rule->argument = get_signed32(row + 4u);
        rule->repeat = get_signed32(row + 8u);
        rule->condition = get_signed32(row + 12u);
        rule->compare = get_signed32(row + 16u);
        row += 20u;
        if (!read_part_text(&row, end, rule->variable, sizeof(rule->variable)) ||
            !read_part_actions(&row, end, rule->action, 2)) return 0;
    }
    for (i = 0; i < PART_COUNT; i++) {
        PartHook *hook = &profile->hook[i];
        if ((DWORD)(end - row) < 8u) return 0;
        hook->event = get_signed32(row);
        hook->argument = get_signed32(row + 4u);
        row += 8u;
        if (!read_part_actions(&row, end, hook->slot, PART_HOOK_COUNT)) return 0;
    }
    *position = row;
    return 1;
}

static int read_part_input_actions(const unsigned char **position, const unsigned char *end,
                                   PartsProfile *profile) {
    int i, edge;
    if ((DWORD)(end - *position) < PART_INPUT_FIXED_BYTES) return 0;
    for (i = 0; i < PART_PULSE_COUNT; i++)
        if (!read_part_actions(position, end, profile->pulse_action[i], 2)) return 0;
    for (i = 0; i < PART_SWITCH_COUNT; i++)
        for (edge = 0; edge < 2; edge++)
            if (!read_part_actions(position, end, profile->switch_action[i][edge], 2)) return 0;
    return 1;
}

static const char *read_parts_profile(const unsigned char *bytes, DWORD size, PartsProfile *profile) {
    const unsigned char *row = bytes + PART_TRAILER_HEADER_BYTES;
    const unsigned char *end = bytes + size - PART_TRAILER_FOOTER_BYTES;
    DWORD part, schema = get32(bytes), rows = get32(bytes + 4);
    int field, text, active = 0;
    if ((schema < PART_SCHEMA_VERSION || schema > PART_SCHEMA_INPUT_ACTIONS) ||
        (rows != PART_LEGACY_ROWS && rows != PART_COUNT))
        return "工程中的部件配置版本不受支持。";
    for (part = 0; part < rows; part++) {
        DWORD mode, text_lengths[2];
        PartChoice *choice = &profile->item[part];
        if ((DWORD)(end - row) < PART_ROW_BYTES) return "工程中的部件配置不完整。";
        mode = get32(row);
        if (mode > PART_MODE_MAX) return "工程中的部件模式编号无效。";
        choice->mode = (int)mode;
        if (mode) active = 1;
        row += 4;
        for (field = 0; field < PART_FIELDS; field++, row += 4)
            choice->value[field] = get_signed32(row);
        for (text = 0; text < 2; text++, row += 4)
            text_lengths[text] = get32(row);
        for (text = 0; text < 2; text++) {
            DWORD length = text_lengths[text];
            if (length >= PART_TEXT_CAP || length > (DWORD)(end - row))
                return "工程中的部件文本长度无效。";
            if (!read_text(row, length, choice->text[text]))
                return "工程中的部件文本包含无效的字符串结束标记。";
            row += length;
        }
    }
    if (schema >= PART_SCHEMA_CUSTOM && !read_part_custom(&row, end, profile))
        return "工程中的自定义部件配置不完整或文本长度无效。";
    if (schema == PART_SCHEMA_INPUT_ACTIONS && !read_part_input_actions(&row, end, profile))
        return "工程中的单脉冲或拨码映射不完整，或动作文本长度无效。";
    if (row != end || (schema == PART_SCHEMA_VERSION && !active)) {
        return "工程中的部件配置与长度标记不一致。";
    }
    return NULL;
}

const char *project_load(const wchar_t *path, Project *p) {
    const char *error;
    wchar_t *full = NULL;
    unsigned char *bytes = NULL;
    Project *loaded = NULL;
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD size_high;
    DWORD fields[FIELD_COUNT], lengths[3];
    DWORD size, position, index, expected, version, irq_settings, part_size;
    ProjectLengths checked_lengths;
    int i;
    if (!p) return "工程数据目标为空。";
    error = absolute_path(path, &full);
    if (error) return error;
    handle = CreateFileW(full, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        error = "无法打开工程文件，请检查文件是否存在及读取权限。";
        goto done;
    }
    size_high = 0;
    size = GetFileSize(handle, &size_high);
    if (size_high || size < HEADER_BYTES + FIXED_BYTES || size > MAX_FILE_BYTES) {
        error = "工程文件长度无效或超过容量。";
        goto done;
    }
    bytes = (unsigned char *)malloc(size);
    loaded = (Project *)calloc(1, sizeof(Project));
    if (!bytes || !loaded) {
        error = "内存不足，无法读取工程。";
        goto done;
    }
    if (!read_all(handle, bytes, size)) {
        error = "工程文件未能完整读取。";
        goto done;
    }
    if (memcmp(bytes, project_magic, sizeof(project_magic)) != 0) {
        error = "所选文件不是微机拼装器工程文件。";
        goto done;
    }
    version = get32(bytes + 8);
    if (version != PROJECT_VERSION_SOURCE && version != PROJECT_VERSION_TASK &&
        version != PROJECT_VERSION_COMBO_SINGLE && version != PROJECT_VERSION_COMBO &&
        version != PROJECT_VERSION_COMBO_BASE && version != PROJECT_VERSION_COMBO_EXTENDED &&
        version != PROJECT_VERSION_COMBO_SETTINGS) {
        error = "工程文件版本不受支持，请使用匹配版本的拼装器。";
        goto done;
    }
    if (get32(bytes + 12) != size - HEADER_BYTES ||
        get32(bytes + 16) != crc32_bytes(bytes + HEADER_BYTES, size - HEADER_BYTES)) {
        error = "工程文件校验失败，文件可能不完整或已损坏。";
        goto done;
    }
    for (index = 0; index < FIELD_COUNT; index++)
        fields[index] = get32(bytes + HEADER_BYTES + index * 4u);
    for (i = 0; i < 14; i++) {
        if (i != 1 && i != 7 && fields[i] > INT_MAX) {
            error = "工程文件中的设置值超出范围。";
            goto done;
        }
    }
    index = 0;
    loaded->preset = (int)fields[index++];
    loaded->mask = (unsigned)fields[index++];
    for (i = 0; i < 4; i++) loaded->io[i] = (int)fields[index++];
    loaded->ppi = (int)fields[index++];
    irq_settings = fields[index++];
    if (irq_settings & ~(PROJECT_IRQ_LINE_MASK | PROJECT_IRQ_MANUAL_EOI | PROJECT_HAS_PARTS)) {
        error = "工程中的系统中断选择无效。";
        goto done;
    }
    loaded->irq = (unsigned)(irq_settings & PROJECT_IRQ_LINE_MASK);
    loaded->pic_eoi = (irq_settings & PROJECT_IRQ_MANUAL_EOI) ? ASM_EOI_MANUAL : ASM_EOI_AUTO;
    if (irq_settings & PROJECT_HAS_PARTS) {
        part_size = get32(bytes + size - PART_TRAILER_FOOTER_BYTES);
        if (part_size < PART_TRAILER_MIN_BYTES || part_size > PART_TRAILER_MAX_BYTES ||
            part_size > size - HEADER_BYTES - FIXED_BYTES) {
            error = "工程中的部件配置长度无效。";
            goto done;
        }
        size -= part_size;
        error = read_parts_profile(bytes + size, part_size, &loaded->parts);
        if (error) goto done;
    }
    loaded->wire.pit_irq = (int)fields[index++];
    loaded->wire.adc_irq = (int)fields[index++];
    loaded->wire.kk1_irq = (int)fields[index++];
    loaded->wire.kk2_irq = (int)fields[index++];
    loaded->wire.pit_clock = (int)fields[index++];
    loaded->section = (int)fields[index++];
    expected = HEADER_BYTES + FIXED_BYTES;
    for (i = 0; i < 3; i++) {
        lengths[i] = fields[index++];
        if (lengths[i] >= EDIT_CAP) {
            error = "工程代码长度超过编辑区容量。";
            goto done;
        }
        expected += lengths[i];
    }
    if (expected > size || (version == PROJECT_VERSION_SOURCE && expected != size)) {
        error = "工程代码长度与文件内容不一致。";
        goto done;
    }
    position = HEADER_BYTES + FIXED_BYTES;
    for (i = 0; i < 3; i++) {
        if (!read_text(bytes + position, lengths[i], loaded->code[i])) {
            error = "工程代码包含无效的文本结束字符。";
            goto done;
        }
        position += lengths[i];
    }
    if (version == PROJECT_VERSION_TASK) {
        error = read_task(bytes + position, size - position, &loaded->task);
        if (error) goto done;
    } else if (version != PROJECT_VERSION_SOURCE) {
        error = read_combo(bytes + position, size - position, version, &loaded->combo, &loaded->combo_meta);
        if (error) goto done;
    }
    error = validate_project(loaded, &checked_lengths);
    if (!error) memcpy(p, loaded, sizeof(Project));
done:
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    free(full);
    free(bytes);
    free(loaded);
    return error;
}
