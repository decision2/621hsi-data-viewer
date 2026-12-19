"""Usage: python compare_v40.py dataRoot plateTables work oldExe newExe"""
from pathlib import Path
from statistics import median
from PIL import Image
import time,sys,subprocess,json,os,shutil,csv
root,maps,w,old,new=[Path(p).resolve() for p in sys.argv[1:]]
w.mkdir(parents=True)
src=next(root.rglob('REFLECTANCE_talc_PA66_0352.dat'))
def run(args):
 t=time.perf_counter()
 subprocess.run(args,check=True,timeout=45)
 return (time.perf_counter()-t)*1000
def read(p):
 with p.open(encoding='utf-8-sig') as f:return list(csv.reader(f))
def compare(a,b):
 ac={p.relative_to(a) for p in a.rglob('*.csv')}
 bc={p.relative_to(b) for p in b.rglob('*.csv')}
 assert ac==bc
 for p in ac:
  if p.name=='批量处理记录.csv':
   for x,y in zip(read(a/p),read(b/p),strict=True):
    assert x==y or (x[2]=='成功' and x[:3]+x[4:]==y[:3]+y[4:] and y[3])
  else:assert (a/p).read_bytes()==(b/p).read_bytes(),p
 imgs={p.relative_to(a) for p in a.rglob('*.png')}
 assert imgs=={p.relative_to(b) for p in b.rglob('*.png')}
 for p in imgs:
  with Image.open(a/p) as x,Image.open(b/p) as y:
   assert x.size==y.size and x.convert("RGB").tobytes()==y.convert("RGB").tobytes(),p
 return len(ac),len(imgs)
fixture=w/'stress';fixture.mkdir()
shutil.copyfile(src,w/'板.dat')
for i in range(12):
 p=fixture/f'REFLECTANCE_data_{854+i:04d}.dat'
 os.link(w/'板.dat',p);shutil.copyfile(src.with_suffix('.hdr'),p.with_suffix('.hdr'))
results={'318':[],'40':[]}
for i in range(11):
 pair=[('318',old),('40',new)]
 if i%2:pair.reverse()
 out={}
 for tag,exe in pair:
  d=w/f'{i}-{tag}';d.mkdir()
  run([exe,'--profile-performance',src,d,maps/'PL01.csv'])
  metrics=json.loads((d/'performance.json').read_text())
  for name,folder,start,flags in [('real',root,'352','3'),('stress',fixture,'854','1')]:
   dst=d/name;dst.mkdir()
   metrics[name]=run([exe,'--test-batch',folder,maps,dst,start,'1','15','190',flags])
   out[tag,name],=dst.iterdir()
  if i:results[tag].append(metrics)
 for name in ['real','stress']:
  a,b=[out[t,name] for t in ['318','40']]
  if i==1:print(name,compare(a,b))
  for n in ['全部样本反射率.csv','全部样本反射率_SNV.csv']:
   assert (a/n).read_bytes()==(b/n).read_bytes()==next((w/'0-318'/name).glob('*/'+n)).read_bytes()
  assert len(read(a/'全部样本反射率.csv'))==1+(36 if name=='real' else 144)
 print(i,flush=True)
(w/'times.json').write_text(json.dumps(results,indent=2))
for k in metrics:print(k,[round(median(r[k] for r in results[t]),2) for t in ['318','40']])
