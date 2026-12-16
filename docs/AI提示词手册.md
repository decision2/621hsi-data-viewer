# AI 协作提示词手册

改代码、编译、验证、发版各环节的现成提示词。适合把 AI 当结对程序员用——提示词给得越具体，AI 跑偏概率越低。配合《使用与开发指南.md》食用。

## 0. 通用原则（所有提示词都适用）

- **先读后改**：任何改动前，先让 AI 通读相关代码并复述理解，确认它知道自己在改什么。
- **最小修改**：明确写"不要大范围重构"，否则 AI 会顺手"优化"到面目全非。
- **验证闭环**：改完必须跑 `tests/validate.py` + `tests/check_interaction.py`，全 PASS 才算完成。
- **贴报错原文**：让 AI 猜报错 = 让它编故事，把完整输出复制给它。

## 1. 从源码编译出便携版（新机器第一次）

```
请帮我从源码编译 621hsi-data-viewer 项目（源码在 <仓库路径>，Win32 C++11 高光谱查看器）。

目标：产出 HSIViewer-Win32.exe 和 HSIViewer-Win64.exe 两个程序。

步骤：
1. 检查本机工具链：找到 MinGW-w64 GCC 8.1 的 g++.exe 和同目录 windres.exe。
   验证：g++.exe -dumpmachine 输出 x86_64-w64-mingw32（64位）或 i686-w64-mingw32（32位）。
   本机没有就去 https://winlibs.com/ 下载 GCC 8.1.0，不要用更新的大版本。
2. 参考 build.ps1 里的编译参数编译：windres 先编 src/app.rc，再 g++ 编
   src/app.cpp + src/envi.cpp + 资源文件，链接 comctl32 comdlg32 gdi32 gdiplus
   ole32 shell32 uxtheme，全部静态链接。
3. 产物放 便携版/ 目录。
4. 编译完成后运行验证：
   python tests/validate.py --exe 便携版/HSIViewer-Win64.exe --out validation/numeric-win64
   python tests/check_interaction.py --exe 便携版/HSIViewer-Win64.exe --out validation/interaction-win64
   两项必须全 PASS。
5. 用 PowerShell 编译；build.ps1 被执行策略拦截时，直接手动调 windres + g++（参数照抄脚本）。

遇到报错把完整输出贴回来分析，不要自行更换编译器版本或大改源码。
```

验收标准是验证脚本 PASS，不是 EXE 哈希一致——不同机器编译的哈希必然不同（时间戳嵌入），哈希只用来确认"是否同一份源码的产物"。

## 2. 日常增量编译（环境已配好）

```
仓库 <路径> 的源码刚有更新，请重新编译两个 EXE（build.ps1，工具链路径同上次），
然后跑 validate.py 和 check_interaction.py 验证，全 PASS 后报告结果；有 FAIL 就定位到代码位置。
```

## 3. 编译产物打包成交付文件夹

```
编译验证通过后，把产物整理成精简交付文件夹，只含这 5 个文件：
HSIViewer-Win32.exe、HSIViewer-Win64.exe（从 便携版/ 复制），
使用说明.pdf（从 docs/quickstart/光谱轻览_简明使用说明.pdf 复制改名），
示例_样本对应表.csv、第三方许可说明.txt。
不要包含源码、数据、验证输出。完成后列出文件清单和大小让我核对。
```

## 4. 改代码：先读后改

**读懂项目（改前必做）：**

```
请阅读这个仓库：E:\路径\621hsi-data-viewer（Win32 C++11 高光谱查看器）。
重点看 src/app.cpp（界面与交互）和 src/envi.cpp（ENVI 读取与 CSV 导出）。
读完后回答：①「撤销选点」的数据流是什么（从 UI 消息到数据结构）？
②如果我要新增 <功能名>，需要动哪些文件的哪些位置？只分析，不要改代码。
```

**实施改动（附明确目标和约束）：**

```
修改 src/app.cpp：<说清功能>。约束：
①保持 UTF-8 BOM 和现有 CSV 列顺序；
②不重复计算已有字段（Spectrum 结构体已有 mean/sd）；
③不引入新第三方依赖，保持静态链接。
改完给出修改 diff，并说明需要跑哪两条验证命令确认没破坏现有功能。
```

## 5. 编译报错排查

```
编译 621hsi-data-viewer（Win32 C++11，MinGW-w64 GCC 8.1）报错：
<粘贴完整报错输出>
build.ps1 在仓库根目录。请定位错误原因并给出最小修改方案。不要大范围重构。
```

## 6. 验证与解读

```
我刚改完 <文件名>，请执行：
python tests/validate.py --exe 便携版/HSIViewer-Win64.exe --out validation/after-change
python tests/check_interaction.py --exe 便携版/HSIViewer-Win64.exe --out validation/inter-after
对照 validation/ 下之前的报告，告诉我哪些检查项变了、变化是否由我的改动引起。
若有 FAIL，指出是哪条检查、对应代码哪个函数。
```

## 7. 提交信息与 PR 描述

```
我已完成改动（diff 见下）。请写：
①一条不超过 50 字的中文提交信息（格式："修复/新增/文档：概述"）；
②一段 PR 描述：改动动机、修改点列表、验证结果。
不要编造没做过的验证。
<粘贴 git diff 输出>
```

## 8. 数据分析（软件使用者也用得上）

```
我有一份高光谱导出的 CSV（每行一个样本点/ROI，每列一个波长，最后三列是品牌/种类/目标值）。
文件在：<路径>。帮我检查：①缺行漏列或空值异常；②按品牌和筋度分组统计样本数；
③画出各组平均光谱曲线（matplotlib，波长做横轴）。数据来自 621 光谱相机，192 波段。
```

## 硬规矩（写进任何改代码的提示词里）

- 数据文件只读，程序永不写源文件——任何改动不得破坏这条。
- 反射率换算必须有 HDR 里的 scale factor 支撑，不许按数值范围瞎猜。
- 波段从 1 计数、像素坐标从 0 计数、ROI 含两端——改坐标逻辑前先确认约定。
- 改完必须双验证全 PASS；提交信息说人话，不写 "update code"。
