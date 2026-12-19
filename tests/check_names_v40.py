from pathlib import Path
import sys,os,shutil,subprocess,csv
src,maps,w,exe=[Path(p).resolve() for p in sys.argv[1:]]
w.mkdir(parents=True)
shutil.copyfile(src,w/'copy.dat')
hdr=src.with_suffix('.hdr').read_bytes()
def fixture(name,header=hdr):
 p=w/'data'/name
 p.parent.mkdir(parents=True,exist_ok=True)
 os.link(w/'copy.dat',p);p.with_suffix('.hdr').write_bytes(header)
fixture('data_0854.dat');fixture('data_0855.dat');fixture('另一批_0854.dat')
fixture('面粉样品_123456.dat');fixture('REFLECTANCE_a_7.dat')
fixture('data_0856.dat',hdr.replace(b'Reflectance * 10000',b'Signal'))
fixture('raw/data_0854.raw');fixture('data_0858.dat')
fixture('大号_999999999.dat')
def test(label,filt,first,last,expected,problem,out=None):
 dst=out or w/label
 checkdir=Path('\\\\?\\'+str(dst)) if out else dst
 checkdir.mkdir(parents=True)
 subprocess.run([exe,'--test-batch',w/'data',maps,dst,str(first),'1','15','190','1',str(last),filt],timeout=35,check=True)
 log=list(csv.reader(next(checkdir.glob('*/批量处理记录.csv')).open(encoding='utf-8-sig')))[1:]
 assert [(row[0],row[1]) for row in log if row[2]=='成功']==expected,log
 assert len([row for row in log if row[2]!='成功'])==len(problem)
 assert all(any(s in row[3] for row in log) for s in problem),log
 print(label,'PASS')
test('prefix','data_',854,858,[('0854','PL01'),('0855','PL02'),('0858','PL05')],['明确反射率','断号'])
test('duplicate','',854,854,[],['编号重复']*2)
test('cn','面粉样品_',123456,123456,[('123456','PL01')],[])
test('one','a_',7,7,[('7','PL01')],[])
test('gap','大号_',1,999999999,[],['断号']*29+['超过 PL29'])
test('long','另一批_',854,854,[('0854','PL01')],[],w/('样品库'*30)/('分析数据'*23)/('批次'*50))
