# 光谱轻览 HSI Lite

离线 Windows 高光谱查看器，支持 ENVI HDR 与 RAW、DAT、IMG、BIL、BIP、BSQ 数据。可以查看单波段或 RGB 伪彩色图，提取单像素或 ROI 的完整光谱，并导出 CSV。

## 使用

按 Windows 系统位数运行 `HSIViewer-Win32.exe` 或 `HSIViewer-Win64.exe`。打开 HDR 文件后可拖动滑块切换波段。选择「平移 / 查值」后，把鼠标移到图像上滚动即可缩放。误选后点击「撤销选点」或按 Ctrl+Z，可撤回最近的点或 ROI。

原始读数与反射率按文件中可用的校准信息显示和导出。源文件以只读方式打开。

## 编译

需要 Windows 和 MinGW-w64。使用各目标架构的 `g++.exe`，并确保同一 `bin` 目录有 `windres.exe`。V3.10 使用 GCC 8.1.0 构建。打开 PowerShell，在项目根目录将下面的路径换为本机路径，依次执行。

```powershell
& .\build.ps1 -Compiler 'C:\Toolchains\mingw32\bin\g++.exe' -Name 'HSIViewer-Win32.exe'
& .\build.ps1 -Compiler 'C:\Toolchains\mingw64\bin\g++.exe' -Name 'HSIViewer-Win64.exe'
```

32 位工具链的 `-dumpmachine` 输出为 `i686-w64-mingw32`，64 位为 `x86_64-w64-mingw32`。输出在 `便携版` 目录。构建目标为 Windows 7，实际兼容性需在目标机器验证。

## 验证

`check_interaction.py` 使用自带合成数据验证滚轮缩放和撤销选点。将 EXE 路径替换为另一架构即可重复验证。

```powershell
python .\tests\check_interaction.py --exe '.\便携版\HSIViewer-Win64.exe' --out '.\validation\interaction-win64'
```

`validate.py` 使用 NumPy 验证 ENVI 读数、ROI 统计和 CSV 导出。省略 `--samples` 时使用自带合成数据。

```powershell
python .\tests\validate.py --exe '.\便携版\HSIViewer-Win64.exe' --out '.\validation\numeric-win64'
```
