"""Score plate detections against independent, frozen camera-preview annotations.

Run python tests/check_auto_roi.py --csv detections.csv --out summary.json
Optionally pass --png-root path/to/zkday1_pre to check the original PNGs (Pillow).
CSV columns: scene,band,method,ms,id,x,y,radius. Use a single id=0 row if empty.

Centers below were visually marked on the full-resolution *color* PNGs before
looking at detection results. They refer to filled wells only, in unrotated,
zero-based pixel coordinates. The labels are approximate, not calibrated
physical measurements. Repeated bands show robustness on the same four plates,
not additional independent plates. There is no annotated radius ground truth.
"""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
from statistics import mean, median


# Fixed visual reference in physical column order, top to bottom.
COLUMN_REFERENCE = {
    "0352": [
        (285, 78), (285, 130), (285, 183), (285, 235),
        (342, 78), (342, 130), (342, 183), (341, 235),
        (398, 78), (398, 130), (398, 183), (398, 235),
    ],
    "0353": [
        (293, 78), (294, 131), (295, 183), (295, 235),
        (350, 78), (350, 131), (351, 183), (352, 235),
        (407, 78), (407, 130), (408, 182), (408, 235),
    ],
    "0354": [  # Empty right column: IDs 9–12 must not be inferred as samples.
        (296, 86), (297, 138), (297, 191), (298, 243),
        (353, 86), (353, 138), (354, 191), (354, 243),
    ],
    "0355": [
        (281, 75), (282, 127), (282, 180), (283, 232),
        (338, 75), (338, 127), (339, 180), (339, 232),
        (394, 75), (395, 127), (396, 180), (396, 232),
    ],
}
# V4.1.1 follows the sample loading order, reversing only the center column.
REFERENCE = {scene: points[:4] + points[4:8][::-1] + points[8:]
             for scene, points in COLUMN_REFERENCE.items()}
PNG_SHA256 = {
    "0352": "b00ac787c564b6ea6a7194fcea397141630972d88726adb798bdd266da5e57c0",
    "0353": "76e93604de6881d50dc40054c016945935b88750c447fb217e35c3a343a076e3",
    "0354": "c03e8c39babede56b13dbfd746b7b25357d9ad72b9184b52b243305bdd543832",
    "0355": "f5262c806c69a013480ba5f039c311ab3ea6600a944e59e88ee694ea6fc5ff72",
}
# Predeclared 5 px radius: about one fifth of a well radius. Reference centers
# are >50 px apart, so no prediction can have two valid candidate centers.
MATCH_PX = 5.0


def check_reference(root):
    """Sanity check only. Never move the annotations to fit measured edges."""
    from PIL import Image
    result = {}
    for scene, points in REFERENCE.items():
        base = "talc_PA66_" + scene
        path = root / base / (base + ".png")
        if hashlib.sha256(path.read_bytes()).hexdigest() != PNG_SHA256[scene]:
            raise ValueError(f"PNG differs from the annotation source: {path}")
        with Image.open(path) as source:
            image = source.convert("L")
        pixels = image.load()

        # On each side find the largest outward light-to-dark step across
        # four pixels. Median of eleven parallel chord midpoints per axis.
        def midpoint(x, y, dx, dy):
            def slope(offset):
                a = pixels[x + (offset - 2)*dx, y + (offset - 2)*dy]
                b = pixels[x + (offset + 2)*dx, y + (offset + 2)*dy]
                return (a - b) if offset > 0 else (b - a)
            return sum(max((s*r for r in range(17, 29)), key=slope)
                       for s in (-1, 1)) / 2

        deltas = []
        for x, y in points:
            dx = median(midpoint(x, y+i, 1, 0) for i in range(-5, 6))
            dy = median(midpoint(x+i, y, 0, 1) for i in range(-5, 6))
            deltas.append(math.hypot(dx, dy))
        result[scene] = {"mean_delta_px": mean(deltas), "max_delta_px": max(deltas)}
    return result


