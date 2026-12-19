"""Compare the Windows flour label editor against the project's original Word tables."""

import argparse
from collections import Counter
import csv
from hashlib import sha256
import json
from pathlib import Path
import subprocess
from tempfile import mkdtemp
from xml.etree import ElementTree as ET
from zipfile import ZipFile


WORD = {"w": "http://schemas.openxmlformats.org/wordprocessingml/2006/main"}
CATALOG_HEADER = ["袋号", "品牌", "种类", "原格式", "袋号加名称", "仅袋号"]
EXPORT_TAIL = ["品牌", "槽位筋度", "内容", "袋号"]
SAMPLE_MAP_HEADER = ["样本编号", *EXPORT_TAIL, "管编号"]
FIXTURE_CONTENTS = {"P1": "测试加标 5%", "ROI1": "核查面粉", "P2": "自定义内容"}
MODES = ("brand_grade", "bag_brand_grade", "bag_only")


def table_rows(table):
    """Keep the text of each whole Word cell, including text split across runs."""
    return [
        ["".join(t.text or "" for t in cell.findall(".//w:t", WORD)).strip()
         for cell in row.findall("w:tc", WORD)]
        for row in table.findall("w:tr", WORD)
    ]


def get_body(path):
    with ZipFile(path) as docx:
        return ET.fromstring(docx.read("word/document.xml")).find("w:body", WORD)


def get_reference(body):
    tables = [table_rows(table) for table in body.findall("w:tbl", WORD)]
    main, = [table for table in tables if table[0][:3] == ["袋号", "品牌", "槽位筋度"]]
    control, = [table for table in tables if table[0] == ["袋号", "品牌", "用途", "备注"]]
    trial, = [table for table in tables if table[0] == ["袋号", "品牌", "筋度", "用途"]]
    records = {}
    for bag, brand, grade, *_ in main[1:]:
        if bag in records:
            raise ValueError(f"Duplicate bag in the source: {bag}")
        records[bag] = (brand, grade)
    id_set = {f"{n:02d}{grade}" for n in range(1, 21) for grade in "HML"}
    if records.keys() != id_set:
        raise ValueError(f"Word table bag IDs differ: {sorted(records.keys() ^ id_set)}")
    for bag, brand, grade, _ in trial[1:]:
        if records.get(bag) != (brand, grade):
            raise ValueError(f"Pretrial table conflicts with the main table for bag {bag}")
    [[bag, brand, _, note]] = control[1:]
    if bag != "K61" or "不限筋度" not in note:
        raise ValueError("The K61 check sample or its grade note is missing")
    records[bag] = (brand, "不限筋度")
    return records


