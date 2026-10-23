"""Audit field delivery and both actors of the bounded native field pipeline."""
import argparse
import csv
import json
import re
from pathlib import Path
from compare_core_performance import distribution


def rows(prefix):
    with Path(str(prefix) + ".csv").open() as stream:
        return list(csv.DictReader(stream))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("prefix", type=Path)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--pcm-reference", type=Path, required=True)
    parser.add_argument("--presentation-reference", type=Path)
    parser.add_argument("--first", type=int, default=13000)
    parser.add_argument("--count", type=int, default=3000)
    args = parser.parse_args()
    end = args.first + args.count
    if args.first < 0 or args.count <= 0:
        parser.error("Invalid measurement range")
    actual, reference = rows(args.prefix), rows(args.baseline)
    if [int(row["field"]) for row in actual] != list(range(end)):
        raise ValueError("Missing, repeated or reordered output fields")
    reference = reference[:end]
    keys = ("field", "mode", "heat", "frame", "step")
    same_workload = len(reference) == len(actual) and all(
        tuple(x[k] for k in keys) == tuple(y[k] for k in keys) for x, y in zip(actual, reference))
    measured = actual[args.first:end]
    budget = 1001 / 60
    stages = {key: distribution([float(row[key]) for row in measured])
              for key in measured[0] if key.endswith("_ms")}
    stages["foreground_without_handoff_ms"] = distribution(
        [float(row["work_ms"]) - float(row["producer_wait_ms"]) for row in measured])
    over = {key: sum(float(row[key]) > budget for row in measured)
            for key in ("core_ms", "producer_job_ms", "work_ms")}
    over["either_actor"] = sum(max(float(row["producer_job_ms"]), float(row["work_ms"])) > budget
                               for row in measured)
    checkpoints = Path(str(args.prefix) + ".checkpoints.csv").read_text().splitlines()
    expected = Path(str(args.baseline) + ".checkpoints.csv").read_text().splitlines()[:end // 500]
    pcm = Path(str(args.prefix) + ".pcm.csv").read_text().splitlines()
    pcm_reference = args.pcm_reference.read_text().splitlines()[:end // 500]
    same_checkpoints = checkpoints == expected and len(checkpoints) == end // 500
    same_pcm = pcm == pcm_reference and len(pcm) == end // 500
    log = Path(str(args.prefix) + ".log").read_text()
    complete = re.findall(r"complete fields=(\d+) submitted=(\d+) consumed=(\d+) rebases=(\d+) "
                          r"measured_wall_ms=([\d.]+) samples=(\d+) sound_cycles=(\d+)", log)
    if len(complete) != 1:
        raise ValueError("Missing or ambiguous terminal completion record")
    fields, submitted, consumed, rebases, wall, samples, cycles = complete[0]
    ticks = end * 400400
    delivery = (int(fields) == end and int(submitted) == args.count and int(consumed) == args.count
                and int(cycles) == ticks // 12 and int(samples) == (ticks // 12) * 48000 // 2000000)
    preparation = re.findall(r"preparation_submitted=(\d+) mixed_samples=(\d+)", log)
    if preparation:
        if len(preparation) != 1:
            raise ValueError("Ambiguous preparation completion record")
        prepared, mixed_samples = map(int, preparation[0])
        warm_samples = (args.first * 400400 // 12) * 48000 // 2000000
        delivery &= prepared == args.count and mixed_samples == int(samples) - warm_samples
    staged = bool(re.search(r"\bpipeline=2\b", log))
    same_presentation = None
    if args.presentation_reference:
        pictures = Path(str(args.prefix) + ".presentation.csv").read_text().splitlines()
        expected_pictures = Path(str(args.presentation_reference) + ".presentation.csv").read_text().splitlines()
        points = [field for field in range(args.first + 1, end + 1) if field % 500 == 0]
        same_presentation = (pictures == expected_pictures and len(pictures) == len(points)
                             and bool(points) and [int(line.split(",")[0]) for line in pictures] == points)
    if staged and same_presentation is None:
        raise ValueError("Staged capacity requires a serial presentation/PCM reference")
    evidence_valid = same_workload and same_checkpoints and same_pcm and delivery
    if same_presentation is not None:
        evidence_valid &= same_presentation
    late = sum(float(row["lateness_ms"]) > 0 for row in measured)
    result = {
        "field_budget_ms": budget, "first": args.first, "count": args.count,
        "timing_scope": "core includes snapshot; producer job also includes PCM hashing/checkpoints; "
                        "work is foreground including handoff wait, media and SDL; concurrent times are not additive",
        "stages_ms": stages, "over_budget": over,
        "late_ready_fields": late, "ready_by_deadline_percent": 100 * (1 - late / args.count),
        "submitted": int(submitted), "consumed": int(consumed), "deadline_rebases": int(rebases),
        "measured_wall_ms": float(wall), "target_wall_ms": args.count * budget,
        "checkpoints": len(checkpoints), "checkpoints_identical": same_checkpoints,
        "pcm_checkpoints_identical": same_pcm, "workload_identical": same_workload,
        "delivery_and_cycle_counts_valid": delivery,
        "p95_both_actor_budget_met": evidence_valid and over["either_actor"] <= args.count * .05,
        "p95_ready_deadline_met": evidence_valid and late <= args.count * .05,
        "zero_rebases": int(rebases) == 0,
    }
    if same_presentation is not None:
        result["presentation_and_mixed_pcm_identical"] = same_presentation
    if "preparation_job_ms" in measured[0]:
        actor_keys = ("producer_job_ms", "preparation_job_ms", "work_ms")
        all_over = sum(max(float(row[key]) for key in actor_keys) > budget for row in measured)
        result["over_budget"]["any_actor"] = all_over
        result["p95_all_actor_budget_met"] = evidence_valid and all_over <= args.count * .05
        result["timing_scope"] += (
            "; preparation includes its core-result wait and media/image work; "
            "staged foreground handoff waits for preparation; audio_ms is device submission")
    pacing = re.findall(r"startup_primings=(\d+) steady_wall_ms=([\d.]+)", log)
    if pacing:
        if len(pacing) != 1:
            raise ValueError("Ambiguous pacing completion record")
        primings, steady_wall = pacing[0]
        if int(primings) != 1:
            raise ValueError("Expected exactly one first-output pacing epoch")
        result.update(startup_primings=int(primings), steady_wall_ms=float(steady_wall),
                      steady_target_wall_ms=(args.count - 1) * budget,
                      steady_drift_ms=float(steady_wall) - (args.count - 1) * budget)
    if "service_ms" in measured[0]:
        service_over = sum(max(float(row["producer_job_ms"]), float(row["service_ms"])) > budget
                           for row in measured)
        result["timing_scope"] += (
            "; service subtracts wall-minus-thread-CPU time inside audio-submit and present calls "
            "only; this includes preemption in those calls and is an estimate, not a scanout measurement")
        result["over_budget"]["either_actor_excluding_output_wait_estimate"] = service_over
        result["p95_service_budget_met_estimate"] = evidence_valid and service_over <= args.count * .05
        if "preparation_job_ms" in measured[0]:
            all_service_over = sum(max(float(row[key]) for key in
                ("producer_job_ms", "preparation_job_ms", "service_ms")) > budget for row in measured)
            result["over_budget"]["any_actor_excluding_output_wait_estimate"] = all_service_over
            result["p95_all_actor_service_budget_met_estimate"] = evidence_valid and all_service_over <= args.count * .05
    Path(str(args.prefix) + "-analysis.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    if not evidence_valid:
        raise SystemExit("Replay equivalence or field-delivery gate failed")


if __name__ == "__main__":
    main()
