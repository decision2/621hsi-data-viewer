"""Verify checkbox-gated export and deploy the five-file V3.5 release."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import hashlib,json,shutil,subprocess,zipfile
from pypdf import PdfReader

root=Path(__file__).resolve().parents[1]
destination=Path(r'E:\2026cx\08_工具开发\高光谱数据查看器关于621')
desktop=Path.home()/'Desktop'
current=desktop/'光谱轻览_Win7便携版_V3.3_精简版'
stage=root/'releases/V3.5/HSIViewer-Win7'
archive=destination/'光谱轻览_Win7便携版_V3.5_精简版.zip'
desktop_zip=desktop/archive.name
backup=root/'releases/before-v35-desktop-update-20261211'
for path in [stage,archive,desktop_zip,backup]:assert not path.exists(),path
old={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in destination.glob('*.zip')}
keep=['HSIViewer-Win32.exe','HSIViewer-Win64.exe','使用说明.pdf','示例_样本对应表.csv','第三方许可说明.txt']
stage.mkdir(parents=True)
for name in keep:
    source=(root/'便携版'/name) if name.endswith('.exe') else ((root/'docs/quickstart/光谱轻览_简明使用说明.pdf') if name=='使用说明.pdf' else current/name)
    shutil.copyfile(source,stage/name)
pdf=PdfReader(stage/'使用说明.pdf');assert len(pdf.pages)==2
text=''.join(page.extract_text() for page in pdf.pages)
for word in ['默认置灰','取消读取','刷新图像','样本信息','目标值三列']:assert word in text,word
for arch in ['Win32','Win64']:
    numeric=json.loads((root/'validation'/arch.lower()/'report.json').read_text(encoding='utf-8'))
    assert numeric['passed']==95 and numeric['sha256']==hashlib.sha256((stage/f'HSIViewer-{arch}.exe').read_bytes()).hexdigest()

def check(arch):
    exe=stage/f'HSIViewer-{arch}.exe';out=root/'validation'/('ui-'+arch.lower());out.mkdir(exist_ok=True)
    subprocess.run([str(exe),'--self-test-ui',r'C:\Users\dell\Desktop\240114',str(out)],cwd=stage,check=True,timeout=90)
    report=json.loads((out/'ui-report.json').read_text(encoding='utf-8'))
    assert report['result']=='PASS' and report['count']==82
    for name in ['sample_export_button_initially_disabled','sample_uncheck_disables_export_button','sample_prepare_apply_stays_enabled_without_checkbox','sample_edit_invalidates_confirmation']:
        assert name in report['checks'],name
    return {'architecture':arch,'sha256':hashlib.sha256(exe.read_bytes()).hexdigest(),'numeric_checks':95,'application_checks':report['count']}
with ThreadPoolExecutor(max_workers=2) as pool:checks=list(pool.map(check,['Win32','Win64']))
subprocess.run([r'E:\anaconda\python.exe',str(root/'tests/check_preview12.py')],cwd=root,check=True)
with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for filename in keep:z.write(stage/filename,'HSIViewer-Win7/'+filename)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None and len(z.namelist())==5
    for filename in keep:assert z.read('HSIViewer-Win7/'+filename)==(stage/filename).read_bytes()
shutil.copyfile(archive,desktop_zip)
backup.mkdir()
for filename in keep:shutil.copyfile(current/filename,backup/filename)
# Do not close an old program session. If its EXE is locked, provide a new folder instead.
locked=False
for filename in keep[:2]:
    try:
        with (current/filename).open('r+b'):pass
    except PermissionError:locked=True
target=current
if locked:
    target=desktop/'光谱轻览_Win7便携版_V3.5_精简版'
    assert not target.exists();target.mkdir()
    if (current/'示例图像').is_dir():shutil.copytree(current/'示例图像',target/'示例图像')
for filename in keep:shutil.copyfile(stage/filename,target/filename)
for filename in keep:assert (target/filename).read_bytes()==(stage/filename).read_bytes()
shutil.copyfile(stage/'使用说明.pdf',root/'便携版/使用说明.pdf')
assert old=={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in destination.glob('*.zip') if p!=archive}
result={'package_version':'V3.5','software_version':'3.5','zip':str(archive),'desktop_zip':str(desktop_zip),
        'software_folder':str(target),'previous_files_backup':str(backup),'previous_session_preserved':True,
        'demo_data_preserved':True,'checks':checks,'pdf_pages':2,'files':keep}
(root/'validation/v35-release.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(result,ensure_ascii=False,indent=2))
