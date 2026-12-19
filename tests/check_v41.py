"""python tests/check_v41.py exe maps real_0352.dat output"""
import csv,os,shutil,subprocess,sys
from pathlib import Path
import numpy as np
exe,maps,src,w=[Path(a).resolve() for a in sys.argv[1:]]
w.mkdir(parents=True,exist_ok=False)
shutil.copyfile(src,w/'copy.dat')
order=['FF1']+[f'PL{i:02}' for i in range(1,15)]+['FF2']+[f'PL{i:02}' for i in range(15,30)]+['FF3']
def read(p):
 with p.open(encoding='utf-8-sig') as f:return list(csv.reader(f))
def run(name,nums,base=1,flags=5,waves=(990,1700),valid=True):
 d=w/name/'data';out=w/name/'out'
 d.mkdir(parents=True);out.mkdir()
 for n in nums:
  file=d/f'REFLECTANCE_data_{n:04}.dat'
  os.link(w/'copy.dat',file);shutil.copyfile(src.with_suffix('.hdr'),file.with_suffix('.hdr'))
 r=subprocess.run([exe,'--test-batch',d,maps,out,'854',str(base),'15','0',str(flags),str(max(nums)),'',*map(str,waves)],timeout=60)
 if not valid:
  assert r.returncode==1 and not list(out.glob('批量*'));return
 assert r.returncode==0
 folder,=out.glob('批量*')
 log=read(folder/'批量处理记录.csv')[1:]
 print(name,[(row[0],row[1],row[2]) for row in log if row[1] in ['FF1','PL01','PL14','FF2','PL15','PL29','FF3','']],flush=True)
 return folder,log
folder,rows=run('complete',range(854,887))
assert [r[1] for r in rows]==order+[''] and all(r[2]=='成功' for r in rows[:-1]) and 'FF3' in rows[-1][3]
raw=read(folder/'全部样本反射率.csv')
z=read(folder/'全部样本反射率_SNV.csv')
wl=np.array(raw[0][12:],float)
mask=(wl>=990)&(wl<=1700)
assert len(raw)==len(z)==385 and len(wl)==224
assert np.array_equal(wl[mask],np.array(z[0][12:],float))
x=np.array([r[12:] for r in raw[1:]],float)[:,mask]
ref=(x-x.mean(axis=1,keepdims=True))/x.std(axis=1,ddof=1,keepdims=True)
got=np.array([r[12:] for r in z[1:]],float)
error=abs(ref-got).max()
print(got.shape,wl[mask][[0,-1]],error)
assert error<1e-11
for k,board in enumerate(order):
 single=read(folder/f'{board}_{854+k:04}'/'光谱数据_SNV.csv')
 assert single[0][1:1+mask.sum()]==z[0][12:]
 for i,r in enumerate(read(maps/(board+'.csv'))[1:]):
  j=12*k+i+1
  assert raw[j][:12]==z[j][:12] and raw[j][2:8]==[r[t] for t in (0,5,4,1,2,3)]
  assert single[1+i][1:1+mask.sum()]==z[j][12:]
  if board.startswith('FF'):assert r[4:] == ['K61',''] and r[3]=='核查面粉'
_,gap=run('gap',[854,856],15)
assert [r[1] for r in gap]==['PL14','FF2','PL15'] and '断号' in gap[1][3]
_,legacy=run('legacy',[854,855],14,1)
assert [r[1] for r in legacy]==['PL14','PL15']
run('empty',[854],waves=(2200,2300),valid=False)
run('reversed',[854],waves=(1700,990),valid=False)
print('PASS')
