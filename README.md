# Rising Sun Enhanced for Mac

**Rising Sun Enhanced** is the Apple silicon port of **Medal of Honor: Rising
Sun** for GameCube. It targets 30 FPS at normal game speed.
The Mac frontend adds configurable controls, local checkpoints, performance
monitoring and optional widescreen rendering. It starts in 4:3 at 3× resolution.
In solo missions, [Enhanced navigation](docs/Navigation.md) helps companions
move out of doorways and lets AI walkers steer around obstacles and choose
reachable routes between areas. [Enhanced AI](docs/Behavior.md) also keeps
delayed sounds separate for each listener, measures player proximity from
mounted guns and restores the correct companion zone after backtracking.
[Campaign scoring](docs/Scoring.md) keeps an ally’s shotgun pellets from
taking a player’s hit credit and counts a shell once per enemy hit.

**Bring your own discs.** This repository contains build tools, the Mac frontend,
tests and documentation. You generate a private ARM64 game module on your Mac.
The app also reads your images at run time. Keep them in place.

## Quick start

- Run `./scripts/run.sh` or open `.build/Rising Sun Enhanced.app` after building.
- Use **E** to confirm, **C** to go back, and **Return** for Start or pause.
- Click the game to capture the mouse. **Esc** releases it. **⌘L** toggles capture.
- **F1**, **⌘,** or controller **Back** opens settings over the game.
  **⌘F** toggles FPS. **⌃⌘F** toggles full screen.
- **F5** quick saves, **F8** quick loads and **F9** toggles performance details.
  On a Mac keyboard you may need to hold **fn** with these keys.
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

For a 16:9 display on the M1 MacBook Air, start with **16:9, 3×, 100% field
of view, anti-aliasing off and Enhanced CPU budget**. The wider camera
already adds horizontal coverage. Try 2× MSAA if jagged edges bother you.
The performance panel shows 1× AA when multisampling is off.

Open **F1 → Display** to cycle these settings.

| Setting | Effect |
| --- | --- |
| Game aspect | Original 4:3, 16:10, 16:9 or 21:9. Single-player gameplay shows more at the sides. Start or Return keeps the same view behind centered pause text. The front end and split screen stay in 4:3. |
| World field of view | Adjust the width and height of the view from 90% to 130% in 5% steps. 100% uses the original lens. The weapon has its own lens. |
| Anti-aliasing | Off, 2× or 4× Metal MSAA. Switching can briefly stall the game as Metal builds pipelines. Higher settings cost GPU time and memory. |
| Ammo and compass | Hide after four seconds of inactivity. Button presses, changes in ammunition, low ammo or damage bring them back. |
| Input hints | Briefly show your current key or mouse bindings in menus and on foot. Using the controller hides them. |
| Performance | Show FPS, game speed, internal width, active samples, frame interval, CPU time on the game thread and the count of gameplay intervals of at least 50 ms. Pauses and state loads can add to that count. |
| Pause on focus loss | Pause while another app has focus. Settings always pause play. |
| GameCube CPU budget | Enhanced (150%) lets the game do more CPU work per frame in single player. Choose Original (100%) to compare timing or troubleshoot a mission. |

