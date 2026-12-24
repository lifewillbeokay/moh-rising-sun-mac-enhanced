# Rising Sun Enhanced for Mac

**Rising Sun Enhanced** is the Apple silicon port of **Medal of Honor: Rising
Sun** for GameCube. The Mac frontend adds live Metal resolution scaling, a
toggleable FPS counter, mouse look and in-game keyboard, mouse and gamepad
bindings. It keeps the original 4:3 picture and game timing. The performance
target is a stable 30 FPS in gameplay.

**Bring your own discs.** This repository contains build tools, the Mac frontend,
tests and documentation. You generate a private ARM64 game module on your Mac.
The app also reads your images at run time. Keep them in place.

## Quick start

- Run `./scripts/run.sh` or open `.build/Rising Sun Enhanced.app` after building.
- Use **E** to confirm, **C** to go back, and **Return** for Start or pause.
- Click the game to capture the mouse. **Esc** releases it. **⌘L** toggles capture.
- **F1**, **⌘,** or controller **Back** opens settings over the game.
  **⌘F** toggles FPS. **⌃⌘F** toggles full screen.
- Change resolution in **Display → Render Resolution**. The app keeps the
  selected scale until you change it. It never lowers the resolution in play.

The [validation notes](docs/Validation.md) describe the tested part of *Day of
Infamy*, how to measure speed, and what still needs hardware and campaign tests.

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
and compiles the game module and signs the app bundles locally.
Set `JOBS=3` before the build command to reduce compiler memory use. Rerun
the same command to rebuild incrementally.

`run.sh` uses the paths from the last successful disc preparation. You can
also run `open ".build/Rising Sun Enhanced.app"`. On first launch from Finder,
select your disc images together. The app remembers their paths. Hold Option
at startup to choose again. If a disc moves, repeat the build command with
the new paths to update the script too.

## Display

Enhanced starts at **3×** (1,920 pixels wide). Select **1×**, **2×**, **3×**
or **4×** in the Display menu. These settings multiply each dimension of the
internal GameCube framebuffer. The visible image depends on the game’s
viewport and the size of your Mac window. The highest setting renders
16 times as many pixels as native. The menus, movies
and textures still use the original assets.

The FPS counter appears in the top right, including in full screen. It measures
the frame rate of the game. Loading screens and movies can run at other rates.
The [benchmark](docs/Validation.md#benchmark-enhanced) checks the clock,
rendered frames and logical updates independently. The
[main deck test](docs/Validation.md#main-deck-replay) covers the explosions
in the opening mission. Enhanced uses the runtime's ARM64 compiler for
[selected rendering routines](docs/Architecture.md#enhanced-cpu-dispatch).

## Controls

The keyboard, mouse and first connected macOS extended gamepad share GameCube
port 1. The **Controls** menu shows the current controller. Connect it before
launch or during play. Face buttons are listed by position, so the mapping
works across button-label conventions. The game still shows GameCube prompts.

| GameCube input | Keyboard and mouse | Controller |
| --- | --- | --- |
| Control stick | W A S D | Left stick |
| C-stick | Captured mouse or I J K L | Right stick |
| R / fire | Left click or T | Right trigger |
| L / aim | Right click or Q | Left trigger |
| A / confirm or use | E | South |
| B / back or crouch | C | East |
| X | R | West |
| Y / jump | Space | North |
| Z | Middle click or F | Right bumper |
| D-pad | Arrow keys | D-pad |
| Start | Return | Menu |

The actions assume the default in-game preset. Choose **Controls → Game
Settings** or press **F1** (fn-F1 on some keyboards). **Esc** releases
mouse capture first. With the pointer free, **Esc** opens settings. The
game keeps running with neutral input while you edit. Use the game's Start
button first if you need to pause.

| Settings action | Keyboard | Controller |
| --- | --- | --- |
| Switch tabs | Left / Right or Tab | D-pad left / right or bumpers |
| Select a row | Up / Down | D-pad up / down |
| Change a setting | Return or Space | South |
| Clear a binding | Delete | West |
| Cancel or back out | Esc | East outside controller capture |
| Close settings | F1 or ⌘, | Back / Options |

Click a row or select it and press Return, then press the desired key,
mouse button or controller button. The keyboard uses physical US key
positions. The mouse tab accepts five buttons. While assigning a controller
button, East is a valid binding. Press Esc to cancel or Back to close.
For an occupied input, **Swap** trades bindings and **Replace** clears
the previous owner. An empty row can **Move** the input from another row.
**Restore defaults** applies only to the current input tab. Changes save
automatically. The Mouse and Controller tabs also adjust sensitivity,
vertical mouse inversion and stick dead zone.

Mouse aim goes through the game's C-stick response curve and turn-speed limit.
The capture click never fires. Leaving the game window releases the mouse and
clears held inputs.

## Discs, settings and saves

The app can reuse disc locations saved by Classic. Hold Option at launch to
choose new images. With two images selected, use **Disc → Insert Disc 2** when
the game requests it. Select Disc 1 again the same way.

Enhanced has its own settings and virtual memory card under
`~/Library/Application Support/Rising Sun Enhanced/GC/USA/Card A/`.
Create a profile in the original menus. Wait for the save indicator to clear
before quitting with Command-Q. The Mac menu preferences are saved separately
in the app's user defaults.

### Classic proof of concept

`./scripts/run.sh --classic` launches the 1× boot reference with its original
keyboard layout and separate card. Classic uses X / Z to confirm / go back,
Return for Start, arrows to move, I J K L to look, C S D for X Y Z, Q W for
L R and T G F H for the D-pad. Its saves remain under
`~/Library/Application Support/Rising Sun Classic/`.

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
and [MeleePad](https://github.com/chrissotraidis/meleepad). The Display and
Controls menus draw on BlueWake's desktop controls and
[SunPad](https://github.com/chrissotraidis/sunpad)'s live render scale and FPS
toggle. The build uses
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
