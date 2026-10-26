#!/usr/bin/env python3
"""Snapshot FFmpeg/SDL development files against the actual deployment OS.

Run creation on the target, not inside a different distribution's chroot.
The compiler environment can then verify the snapshot without loading its ELF files.
"""
import argparse
import ctypes
import hashlib
import json
from pathlib import Path
import platform
import re
import shutil
import tarfile
import urllib.request

COMPONENTS = {
    "avformat": ("libavformat", "LIBAVFORMAT", 60),
    "avcodec": ("libavcodec", "LIBAVCODEC", 60),
    "avutil": ("libavutil", "LIBAVUTIL", 58),
    "swscale": ("libswscale", "LIBSWSCALE", 7),
    "swresample": ("libswresample", "LIBSWRESAMPLE", 4),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def macro(text, name):
    match = re.search(r"^\s*#define\s+" + name + r"\s+(\d+)\b", text, re.M)
    if not match:
        raise ValueError(f"Missing numeric version macro {name}")
    return int(match[1])


def library(name):
    # Resolve the OS development alias, not an arbitrary library from LD_LIBRARY_PATH.
    triplet = {"aarch64": "aarch64-linux-gnu", "x86_64": "x86_64-linux-gnu",
               "armv7l": "arm-linux-gnueabihf"}.get(platform.machine(), "")
    for directory in (Path("/usr/lib") / triplet, Path("/usr/lib"), Path("/lib") / triplet):
        path = directory / name
        if path.is_file():
            return path.resolve()
    raise ValueError(f"Target has no {name} development alias; install its matching development package/SDK")


def create(headers, output):
    if output.exists():
        raise ValueError(f"Refusing to overwrite existing SDK: {output}")
    entries = []
    for component, (directory, prefix, minimum) in COMPONENTS.items():
        text = "\n".join(p.read_text() for p in (headers / directory).glob("version*.h"))
        version = tuple(macro(text, prefix + "_VERSION_" + part) for part in ("MAJOR", "MINOR", "MICRO"))
        if version[0] < minimum:
            raise ValueError(f"{component} {version} is older than the project's minimum ABI {minimum}")
        path = library(f"lib{component}.so")
        fn = getattr(ctypes.CDLL(str(path)), component + "_version")
        fn.restype = ctypes.c_uint
        actual = fn()
        expected = (version[0] << 16) | (version[1] << 8) | version[2]
        if actual != expected:
            raise ValueError(f"{component}: headers {version} do not match target runtime {actual:#x} at {path}")
        entries.append((f"lib{component}.so", path, version))
    text = (headers / "SDL2/SDL_version.h").read_text()
    version = tuple(macro(text, name) for name in ("SDL_MAJOR_VERSION", "SDL_MINOR_VERSION", "SDL_PATCHLEVEL"))
    if version < (2, 24, 0) or version[0] != 2:
        raise ValueError(f"Unsupported SDL version {version}; SDL2 >=2.24 required")
    path = library("libSDL2.so")

    class SDLVersion(ctypes.Structure):
        _fields_ = [(name, ctypes.c_uint8) for name in ("major", "minor", "patch")]

    actual = SDLVersion()
    sdl = ctypes.CDLL(str(path))
    sdl.SDL_GetVersion.argtypes = [ctypes.POINTER(SDLVersion)]
    sdl.SDL_GetVersion(ctypes.byref(actual))
    if version != (actual.major, actual.minor, actual.patch):
        raise ValueError(f"SDL headers {version} do not match target runtime")
    entries.append(("libSDL2.so", path, version))
    # Validate everything above before creating an SDK directory.
    (output / "lib").mkdir(parents=True)
    for directory in [value[0] for value in COMPONENTS.values()] + ["SDL2"]:
        for source in (headers / directory).rglob("*.h"):
            destination = output / "include" / source.relative_to(headers)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
    manifest = {"machine": platform.machine(), "os_release": Path("/etc/os-release").read_text(),
                "libraries": [], "headers": {}}
    for name, source, version in entries:
        shutil.copyfile(source, output / "lib" / name)
        manifest["libraries"].append({"name": name, "target_path": str(source),
                                      "version": version, "sha256": digest(source)})
    for header in sorted((output / "include").rglob("*.h")):
        manifest["headers"][str(header.relative_to(output))] = digest(header)
    (output / "target-sdk.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Created verified {platform.machine()} target SDK: {output}")
    for entry in manifest["libraries"]:
        print(f"{entry['name']}: {entry['version']} from {entry['target_path']}")


def verify(sdk, runtime_root):
    manifest = json.loads((sdk / "target-sdk.json").read_text())
    if manifest["machine"] != platform.machine():
        raise ValueError("SDK architecture differs from native compiler host")
    if manifest["os_release"] != (runtime_root / "etc/os-release").read_text():
        raise ValueError("SDK was captured from a different deployment OS")
    for entry in manifest["libraries"]:
        for path in (sdk / "lib" / entry["name"], runtime_root / entry["target_path"].lstrip("/")):
            if digest(path) != entry["sha256"]:
                raise ValueError(f"Target library changed or SDK is inconsistent: {path}; recapture matching SDK")
    for name, expected in manifest["headers"].items():
        if digest(sdk / name) != expected:
            raise ValueError(f"SDK header changed: {name}")
    print("SDK headers and library hashes match the deployment OS")


def verify_cross(sdk):
    """Check a transferred snapshot without loading ARM libraries on the host.

    This proves archive integrity, not that the remote OS is still unchanged;
    the native verifier/runtime probe remains the deployment acceptance gate.
    """
    manifest = json.loads((sdk / "target-sdk.json").read_text())
    if manifest["machine"] != "aarch64":
        raise ValueError("An aarch64 deployment SDK is required")
    for entry in manifest["libraries"]:
        if digest(sdk / "lib" / entry["name"]) != entry["sha256"]:
            raise ValueError(f"Transferred SDK library changed: {entry['name']}")
    for name, expected in manifest["headers"].items():
        if digest(sdk / name) != expected:
            raise ValueError(f"Transferred SDK header changed: {name}")
    print("ARM64 SDK snapshot hashes verified; validate runtime compatibility on the target")


def download_sources(output):
    """Discover exact releases from target libraries; never select 'latest'."""
    if output.exists():
        raise ValueError(f"Source directory already exists: {output}")
    avutil = ctypes.CDLL(str(library("libavutil.so")))
    avutil.av_version_info.restype = ctypes.c_char_p
    ffmpeg = avutil.av_version_info().decode("ascii")
    if not re.fullmatch(r"\d+\.\d+(?:\.\d+)?", ffmpeg):
        raise ValueError(f"Cannot infer an exact upstream FFmpeg release from {ffmpeg!r}; use distro development packages")
    sdl = ctypes.CDLL(str(library("libSDL2.so")))
    class Version(ctypes.Structure):
        _fields_ = [(name, ctypes.c_uint8) for name in ("major", "minor", "patch")]
    version = Version()
    sdl.SDL_GetVersion(ctypes.byref(version))
    sdl_version = f"{version.major}.{version.minor}.{version.patch}"
    output.mkdir(parents=True)
    sources = []
    for name, url in (
        # Batocera's Python may omit lzma even when the xz command is present.
        ("ffmpeg", f"https://ffmpeg.org/releases/ffmpeg-{ffmpeg}.tar.gz"),
        ("sdl", f"https://www.libsdl.org/release/SDL2-{sdl_version}.tar.gz"),
    ):
        archive = output / (name + ".tar")
        print(f"Fetching matching {name} development headers: {url}", flush=True)
        with urllib.request.urlopen(url, timeout=120) as response, archive.open("wb") as destination:
            shutil.copyfileobj(response, destination)
        sources.append({"url": url, "sha256": digest(archive)})
        destination = output / name
        destination.mkdir()
        # Extract to its own directory with Python's traversal/link protections.
        with tarfile.open(archive) as tar:
            tar.extractall(destination, filter="data")
        children = list(destination.iterdir())
        if len(children) != 1 or not children[0].is_dir():
            raise ValueError(f"Unexpected source archive layout for {name}")
        unpacked = children[0]
        for child in unpacked.iterdir():
            child.rename(destination / child.name)
        unpacked.rmdir()
    (output / "sources.json").write_text(json.dumps(sources, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--headers", type=Path, help="Matching FFmpeg/SDL include directory (creation only)")
    parser.add_argument("--output", type=Path, help="New persistent SDK directory on the target")
    parser.add_argument("--verify", type=Path, help="Verify an existing SDK instead of creating one")
    parser.add_argument("--verify-cross", type=Path, help="Check transferred ARM64 SDK hashes without loading target libraries")
    parser.add_argument("--download-sources", type=Path, help="Discover target FFmpeg/SDL releases and fetch their exact upstream sources into a new directory")
    parser.add_argument("--runtime-root", type=Path, default=Path("/"), help="Actual OS root, or its read-only bind inside the compiler chroot")
    args = parser.parse_args()
    if args.verify_cross:
        verify_cross(args.verify_cross.resolve())
    elif args.download_sources:
        download_sources(args.download_sources.resolve())
    elif args.verify:
        verify(args.verify.resolve(), args.runtime_root.resolve())
    elif args.headers and args.output and args.runtime_root == Path("/"):
        create(args.headers.resolve(), args.output.resolve())
    else:
        parser.error("Use --headers INCLUDE --output NEW_SDK on the deployment OS, or --verify SDK [--runtime-root ROOT]")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError) as error:
        raise SystemExit(str(error))
