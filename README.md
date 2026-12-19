# 光谱轻览 HSI Lite

621 高光谱相机数据的离线 Windows 查看器，支持 ENVI HDR 与 RAW、DAT、IMG、BIL、BIP、BSQ 数据。提供单波段滑条、RGB 伪彩、像素与 ROI 光谱提取、SNV 预处理和带样本信息的 CSV 导出。使用 C++11 静态编译，免安装，面向 Windows 10 / 11 x64。当前版本 **4.0.2**。

## 使用

直接用软件：解压 V4.0 便携包后运行 `HSIViewer-V4-x64.exe`。图文说明在 zip 内 `使用说明.pdf`。

原始读数与反射率按文件中可用的校准信息显示和导出。源文件以只读方式打开；程序不联网、不写注册表。

打开大图时会先显示快速预览，再更新到正常显示分辨率。滑动时优先用已有预览。导出只在正常预览就绪后启用，图片编码与写盘在后台完成。切换显示波段不会改变已取的光谱。

「矩形 ROI」从一角拖到对角，「圆形 ROI」也从外接框一角拖到对角，圆的直径按拖框短边确定。点和 ROI 合计最多 20 个，各用一种颜色。ROI 曲线按波段显示有效像素的均值。

「自动圆孔 ROI」用于原图正放、亮样品和深色孔壁的 3 列 × 4 行板。选孔壁清晰的波段，在预览中调整半径（原图像素），核对孔位后一次取谱。原图左列从上到下为 ROI1–4，中列 ROI5–8，右列 ROI9–12。旋转显示不改变编号。可取消勾选，留空的孔不重排。已有选区会在整批提取成功后替换，Ctrl+Z 可还原最近一批之前的选区。

识别依据当前显示波段和拉伸，提取使用原始分辨率的完整光谱。只检测到两列时会参考板边和居中位置推断列号。相邻两列可在预览中改选「左列＋中列」或「中列＋右列」。样品板偏离中心、空孔过多、阴影或反光明显时，务必对照原图，必要时换波段或手动画圆。

单击光谱曲线或图例编号，可加粗该曲线并在图像中以黄色轮廓标出对应选区。按样本编号匹配已应用的对应表，左下显示管编号、袋号、品牌、槽位筋度和内容，右表显示所选曲线的逐波段数据。点击图内空白取消，导出仍包含全部选区。

在曲线绘图区用滚轮缩放，左键拖动查看局部，双击或点「恢复全图」复位。「预处理 · SNV」对每条曲线的有效波段减去其均值，再除以样本标准差（分母 n−1）。ROI 先按波段求区域均值，再对均值曲线做 SNV。有效波段不足两个或标准差为零的曲线留空。

在「样本信息」或导出确认窗口的「袋号」中输入编号，选择 `01H` 等袋号后自动填入对应的「品牌」和「槽位筋度」。「内容」可输入筛选或手填，42 个预设项来自实验文件第 20 至 24 页所列管编码对应的内容。管编号可在每行单独填写。每页最多显示 10 个样本，合计最多 20 个。「图例格式」用于设置导出曲线图例，图例同时标示所选内容。

便携包的「板孔信息导入」提供 PL01 至 PL29、YPL1 至 YPL3 共 32 张表。

便携包中的 `示例_样本对应表.csv` 按 PL01 的 12 个孔位顺序排列，对应 `ROI1` 到 `ROI12`。1 号孔已填写核查面粉。在「样本信息」中点「读取对应表…」即可查看。用于 PL01 导出时，可自动圈孔或按孔位顺序绘制 ROI，再核对编号和实际孔位。

只需无标注 PNG 时，按 Ctrl+Shift+S，无需选点或填写样本信息。

点击「导出数据」，核对样本信息并选择保存位置。新文件夹包含光谱 CSV、逐波段统计 CSV、光谱曲线 PNG、点与 ROI 标注 PNG，以及当前波段或 RGB 的无标注 PNG。开启 SNV 时额外生成 `光谱数据_SNV.csv` 和 `光谱曲线_SNV.png`。

新版样本对应表使用「样本编号、品牌、槽位筋度、内容」四列。选过袋号时，保存的对应表和导出 CSV 末尾会附加「袋号」列。有填管编号时也会另加一列。读取旧对应表时，原「种类」和「目标值」会载入「槽位筋度」和「内容」。

「打开文件夹」和「导出数据」分别记住上一次选取的位置，下次打开时优先定位到对应目录。

## 批量导出

识别波段默认自动优选。以首张可匹配板估计孔边缘对比和噪声，验证候选波段，记录最近一次的图像尺寸、数据类型、排列、波长轴和缩放参数。同规格复用波段，逐板重新定位。光照改变时选择「重新优选」，需要复现实验时可手动固定。

