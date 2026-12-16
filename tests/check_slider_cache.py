"""Compare the displayed last-band thumbnails with the original ENVI samples."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from validate import header, view


def check(source, profile):
    report = json.loads((profile / "slider-report.json").read_text(encoding="utf-8"))
    fields = header(source)
    data, _ = view(source.with_suffix(".raw"), fields)
    assert report["layout"] == fields["interleave"].lower()
    assert report["bands"] == data.shape[2]
    assert 0 < report["atlas_bytes"] <= 16 * 1024**2
    max_error = 0
    for sweep in report["sweeps"]:
        stretch = sweep["stretch"]
        assert sweep["within_frame"] == sweep["immediate"] == sweep["events"]
        assert sweep["disk_renders_during_drag"] == 0
        with Image.open(profile / f"drag-stretch-{stretch}.png") as preview:
            actual = np.asarray(preview.convert("RGB"), dtype="int16")
        step = (data.shape[1] + actual.shape[1] - 1) // actual.shape[1]
        band = np.array(data[::step, ::step, -1], dtype="float64")
        assert band.shape == actual.shape[:2]
        valid = np.isfinite(band)
        if "data ignore value" in fields:
            valid &= band != float(fields["data ignore value"])
        valid_values = np.sort(band[valid])
        high, low = 1., 0.
        if valid_values.size:
            last = valid_values.size - 1
            low = valid_values[0 if stretch else int(.02 * last)]
            high = valid_values[last if stretch else int(.98 * last)]
            if high <= low:
                high = low + 1.
        expected = np.full(actual.shape, (0x39, 0x48, 0x5a), dtype="int16")
        expected[valid] = np.clip((band[valid] - low) * 255 / (high - low), 0, 255).astype("int16")[:, None]
        max_error = max(max_error, int(np.max(np.abs(actual - expected))))
    assert max_error <= 1, (source, max_error)
    print(f"{profile.name}: both stretches match the source pixels, maximum tone error {max_error}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("header", type=Path)
    parser.add_argument("profile", type=Path)
    args = parser.parse_args()
    check(args.header, args.profile)
