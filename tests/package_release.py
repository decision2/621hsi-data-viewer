"""Package the verified binaries; leave datasets, compilers and test output out."""
import hashlib
import json
import re
import shutil
import struct
import subprocess
import zipfile
from pathlib import Path

root=Path(__file__).resolve().parents[1]
portable=root/'便携版'
licenses=portable/'licenses'
licenses.mkdir(exist_ok=True)
for name,source in {
    'GCC-GPLv3.txt':'gcc/COPYING3',
    'GCC-Runtime-Exception.txt':'gcc/COPYING.RUNTIME',
    'MinGW-COPYING.txt':'mingw-w64/COPYING',
    'MinGW-runtime.txt':'mingw-w64/COPYING.MinGW-w64-runtime.txt',
}.items():
    shutil.copyfile(root/'tools/mingw32/licenses'/source,licenses/name)

details=[]
allowed={'comctl32.dll','comdlg32.dll','gdi32.dll','gdiplus.dll','kernel32.dll','msvcrt.dll','ole32.dll','shell32.dll','user32.dll'}
for suffix,arch in [('Win32',0x14c),('Win64',0x8664)]:
    exe=portable/f'HSIViewer-{suffix}.exe'
    digest=hashlib.sha256(exe.read_bytes()).hexdigest()
    numeric=json.loads((root/'validation'/suffix.lower()/'report.json').read_text(encoding='utf-8'))
    ui=json.loads((root/'validation'/('ui-'+suffix.lower())/'ui-report.json').read_text(encoding='utf-8'))
    assert digest==numeric['sha256'], 'Executable changed after numeric validation'
    assert numeric['passed']==93 and ui['result']=='PASS' and ui['count']==49
    raw=exe.read_bytes();pe=struct.unpack_from('<I',raw,0x3c)[0]
    assert struct.unpack_from('<H',raw,pe+4)[0]==arch
    opt=pe+24
    assert struct.unpack_from('<HH',raw,opt+40)==(6,1)
    assert struct.unpack_from('<HH',raw,opt+48)==(6,1)
    imports=subprocess.check_output([r'D:\Dev-Cpp\MinGW64\bin\objdump.exe','-p',str(exe)],text=True)
    dlls=set(re.findall(r'DLL Name:\s*(\S+)',imports))
    assert {d.lower() for d in dlls}<=allowed, dlls
    details.append({'name':exe.name,'bytes':exe.stat().st_size,'sha256':digest,'numeric_checks':93,'application_checks':ui['count'],'system_dlls':sorted(dlls)})

brief='''光谱轻览 HSI Lite 1.4 — 交付验证记录
日期：2026-12-10

32 位和 64 位程序各通过：
93 项数值/格式检查 + 49 项程序功能回归检查，共 142 项。

数值检查：240114 的全部 32 个实际数据文件、54 个合成数据集、
7 项异常输入拒绝检查。像素光谱、ROI 均值/总体标准差、有效像素数、
波长和缩放值通过独立 NumPy 计算核对；同时核对 RGB 预览。

功能回归：目录扫描与筛选、反射率缩放、点选坐标、224 行数据表、
41×31 区域统计、四种旋转的坐标转换、PNG/CSV 导出、灰度与波段切换、
RGB 控件状态、6 条曲线限制、清空、缺失主 HDR 的推断和读取取消。
另验证：单波段默认、滑条范围、拖动时控件可用、最新请求合并、
松开后恢复正常预览、下拉框/滑条/表格同步、光谱不受波段切换影响、
逐波段按钮和边界、缓存命中、24 MB 缓存上限及切换数据后的缓存清理。
另验证：默认左键平移不新增光谱点、鼠标原始值读取、配对反射率读取、
数值选项同步、查值不累积选点及旧查询结果丢弃。
这些回归检查调用程序自己的处理函数，没有注入系统鼠标/键盘输入。
本版本未完成自动鼠标端到端测试；程序内部测试已覆盖所有新增交互。
另用独立 NumPy 核对全波段小预览像素及配对反射率数值。

PE 文件分别为 x86 / x64，系统和子系统版本设置为 6.1。
导入库均为 Windows 系统 DLL，无 Python、.NET、VC++ 运行库依赖。
当前电脑完成了编译与验证；Windows 7 实机兼容性仍待目标电脑确认。
没有修改任何源数据；便携包不包含样本或编译器。

程序文件校验：
'''
for d in details:brief+=f"\n{d['name']}  {d['bytes']} bytes\nSHA256: {d['sha256']}\n"
(portable/'验证记录.txt').write_text(brief,encoding='utf-8-sig')
for path in [portable/'使用说明.txt',portable/'第三方说明.txt',root/'README.txt',root/'build.ps1']:
    text=path.read_text(encoding='utf-8-sig')
    path.write_text(text,encoding='utf-8-sig',newline='\r\n')

desktop=Path.home()/'Desktop'
target=desktop/'光谱轻览_Win7便携版'
target.mkdir(exist_ok=True)
mapping={'HSIViewer-Win32.exe':'HSIViewer-Win32.exe','HSIViewer-Win64.exe':'HSIViewer-Win64.exe',
         '使用说明.txt':'README.txt','第三方说明.txt':'THIRD_PARTY.txt','验证记录.txt':'VALIDATION.txt'}
for manual in ('md','pdf'):
    filename='光谱轻览_使用说明.'+manual
    if (portable/filename).is_file():mapping[filename]='MANUAL.'+manual
for filename in ('使用说明.pdf','第三方许可说明.txt'):
    if (portable/filename).is_file():mapping[filename]=filename
for source,dest in mapping.items():shutil.copyfile(portable/source,target/dest)
shutil.copytree(licenses,target/'licenses',dirs_exist_ok=True)
archive=desktop/'光谱轻览_Win7便携版.zip'
with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(target.rglob('*')):
        if p.is_file():z.write(p,'HSIViewer-Win7/'+p.relative_to(target).as_posix())
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None
    for d in details:
        assert hashlib.sha256(z.read('HSIViewer-Win7/'+d['name'])).hexdigest()==d['sha256']
result={'desktop_folder':str(target),'zip':str(archive),'zip_bytes':archive.stat().st_size,'files':details}
(root/'validation/release.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(result,ensure_ascii=False,indent=2))
