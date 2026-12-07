#define WIN32_LEAN_AND_MEAN
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "offlineasm.h"

extern INT WINAPI MultiByteToWideChar(UINT, DWORD, LPCSTR, INT, LPWSTR, INT);
extern INT WINAPI WideCharToMultiByte(UINT, DWORD, LPCWSTR, INT, LPSTR, INT, LPCSTR, LPBOOL);
#define CP_UTF8 65001
#define CP_GBK 936
#define MB_STRICT 0x00000008L
#define WC_EXACT 0x00000400L
#define INPUT_LIMIT (1024u * 1024u)
#define OUTPUT_LIMIT (64u * 1024u)
#define TIME_LIMIT 15000u

static const WCHAR input_name[] = L"\\MICROASM.ASM";
static const WCHAR image_name[] = L"\\MICROASM.EXE";
static const WCHAR errors_name[] = L"\\MICROASM.ERR";
static const WCHAR options[] = L" -0 -q -Zm -Zne -W4 -WX -X -mz -FoMICROASM.EXE -FwMICROASM.ERR MICROASM.ASM";

static void path_join(WCHAR *path, const WCHAR *directory, const WCHAR *suffix) {
    lstrcpyW(path, directory);
    lstrcatW(path, suffix);
}

static int make_temp_directory(WCHAR *path) {
    WCHAR root[MAX_PATH], wide[48];
    char suffix[48];
    DWORD length = GetTempPathW(MAX_PATH, root);
    unsigned attempt;
    if (!length || length >= MAX_PATH) return 0;
    for (attempt = 0; attempt < 32; attempt++) {
        sprintf(suffix, "MicroASM-%08lX-%08lX-%u",
                (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount(), attempt);
        if (length + strlen(suffix) + sizeof(input_name) / sizeof(WCHAR) >= MAX_PATH)
            return 0;
        MultiByteToWideChar(CP_UTF8, 0, suffix, -1, wide, 48);
        path_join(path, root, wide);
        if (CreateDirectoryW(path, NULL)) return 1;
        if (GetLastError() != ERROR_ALREADY_EXISTS) return 0;
    }
    return 0;
}

static void clean_temporary(const WCHAR *directory) {
    WCHAR path[MAX_PATH];
    path_join(path, directory, input_name);
    DeleteFileW(path);
    path_join(path, directory, image_name);
    DeleteFileW(path);
    path_join(path, directory, errors_name);
    DeleteFileW(path);
    RemoveDirectoryW(directory);
}

static const char *save_input(const char *source, const WCHAR *directory) {
    size_t n, i, at = 0;
    char *normalized = NULL, *encoded = NULL;
    WCHAR *wide = NULL, path[MAX_PATH];
    int characters, bytes;
    const char *error = "汇编源码无法转换成 GBK。请检查手写注释或字符编码。";
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD written;
    BOOL replaced = FALSE;
    if (!source || !(n = strlen(source))) return "汇编源码为空。";
    if (n >= 3 && memcmp(source, "\xEF\xBB\xBF", 3) == 0) { source += 3; n -= 3; }
    if (!n) return "汇编源码为空。";
    if (n > INPUT_LIMIT) return "汇编源码超过 1 MB。";
    normalized = (char *)malloc(n * 2 + 3);
    if (!normalized) return "分配汇编预检空间失败。";
    for (i = 0; i < n; i++) {
        if (source[i] == '\n' || source[i] == '\r') {
            normalized[at++] = '\r';
            normalized[at++] = '\n';
            if (source[i] == '\r' && i + 1 < n && source[i + 1] == '\n') i++;
        } else normalized[at++] = source[i];
    }
    if (!at || normalized[at - 1] != '\n') {
        normalized[at++] = '\r';
        normalized[at++] = '\n';
    }
    normalized[at] = 0;
    characters = MultiByteToWideChar(CP_UTF8, MB_STRICT, normalized, -1, NULL, 0);
    if (!characters) goto done;
    wide = (WCHAR *)malloc((size_t)characters * sizeof(WCHAR));
    if (!wide) { error = "分配汇编预检空间失败。"; goto done; }
    if (!MultiByteToWideChar(CP_UTF8, MB_STRICT, normalized, -1, wide, characters)) goto done;
    bytes = WideCharToMultiByte(CP_GBK, WC_EXACT, wide, -1, NULL, 0, NULL, &replaced);
    if (bytes < 2 || replaced) goto done;
    encoded = (char *)malloc((size_t)bytes);
    if (!encoded) { error = "分配汇编预检空间失败。"; goto done; }
    if (!WideCharToMultiByte(CP_GBK, WC_EXACT, wide, -1, encoded, bytes, NULL, &replaced) || replaced) goto done;
    path_join(path, directory, input_name);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE || !WriteFile(file, encoded, (DWORD)bytes - 1, &written, NULL) ||
        written != (DWORD)bytes - 1) {
        error = "无法写入汇编预检的临时 ASM 文件。";
        goto done;
    }
    error = NULL;
done:
    if (file != INVALID_HANDLE_VALUE) {
        if (!CloseHandle(file) && !error) error = "无法关闭汇编预检的临时 ASM 文件。";
    }
    free(encoded);
    free(wide);
    free(normalized);
    return error;
}

