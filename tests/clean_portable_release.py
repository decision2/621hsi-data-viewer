"""Publish the short guide and simplify the Desktop distribution, with a backup."""
from pathlib import Path
import shutil,zipfile,json,hashlib,re,subprocess,time,datetime

root=Path(__file__).resolve().parents[1]
desktop=Path.home()/'Desktop'
target=desktop/'光谱轻览_Win7便携版'
expected=(Path(r'C:\Users\dell\Desktop')/'光谱轻览_Win7便携版').resolve()
assert target.resolve()==expected and target.is_dir()
files=list(target.rglob('*'))
for p in files:
    assert not p.is_symlink(),p
    assert p.resolve().is_relative_to(expected),p
executables=['HSIViewer-Win32.exe','HSIViewer-Win64.exe']
before={name:hashlib.sha256((target/name).read_bytes()).hexdigest() for name in executables}
for name in executables:assert before[name]==hashlib.sha256((root/'便携版'/name).read_bytes()).hexdigest()

backup=root/'releases'/('before-folder-cleanup-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S'))
assert backup.resolve().is_relative_to((root/'releases').resolve())
shutil.copytree(target,backup)

# Consolidate all original attribution/license text into one documentation file.
license_text='第三方许可说明\n\n此文档合并原便携包中的第三方声明及许可全文。\n\n'
for p in [backup/'THIRD_PARTY.txt']+sorted((backup/'licenses').glob('*.txt')):
    license_text+='='*72+'\n'+p.name+'\n'+'='*72+'\n'+p.read_text(encoding='utf-8-sig')+'\n\n'
guide=root/'docs/quickstart'
pdf=guide/'光谱轻览_简明使用说明.pdf'
full_md=(guide/'光谱轻览_简明使用说明.md').read_text(encoding='utf-8')
# The portable Markdown stays readable and needs no image-assets folder.
# Its accompanying PDF contains all three original annotated screenshots.
portable_md=re.sub(r'^!\[[^\]]*\]\([^\n]+\)\s*$', '',full_md,flags=re.M)
portable_md=portable_md.replace('适用版本：HSI Lite 1.4　｜　按图中 1-7 步操作','适用版本：HSI Lite 1.4　｜　图示见同目录的 [使用说明.pdf](使用说明.pdf)')

# Delete only backed-up ancillary files; retain both executable files in place.
# Directory cleanup uses rmdir on empty directories, with no recursive deletion.
for p in files:
    if p.is_file() and p.relative_to(target).as_posix() not in executables:
        assert p.resolve().is_relative_to(expected)
        p.unlink()
for p in sorted((p for p in files if p.is_dir()),key=lambda p:len(p.parts),reverse=True):
    assert p.resolve().is_relative_to(expected)
    p.rmdir()
shutil.copyfile(pdf,target/'使用说明.pdf')
(target/'使用说明.md').write_text(portable_md,encoding='utf-8-sig')
(target/'第三方许可说明.txt').write_text(license_text,encoding='utf-8-sig')
keep=set(executables+['使用说明.pdf','使用说明.md','第三方许可说明.txt'])
assert {p.name for p in target.iterdir()}==keep
assert all(p.is_file() for p in target.iterdir())
for name in executables:assert hashlib.sha256((target/name).read_bytes()).hexdigest()==before[name]

# Keep the build's future release mapping and the previously delivered source in sync.
for name in ['使用说明.pdf','使用说明.md','第三方许可说明.txt']:
    shutil.copyfile(target/name,root/'便携版'/name)
previous_source=desktop/'光谱轻览_简明使用说明'
if previous_source.is_dir():
    for ext in ('md','pdf'):shutil.copyfile(guide/('光谱轻览_简明使用说明.'+ext),previous_source/('光谱轻览_简明使用说明.'+ext))

archive=desktop/'光谱轻览_Win7便携版.zip'
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(target.iterdir()):z.write(p,'HSIViewer-Win7/'+p.name)
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None
    assert len(z.namelist())==5
    for name in keep:assert z.read('HSIViewer-Win7/'+name)==(target/name).read_bytes()

sample=r'C:\Users\dell\Desktop\240114\240114\test_plastic_emptyname_0047\capture\test_plastic_emptyname_0047.hdr'
results=[]
for name in executables:
    output=root/'validation'/('clean-release-'+name)
    output.mkdir(exist_ok=True)
    code=subprocess.run([str(target/name),'--inspect',sample,str(output)],timeout=30).returncode
    assert code==0,(name,code)
    meta=json.loads((output/'metadata.json').read_text(encoding='utf-8'))
    assert (meta['samples'],meta['lines'],meta['bands'])==(640,650,224)
    results.append({'executable':name,'open_sample':'PASS','sha256':before[name]})
report={'folder':str(target),'zip':str(archive),'backup':str(backup),'files':sorted(keep),'runtime_checks':results,'zip_bytes':archive.stat().st_size}
(root/'validation/clean-release.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=False,indent=2))
