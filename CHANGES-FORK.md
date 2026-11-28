# Changes in this fork

Based on [Disonomouss/RDRVR](https://github.com/Disonomouss/RDRVR) 0.8.16.1 (commit `3164f27`).

## 0.8.16.1-fork.1

### Added

- **Weapon menu at the hand** (`[SlotMenu]`). Hold B or Y and a panel of your weapons opens at that hand, sorted into
  columns by kind. Move your hand over a weapon and let go to take it into that hand. It stays there until you pick
  another or holster it, whatever "Hold the grip to keep the gun" says. A short press still goes to the game.
  - New: `src/core/slot_menu.cpp`, `src/core/slot_menu.h`.
  - Changed: `holster.cpp/.h` (the draw request, and keeping the picked gun in hand), `controls.cpp` (the button),
    `menu.cpp` (drawing the panel, and the Holsters tab rows), `pose.cpp` (the owned weapons are reported while the
    menu is on), `bootstrap.cpp`, `CMakeLists.txt`, `config/RDRVR.ini`.
  - Settings: `Enabled` (1) and `HoldMs` (300, from 150 to 1000).
  - Log lines start with `[slotmenu]`.
- **Launcher: headset runtime and refresh rate.** The Graphics tab now starts with *Headset*:
  - *Headset runtime*: Windows default, SteamVR, Meta Horizon Link (direct), Virtual Desktop, any other runtime Windows
    lists, or whatever the file already names. Saving writes or removes the game folder's `RDRVR_xr_runtime.txt`. The
    registry is only read.
  - *Refresh rate*: `[XR] RefreshRate`.
  - New: `tools/launcher/Runtime.cs`. Changed: `Core.cs` (the runtime choice counts as a pending change, saved with
    the rest), `Launcher.cs`, `Graphics.cs` (13 new self-test checks), `build_launcher.ps1`.

### Changed

- **The launcher at start on other game builds.** `anchors::precheck_sig` accepts a build whose `BootDeviceInit`
  matches its full 32-byte signature at its usual address. The relocation search (`scan_build`) counts such a
  pre-checked anchor as found where it was checked, because once it's hooked its first bytes belong to the hook.
  Before, the launcher stayed shut on every build but the analysed one.
- **The launcher at start with a runtime file.** An `RDRVR_xr_runtime.txt` that names an installed runtime (listed
  in the registry's `AvailableRuntimes`, or one of SteamVR, Meta or Virtual Desktop by file name) no longer counts as
  "the simulator is deployed". Only a file naming something else still keeps the launcher shut.
- `tools/package.ps1` takes `-Suffix` (for example `-fork.1`) for the zip's name and version.

### Not changed

- No game files or anything taken from the game are in the repository or the zip. `research/` (your own `RDR.exe`)
  stays git-ignored.
- Nothing from Half-Life 2 VR or any other mod: no code, models, textures, sounds or fonts.
- Windows' OpenXR registry settings and the game's own graphics options aren't touched.
