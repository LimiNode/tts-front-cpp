"""Aggregate research CSVs, not a normalization oracle. Python stdlib only."""

import argparse
import csv
import hashlib
import math
import statistics
from collections import defaultdict
from pathlib import Path


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as source:
        return list(csv.DictReader(source))


def percentile(values, fraction):
    ordered = sorted(values)
    return ordered[math.ceil(len(ordered) * fraction) - 1]


def write(path, rows):
    assert rows, path
    with path.open("w", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def analyze(root, destination):
    manifest = root / "SHA256.csv"
    if manifest.exists():
        for item in read(manifest):
            digest = hashlib.sha256((root / item["File"]).read_bytes()).hexdigest()
            assert digest.upper() == item["SHA256"].upper(), item["File"]
    destination.mkdir(parents=True, exist_ok=True)
    pooled = defaultdict(list)
    summaries = defaultdict(list)
    combined = []
    for path in sorted(root.glob("*-r*-calls.csv")):
        version, round_id, _ = path.name.split("-", 2)
        rows = read(path)
        assert len(rows) == 125, (path, len(rows))
        assert len({(r["phase"], r["workload"], r["mode"]) for r in rows}) == 125
        for row in rows:
            key = version, row["phase"], row["workload"], row["mode"]
            summaries[key].append(row)
            combined.append(dict(version=version, round=round_id, **row))
        raw_path = root / f"{version}-{round_id}-raw.csv"
        for row in read(raw_path):
            pooled[(version, row["phase"], row["workload"], row["mode"])].append(float(row["us"]))
    write(destination / "rounds.csv", combined)
    aggregates = []
    for key, rows in sorted(summaries.items()):
        values = pooled[key]
        assert len(values) == sum(int(r["samples"]) for r in rows)
        version, phase, workload, mode = key
        medians = [float(r["median_us"]) for r in rows]
        aggregates.append(dict(
            version=version, phase=phase, workload=workload, mode=mode,
            input_bytes=rows[0]["input_bytes"], samples=len(values),
            median_us=percentile(values, .5), p95_us=percentile(values, .95),
            p99_us=percentile(values, .99), min_round_median_us=min(medians),
            max_round_median_us=max(medians),
            median_loop_calls_s=statistics.median(float(r["loop_calls_s"]) for r in rows),
        ))
    write(destination / "pooled.csv", aggregates)
    ratios = []
    for row in aggregates:
        if row["version"] != "v027":
            continue
        for base in ("v026", "pre027"):
            baseline = next(r for r in aggregates if r["version"] == base and
                            (r["phase"], r["workload"], r["mode"]) ==
                            (row["phase"], row["workload"], row["mode"]))
            ratios.append(dict(
                baseline=base, phase=row["phase"], workload=row["workload"], mode=row["mode"],
                base_median_us=baseline["median_us"], v027_median_us=row["median_us"],
                delta_us=row["median_us"] - baseline["median_us"],
                ratio=row["median_us"] / baseline["median_us"],
                round_ranges_separate=(row["min_round_median_us"] > baseline["max_round_median_us"] or
                                       row["max_round_median_us"] < baseline["min_round_median_us"]),
            ))
    for pattern, filename in (("*-r*-allocations.csv", "allocations.csv"),
                              ("*-r*-kernels.csv", "kernels.csv"),
                              ("*-cold*.csv", "cold.csv"),
                              ("*-r*-onnx.csv", "onnx.csv")):
        rows = []
        for path in sorted(root.glob(pattern)):
            # kernel allocation rows have their own phase names, retained verbatim.
            for row in read(path):
                rows.append(dict(file=path.name, version=path.name.split("-")[0], **row))
        if rows:
            write(destination / filename, rows)
            if filename == "cold.csv":
                groups = defaultdict(list)
                for row in rows:
                    groups[(row["version"], row["phase"], row["workload"], row["mode"])].append(float(row["median_us"]))
                write(destination / "cold-summary.csv", [dict(
                    version=key[0], phase=key[1], workload=key[2], mode=key[3], samples=len(values),
                    median_us=percentile(values, .5), p95_us=percentile(values, .95),
                    p99_us=percentile(values, .99), min_us=min(values), max_us=max(values))
                    for key, values in sorted(groups.items())])
    onnx_samples = defaultdict(list)
    for path in sorted(root.glob("*-r*-onnx-raw.csv")):
        version = path.name.split("-")[0]
        for row in read(path):
            onnx_samples[(version, row["phase"], row["mode"])].append(float(row["us"]))
    for path in sorted(root.glob("*-r*-onnx.csv")):
        version = path.name.split("-")[0]
        for row in read(path):
            if row["phase"] == "model_load":
                onnx_samples[(version, row["phase"], row["mode"])].append(float(row["median_us"]))
    if onnx_samples:
        write(destination / "onnx-pooled.csv", [dict(
            version=key[0], phase=key[1], mode=key[2], samples=len(values),
            median_us=percentile(values, .5), p95_us=percentile(values, .95),
            p99_us=percentile(values, .99), min_us=min(values), max_us=max(values))
            for key, values in sorted(onnx_samples.items())])
    session_samples = defaultdict(list)
    for path in sorted(root.glob("session-r*-raw.csv")):
        for row in read(path):
            session_samples[row["model"]].append(float(row["us"]))
    if session_samples:
        write(destination / "session-pooled.csv", [dict(
            model=model, samples=len(values), median_us=percentile(values, .5),
            p95_us=percentile(values, .95), p99_us=percentile(values, .99))
            for model, values in sorted(session_samples.items())])
    snapshots = {v: {(r["workload"], r["mode"]): r for r in read(root / f"{v}-outputs.csv")}
                 for v in ("v026", "pre027", "v027")}
    differences = []
    for base in ("v026", "pre027"):
        assert len(snapshots[base]) == len(snapshots["v027"]) == 124
        for key, current in snapshots["v027"].items():
            previous = snapshots[base][key]
            for field in ("input", "normalized", "pronunciation", "ordered_diagnostics", "words", "replacements"):
                if current[field] != previous[field]:
                    differences.append(dict(baseline=base, workload=key[0], mode=key[1], field=field,
                                            old=previous[field], new=current[field]))
    for row in ratios:
        key = row["workload"], row["mode"]
        row["observed_output_equal"] = (row["phase"] == "constructor" or
                                         snapshots[row["baseline"]][key] == snapshots["v027"][key])
    write(destination / "comparisons.csv", ratios)
    if differences:
        write(destination / "output-differences.csv", differences)
    print(f"{len(aggregates)} aggregate rows; {len(differences)} output-field differences")
    for row in ratios:
        if row["baseline"] == "pre027" and row["workload"] in ("ru_short", "en_short", "length_64"):
            print(row)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    assert percentile([4, 1, 2, 3], .5) == 2
    assert percentile([4, 1, 2, 3], .99) == 4
    analyze(args.root, args.destination)
