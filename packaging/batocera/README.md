# Star Rider cabinet packaging

Use `bash tools/build_batocera_native.sh --assets /path/to/assets --install`
to deploy the built executable, user-supplied assets, configuration, launcher
and text metadata. `--install-dry-run` prints the plan; `--install-root DIRECTORY`
stages a target filesystem tree. See [installation behavior](../../docs/LINUX-INSTALL.md).

The system XML belongs under `/userdata/system/configs/emulationstation/`.
The launcher, gamelist and text-only theme belong under `/userdata/roms/starrider/`.
Optional frontend artwork is supplied and configured separately by the user.

Back up destination files before deployment. Stop/restart EmulationStation
gracefully so it does not overwrite updated metadata with stale in-memory data.
The installer preserves active configuration and NVRAM and publishes defaults
as `.dist` files. It does not run offline media conversion.
