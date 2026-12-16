光谱轻览 HSI Lite

交付目录：便携版
用户只需拷贝“便携版”或对应 ZIP；不需要 src、tests、tools、validation。

代码结构
1.1 版本默认单波段，使用波段滑条实时切换；曲线竖线和表格同步当前波段。
src/envi.h、src/envi.cpp：ENVI 解析、按需文件读取、统计与导出。
src/app.cpp：原生 Win32 图像、曲线和数据表界面。
src/app.rc、app.manifest：Windows 7 子系统目标、通用控件与程序版本。
build.ps1：使用 MinGW-w64 GCC 8.1 静态构建，无第三方运行时 DLL。
tests/validate.py：独立 NumPy 校验；Python 仅用于开发验证。
validation/win32、validation/win64：校验报告和导出数据。

构建 64 位（此电脑已有工具链）
powershell -ExecutionPolicy Bypass -File .\build.ps1

构建 32 位
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Compiler "完整路径\mingw32\bin\g++.exe" -Name HSIViewer-Win32.exe

测试
python tests\validate.py --exe 便携版\HSIViewer-Win64.exe --samples "C:\Users\dell\Desktop\240114" --out validation\win64
python tests\validate.py --exe 便携版\HSIViewer-Win32.exe --samples "C:\Users\dell\Desktop\240114" --out validation\win32

程序内部功能回归（包含连续拖动的最新请求合并与缓存检查）
HSIViewer-Win32.exe --self-test-ui "C:\Users\dell\Desktop\240114" "validation\ui-win32"
HSIViewer-Win64.exe --self-test-ui "C:\Users\dell\Desktop\240114" "validation\ui-win64"

无界面读取/诊断（EXE 会等待完成并返回退出码，不弹出窗口）
HSIViewer-Win32.exe --inspect "完整数据路径.raw" "已存在父目录下的输出目录"
输出 metadata.json、spectra.csv（当前数值矩阵）、spectra_raw.csv（存储值矩阵）、statistics.csv（开发统计核对）、preview.bmp；失败输出 error.txt，退出码 1。
--inspect 的点坐标是中心像素，ROI 是中心附近 7×5（受图像尺寸限制）。
诊断预览使用 190 / 156 / 207 波段（超出时使用最后一个波段），最长边 512。

程序不联网，不包含原始样本，不安装服务，不写注册表，不写源文件。
编译链接只依赖 Windows 7 自带的系统 DLL。
工具链发行包/源码使用各自许可证，静态链接的 GCC 运行库适用
GCC Runtime Library Exception，参考便携版中的第三方说明。