The FPS counter appears in the top right, including in full screen. It measures
the frame rate of the game. Loading screens and movies can run at other rates.
The [benchmark](docs/Validation.md#benchmark-enhanced) checks the clock,
rendered frames and logical updates independently. The
[main deck test](docs/Validation.md#main-deck-replay) covers the explosions
in the opening mission and the boat in Pearl Harbor. Enhanced uses the
runtime's ARM64 compiler for [selected routines](docs/Architecture.md#enhanced-cpu-dispatch).

## Controls

The keyboard, mouse and first connected macOS extended gamepad share GameCube
port 1. The **Controls** menu shows the current controller. Connect it before
launch or during play. Face buttons are listed by position, so the mapping
works across button-label conventions. The game still draws its original
GameCube prompts. The Mac adds a temporary input guide for the default preset.

| GameCube input | Keyboard and mouse | Controller |
| --- | --- | --- |
| Control stick | W A S D | Left stick |
| C-stick | Captured mouse or I J K L | Right stick |
| R / fire | Left click | Right trigger |
| L / aim | Right click | Left trigger |
| A / confirm or use | E | South |
| B / back or crouch | C | East |
| X | R | West |
| Y / jump | Space | North |
| Z | Middle click | Right bumper |
| D-pad | Arrow keys | D-pad |
| Start | Return | Menu |

The actions assume the default in-game preset. Choose **Controls → Game
Settings** or press **F1** (fn-F1 on some keyboards). **Esc** releases
mouse capture first. With the pointer free, **Esc** opens settings.
Closing settings resumes a game paused by the overlay. Click to recapture.

| Settings action | Keyboard | Controller |
| --- | --- | --- |
| Switch tabs | Left / Right or Tab | D-pad left / right or bumpers |
| Select a row | Up / Down | D-pad up / down |
| Change a setting | Return or Space | South |
| Clear a binding | Delete | West |
| Cancel or back out | Esc | East outside controller capture |
| Close settings | F1 or ⌘, | Back / Options |

**Keyboard & Mouse** has one binding per action. Click a row or select it
and press Return, then press a key or click one of five mouse buttons.
For example, binding Fire to T releases left click for another action.
Keys use physical US positions. Mouse motion still controls the camera.

When importing older settings, a custom key takes priority over a default
mouse button. If both bindings were customized, the mouse button wins.
The previous T, Q and F alternatives are available to assign.

While assigning a controller button, East is a valid binding.
Press Esc to cancel or Back to close.
For an occupied input, **Swap** trades bindings and **Replace** clears
the previous owner. An empty row can **Move** the input from another row.
**Restore defaults** on Keyboard & Mouse resets both sets of bindings and
mouse settings together. Controller bindings and stick dead zone have
their own reset on **Controller**. Changes save automatically.

Scroll below the bindings on **F1 → Keyboard & Mouse** for sensitivity,
Y inversion and aiming options. Choose **Mouse aiming → Direct** for
displacement-based mouse look on foot. Set **Direct zoom sensitivity** to
25%, 50%, 75% or 100%.
The default is 50%. Direct look uses the existing sensitivity and Y inversion.
Mounted weapons, scripted sequences and split screen use the C-stick path.
C-stick remains the default for existing players and new installations.

The capture click never fires. Leaving the game window releases the mouse and
clears held inputs. If you return with a controller button held or a
stick tilted, release that button or recenter that stick to use it again.
Other controls remain available. The same rule applies on reconnect,
after closing Settings and after loading a state.

## Discs, settings and saves

The app can reuse disc locations saved by Classic. Hold Option at launch to
choose new images. With two images selected, use **Disc → Insert Disc 2** when
the game requests it. Select Disc 1 again the same way.

Enhanced has its own settings and virtual memory card under
`~/Library/Application Support/Rising Sun Enhanced/GC/USA/Card A/`.
Create a profile in the original menus. Wait for the save indicator to clear
before quitting with Command-Q. The Mac menu preferences are saved separately
in the app's user defaults.

### Quick saves and slots

During a mission, press **F5** to replace the quick state. **F8** restores it.
**F1 → Saves** provides the same actions plus five independent numbered
slots with local timestamps. The overlay asks before overwriting an occupied
slot. New states show their disc number next to the timestamp. Use
**Disc → Insert Disc 1** or **Insert Disc 2** before loading a state for
the other disc. Close Settings to let a pending disc change finish.
Older states have no disc label, so choose the correct disc manually.

Loading replaces your current progress. Wait for the save notification
before quitting. Use the same build and disc setup when restoring. State files
are private machine snapshots and can include the current virtual card state.
Continue to use the original profile saves for long-term progress.

Enhanced keeps states under `~/Library/Application Support/Rising Sun Enhanced/StateSaves/`.
It retains the previous file as `.bak` when replacing a state or memory card
save. On startup it can recover a structurally damaged Rising Sun card file
from its backup and preserve the damaged version as `.damaged`. Later
recoveries keep distinct copies such as `.damaged.1`. Deleted profiles
stay deleted. This check detects short files and invalid headers.
Damage confined to the payload can pass it.

### Performance diagnostics

Enhanced keeps the last 90 gameplay frames in memory. During a sustained
slowdown, major hitch or audio underrun it can write a small CSV under
`~/Library/Application Support/Rising Sun Enhanced/Performance/`. Up to
eight reports rotate locally. They contain timing, game update numbers,
mission identifiers and display settings. They contain no screenshots,
input recordings or game memory.

The [performance suite](docs/Performance.md) measures fixed sections of
your own checkpoints at 3× resolution, 16:9, 100% field width and 2× MSAA.
Use `python3 scripts/performance.py list` to check local coverage and
`python3 scripts/performance.py run` to test every registered scene.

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
