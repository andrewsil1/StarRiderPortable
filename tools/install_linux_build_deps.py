#!/usr/bin/env python3
"""Install native Debian/Raspberry Pi OS tools and development packages matching installed runtimes."""
import argparse
import ctypes
import ctypes.util
import os
from pathlib import Path
import re
import shutil
import subprocess
from prepare_linux_target_sdk import COMPONENTS, library


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", action="store_true", help="Install after validating the package plan; otherwise only print it")
    args = parser.parse_args()
    if not shutil.which("apt-get") or not shutil.which("dpkg-query"):
        raise SystemExit("No supported Debian package manager on this target. On Batocera use tools/build_batocera_native.sh for automatic matching-header discovery.")
    if args.install:
        if os.geteuid() != 0:
            raise SystemExit("Installation requires root; rerun with sudo")
        subprocess.run(["apt-get", "update"], check=True)
    requests = ["g++", "cmake", "make", "ninja-build", "python3", "pkg-config", "ca-certificates"]
    runtime_packages = set()
    for component in [*COMPONENTS, "SDL2"]:
        try:
            path = library(f"lib{component}.so")
        except ValueError:
            # A runtime-only installation may lack the unversioned development alias.
            # Find its installed SONAME through the system loader, not another distro.
            soname = ctypes.util.find_library("SDL2-2.0" if component == "SDL2" else component)
            if not soname:
                raise SystemExit(f"No installed {component} runtime; install the distro's runtime package first")
            listing = output("ldconfig", "-p")
            matches = re.findall(r"^\s*" + re.escape(soname) + r"\s+.*=>\s+(\S+)", listing, re.M)
            if len(matches) != 1:
                raise SystemExit(f"Ambiguous installed {component} architecture/runtime; cannot choose development packages safely")
            path = Path(matches[0]).resolve()
        if component in COMPONENTS:
            fn = getattr(ctypes.CDLL(str(path)), component + "_version")
            fn.restype = ctypes.c_uint
            if (fn() >> 16) < COMPONENTS[component][2]:
                raise SystemExit(f"Installed {component} runtime is older than the project minimum; choose an OS/runtime upgrade explicitly")
        try:
            owner = output("dpkg-query", "-S", str(path)).split(": ", 1)[0]
        except subprocess.CalledProcessError:
            # usrmerge may record /lib even when realpath resolves to /usr/lib.
            owner = output("dpkg-query", "-S", str(path).removeprefix("/usr")).split(": ", 1)[0]
        version = output("dpkg-query", "-W", "-f=${Version}", owner)
        package = "libsdl2-dev" if component == "SDL2" else f"lib{component}-dev"
        request = f"{package}={version}"
        output("apt-cache", "show", request)  # Exact installed runtime version must be available.
        requests.append(request)
        runtime_packages.add(owner.split(":", 1)[0])
    command = ["apt-get", "--no-upgrade", "--no-remove", "install", *requests]
    plan = output(*command[:1], "--simulate", *command[1:])
    print(plan)
    for package in runtime_packages:
        if re.search(r"^Inst " + re.escape(package) + r"(?:\s|:)", plan, re.M):
            raise SystemExit(f"Package plan changes installed runtime {package}; refusing")
    print("Exact development-package requests:", " ".join(requests))
    if args.install:
        subprocess.run([*command[:1], "-y", *command[1:]], check=True)


if __name__ == "__main__":
    main()