选择数据、板表、保存目录，填起始编号、起始板号、可选结束编号，设置识别波段与原图像素半径。「扫描并匹配」后核对列表，再「开始批量导出」。编号按差值匹配，0355 → PL01 时 0357 固定对应 PL03，PL29 后不接 YPL。可在首次扫描后选择前缀再扫描。暂停会等待在途任务完成，重试异常会跳过已成功编号并另建输出目录。

扫描 REFLECTANCE_ 前缀文件，或 HDR 明示反射率的无前缀 DAT（如 Reflectance * 10000），需有有效缩放因子和末尾 1–9 位数字。用 2–98% 拉伸识别圆孔，按原图逐列向下编号。已成功板按波长和单位一致性合并。检查待手动处理.csv 和各板标注图。逐波段统计在批量模式默认关闭。SNV 对每孔平均光谱做样本标准差归一化，另存结果，不覆盖反射率。

tests/check_versions.py 和 tests/compare_v40.py 依次接收 zkday1_pre 目录、板孔信息导入目录、新的测试输出目录、V3.18 x64 和 V4.0 x64 程序路径。需 NumPy、Pillow 及支持硬链接的测试目录，仅在测试副本上构造异常。

## 编译

需要 MinGW-w64 x64 GCC 8.1 和静态 zlib（zlib.h、libz.a）（`bin` 目录须同时有 `g++.exe` 与 `windres.exe`）。PowerShell 在项目根目录执行：

```powershell
& .\build.ps1 -Compiler 'C:\Toolchains\mingw64\bin\g++.exe' -Name 'HSIViewer-V4-x64.exe'
```

使用 x86_64-w64-mingw32 工具链，产物位于「便携版」目录。旧系统请保留 V3.18。

## 验证（改代码必跑，全 PASS 才提交）

```powershell
python .\tests\validate.py --exe '.\便携版\HSIViewer-V4-x64.exe' --out '.\validation\numeric-win64'
python .\tests\check_interaction.py --exe '.\便携版\HSIViewer-V4-x64.exe' --out '.\validation\interaction-win64'
python .\tests\check_flour_labels.py --exe '.\便携版\HSIViewer-V4-x64.exe' --docx 'C:\path\weighing_and_labels.docx' --out '.\validation\labels-win64'
```

## 性能测试

使用 12 行的 PL01 样本表和单幅图像执行下列命令。请选空目录保存测试结果。计时包含加载、波段切换、点和 ROI 取谱、20 条曲线绘制、样本窗口准备与翻页。测试目录另存标准预览、光谱与统计，可与其他版本对照。

```powershell
& '.\便携版\HSIViewer-V4-x64.exe' --profile-performance 'D:\data\sample.hdr' 'D:\perf-run-01' '.\便携版\板孔信息导入\PL01.csv'
```

## 自动圆孔 ROI 测试

用独立目录存测试结果。复现相机数据验证需要本地的 0352 至 0355 四组原始数据、配套反射率数据和 PL01.csv。PL01 只用于检验按孔号匹配，不代表图中样品的真实身份。源码包不含相机数据。Python 复算工具用到 NumPy 和 Pillow。

```powershell
& '.\便携版\HSIViewer-V4-x64.exe' --self-test-plate 'D:\测试数据\zkday1_pre' 'D:\plate-test' '.\便携版\板孔信息导入\PL01.csv'
python tests/check_plate_export.py 'D:\测试数据\zkday1_pre' 'D:\plate-test'
g++ -O2 -std=c++11 -static -municode tests/benchmark_plate.cpp src/envi.cpp -o bench.exe
.\bench.exe 'D:\测试数据\zkday1_pre' 'D:\plate-benchmark'
python tests/check_auto_roi.py --csv 'D:\plate-benchmark\detections.csv' --out 'D:\plate-benchmark\results.json'
```

无相机数据时，按 tests/plate_variations.cpp 文件头的命令编译运行，验证模拟样品板。方法 0 为正式算法，方法 1、2 为对照。

## 改代码流程

开分支 → 改 `src/` → 编译 → 双验证 PASS → 提交（格式："修复/新增/文档：概述"）→ Pull Request。协作与 AI 提示词见 [docs/AI提示词手册.md](docs/AI提示词手册.md)；版本历史见 [docs/更新日志.md](docs/更新日志.md)。

## 文件

```
src/       C++11 源码（界面 app.cpp / ENVI 读取 envi.cpp / 样本信息 sample_*.h）
tests/     数值校验、交互回归、打包脚本
docs/      AI 提示词手册、更新日志、四页图文使用说明（quickstart/）
build.ps1  x64 构建脚本
```

便携包内的「板孔信息导入」包含 PL01–PL29 和 YPL1–YPL3 的 32 份 CSV。按板号读取对应表，再按孔位顺序选 ROI1–ROI12。
