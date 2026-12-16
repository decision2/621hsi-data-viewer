"""Ship split sample columns in a verified five-file V3.3 distribution."""
from pathlib import Path
import csv,hashlib,json,shutil,subprocess,zipfile
from concurrent.futures import ThreadPoolExecutor
from pypdf import PdfReader

root=Path(__file__).resolve().parents[1]
destination=Path(r'E:\2026cx\08_工具开发\高光谱数据查看器关于621')
name='光谱轻览_Win7便携版_V3.3_精简版'
archive=destination/(name+'.zip')
desktop=Path.home()/'Desktop'
desktop_zip=desktop/archive.name
desktop_folder=desktop/name
stage=root/'releases/V3.3/HSIViewer-Win7'
for p in [archive,desktop_zip,desktop_folder,stage]:assert not p.exists(),f'Refuse to replace existing delivery: {p}'
old={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in destination.glob('*.zip')}
release=json.loads((root/'validation/v31-release.json').read_text(encoding='utf-8'))
source=Path(release['zip']);assert hashlib.sha256(source.read_bytes()).hexdigest()==release['sha256']
keep=['HSIViewer-Win32.exe','HSIViewer-Win64.exe','使用说明.pdf','示例_样本对应表.csv','第三方许可说明.txt']
stage.mkdir(parents=True)
with zipfile.ZipFile(source) as z:
    assert z.testzip() is None
    for filename in keep:(stage/filename).write_bytes(z.read('HSIViewer-Win7/'+filename))
    combined=(stage/'第三方许可说明.txt').read_text(encoding='utf-8-sig').replace('\r\n','\n')
    license_files=[p for p in z.namelist() if p.startswith('HSIViewer-Win7/licenses/') and not p.endswith('/')]
    assert len(license_files)==4
    for p in license_files+['HSIViewer-Win7/THIRD_PARTY.txt']:
        assert z.read(p).decode('utf-8-sig').replace('\r\n','\n').strip() in combined
for filename in keep[:2]:shutil.copyfile(root/'便携版'/filename,stage/filename)
shutil.copyfile(root/'docs/quickstart/光谱轻览_简明使用说明.pdf',stage/'使用说明.pdf')
pdf=PdfReader(stage/'使用说明.pdf');assert len(pdf.pages)==2
assert '品牌' in pdf.pages[1].extract_text() and '三列' in pdf.pages[1].extract_text()
assert set(p.name for p in stage.iterdir())==set(keep)
for suffix in ['Win32','Win64']:
    numeric=json.loads((root/'validation'/suffix.lower()/'report.json').read_text(encoding='utf-8'))
    assert numeric['passed']==95
    assert hashlib.sha256((stage/f'HSIViewer-{suffix}.exe').read_bytes()).hexdigest()==numeric['sha256']
shutil.copytree(stage,desktop_folder)

# Execute from the actual five-file Desktop folder, with test output kept elsewhere.
sample=r'C:\Users\dell\Desktop\240114\240114\test_plastic_emptyname_0047\capture\test_plastic_emptyname_0047.hdr'
def check_program(filename):
    exe=desktop_folder/filename
    out=root/'validation'/('slim-v33-'+filename)
    out.mkdir()
    subprocess.run([str(exe),'--inspect',sample,str(out)],cwd=desktop_folder,timeout=45,check=True)
    meta=json.loads((out/'metadata.json').read_text(encoding='utf-8'))
    assert (meta['samples'],meta['lines'],meta['bands'])==(640,650,224)
    ui=root/'validation'/('ui-win32' if 'Win32' in filename else 'ui-win64');ui.mkdir(exist_ok=True)
    subprocess.run([str(exe),'--self-test-ui',r'C:\Users\dell\Desktop\240114',str(ui)],cwd=desktop_folder,timeout=90,check=True)
    report=json.loads((ui/'ui-report.json').read_text(encoding='utf-8'))
    assert report['result']=='PASS' and report['count']==79
    for matrix in ['labeled_reflectance.csv','labeled_raw.csv']:
        rows=list(csv.reader((ui/matrix).open(encoding='utf-8-sig',newline='')))
        assert len(rows)==3 and all(len(row)==228 for row in rows)
        assert rows[0][-3:]==['品牌','种类','目标值']
        assert rows[1][-3:]==['ABB','低筋','0.5'] and rows[2][-3:]==['中文"牌,AA','高筋','0']
    return {'file':filename,'sha256':hashlib.sha256(exe.read_bytes()).hexdigest(),'0047_read':'PASS','application_checks':report['count']}
with ThreadPoolExecutor(max_workers=2) as pool:results=list(pool.map(check_program,keep[:2]))
subprocess.run([r'E:\anaconda\python.exe',str(root/'tests/check_preview12.py')],cwd=root,check=True)
assert set(p.name for p in desktop_folder.iterdir())==set(keep)
with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(stage.iterdir()):z.write(p,'HSIViewer-Win7/'+p.name)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None and len(z.namelist())==5
    for filename in keep:assert z.read('HSIViewer-Win7/'+filename)==(desktop_folder/filename).read_bytes()
shutil.copyfile(archive,desktop_zip)
assert all(hashlib.sha256((destination/f).read_bytes()).hexdigest()==digest for f,digest in old.items())
report={'package_version':'V3.3 精简版','software_version':'3.3','zip':str(archive),'zip_bytes':archive.stat().st_size,
        'desktop_zip':str(desktop_zip),'desktop_folder':str(desktop_folder),'files':keep,
        'source_archive':str(source),'previous_archives':old,'runtime_checks':results}
(root/'validation/slim-v33-release.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=False,indent=2))
