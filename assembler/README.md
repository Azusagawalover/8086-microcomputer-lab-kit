# MicroASM 拼装器

这是 8086 实验学习用的 Win32 图形拼装器。可以从通用示例开始，设置外设和片选，查看接线与汇编预览，再按板卡实际配置修改。支持并行口、定时器、中断、数码管、键盘、ADC、DAC 和外接 SRAM。

## 构建和运行

需要 Windows、Python 3 和 [TinyCC](https://bellard.org/tcc/) 的 Win32 x86 编译器。保留 TinyCC 发布包里与编译器配套的头文件和库。

```powershell
python build_gui.py --tcc "C:\Tools\tcc\tcc.exe"
```

默认生成 `build/ASM_GUI.EXE`。双击后可选「拨开关 → LED」等基础示例，或用「自定义部件组合」搭建自己的流程。在「部件模式 → DAC 输出」里可设置「拨码映射选波／KK1 播放一周期（8254）」。

汇编预检需要额外提供兼容的 x86 [UASM](https://github.com/Terraspace/UASM/releases)。程序同目录的 `TOOLS/UASM/uasm32.exe` 可以被自动找到。源码编辑可用系统记事本，或从 [Notepad++ 官方网站](https://notepad-plus-plus.org/downloads/) 获取编辑器。生成的汇编应用到实验箱前，按实际电路核对时钟、片选、引脚和信号极性。
