# Notepad++ 汇编补全中文提示

打开 `.ASM` 文件并使用 Notepad++ 的 **Assembly** 语言模式。输入 `EQ` 后，选中 `EQU` 会弹出中文释义和简短示例。按回车或 Tab 只会插入 `EQU`。提示覆盖 242 个常见汇编词和实验模板符号。

## 构建

需要 Windows、Python 3.9 或更高版本，以及可生成 x86 DLL 的 Windows 版 TinyCC。构建输出适用于 **32 位 Notepad++**，本机验证使用 Notepad++ 8.9.9.1 x86。

```powershell
python build_hints.py --tcc "C:\path\to\tcc.exe"
```

如果 TinyCC 已在 `PATH` 中，可以省略 `--tcc`。只生成不含中文弹窗的补全候选表时，使用 `python build_hints.py --xml-only`。

## 安装和使用

1. 关闭 Notepad++。把 `build/AsmCompletionHints.dll` 复制到 Notepad++ 程序目录内的 `plugins/AsmCompletionHints/`。
2. 把 `build/asm.xml` 放到同一程序目录下的 `autoCompletion/`。如已有自定义 `asm.xml`，把本项目中缺少的 `KeyWord` 合并进去并按名称排序。
3. 重开 Notepad++，在「设置 → 首选项 → 自动补全」中启用「函数与单词」补全。打开 `.ASM` 后输入 `EQ` 测试，可从「插件 → 8086 ASM Hints → 显示汇编补全释义」开关提示。

Notepad++ 和 TinyCC 从其官方网站获取。 [Notepad++](https://notepad-plus-plus.org/downloads/) · [TinyCC](https://bellard.org/tcc/)
