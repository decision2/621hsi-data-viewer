"""Create a five-file distribution; preserve the complete V3.1 archive."""
from pathlib import Path
import hashlib,json,shutil,subprocess,zipfile
from concurrent.futures import ThreadPoolExecutor
from pypdf import PdfReader

root=Path(__file__).resolve().parents[1]
destination=Path(r'E:\2026cx\08_工具开发\高光谱数据查看器关于621')
name='光谱轻览_Win7便携版_V3.2_精简版'
archive=destination/(name+'.zip')
desktop=Path.home()/'Desktop'
desktop_zip=desktop/archive.name
desktop_folder=desktop/name
stage=root/'releases/V3.2/HSIViewer-Win7'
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
assert len(PdfReader(stage/'使用说明.pdf').pages)==2
assert set(p.name for p in stage.iterdir())==set(keep)
for d in release['files']:
    assert hashlib.sha256((stage/d['name']).read_bytes()).hexdigest()==d['sha256']
shutil.copytree(stage,desktop_folder)

# Execute from the actual five-file Desktop folder, with test output kept elsewhere.
sample=r'C:\Users\dell\Desktop\240114\240114\test_plastic_emptyname_0047\capture\test_plastic_emptyname_0047.hdr'
def check_program(filename):
    exe=desktop_folder/filename
    out=root/'validation'/('slim-v32-'+filename)
    out.mkdir()
    subprocess.run([str(exe),'--inspect',sample,str(out)],cwd=desktop_folder,timeout=45,check=True)
    meta=json.loads((out/'metadata.json').read_text(encoding='utf-8'))
    assert (meta['samples'],meta['lines'],meta['bands'])==(640,650,224)
    ui=out/'ui';ui.mkdir()
    subprocess.run([str(exe),'--self-test-ui',r'C:\Users\dell\Desktop\240114',str(ui)],cwd=desktop_folder,timeout=90,check=True)
    report=json.loads((ui/'ui-report.json').read_text(encoding='utf-8'))
    assert report['result']=='PASS' and report['count']==79
    return {'file':filename,'sha256':hashlib.sha256(exe.read_bytes()).hexdigest(),'0047_read':'PASS','application_checks':report['count']}
with ThreadPoolExecutor(max_workers=2) as pool:results=list(pool.map(check_program,keep[:2]))
assert set(p.name for p in desktop_folder.iterdir())==set(keep)
with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(stage.iterdir()):z.write(p,'HSIViewer-Win7/'+p.name)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None and len(z.namelist())==5
    for filename in keep:assert z.read('HSIViewer-Win7/'+filename)==(desktop_folder/filename).read_bytes()
shutil.copyfile(archive,desktop_zip)
assert all(hashlib.sha256((destination/f).read_bytes()).hexdigest()==digest for f,digest in old.items())
report={'package_version':'V3.2 精简版','software_version':'3.1','zip':str(archive),'zip_bytes':archive.stat().st_size,
        'desktop_zip':str(desktop_zip),'desktop_folder':str(desktop_folder),'files':keep,
        'source_archive':str(source),'previous_archives':old,'runtime_checks':results}
(root/'validation/slim-v32-release.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=False,indent=2))
