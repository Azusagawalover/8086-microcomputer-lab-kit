#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "engine.h"
#include "assist.h"
#include "parameters.h"
#include "project.h"
#include "theme.h"
#include "workbench.h"
#include "questiongui.h"
#include "taskbuild.h"
#include "taskmodel.h"
#include "combogui.h"
#include "combomodel.h"
#include "parts.h"
#include "lab_presets.h"
#include "peer_presets.h"

/* These Win7 APIs are not declared by the small compiler's lean headers. */
typedef struct SaveDialog {
    DWORD size;
    HWND owner;
    HINSTANCE instance;
    LPCWSTR filter;
    LPWSTR custom_filter;
    DWORD max_custom_filter, filter_index;
    LPWSTR file;
    DWORD max_file;
    LPWSTR file_title;
    DWORD max_file_title;
    LPCWSTR initial_dir, title;
    DWORD flags;
    WORD file_offset, extension;
    LPCWSTR default_ext;
    LPARAM custom_data;
    LPVOID hook;
    LPCWSTR template_name;
    LPVOID reserved;
    DWORD reserved_flags, flags_ex;
} SaveDialog;
extern BOOL WINAPI GetSaveFileNameW(SaveDialog *);
extern BOOL WINAPI GetOpenFileNameW(SaveDialog *);
extern HINSTANCE WINAPI ShellExecuteW(HWND, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, INT);
extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#define CP_UTF8 65001
#define CP_GBK 936
#ifndef WC_NO_BEST_FIT_CHARS
#define WC_NO_BEST_FIT_CHARS 0x00000400
#endif

#define SECTION_LIMIT PROJECT_EDITOR_CAP
#define SOURCE_LIMIT (3 * EDIT_CAP + 40000 + 4 * PART_ZONE_CAP + 2 * PART_TEXT_CAP + ASM_TEACHING_ALLOWANCE)
#define WIRING_LIMIT (16000 + PART_WIRE_CAP)
#define PRESET_CUSTOM 13
#define ID_PRESET 100
#define ID_SECTION 101
#define ID_EDIT 102
#define ID_PREVIEW 103
#define ID_GENERATE 104
#define ID_SAVE 105
#define ID_COPY 106
#define ID_WIRING 107
#define ID_MODE 108
#define ID_IRQ6 109
#define ID_IRQ7 110
#define ID_STATUS 111
#define ID_PARAMS 112
#define ID_PROJECT_SAVE 113
#define ID_PROJECT_OPEN 114
#define ID_THEME 115
#define ID_WORKBENCH 116
#define ID_QUESTION 117
#define ID_COMBO 118
#define ID_PIC_EOI 119
#define ID_MODULE 120
#define ID_IO 140
#define ID_PARTS 149
#define ID_WIRE_CLOCK 200
#define ID_WIRE_TEXT 205
#define ID_AMOUNT 210
#define ID_PAUSE 211
#define ID_OPTION_STATUS 212

static HINSTANCE instance;
static HFONT font, mono, heading, group_font;
static HWND window, title, subtitle, preset_label, preset, desc, mods_label, wiring_label;
static HWND mods[M_COUNT], io_labels[4], io[4], mode_label, mode, irq_label, irq6, irq7;
static HWND eoi_label, eoi_mode;
static HWND section_label, section, editor, preview_label, preview, generate, save, copy, wiring, status;
static HWND params, project_save_button, project_open_button, theme_button, workbench_button;
static HWND question_button, combo_button, parts_button;
static int preset_index, section_index, loading, dark_mode;
static int peer_edited;
static WCHAR *peer_edits[PEER_PRESET_COUNT ? PEER_PRESET_COUNT : 1];
static WCHAR section_text[3][SECTION_LIMIT];
static WCHAR preview_text[SOURCE_LIMIT * 2];
static char section_code[3][EDIT_CAP], source[SOURCE_LIMIT];
static char windows_source[SOURCE_LIMIT * 2];
static char encoded_source[SOURCE_LIMIT * 2];
static char wiring_text[WIRING_LIMIT], windows_wiring[WIRING_LIMIT * 2 + 3];
static WCHAR wiring_preview[WIRING_LIMIT * 2];
static WCHAR app_dir[MAX_PATH];
static WCHAR appearance_path[MAX_PATH];
static WireConfig routes;
static PartsProfile active_parts;
static unsigned parts_auto_mask;
static Project project_io;
static TaskMeta active_task;
static ComboSpec active_combo;
static ComboMeta active_combo_meta;
static char acceptance_text[24000], windows_acceptance[48003];

static const char *module_text[M_COUNT] = {
    "8255 并行口", "8254 定时器", "8259 中断", "六位数码管", "矩阵键盘",
    "ADC 采样", "ADC 查询 PA7", "DAC 输出", "SRAM 读写"
};
static const int io_modules[] = { M_PPI, M_PIT, M_ADC, M_DAC };
static const int mode_values[] = { 0x80, 0x81, 0x89, 0x90 };
static const char *mode_names[] = {"80H  三口输出", "81H  PC 低四位输入", "89H  PC 输入", "90H  PA 输入"};

static void utf8(const char *text, WCHAR *wide, int cap) {
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, cap)) wide[0] = 0;
}

static void message(HWND control, const char *text) {
    WCHAR wide[2048];
    utf8(text, wide, 2048);
    SetWindowTextW(control, wide);
}

static void show_status(const char *text, int error) {
    theme_role(status, error ? THEME_ROLE_ERROR : THEME_ROLE_ACCENT);
    message(status, text);
}

static void group_label(HWND label) {
    theme_role(label, THEME_ROLE_HEADING);
    SendMessageW(label, WM_SETFONT, (WPARAM)group_font, TRUE);
}

static void place(HWND h, int x, int y, int w, int ht) {
    MoveWindow(h, x, y, w > 0 ? w : 1, ht > 0 ? ht : 1, TRUE);
}

static HWND child(HWND parent, LPCWSTR class_name, const char *text, DWORD style, DWORD ex, int id) {
    WCHAR wide[512];
    HWND h;
    utf8(text, wide, 512);
    h = CreateWindowExW(ex, class_name, wide, WS_CHILD | WS_VISIBLE | style,
                        0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, instance, NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);
    theme_control(h);
    return h;
}

static int add_choice(HWND h, const char *name) {
    WCHAR wide[320];
    utf8(name, wide, 320);
    return (int)SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)wide);
}

static void add_preset(int value, const char *title, int new_group)
{
    int row = add_choice(preset, title);
    theme_combo_order_item(preset, row, value, new_group);
}

static void fill_start_presets(void)
{
    static const char *const lab_prefix[] = {
        "LAB01", "LAB02", "LAB03", "LAB04", "LAB05", "LAB06", "LAB07",
        "LAB8_", "LAB9_", "LAB10"
    };
    static const unsigned char teaching_group[PRESET_CUSTOM] = {
        0, 2, 5, 7, 8, 9, 9, 3, 3, 3, 4, 1, 3
    };
    unsigned char seen[LAB_PRESET_COUNT ? LAB_PRESET_COUNT : 1] = {0};
    unsigned group;
    int i, first;
    const LabPreset *lab;
    const PeerPreset *peer;
    const char *category = "";

    add_preset(PRESET_CUSTOM, "自定义部件组合", 0);
    for (group = 0; group < sizeof(lab_prefix) / sizeof(lab_prefix[0]); ++group) {
        first = 1;
        for (i = LAB_PRESET_FIRST; i < LAB_PRESET_LIMIT; ++i) {
            lab = lab_preset_at(i);
            if (strncmp(lab->id, lab_prefix[group], strlen(lab_prefix[group]))) continue;
            add_preset(i, lab->title, first);
            seen[i - LAB_PRESET_FIRST] = 1;
            first = 0;
        }
        for (i = 0; i < PRESET_CUSTOM; ++i) {
            if (teaching_group[i] != group) continue;
            add_preset(i, asm_presets[i].title, first);
            first = 0;
        }
    }
    first = 1;
    for (i = LAB_PRESET_FIRST; i < LAB_PRESET_LIMIT; ++i) {
        if (seen[i - LAB_PRESET_FIRST]) continue;
        add_preset(i, lab_preset_at(i)->title, first);
        first = 0;
    }
    for (i = PEER_PRESET_FIRST; i < PEER_PRESET_LIMIT; ++i) {
        peer = peer_preset_at(i);
        add_preset(i, peer->title, i == PEER_PRESET_FIRST || strcmp(category, peer->category) != 0);
        category = peer->category;
    }
}

