"""Create a release archive from a built emulator and an explicit file list."""

import argparse
import hashlib
from pathlib import Path
import struct
import tarfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]
BEZEL_SHA256 = "29bc3c03e7bbcbff2dd7f3cc30b8215b6daa7a7707220f923725bc6caf39718e"
CONFIGS = {
    "windows-x64": "starrider-windows.conf",
    "linux-x64": "starrider.conf",
    "pi4-arm64": "packaging/batocera/starrider.conf",
}


def verify_binary(binary, target):
    with binary.open("rb") as source:
        header = source.read(64)
        if target == "windows-x64" and header.startswith(b"MZ") and len(header) == 64:
            source.seek(struct.unpack_from("<I", header, 60)[0])
            if source.read(6) == b"PE\0\0\x64\x86":
                return
        if target != "windows-x64" and header.startswith(b"\x7fELF\x02\x01"):
            expected = 183 if target == "pi4-arm64" else 62
            if len(header) == 64 and struct.unpack_from("<H", header, 18)[0] == expected:
                return
    raise SystemExit(f"{binary} has the wrong executable format for {target}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=CONFIGS)
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    verify_binary(args.binary, args.target)
    windows = args.target == "windows-x64"
    name = f"starrider-{args.target}"
    bezel = ROOT / "artwork/frontal-hd.bmp"
    if hashlib.sha256(bezel.read_bytes()).hexdigest() != BEZEL_SHA256:
        raise SystemExit("Unexpected procedural bezel hash")
    files = {
        "starrider.exe" if windows else "starrider": args.binary,
        "starrider.conf.example": ROOT / CONFIGS[args.target],
        "COPYING": ROOT / "COPYING",
        "THIRD-PARTY-NOTICES.md": ROOT / "THIRD-PARTY-NOTICES.md",
        "docs/BINARY-DISTRIBUTION.md": ROOT / "docs/BINARY-DISTRIBUTION.md",
        "assets/frontal/frontal-hd.bmp": bezel,
        "artwork/PROVENANCE.md": ROOT / "artwork/PROVENANCE.md",
        "third_party/mame6809/BSD-3-Clause": ROOT / "third_party/mame6809/BSD-3-Clause",
    }
    for path in files.values():
        if not path.is_file():
            raise SystemExit(f"Missing release file: {path}")

    args.output.mkdir(parents=True, exist_ok=True)
    if windows:
        archive_path = args.output / f"{name}.zip"
        with zipfile.ZipFile(archive_path, "x", compression=zipfile.ZIP_DEFLATED) as archive:
            for relative, path in files.items():
                archive.write(path, f"{name}/{relative}")
    else:
        archive_path = args.output / f"{name}.tar.gz"
        with tarfile.open(archive_path, "x:gz") as archive:
            for relative, path in files.items():
                entry = archive.gettarinfo(str(path.resolve()), f"{name}/{relative}")
                entry.mode = 0o755 if relative == "starrider" else 0o644
                entry.uid = entry.gid = 0
                entry.uname = entry.gname = ""
                with path.open("rb") as source:
                    archive.addfile(entry, source)
    print(archive_path)


if __name__ == "__main__":
    main()
