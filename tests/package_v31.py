"""Package the explicitly requested V3.1, preserving every older archive."""
from pathlib import Path
import hashlib,json,re,shutil,struct,subprocess,zipfile
from pypdf import PdfReader

root=Path(__file__).resolve().parents[1]
portable=root/'便携版'
destination=Path(r'E:\2026cx\08_工具开发\高光谱数据查看器关于621')
archive=destination/'光谱轻览_Win7便携版_V3.1.zip'
assert not archive.exists(), 'Do not overwrite a release archive'
old={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in destination.glob('*.zip')}
assert len(old)>=3
stage=root/'releases/V3.1/HSIViewer-Win7'
stage.mkdir(parents=True,exist_ok=True)
details=[]
allowed={'comctl32.dll','comdlg32.dll','gdi32.dll','gdiplus.dll','kernel32.dll','msvcrt.dll','ole32.dll','shell32.dll','user32.dll'}
for suffix,machine in [('Win32',0x14c),('Win64',0x8664)]:
    p=portable/f'HSIViewer-{suffix}.exe';raw=p.read_bytes();digest=hashlib.sha256(raw).hexdigest()
    numeric=json.loads((root/'validation'/suffix.lower()/'report.json').read_text(encoding='utf-8'))
    ui=json.loads((root/'validation'/('ui-'+suffix.lower())/'ui-report.json').read_text(encoding='utf-8'))
    assert digest==numeric['sha256'] and numeric['passed']==95
    assert ui['result']=='PASS' and ui['count']==79
    pe=struct.unpack_from('<I',raw,0x3c)[0];opt=pe+24
    assert struct.unpack_from('<H',raw,pe+4)[0]==machine
    assert struct.unpack_from('<HH',raw,opt+40)==(6,1) and struct.unpack_from('<HH',raw,opt+48)==(6,1)
    info=subprocess.check_output([r'D:\Dev-Cpp\MinGW64\bin\objdump.exe','-p',str(p)],text=True,encoding='utf-8',errors='replace')
    dlls=set(re.findall(r'DLL Name:\s*(\S+)',info));assert {s.lower() for s in dlls}<=allowed
    details.append({'name':p.name,'bytes':len(raw),'sha256':digest,'numeric_checks':95,'application_checks':79,'system_dlls':sorted(dlls)})
    shutil.copyfile(p,stage/p.name)

quick=root/'docs/quickstart/光谱轻览_简明使用说明.md'
quick_pdf=quick.with_suffix('.pdf');assert len(PdfReader(quick_pdf).pages)==2
short=re.sub(r'^!\[.*?\]\(.*?\)\s*$', '', quick.read_text(encoding='utf-8'), flags=re.M)
short=short.replace('按图中 1-7 步操作','图示见同目录的 [使用说明.pdf](使用说明.pdf)').replace('<!-- pagebreak -->','')
(portable/'使用说明.md').write_text(short,encoding='utf-8-sig')
shutil.copyfile(quick_pdf,portable/'使用说明.pdf')
shutil.copyfile(root/'docs/光谱轻览_使用说明.md',portable/'光谱轻览_使用说明.md')
shutil.copyfile(root/'output/pdf/光谱轻览_使用说明.pdf',portable/'光谱轻览_使用说明.pdf')
record='''光谱轻览 HSI Lite 3.1 — V3.1 交付验证记录
日期：2026-12-11

32 位、64 位各通过 95 项数值/格式检查及 79 项程序功能回归。
数值检查覆盖 240114 全部 32 个文件、56 个合成数据集及 7 项异常输入。
由独立 NumPy 计算核对像素、ROI 均值、总体 SD、有效像素数、波长、缩放及预览。
另核对新 CSV 的逐样本行结构、混合点/ROI 坐标、包含两端的范围、全 224 波长、
反射率/RAW 选项、有效零值、无有效值留空、无波长回退至 Band_1 等列名。
CSV 不输出 SD，开发诊断文件 statistics.csv 继续核对统计结果。
功能回归调用程序自身处理函数；未注入系统鼠标键盘。
另验证品牌前缀筛选、大小写、无匹配新名称、清空还原、种类筛选、复制上行、
UTF-8/GBK/UTF-16LE 对应表、按编号匹配、缺项/重复/非数字拒绝、
勾选确认及修改后失效、取消不应用、末列研究对象标签和原光谱数值不变。
本次通过原生下拉框核对全部 23 品牌及中文开头筛选；未新增鼠标端到端验证。
两页简明 PDF 及完整 PDF 已渲染并检查。

PE 为 x86/x64，系统及子系统版本 6.1，导入库仅含 Windows 系统 DLL。
Windows 7 实机与 HSI Studio 共存测试尚未完成。
旧 V1、V2、V3、V3.0 压缩包保持不变；原始数据仅读取。
'''
for d in details:record+=f"\n{d['name']}  {d['bytes']} bytes\nSHA256: {d['sha256']}\n"
(portable/'验证记录.txt').write_text(record,encoding='utf-8-sig')
mapping={'使用说明.txt':'README.txt','第三方说明.txt':'THIRD_PARTY.txt','验证记录.txt':'VALIDATION.txt',
         '光谱轻览_使用说明.md':'MANUAL.md','光谱轻览_使用说明.pdf':'MANUAL.pdf',
         '使用说明.md':'使用说明.md','使用说明.pdf':'使用说明.pdf','第三方许可说明.txt':'第三方许可说明.txt'}
for source,target in mapping.items():shutil.copyfile(portable/source,stage/target)
shutil.copytree(portable/'licenses',stage/'licenses',dirs_exist_ok=True)
assert len(list((stage/'licenses').glob('*.txt')))==4
example='样本编号,品牌,种类,目标值\r\nP1,金龙鱼,低筋,0.5\r\nP2,中粮福临门,高筋,0.8\r\nROI1,金龙鱼,低筋,0.5\r\n'
(stage/'示例_样本对应表.csv').write_text(example,encoding='utf-8-sig',newline='')
(stage/'README.txt').write_text((stage/'README.txt').read_text(encoding='utf-8-sig')+'\n示例_样本对应表.csv 仅为填写示例，请按实际品牌、种类和目标值修改后使用。\n',encoding='utf-8-sig')
with zipfile.ZipFile(archive,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(stage.rglob('*')):
        if p.is_file():z.write(p,'HSIViewer-Win7/'+p.relative_to(stage).as_posix())
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None
    for p in stage.rglob('*'):
        if p.is_file():assert z.read('HSIViewer-Win7/'+p.relative_to(stage).as_posix())==p.read_bytes()
desktop=Path.home()/'Desktop'/archive.name
assert not desktop.exists();shutil.copyfile(archive,desktop)
assert all(hashlib.sha256((destination/name).read_bytes()).hexdigest()==digest for name,digest in old.items())
result={'zip':str(archive),'zip_bytes':archive.stat().st_size,'sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),
        'desktop_zip':str(desktop),'stage':str(stage),'old_archives':old,'files':details}
(root/'validation/v31-release.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(result,ensure_ascii=False,indent=2))
