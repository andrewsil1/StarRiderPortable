"""Compare the actual Debug SDL application's bounded replay with its reference."""
import argparse
import csv
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("metrics", type=Path)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--pcm-reference", type=Path, required=True)
    parser.add_argument("--first", type=int, default=13000)
    parser.add_argument("--count", type=int, default=3000)
    args = parser.parse_args()
    if args.first < 0 or args.count <= 0:
        parser.error("Invalid replay range")
    end = args.first + args.count
    points = [field for field in range(args.first + 1, end + 1) if field % 500 == 0]
    if not points:
        parser.error("Equivalence audit requires at least one checkpoint")
    with args.metrics.open() as stream:
        timings = list(csv.DictReader(stream))
    ordered = [int(row["field"]) for row in timings] == list(range(args.count))
    states = Path(str(args.metrics) + ".state.csv").read_text().splitlines()
    expected_states = [line for line in args.pcm_reference.read_text().splitlines()
                       if args.first < int(line.split(",")[0]) <= end]
    same_states = (states == expected_states and
                   [int(line.split(",")[0]) for line in states] == points)
    pictures = Path(str(args.metrics) + ".presentation.csv").read_text().splitlines()
    expected_pictures = [line for line in Path(str(args.reference) + ".presentation.csv").read_text().splitlines()
                         if args.first < int(line.split(",")[0]) <= end]
    same_pictures = (pictures == expected_pictures and
                     [int(line.split(",")[0]) for line in pictures] == points)
    execution = Path(str(args.metrics) + ".execution.csv").read_text().splitlines()
    samples = (end * 400400 // 12) * 48000 // 2000000
    mixed = samples - (args.first * 400400 // 12) * 48000 // 2000000
    bounded = execution == [f"{end},{samples},{mixed}"]
    result = {"first": args.first, "count": args.count, "state_checkpoints": len(states),
              "field_order_valid": ordered, "state_and_sound_pcm_identical": same_states,
              "images_and_mixed_pcm_identical": same_pictures,
              "exact_bounded_execution": bounded, "presented_sample_pairs": mixed,
              "valid": ordered and same_states and same_pictures and bounded}
    Path(str(args.metrics) + "-audit.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))
    if not result["valid"]:
        raise SystemExit("Application replay/equivalence gate failed")


if __name__ == "__main__":
    main()
