"""Reject accidental edits to the vendored MAME device sources at build time."""
from pathlib import Path
import argparse
import hashlib
import json
parser=argparse.ArgumentParser()
parser.add_argument("--vendor",type=Path,required=True)
parser.add_argument("--stamp",type=Path,required=True)
args=parser.parse_args()
manifest=json.loads((args.vendor/"sources.json").read_text())
for entry in manifest:
    path=args.vendor/Path(entry["path"]).name
    expected=entry.get("patched_sha256",entry["sha256"])
    if hashlib.sha256(path.read_bytes()).hexdigest().upper()!=expected:
        raise SystemExit(f"Pinned MAME device source changed: {path}")
args.stamp.parent.mkdir(parents=True,exist_ok=True)
args.stamp.write_text(manifest[0]["revision"]+"\n")
