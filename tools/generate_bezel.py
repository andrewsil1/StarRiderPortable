"""Generate the supplied bezel from analytic surfaces and deterministic grain.

Requires NumPy and Pillow. No input images or game assets are read.
"""
from pathlib import Path
import argparse
import hashlib
import numpy as np
from PIL import Image

WIDTH, HEIGHT = 1440, 1080
SEED = 271083
# Coordinates use a 640x480 design plane, with mirrored side panels.
OPENINGS = ((14, 22, 626, 328, 13), (14, 340, 182, 444, 8),
            (202, 336, 438, 444, 8), (458, 340, 626, 444, 8))


def rounded_distance(x, y, box):
    left, top, right, bottom, radius = box
    qx = np.abs(x - (left + right) / 2) - ((right - left) / 2 - radius)
    qy = np.abs(y - (top + bottom) / 2) - ((bottom - top) / 2 - radius)
    return (np.hypot(np.maximum(qx, 0), np.maximum(qy, 0))
            + np.minimum(np.maximum(qx, qy), 0) - radius)


def generate(destination):
    y, x = np.mgrid[:HEIGHT, :WIDTH].astype(np.float32)
    x = (x + .5) * 640 / WIDTH
    y = (y + .5) * 480 / HEIGHT
    distance = np.minimum.reduce([rounded_distance(x, y, box) for box in OPENINGS])
    key = distance < 0
    assert np.array_equal(key, key[:, ::-1])
    crown = 2.2 * np.exp(-((x - 230) / 450) ** 2 - ((y - 50) / 500) ** 2)
    base = 34.0 + crown - 3.2 * y / 480
    dy, dx = np.gradient(distance)
    norm = np.maximum(np.hypot(dx, dy), 1e-5)
    lighting = (-.45 * dx - .85 * dy) / norm
    bevel = np.exp(-np.maximum(distance, 0) / 4.0)
    base += bevel * (12.0 * lighting - 11.0)
    base -= 5.0 * np.exp(-np.maximum(distance, 0) / .33)
    outer = np.minimum.reduce([x, 640-x, y, 480-y])
    base -= 9 * np.exp(-outer / 3.2)
    base += 3.5 * np.exp(-((outer-2.2)/1.4) ** 2)
    rng = np.random.default_rng(SEED)
    grain = rng.normal(0, .70, (HEIGHT, WIDTH)).astype(np.float32)
    low = np.asarray(Image.fromarray(rng.integers(0, 256, (180, 240), dtype=np.uint8))
                     .resize((WIDTH, HEIGHT), Image.Resampling.BICUBIC), dtype=np.float32)
    grain += (low-127.5) / 150
    rgb = np.clip(np.stack([base+grain+.8, base+grain+.3, base+grain], axis=2), 5, 70).round().astype(np.uint8)
    rgb[key] = (255, 0, 255)
    destination.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(rgb).save(destination, format="BMP")
    assert np.array_equal(np.asarray(Image.open(destination)), rgb)
    print(hashlib.sha256(destination.read_bytes()).hexdigest(), destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?",
                        default=Path(__file__).resolve().parents[1]/"artwork/frontal-hd.bmp")
    generate(parser.parse_args().output)