static int mz_exists(const WCHAR *directory) {
    WCHAR path[MAX_PATH];
    char magic[2];
    DWORD n;
    HANDLE file;
    int ok;
    path_join(path, directory, image_name);
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    ok = ReadFile(file, magic, 2, &n, NULL) && n == 2 && magic[0] == 'M' && magic[1] == 'Z';
    CloseHandle(file);
    return ok;
}

static size_t retain_output(char *out, size_t used, const char *block, DWORD n, int *truncated) {
    DWORD i;
    for (i = 0; i < n; i++) {
        if (block[i] == '\r') continue;
        if (used == OUTPUT_LIMIT) { *truncated = 1; break; }
        out[used++] = block[i] ? block[i] : ' ';
    }
    return used;
}

static const char *write_report(char *report, size_t cap, DWORD exit_code, const char *output, int truncated) {
    char heading[160], *utf8 = NULL;
    WCHAR *wide = NULL;
    int count, size;
    UINT code_page = CP_UTF8;
    DWORD flags = MB_STRICT;
    size_t length, remaining;
    const char *clipped = "\n[诊断输出已截断]\n";
    if (exit_code) sprintf(heading, "汇编未通过（退出码 %lu）。\n\n", (unsigned long)exit_code);
    else strcpy(heading, "8086 汇编通过，已生成 DOS MZ。\n\n");
    length = strlen(heading);
    if (length + 1 > cap) return "汇编报告的显示空间不足。";
    memcpy(report, heading, length + 1);
    if (!*output && !truncated) return NULL;
    count = MultiByteToWideChar(code_page, flags, output, -1, NULL, 0);
    if (!count) {
        code_page = CP_GBK;
        flags = 0;
        count = MultiByteToWideChar(code_page, flags, output, -1, NULL, 0);
    }
    if (!count) return "汇编结束，诊断文本的编码无法解读。";
    wide = (WCHAR *)malloc((size_t)count * sizeof(WCHAR));
    if (!wide) return "分配汇编报告空间失败。";
    if (!MultiByteToWideChar(code_page, flags, output, -1, wide, count)) {
        free(wide);
        return "汇编结束，诊断文本的编码无法解读。";
    }
    size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (size > 0) utf8 = (char *)malloc((size_t)size);
    if (!utf8 || !WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, size, NULL, NULL)) {
        free(utf8);
        free(wide);
        return "汇编诊断无法转换成 UTF-8。";
    }
    free(wide);
    remaining = cap - length - 1;
    if ((size_t)size - 1 > remaining || truncated) {
        size_t take = (size_t)size - 1;
        size_t foot = strlen(clipped);
        if (remaining > foot) {
            if (take > remaining - foot) take = remaining - foot;
            while (take && ((unsigned char)utf8[take] & 0xC0u) == 0x80u) take--;
            memcpy(report + length, utf8, take);
            memcpy(report + length + take, clipped, foot + 1);
        }
    } else memcpy(report + length, utf8, (size_t)size);
    free(utf8);
    return NULL;
}

