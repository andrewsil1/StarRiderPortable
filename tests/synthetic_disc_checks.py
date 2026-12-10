"""Run the production media checks and verify their decoded picture and sound."""

import lzma
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def check_picture(data):
    if len(data) != 720 * 524 * 4:
        raise ValueError("Expected a full 720x524 BGRA picture")
    # Picture 68 has the third of six columns lit. Even lines are red-biased,
    # odd lines blue-biased. Probe inside flat regions, away from codec edges.
    for y in (100, 101):
        for column in range(6):
            offset = (720 * y + 120 * column + 60) * 4
            blue, green, red, alpha = data[offset:offset + 4]
            if not (alpha == 255 and (green > 150 if column == 2 else green < 90)):
                raise ValueError(f"Wrong picture or luma at row {y}, column {column}")
            if (red - blue if y % 2 == 0 else blue - red) < 65:
                raise ValueError(f"Wrong field chroma at row {y}, column {column}")


def check_audio(data):
    frames = list(struct.iter_unpack("<hh", data))
    if len(frames) < 512:
        raise ValueError("Expected at least 512 stereo PCM samples")
    # After AAC startup, 512 samples contain eight left and sixteen right
    # cycles. Allow one crossing at either end of the measurement window.
    for channel, cycles in enumerate((8, 16)):
        samples = [pair[channel] for pair in frames[-512:]]
        crossings = sum(a <= 0 < b for a, b in zip(samples, samples[1:]))
        if abs(crossings - cycles) > 1 or max(samples) - min(samples) < 6000:
            raise ValueError(f"Wrong tone on channel {channel}: {crossings} crossings")


def main(decoder, prefetch):
    fixture = Path(__file__).parent / "fixtures" / "synthetic-disc.mp4.xz"
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as temp:
        assets = Path(temp)
        video = assets / "video"
        video.mkdir()
        (video / "StarRider_Indexed.mp4").write_bytes(lzma.decompress(fixture.read_bytes()))
        picture = assets / "picture.bgra"
        subprocess.run([decoder, assets, picture], check=True)
        check_picture(picture.read_bytes())
        check_audio((assets / "picture.bgra.s16").read_bytes())
        subprocess.run([prefetch, assets], check=True)


if __name__ == "__main__":
    main(*sys.argv[1:])