def read_csv(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        return list(csv.reader(file))


class Checks:
    def __init__(self):
        self.results = []

    def equal(self, name, actual, expected):
        result = {"name": name, "passed": actual == expected}
        if not result["passed"]:
            result.update(actual=actual, expected=expected)
        self.results.append(result)

    def category_counts(self):
        return dict(Counter(result["name"].split(".", 1)[0] for result in self.results if result["passed"]))


def compare_catalog(check, reference, path):
    header, *rows = read_csv(path)
    check.equal("catalog.header", header, CATALOG_HEADER)
    check.equal("catalog.column_count", [len(row) for row in rows], [len(header)] * len(reference))
    check.equal("catalog.all_bag_ids", sorted(row[0] for row in rows), sorted(reference))
    catalog = {row[0]: row[1:] for row in rows}
    for bag, (brand, grade) in reference.items():
        actual = catalog.get(bag, [])
        name = brand + grade
        check.equal(f"mapping.{bag}", actual[:2], [brand, grade])
        expected_modes = (name, f"{bag} {name}", bag)
        for i, (mode, expected) in enumerate(zip(MODES, expected_modes), start=2):
            check.equal(f"{mode}.{bag}", actual[i:i + 1], [expected])


def get_tubes(tables):
    tubes = {}
    for header, *rows in tables:
        if {"管编码", "袋号", "内容"}.issubset(header):
            for values in rows:
                record = dict(zip(header, values))
                number = record["管编码"]
                if number in tubes:
                    raise ValueError(f"Duplicate tube in the source: {number}")
                tubes[number] = record["袋号"], record["内容"]
    return tubes


def get_content_reference(body):
    tables = [table_rows(table) for table in body.findall("w:tbl", WORD)]
    tubes = get_tubes(tables)
    card_tubes = {
        code
        for holes, *rows in tables if holes[0] == "孔位"
        for row in rows if row[0] == "管编码"
        for code in row[1:]
    }
    return {tubes[code][1] for code in card_tubes.intersection(tubes)}


def get_pl01(body, reference):
    tables = [table_rows(table) for table in body.findall("w:tbl", WORD)]
    tubes = get_tubes(tables)

    plate, = [
        row for header, *rows in tables
        if header[:2] == ["板号", "类型"]
        for row in rows if row[0] == "PL01"
    ]
    check_holes = {int(pos) for pos in plate[4].split("、")}
    heading = next(
        index for index, child in enumerate(body)
        if "".join(t.text or "" for t in child.findall(".//w:t", WORD)).startswith("板 PL01（")
    )
    holes, codes = table_rows(body[heading + 1])
    if holes != ["孔位", *(str(pos) for pos in range(1, 13))] or codes[0] != "管编码":
        raise ValueError("Invalid source holes for PL01")

    samples = {}
    for pos, code in enumerate(codes[1:], start=1):
        if pos in check_holes and code.startswith("K-"):
            bag, content = "K61", "核查面粉"
        else:
            bag, content = tubes[code]
        brand, grade = reference[bag]
        samples[f"ROI{pos}"] = [brand, grade, content, bag, code]
    return samples


def compare_pl01(check, expected, path):
    header, *rows = read_csv(path)
    check.equal("pl01.header", header, SAMPLE_MAP_HEADER)
    check.equal("pl01.ordered_holes", [row[0] for row in rows], list(expected))
    by_id = {row[0]: row[1:] for row in rows}
    for key, values in expected.items():
        check.equal(f"pl01.{key}", by_id.get(key), values)


def compare_contents(check, expected, path):
    header, *rows = read_csv(path)
    check.equal("content.header", header, ["内容"])
    check.equal("content.column_count", [len(row) for row in rows], [1] * len(expected))
    check.equal("content.exact_unique_values", sorted(row[0] for row in rows), sorted(expected))


def compare_exports(check, reference, run):
    matrix_from_original_mode = None
    for mode_index, mode in enumerate(MODES):
        matrix = read_csv(run / f"labels-export-{mode_index}.csv")
        header, *rows = matrix
        check.equal(f"export.{mode}.header_tail", header[-4:], EXPORT_TAIL)
        check.equal(f"export.{mode}.row_widths", [len(row) for row in rows], [len(header)] * len(rows))
        by_id = {row[0].split(" ", 1)[0]: row for row in rows}
        expected_ids = {"P1", "P2", "ROI1"}
        check.equal(f"export.{mode}.sample_ids", sorted(expected_ids.intersection(by_id)), sorted(expected_ids))
        check.equal(f"export.{mode}.unique_ids", len(by_id), len(rows))
        for key, bag in (("P1", "01H"), ("ROI1", "K61")):
            row = by_id.get(key, [""] * 5)
            check.equal(f"export.{mode}.{key}.mapped", row[-4:-2], list(reference[bag]))
            check.equal(f"export.{mode}.{key}.bag", row[-1], bag)
            check.equal(f"export.{mode}.{key}.content", row[-2], FIXTURE_CONTENTS[key])
        manual = by_id.get("P2", [""] * 5)
        check.equal(f"export.{mode}.manual.bag", manual[-1], "")
        check.equal(f"export.{mode}.manual.brand_and_grade", bool(manual[-4] and manual[-3]), True)
        check.equal(f"export.{mode}.manual.content", manual[-2], FIXTURE_CONTENTS["P2"])
        snv_header, *snv_rows = read_csv(run / f"labels-snv-{mode_index}.csv")
        check.equal(f"export.{mode}.snv.header_tail", snv_header[-4:], EXPORT_TAIL)
        check.equal(f"export.{mode}.snv.sample_metadata",
                    [[row[0], *row[-4:]] for row in snv_rows],
                    [[row[0], *row[-4:]] for row in rows])
        with (run / f"labels-stats-{mode_index}.csv").open(encoding="utf-8-sig", newline="") as file:
            stats = list(csv.DictReader(file))
        for key, content in FIXTURE_CONTENTS.items():
            stats_rows = [row for row in stats if row["样本编号"] == key]
            check.equal(f"export.{mode}.stats.{key}.content",
                        sorted({row["内容"] for row in stats_rows}), [content])
        if matrix_from_original_mode is None:
            matrix_from_original_mode = matrix
        else:
            check.equal(f"export.{mode}.matches_original_matrix", matrix, matrix_from_original_mode)


def verify(exe, docx, out, sample_map=None):
    body = get_body(docx)
    reference = get_reference(body)
    out.mkdir(parents=True, exist_ok=True)
    run = Path(mkdtemp(prefix="run-", dir=out.resolve()))
    command = [str(exe.resolve()), "--self-test-labels", str(run)]
    if sample_map is not None:
        command.append(str(sample_map.resolve()))
    result = subprocess.run(command, timeout=120)
    if result.returncode:
        print(f"Native test exit code {result.returncode}. Results directory: {run}", flush=True)
        for error_report in sorted(run.glob("*error*")):
            print(error_report.read_text(encoding="utf-8", errors="replace"), flush=True)
        return False
    native = json.loads((run / "checks.json").read_text(encoding="utf-8-sig"))
    checks = Checks()
    checks.equal("native.reported_count", native["count"], len(native["checks"]))
    checks.equal("native.nonempty", bool(native["checks"]), True)
    compare_catalog(checks, reference, run / "label-catalog.csv")
    compare_exports(checks, reference, run)
    if (run / "content-catalog.csv").is_file():
        compare_contents(checks, get_content_reference(body), run / "content-catalog.csv")
    if sample_map is not None:
        compare_pl01(checks, get_pl01(body, reference), sample_map)
    failed = [item for item in checks.results if not item["passed"]]
    result = {
        "status": "PASS" if not failed else "FAIL",
        "exe": str(exe.resolve()),
        "exe_sha256": sha256(exe.read_bytes()).hexdigest(),
        "docx": docx.name,
        "docx_sha256": sha256(docx.read_bytes()).hexdigest(),
        "source_bags": len(reference),
        "native_checks_passed": native["count"],
        "external_checks_passed": len(checks.results) - len(failed),
        "external_checks_failed": len(failed),
        "external_checks_by_category": checks.category_counts(),
        "native_checks": native["checks"],
        "external_checks": checks.results,
    }
    path = run / "flour-label-report.json"
    path.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"{result['status']} {exe.name}: {result['external_checks_passed']} external "
          f"checks and {native['count']} native checks passed. Report: {path}", flush=True)
    for failure in failed:
        print(failure, flush=True)
    return not failed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--docx", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--sample-map", type=Path, help="also compare a PL01 sample map against Word")
    args = parser.parse_args()
    raise SystemExit(0 if verify(args.exe, args.docx, args.out, args.sample_map) else 1)


if __name__ == "__main__":
    main()
