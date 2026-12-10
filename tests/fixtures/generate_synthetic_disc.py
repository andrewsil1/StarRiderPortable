"""Author the synthetic indexed MP4. Requires ffmpeg with the libx264 encoder."""

import argparse
import json
import lzma
from pathlib import Path
import struct
import subprocess
import tempfile


PICTURES = 31_962
FIELDS = PICTURES * 2
TIMESCALE = 60_000
DURATION = FIELDS * 1001


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


def box(kind, *parts):
    payload = b"".join(parts)
    return words(len(payload) + 8) + kind + payload


def full_box(kind, *parts, flags=0):
    return box(kind, words(flags), *parts)


def metadata_track(offset, sizes):
    # One contiguous chunk of JSON samples, one sample per field.
    entry = box(b"mett", bytes(6), b"\x00\x01", b"\x00application/json\x00")
    table = box(b"stbl",
                full_box(b"stsd", words(1), entry),
                full_box(b"stts", words(1, FIELDS, 1001)),
                full_box(b"stsc", words(1, 1, FIELDS, 1)),
                full_box(b"stsz", words(0, FIELDS), words(*sizes)),
                full_box(b"stco", words(1, offset)))
    reference = full_box(b"dref", words(1), full_box(b"url ", flags=1))
    info = box(b"minf", full_box(b"nmhd"), box(b"dinf", reference), table)
    header = full_box(b"mdhd", words(0, 0, TIMESCALE, DURATION), b"\x55\xc4\x00\x00")
    handler = full_box(b"hdlr", words(0), b"meta", bytes(12), b"Synthetic fields\x00")
    matrix = words(65536, 0, 0, 0, 65536, 0, 0, 0, 1 << 30)
    track = full_box(b"tkhd", words(0, 0, 3, 0, DURATION), bytes(16), matrix, words(0, 0), flags=3)
    return box(b"trak", track, box(b"mdia", header, handler, info))


def indexed_mp4(av):
    records = []
    for field in range(FIELDS):
        record = dict(v=3, hunk=field, picture=field // 2, parity=field % 2,
                      avld=f"{field:06x}" + "00" * 13, header=[], body=[])
        records.append(json.dumps(record, separators=(",", ":")).encode("ascii"))

    # FFmpeg writes mdat before moov. Keep its sample offsets and append our
    # payload between them. mvhd's last word is the next available track ID.
    pos = 0
    while pos + 8 <= len(av):
        size, kind = struct.unpack_from(">I4s", av, pos)
        if size < 8 or pos + size > len(av):
            break
        if kind == b"moov" and pos + size == len(av):
            children = bytearray(av[pos + 8:])
            header_size, header_kind = struct.unpack_from(">I4s", children)
            if header_kind != b"mvhd" or children[header_size-4:header_size] != words(3):
                raise ValueError("Expected two FFmpeg tracks")
            children[header_size-4:header_size] = words(4)
            track = metadata_track(pos + 8, [len(r) for r in records])
            return av[:pos] + box(b"mdat", *records) + box(b"moov", children, track)
        pos += size
    raise ValueError("Expected a trailing FFmpeg movie box")


def generate(output):
    width, height = 720, 524
    # Alternate the two fields' chroma planes. A bright 120-pixel column
    # moves one position per picture over a six-picture closed GOP.
    chroma_rows = (height // 2)
    cb = b"".join(bytes([160 if y % 2 else 96]) * (width // 2) for y in range(chroma_rows))
    cr = b"".join(bytes([96 if y % 2 else 160]) * (width // 2) for y in range(chroma_rows))
    pictures = bytearray()
    for column in range(6):
        row = bytes([64]) * (120 * column) + bytes([180]) * 120 + bytes([64]) * (120 * (5-column))
        pictures.extend(row * height + cb + cr)
    ffmpeg = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin"]
    with tempfile.TemporaryDirectory() as temp:
        loop = Path(temp) / "cycle.mp4"
        movie = Path(temp) / "av.mp4"
        subprocess.run([*ffmpeg, "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "720x524",
                        "-framerate", "30000/1001", "-i", "pipe:0", "-c:v", "libx264",
                        "-threads", "1", "-bf", "0", "-g", "6", "-sc_threshold", "0",
                        "-bsf:v", "filter_units=remove_types=6", "-video_track_timescale", "60000",
                        "-movie_timescale", "60000", str(loop)], input=pictures, check=True)
        tones = "aevalsrc=0.2*sin(2*PI*750*t)|0.2*sin(2*PI*1500*t):s=48000"
        subprocess.run([*ffmpeg, "-stream_loop", "-1", "-i", str(loop), "-f", "lavfi",
                        "-i", tones, "-t", f"{DURATION / TIMESCALE:.6f}", "-map", "0:v", "-map", "1:a",
                        "-c:v", "copy", "-c:a", "aac", "-b:a", "64k", "-threads:a", "1",
                        "-video_track_timescale", "60000", "-movie_timescale", "60000",
                        "-map_metadata", "-1", "-fflags", "+bitexact", str(movie)], check=True)
        data = indexed_mp4(movie.read_bytes())
    output.write_bytes(lzma.compress(data))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="destination .mp4.xz file")
    generate(parser.parse_args().output)
