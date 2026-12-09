#!/usr/bin/env python3
"""Exercise deployment layouts and update safety without touching the live frontend."""
import argparse
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

SOURCE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--executable", type=Path, required=True)
arguments = parser.parse_args()
EXECUTABLE = arguments.executable.resolve()
spec = importlib.util.spec_from_file_location("linux_installer", SOURCE / "tools/install_linux.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class Installation(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="starrider-install-check-")
        self.addCleanup(self.temporary.cleanup)
        self.base = Path(self.temporary.name)
        self.assets = self.base / "assets"
        for name in ("roms/u114.82s123", "video/StarRider_Indexed.mp4", "frontal/bezel.bmp", "NVRAM-modern.bin"):
            path = self.assets / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"fixture " + name.encode())
        self.root = self.base / "root"
        self.root.mkdir()

    def run_install(self, *options, success=True):
        command = [sys.executable, str(SOURCE / "tools/install_linux.py"), "--executable", str(EXECUTABLE),
                   "--assets", str(self.assets), "--root", str(self.root), *options]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        return result

    def put(self, path, content):
        destination = self.root / path.lstrip("/")
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text(content)
        return destination

    def test_batocera_fresh_and_update(self):
        self.put("/etc/os-release", "NAME=Batocera.linux\nID=buildroot\n")
        self.put("/usr/share/emulationstation/themes/es-theme-carbon/theme.xml", "<theme/>")
        config = self.put("/userdata/roms/ports/starrider/starrider.conf", "# user controls\nfullscreen = off\n")
        state = self.put("/userdata/saves/starrider/NVRAM-modern.bin", "existing score state")
        seed = self.put("/userdata/roms/ports/starrider/assets/NVRAM-modern.bin", "existing asset seed")
        es = self.put("/userdata/system/configs/emulationstation/es_systems_starrider.cfg",
                      "<systemList><system><name>other</name><path>/keep</path></system></systemList>")
        self.run_install()
        self.assertEqual(config.read_text(), "# user controls\nfullscreen = off\n")
        self.assertEqual(state.read_text(), "existing score state")
        self.assertEqual(seed.read_text(), "existing asset seed")
        game = self.root / "userdata/roms/ports/starrider"
        self.assertEqual((game / "starrider").read_bytes(), EXECUTABLE.read_bytes())
        self.assertEqual((game / "starrider").stat().st_mode & 0o777, 0o755)
        roms = self.root / "userdata/roms/starrider"
        self.assertEqual((roms / "theme.xml").read_bytes(), (SOURCE / "packaging/batocera/theme.xml").read_bytes())
        self.assertIn("assets = /userdata/roms/ports/starrider/assets", Path(str(config) + ".dist").read_text())
        metadata = ET.parse(roms / "gamelist.xml")
        metadata.find("game/name").text = "My Star Rider"
        ET.SubElement(metadata.find("game"), "playcount").text = "42"
        metadata.write(roms / "gamelist.xml")
        old_video = (game / "assets/video/StarRider_Indexed.mp4").read_bytes()
        (self.assets / "video/StarRider_Indexed.mp4").write_bytes(b"updated media")
        self.run_install()
        self.assertEqual(ET.parse(roms / "gamelist.xml").findtext("game/name"), "My Star Rider")
        self.assertEqual(ET.parse(roms / "gamelist.xml").findtext("game/playcount"), "42")
        systems = ET.parse(es).getroot()
        self.assertEqual(len([s for s in systems.findall("system") if s.findtext("name") == "starrider"]), 1)
        self.assertEqual(systems.findtext("system/path"), "/keep")
        star_system = next(s for s in systems.findall("system") if s.findtext("name") == "starrider")
        self.assertEqual(star_system.findtext("emulators/emulator/cores/core"), "starrider")
        backups = list((self.root / "userdata/saves/starrider/install-backups").rglob("StarRider_Indexed.mp4"))
        self.assertTrue(any(p.read_bytes() == old_video for p in backups))
        self.assertEqual(state.read_text(), "existing score state")
        installed_media = game / "assets/video/StarRider_Indexed.mp4"
        installed_media.chmod(0o777)
        result = self.run_install("--assets", str(game / "assets"))
        self.assertNotIn("Install /userdata/roms/ports/starrider/assets/", result.stdout)
        self.assertEqual(installed_media.stat().st_mode & 0o777, 0o777)

    def test_default_bezel_and_explicit_overrides(self):
        self.put("/etc/os-release", "NAME=Batocera.linux\nID=buildroot\n")
        self.run_install()
        target = self.root / "userdata/roms/ports/starrider/assets/frontal/frontal-hd.bmp"
        self.assertEqual(target.read_bytes(), (SOURCE / "artwork/frontal-hd.bmp").read_bytes())
        target.write_bytes(b"synthetic installed artwork override")
        self.run_install()
        self.assertEqual(target.read_bytes(), b"synthetic installed artwork override")
        (self.assets / "frontal/frontal-hd.bmp").write_bytes(b"synthetic supplied artwork override")
        self.run_install()
        self.assertEqual(target.read_bytes(), b"synthetic supplied artwork override")

    def test_retropie_auto_preserves_other_systems_and_ownership(self):
        home = self.root / "home/arcade"
        (home / "RetroPie").mkdir(parents=True)
        (self.root / "opt/retropie").mkdir(parents=True)
        if os.geteuid() == 0:
            os.chown(home, 1000, 1000)
        self.put("/etc/emulationstation/es_systems.cfg", "<systemList><system><name>nes</name><path>/existing/nes</path></system></systemList>")
        self.run_install()
        config = home / ".emulationstation/es_systems.cfg"
        systems = ET.parse(config).getroot()
        self.assertEqual(len(systems.findall("system")), 2)
        self.assertEqual(systems.findall("system")[0].findtext("path"), "/existing/nes")
        self.assertEqual(systems.findall("system")[1].findtext("path"), "/home/arcade/RetroPie/roms/starrider")
        if os.geteuid() == 0:
            self.assertEqual(config.stat().st_uid, 1000)
            self.assertEqual((home / ".local/state/starrider").stat().st_uid, 1000)
            self.assertEqual((home / ".local").stat().st_uid, 1000)
            self.assertEqual((home / ".local/state").stat().st_uid, 1000)
        for directory in (home / ".local", home / ".local/state", home / ".local/state/starrider", home / ".emulationstation"):
            self.assertEqual(directory.stat().st_mode & 0o777, 0o755)
        self.assertTrue((home / "RetroPie/roms/starrider/theme.xml").exists())
        self.run_install()
        self.assertEqual(len(ET.parse(config).getroot().findall("system")), 2)

    def test_generic_es_and_fresh_defaults(self):
        (self.root / "home/user name").mkdir(parents=True)
        self.run_install("--profile", "emulationstation", "--home", "/home/user name", "--roms-dir", "/games/Star Rider")
        config = self.root / "home/user name/.config/starrider/starrider.conf"
        self.assertIn("nvram = /home/user name/.local/state/starrider/NVRAM-modern.bin", config.read_text())
        self.assertIn("fullscreen = desktop", config.read_text())
        launcher = self.root / "games/Star Rider/Star Rider.sh"
        subprocess.run(["sh", "-n", str(launcher)], check=True)
        self.assertIn("'/home/user name/.local/share/starrider/starrider'", launcher.read_text())

    def test_dry_run_and_malformed_metadata_do_not_publish(self):
        self.run_install("--profile", "batocera", "--dry-run")
        self.assertEqual(list(self.root.iterdir()), [])
        self.put("/userdata/system/configs/emulationstation/es_systems_starrider.cfg", "<broken")
        self.run_install("--profile", "batocera", success=False)
        self.assertFalse((self.root / "userdata/roms/ports/starrider/starrider").exists())

    def test_staging_symlink_escape_is_rejected(self):
        escape = self.base / "outside"
        escape.mkdir()
        (self.root / "userdata").symlink_to(escape, target_is_directory=True)
        result = self.run_install("--profile", "batocera", success=False)
        self.assertIn("escapes the target root", result.stderr)
        self.assertEqual(list(escape.iterdir()), [])

    def test_active_config_symlink_is_preserved(self):
        target = self.put("/userdata/system/custom-starrider.conf", "# custom linked config\n")
        link = self.root / "userdata/roms/ports/starrider/starrider.conf"
        link.parent.mkdir(parents=True)
        link.symlink_to(os.path.relpath(target, link.parent))
        self.run_install("--profile", "batocera")
        self.assertTrue(link.is_symlink())
        self.assertEqual(target.read_text(), "# custom linked config\n")

    def test_failed_publish_rolls_back_existing_files(self):
        old = self.put("/file-a", "original")
        install = module.Installer(self.root, Path("/state"), None, False)
        install.add(Path("/file-a"), content=b"replacement")
        install.add(Path("/file-b"), content=b"new file")
        publish = install.publish
        calls = 0
        def fail_once(*args):
            nonlocal calls
            calls += 1
            if calls == 2:
                raise OSError("injected copy failure")
            return publish(*args)
        install.publish = fail_once
        with self.assertRaisesRegex(OSError, "injected copy failure"):
            install.apply([Path("/state")])
        self.assertEqual(old.read_text(), "original")
        self.assertFalse((self.root / "file-b").exists())


unittest.main(argv=[sys.argv[0]])
