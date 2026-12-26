# Rising Sun Enhanced

<p align="center">
  <img alt="macOS 14 or later on Apple silicon" src="https://img.shields.io/badge/macOS%2014%2B-Apple%20silicon-0A84FF?logo=apple">
  <img alt="Metal renderer" src="https://img.shields.io/badge/renderer-Metal-5E5CE6">
  <img alt="Static recompilation" src="https://img.shields.io/badge/game%20code-static%20recompilation-FF9F0A">
  <img alt="Experimental" src="https://img.shields.io/badge/status-experimental-FFD60A">
  <img alt="Game data not included" src="https://img.shields.io/badge/game%20data-not%20included-FF453A">
</p>

**Play Medal of Honor: Rising Sun on an Apple silicon Mac, built from your own GameCube discs.**
Enhanced adds widescreen gameplay, higher render resolutions, remappable
keyboard, mouse and controller input, quick saves and fixes for campaign AI
and hit scoring.

[Build your own app](docs/BUILD_YOUR_OWN.md) · [Controls and settings](docs/Playing.md) · [Report a problem](#report-a-problem)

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

Enhanced targets **30 FPS** at normal game speed. A fresh build reached
*Day of Infamy* from a new memory card. [Eleven short replays](docs/Scoring.md#validation)
across all nine solo missions measured 29.96–29.98 FPS. Longer sessions,
mission transitions and multiplayer still need more testing.

- **Display.** The default is 3× resolution at 4:3. Choose **F1 → Display**
  for a wider solo view, up to 4× resolution and 4× MSAA. The front end
  and split screen stay in 4:3. Try **Game timing → Performance** for
  demanding battles or **Movies & loading art → Bicubic** for smoother
  upscaling. Both are optional.
- **Renderer.** Reference is the default. To try the experimental Metal
  path for solo gameplay, choose **F1 → Display → Renderer → Direct** and
  reopen Enhanced. Some [image differences and frame pacing issues](docs/NativeRenderingValidation.md#integrated-direct-renderer-on-apple-m1)
  remain. This choice works independently of Smooth Motion.
- **Smooth Motion.** Leave it **Off** (default) or choose
  [Adaptive](docs/NativeRendering.md) for smoother camera movement at up to
  120 FPS, depending on your display and GPU. Solo gameplay still targets
  29.97 updates per second.
- **Campaign.** [Companions can step out of doorways](docs/Navigation.md).
  [AI fixes](docs/Behavior.md) also cover delayed sounds, mounted guns
  and backtracking through companion zones.
- **Accuracy and medals.** [Hit credit](docs/Scoring.md) now separates
  overlapping shots and counts a shotgun shell once per enemy hit.
  Damage, medal thresholds and previously earned medals stay the same.

## Frequently asked questions

**Do I need Dolphin or a separate decompilation checkout?**

No. The build downloads its dependencies and generates the game module on
your Mac. Metal handles rendering.

**Can I use a controller or direct mouse aim?**

Yes. Connect a macOS extended gamepad or open **F1 → Keyboard & Mouse**
and switch **Mouse aiming** to **Direct** for on-foot play. The default
mouse setting emulates the C-stick. Adjust right-stick response with
**F1 → Controller → Look sensitivity**.

**How do I switch discs and keep my progress?**

Select both images at setup. Choose **Disc → Insert Disc 2** when prompted.
Create an in-game profile for long-term saves. [Memory cards and quick saves](docs/Playing.md#discs-settings-and-saves)
live under `~/Library/Application Support/Rising Sun Enhanced/` and survive
rebuilding the app.

**What is Classic?**

It’s the original boot proof of concept with a separate memory card.
`./scripts/run.sh` starts Enhanced. [Classic](docs/Playing.md#classic-proof-of-concept)
remains available for comparisons.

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