const char *offline_assemble(const wchar_t *assembler, const char *utf8_asm, char *report, size_t cap) {
    WCHAR path[MAX_PATH], directory[MAX_PATH], command[MAX_PATH + 110];
    HANDLE reader = NULL, writer = NULL, input = INVALID_HANDLE_VALUE;
    PROCESS_INFORMATION process;
    STARTUPINFOW startup;
    SECURITY_ATTRIBUTES security;
    DWORD length, attr, available, received, start, status, exit_code = 0;
    char block[4096], *output = NULL;
    size_t used = 0;
    int truncated = 0, created = 0, complete = 0;
    const char *error;
    if (!report || !cap) return "汇编报告的显示空间不足。";
    report[0] = 0;
    if (!assembler || !*assembler) return "请先选择 UASM 或 JWasm 可执行文件。";
    length = GetFullPathNameW(assembler, MAX_PATH, path, NULL);
    if (!length || length >= MAX_PATH) return "汇编器路径无效或过长。";
    attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
        return "所选汇编器文件不存在。";
    if (!make_temp_directory(directory)) return "无法创建汇编预检的临时目录。";
    error = save_input(utf8_asm, directory);
    if (error) { clean_temporary(directory); return error; }
    output = (char *)malloc(OUTPUT_LIMIT + 1);
    if (!output) { clean_temporary(directory); return "分配汇编报告空间失败。"; }
    memset(&security, 0, sizeof(security));
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    memset(&process, 0, sizeof(process));
    error = "无法建立汇编预检的输入输出。";
    if (!CreatePipe(&reader, &writer, &security, 0) ||
        !SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0)) goto done;
    input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (input == INVALID_HANDLE_VALUE) goto done;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input;
    startup.hStdOutput = writer;
    startup.hStdError = writer;
    lstrcpyW(command, L"\"");
    lstrcatW(command, path);
    lstrcatW(command, L"\"");
    lstrcatW(command, options);
    if (!CreateProcessW(path, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL,
                         directory, &startup, &process)) {
        error = "无法运行所选汇编器。请核对它是否适用于当前 Windows。";
        goto done;
    }
    created = 1;
    CloseHandle(writer);
    writer = NULL;
    CloseHandle(input);
    input = INVALID_HANDLE_VALUE;
    start = GetTickCount();
    for (;;) {
        if (GetTickCount() - start >= TIME_LIMIT) {
            error = "汇编预检超过 15 秒，已结束本次尝试。";
            goto done;
        }
        if (!PeekNamedPipe(reader, NULL, 0, NULL, &available, NULL)) {
            if (GetLastError() != ERROR_BROKEN_PIPE) goto done;
            available = 0;
        }
        if (available) {
            if (available > sizeof(block)) available = sizeof(block);
            if (!ReadFile(reader, block, available, &received, NULL) || !received) goto done;
            used = retain_output(output, used, block, received, &truncated);
        } else {
            status = WaitForSingleObject(process.hProcess, 25);
            if (status == WAIT_FAILED) goto done;
            if (status == WAIT_OBJECT_0) {
                if (!PeekNamedPipe(reader, NULL, 0, NULL, &available, NULL) || !available) break;
            }
        }
    }
    complete = 1;
    if (!GetExitCodeProcess(process.hProcess, &exit_code)) goto done;
    output[used] = 0;
    if (!exit_code && !mz_exists(directory)) {
        error = "所选程序退出成功但未生成 DOS MZ。请使用兼容的 UASM 或 JWasm。";
        goto done;
    }
    error = write_report(report, cap, exit_code, output, truncated);
done:
    if (created) {
        if (!complete) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 1500);
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    if (reader) CloseHandle(reader);
    if (writer) CloseHandle(writer);
    if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
    clean_temporary(directory);
    free(output);
    return error;
}
