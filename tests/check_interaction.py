"""Run the mouse-wheel and selection undo checks on a small paired ENVI cube."""

import argparse
from pathlib import Path
import struct
import subprocess


def make_fixture(folder):
    folder.mkdir(parents=True, exist_ok=True)
    header = (
        "ENVI\nsamples = 12\nlines = 10\nbands = 4\n"
        "data type = 12\ninterleave = bsq\nbyte order = 0\n"
        "wavelength = {900, 1000, 1100, 1200}\nwavelength units = nm\n"
    )
    values = list(range(12 * 10 * 4))
    for stem, data, extra in (
        ("sample", values, ""),
        ("REFLECTANCE_sample", [2 * v for v in values], "reflectance scale factor = 10000\n"),
    ):
        (folder / f"{stem}.hdr").write_text(header + extra, encoding="ascii")
        (folder / f"{stem}.raw").write_bytes(struct.pack(f"<{len(data)}H", *data))
    return folder / "sample.hdr"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    source = make_fixture(out / "fixture")
    result = subprocess.run(
        [str(args.exe.resolve()), "--self-test-interaction", str(source), str(out)],
        timeout=60,
    )
    report = (out / "interaction-report.txt").read_text(encoding="utf-8")
    print(report.strip())
    if result.returncode or not report.startswith("PASS:"):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
