"""Run 10 export scenarios on V3.18 and V4 x64. Requires the four camera cubes."""
from pathlib import Path
import csv, subprocess, json, shutil, os, sys, hashlib, time
import numpy as np
from PIL import Image
from check_auto_roi import COLUMN_REFERENCE as REFERENCE

root,maps,work,old,new=map(lambda p:Path(p).resolve(),sys.argv[1:])
work.mkdir(parents=True,exist_ok=False)
def read(p):
    with p.open(encoding='utf-8-sig',newline='') as f:return list(csv.reader(f))
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
raw={n:next(root.rglob(f'REFLECTANCE_talc_PA66_{n:04d}.dat')) for n in range(352,356)}
fixture=work/'副本';fixture.mkdir()
source=fixture/'板.dat'
shutil.copyfile(raw[352],source)
def sample(folder,n,sub='a',mode=''):
    path=folder/sub/(('' if mode=='bare' else 'REFLECTANCE_')+f'talc_PA66_{n:04d}.dat')
    path.parent.mkdir(parents=True,exist_ok=True)
    if mode!='orphan':os.link(source,path)
    hdr=raw[352].with_suffix('.hdr').read_bytes()
    if mode=='axis':hdr=hdr.replace(b'935.61,',b'935.62,')
    if mode=='noscale':hdr=hdr.replace(b'Scale factor = 10000',b'Scale factor = 0')
    path.with_suffix('.hdr').write_bytes(hdr)
def run(k,desc,data,tab,start,pl,radius,band,flags,expected,issues,last=None):
    for bits,exe in [("318",old),("40",new)]:
        dest=work/f'{k:02d}-Win{bits}';dest.mkdir()
        args=[exe,'--test-batch',data,tab,dest,str(start),str(pl),str(radius),str(band),str(flags)]
        if last is not None:args.append(str(last))
        t=time.perf_counter()
        subprocess.run(args,timeout=90,check=True)
        ms=round(1000*(time.perf_counter()-t))
        folder,=dest.iterdir()
        log=read(folder/'批量处理记录.csv')[1:]
        todo=read(folder/'待手动处理.csv')[1:]
        assert todo==[row for row in log if row[2]!='成功']
        assert len(todo)==len(issues) and all(any(token in row[3] for row in todo) for token in issues),(k,todo)
        ok=[(int(row[0]),row[1]) for row in log if row[2]=='成功']
        assert ok==expected,(ok,expected)
        assert not any('YPL' in row[1] for row in log)
        summary=folder/'全部样本反射率.csv'
        snv=folder/'全部样本反射率_SNV.csv'
        assert summary.exists()==bool(ok) and snv.exists()==bool(ok and flags&1)
        count=0;err=0.;se=0.
        if ok:
            lines=read(summary)[1:]
            normalized=read(snv)[1:] if flags&1 else []
            for n,board in ok:
                sub=folder/f'{board}_{n:04d}'
                files={'原图.png','选点标注图.png','光谱曲线.png','光谱数据.csv'}
                if flags&1:files.update(['光谱数据_SNV.csv','光谱曲线_SNV.png'])
                if flags&2:files.add('逐波段统计.csv')
                assert {p.name for p in sub.iterdir()}==files
                for png in sub.glob('*.png'):
                    with Image.open(png) as img:img.verify()
                assert sha(sub/'原图.png')!=sha(sub/'选点标注图.png')
                src=n if data==root else 352
                cube=np.memmap(raw[src],mode='r',dtype='<u2').reshape(-1,224,640)
                matrix=read(sub/'光谱数据.csv')[1:]
                info={row[0]:row for row in read(tab/(board+'.csv'))[1:]}
                assert len(matrix)==len(info)==len(REFERENCE[f'{src:04d}'])
                for j,row in enumerate(matrix):
                    m=lines[count];id=f'ROI{j+1}'
                    assert len(m)==236 and m[:3]==[f'{n:04d}',board,id]
                    assert m[3:8]==[info[id][i] for i in (5,4,1,2,3)]
                    x,y,r=map(int,m[8:11]);assert r==radius
                    assert np.linalg.norm(np.array([x,y])-REFERENCE[f'{src:04d}'][j])<=5
                    yy,xx=np.ogrid[-r:r+1,-r:r+1]
                    vals=cube[y-r:y+r+1,:,x-r:x+r+1].transpose(0,2,1)[xx**2+yy**2<=r*r]
                    ref=vals.mean(axis=0)/10000
                    for dataRow in (m[12:],row[1:225]):
                        err=max(err,float(np.max(abs(np.asarray(dataRow,float)-ref))))
                    if flags&1:
                        assert normalized[count][:12]==m[:12]
                        z=(ref-ref.mean())/ref.std(ddof=1)
                        se=max(se,float(np.max(abs(np.asarray(normalized[count][12:],float)-z))))
                    count+=1
            assert count==len(lines) and (not flags&1 or count==len(normalized))
        assert err<1e-11 and se<1e-10
        result=[k,bits,desc,len(ok),len(todo),count,ms,err,se]
        print(result,flush=True);report.append(result)
report=[]
allok=[(352,'PL01'),(353,'PL02'),(355,'PL04')]
run(1,'实拍四组，跳过八孔板',root,maps,352,1,15,190,0,allok,['孔数不符'])
run(2,'实拍四组，另存 SNV 和统计',root,maps,352,1,15,190,3,allok,['孔数不符'])
run(3,'0355 起始对应 PL01',root,maps,355,1,12,60,1,[(355,'PL01')],[])
run(4,'指定结束编号和起始板号',root,maps,352,8,10,190,2,[(352,'PL08'),(353,'PL09')],[],353)
gap=fixture/'断号'
sample(gap,355);sample(gap,357,'b','bare')
run(5,'缺 0356，0357 仍对应 PL03',gap,maps,355,1,15,190,1,[(355,'PL01'),(357,'PL03')],['断号'])
run(6,'PL29 截止，不接 YPL',root,maps,352,29,15,190,0,[(352,'PL29')],['超过 PL29']*3)
dup=fixture/'重号';sample(dup,355);sample(dup,355,'b');sample(dup,356)
run(7,'两份重号均跳过',dup,maps,355,1,15,190,0,[(356,'PL02')],['编号重复']*2)
tab=fixture/'板表';tab.mkdir()
for i in (1,3,4):shutil.copyfile(maps/f'PL0{i}.csv',tab/f'PL0{i}.csv')
p=tab/'PL03.csv';lines=p.read_bytes().splitlines();p.write_bytes(b'\r\n'.join(lines[:8]+[lines[9]])+b'\r\n')
run(8,'缺 PL02，PL03 孔数相同但孔号错',root,tab,352,1,15,190,0,[(352,'PL01'),(355,'PL04')],['找不到','缺少当前样本'])
bad=fixture/'异常头'
for n,mode in enumerate(['','axis','noscale','orphan'],355):sample(bad,n,mode=mode)
run(9,'波长不一致、无缩放、缺数据',bad,maps,355,1,15,190,0,[(355,'PL01')],['波长','缩放','缺少配套'])
run(10,'半径过大，全部转人工',root,maps,355,1,40,190,1,[],['半径'])
(work/'results.json').write_text(json.dumps({'sha':[sha(old),sha(new)],'results':report},ensure_ascii=False,indent=2),encoding='utf8')