static int choice(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }
static void choose(HWND h, int index) { SendMessageW(h, CB_SETCURSEL, index, 0); }
static int checked(HWND h) { return SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED; }
static void check(HWND h, int on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); }

static unsigned mask_selected(void) {
    unsigned mask = 0;
    int i;
    for (i = 0; i < M_COUNT; i++) if (checked(mods[i])) mask |= 1u << i;
    return mask & ~parts_auto_mask;
}

static int rules_active(void) { return active_task.active || active_combo.active; }

static int use_parts(void)
{
    return !rules_active() && (parts_active(&active_parts) ||
        (preset_index == PRESET_CUSTOM && parts_manual_dac_active(&active_parts, "CUSTOM", mask_selected())));
}

static void parts_button_label(void) {
    char label[48];
    int i, count = 0;
    for (i = 0; i < PART_COUNT; ++i) if (active_parts.item[i].mode) ++count;
    if (use_parts() && parts_extensions_active(&active_parts))
        strcpy(label, "部件模式… (自定义)");
    else if (use_parts() && count) sprintf(label, "部件模式… (%d)", count);
    else strcpy(label, "部件模式…");
    message(parts_button, label);
    EnableWindow(parts_button, !rules_active() && !peer_preset_at(preset_index));
}

static void show_mask(unsigned mask) {
    int i, editable = !rules_active() && !peer_preset_at(preset_index);
    mask |= parts_auto_mask;
    for (i = 0; i < M_COUNT; i++) {
        check(mods[i], !!(mask & (1u << i)));
        ShowWindow(mods[i], i == M_ADC_POLL && use_parts() &&
                   active_parts.item[PART_ADC].mode ? SW_HIDE : SW_SHOW);
        EnableWindow(mods[i], editable && !(parts_auto_mask & (1u << i)));
    }
    for (i = 0; i < 4; i++) EnableWindow(io[i], editable && !!(mask & (1u << io_modules[i])));
    EnableWindow(mode, editable && !!(mask & (1u << M_PPI)));
    EnableWindow(irq6, editable && !!(mask & (1u << M_PIC)));
    EnableWindow(irq7, editable && !!(mask & (1u << M_PIC)));
    EnableWindow(eoi_mode, !peer_preset_at(preset_index) && !!(mask & (1u << M_PIC)));
}

static size_t crlf(const char *src, char *dst, size_t cap) {
    size_t n = 0;
    while (*src && n + 2 < cap) {
        if (*src == '\n' && (n == 0 || dst[n-1] != '\r')) dst[n++] = '\r';
        dst[n++] = *src++;
    }
    dst[n] = 0;
    return n;
}

static void set_section(int index, const char *text) {
    crlf(text, windows_source, sizeof(windows_source));
    utf8(windows_source, section_text[index], SECTION_LIMIT);
}

static void mark_changed(void) {
    if (!loading) {
        SetWindowTextW(preview, L"");
        show_status("设置已修改。可生成预览、保存 ASM，或保存配置。", 0);
    }
}

static const char *selected_preset_id(int pos) {
    const LabPreset *lab = lab_preset_at(pos);
    const PeerPreset *peer = peer_preset_at(pos);
    if (peer) return peer->id;
    if (lab) return lab->id;
    return pos >= 0 && pos < PRESET_CUSTOM ? asm_presets[pos].id : "CUSTOM";
}

static void read_config(AsmConfig *cfg) {
    int i, index;
    GetWindowTextW(editor, section_text[section_index], SECTION_LIMIT);
    for (i = 0; i < 3; i++) {
        WideCharToMultiByte(CP_UTF8, 0, section_text[i], -1,
                            section_code[i], EDIT_CAP, NULL, NULL);
    }
    cfg->mask = asm_expand(mask_selected());
    for (i = 0; i < 4; i++) cfg->io[i] = choice(io[i]);
    index = choice(mode);
    cfg->ppi = index >= 0 && index < 4 ? mode_values[index] : 0x89;
    cfg->irq = (checked(irq6) ? 1u : 0u) | (checked(irq7) ? 2u : 0u);
    cfg->pic_eoi = choice(eoi_mode) == ASM_EOI_MANUAL ? ASM_EOI_MANUAL : ASM_EOI_AUTO;
    cfg->name = selected_preset_id(preset_index);
    cfg->main = section_code[0];
    cfg->data = section_code[1];
    cfg->init = section_code[2];
}

static int make_source(void) {
    AsmConfig cfg;
    const PeerPreset *peer = peer_preset_at(preset_index);
    const char *error = NULL;
    BOOL replaced = FALSE;
    read_config(&cfg);
    if (peer) {
        if (!cfg.main[0]) error = "代码区为空。请补全 ASM 后再生成预览。";
        else if (strlen(cfg.main) >= sizeof(source) || strlen(peer->wiring) >= sizeof(wiring_text))
            error = "源码或接线单超过预览容量。";
        else {
            strcpy(source, cfg.main);
            strcpy(wiring_text, peer->wiring);
        }
    } else if (use_parts()) {
        AsmConfig effective;
        WireConfig effective_routes;
        error = parts_resolve(&active_parts, &cfg, &routes, &effective, &effective_routes);
        if (!error) {
            parts_auto_mask = effective.mask & ~cfg.mask;
            if (effective.io[1] != cfg.io[1])
                SendMessageW(io[1], CB_SETCURSEL, effective.io[1], 0);
            show_mask(cfg.mask);
            error = parts_build(&active_parts, &cfg, &routes, source, sizeof(source),
                                wiring_text, sizeof(wiring_text));
        }
    } else {
        if (parts_auto_mask) {
            parts_auto_mask = 0;
            show_mask(cfg.mask);
        }
        error = asm_build(&cfg, source, sizeof(source));
        if (!error) error = check_calls(&cfg);
        if (!error) error = wire_build(&cfg, &routes, wiring_text, sizeof(wiring_text));
    }
    if (error) {
        SetWindowTextW(preview, L"");
        show_status(error, 1);
        return 0;
    }
    if (!peer) asm_annotate(source, sizeof(source));
    crlf(source, windows_source, sizeof(windows_source));
    memcpy(windows_wiring, "\xEF\xBB\xBF", 3);
    crlf(wiring_text, windows_wiring + 3, sizeof(windows_wiring) - 3);
    utf8(windows_source, preview_text, SOURCE_LIMIT * 2);
    SetWindowTextW(preview, preview_text);
    if (!WideCharToMultiByte(CP_GBK, WC_NO_BEST_FIT_CHARS, preview_text, -1, encoded_source,
                            sizeof(encoded_source), NULL, &replaced) || replaced) {
        show_status("注释含 GBK 无法保存的字符。请移除特殊符号后重新生成。", 1);
        return 0;
    }
    show_status(rules_active() ? "预览已生成。保存时导出 ASM、接线单和上箱验收步骤。" :
                "预览已生成。保存时同时导出 ASM 和接线单。", 0);
    return 1;
}

