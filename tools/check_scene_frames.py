"""Compare FFmpeg runtime scene captures with FFmpeg's source AVI frames.

This validates sampled frame correspondence across different codecs/decoders;
it does not exercise the original VfW codec. Static neighboring frames may be
indistinguishable and are reported without claiming unique frame identification.
"""
import argparse
import json
from pathlib import Path
import subprocess
import numpy as np
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("source", type=Path)
parser.add_argument("captures", type=Path)
args = parser.parse_args()
targets = sorted(int(p.stem.split("-")[1]) for p in args.captures.glob("frame-*.ppm"))
if not targets:
    raise SystemExit("No scene captures")
reference = args.captures / "source-ffmpeg"
reference.mkdir(exist_ok=True)
subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", str(args.source),
                "-an", "-vf", "select='" + "+".join(f"eq(n,{n})" for n in targets) + "'",
                "-fps_mode", "passthrough", str(reference / "frame-%05d.ppm")], check=True)
files = sorted(reference.glob("frame-*.ppm"))
if len(files) != len(targets):
    raise RuntimeError(f"Source capture count mismatch: {len(files)} versus {len(targets)}")
source_images = {n: np.asarray(Image.open(p), dtype=np.float32) for n, p in zip(targets, files)}
report = {"comparison": "FFmpeg runtime H.264 versus FFmpeg original Xvid, display-order ordinal", "frames": []}
for ordinal in targets:
    image = np.asarray(Image.open(args.captures / f"frame-{ordinal}.ppm"), dtype=np.float32)
    if image.shape != (488, 760, 3):
        raise RuntimeError(f"Unexpected frame geometry: {image.shape}")
    errors = {n: float(np.mean(np.abs(image - source_images[n]))) for n in (ordinal-1, ordinal, ordinal+1) if n in source_images}
    mse = float(np.mean((image - source_images[ordinal]) ** 2))
    psnr = float(10*np.log10(255**2/mse)) if mse else None
    minimum = min(errors.values())
    best = [n for n, error in errors.items() if abs(error-minimum) < .001]
    report["frames"].append({"frame": ordinal, "rgb_mae": errors[ordinal], "psnr_db": psnr,
                             "neighbor_mae": errors, "lowest_error_candidates": best})
report["limits"] = "Lossy compression and color conversion affect pixel error. Neighbor comparisons cannot distinguish identical source frames. No VfW or hardware timing validation."
(args.captures / "scene-comparison.json").write_text(json.dumps(report, indent=2) + "\n")
print(f"Compared {len(targets)} scene/neighbor/final-frame captures")
print("Mean RGB MAE:", np.mean([frame["rgb_mae"] for frame in report["frames"]]))
print("Neighbor-only lowest error:", [r["frame"] for r in report["frames"] if r["frame"] not in r["lowest_error_candidates"]])
if any(r["frame"] not in r["lowest_error_candidates"] for r in report["frames"]):
    raise SystemExit("A sampled scene is closer to a neighboring source frame")
