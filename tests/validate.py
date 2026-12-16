"""Independent NumPy oracle for the native ENVI reader, ROI statistics and display.

Only development validation requires Python + NumPy. The delivered EXE does not.
"""
import argparse
import csv
import hashlib
import json
import re
import struct
import subprocess
import time
from pathlib import Path
import numpy as np

DTYPES = {1:'u1', 2:'i2', 3:'i4', 4:'f4', 5:'f8', 12:'u2', 13:'u4', 14:'i8', 15:'u8'}

def header(path):
    text = path.read_text(encoding='utf-8-sig')
    fields = {k.strip().lower():v.strip().strip('{}').strip()
              for k,v in re.findall(r'^([^=\r\n]+)=\s*(\{[^}]*\}|[^\r\n]*)', text, re.M)}
    return fields

def view(path, fields, inferred=False):
    w,b = int(fields['samples']),int(fields['bands'])
    dtype = np.dtype(('>' if fields.get('byte order','0') == '1' else '<')+DTYPES[int(fields['data type'])])
    offset = int(fields.get('header offset','0'))
    h = (path.stat().st_size-offset)//(w*b*dtype.itemsize) if inferred else int(fields['lines'])
    mode = fields['interleave'].lower()
    shape = {'bil':(h,b,w),'bip':(h,w,b),'bsq':(b,h,w)}[mode]
    mem = np.memmap(path,mode='r',dtype=dtype,offset=offset,shape=shape)
    return {'bil':lambda:mem.transpose(0,2,1), 'bip':lambda:mem, 'bsq':lambda:mem.transpose(1,2,0)}[mode](),h

