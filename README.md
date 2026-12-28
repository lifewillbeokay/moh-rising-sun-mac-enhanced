# Rising Sun Enhanced

<p align="center">
  <img alt="macOS 14 or later on Apple silicon" src="https://img.shields.io/badge/macOS%2014%2B-Apple%20silicon-0A84FF?logo=apple">
  <img alt="Metal renderer" src="https://img.shields.io/badge/renderer-Metal-5E5CE6">
  <img alt="Static recompilation" src="https://img.shields.io/badge/game%20code-static%20recompilation-FF9F0A">
  <img alt="Experimental" src="https://img.shields.io/badge/status-experimental-FFD60A">
  <img alt="Game data not included" src="https://img.shields.io/badge/game%20data-not%20included-FF453A">
</p>

**Play Medal of Honor: Rising Sun on an Apple silicon Mac, built from your own GameCube discs.**

[Quick start](#get-rising-sun-enhanced) · [Build guide](docs/BUILD_YOUR_OWN.md) · [Controls and settings](docs/Playing.md) · [Report a problem](#report-a-problem)

## What Enhanced adds over Classic

Enhanced is the default Mac app. [Classic](docs/Playing.md#classic-proof-of-concept)
keeps the original gameplay, 1× resolution and fixed keyboard layout.
Run `./scripts/run.sh --classic` to compare. Each app has its own memory card.

### Graphics, controls and saves

- **Sharper graphics.** Enhanced starts at 3× resolution (1,920 pixels wide) in 4:3.
  [F1 → Display](docs/Playing.md#display) offers up to 4× resolution,
  4× MSAA for smoother edges, 16× anisotropic filtering for clearer
  roads and floors, and bicubic upscaling for movies and loading art.
- **Widescreen campaign.** Choose 16:10, 16:9 or 21:9 to see more at the
  sides. Adjust the field of view and pause without losing the wider view.
  The main menu and split screen keep the default 4:3 framing.
- **HUD and subtitles.** The compass and ammo counter stay near the screen
  edges in widescreen. Dialogue and objective backgrounds fit the visible
  lines of text.
- **[Remappable controls](docs/Playing.md#controls).** Play with WASD and a
  mouse or a gamepad. Choose direct mouse aim, adjust stick sensitivity
  and set hold or toggle crouch separately for each device. Input hints
  show your bindings.
- **[Quick saves](docs/Playing.md#quick-saves-and-slots).** Press **F5** to
  save or **F8** to load. Keep five additional checkpoints in numbered
  slots. Enhanced backs up replaced states and memory card saves.
- **Performance.** Enhanced [prepares shaders at launch](docs/Architecture.md#metal-and-scheduling)
  and speeds up [common CPU routines](docs/Architecture.md#campaign-cpu-profiles).
  Try **Game timing → Performance** in heavy battles without lowering
  resolution or anti-aliasing. Press **F9** to check frame times and game speed.

### Single-player fixes

- **Squadmates.** [Companions](docs/Navigation.md) can step out of doorways
  and your line of fire, stay closer when choosing cover and
  [turn toward incoming fire](docs/CompanionAwareness.md) while idle.
- **Enemy awareness.** Enemies can [hear nearby unsuppressed shots](docs/Behavior.md#nearby-gunfire).
  Mounted gunners now measure how close you are to the gun.
  The [hotel tank](docs/Behavior.md#7-hotel-tank-in-fall-of-the-philippines)
  can aim at its scripted target even if it stops just short of its marker.
- **[Reinforcements](docs/Behavior.md#soldier-capacity).** Newly loaded solo
  missions have room for 20 soldiers instead of 15. This reduces enemies
  disappearing and reappearing during crowded battles like the Burma finale.
- **Movement and cover.** Soldiers can [sidestep obstacles](docs/ObstacleAvoidance.md),
  retry stalled routes and avoid cover where scenery blocks their position.
- **[Mission progression](docs/Behavior.md#mission-progression).** Fixes
  cover the kitchen fires in *Day of Infamy*, town square gates and the
  tank escort in *Fall of the Philippines*, and stuck kitchen doors after
  loading a checkpoint in *Singapore Sling*.
- **Accuracy and medals.** [Scoring](docs/Scoring.md) credits overlapping
  shots separately and counts each shotgun shell once per enemy hit.
  Damage, medal thresholds and earned medals stay the same.

### Rendering and timing

- **[Native 60](docs/Native60.md)** targets 59.94 game updates per second
  during solo gameplay. New installations use Direct and Native 60 with
  interpolation off. Existing settings stay in place. To switch, select
  **F1 → Display → Renderer → Direct**, relaunch if needed and choose
  **Game timing → Native 60**. Internal resolution can drop in busy scenes.
- **[Adaptive Smooth Motion](docs/SmoothMotion.md)** adds intermediate frames
  at up to 120 displayed FPS when the screen and GPU allow. Gameplay still
  targets 30 updates per second. Smooth Motion works with either renderer
  and defaults to **Off**. With Direct on a 60 Hz screen, Adaptive can
  temporarily reduce supersampling in busy scenes. **F9** marks the
  actual render width with an asterisk while this happens.
- **[Direct rendering](docs/NativeRendering.md)** draws supported solo scenes
  directly in Metal. Menus, movies and unsupported scenes retain the
  reference path. With Direct and Adaptive together, on-foot
  aiming can show mouse or right-stick movement before the next game update.
- **[Persistent bodies](docs/PersistentBodies.md)** can keep up to 32 fallen
  soldiers across loaded areas and draw the nearest 16 in view. These
  visual copies have no collision or AI. In **F1 → Display**, choose
  **Direct**, turn on **Persistent bodies**, then quit and reopen Enhanced.

## Get Rising Sun Enhanced

You’ll need **macOS 14 or later**, a recent Xcode, and your own US GameCube
images (**GR8E69, revision 0**). Disc 1 is enough to start. You’ll need
Disc 2 later in the campaign. The [step-by-step guide](docs/BUILD_YOUR_OWN.md)
covers tools, supported formats and updates.

With Xcode set up and [Homebrew](https://brew.sh/) installed, open Terminal
and replace the example paths with your own.

```sh
brew install cmake ninja python pkgconf
git clone https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced.git
cd moh-rising-sun-mac-enhanced
./scripts/build.sh "/path/to/Disc 1.iso" "/path/to/Disc 2.iso"
./scripts/run.sh
```

The first build can take tens of minutes. It translates game code from your
disc into a local ARM64 module and signs `.build/Rising Sun Enhanced.app`
on your Mac. **Keep the app private and leave your images in place.** The
game reads them while you play.

## First game

| Action | Default controls |
| --- | --- |
| Confirm or go back | **E** or **C** |
| Start or pause | **Return** |
| Move and look | **W A S D** and mouse. Click to capture, **Esc** to release |
| Fire or aim | Left or right mouse button |
| Change controls, graphics or saves | **F1** or **⌘,** |
| Jump to resolution and display options | **View → Display Settings…** |
| Quick save or quick load | **F5** or **F8** |
| Toggle full screen | **⌃⌘F** |

On some Mac keyboards, hold **fn** with the function keys. The game shows
GameCube prompts. See the [button map](docs/Playing.md#controls) for their
keyboard and controller equivalents.

## Current status

Enhanced targets **59.94 FPS** in supported solo gameplay on a fresh
installation. The [campaign checks](docs/Native60.md) cover short replays
across all nine missions and [selected objectives](docs/Native60Flow.md).
Individual hits and AI decisions can still differ. Select **Game timing →
Performance** with Smooth Motion off for the previous 30 FPS target.

The Direct renderer still has [known image differences and frame pacing
issues](docs/NativeRenderingValidation.md#integrated-direct-renderer-on-apple-m1).
If you see missing geometry, switch back to **Reference** and relaunch.

## Frequently asked questions

**Do I need Dolphin or a separate decompilation checkout?**

No. The build downloads its dependencies and generates the game module on
your Mac. Metal handles rendering.

**Can I use a controller or direct mouse aim?**

Yes. Connect a macOS extended gamepad or open **F1 → Keyboard & Mouse**
and switch **Mouse aiming** to **Direct** for on-foot play. The default
mouse setting emulates the C-stick. Adjust right-stick response with
**F1 → Controller → Look sensitivity**. On compatible controllers, leave
**Vibrate** on in the game and set **Rumble strength** in the same
Controller tab.

**How do I switch discs and keep my progress?**

Select both images at setup. Choose **Disc → Insert Disc 2** when prompted.
Create an in-game profile for long-term saves. [Memory cards and quick saves](docs/Playing.md#discs-settings-and-saves)
live under `~/Library/Application Support/Rising Sun Enhanced/` and survive
rebuilding the app.

## Report a problem

[Open an issue](https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced/issues/new)
with your Mac model, macOS version, build commit (`git rev-parse --short HEAD`),
mission, steps to reproduce and what you expected to happen. For a slowdown,
press **F9** and include the FPS, speed and display settings. For a build
failure, paste the first error with personal paths removed.

Keep disc images, apps, generated code, screenshots, saves and full logs private.

## Build and contribute

Read [AGENTS.md](AGENTS.md) before opening a pull request against `main`.
Run the [source tests and boot checks](docs/Validation.md) for your change,
review `git diff --cached` and run `python3 scripts/check_tree.py` before pushing.

[Build guide](docs/BUILD_YOUR_OWN.md) · [Architecture](docs/Architecture.md) · [Campaign benchmarks](docs/Performance.md) · [Troubleshooting](docs/BUILD_YOUR_OWN.md#if-something-fails)

## Credits and license

Chris Sotraidis’s [BlueWake](https://github.com/chrissotraidis/bluewake),
[MeleePad](https://github.com/chrissotraidis/meleepad) and
[SunPad](https://github.com/chrissotraidis/sunpad) inspired the build process
and desktop controls. The port uses
[DolRecomp](https://github.com/chrissotraidis/DolRecomp),
[ModernGekko](https://github.com/chrissotraidis/ModernGekko),
[RecompCore](https://github.com/chrissotraidis/RecompCore) and work by
[the Dolphin project](https://github.com/dolphin-emu/dolphin).
The [matching decompilation](https://github.com/lifewillbeokay/moh-rising-sun)
is maintained separately. [Kyle Kroeger's Frontline PC project](https://github.com/kyleckroeger/moh-frontline-pc)
inspired the campaign replay and desktop input work. We use a
[pinned revision of his Rising Sun fork](docs/NativeEngine.md#source-and-boundaries)
to check native engine routines against the original game. Neither checkout
is required to build Enhanced.

Original project code is [GPL-3.0-or-later](LICENSE). Dependencies retain
their own licenses. This unofficial project was developed with Codex
assistance. Game content and trademarks belong to their respective owners
and are outside the project license.
