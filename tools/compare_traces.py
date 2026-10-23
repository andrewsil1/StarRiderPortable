"""Compare refresh-boundary original/C++ traces and write an evidence report."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("original", type=Path)
parser.add_argument("modern", type=Path)
parser.add_argument("--report", type=Path, required=True)
args = parser.parse_args()

def read(path):
    with path.open(newline="", encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream)
        return reader.fieldnames, list(reader)

fields, original = read(args.original)
other_fields, modern = read(args.modern)
required = {"tick", "pc", "frame", "step", "framebuffer_hash", "a", "b", "x", "y", "u", "s", "dp", "flags",
            "ram_hash", "vram_hash", "nvram_hash", "displacement", "expanded", "gate", "next_frame"}
differences = []
if set(fields or []) != required or fields != other_fields:
    differences.append({"error": "Unexpected or different trace schema"})
if len(original) != len(modern) or not original:
    differences.append({"error": "Different or empty trace lengths", "original": len(original), "modern": len(modern)})
for number, (left, right) in enumerate(zip(original, modern)):
    mismatch = {key: {"original": left.get(key), "modern": right.get(key)} for key in required
                if left.get(key) != right.get(key)}
    if mismatch:
        differences.append({"record": number, "tick": left.get("tick"), "fields": mismatch})
        break
report = {
    "matched": not differences,
    "original_records": len(original), "modern_records": len(modern),
    "fields": fields, "first_difference": differences[0] if differences else None,
    "last_record": original[-1] if original else None,
    "files": {str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in (args.original, args.modern)},
    "scope": "15000 scripted interrupt-gate ticks; state sampled at redraw boundaries. "
             "Hashes use FNV-1a 64-bit, not collision-free all-byte proofs. No decoded video/audio or wall-clock equivalence asserted."
}
command_paths = [Path(str(p) + ".commands.csv") for p in (args.original, args.modern)]
if any(p.exists() for p in command_paths):
    if not all(p.exists() for p in command_paths):
        report["matched"] = False
        report["commands"] = {"error": "Missing command sidecar"}
    else:
        left_fields, left = read(command_paths[0])
        right_fields, right = read(command_paths[1])
        command_match = left_fields == right_fields == ["tick", "pc", "value"] and left == right and bool(left)
        first = next(({"record": i, "original": a, "modern": b} for i, (a, b) in enumerate(zip(left, right)) if a != b), None)
        report["commands"] = {"matched": command_match, "original_records": len(left), "modern_records": len(right),
                              "first_difference": first,
                              "sha256": [hashlib.sha256(p.read_bytes()).hexdigest() for p in command_paths]}
        report["matched"] &= command_match
else:
    report["commands"] = {"status": "not recorded"}
args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(f"{'MATCH' if report['matched'] else 'MISMATCH'}: {len(original)} original / {len(modern)} C++ refresh records")
if differences:
    print(json.dumps(differences[0], indent=2))
if "matched" in report["commands"]:
    print("Command writes:", report["commands"])
raise SystemExit(0 if report["matched"] else 1)