static int has_params(int pos) {
    return pos == PARAMS_PIT_PRESET || pos == PARAMS_DOWN_PRESET || pos == PARAMS_UP_PRESET;
}

static void place_wiring_button(int compact) {
    int peer = peer_preset_at(preset_index) != NULL;
    place(wiring, peer ? 18 : 267, peer ? (compact ? 198 : 231) : (compact ? 432 : 523),
          peer ? 126 : 81, 29);
}

static void set_code_layout(int peer) {
    RECT bounds;
    int i, show = peer ? SW_HIDE : SW_SHOW;
    SendMessageW(section, CB_RESETCONTENT, 0, 0);
    if (peer) add_choice(section, "完整 ASM");
    else {
        add_choice(section, "MAIN 主循环");
        add_choice(section, "USER DATA 变量");
        add_choice(section, "USER INIT 初始化");
    }
    for (i = 0; i < M_COUNT; i++) ShowWindow(mods[i], show);
    if (!peer && use_parts() && active_parts.item[PART_ADC].mode)
        ShowWindow(mods[M_ADC_POLL], SW_HIDE);
    for (i = 0; i < 4; i++) {
        ShowWindow(io_labels[i], show);
        ShowWindow(io[i], show);
    }
    ShowWindow(parts_button, show);
    ShowWindow(wiring_label, show);
    ShowWindow(mode_label, show);
    ShowWindow(mode, show);
    ShowWindow(irq_label, show);
    ShowWindow(irq6, show);
    ShowWindow(irq7, show);
    ShowWindow(eoi_label, show);
    ShowWindow(eoi_mode, show);
    message(mods_label, peer ? "按题目接线" : "使用的部件");
    GetClientRect(window, &bounds);
    place_wiring_button(bounds.bottom < 610);
}

static void set_preset_display(int pos) {
    const char *description;
    const LabPreset *lab = lab_preset_at(pos);
    const PeerPreset *peer = peer_preset_at(pos);
    theme_combo_order_select(preset, pos);
    EnableWindow(params, !rules_active() && has_params(pos));
    if (peer) description = peer->description;
    else if (active_combo.active) description = "跨实验组合工程。通过“做题工作台”编辑事件规则、片选和中断。";
    else if (active_task.active) description = "按题生成的工程。用“按题生成”修改规则、片选和中断，代码区可手动编辑。";
    else if (pos == PARAMS_DOWN_PRESET) description = "从设定值倒数，到零后保留显示。可在快捷参数中修改时长和暂停键。";
    else if (pos == PARAMS_UP_PRESET) description = "从零开始计时，到设定值后保留显示。可在快捷参数中修改终点和暂停键。";
    else if (lab) description = lab->description;
    else description = pos < PRESET_CUSTOM ? asm_presets[pos].description :
                       "勾选部件或打开部件模式，再检查代码与接线。";
    message(desc, description);
    parts_button_label();
    set_code_layout(peer != NULL);
    choose(section, peer ? 0 : section_index);
}

static void set_hardware(unsigned mask, const int *ports, int control, unsigned irq, int pic_eoi) {
    int i;
    show_mask(asm_expand(mask));
    for (i = 0; i < 4; i++) {
        choose(io[i], ports[i]);
        if (mode_values[i] == control) choose(mode, i);
    }
    check(irq6, !!(irq & 1u));
    check(irq7, !!(irq & 2u));
    choose(eoi_mode, pic_eoi == ASM_EOI_MANUAL ? ASM_EOI_MANUAL : ASM_EOI_AUTO);
}

static void show_section(int pos) {
    section_index = pos;
    choose(section, pos);
    SetWindowTextW(editor, section_text[pos]);
}

static int remember_peer_edit(void) {
    WCHAR *text;
    int chars, slot;
    if (!peer_edited || !peer_preset_at(preset_index)) return 1;
    chars = GetWindowTextLengthW(editor) + 1;
    text = (WCHAR *)malloc((size_t)chars * sizeof(*text));
    if (!text) {
        show_status("内存不足。可先保存当前题库例程再切换。", 1);
        return 0;
    }
    GetWindowTextW(editor, text, chars);
    slot = preset_index - PEER_PRESET_FIRST;
    free(peer_edits[slot]);
    peer_edits[slot] = text;
    peer_edited = 0;
    return 1;
}

static void load_preset(int pos) {
    AsmConfig def = {0u, {0,1,2,3}, 0x89, 0u, "CUSTOM", "", "", "", ASM_EOI_AUTO};
    const AsmConfig *cfg;
    const LabPreset *lab;
    const PeerPreset *peer;
    const WCHAR *saved;
    if (!remember_peer_edit()) {
        theme_combo_order_select(preset, preset_index);
        return;
    }
    if (pos < 0 || pos >= PEER_PRESET_LIMIT) pos = PRESET_CUSTOM;
    lab = lab_preset_at(pos);
    peer = peer_preset_at(pos);
    preset_index = pos;
    memset(&active_task, 0, sizeof(active_task));
    memset(&active_combo, 0, sizeof(active_combo));
    memset(&active_combo_meta, 0, sizeof(active_combo_meta));
    parts_defaults(&active_parts);
    parts_auto_mask = 0;
    cfg = pos < PRESET_CUSTOM ? &asm_presets[pos].cfg : &def;
    memset(&routes, 0, sizeof(routes));
    if (lab) lab_preset_apply(lab, &def, &routes, &active_parts);
    loading = 1;
    set_hardware(cfg->mask, cfg->io, cfg->ppi, cfg->irq, cfg->pic_eoi);
    if (pos == 1 || pos == 10) routes.kk1_irq = 7;
    if (has_params(pos)) routes.pit_irq = 6;
    if (pos == 9 || pos == 12) routes.adc_irq = 6;
    set_section(0, peer ? peer->source : cfg->main);
    if (peer) {
        saved = peer_edits[pos - PEER_PRESET_FIRST];
        if (saved) lstrcpynW(section_text[0], saved, SECTION_LIMIT);
    }
    set_section(1, cfg->data);
    set_section(2, cfg->init);
    set_preset_display(pos);
    show_section(0);
    loading = 0;
    make_source();
}

static void open_parts(void) {
    AsmConfig cfg;
    if (rules_active() || peer_preset_at(preset_index)) return;
    read_config(&cfg);
    if (!parts_dialog(window, cfg.mask | parts_auto_mask, &active_parts)) return;

    parts_auto_mask = 0;
    show_mask(cfg.mask);
    set_preset_display(preset_index);
    if (make_source()) show_status("部件模式已应用。预览与接线单已更新。", 0);
}

static void join_path(WCHAR *out, const WCHAR *suffix) {
    lstrcpynW(out, app_dir, MAX_PATH);
    lstrcpynW(out + lstrlenW(out), suffix, MAX_PATH - lstrlenW(out));
}

static void theme_button_label(void) {
    message(theme_button, dark_mode ? "切换亮色" : "切换深色");
}

static void toggle_theme(void) {
    dark_mode = !dark_mode;
    theme_set(dark_mode);
    theme_button_label();
    RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    if (!appearance_path[0] ||
        !WritePrivateProfileStringW(L"Appearance", L"Dark", dark_mode ? L"1" : L"0", appearance_path))
        show_status("已切换配色。当前目录无法写入，重开时使用原配色。", 1);
}

static void output_folder(WCHAR *folder) {
    DWORD attr;
    join_path(folder, L"\\ASM_KIT");
    attr = GetFileAttributesW(folder);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        join_path(folder, L"\\ASM_KIT\\OUT");
        CreateDirectoryW(folder, NULL);
    } else lstrcpyW(folder, app_dir);
}

