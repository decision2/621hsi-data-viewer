"""Verify the B190, radius 15, non-SNV exports for plates 0352 through 0355.

Usage: python tests/check_plate_export.py PATH_TO_ZKDAY1_PRE EXPORT_ROOT
Each EXPORT_ROOT/035x must contain exactly one export bundle, directly or nested.
All CSV readings are independently recomputed from the original ENVI .dat files.
"""

import argparse
import csv
import math
from pathlib import Path

import numpy as np
from PIL import Image

from check_auto_roi import MATCH_PX, REFERENCE
from validate import header, view


FILES = {"光谱数据.csv", "逐波段统计.csv", "光谱曲线.png", "选点标注图.png", "原图.png"}
RADIUS = 15


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def verify_images(folder, cube, raw_file):
    """The base image may be RAW even when the exported readings are reflectance."""
    with Image.open(folder / "光谱曲线.png") as plot:
        plot.verify()
    with Image.open(folder / "原图.png") as preview, Image.open(folder / "选点标注图.png") as marked:
        require(preview.size == marked.size == (cube.shape[1], cube.shape[0]), f"{folder}: image size")
        original = np.asarray(preview.convert("RGB"), dtype=np.int16)
        require(np.any(original != np.asarray(marked.convert("RGB"))), f"{folder}: annotations absent")

    def matches_b190(image):
        plane = image[:, :, 189].astype(np.float64)
        sample = np.sort(plane.ravel()[::max(1, plane.size // 65536)])
        last = sample.size - 1
        for lo, hi in ((int(.02*last), int(.98*last)), (0, last)):
            tone = (plane-sample[lo]) * 255 / max(1, sample[hi]-sample[lo])
            gray = np.clip(tone, 0, 255).astype(np.int16)
            if np.max(np.abs(original - gray[:, :, None])) <= 1:
                return True
        return False

    if not matches_b190(cube):
        raw, _ = view(raw_file, header(raw_file.with_suffix(".hdr")))
        require(matches_b190(raw), f"{folder}: original PNG does not match B190")


def verify(scene, source, root):
    stem = "talc_PA66_" + scene
    capture = source / stem / "capture"
    dat = capture / f"REFLECTANCE_{stem}.dat"
    fields = header(dat.with_suffix(".hdr"))
    cube, _ = view(dat, fields)  # NumPy read-only memmap in (y, x, band) order
    scale = float(fields.get("reflectance scale factor", fields.get("scale factor", "0")))
    ignore = float(fields.get("data ignore value", "nan"))
    wavelengths = np.fromstring(fields["wavelength"].replace(",", " "), sep=" ")
    bands = cube.shape[2]
    require(scale > 0 and bands == wavelengths.size == 224, f"{scene}: unexpected HDR")

    files = list((root / scene).rglob("逐波段统计.csv"))
    require(len(files) == 1, f"{scene}: expected one bundle, found {len(files)}")
    folder = files[0].parent
    require({p.name for p in folder.iterdir() if p.is_file()} == FILES, f"{scene}: file set")
    verify_images(folder, cube, capture / (stem + ".raw"))
    with files[0].open(encoding="utf-8-sig", newline="") as stream:
        stats = list(csv.DictReader(stream))
    with (folder / "光谱数据.csv").open(encoding="utf-8-sig", newline="") as stream:
        titles, *matrix = csv.reader(stream)
    centers = REFERENCE[scene]
    require(len(stats) == len(centers)*bands and len(matrix) == len(centers), f"{scene}: row count")
    require(titles[0] == "行：样本（坐标/范围）；列：波长", f"{scene}: unexpected data type")
    np.testing.assert_allclose(np.asarray(titles[1:bands+1], float), wavelengths, rtol=1e-14)
    labels = titles[bands+1:]
    require(labels[:3] == ["品牌", "槽位筋度", "内容"], f"{scene}: missing metadata")
    max_mean = max_sd = 0.0
    for index, (mx, my) in enumerate(centers):
        rows = stats[index*bands:(index+1)*bands]
        line = matrix[index]
        name = f"ROI{index+1}"
        ctx = f"{scene} {name}"
        cx, cy, r = (int(rows[0][k]) for k in ("圆心x", "圆心y", "半径"))
        require(r == RADIUS and math.hypot(cx-mx, cy-my) <= MATCH_PX, f"{ctx}: center or radius")
        require(line[0] == f"{name} (cx={cx},cy={cy},r={r})", f"{ctx}: matrix label")
        geometry = (cx-r, cy-r, 2*r+1, 2*r+1, cx, cy, r)
        for b, row in enumerate(rows, 1):
            require(row["样本编号"] == name and int(row["波段号"]) == b and row["形状"] == "圆形"
                    and row["数值类型"] == "反射率" and row["读数文件"] == dat.name
                    and tuple(int(row[k]) for k in ("x", "y", "宽", "高", "圆心x", "圆心y", "半径")) == geometry
                    and [row[k] for k in labels] == line[bands+1:], f"{ctx} B{b}: identity or geometry")
        np.testing.assert_array_equal([float(row["波长"]) for row in rows], wavelengths, err_msg=ctx)

        # Inclusive pixel-center disk, built independently of the native scanline sampler.
        y, x = np.ogrid[-r:r+1, -r:r+1]
        patch = cube[cy-r:cy+r+1, cx-r:cx+r+1, :]
        data = patch[x*x + y*y <= r*r].astype(np.float64)
        data[(data == ignore) | ~np.isfinite(data)] = np.nan
        data /= scale
        count = np.isfinite(data).sum(axis=0)
        expected_mean = np.nanmean(data, axis=0)
        expected_sd = np.nanstd(data, axis=0, ddof=0)
        np.testing.assert_array_equal([int(row["有效像素数"]) for row in rows], count, err_msg=ctx)
        for values, expected, kind in [
            ([row["均值"] for row in rows], expected_mean, "mean"),
            (line[1:bands+1], expected_mean, "matrix"),
            ([row["总体标准差"] for row in rows], expected_sd, "SD"),
        ]:
            actual = np.array([float(v) if v else np.nan for v in values])
            np.testing.assert_allclose(actual, expected, atol=1e-12, rtol=1e-12, equal_nan=True,
                                       err_msg=f"{ctx}: {kind}")
            error = np.nanmax(np.abs(actual - expected))
            if kind == "SD":
                max_sd = max(max_sd, error)
            else:
                max_mean = max(max_mean, error)
    print(f"{scene} PASS: {len(centers)} ROIs, {len(stats)} band rows, max errors mean={max_mean:.3g} SD={max_sd:.3g}")
    return len(centers), len(stats), max_mean, max_sd


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("export_root", type=Path)
    args = parser.parse_args()
    folder = args.source / "zkday1_pre"
    source = folder if folder.is_dir() else args.source
    counts, rows, errors, deviations = zip(*(verify(scene, source, args.export_root) for scene in REFERENCE))
    print(f"PASS: {len(counts)} plates, {sum(counts)} ROIs, {sum(rows)} band rows, "
          f"max errors mean={max(errors):.3g} SD={max(deviations):.3g}")


if __name__ == "__main__":
    main()
