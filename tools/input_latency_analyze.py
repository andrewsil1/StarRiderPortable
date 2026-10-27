"""Join field-associated input-sampling timestamps to Windows Present telemetry.

All durations start at software acquisition, not physical actuation. Present
return is an API boundary, not a claim about scanout or visible response.
Metadata completeness alone does not establish capture capability: a matching
pixel_hash is evidence only when the producer actually captured pixels.
"""
import argparse
import csv
import json
import math
from pathlib import Path


def percentile(values, fraction):
    ordered = sorted(values)
    if not ordered:
        return None
    index = (len(ordered)-1)*fraction
    low = math.floor(index)
    high = math.ceil(index)
    return ordered[low]+(ordered[high]-ordered[low])*(index-low)


def distribution(values):
    return {"count": len(values), "median_ms": percentile(values, .5),
            "p95_ms": percentile(values, .95), "maximum_ms": max(values) if values else None}


def rows(file):
    with file.open(newline="") as stream:
        result = list(csv.DictReader(stream))
    for row in result:
        row["field"] = int(row["field"])
    return result


def analyze(prefix, discard=60):
    metadata = json.loads(prefix.read_text())
    frequency = metadata["qpc_frequency"]
    if frequency <= 0:
        raise ValueError("Invalid QPC frequency")
    inputs = rows(Path(str(prefix)+".latency.csv"))
    presents = rows(Path(str(prefix)+".presents.csv"))
    if len({row["field"] for row in inputs}) != len(inputs):
        raise ValueError("Duplicate input field ID")
    if len({row["field"] for row in presents}) != len(presents):
        raise ValueError("Duplicate presented field ID")
    by_field = {int(row["field"]): row for row in presents}
    selected = inputs[discard:]
    metrics = {key: [] for key in ("sampling", "worker_dispatch", "core_compute", "prepared_to_enqueue",
                                  "sample_to_enqueue", "enqueue_to_renderer", "render_and_present", "sample_to_present_return")}
    matched = 0
    for row in selected:
        field = int(row["field"])
        values = [int(row[key]) for key in ("sample_begin_qpc", "sample_qpc", "compute_begin_qpc", "compute_end_qpc",
                                           "enqueue_begin_qpc", "enqueue_end_qpc")]
        if not all(value > 0 for value in values) or values != sorted(values):
            raise ValueError(f"Invalid input/worker/enqueue ordering for field {field}")
        acquired, sample, began, ended, enqueue, enqueued = values
        for key, duration in (("sampling", sample-acquired), ("worker_dispatch", began-sample),
                              ("core_compute", ended-began), ("prepared_to_enqueue", enqueue-ended),
                              ("sample_to_enqueue", enqueue-sample)):
            metrics[key].append(duration*1000/frequency)
        if field not in by_field:
            continue
        present = by_field[field]
        called, returned = int(present["begin_qpc"]), int(present["return_qpc"])
        # The consumer may start after push releases its lock but before the
        # producer records enqueue return; asynchronous overlap is legitimate.
        if called < enqueue or returned < called:
            raise ValueError(f"Invalid presentation ordering for field {field}")
        matched += 1
        for key, duration in (("enqueue_to_renderer", called-enqueue), ("render_and_present", returned-called),
                              ("sample_to_present_return", returned-sample)):
            metrics[key].append(duration*1000/frequency)
    return {"fields": len(inputs), "discarded_initial_fields": discard, "matched_presents": matched,
            "metrics": {key: distribution(value) for key, value in metrics.items()},
            "boundary": "software controls acquisition to Present API return; device actuation and photons are not measured",
            "run": metadata}


def compare(baseline, candidate, discard=60):
    first, second = analyze(baseline, discard), analyze(candidate, discard)
    names = ("fields", "request_hash", "pcm_hash", "pixel_hash", "ram_hash", "vram_hash", "nvram_hash",
             "cycles", "sound_cycles", "rendered_samples")
    missing = {label: [key for key in names if run.get(key) is None]
               for label, run in (("baseline", first["run"]), ("candidate", second["run"]))}
    known = [key for key in names if key not in missing["baseline"] and key not in missing["candidate"]]
    differences = {key: [first["run"][key], second["run"][key]] for key in known
                   if first["run"][key] != second["run"][key]}
    a, b = rows(Path(str(baseline)+".latency.csv")), rows(Path(str(candidate)+".latency.csv"))
    if len(a) != len(b):
        differences["input_row_count"] = [len(a), len(b)]
    changed = [x["field"] for x, y in zip(a, b) if any(x[key] != y[key] for key in ("field", "input_mask", "lateral_q8"))]
    if changed:
        differences["input_or_position_fields"] = changed
    return {"baseline": first, "candidate": second, "emulated_differences": differences,
            "compared_equivalence_metadata": known, "missing_equivalence_metadata": missing,
            "equivalence_metadata_complete": not any(missing.values())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--discard", type=int, default=60)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.discard < 0:
        parser.error("--discard must be nonnegative")
    result = compare(args.baseline, args.candidate, args.discard) if args.candidate else analyze(args.baseline, args.discard)
    output = json.dumps(result, indent=2)+"\n"
    if args.output:
        args.output.write_text(output)
    else:
        print(output, end="")


if __name__ == "__main__":
    main()