static int choose_file(HWND owner, WCHAR *path, const WCHAR *filter, const WCHAR *ext,
                       const WCHAR *caption, int open) {
    SaveDialog dlg;
    WCHAR folder[MAX_PATH];
    output_folder(folder);
    memset(&dlg, 0, sizeof(dlg));
    dlg.size = sizeof(dlg);
    dlg.owner = owner;
    dlg.filter = filter;
    dlg.filter_index = 1;
    dlg.file = path;
    dlg.max_file = MAX_PATH;
    dlg.initial_dir = folder;
    dlg.default_ext = ext;
    dlg.title = caption;
    /* OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR, plus FILEMUSTEXIST or OVERWRITEPROMPT. */
    dlg.flags = 0x00000800L | 0x00000008L | (open ? 0x00001000L : 0x00000002L);
    return open ? GetOpenFileNameW(&dlg) : GetSaveFileNameW(&dlg);
}

static void default_name(WCHAR *path, const WCHAR *ext) {
    utf8(selected_preset_id(preset_index), path, MAX_PATH);
    lstrcatW(path, ext);
}

static int write_text(const WCHAR *path, const char *text) {
    HANDLE file;
    DWORD written, length = (DWORD)strlen(text);
    int ok;
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(file, text, length, &written, NULL) && written == length;
    return CloseHandle(file) && ok;
}

static void capture_project(Project *p);

static int main_line(void) {
    const char *line = strstr(source, "\nMAIN:\n"), *p;
    int i = 1;
    if (!line) return 1;
    for (p = source; p <= line; p++) if (*p == '\n') i++;
    return i;
}

