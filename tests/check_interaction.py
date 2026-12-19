"""Check interaction, circular sampling, and normal and SNV exports on paired ENVI cubes."""

import argparse
import csv
import math
from pathlib import Path
from statistics import fmean, pstdev, stdev
import struct
import subprocess
from tempfile import mkdtemp


WIDTH, HEIGHT, BANDS = 144, 100, 4
INVALID = (102, 55)


def value(x, y, band):
    return x + 9 * y + 1000 * band


def make_fixture(folder, layout):
    folder.mkdir(parents=True, exist_ok=True)
    header = (
        f"ENVI\nsamples = {WIDTH}\nlines = {HEIGHT}\nbands = {BANDS}\n"
        f"data type = 12\ninterleave = {layout}\nbyte order = 0\n"
        "wavelength = {900, 1000, 1100, 1200}\nwavelength units = nm\n"
        "data ignore value = 65535\n"
    )
    pixels = range(WIDTH)
    lines = range(HEIGHT)
    bands = range(BANDS)
    coordinates = {
        "bsq": [(x, y, b) for b in bands for y in lines for x in pixels],
        "bil": [(x, y, b) for y in lines for b in bands for x in pixels],
        "bip": [(x, y, b) for y in lines for x in pixels for b in bands],
    }[layout]
    for stem, multiplier, extra in (
        ("sample", 1, ""),
        ("REFLECTANCE_sample", 2, "reflectance scale factor = 10000\n"),
    ):
        data = [65535 if (x, y) == INVALID else multiplier * value(x, y, b)
                for x, y, b in coordinates]
        (folder / f"{stem}.hdr").write_text(header + extra, encoding="ascii")
        (folder / f"{stem}.raw").write_bytes(struct.pack(f"<{len(data)}H", *data))
    return folder / "sample.hdr"


def verify_outputs(out):
    first = out / "sample_光谱数据"
    second = out / "sample_光谱数据_2"
    expected = {"光谱数据.csv", "逐波段统计.csv", "光谱曲线.png", "选点标注图.png", "原图.png"}
    assert {item.name for item in first.iterdir()} == expected
    assert {item.name for item in second.iterdir()} == expected
    assert all((first / name).read_bytes() == (second / name).read_bytes() for name in expected)
    background = out / "后台" / first.name
    assert {item.name for item in background.iterdir()} == expected
    assert all((first / name).read_bytes() == (background / name).read_bytes() for name in expected)
    with (first / "逐波段统计.csv").open(encoding="utf-8-sig", newline="") as file:
        rows = list(csv.DictReader(file))
    with (first / "光谱数据.csv").open(encoding="utf-8-sig", newline="") as file:
        matrix = list(csv.reader(file))
    assert matrix[0][-3:] == ["品牌", "槽位筋度", "内容"]
    assert len(rows) == 3 * BANDS and len(matrix) == 4
    areas = [
        [(15, 20)],
        [(x, y) for y in range(53, 62) for x in range(38, 47)],
        [(x, y) for y in range(43, 68) for x in range(88, 113)
         if (x - 100) ** 2 + (y - 55) ** 2 <= 12 ** 2 and (x, y) != INVALID],
    ]
    assert matrix[3][0] == "ROI2 (cx=100,cy=55,r=12)"
    for i, area in enumerate(areas):
        for band in range(BANDS):
            data = [value(x, y, band) * 2 / 10000 for x, y in area]
            row = rows[i * BANDS + band]
            assert row["形状"] == ("点", "矩形", "圆形")[i]
            assert row["品牌"] == ("金龙鱼", "海禾", "山谷")[i]
            assert row["槽位筋度"] == ("低筋", "中筋", "高筋")[i]
            assert row["内容"] == ("10", "1", "2.5")[i]
            assert row["读数文件"] == "REFLECTANCE_sample.raw"
            assert int(row["有效像素数"]) == len(data)
            assert math.isclose(float(row["均值"]), fmean(data), abs_tol=1e-12)
            assert math.isclose(float(row["总体标准差"]), pstdev(data), abs_tol=1e-12)
            assert math.isclose(float(matrix[i + 1][band + 1]), fmean(data), abs_tol=1e-12)
    def dimensions(name):
        png = (first / name).read_bytes()
        assert png[:8] == b"\x89PNG\r\n\x1a\n"
        return struct.unpack(">II", png[16:24])

    assert dimensions("选点标注图.png") == dimensions("原图.png") == (WIDTH, HEIGHT)
    assert dimensions("光谱曲线.png")[0] > WIDTH
    assert (first / "选点标注图.png").read_bytes() != (first / "原图.png").read_bytes()

    capacity = out / "容量测试" / first.name
    with (capacity / "光谱数据.csv").open(encoding="utf-8-sig", newline="") as file:
        all_points = list(csv.reader(file))
    assert len(all_points) == 21
    assert [row[0].split()[0] for row in all_points[1:]] == [f"P{i}" for i in range(1, 21)]
    assert all_points[1][-1] == "12" and all_points[-1][-1] == "20"

    processed = out / "预处理" / first.name
    assert {item.name for item in processed.iterdir()} == expected | {"光谱数据_SNV.csv", "光谱曲线_SNV.png"}
    assert all((first / name).read_bytes() == (processed / name).read_bytes() for name in expected)
    with (processed / "光谱数据_SNV.csv").open(encoding="utf-8-sig", newline="") as file:
        snv_matrix = list(csv.reader(file))
    assert "SNV" in snv_matrix[0][0] and snv_matrix[0][1:] == matrix[0][1:]
    assert len(snv_matrix) == len(matrix)
    for original, snv in zip(matrix[1:], snv_matrix[1:]):
        values = [float(value) for value in original[1:1 + BANDS]]
        assert original[0] == snv[0] and original[-3:] == snv[-3:]
        mean, deviation = fmean(values), stdev(values)
        for band, reading in enumerate(values):
            assert math.isclose(float(snv[band + 1]), (reading - mean) / deviation, abs_tol=1e-12)
    assert (processed / "光谱曲线_SNV.png").read_bytes() != (first / "光谱曲线.png").read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    run = Path(mkdtemp(prefix="run-", dir=args.out.resolve()))
    for layout in ("bsq", "bil", "bip"):
        out = run / layout
        source = make_fixture(out / "fixture", layout)
        result = subprocess.run(
            [str(args.exe.resolve()), "--self-test-interaction", str(source), str(out)],
            timeout=60,
        )
        report = (out / "interaction-report.txt").read_text(encoding="utf-8")
        print(layout, report.strip())
        if result.returncode or not report.startswith("PASS:"):
            raise SystemExit(1)
        verify_outputs(out)
    print("Exported files verified at", run)


if __name__ == "__main__":
    main()
