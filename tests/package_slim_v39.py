"""Package the V3.9 slim five-file delivery, mirroring package_slim_v33.py checks."""
from pathlib import Path
import csv,hashlib,json,shutil,subprocess,zipfile
from concurrent.futures import ThreadPoolExecutor
from pypdf import PdfReader

root=Path(__file__).resolve().parents[1]
destination=Path(r'E:\2026cx\08_工具开发\高光谱数据查看器关于621')
name='光谱轻览_Win7便携版_V3.9_精简版'
archive=destination/(name+'.zip')
desktop=Path.home()/'Desktop'
desktop_zip=desktop/archive.name
desktop_folder=desktop/name
stage=root/'releases/V3.9/HSIViewer-Win7'
for p in [archive,desktop_zip,desktop_folder,stage]:assert not p.exists(),f'Refuse to replace existing delivery: {p}'
old={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in destination.glob('*.zip')}
keep=['HSIViewer-Win32.exe','HSIViewer-Win64.exe','使用说明.pdf','示例_样本对应表.csv','第三方许可说明.txt']
stage.mkdir(parents=True)
# EXE/PDF/CSV/许可说明：EXE 取自新编译产物，其余沿用 V3.8 精简包内未改动文件。
prev=destination/'光谱轻览_Win7便携版_V3.8_精简版.zip'
with zipfile.ZipFile(prev) as z:
    assert z.testzip() is None
    for filename in keep[2:]:
        (stage/filename).write_bytes(z.read('HSIViewer-Win7/'+filename))
for filename in keep[:2]:shutil.copyfile(root/'便携版'/filename,stage/filename)
shutil.copyfile(root/'docs/quickstart/光谱轻览_简明使用说明.pdf',stage/'使用说明.pdf')
pdf=PdfReader(stage/'使用说明.pdf');assert len(pdf.pages)==2
assert set(p.name for p in stage.iterdir())==set(keep)
expect=json.loads((root/'validation/v39/exe-hashes.json').read_text(encoding='utf-8'))
for suffix in ['Win32','Win64']:
    actual=hashlib.sha256((stage/f'HSIViewer-{suffix}.exe').read_bytes()).hexdigest()
    assert actual==expect[suffix]['sha256'],f'EXE hash mismatch: {suffix}'

shutil.copytree(stage,desktop_folder)

# Execute from the actual five-file Desktop folder, with test output kept elsewhere.
sample=r'C:\Users\dell\Desktop\240114\240114\test_plastic_emptyname_0047\capture\test_plastic_emptyname_0047.hdr'
def check_program(filename):
    exe=desktop_folder/filename
    tag='Win32' if 'Win32' in filename else 'Win64'
    out=root/'validation'/('v39/package-'+tag)
    out.mkdir(parents=True,exist_ok=True)
    subprocess.run([str(exe),'--inspect',sample,str(out)],cwd=desktop_folder,timeout=45,check=True)
    meta=json.loads((out/'metadata.json').read_text(encoding='utf-8'))
    assert (meta['samples'],meta['lines'],meta['bands'])==(640,650,224)
    ui=root/'validation'/('v39/package-ui-'+tag);ui.mkdir(parents=True,exist_ok=True)
    subprocess.run([str(exe),'--self-test-ui',r'C:\Users\dell\Desktop\240114',str(ui)],cwd=desktop_folder,timeout=120,check=True)
    report=json.loads((ui/'ui-report.json').read_text(encoding='utf-8'))
    assert report['result']=='PASS' and report['count']==84,report
    return {'file':filename,'sha256':hashlib.sha256(exe.read_bytes()).hexdigest(),'0047_read':'PASS','application_checks':report['count']}
with ThreadPoolExecutor(max_workers=2) as pool:results=list(pool.map(check_program,keep[:2]))

with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(stage.iterdir()):z.write(p,'HSIViewer-Win7/'+p.name)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None and len(z.namelist())==5
    for filename in keep:assert z.read('HSIViewer-Win7/'+filename)==(desktop_folder/filename).read_bytes()
shutil.copyfile(archive,desktop_zip)
assert all(hashlib.sha256((destination/f).read_bytes()).hexdigest()==digest for f,digest in old.items())
report={'package_version':'V3.9 精简版','software_version':'3.9','zip':str(archive),'zip_bytes':archive.stat().st_size,
        'desktop_zip':str(desktop_zip),'desktop_folder':str(desktop_folder),'files':keep,
        'exe_hashes':expect,'previous_archives':old,'runtime_checks':results}
(root/'validation/v39/package-release.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({k:report[k] for k in ['package_version','software_version','zip','zip_bytes','runtime_checks']},ensure_ascii=False,indent=2))
