# 光谱轻览 HSI Lite

621 光谱相机数据的离线 Windows 查看器。支持 ENVI HDR 与 RAW、DAT、IMG、BIL、BIP、BSQ 数据：查看单波段灰度或 RGB 伪彩色图，提取单像素或 ROI 的完整光谱，并导出 CSV（样本逐行、波长逐列，可附品牌/种类/目标值标签）。

> 命名说明：项目内部代号 HSIViewer，交付名「光谱轻览 HSI Lite」，当前软件版本 **3.10**。

## 功能概览

- 单波段滑条实时切换（BSQ/BIL 后台预览缓存，拖动不读盘）+ RGB 伪彩色
- 滚轮以鼠标处为中心缩放；左键拖动平移；图像旋转四方向坐标映射自校验
- 固定选点（P1/P2…）与框选 ROI（ROI1/ROI2…），Ctrl+Z / 「撤销选点」撤回
- 悬停查值（跟随 RAW/反射率选择），ROI 均值与 SD 统计
- 样本信息表：品牌/种类/目标值逐行填写或 CSV 对应表读取，导出前强制核对勾选
- 光谱 CSV 导出（UTF-8 BOM，Excel 直开），配套反射率数据自动标注底图/读数来源
- 原始样本只读打开；程序不联网、不写注册表、不写源文件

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

改完 `src/` 后必须跑通以上两项再提交；数据格式相关改动请同时用真实采集数据回归。

## 仓库结构

```
src/       Win32 C++11 源码（界面 app.cpp / ENVI 读取 envi.cpp / 样本信息 sample_*.h）
tests/     NumPy 数值校验、UI 回归、交互检查、历史打包脚本
docs/      两页简明使用说明（PDF/Markdown）及生成脚本
build.ps1  双架构构建脚本（静态链接，无第三方运行时 DLL）
```

## 版本沿革（摘要）

| 版本 | 主要变化 |
|---|---|
| 3.10 | 滚轮缩放（鼠标为中心）、Ctrl+Z 撤销选点 |
| 3.9  | 列表同名标签区分、旋转坐标映射修复、底图/读数来源常驻标注 |
| 3.8  | BSQ 波段滑条后台预览缓存 |
| 3.5  | 导出按钮绑定核对勾选 |
| 3.3  | CSV 标签拆为品牌/种类/目标值三列 |
| 3.1  | 内置 23 个面粉品牌可搜索下拉 |
| 3.0  | 样本信息对应表与导出确认 |
| 1.x  | ENVI 读取、预览、光谱提取、CSV/PNG 导出 |
