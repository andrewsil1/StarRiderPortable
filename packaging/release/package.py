"""Create a release archive from a built emulator and an explicit file list."""

import argparse
import hashlib
import io
from pathlib import Path
import posixpath
import re
import struct
import subprocess
import tarfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]
BEZEL_SHA256 = "669b95db53b0a09b1b20f9d70ea6b8e2952b973984a85db9397e6ecc6212dded"
CONFIGS = {
    "windows-x64": "starrider-windows.conf",
    "linux-x64": "starrider.conf",
    "pi4-arm64": "packaging/batocera/starrider.conf",
}
GUIDES = (
    "GETTING-STARTED.md",
    "docs/CABINET-CONTROLS.md",
    "docs/DISPLAY-COMPOSITION.md",
    "docs/EMULATION-OVERVIEW.md",
    "docs/LINUX-HOST.md",
    "docs/OPTIONS.md",
    "docs/PRODUCTION-VIDEO.md",
    "docs/WINDOWS-HOST.md",
)


def guide_bytes(relative, files, revision):
    # Keep bundled guides usable offline. Link source-only references to
    # the checkout used for this build, including manual builds of older tags.
    def link(match):
        url = match.group(1)
        if url.startswith("#") or "://" in url:
            return match.group()
        target = posixpath.normpath(posixpath.join(posixpath.dirname(relative), url))
        if target.split("#", 1)[0] in files:
            return match.group()
        return f"](https://github.com/andrewsil1/StarRiderPortable/blob/{revision}/{target})"

    text = files[relative].read_bytes().decode("utf-8")
    return re.sub(r"\]\(([^)\s]+)\)", link, text).encode("utf-8")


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
        "README.md": ROOT / "README.md",
        **{guide: ROOT / guide for guide in GUIDES},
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

    revision = subprocess.check_output(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True
    ).strip() if (ROOT / ".git").exists() else "main"
    args.output.mkdir(parents=True, exist_ok=True)
    if windows:
        archive_path = args.output / f"{name}.zip"
        with zipfile.ZipFile(archive_path, "x", compression=zipfile.ZIP_DEFLATED) as archive:
            for relative, path in files.items():
                if relative in GUIDES:
                    archive.writestr(f"{name}/{relative}", guide_bytes(relative, files, revision))
                else:
                    archive.write(path, f"{name}/{relative}")
    else:
        archive_path = args.output / f"{name}.tar.gz"
        with tarfile.open(archive_path, "x:gz") as archive:
            for relative, path in files.items():
                entry = archive.gettarinfo(str(path.resolve()), f"{name}/{relative}")
                entry.mode = 0o755 if relative == "starrider" else 0o644
                entry.uid = entry.gid = 0
                entry.uname = entry.gname = ""
                if relative in GUIDES:
                    data = guide_bytes(relative, files, revision)
                    entry.size = len(data)
                    archive.addfile(entry, io.BytesIO(data))
                else:
                    with path.open("rb") as source:
                        archive.addfile(entry, source)
    print(archive_path)


if __name__ == "__main__":
    main()