def validate(exe, source, output, expected_header=None, inferred=False):
    t=time.perf_counter()
    result=subprocess.run([str(exe),'--inspect',str(source),str(output)],timeout=60)
    if result.returncode:
        raise AssertionError(f'{source}: {result.returncode}: {(output/"error.txt").read_text(encoding="utf-8")}')
    meta=json.loads((output/'metadata.json').read_text(encoding='utf-8'))
    fields=header(expected_header or Path(meta['header']))
    assert meta['inferred']==inferred,source
    arr,h=view(source,fields,inferred)
    w,b=arr.shape[1:]
    assert (meta['samples'],meta['lines'],meta['bands'])==(w,h,b)
    with (output/'statistics.csv').open(encoding='utf-8-sig',newline='') as f:
        rows=list(csv.reader(f))
    start=next(i for i,r in enumerate(rows) if r and r[0]=='Band')
    columns=rows[start];data=rows[start+1:]
    assert len(data)==b
    numeric=np.array([[float(v) if v else np.nan for v in row] for row in data])
    x,y=w//2,h//2;rw,rh=min(7,w),min(5,h)
    rx,ry=max(0,min(x-3,w-rw)),max(0,min(y-2,h-rh))
    expected=[np.array(arr[y:y+1,x:x+1],dtype='f8'),np.array(arr[ry:ry+rh,rx:rx+rw],dtype='f8')]
    ignore=float(fields.get('data ignore value','nan'))
    scale=float(fields.get('reflectance scale factor',fields.get('scale factor','0')))
    matrices={name:list(csv.reader((output/name).open(encoding='utf-8-sig',newline=''))) for name in ['spectra.csv','spectra_raw.csv']}
    for matrix in matrices.values():
        assert len(matrix)==3 and all(len(row)==b+1 for row in matrix)
        assert matrix[0][0]=='行：样本（坐标/范围）；列：波长'
        assert matrix[1][0]==f'center (x={x},y={y})'
        assert matrix[2][0]==f'roi (x1={rx},y1={ry},x2={rx+rw-1},y2={ry+rh-1})'
    for i,block in enumerate(expected):
        block[~np.isfinite(block) | (block==ignore)]=np.nan
        import warnings
        with warnings.catch_warnings():
            warnings.simplefilter('ignore',RuntimeWarning)
            mean=np.nanmean(block,axis=(0,1));sd=np.nanstd(block,axis=(0,1));count=np.sum(np.isfinite(block),axis=(0,1))
        pos=2+i*(5 if scale>0 else 3)
        np.testing.assert_allclose(numeric[:,pos],mean,rtol=1e-12,atol=1e-8,equal_nan=True)
        np.testing.assert_allclose(numeric[:,pos+1],sd,rtol=1e-10,atol=1e-7,equal_nan=True)
        np.testing.assert_array_equal(numeric[:,pos+2],count)
        for name,matrix in matrices.items():
            values=np.array([float(v) if v else np.nan for v in matrix[i+1][1:]])
            divisor=scale if name=='spectra.csv' and scale>0 else 1
            np.testing.assert_allclose(values,mean/divisor,rtol=1e-12,atol=1e-10,equal_nan=True)
        if scale>0:
            np.testing.assert_allclose(numeric[:,pos+3],mean/scale,rtol=1e-12,atol=1e-10,equal_nan=True)
            np.testing.assert_allclose(numeric[:,pos+4],sd/scale,rtol=1e-10,atol=1e-10,equal_nan=True)
    wavelengths=np.array([float(v) for v in re.split(r'[\s,]+',fields.get('wavelength','')) if v])
    if len(wavelengths):
        np.testing.assert_array_equal(numeric[:,1],wavelengths)
        for matrix in matrices.values():np.testing.assert_allclose(np.array(matrix[0][1:],dtype='f8'),wavelengths,rtol=1e-14)
    else:
        for matrix in matrices.values():assert matrix[0][1:]==[f'Band_{i+1}' for i in range(b)]
    step=max(1,(max(w,h)+511)//512)
    channels=[];valid=None
    for band in [min(b-1,189),min(b-1,155),min(b-1,206)]:
        plane=np.array(arr[::step,::step,band],dtype='f8')
        plane[~np.isfinite(plane) | (plane==ignore)]=np.nan
        mask=np.isfinite(plane);valid=mask if valid is None else valid&mask
        sample=plane.ravel()[::max(1,plane.size//65536)]
        sample=np.sort(sample[np.isfinite(sample)])
        low,high=(sample[int(.02*(len(sample)-1))],sample[int(.98*(len(sample)-1))]) if len(sample) else (0.,1.)
        if high<=low:high=low+1
        with np.errstate(invalid='ignore'):
            channels.append(np.nan_to_num(np.clip((plane-low)*255/(high-low),0,255)).astype('u4'))
    packed=(channels[0]<<16)|(channels[1]<<8)|channels[2];packed[~valid]=0x39485a
    bmp=(output/'preview.bmp').read_bytes()
    off=struct.unpack_from('<I',bmp,10)[0];bw,bh=struct.unpack_from('<ii',bmp,18)
    assert (bw,-bh)==(packed.shape[1],packed.shape[0])
    actual=np.frombuffer(bmp,dtype='<u4',offset=off).reshape(packed.shape)
    # x86 x87 and x64 SSE can differ at a truncation boundary by one display tone.
    # Scientific spectra/ROI checks above retain their strict numeric tolerance.
    max_channel_error=0
    for shift in (0,8,16):
        channel=((actual>>shift)&255).astype('i2')
        target=((packed>>shift)&255).astype('i2')
        error=int(np.max(np.abs(channel-target)))
        assert error<=1, (source,'preview channel error',error)
        max_channel_error=max(max_channel_error,error)
    return {'file':str(source),'inferred':inferred,'shape':[h,w,b],'seconds':round(time.perf_counter()-t,3),'preview_max_channel_error':max_channel_error,'preview_sha256':hashlib.sha256(bmp).hexdigest(),'result':'PASS'}

def synthetic(root):
    root.mkdir(parents=True,exist_ok=True)
    cases=[]
    base=np.arange(9*11*8,dtype='f8').reshape(9,11,8)
    for code,dt in DTYPES.items():
        for mode in ['bil','bip','bsq']:
            for order in [0,1]:
                name=f't{code}_{mode}_endian{order}'
                arr=base.copy()
                if dt[0]=='i':arr-=300
                if dt[0]=='f':arr=arr/13-10;arr[4,5,2]=np.nan;arr[0,0,1]=np.inf;arr[3,4,3]=-999
                dtype=np.dtype(('>' if order else '<')+dt)
                data=arr.astype(dtype)
                raw={'bil':lambda:data.transpose(0,2,1),'bip':lambda:data,'bsq':lambda:data.transpose(2,0,1)}[mode]()
                path=root/(name+'.raw');path.write_bytes(b'offset-test'+bytes(26)+raw.tobytes())
                hdr=root/(name+'.hdr')
                hdr.write_text(f'ENVI\nsamples = 11\nlines = 9\nbands = 8\nheader offset = 37\ndata type = {code}\nbyte order = {order}\ninterleave = {mode}\nwavelength = {{900,\n910,920,930,940,950,960,970}}\nwavelength units = Nanometers\ndata ignore value = -999\nScale factor = 10000\n',encoding='utf-8')
                cases.append((path,hdr))
    # Matrix fallbacks: no wavelength/scale metadata, and an all-invalid ROI.
    for name,values,extra in [
        ('no_wavelength',np.arange(6,dtype='<f8').reshape(2,3,1),''),
        ('all_invalid',np.full((2,3,1),np.nan,dtype='<f8'),'wavelength = {1000}\nreflectance scale factor = 10000\n'),
    ]:
        path=root/(name+'.raw');path.write_bytes(values.tobytes())
        hdr=path.with_suffix('.hdr')
        hdr.write_text('ENVI\nsamples = 3\nlines = 2\nbands = 1\ndata type = 5\ninterleave = bip\nbyte order = 0\n'+extra,encoding='utf-8')
        cases.append((path,hdr))
    return cases

def rejection_cases(exe, root):
    cases=[]
    valid='ENVI\nsamples = 11\nlines = 9\nbands = 8\ndata type = 12\ninterleave = bil\nbyte order = 0\n'
    mutations={'truncated':(valid,10),'bad_type':(valid.replace('type = 12','type = 6'),1584),'bad_order':(valid.replace('order = 0','order = 2'),1584),'bad_interleave':(valid.replace('bil','unknown'),1584),'negative_dimension':(valid.replace('samples = 11','samples = -11'),1584),'bad_wavelengths':(valid+'wavelength = {1,2}\n',1584),'overflow':(valid.replace('samples = 11','samples = 10000000').replace('lines = 9','lines = 10000000').replace('bands = 8','bands = 10000000'),16)}
    for name,(hdr,n) in mutations.items():
        path=root/(name+'.raw');path.write_bytes(bytes(n));path.with_suffix('.hdr').write_text(hdr)
        out=root/(name+'_result');result=subprocess.run([str(exe),'--inspect',str(path),str(out)],timeout=10)
        assert result.returncode==1,(name,result.returncode)
        assert (out/'error.txt').is_file()
        cases.append({'case':name,'result':'PASS (rejected)'})
    return cases

def main():
    p=argparse.ArgumentParser();p.add_argument('--exe',type=Path,required=True);p.add_argument('--samples',type=Path);p.add_argument('--out',type=Path,required=True);args=p.parse_args()
    args.out.mkdir(parents=True,exist_ok=True);results=[]
    for source,hdr in synthetic(args.out/'fixtures'):
        results.append(validate(args.exe,source,args.out/source.stem,hdr))
    rejects=rejection_cases(args.exe,args.out/'fixtures')
    if args.samples:
        for source in sorted(args.samples.rglob('*')):
            if source.suffix.lower() not in ['.raw','.dat']:continue
            hdr=source.with_suffix('.hdr');inferred=not hdr.exists()
            if inferred:hdr=source.with_name('WHITEREF_'+source.stem+'.hdr')
            results.append(validate(args.exe,source,args.out/source.stem,hdr,inferred))
    report={'executable':str(args.exe),'sha256':hashlib.sha256(args.exe.read_bytes()).hexdigest(),'passed':len(results)+len(rejects),'numeric_and_preview_checks':results,'invalid_input_checks':rejects}
    (args.out/'report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'passed':report['passed'],'datasets':len(results),'rejections':len(rejects),'report':str(args.out/'report.json')},ensure_ascii=False),flush=True)

if __name__=='__main__':main()
