# Rising Sun Enhanced

Play *Medal of Honor: Rising Sun* on an Apple silicon Mac with widescreen
support, higher resolutions and a **60 FPS target** in single-player missions.

This is an unofficial, experimental port. You build the app locally from
your own **US GameCube disc images**. The repository includes the source
and build tools. It contains no game data or ready-to-play app.

[Quick start](#get-rising-sun-enhanced) · [Build guide](docs/BUILD_YOUR_OWN.md) · [Player guide](docs/Playing.md) · [All docs](docs/README.md) · [Report a problem](#report-a-problem)

## What Enhanced adds over Classic

- **Higher resolution and widescreen.** Choose up to **4× internal resolution**
  (2,560 pixels wide), 4× MSAA and 16× anisotropic filtering. Play in 4:3,
  16:10, 16:9 or 21:9. Wider views show more of the scene and keep the
  compass and ammo near the edges.
- **[Native 60](docs/Native60.md).** The game can read input, update the world
  and draw a new frame about 60 times per second. Busy scenes can temporarily
  render at a lower resolution. You can also choose
  [30 FPS with optional interpolation](docs/Playing.md#frame-rate-and-renderer).
- **[Visual options](docs/Playing.md#screen-and-quality).** Soften blocky
  pixels in movies and loading screens, hide idle ammo and compass displays
  or keep [fallen soldiers](docs/PersistentBodies.md) visible until the area unloads.
- **[Audio](docs/Playing.md#audio).** Enhanced controls loud peaks during
  firefights and fades nearby ambient sounds in and out as you move.
  With Spatial Audio on, hear where shots came from as you turn
  or aim a mounted gun. Your own gun stays centered. Try stereo headphones
  on the Pearl Harbor deck. Compatible headphones also support head tracking.
- **[Controls](docs/Playing.md#controls) and [saves](docs/Playing.md#quick-saves-and-slots).**
  Remap keyboard, mouse and controller buttons, adjust aim and rumble, and
  keep a quick save plus five numbered slots. With both images selected,
  Enhanced switches discs automatically for missions and tagged saves.
- **[Squadmates](docs/Navigation.md) and [enemies](docs/Behavior.md).**
  Companions can step out of doorways and your line of fire. Soldiers can
  retry blocked routes, and enemies can hear nearby unsuppressed shots more
  reliably. Extra [soldier slots](docs/Behavior.md#soldier-capacity) reduce
  disappearing reinforcements in crowded battles.
- **[Campaign fixes](docs/Behavior.md#mission-progression).** Avoid getting
  stuck at the kitchen doors in *Singapore Sling* and the
  town square gates in *Fall of the Philippines*.
  [Accuracy and medal scoring](docs/Scoring.md) count overlapping hits and
  shotgun shells more consistently.

The build also produces [Classic](docs/Playing.md#classic-proof-of-concept)
for comparison. It uses the original gameplay, 1× resolution, a fixed
keyboard layout and a separate memory card.

## Get Rising Sun Enhanced

You’ll need **macOS 14 or later**, a recent Xcode with setup complete,
[Homebrew](https://brew.sh/) for the commands below and your own **GR8E69
revision 0** disc images. Disc 1 is enough to start. You’ll need Disc 2
later in the campaign.

Open Terminal and replace the example paths with your own. Omit the second
path if you’re starting with Disc 1 alone.

```sh
brew install cmake ninja python pkgconf
git clone https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced.git
cd moh-rising-sun-mac-enhanced
./scripts/build.sh "/path/to/Disc 1.iso" "/path/to/Disc 2.iso"
./scripts/run.sh
```

The first build can take tens of minutes. It translates the game code to
ARM64 and signs `.build/Rising Sun Enhanced.app` locally. You don’t need a
separate Dolphin installation or a decompilation checkout. **Keep the app
private and leave the images in place.** The game reads them while you play.

[Supported images](docs/BUILD_YOUR_OWN.md#what-you-need) · [Add Disc 2](docs/BUILD_YOUR_OWN.md#adding-disc-2) · [Update](docs/BUILD_YOUR_OWN.md#updating) · [Troubleshoot](docs/BUILD_YOUR_OWN.md#if-something-fails)

## First game

Press **Return** for Start, **E** to confirm and **C** to go back.
Create an in-game profile to keep your progress across builds. Move with
**WASD**, click to capture the mouse and press **Esc** to release it.

| Action | Shortcut |
| --- | --- |
| Open controls, display, audio and saves | **F1** or **⌘,** |
| Quick save / load | **F5** / **F8** |
| Toggle full screen | **⌃⌘F** |
| Show FPS / performance details | **⌘F** / **F9** |

Hold **fn** if your Mac uses the function keys for brightness or volume.
New installations start at **3×, 4:3, Direct, Native 60**. Existing settings
carry over. See [Display](docs/Playing.md#display) to switch to widescreen
or change the frame rate. To enable Spatial Audio, open **F1 → Audio**.

## Current status

We’ve tested single-player on an **M1 MacBook Air**, including
[short replays across all nine missions](docs/Native60.md#pacing-on-60-hz-displays)
and [selected objectives](docs/Native60Flow.md). **Multiplayer and co-op
are untested.** Frame rate varies by scene. Recoil and individual combat
outcomes can differ at 60 FPS.

If a mission behaves unexpectedly, try **Game timing → Performance** with
**Smooth Motion → Off**. For missing geometry, choose **Renderer → Reference**
and relaunch. Both settings are under **F1 → Display**.

## Report a problem

[Open an issue](https://github.com/lifewillbeokay/moh-rising-sun-mac-enhanced/issues/new)
with your Mac model, macOS version, commit (`git rev-parse --short HEAD`),
mission and steps to reproduce. Include what you expected and what happened.
For slowdowns, include the **F9** readings and display settings. For build
failures, paste the first error with personal paths removed.

Keep disc images, apps, generated code, screenshots, saves and full logs private.

## Build and contribute

Start with the [documentation index](docs/README.md) and [contributor instructions](AGENTS.md).
Run the relevant [tests](docs/Validation.md#reproduce-a-boot), review
`git diff --cached` and run `python3 scripts/check_tree.py` before pushing.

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
to check native engine routines against the original game.

Original project code is [GPL-3.0-or-later](LICENSE). Dependencies retain
their own licenses. This unofficial project was developed with Codex
assistance. Game content and trademarks belong to their respective owners
and are outside the project license.
