from pathlib import Path
import json,csv,struct,sys
import numpy as np
from validate import header,view
root=Path(__file__).resolve().parents[1]
validation_dir=Path(sys.argv[1]) if len(sys.argv)>1 else root/'validation'
for arch in ['win32','win64']:
    folder=validation_dir/('ui-'+arch)
    m=json.loads((folder/'atlas/metadata.json').read_text())
    fields=header(Path(m['header']));arr,_=view(Path(m['source']),fields)
    bmp=(folder/'atlas/preview.bmp').read_bytes();off=struct.unpack_from('<I',bmp,10)[0];w,h=struct.unpack_from('<ii',bmp,18)
    step=(arr.shape[1]+w-1)//w
    plane=np.array(arr[::step,::step,189],dtype='f8');assert plane.shape==(-h,w)
    vals=np.sort(plane.ravel());lo=vals[int(.02*(len(vals)-1))];hi=vals[int(.98*(len(vals)-1))];hi=max(hi,lo+1)
    expected=np.clip((plane-lo)*255/(hi-lo),0,255).astype('i2')
    actual=np.frombuffer(bmp,dtype='<u4',offset=off).reshape(plane.shape)
    for shift in (0,8,16):assert np.max(np.abs(((actual>>shift)&255).astype('i2')-expected))<=1
    rows=list(csv.reader((folder/'paired_reflectance.csv').open(encoding='utf-8-sig')))
    source=Path(m['source']).parents[2]/'test_plastic_emptyname_0047/capture/REFLECTANCE_test_plastic_emptyname_0047.dat'
    ref,_=view(source,header(source.with_suffix('.hdr')))
    assert rows[0][0]=='行：样本（坐标/范围）；列：波长' and len(rows)==2 and len(rows[0])==225
    assert rows[1][0].endswith(' (x=180,y=150)')
    np.testing.assert_allclose(np.array(rows[1][1:],dtype='f8'),np.array(ref[150,180,:],dtype='f8')/10000,rtol=1e-12)
    raw_source=source.with_name('test_plastic_emptyname_0047.raw');raw,_=view(raw_source,header(raw_source.with_suffix('.hdr')))
    raw_rows=list(csv.reader((folder/'paired_raw.csv').open(encoding='utf-8-sig')))
    np.testing.assert_array_equal(np.array(raw_rows[1][1:],dtype='f8'),raw[150,180,:])
    # Mixed point/ROI export matches the reflected dataset and includes inclusive bounds.
    mixed=list(csv.reader((folder/'ui_spectra.csv').open(encoding='utf-8-sig')))
    x,y=arr.shape[1]//2,arr.shape[0]//2
    assert mixed[1][0]==f'P1 (x={x},y={y})'
    assert mixed[2][0]==f'ROI1 (x1={x-20},y1={y-15},x2={x+20},y2={y+15})'
    np.testing.assert_allclose(np.array(mixed[1][1:],dtype='f8'),np.array(arr[y,x,:],dtype='f8')/10000,rtol=1e-12)
    np.testing.assert_allclose(np.array(mixed[2][1:],dtype='f8'),np.mean(np.array(arr[y-15:y+16,x-20:x+21,:],dtype='f8'),axis=(0,1))/10000,rtol=1e-12)
    labeled=list(csv.reader((folder/'labeled_reflectance.csv').open(encoding='utf-8-sig',newline='')))
    assert len(labeled)==3 and all(len(row)==228 for row in labeled)
    assert labeled[0][:-3]==mixed[0] and labeled[0][-3:]==['品牌','种类','目标值']
    assert labeled[1][:-3]==mixed[1] and labeled[2][:-3]==mixed[2]
    assert labeled[1][-3:]==['ABB','低筋','0.5'] and labeled[2][-3:]==['中文"牌,AA','高筋','0']
    assert [float(row[-1]) for row in labeled[1:]]==[0.5,0.0]
    labeled_raw=list(csv.reader((folder/'labeled_raw.csv').open(encoding='utf-8-sig',newline='')))
    assert labeled_raw[0]==labeled[0] and all(len(row)==228 for row in labeled_raw)
    for i in [1,2]:
        assert labeled_raw[i][0]==mixed[i][0] and labeled_raw[i][-3:]==labeled[i][-3:]
        np.testing.assert_allclose(np.array(labeled_raw[i][1:-3],dtype='f8'),np.array(mixed[i][1:],dtype='f8')*10000,rtol=1e-12)
    print(arch,'atlas pixels, mixed point/ROI matrix and RAW/reflectance selection: PASS')