def read_frames(path):
    """One time per (method, scene, band). Empty frames must remain in the CSV."""
    groups = {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        fields = {"scene", "band", "method", "ms", "id", "x", "y", "radius"}
        if not fields.issubset(reader.fieldnames or ()):
            raise ValueError(f"Expected CSV columns {sorted(fields)}")
        for n, row in enumerate(reader, 2):
            scene = row["scene"].strip().zfill(4)
            band, method = int(row["band"]), int(row["method"])
            t, hole = float(row["ms"]), int(row["id"])
            if scene not in REFERENCE or band < 1 or hole < 0 or not math.isfinite(t) or t < 0:
                raise ValueError(f"Invalid scene, band, ID or time at line {n}")
            frames = groups.setdefault(method, {})
            key = (scene, band)
            if key not in frames:
                frames[key] = (t, [])
            ms, spots = frames[key]
            if ms != t:
                raise ValueError(f"Inconsistent per-frame timing at line {n}")
            if spots and (not hole or spots[0] is None):
                raise ValueError(f"id=0 must appear alone in a frame, line {n}")
            if hole == 0:
                spots.append(None)
                continue
            x, y = float(row["x"]), float(row["y"])
            if not math.isfinite(x) or not math.isfinite(y):
                raise ValueError(f"Non-finite location at line {n}")
            spots.append((hole, x, y))
    if not groups:
        raise ValueError("No frames")
    first = next(iter(groups.values()))
    if any(frames.keys() != first.keys() for frames in groups.values()):
        raise ValueError("Methods cover different scenes/bands. Check for missing id=0 rows.")
    return groups


def score_frame(scene, band, ms, spots):
    """First match by position alone. Check numbering separately, without sorting by ID."""
    points = REFERENCE[scene]
    candidates = []
    spots = [] if spots == [None] else spots
    for index, (_, x, y) in enumerate(spots):
        for expected_id, (cx, cy) in enumerate(points, 1):
            distance = math.hypot(x-cx, y-cy)
            if distance <= MATCH_PX:
                candidates.append((distance, index, expected_id))
    # Match the closest duplicate, counting the others as false detections.
    matched, used = {}, set()
    for distance, index, expected_id in sorted(candidates):
        if expected_id not in matched and index not in used:
            matched[expected_id] = (spots[index][0], distance)
            used.add(index)
    wrong = [(i, j) for i, (j, _) in matched.items() if i != j]
    return {
        "scene": scene, "band": band, "ms": ms,
        "missing_ids": [i for i in range(1, len(points)+1) if i not in matched],
        "extra_id_xy": [p for i, p in enumerate(spots) if i not in used],
        "wrong_expected_actual": wrong,
        "errors_px": [distance for _, distance in matched.values()],
    }


def summarize(frames):
    errors = sorted(e for f in frames for e in f["errors_px"])
    times = sorted(f["ms"] for f in frames)
    hits = len(errors)
    misses = sum(len(f["missing_ids"]) for f in frames)
    extras = sum(len(f["extra_id_xy"]) for f in frames)
    wrong = sum(len(f["wrong_expected_actual"]) for f in frames)
    expected = hits + misses
    return {
        "frames": len(frames), "expected": expected, "matched": hits,
        "missed": misses, "false_positives": extras, "wrong_id": wrong,
        "recall": hits / expected, "precision": hits/(hits+extras) if hits+extras else None,
        "correctly_numbered_recall": (hits-wrong)/expected,
        "perfect_frames": sum(not (f["missing_ids"] or f["extra_id_xy"] or f["wrong_expected_actual"])
                              for f in frames),
        "within_2px": sum(e <= 2 for e in errors), "within_3px": sum(e <= 3 for e in errors),
        "mean_error_px": mean(errors) if hits else None,
        "median_error_px": median(errors) if hits else None,
        "p95_error_px": errors[math.ceil(.95*hits)-1] if hits else None,
        "max_error_px": max(errors) if hits else None,
        "mean_ms": mean(times), "median_ms": median(times),
        "p95_ms": times[math.ceil(.95*len(times))-1],
    }


def evaluate(groups):
    results = {}
    for method, batch in sorted(groups.items()):
        frames = [score_frame(scene, band, *frame) for (scene, band), frame in sorted(batch.items())]
        errors = [f for f in frames if f["missing_ids"] or f["extra_id_xy"] or f["wrong_expected_actual"]]
        results[str(method)] = {
            "overall": summarize(frames),
            "by_scene": {s: summarize([f for f in frames if f["scene"] == s])
                         for s in sorted({f["scene"] for f in frames})},
            "issue_frames": errors,
        }
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--csv", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="JSON file or directory")
    parser.add_argument("--png-root", type=Path, help="Optional folder containing talc_PA66_0352 etc.")
    args = parser.parse_args()
    path = args.out if args.out.suffix.lower() == ".json" else args.out / "summary.json"
    if path.resolve() == args.csv.resolve():
        parser.error("Choose an output distinct from the input CSV")
    groups = read_frames(args.csv)
    keys = sorted(next(iter(groups.values())))
    report = {
        "source_sha256": hashlib.sha256(args.csv.read_bytes()).hexdigest(),
        "reference": "Visual centers on four color previews, x/y zero-based, ID increases down the left, up the middle, down the right.",
        "match_rule": "Nearest unique spatial match within 5 px. ID checked separately. Errors on matches only.",
        "match_px": MATCH_PX,
        "time_rule": "One recorded ms per scene/band/method. Percentiles use nearest rank.",
        "reference_xy": REFERENCE,
        "reference_png_sha256": PNG_SHA256,
        "tested_bands": {s: [b for scene, b in keys if scene == s] for s in REFERENCE},
        "methods": evaluate(groups),
    }
    if args.png_root:
        report["visual_vs_chord_centers"] = check_reference(args.png_root)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf8")
    for method, stats in report["methods"].items():
        print(method, json.dumps(stats["overall"]))
    print(path)


if __name__ == "__main__":
    main()
