"""Summarize external production-core timings and native PC samples."""
import argparse
import bisect
import collections
import csv
import json
import math
import re
from pathlib import Path


def distribution(values):
    values = sorted(values)
    def percentile(p):
        index = (len(values) - 1) * p
        lo, hi = math.floor(index), math.ceil(index)
        return values[lo] + (values[hi] - values[lo]) * (index - lo)
    return {"mean": sum(values) / len(values), "p50": percentile(.5),
            "p95": percentile(.95), "p99": percentile(.99), "max": values[-1]}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--prefix", default="native-present")
    parser.add_argument("--first", type=int, default=13000)
    parser.add_argument("--count", type=int, default=3000)
    args = parser.parse_args()
    folder = args.directory
    with (folder / f"{args.prefix}.csv").open() as stream:
        rows = [{key: float(value) for key, value in row.items()} for row in csv.DictReader(stream)]
    measured = [row for row in rows if args.first <= row["field"] < args.first + args.count]
    if len(measured) != args.count:
        raise ValueError(f"Expected {args.count} measured fields, found {len(measured)}")
    budget = 1001 / 60
    stages = [key for key in measured[0] if key.endswith("_ms")]
    result = {"field_budget_ms": budget, "first_field": args.first, "count": len(measured),
              "stages_ms": {key: distribution([row[key] for row in measured]) for key in stages}}
    for row in measured:
        row["producer_ms"] = row["work_ms"] - row["present_ms"]
    result["stages_ms"]["producer_ms"] = distribution([row["producer_ms"] for row in measured])
    result["p95_producer_headroom_percent"] = 100 * (1 - result["stages_ms"]["producer_ms"]["p95"] / budget)
    result["p95_total_headroom_percent"] = 100 * (1 - result["stages_ms"]["work_ms"]["p95"] / budget)
    result["over_budget"] = {key: sum(row[key] > budget for row in measured)
                             for key in ["core_ms", "core_cpu_ms", "producer_ms", "work_ms"]}
    result["modes"] = dict(collections.Counter(int(row["mode"]) for row in measured))
    result["heats"] = dict(collections.Counter(int(row["heat"]) for row in measured))
    unprofiled = [row for row in rows if row["field"] < args.first and row["mode"] == 2]
    result["unprofiled_racing_core"] = {"fields": len(unprofiled),
        "wall_ms": distribution([row["core_ms"] for row in unprofiled]),
        "cpu_ms": distribution([row["core_cpu_ms"] for row in unprofiled]),
        "over_budget": sum(row["core_ms"] > budget for row in unprofiled)} if unprofiled else None
    result["core_by_mode_ms"] = {
        str(mode): distribution([row["core_ms"] for row in rows if row["mode"] == mode])
        for mode in sorted({row["mode"] for row in rows})}
    result["main_stage_mean_shares_percent"] = {
        key: result["stages_ms"][key]["mean"] / result["stages_ms"]["work_ms"]["mean"] * 100
        for key in stages if key not in ["work_ms", "lateness_ms", "core_cpu_ms"]}
    baseline = folder.parent / "linux-host" / "linux-gameplay-checkpoints.csv"
    reference = {int(parts[0]): parts for line in baseline.read_text().splitlines()
                 if len(parts := line.split(",")) == 10}
    checkpoint_rows = [line.split(",") for line in (folder / f"{args.prefix}.checkpoints.csv").read_text().splitlines()]
    failures = [int(parts[0]) for parts in checkpoint_rows
                if parts[:8] + [parts[8]] != reference[int(parts[0])][:8] + [reference[int(parts[0])][9]]]
    result["checkpoint_comparison"] = {"rows": len(checkpoint_rows), "all_match": not failures,
        "failed_fields": failures, "columns": "field,disc request,PC,RAM hash,overlay image hash,generated sample total"}
    symbols = []
    for line in (folder / "probe-symbols.txt").read_text().splitlines():
        match = re.match(r"^([0-9a-f]+) ([0-9a-f]+) [tTwW] (.+)$", line)
        if match:
            address, size, name = match.groups()
            symbols.append((int(address, 16), int(size, 16), name))
    symbols.sort()
    starts = [symbol[0] for symbol in symbols]
    counts = collections.Counter()
    with (folder / f"{args.prefix}.profile.csv").open() as stream:
        for row in csv.DictReader(stream):
            if row["relative_pc"] == "outside":
                counts["outside executable (shared libraries/kernel boundary)"] += int(row["samples"])
                continue
            address = int(row["relative_pc"], 16)
            index = bisect.bisect_right(starts, address) - 1
            symbol = symbols[index] if index >= 0 else (0, 0, "unknown")
            name = symbol[2] if symbol[0] <= address < symbol[0] + symbol[1] else "unknown"
            counts[name] += int(row["samples"])
    total = sum(counts.values())
    result["cpu_profile"] = {"scope": "main thread CPU time, requested 500 Hz; delivered samples reported, measured fields only",
        "samples": total, "top_functions": [{"function": name, "samples": count, "percent": count * 100 / total}
                                           for name, count in counts.most_common(25)]}
    telemetry = list(csv.DictReader((folder / "telemetry.csv").open()))
    result["telemetry"] = {
        "temperature_c": distribution([int(row["temperature_mc"]) / 1000 for row in telemetry]),
        "frequency_khz_counts": dict(collections.Counter(row["frequency_khz"] for row in telemetry)),
        "throttled_counts": dict(collections.Counter(row["throttled"] for row in telemetry))}
    (folder / f"{args.prefix}-analysis.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