static void save_source(void) {
    static const WCHAR filter[] = L"Assembly (*.ASM)\0*.ASM\0All files (*.*)\0*.*\0";
    static const WCHAR suffix[] = L"_WIRING.TXT";
    WCHAR path[MAX_PATH], wiring_path[MAX_PATH], test_path[MAX_PATH], npp[MAX_PATH], args[MAX_PATH + 32];
    WCHAR *ext, *base;
    int wiring_saved, test_saved = 1, has_editor;
    const char *error;
    INT_PTR opened;
    if (!make_source()) return;
    if (rules_active()) {
        capture_project(&project_io);
        error = active_combo.active ?
            combo_accept(&active_combo, &project_io, acceptance_text, sizeof(acceptance_text)) :
            task_accept(&active_task.spec, &project_io, acceptance_text, sizeof(acceptance_text));
        if (error) { show_status(error, 1); return; }
        memcpy(windows_acceptance, "\xEF\xBB\xBF", 3);
        crlf(acceptance_text, windows_acceptance + 3, sizeof(windows_acceptance)-3);
    }
    default_name(path, L".ASM");
    if (!choose_file(window, path, filter, L"ASM", NULL, 0)) return;
    lstrcpyW(wiring_path, path);
    base = wcsrchr(wiring_path, L'\\');
    base = base ? base + 1 : wiring_path;
    ext = wcsrchr(base, L'.');
    if (ext && ext != base) *ext = 0;
    if (lstrlenW(wiring_path) + lstrlenW(suffix) >= MAX_PATH) {
        show_status("路径过长，无法生成同名接线单。请选择更短的路径。", 1);
        return;
    }
    lstrcpyW(test_path, wiring_path);
    lstrcatW(test_path, L"_TEST.TXT");
    lstrcatW(wiring_path, suffix);
    if (GetFileAttributesW(wiring_path) != INVALID_FILE_ATTRIBUTES) {
        WCHAR prompt[MAX_PATH + 80], caption[40];
        utf8("同目录已有接线单。是否覆盖？\n\n", prompt, 80);
        lstrcatW(prompt, wiring_path);
        utf8("确认覆盖接线单", caption, 40);
        if (MessageBoxW(window, prompt, caption, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    }
    if (rules_active() && GetFileAttributesW(test_path) != INVALID_FILE_ATTRIBUTES) {
        WCHAR body[100], caption[36];
        utf8("同目录已有验收步骤，是否覆盖？", body, 100);
        utf8("确认覆盖验收步骤", caption, 36);
        if (MessageBoxW(window, body, caption, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    }
    if (!write_text(path, encoded_source)) {
        show_status("ASM 保存失败。请检查磁盘空间和目录写入权限。", 1);
        return;
    }
    wiring_saved = write_text(wiring_path, windows_wiring);
    if (rules_active()) test_saved = write_text(test_path, windows_acceptance);
    join_path(npp, L"\\notepad++.exe");
    has_editor = GetFileAttributesW(npp) != INVALID_FILE_ATTRIBUTES;
    if (!has_editor) lstrcpyW(npp, L"notepad.exe");
    lstrcpyW(args, L"\"");
    lstrcatW(args, path);
    lstrcatW(args, L"\"");
    if (rules_active() && has_editor) {
        char number[22];
        WCHAR option[22];
        sprintf(number, " -n%d", main_line());
        utf8(number, option, 22);
        lstrcatW(args, option);
    }
    opened = (INT_PTR)ShellExecuteW(window, L"open", npp, args, app_dir, SW_SHOWNORMAL);
    if (!wiring_saved) show_status("ASM 已保存，接线单写入失败。请检查目录权限后重试。", 1);
    else if (!test_saved) show_status("ASM 和接线单已保存，验收步骤写入失败。", 1);
    else if (rules_active()) show_status("ASM、接线单和验收步骤已保存到同一目录。", 0);
    else show_status(opened > 32 ? "ASM 和接线单已保存到同一目录，ASM 已交给编辑器。" :
                 "ASM 和接线单已保存到同一目录。请手动用编辑器打开 ASM。", 0);
}

static void capture_project(Project *p) {
    AsmConfig cfg;
    int i;
    read_config(&cfg);
    p->preset = preset_index;
    p->section = section_index;
    p->mask = cfg.mask;
    memcpy(p->io, cfg.io, sizeof(cfg.io));
    p->ppi = cfg.ppi;
    p->irq = cfg.irq;
    p->pic_eoi = cfg.pic_eoi;
    p->wire = routes;
    p->task = active_task;
    p->combo = active_combo;
    p->combo_meta = active_combo_meta;
    p->parts = active_parts;
    for (i = 0; i < 3; i++) strcpy(p->code[i], section_code[i]);
}

static void display_project(const Project *p, const char *notice) {
    int i;
    if (!remember_peer_edit()) return;
    loading = 1;
    preset_index = p->preset;
    routes = p->wire;
    active_task = p->task;
    active_combo = p->combo;
    active_combo_meta = p->combo_meta;
    active_parts = p->parts;
    parts_auto_mask = 0;
    set_hardware(p->mask, p->io, p->ppi, p->irq, p->pic_eoi);
    set_preset_display(preset_index);
    for (i = 0; i < 3; i++) utf8(p->code[i], section_text[i], SECTION_LIMIT);
    show_section(p->section);
    peer_edited = peer_preset_at(preset_index) != NULL;
    loading = 0;
    if (make_source()) show_status(notice, 0);
}

static void manage_project(int open) {
    static const WCHAR filter[] = L"MicroASM (*.MASMSET)\0*.MASMSET\0All files (*.*)\0*.*\0";
    WCHAR path[MAX_PATH], caption[40];
    const char *error;
    utf8(open ? "打开拼装配置" : "保存拼装配置", caption, 40);
    path[0] = 0;
    if (!open) default_name(path, L".MASMSET");
    if (!choose_file(window, path, filter, L"MASMSET", caption, open)) return;
    if (!open) {
        capture_project(&project_io);
        error = project_save(path, &project_io);
        show_status(error ? error : "配置已保存。以后可通过“打开配置”继续编辑。", error != NULL);
        return;
    }
    error = project_load(path, &project_io);
    if (error) {
        show_status(error, 1);
        return;
    }
    display_project(&project_io, "配置已打开，代码、参数和接线设置已恢复。");
}

static void open_workbench(void) {
    int result;
    capture_project(&project_io);
    result = workbench_open(window, font, mono, choose_file, &project_io);
    if (result == -1) display_project(&project_io, "实验工具的草稿已应用。");
    else if (result > 0) load_preset(result - 1);
}

static void capture_builder_project(void) {
    capture_project(&project_io);
    if (peer_preset_at(project_io.preset)) {
        /* A complete standalone program cannot be merged as a generated MAIN. */
        project_io.preset = PRESET_CUSTOM;
        project_io.code[0][0] = 0;
    }
}

static void open_question(void) {
    WCHAR assembler[MAX_PATH];
    capture_builder_project();
    join_path(assembler, L"\\TOOLS\\UASM\\uasm32.exe");
    if (question_open(window, font, mono, choose_file, assembler, &project_io))
        display_project(&project_io, "已应用题目草稿。请保存配置记住题面和规则。");
}

static void open_combo(void) {
    WCHAR assembler[MAX_PATH];
    capture_builder_project();
    join_path(assembler, L"\\TOOLS\\UASM\\uasm32.exe");
    if (combo_gui_open(window, font, mono, choose_file, assembler, &project_io))
        display_project(&project_io, project_io.combo.active
            ? "组合草稿已应用。可保存配置或导出完整 ASM。"
            : "实验配置已打开，可继续修改参数和代码。");
}

static void copy_source(void) {
    HGLOBAL mem;
    LPVOID buffer;
    SIZE_T bytes;
    if (!make_source()) return;
    bytes = (lstrlenW(preview_text) + 1) * sizeof(WCHAR);
    mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) return;
    buffer = GlobalLock(mem);
    if (!buffer) { GlobalFree(mem); return; }
    memcpy(buffer, preview_text, bytes);
    GlobalUnlock(mem);
    if (!OpenClipboard(window)) {
        GlobalFree(mem);
        show_status("剪贴板正被占用，请重试，或直接保存 ASM。", 1);
        return;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT, mem)) show_status("完整 ASM 已复制。", 0);
    else GlobalFree(mem);
    CloseClipboard();
}

static void open_module_table(HWND owner) {
    WCHAR path[MAX_PATH];
    join_path(path, L"\\ASM_KIT\\WIRING_CN.TXT");
    if ((INT_PTR)ShellExecuteW(owner, L"open", path, NULL, app_dir, SW_SHOWNORMAL) <= 32) {
        WCHAR notice[100];
        utf8("从完整便携包运行后，可查看 ASM_KIT 中的接线与模块表。", notice, 100);
        MessageBoxW(owner, notice, NULL, MB_OK | MB_ICONINFORMATION);
    }
}

typedef struct {
    int wiring, applied;
    AsmConfig cfg;
    HWND route[5], display, ok, amount, pause_key, feedback;
    unsigned seconds, interval;
    int pause;
} Options;

static Options options;
static const WCHAR options_class[] = L"MicroASMOptions";

static HWND option_child(HWND h, LPCWSTR class_name, const char *label, DWORD style, DWORD ex,
                         int id, int x, int y, int width, int height) {
    HWND ctrl = child(h, class_name, label, style, ex, id);
    place(ctrl, x, y, width, height);
    return ctrl;
}

static int irq_choice(int irq) { return irq == 6 ? 1 : irq == 7 ? 2 : 0; }
static int assigned_irq(HWND combo) { int n = choice(combo); return n > 0 ? n + 5 : 0; }

static WireConfig option_routes(void) {
    WireConfig set;
    set.pit_clock = choice(options.route[0]);
    set.pit_irq = assigned_irq(options.route[1]);
    set.adc_irq = assigned_irq(options.route[2]);
    set.kk1_irq = assigned_irq(options.route[3]);
    set.kk2_irq = assigned_irq(options.route[4]);
    return set;
}

static void preview_wiring(void) {
    WireConfig set = option_routes();
    const char *error = use_parts()
        ? parts_build(&active_parts, &options.cfg, &set, source, sizeof(source),
                      wiring_text, sizeof(wiring_text))
        : wire_build(&options.cfg, &set, wiring_text, sizeof(wiring_text));
    crlf(error ? error : wiring_text, windows_wiring, sizeof(windows_wiring));
    utf8(windows_wiring, wiring_preview, WIRING_LIMIT * 2);
    theme_role(options.display, error ? THEME_ROLE_ERROR : THEME_ROLE_DEFAULT);
    SetWindowTextW(options.display, wiring_preview);
    EnableWindow(options.ok, error == NULL);
}

static void wire_controls(HWND h) {
    const DWORD combo = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL;
    const char *names[] = {"8254 CLK0", "8254 OUT0", "ADC EOC", "KK1+", "KK2+"};
    int picks[] = { routes.pit_clock, irq_choice(routes.pit_irq), irq_choice(routes.adc_irq),
                    irq_choice(routes.kk1_irq), irq_choice(routes.kk2_irq) };
    unsigned mask = options.cfg.mask | parts_auto_mask;
    int pit = !!(mask & (1u << M_PIT)), pic = !!(mask & (1u << M_PIC));
    RECT bounds;
    int i, y, width, height;
    GetClientRect(h, &bounds);
    width = bounds.right;
    height = bounds.bottom;
    option_child(h, L"STATIC", rules_active() ? "生成工程的 IRQ 和片选请在规则设置中修改，代码与接线会同步更新。" :
                 use_parts() ? "部件模式以右侧接线单为准，其他路由可在此设置。" :
                 "中断接线须与代码中的 MIR6/MIR7 处理逻辑一致。", 0, 0, 0,
                 14, 12, width - 28, 24);
    for (i = 0; i < 5; i++) {
        y = 51 + 39 * i;
        option_child(h, L"STATIC", names[i], 0, 0, 0, 14, y + 3, 106, 22);
        options.route[i] = option_child(h, L"COMBOBOX", "", combo, 0, ID_WIRE_CLOCK + i, 112, y, 159, 160);
        if (i == 0) {
            add_choice(options.route[i], "18.432 kHz");
            add_choice(options.route[i], "KK1+ 单脉冲");
            add_choice(options.route[i], "KK2+ 单脉冲");
        } else {
            add_choice(options.route[i], "未指定");
            add_choice(options.route[i], "系统 MIR6");
            add_choice(options.route[i], "系统 MIR7");
        }
        choose(options.route[i], picks[i]);
    }
    EnableWindow(options.route[0], pit);
    EnableWindow(options.route[1], pit && pic);
    EnableWindow(options.route[2], pic && !!(mask & (1u << M_ADC)));
    EnableWindow(options.route[3], pic);
    EnableWindow(options.route[4], pic);
    if (rules_active()) for (i = 0; i < 5; i++) EnableWindow(options.route[i], FALSE);
    option_child(h, L"BUTTON", "查看模块接线表", WS_TABSTOP, 0, 206, 14, height - 43, 142, 29);
    options.display = option_child(h, L"EDIT", "", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                                   WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_WIRE_TEXT,
                                   286, 51, width - 300, height - 108);
    SendMessageW(options.display, EM_LIMITTEXT, WIRING_LIMIT * 2 - 1, 0);
    options.ok = option_child(h, L"BUTTON", "应用接线", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, IDOK,
                              width - 206, height - 43, 90, 29);
    theme_role(options.ok, THEME_ROLE_PRIMARY);
    option_child(h, L"BUTTON", "取消", WS_TABSTOP, 0, IDCANCEL, width - 104, height - 43, 90, 29);
    preview_wiring();
}

static void peer_wire_controls(HWND h, const PeerPreset *peer) {
    RECT bounds;
    GetClientRect(h, &bounds);
    option_child(h, L"STATIC", "原题接线与测试。编辑了片选、时钟或中断时，请按新源码核对。", 0, 0, 0,
                 14, 12, bounds.right - 28, 24);
    options.display = option_child(h, L"EDIT", "", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                                  WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, ID_WIRE_TEXT,
                                  14, 46, bounds.right - 28, bounds.bottom - 102);
    SendMessageW(options.display, EM_LIMITTEXT, WIRING_LIMIT * 2 - 1, 0);
    crlf(peer->wiring, windows_wiring, sizeof(windows_wiring));
    utf8(windows_wiring, wiring_preview, WIRING_LIMIT * 2);
    SetWindowTextW(options.display, wiring_preview);
    options.ok = option_child(h, L"BUTTON", "关闭", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, IDCANCEL,
                              bounds.right - 104, bounds.bottom - 43, 90, 29);
    theme_role(options.ok, THEME_ROLE_PRIMARY);
}

static void parameter_controls(HWND h) {
    char value[32], key[2];
    int i, led = preset_index == PARAMS_PIT_PRESET;
    option_child(h, L"STATIC", led ? "按 18.432 kHz 时钟计算 8254 的重装值。" :
                 "A 开始、C 清屏时，可为暂停另选按键。", 0, 0, 0, 16, 14, 380, 24);
    option_child(h, L"STATIC", led ? "LED 间隔（毫秒）" :
                 preset_index == PARAMS_DOWN_PRESET ? "倒计时起始值" : "正计时终点", 0, 0, 0, 16, 52, 146, 25);
    if (led) sprintf(value, "%u", options.interval);
    else sprintf(value, "%02u:%02u", options.seconds / 60, options.seconds % 60);
    options.amount = option_child(h, L"EDIT", value, ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                                  ID_AMOUNT, 166, 48, 104, 26);
    SendMessageW(options.amount, EM_LIMITTEXT, 15, 0);
    option_child(h, L"STATIC", led ? "1～3555" : "MM:SS 或秒数", 0, 0, 0, 280, 52, 116, 24);
    if (!led) {
        option_child(h, L"STATIC", "暂停／继续键", 0, 0, 0, 16, 88, 146, 25);
        options.pause_key = option_child(h, L"COMBOBOX", "", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED |
                                         CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL,
                                         0, ID_PAUSE, 166, 84, 104, 180);
        key[1] = 0;
        for (i = 0; i < 16; i++) {
            key[0] = "0123456789ABCDEF"[i];
            add_choice(options.pause_key, key);
        }
        choose(options.pause_key, options.pause);
    }
    options.feedback = option_child(h, L"STATIC", "", SS_LEFT, 0, ID_OPTION_STATUS, 16, 122, 380, 54);
    theme_role(options.feedback, THEME_ROLE_ERROR);
    options.ok = option_child(h, L"BUTTON", "应用", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, IDOK, 202, 183, 90, 29);
    theme_role(options.ok, THEME_ROLE_PRIMARY);
    option_child(h, L"BUTTON", "取消", WS_TABSTOP, 0, IDCANCEL, 304, 183, 90, 29);
}

static int read_amount(unsigned *value) {
    WCHAR text[16], *p;
    unsigned first = 0, second = 0;
    GetWindowTextW(options.amount, text, 16);
    p = text;
    while (*p >= L'0' && *p <= L'9' && first <= PARAMS_MAX_SECONDS) first = 10 * first + (*p++ - L'0');
    if (p == text || first > PARAMS_MAX_SECONDS) return 0;
    if (!*p) {
        *value = first;
        return 1;
    }
    if (preset_index == PARAMS_PIT_PRESET || *p++ != L':' || first > 99 || lstrlenW(p) != 2) return 0;
    if (p[0] < L'0' || p[0] > L'5' || p[1] < L'0' || p[1] > L'9') return 0;
    second = 10 * (p[0] - L'0') + (p[1] - L'0');
    *value = first * 60 + second;
    return 1;
}

static int accept_options(void) {
    const char *error;
    unsigned value;
    int i, chars;
    if (options.wiring) {
        if (peer_preset_at(preset_index)) return 0;
        if (!IsWindowEnabled(options.ok)) return 0;
        routes = option_routes();
        return 1;
    }
    if (!read_amount(&value)) {
        message(options.feedback, preset_index == PARAMS_PIT_PRESET ? "请输入 1～3555 的整数毫秒。" :
                "请输入 00:01～99:59，或 1～5999 的整数秒。");
        return 0;
    }
    error = params_apply(preset_index, value, options.pause_key ? choice(options.pause_key) : -1,
                         value, section_code[1], section_code[2], section_code[0], EDIT_CAP);
    if (error) {
        message(options.feedback, error);
        return 0;
    }
    for (i = 0; i < 3; i++) {
        chars = MultiByteToWideChar(CP_UTF8, 0, section_code[i], -1, NULL, 0);
        if (chars <= 0 || chars > SECTION_LIMIT) {
            read_config(&options.cfg);
            message(options.feedback, "改写后代码超过编辑区容量，请先缩短代码。");
            return 0;
        }
    }
    return 1;
}

static LRESULT CALLBACK options_event(HWND h, UINT which, WPARAM w, LPARAM l) {
    int id = LOWORD(w);
    LRESULT themed;
    if (theme_handle(h, which, w, l, &themed)) return themed;
    switch (which) {
    case WM_CREATE:
        if (options.wiring) {
            const PeerPreset *peer = peer_preset_at(preset_index);
            if (peer) peer_wire_controls(h, peer);
            else wire_controls(h);
        } else parameter_controls(h);
        return 0;
    case WM_COMMAND:
        if (id == IDOK && accept_options()) {
            options.applied = 1;
            DestroyWindow(h);
        } else if (id == IDCANCEL) DestroyWindow(h);
        else if (id == 206) open_module_table(h);
        else if (!peer_preset_at(preset_index) &&
                 id >= ID_WIRE_CLOCK && id < ID_WIRE_TEXT && HIWORD(w) == CBN_SELCHANGE) preview_wiring();
        return 0;
    }
    return DefWindowProcW(h, which, w, l);
}

static void open_options(int show_wire) {
    HWND h;
    MSG msg;
    RECT bounds, work;
    WCHAR caption[40];
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP;
    int i, x, y, width, height, ret = 1;
    const char *error;
    memset(&options, 0, sizeof(options));
    options.wiring = show_wire;
    read_config(&options.cfg);
    if (!show_wire) {
        error = params_read(preset_index, section_code[1], section_code[2], section_code[0],
                            &options.seconds, &options.pause, &options.interval);
        if (error) { show_status(error, 1); return; }
    }
    SetRect(&bounds, 0, 0, show_wire ? 746 : 410, show_wire ? 444 : 229);
    AdjustWindowRectEx(&bounds, style, FALSE, WS_EX_DLGMODALFRAME);
    width = bounds.right - bounds.left;
    height = bounds.bottom - bounds.top;
    GetWindowRect(window, &bounds);
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
        SetRect(&work, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    x = bounds.left + (bounds.right - bounds.left - width) / 2;
    y = bounds.top + (bounds.bottom - bounds.top - height) / 2;
    if (x > work.right - width) x = work.right - width;
    if (y > work.bottom - height) y = work.bottom - height;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    utf8(show_wire ? (peer_preset_at(preset_index) ? "题库例程接线单" : "接线设置与清单") : "快捷参数",
         caption, 40);
    h = CreateWindowExW(WS_EX_DLGMODALFRAME, options_class, caption, style, x, y, width, height,
                        window, NULL, instance, NULL);
    if (!h) return;
    EnableWindow(window, FALSE);
    ShowWindow(h, SW_SHOW);
    if (options.amount) {
        SetFocus(options.amount);
        SendMessageW(options.amount, EM_SETSEL, 0, -1);
    }
    while (IsWindow(h) && (ret = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    EnableWindow(window, TRUE);
    SetActiveWindow(window);
    if (ret == 0) PostQuitMessage((int)msg.wParam);
    if (!options.applied) return;
    if (!show_wire) {
        loading = 1;
        for (i = 0; i < 3; i++) utf8(section_code[i], section_text[i], SECTION_LIMIT);
        show_section(section_index);
        loading = 0;
    }
    make_source();
}

static void arrange(int width, int height) {
    int left = 330, right = left + 44, rw = width - right - 18;
    int compact = height < 610;
    int eoi_y = compact ? 462 : 554;
    int status_x = height - 41 < eoi_y + 26 ? right : 18;
    int i, view_y, edit_h = (height - 200) / 3;
    if (edit_h > 210) edit_h = 210;
    place(title,18,9,width-581,34);
    place(subtitle,18,44,width-145,21);
    place(combo_button,width-117,43,99,27);
    place(preset_label,18,compact?65:75,left,20);
    place(preset,18,compact?84:97,left,400);
    place(desc,18,compact?110:128,left,compact?56:65);
    place(mods_label,18,compact?166:198,190,20);
    place(parts_button,222,compact?166:195,126,compact?21:24);
    for (i = 0; i < M_COUNT; i++) place(mods[i],18+(i%2)*169,
            (compact?188:220)+(i/2)*(compact?20:24),164,21);
    place(wiring_label,18,compact?290:347,left,21);
    for (i = 0; i < 4; i++) {
        int y = (compact?311:373)+i*(compact?25:30);
        place(io_labels[i],18,y,104,22);
        place(io[i],122,y,226,212);
    }
    place(mode_label,18,compact?411:493,104,22);
    place(mode,122,compact?411:493,226,212);
    place(irq_label,18,compact?436:527,88,22);
    place(irq6,106,compact?436:527,79,22);
    place(irq7,185,compact?436:527,79,22);
    place_wiring_button(compact);
    place(eoi_label,18,eoi_y,104,22);
    place(eoi_mode,122,eoi_y,226,104);
    place(question_button,width-545,11,98,32);
    place(workbench_button,width-439,11,98,32);
    place(project_open_button,width-333,11,98,32);
    place(project_save_button,width-227,11,102,32);
    place(theme_button,width-117,11,99,32);
    place(section_label,right,77,77,23);
    place(section,right+79,73,165,180);
    place(params,width-114,71,96,32);
    place(editor,right,110,rw,edit_h);
    view_y = 110 + edit_h + 13;
    place(preview_label,right,view_y,rw,22);
    place(preview,right,view_y+25,rw,height-view_y-103);
    place(generate,right,height-76,100,32);
    place(copy,right+106,height-76,99,32);
    place(save,right+211,height-76,138,32);
    place(status,status_x,height-41,width-status_x-18,39);
}

static void widgets(HWND h) {
    const DWORD combo = CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP | WS_VSCROLL;
    const DWORD codebox = ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
                          WS_HSCROLL | WS_VSCROLL | WS_TABSTOP | ES_WANTRETURN;
    int i, n;
    static const char *ports[] = {"8255 片选", "8254 片选", "ADC 片选", "DAC 片选"};
    static const char *ports_io[] = {"IOY0 / 0600H","IOY1 / 0640H","IOY2 / 0680H","IOY3 / 06C0H"};
    title=child(h,L"STATIC","微机汇编拼装器",0,0,0);
    theme_role(title,THEME_ROLE_HEADING);
    SendMessageW(title,WM_SETFONT,(WPARAM)heading,TRUE);
    subtitle=child(h,L"STATIC","选例程和部件，核对接线，再生成 ASM。",0,0,0);
    theme_role(subtitle,THEME_ROLE_MUTED);
    combo_button=child(h,L"BUTTON","做题工作台",WS_TABSTOP,0,ID_COMBO);
    theme_role(combo_button,THEME_ROLE_PRIMARY);
    question_button=child(h,L"BUTTON","按题生成",WS_TABSTOP,0,ID_QUESTION);
    theme_role(question_button,THEME_ROLE_PRIMARY);
    workbench_button=child(h,L"BUTTON","实验工具",WS_TABSTOP,0,ID_WORKBENCH);
    theme_role(workbench_button,THEME_ROLE_PRIMARY);
    project_open_button=child(h,L"BUTTON","打开配置",WS_TABSTOP,0,ID_PROJECT_OPEN);
    project_save_button=child(h,L"BUTTON","保存配置",WS_TABSTOP,0,ID_PROJECT_SAVE);
    theme_button=child(h,L"BUTTON","",WS_TABSTOP,0,ID_THEME);
    theme_button_label();
    preset_label=child(h,L"STATIC","起始例程",0,0,0);
    group_label(preset_label);
    preset=child(h,L"COMBOBOX","",combo,0,ID_PRESET);
    SendMessageW(preset,CB_SETDROPPEDWIDTH,500,0);
    fill_start_presets();
    desc=child(h,L"STATIC","",SS_LEFT,0,0);
    theme_role(desc,THEME_ROLE_MUTED);
    mods_label=child(h,L"STATIC","使用的部件",0,0,0);
    group_label(mods_label);
    parts_button=child(h,L"BUTTON","部件模式…",WS_TABSTOP,0,ID_PARTS);
    for(i=0;i<M_COUNT;i++) mods[i]=child(h,L"BUTTON",module_text[i],BS_AUTOCHECKBOX|WS_TABSTOP,0,ID_MODULE+i);
    wiring_label=child(h,L"STATIC","片选、端口方向与中断",0,0,0);
    group_label(wiring_label);
    for(i=0;i<4;i++){
        io_labels[i]=child(h,L"STATIC",ports[i],0,0,0);
        io[i]=child(h,L"COMBOBOX","",combo,0,ID_IO+i);
        for(n=0;n<4;n++) add_choice(io[i],ports_io[n]);
    }
    mode_label=child(h,L"STATIC","8255 控制字",0,0,0);
    mode=child(h,L"COMBOBOX","",combo,0,ID_MODE);
    for(i=0;i<4;i++) add_choice(mode,mode_names[i]);
    irq_label=child(h,L"STATIC","系统中断",0,0,0);
    irq6=child(h,L"BUTTON","MIR6",BS_AUTOCHECKBOX|WS_TABSTOP,0,ID_IRQ6);
    irq7=child(h,L"BUTTON","MIR7",BS_AUTOCHECKBOX|WS_TABSTOP,0,ID_IRQ7);
    wiring=child(h,L"BUTTON","接线单",WS_TABSTOP,0,ID_WIRING);
    eoi_label=child(h,L"STATIC","8259 EOI",0,0,0);
    eoi_mode=child(h,L"COMBOBOX","",combo,0,ID_PIC_EOI);
    add_choice(eoi_mode,"自动 EOI / 03H");
    add_choice(eoi_mode,"手动 EOI / 01H");
    section_label=child(h,L"STATIC","代码区",0,0,0);
    group_label(section_label);
    section=child(h,L"COMBOBOX","",combo,0,ID_SECTION);
    params=child(h,L"BUTTON","快捷参数",WS_TABSTOP,0,ID_PARAMS);
    editor=child(h,L"EDIT","",codebox,WS_EX_CLIENTEDGE,ID_EDIT);
    SendMessageW(editor,WM_SETFONT,(WPARAM)mono,TRUE);
    SendMessageW(editor,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(9,9));
    SendMessageW(editor,EM_LIMITTEXT,SECTION_LIMIT-1,0);
    preview_label=child(h,L"STATIC","完整 ASM 源码预览",0,0,0);
    group_label(preview_label);
    preview=child(h,L"EDIT","",(codebox & ~(ES_AUTOHSCROLL | WS_HSCROLL)) | ES_READONLY,
                  WS_EX_CLIENTEDGE,ID_PREVIEW);
    SendMessageW(preview,WM_SETFONT,(WPARAM)mono,TRUE);
    SendMessageW(preview,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(9,9));
    SendMessageW(preview,EM_LIMITTEXT,SOURCE_LIMIT*2-1,0);
    generate=child(h,L"BUTTON","生成预览",WS_TABSTOP,0,ID_GENERATE);
    copy=child(h,L"BUTTON","复制 ASM",WS_TABSTOP,0,ID_COPY);
    save=child(h,L"BUTTON","保存并打开",WS_TABSTOP|BS_DEFPUSHBUTTON,0,ID_SAVE);
    theme_role(save,THEME_ROLE_PRIMARY);
    status=child(h,L"STATIC","",SS_LEFT,0,ID_STATUS);
    load_preset(0);
}

static LRESULT CALLBACK event(HWND h, UINT which, WPARAM w, LPARAM l) {
    int id, notify, i, next;
    unsigned bits;
    LRESULT themed;
    if (theme_handle(h, which, w, l, &themed)) return themed;
    switch(which) {
    case WM_CREATE: window=h; widgets(h); return 0;
    case WM_SIZE: arrange(LOWORD(l),HIWORD(l)); return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x=770;
        ((MINMAXINFO *)l)->ptMinTrackSize.y=548;
        return 0;
    case WM_COMMAND:
        id=LOWORD(w); notify=HIWORD(w);
        if (id == ID_PRESET && notify == CBN_SELCHANGE) load_preset(theme_combo_order_value(preset));
        else if (id == ID_SECTION && notify == CBN_SELCHANGE) {
            next=choice(section);
            if (next >= 0 && next < 3) {
                loading=1;
                GetWindowTextW(editor,section_text[section_index],SECTION_LIMIT);
                show_section(next);
                loading=0;
            }
        } else if (!peer_preset_at(preset_index) &&
                   id >= ID_MODULE && id < ID_MODULE+M_COUNT && notify == BN_CLICKED) {
            bits=mask_selected();
            if (!(bits & (1u << (id-ID_MODULE)))) {
                for(i=0;i<M_COUNT;i++) if (asm_expand(1u << i) & (1u << (id-ID_MODULE))) bits &= ~(1u<<i);
            }
            if (!use_parts()) parts_auto_mask = 0;
            show_mask(asm_expand(bits));
            if (use_parts()) bits = asm_expand(bits) | parts_auto_mask;
            if (!(bits & (1u << M_PIT))) routes.pit_irq = 0;
            if (!(bits & (1u << M_ADC))) routes.adc_irq = 0;
            if (!(bits & (1u << M_PIC))) routes.pit_irq = routes.adc_irq = routes.kk1_irq = routes.kk2_irq = 0;
            mark_changed();
        } else if (id == ID_PARTS) open_parts();
        else if (id == ID_GENERATE) make_source();
        else if (id == ID_SAVE) save_source();
        else if (id == ID_COPY) copy_source();
        else if (id == ID_WIRING) open_options(1);
        else if (id == ID_PARAMS && has_params(preset_index)) open_options(0);
        else if (id == ID_PROJECT_SAVE) manage_project(0);
        else if (id == ID_PROJECT_OPEN) manage_project(1);
        else if (id == ID_THEME) toggle_theme();
        else if (id == ID_WORKBENCH) open_workbench();
        else if (id == ID_QUESTION) open_question();
        else if (id == ID_COMBO) open_combo();
        else if (id == ID_PIC_EOI && notify == CBN_SELCHANGE && !loading) make_source();
        else if (id == ID_EDIT && notify == EN_CHANGE) {
            if (!loading && peer_preset_at(preset_index)) peer_edited = 1;
            mark_changed();
        } else if (
                 (id == ID_MODE && notify == CBN_SELCHANGE) ||
                 (id >= ID_IO && id < ID_IO+4 && notify == CBN_SELCHANGE) ||
                 ((id == ID_IRQ6 || id == ID_IRQ7) && notify == BN_CLICKED)) mark_changed();
        return 0;
    case WM_DESTROY:
        for (i = 0; i < PEER_PRESET_COUNT; i++) free(peer_edits[i]);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h,which,w,l);
}

int WINAPI WinMain(HINSTANCE self, HINSTANCE previous, LPSTR command_line, int show) {
    WNDCLASSEXW cls;
    MSG msg;
    RECT area;
    int width, height;
    WCHAR text[80], *last;
    (void)previous;
    (void)command_line;
    instance=self;
    GetModuleFileNameW(NULL,app_dir,MAX_PATH);
    app_dir[MAX_PATH-1]=0;
    last=wcsrchr(app_dir,L'\\');
    if(last) *last=0;
    if (lstrlenW(app_dir) + lstrlenW(L"\\ASM_GUI.INI") < MAX_PATH)
        join_path(appearance_path, L"\\ASM_GUI.INI");
    dark_mode = !appearance_path[0] || GetPrivateProfileIntW(L"Appearance", L"Dark", 1, appearance_path) != 0;
    if (!theme_init(dark_mode)) return 1;
    font=CreateFontW(-17,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei");
    mono=CreateFontW(-18,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Consolas");
    heading=CreateFontW(-24,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei");
    group_font=CreateFontW(-17,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei");
    memset(&cls,0,sizeof(cls));
    cls.cbSize=sizeof(cls); cls.lpfnWndProc=event; cls.hInstance=self;
    cls.hCursor=LoadCursorW(NULL,MAKEINTRESOURCEW(32512));
    cls.lpszClassName=L"MicroASMNativeBuilder";
    if (!RegisterClassExW(&cls)) return 1;
    cls.lpfnWndProc=options_event;
    cls.lpszClassName=options_class;
    if (!RegisterClassExW(&cls)) return 1;
    if (!workbench_register(self)) return 1;
    if (!question_register(self)) return 1;
    if (!combo_gui_register(self)) return 1;
    if (!SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0)) {
        area.left=area.top=0;
        area.right=GetSystemMetrics(SM_CXSCREEN);
        area.bottom=GetSystemMetrics(SM_CYSCREEN);
    }
    width=area.right-area.left-24; if (width>1150) width=1150;
    height=area.bottom-area.top-18; if (height>780) height=780;
    utf8("微机汇编拼装器",text,80);
    window=CreateWindowExW(0,L"MicroASMNativeBuilder",text,WS_OVERLAPPEDWINDOW,
                           CW_USEDEFAULT,CW_USEDEFAULT,width,height,NULL,NULL,self,NULL);
    if (!window) return 1;
    ShowWindow(window,show);
    UpdateWindow(window);
    while(GetMessageW(&msg,NULL,0,0)>0) {
        if(!IsDialogMessageW(window,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    DeleteObject(font); DeleteObject(mono); DeleteObject(heading); DeleteObject(group_font);
    theme_free();
    return (int)msg.wParam;
}
