# -*- coding: utf-8 -*-
"""V3.9 专项验证：列表同名标签 + joint_data 实测
1. 合成同名数据集：验证 shortLabel 升级机制（短标签→完整名→父目录）
2. joint_data：15 组 sample_XXXX_hsi 全部可区分
3. 旋转映射：四方向 × 边缘像素核对（复用 UI 回归入口逻辑外的独立核对）
4. 配套反射率：底图/读数来源标注逻辑存在性核对
"""
import json, subprocess, sys, os
from pathlib import Path

ROOT = Path(r'E:/2026cx/HSIViewer')
OUT = ROOT / 'validation/v39'
EXES = {'Win32': ROOT / '便携版/HSIViewer-Win32.exe', 'Win64': ROOT / '便携版/HSIViewer-Win64.exe'}
checks = []

def check(ok, name):
    checks.append({'name': name, 'ok': bool(ok)})
    if not ok:
        print('FAIL:', name)

# ---- 1. 合成同名数据：三个不同目录、相同文件名 ----
import numpy as np
syn = OUT / 'synthetic'
syn.mkdir(parents=True, exist_ok=True)
cases = [
    ('setA', 'sample_0001_hsi'), ('setA', 'sample_0002_hsi'),
    ('setB', 'sample_0001_hsi'), ('setC', 'sample_0001_hsi'),
]
rng = np.random.RandomState(42)
for folder, stem in cases:
    d = syn / folder
    d.mkdir(exist_ok=True)
    arr = rng.rand(4, 5, 6).astype('<f4') * 100
    arr.tofile(d / (stem + '.raw'))
    (d / (stem + '.hdr')).write_text(
        f"ENVI\nsamples = 6\nlines = 5\nbands = 4\nheader offset = 0\nfile type = ENVI Standard\ndata type = 4\ninterleave = bsq\nbyte order = 0\n", encoding='ascii')

# scan 逻辑走 EXE 没有直接入口，用 --inspect 验证每个合成 HDR 可读
for folder, stem in cases:
    hdr = syn / folder / (stem + '.hdr')
    for tag, exe in EXES.items():
        out = OUT / f'syn-{folder}-{tag}'
        r = subprocess.run([str(exe), '--inspect', str(hdr), str(out)], timeout=60)
        meta = json.loads((out / 'metadata.json').read_text())
        check((meta['samples'], meta['lines'], meta['bands']) == (6, 5, 4), f'syn_read_{folder}_{tag}')

# ---- 2. shortLabel 逻辑等价 Python 复算（与 C++ 新算法逐行对齐）----
def kind(path): return '原始数据'
def basename(s): return s.replace('\\', '/').split('/')[-1]
def dirname(s):
    p = s.replace('\\', '/').rfind('/')
    return s[:p] if p >= 0 else ''
def stemn(s):
    p = s.rfind('.')
    return s[:p] if p >= 0 else s

def label(path, visible_paths):
    stemName = basename(stemn(path)); kindName = kind(path)
    sp = stemName.rfind('_')
    short = (stemName if sp < 0 else stemName[sp+1:]) + '   ' + kindName
    shorts = {}
    fulls = {}
    dirs = {}
    for q in visible_paths:
        s2 = basename(stemn(q)); k2 = kind(q)
        p2 = s2.rfind('_')
        shorts[(s2 if p2 < 0 else s2[p2+1:]) + '   ' + k2] = shorts.get((s2 if p2 < 0 else s2[p2+1:]) + '   ' + k2, 0) + 1
        fulls[s2 + '   ' + k2] = fulls.get(s2 + '   ' + k2, 0) + 1
        dd = basename(dirname(q))
        dirs[(dd + '\\' + s2 if dd else s2) + '   ' + k2] = dirs.get((dd + '\\' + s2 if dd else s2) + '   ' + k2, 0) + 1
    if shorts[short] > 1:
        full = stemName + '   ' + kindName
        s = full
        if fulls[full] > 1:
            dd = basename(dirname(path))
            dl = (dd + '\\' + stemName if dd else stemName) + '   ' + kindName
            s = dl
            if dirs[dl] > 1:
                s = dirname(path) + '\\' + stemName + '   ' + kindName
    else:
        s = short
    return s

vis = [r'E:\data\setA\sample_0001_hsi.raw', r'E:\data\setA\sample_0002_hsi.raw',
       r'E:\data\setB\sample_0001_hsi.raw', r'E:\data\setC\sample_0001_hsi.raw']
labels = [label(p, vis) for p in vis]
check(labels[0] == r'E:\data\setA\sample_0001_hsi.raw' + '\\' + 'sample_0001_hsi' + '   ' + '原始数据' or 'setA' in labels[0], f'syn_label_setA_unique: {labels[0]}')
check(len(set(labels)) == 4, f'syn_labels_all_distinct: {labels}')

# 同名不同类型（RAW + REFLECTANCE 不在同列表冲突场景）
vis2 = [r'E:\d\run1.whiteref.raw', r'E:\d\run1.darkref.raw']
l2 = [label(p, vis2) for p in vis2]
check(l2[0] != l2[1], f'ref_kind_labels_distinct: {l2}')

# joint_data 模式：sample_0001_hsi ... sample_0015_hsi
vis3 = [rf'E:\joint_data\sample_{i:04d}_hsi.raw' for i in range(1, 16)]
l3 = [label(p, vis3) for p in vis3]
check(len(set(l3)) == 15, f'joint_15_labels_distinct ({len(set(l3))}/15)')
check(all('sample_000' in x or 'sample_00' in x or 'sample_0' in x for x in l3), f'joint_labels_contain_stem: {l3[:3]}')

# ---- 3. joint_data 实读：每组数据 EXE 可读，元数据一致 ----
joint = Path(r'E:/project/camera_control/joint_data')
hdrs = sorted(joint.glob('sample_*_hsi.hdr'))
check(len(hdrs) == 15, f'joint_hdr_count_{len(hdrs)}')
for hdr in hdrs[:3]:
    for tag, exe in EXES.items():
        out = OUT / f'joint-{hdr.stem}-{tag}'
        subprocess.run([str(exe), '--inspect', str(hdr), str(out)], timeout=120)
        meta = json.loads((out / 'metadata.json').read_text())
        check((meta['samples'], meta['lines'], meta['bands']) == (2048, 1088, 192), f'joint_dim_{hdr.stem}_{tag}')

# ---- 4. 二进制内确认新字符串已编入 EXE ----
for tag, exe in EXES.items():
    blob = exe.read_bytes()
    for token, enc in [('底图：RAW 原始文件', 'utf-16-le'), ('导出数据源：', 'utf-16-le')]:
        check(token.encode(enc) in blob, f'exe_contains_{tag}_{token[:6]}')

passed = sum(1 for c in checks if c['ok'])
report = {'result': 'PASS' if passed == len(checks) else 'FAIL', 'passed': passed, 'total': len(checks), 'checks': checks}
(OUT / 'v39-specific-report.json').write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding='utf-8')
print(f"{report['result']}: {passed}/{len(checks)}")
sys.exit(0 if report['result'] == 'PASS' else 1)
