# Rising Sun Classic for Mac

A bootable Apple silicon build of **Medal of Honor: Rising Sun** for GameCube.
The first milestone is the original US game at 1× internal resolution, 4:3,
with its original controls, missions and rules. The repository name leaves room
for future work. Classic ships no gameplay patches.

**Bring your own discs.** This repository contains build tools, the Mac frontend,
tests and documentation. You generate a private ARM64 game module on your Mac.
The app also reads your images at run time. Keep them in place.

## What works

On an M1 MacBook Air, the packaged app played the startup movies, created a
profile on a fresh virtual memory card and entered **Day of Infamy**. The crew
moved in the opening scene and the pause menu showed **Get Topside**.
The automated run used simulated GameCube pad input.

The [M1 benchmark](docs/Validation.md#measure-game-speed) reached real-time
GameCube speed at about 30 FPS in the opening mission, including walking and
turning the camera. The game still controls its own frame rate. Both discs
passed validation. This is an early build and brief stutters are possible.
Later missions, the in-game disc change, physical controllers and multiplayer
remain untested.

## Build and play

Use an Apple silicon Mac with a native ARM64 shell, recent Xcode with the
macOS SDK and C++23 support, Git, CMake, Ninja, Python 3.10+ and pkg-config.
The build targets macOS 14 or later. Testing used macOS 26.7.3 with Xcode
27.3. Allow several GB of free space beyond the images and internet access
for the initial dependency checkout. The first build can take tens of minutes.

1. Install Xcode and finish its first-run setup. With Homebrew, install the
   remaining tools using `brew install cmake ninja python pkgconf`.
2. Use your US **GR8E69 revision 0** GameCube images. Supply Disc 1 first.
   Disc 2 is optional for booting. The reader supports raw ISO/GCM, images
   with directly readable NKit ISO filesystems and sparse 2 MiB-block CISO.
   Extract archives before building.
3. Run the following with the paths to your own files.

```sh
git clone https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced.git
cd moh-rising-sun-mac-enhanced
./scripts/build.sh "/path/to/Disc 1.iso" "/path/to/Disc 2.iso"
./scripts/run.sh
```

The build fetches pinned dependencies, checks the disc executables, generates
and compiles the game module and signs `.build/Rising Sun Classic.app` locally.
Set `JOBS=3` before the build command to reduce compiler memory use. Rerun
the same command to rebuild incrementally.

`run.sh` uses the paths from the last successful disc preparation. You can
also run `open ".build/Rising Sun Classic.app"`. On first launch from Finder,
select your disc images together. The app remembers their paths. Hold Option
at startup to choose again. If a disc moves, repeat the build command with
the new paths to update the script too.

## Playing

Focus the game window. The runtime maps keyboard input to GameCube port 1.
Press **Return** for Start and **X** to confirm. The game displays GameCube
button names throughout.

| GameCube input | Mac keys |
| --- | --- |
| Start / pause | Return |
| A, B | X, Z |
| X, Y, Z | C, S, D |
| L, R | Q, W |
| Control stick | Arrow keys |
| C stick, up / down / left / right | I / K / J / L |
| D-pad, up / down / left / right | T / G / F / H |

Create a profile using the original menus. The normal virtual memory card is
under `~/Library/Application Support/Rising Sun Classic/GC/USA/Card A/`.
Back up that folder before experimenting with saves. Wait for the save
indicator to clear before quitting with Command-Q.

With two images selected, use **Disc → Insert Disc 2** when the game requests
it. Select Disc 1 again the same way. If the menu is missing, relaunch with
both images selected.

## Development

The [architecture notes](docs/Architecture.md) explain the original loader,
the optional byte-verified matching reconstruction, the native module and
the Dolphin-derived services. No separate Dolphin installation is needed.
[Build checks and troubleshooting](docs/Validation.md) cover a local boot test
and how to diagnose startup failures.

**Keep all build products private.** The app contains translated game code.
Never publish it, generated C, game binaries, images, screenshots, logs or
saves. The project uses a Git allowlist and `python3 scripts/check_tree.py`
to check the index before publishing. Review the actual diff as well.

## Credits and license

The structure follows Chris Sotraidis's [BlueWake](https://github.com/chrissotraidis/bluewake)
and [MeleePad](https://github.com/chrissotraidis/meleepad). The build uses
[ModernGekko](https://github.com/chrissotraidis/ModernGekko),
[RecompCore](https://github.com/chrissotraidis/RecompCore),
[DolRecomp](https://github.com/chrissotraidis/DolRecomp) and work by the
[Dolphin project](https://github.com/dolphin-emu/dolphin). The
[matching decompilation](https://github.com/lifewillbeokay/moh-rising-sun)
is a separate project.

Original project code is licensed under [GPL-3.0-or-later](LICENSE).
Dependencies retain their own licenses. Game content and trademarks belong
to their respective owners and are excluded from this license. This is an
unofficial project developed with Codex assistance.
