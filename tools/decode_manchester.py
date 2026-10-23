"""Decode the 14 visible Manchester lines in the local 760x488 disc capture.

Output is 42 raw bytes per zero-based video ordinal, including invalid packets.
The ROM, not this tool, decides whether to accept a packet. Geometry is specific
to this capture; this is not a generic VBI decoder or an electrical simulation.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np


def decode(image):
    # Transition lattice measured from the capture. The logical value is the
    # second half of each bit cell; both halves must have opposite polarity.
    x = np.rint(33 + (2 * np.arange(24) + .5) * 14.665).astype(int)
    previous = np.rint(33 + (2 * np.arange(24) - .5) * 14.665).astype(int)
    rows = image[::2]
    bits = rows[:, x] > 100
    other = rows[:, previous] > 100
    data = np.packbits(bits, axis=1).tobytes()
    errors = int(np.count_nonzero(bits == other))
    headers = all(data[i] & 128 for i in range(0, 42, 3))
    checksum = sum(data) & 255
    return data, errors, headers, checksum


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('video', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--limit', type=int, default=0)
    args = parser.parse_args()
    command = ['ffmpeg', '-v', 'error', '-i', str(args.video), '-an', '-vf',
               'crop=760:28:0:456,format=gray']
    if args.limit:
        command += ['-frames:v', str(args.limit)]
    command += ['-fps_mode', 'passthrough', '-f', 'rawvideo', '-pix_fmt', 'gray', '-']
    process = subprocess.Popen(command, stdout=subprocess.PIPE)
    count = valid = transition_ok = header_ok = checksum_ok = 0
    first_valid = []
    unique = set()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('wb') as output, args.output.with_suffix('.csv').open('w') as ledger:
        ledger.write('ordinal,transition_errors,headers,checksum,rom_valid\n')
        while True:
            frame = process.stdout.read(760 * 28)
            if not frame:
                break
            if len(frame) != 760 * 28:
                raise ValueError('Truncated decoded frame')
            data, errors, headers, checksum = decode(np.frombuffer(frame, dtype=np.uint8).reshape(28, 760))
            accepted = headers and checksum == 0xaa
            output.write(data)
            ledger.write(f'{count},{errors},{int(headers)},{checksum},{int(accepted)}\n')
            transition_ok += errors == 0
            header_ok += headers
            checksum_ok += checksum == 0xaa
            valid += accepted
            unique.add(data)
            if accepted and len(first_valid) < 8:
                first_valid.append({'ordinal': count, 'data': data.hex(), 'transition_errors': errors})
            count += 1
    if process.wait():
        raise RuntimeError('ffmpeg failed')
    report = dict(video=str(args.video.resolve()), frames=count, bytes_per_frame=42,
                  rom_valid=valid, transition_ok=transition_ok, header_ok=header_ok,
                  checksum_ok=checksum_ok, unique_packets=len(unique), first_valid=first_valid,
                  video_sha256=hashlib.file_digest(args.video.open('rb'), 'sha256').hexdigest(),
                  data_sha256=hashlib.sha256(args.output.read_bytes()).hexdigest(), command=command)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2), flush=True)


if __name__ == '__main__':
    main()
