# 光谱轻览 HSI Lite

621 高光谱相机数据的离线 Windows 查看器，支持 ENVI HDR 与 RAW、DAT、IMG、BIL、BIP、BSQ 数据。提供单波段滑条、RGB 伪彩、像素与 ROI 光谱提取、SNV 预处理和带样本信息的 CSV 导出。使用 C++11 静态编译，免安装，目标 Windows 7。当前版本 **3.12.0**。

## 使用

直接用软件：去 [Releases](https://github.com/decision2/621hsi-data-viewer/releases) 下载便携版 zip，解压按系统位数运行 `HSIViewer-Win32.exe` 或 `HSIViewer-Win64.exe`。图文说明在 zip 内 `使用说明.pdf`。

原始读数与反射率按文件中可用的校准信息显示和导出。源文件以只读方式打开；程序不联网、不写注册表。

「矩形 ROI」从一角拖到对角，「圆形 ROI」从圆心拖到圆边。点和 ROI 合计最多 20 个，各用一种颜色。ROI 曲线按波段显示有效像素的均值。

在曲线绘图区用滚轮缩放，左键拖动查看局部，双击或点「恢复全图」复位。「预处理 · SNV」对每条曲线的有效波段减去其均值，再除以样本标准差（分母 n−1）。ROI 先按波段求区域均值，再对均值曲线做 SNV。有效波段不足两个或标准差为零的曲线留空。

点击「导出数据」，填写样本信息并选择保存位置。新文件夹包含光谱 CSV、逐波段统计 CSV、光谱曲线 PNG、点与 ROI 标注 PNG，以及当前波段或 RGB 的无标注 PNG。图例每条只显示品牌、筋度和目标值。开启 SNV 时额外生成 `光谱数据_SNV.csv` 和 `光谱曲线_SNV.png`。

「打开文件夹」和「导出数据」分别记住上一次选取的位置，下次打开时优先定位到对应目录。

## 编译

需要 MinGW-w64 GCC 8.1（`bin` 目录须同时有 `g++.exe` 与 `windres.exe`）。PowerShell 在项目根目录执行：

```powershell
& .\build.ps1 -Compiler 'C:\Toolchains\mingw32\bin\g++.exe' -Name 'HSIViewer-Win32.exe'
& .\build.ps1 -Compiler 'C:\Toolchains\mingw64\bin\g++.exe' -Name 'HSIViewer-Win64.exe'
```

32 位 `-dumpmachine` 应输出 `i686-w64-mingw32`，64 位为 `x86_64-w64-mingw32`。产物在 `便携版\`。构建目标 Windows 7，实际兼容性需在目标机器验证。

## 验证（改代码必跑，全 PASS 才提交）

```powershell
python .\tests\validate.py --exe '.\便携版\HSIViewer-Win64.exe' --out '.\validation\numeric-win64'
python .\tests\check_interaction.py --exe '.\便携版\HSIViewer-Win64.exe' --out '.\validation\interaction-win64'
```

## 改代码流程

开分支 → 改 `src/` → 编译 → 双验证 PASS → 提交（格式："修复/新增/文档：概述"）→ Pull Request。协作与 AI 提示词见 [docs/AI提示词手册.md](docs/AI提示词手册.md)；版本历史见 [docs/更新日志.md](docs/更新日志.md)。

## 文件

```
src/       C++11 源码（界面 app.cpp / ENVI 读取 envi.cpp / 样本信息 sample_*.h）
tests/     数值校验、交互回归、打包脚本
docs/      AI 提示词手册、更新日志、两页使用说明（quickstart/）
build.ps1  双架构构建脚本
```
