#!/usr/bin/env python3
"""Install a Linux build, local game data and EmulationStation integration.

DESTDIR/--root stages a complete target layout without changing the host.
Active configuration and NVRAM are preserved. Replaced managed files are backed
up and each file is published atomically; a failed install rolls changes back.
"""
import argparse
import errno
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import stat
import subprocess
import tempfile
import xml.etree.ElementTree as ET


def xml(path, tag):
    if path.exists():
        tree = ET.parse(path, parser=ET.XMLParser(target=ET.TreeBuilder(insert_comments=True)))
        if tree.getroot().tag != tag:
            raise ValueError(f"Expected <{tag}> in {path}")
        return tree.getroot()
    return ET.Element(tag)


def xml_bytes(element):
    ET.indent(element, space="  ")
    return ET.tostring(element, encoding="utf-8", xml_declaration=True) + b"\n"


def set_text(parent, name, value, preserve=False):
    element = parent.find(name)
    if element is None:
        element = ET.SubElement(parent, name)
    if not preserve or element.text is None:
        element.text = value


def sha(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


class Installer:
    def __init__(self, root, state, owner, dry_run, home=None):
        self.root = root.resolve()
        self.state = state
        self.owner = owner
        self.dry_run = dry_run
        self.home = home
        self.plan = []

    def physical(self, logical):
        path = Path(logical)
        if not path.is_absolute() or ".." in path.parts:
            raise ValueError(f"Target path must be absolute without '..': {logical}")
        result = self.root / str(path).lstrip("/")
        if not result.resolve().is_relative_to(self.root):
            raise ValueError(f"Staging path escapes the target root through a symlink: {logical}")
        return result

    def add(self, logical, content=None, source=None, mode=0o644, preserve=False):
        destination = self.physical(logical)
        if preserve and destination.exists():
            print(f"Preserve {logical}")
            return
        if destination.is_symlink():
            raise ValueError(f"Refusing to replace a symlink: {destination}")
        if destination.exists():
            if source is not None:
                if destination.samefile(source) and mode != 0o755:
                    return  # Reusing installed assets must not copy them onto themselves.
                if destination.samefile(source) or (destination.stat().st_size == source.stat().st_size and sha(destination) == sha(source)):
                    if stat.S_IMODE(destination.stat().st_mode) == mode:
                        return
            elif destination.read_bytes() == content and stat.S_IMODE(destination.stat().st_mode) == mode:
                return
        self.plan.append((Path(logical), destination, content, source, mode))

    def directory(self, logical):
        path = self.physical(logical)
        missing = []
        parent = path
        while not parent.exists():
            missing.append(parent)
            parent = parent.parent
        for created in reversed(missing):
            created.mkdir(mode=0o755)
            created.chmod(0o755)  # Do not let root's umask make user paths inaccessible.
            target = Path("/") / created.relative_to(self.root) if created.is_relative_to(self.root) else None
            if self.owner is not None and (created == path or (self.home is not None and target is not None and target.is_relative_to(self.home))):
                os.chown(created, *self.owner)

    @staticmethod
    def publish(destination, content, source, mode, owner):
        descriptor, temporary = tempfile.mkstemp(prefix=".starrider-install-", dir=destination.parent)
        temporary = Path(temporary)
        try:
            with os.fdopen(descriptor, "wb") as stream:
                if source is None:
                    stream.write(content)
                else:
                    with source.open("rb") as data:
                        shutil.copyfileobj(data, stream, 1024 * 1024)
                stream.flush()
                os.fsync(stream.fileno())
            temporary.chmod(mode)
            if owner is not None:
                os.chown(temporary, *owner)
            os.replace(temporary, destination)
        finally:
            temporary.unlink(missing_ok=True)

    def apply(self, directories):
        for logical, _, _, source, _ in self.plan:
            print(f"Install {logical}" + (f" <- {source}" if source else ""))
        if self.dry_run:
            print(f"Dry run: {len(self.plan)} files; no files changed")
            return
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
        backup_root = self.physical(self.state / "install-backups" / stamp)
        applied = []
        try:
            for logical in directories:
                self.directory(logical)
            for logical, destination, content, source, mode in self.plan:
                self.directory(logical.parent)
                previous = None
                owner = self.owner
                if destination.exists():
                    info = destination.stat()
                    backup = backup_root / str(logical).lstrip("/")
                    self.directory(Path("/") / backup.parent.relative_to(self.root))
                    shutil.copy2(destination, backup)
                    if self.owner is not None:
                        os.chown(backup, *self.owner)
                    previous = (backup, stat.S_IMODE(info.st_mode), (info.st_uid, info.st_gid))
                    owner = (info.st_uid, info.st_gid)
                self.publish(destination, content, source, mode, owner)
                applied.append((destination, previous))
            receipt = {"installed": [str(entry[0]) for entry in self.plan], "backups": str(self.state / "install-backups" / stamp)}
            receipt_path = self.physical(self.state / "install-manifest.json")
            self.publish(receipt_path, (json.dumps(receipt, indent=2) + "\n").encode(), None, 0o644, self.owner)
        except BaseException as failure:
            rollback_errors = []
            for destination, previous in reversed(applied):
                try:
                    if previous:
                        try:
                            # Same-filesystem restoration needs no extra disk space.
                            os.replace(previous[0], destination)
                            destination.chmod(previous[1])
                            os.chown(destination, *previous[2])
                        except OSError as error:
                            if error.errno != errno.EXDEV:
                                raise
                            self.publish(destination, None, previous[0], previous[1], previous[2])
                    else:
                        destination.unlink(missing_ok=True)
                except OSError as error:
                    rollback_errors.append(f"{destination}: {error}")
            if rollback_errors:
                raise RuntimeError(f"Installation failed: {failure}; rollback errors: {'; '.join(rollback_errors)}; backups: {backup_root}") from failure
            raise
        print(f"Installed {len(self.plan)} files; restart EmulationStation to discover Star Rider")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--executable", type=Path, required=True)
    parser.add_argument("--assets", type=Path)
    parser.add_argument("--profile", choices=("auto", "batocera", "retropie", "emulationstation"), default="auto")
    parser.add_argument("--root", type=Path, default=Path(os.environ.get("DESTDIR") or "/"))
    parser.add_argument("--home", type=Path, help="Target ES user's home, especially for RetroPie")
    parser.add_argument("--roms-dir", type=Path, help="Star Rider system directory override")
    parser.add_argument("--es-config", type=Path, help="ES system configuration file override")
    parser.add_argument("--config-template", type=Path)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    source = args.source.resolve()
    root = args.root.resolve()
    profile = args.profile
    if profile == "auto":
        release = root / "etc/os-release"
        if release.exists() and "batocera" in release.read_text().lower():
            profile = "batocera"
        elif (root / "opt/retropie").is_dir():
            profile = "retropie"
        elif not release.exists() and root != Path("/") and Path("/etc/os-release").exists() and "batocera" in Path("/etc/os-release").read_text().lower():
            profile = "batocera"
        elif not release.exists() and root != Path("/") and Path("/opt/retropie").is_dir():
            profile = "retropie"
        else:
            raise ValueError("Cannot detect target frontend; select --profile and --home (or use CMake's standalone installation)")
    home = args.home
    if profile != "batocera" and home is None:
        if root == Path("/") and os.environ.get("SUDO_USER"):
            import pwd
            home = Path(pwd.getpwnam(os.environ["SUDO_USER"]).pw_dir)
        else:
            candidates = [p for p in (root / "home").glob("*") if (p / "RetroPie").is_dir() or (p / ".emulationstation").is_dir()]
            if len(candidates) == 1:
                home = Path("/") / candidates[0].relative_to(root)
            elif root == Path("/") and os.getuid() != 0:
                home = Path.home()
            else:
                raise ValueError("Cannot uniquely identify the ES user; supply --home /home/USERNAME")
    if profile == "batocera":
        game = Path("/userdata/roms/ports/starrider")
        roms = args.roms_dir or Path("/userdata/roms/starrider")
        config = game / "starrider.conf"
        state = Path("/userdata/saves/starrider")
        log = Path("/userdata/system/logs/starrider.log")
        es_config = args.es_config or Path("/userdata/system/configs/emulationstation/es_systems_starrider.cfg")
        owner = (0, 0) if os.geteuid() == 0 else None
    else:
        if not home.is_absolute() or ".." in home.parts:
            raise ValueError("--home must be an absolute target path")
        game = Path("/opt/retropie/ports/starrider") if profile == "retropie" else home / ".local/share/starrider"
        roms = (args.roms_dir or home / "RetroPie/roms/starrider") if profile == "retropie" else args.roms_dir
        if roms is None:
            raise ValueError("Generic EmulationStation installation requires --roms-dir")
        config = Path("/opt/retropie/configs/starrider/starrider.conf") if profile == "retropie" else home / ".config/starrider/starrider.conf"
        state = home / ".local/state/starrider"
        log = state / "starrider.log"
        es_config = args.es_config or home / ".emulationstation/es_systems.cfg"
        target_home = root / str(home).lstrip("/")
        if not target_home.is_dir() and root == Path("/"):
            raise ValueError(f"Target home does not exist: {target_home}")
        ownership_home = target_home if target_home.is_dir() else home
        info = ownership_home.stat() if ownership_home.is_dir() else None
        owner = (info.st_uid, info.st_gid) if info is not None and os.geteuid() == 0 else None
    install = Installer(root, state, owner, args.dry_run, home)
    if not args.executable.is_file():
        raise ValueError("--executable must be a built Linux ELF executable")
    with args.executable.open("rb") as stream:
        if stream.read(4) != b"\x7fELF":
            raise ValueError("--executable must be a built Linux ELF executable")
    if root == Path("/"):
        if profile == "batocera" and "batocera" not in Path("/etc/os-release").read_text().lower():
            raise ValueError("A live Batocera install must run on Batocera; use --root for staging")
        if profile == "retropie" and not Path("/opt/retropie").is_dir():
            raise ValueError("A live RetroPie install must run on RetroPie; use --root for staging")
        environment = {key: value for key, value in os.environ.items() if key not in ("LD_LIBRARY_PATH", "LD_PRELOAD")}
        linkage = subprocess.check_output(["ldd", str(args.executable)], text=True, stderr=subprocess.STDOUT, env=environment)
        if "not found" in linkage:
            raise ValueError("Executable has unresolved target libraries:\n" + linkage)
    assets = args.assets
    if assets is None:
        assets = next((p for p in (source / "assets",
                                   install.physical(game / "assets")) if p.is_dir()), None)
    if assets is None or not all((assets / name).is_dir() for name in ("roms", "video", "frontal")):
        raise ValueError("Supply --assets with the local game data directory containing roms/, video/, and frontal/")
    assets = assets.resolve()
    asset_destination = install.physical(game / "assets").resolve()
    if asset_destination != assets and (asset_destination.is_relative_to(assets) or assets.is_relative_to(asset_destination)):
        raise ValueError("Asset source and destination may coincide, but cannot be nested inside each other")
    # Plan and validate all XML and inputs before publishing any files.
    install.add(game / "starrider", source=args.executable.resolve(), mode=0o755)
    for data in sorted(assets.rglob("*")):
        if data.is_symlink():
            raise ValueError(f"Asset symlinks require explicit flattening before installation: {data}")
        if data.is_file() and not data.name.upper().startswith("DUMPRAM"):
            install.add(game / "assets" / data.relative_to(assets), source=data,
                        preserve=data.name.upper().startswith("NVRAM"))
    template = args.config_template or source / "starrider.conf"
    # Fill a missing HD bezel without replacing deliberate user artwork.
    hd_bezel = Path("frontal/frontal-hd.bmp")
    if not (assets / hd_bezel).exists():
        install.add(game / "assets" / hd_bezel, source=source / "artwork/frontal-hd.bmp", preserve=True)
    lines = [line for line in template.read_text(encoding="utf-8-sig").splitlines()
             if line.partition("=")[0].strip() not in ("assets", "nvram")]
    if not any(line.partition("=")[0].strip() == "fullscreen" for line in lines):
        lines.append("fullscreen = desktop")
    default = ("\n".join(lines) + f"\nassets = {game / 'assets'}\nnvram = {state / 'NVRAM-modern.bin'}\n").encode()
    install.add(Path(str(config) + ".dist"), content=default)
    install.add(config, content=default, preserve=True)
    launcher = "#!/bin/sh\nset -eu\n"
    launcher += f"mkdir -p {shlex.quote(str(state))} {shlex.quote(str(log.parent))}\n"
    if profile == "batocera":
        launcher += "hook=/userdata/system/scripts/picade-ultrastik-qbert.py\n"
        launcher += f'if [ -x "$hook" ]; then "$hook" gameStart starrider starrider starrider {shlex.quote(str(roms / "Star Rider.sh"))}; fi\n'
    launcher += f"cd {shlex.quote(str(game))}\nexec {shlex.quote(str(game / 'starrider'))} --config {shlex.quote(str(config))} \"$@\" >> {shlex.quote(str(log))} 2>&1\n"
    install.add(roms / "Star Rider.sh", content=launcher.encode(), mode=0o755)
    package = source / "packaging/batocera"
    carbon = install.physical(Path("/usr/share/emulationstation/themes/es-theme-carbon/theme.xml"))
    theme = package / "theme.xml" if profile == "batocera" and carbon.exists() else source / "packaging/emulationstation/theme.xml"
    install.add(roms / "theme.xml", source=theme, preserve=True)
    install.add(roms / "theme.xml.dist", source=theme)
    gamelist = xml(install.physical(roms / "gamelist.xml"), "gameList")
    entry = next((item for item in gamelist.findall("game") if item.findtext("path") == "./Star Rider.sh"), None)
    if entry is None:
        entry = ET.SubElement(gamelist, "game")
    for item in xml(package / "gamelist.xml", "gameList").find("game"):
        set_text(entry, item.tag, item.text, preserve=True)
    install.add(roms / "gamelist.xml", content=xml_bytes(gamelist))
    config_path = install.physical(es_config)
    baseline = config_path
    if not baseline.exists() and profile != "batocera":
        baseline = next((p for p in (install.physical(Path("/opt/retropie/configs/all/emulationstation/es_systems.cfg")),
                                    install.physical(Path("/etc/emulationstation/es_systems.cfg"))) if p.exists()), config_path)
    systems = xml(baseline, "systemList")
    matches = [item for item in systems.findall("system") if item.findtext("name") == "starrider"]
    if len(matches) > 1:
        raise ValueError("Multiple Star Rider system entries; resolve duplicates before installing")
    if matches:
        system = matches[0]
    elif profile == "batocera":
        # Keep Batocera's already validated emulator/core registration metadata.
        system = ET.fromstring(ET.tostring(xml(package / "es_systems_starrider.cfg", "systemList").find("system")))
        systems.append(system)
    else:
        system = ET.SubElement(systems, "system")
    for name, value in {"name": "starrider", "fullname": "Star Rider", "path": str(roms), "extension": ".sh",
                        "command": "/bin/sh %ROM%", "platform": "arcade", "theme": "starrider"}.items():
        set_text(system, name, value)
    # Publish ES registration last, after the executable, data and launcher.
    install.add(es_config, content=xml_bytes(systems))
    install.apply([game, game / "assets", config.parent, roms, state, log.parent])


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError, ET.ParseError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
