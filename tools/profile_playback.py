"""Run bounded live playback profiles, preserving workload and binary hashes."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("executable", type=Path)
parser.add_argument("assets", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
executable = args.executable.resolve()
assets = args.assets.resolve()
nvram = assets / "NVRAM-modern.bin"
if not nvram.exists():
    nvram = assets / "NVRAM.BIN"
before = hashlib.sha256(nvram.read_bytes()).hexdigest()
for label, load in (("live-baseline", 0), ("live-load", 2)):
    output = args.output / label
    output.mkdir(parents=True, exist_ok=True)
    if (output / "playback.csv").exists():
        raise FileExistsError(output / "playback.csv")
    metadata = {"cpu_workers": load, "workload": "CPU-bound Python integer operations" if load else "No added load",
                "field_limit": 2400, "presentation_rate": "60000/1001", "exe_sha256": hashlib.sha256(executable.read_bytes()).hexdigest(),
                "nvram_source": str(nvram), "nvram_sha256": before}
    (output / "workload.json").write_text(json.dumps(metadata, indent=2) + "\n")
    workers = []
    try:
        for _ in range(load):
            workers.append(subprocess.Popen([sys.executable, "-c", "while True: sum(i*i for i in range(20000))"],
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)))
        result = subprocess.run([str(executable), str(assets), "--playback-check", str((output/"playback.csv").resolve())],
                                timeout=90, capture_output=True, text=True)
        (output / "stdout.txt").write_text(result.stdout)
        (output / "stderr.txt").write_text(result.stderr)
        if result.returncode:
            raise RuntimeError(f"Playback failed: {result.returncode}: {result.stderr}")
        if hashlib.sha256(nvram.read_bytes()).hexdigest() != before:
            raise RuntimeError("NVRAM fixture changed during playback")
        print(f"{label} completed", flush=True)
    finally:
        for worker in workers:
            worker.terminate()
        for worker in workers:
            worker.wait(timeout=10)
