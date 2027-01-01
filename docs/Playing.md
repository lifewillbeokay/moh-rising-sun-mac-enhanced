# Playing Rising Sun Enhanced

[Build the app](BUILD_YOUR_OWN.md) and run `./scripts/run.sh` from the
repository folder. To launch from Finder, open `.build/Rising Sun Enhanced.app`.

[Shortcuts](#shortcuts) · [Display](#display) · [Frame rate](#frame-rate-and-renderer) · [Audio](#audio) · [Controls](#controls) · [Saves](#discs-settings-and-saves) · [Performance](#performance-diagnostics) · [All docs](README.md)

## Shortcuts

| Action | Default shortcut |
| --- | --- |
| Start or pause the game | Return |
| Confirm / back | E / C |
| Capture / release the mouse | Click in the game / Esc. **⌘L** toggles capture. |
| Open or close Mac settings | F1, Command + comma or controller Back |
| Open Display directly | View → Display Settings… |
| Toggle full screen | ⌃⌘F |
| Quick save / load | F5 / F8 |
| Toggle FPS / performance panel | ⌘F / F9 |

On some keyboards, hold **fn** with the function keys. With the pointer
free, **Esc** also opens settings. Settings pause play. Click to recapture
the mouse after closing them. The capture click never fires your weapon.

## Display

Open **F1 → Display**. Hover over a row or select it with a keyboard or
controller for an explanation. **Page Up** and **Page Down** jump between
sections.

A fresh install uses **3× resolution, 4:3, Direct, Native 60** and **Smooth
Motion off**. Updates keep your preferences. For widescreen, change **Game
aspect** to match your display. Start with **World field of view** at 100%.
The wider view already shows more on each side.

### Frame rate and renderer

Under **Timing**, choose how often the game updates and how it draws
the scene. For Native 60, select **Renderer → Direct** first. Quit and
reopen Enhanced if you changed the renderer, then choose **Game timing**.

| Game timing | What to expect in single-player missions |
| --- | --- |
| **Native 60** | Targets 59.94 updates per second with fresh input and a new view each time. Requires Direct. |
| **Performance** | Targets 29.97 updates per second and gives the game extra time for CPU and graphics work between video updates. Try this if combat or a scripted event seems off at 60 FPS. |
| **Enhanced** | Uses the same 30 FPS target with a smaller CPU allowance and the original graphics timing. |
| **Original** | Uses the original GameCube timing. Useful for comparing mission behavior. |

**Smooth Motion → Adaptive** adds intermediate views between game updates.
On supported displays it can show 60, 90 or 120 FPS while the game still
updates about 30 times per second. Turning it on during Native 60 selects
Performance. Selecting Native 60 turns Smooth Motion off. For a steady
30 FPS target with a fixed render scale, choose **Performance** and **Off**.
When importing older Smooth Motion settings, Enhanced maps Independent
to Off and both 60 FPS and Native to Adaptive.

With Direct and Adaptive, mouse or right-stick movement can turn your view
before the next game update on foot. Scopes, mounted guns and scripted
views keep their usual timing. Heavy effects can cause skipped intermediate
frames. See [Adaptive and aiming](SmoothMotion.md#controller-preview).

**Direct** draws supported solo scenes in Metal. Menus, movies, transitions
and unsupported scenes use the reference path. If geometry goes missing,
try **Reference** and relaunch. Menus and movies have their own frame rates.

### Screen and quality

| Setting | What it does |
| --- | --- |
| Render resolution | Choose 1×, 2×, 3× or 4×. Each step adds 640 pixels of internal width. The visible image depends on the game’s framing and your window. |
| Fit resolution to window | Picks the lowest scale that covers the current window in Retina pixels, up to 4×. Run it again after resizing. |
| Full screen | Switch between a window and full screen. |
| Game aspect | Choose 4:3, 16:10, 16:9 or 21:9. The wider campaign view stays visible behind the centered pause menu. The compass and ammo stay near the edges. The main menu keeps its original framing. |
| World field of view | Choose 90% to 130% in 5% steps. Higher values show more of the world and make distant objects look smaller. The weapon has its own view. |
| Anti-aliasing | Off, 2× or 4× MSAA. Smoother edges cost GPU time and memory. Switching can briefly pause play. |
| Anisotropic filtering | Original, 2×, 4×, 8× or 16×. Try 8× for sharper roads and floors viewed at an angle. |
| Movies & loading art | Bicubic smooths blocky pixels while keeping the original framing and source detail. In-engine scenes use the 3D resolution setting. |
| Persistent bodies | Keep fallen enemies visible after the game removes them. Off by default. Requires Direct and a restart. |

[Native 60](Native60.md#timing-and-picture-quality) can reduce 4× to 3× or
2× in busy scenes, including during motion blur. Direct with Adaptive on
a 60 Hz screen can also lower the resolution when it has extra pixels to
spare. **F9** marks a temporary reduction with an asterisk, such as
`1440px*`. Thin edges may soften. Window size, aspect and MSAA stay the same.

With [persistent bodies](PersistentBodies.md#which-bodies-stay), Enhanced stores
up to 32 visual copies across loaded areas and draws the nearest 16 in view.
Copies have no collision, items or AI. Unloading an area clears its copies.
Loading a save clears them all. To turn the effect off, set **Quality →
Persistent bodies → Off** and relaunch.

### Interface

- **Ammo and compass → Hide when idle** hides both after four seconds.
  Button presses, damage, ammo changes and low ammo bring them back.
- **Input hints** shows bindings for the last device used, including
  common tutorial prompts.
- **Pause on focus loss** pauses play when you switch apps.
- **Show FPS** and **Performance panel** toggle the [counters](#performance-diagnostics).

## Audio

Open **F1 → Audio**. Enhanced starts in stereo. Both audio options take
effect immediately and are saved between launches.

Enhanced automatically softens loud peaks in both modes. Intense battles
may sound quieter. Both ears get the same volume adjustment so the sound
keeps its direction. On the standard Mac audio output, Enhanced also
shortens its playback queue when audio arrives steadily. It rebuilds a
larger reserve if the queue runs low.

In solo missions, local sounds such as a burning fire fade in as you
approach and out as you leave. This works automatically in stereo and
Spatial Audio. Missions still control when sounds start and stop.

- **Spatial Audio** works with ordinary stereo headphones. In solo missions,
  sounds with a known position follow your view, even if you aim a mounted
  gun independently of your character. Shots stay at the firing point while
  moving sounds follow their source. Effects with only a compass bearing
  keep their original horizontal direction. Your own weapon stays centered.
  Music, movies and menus keep their original stereo placement.
- **Head Tracking** is optional. Turn on Spatial Audio first, wear compatible
  motion-sensing headphones such as AirPods Pro, face the screen and allow
  motion access when prompted. Turning your head left should move a sound
  straight ahead toward your right ear.
- **Recenter** sets straight ahead again. Face the screen before selecting it.

To try it at Pearl Harbor, listen for a plane firing overhead as you turn
the mounted gun. Each shot comes from where the plane was when it fired.
The game still controls how loud distant shots sound. If you load a save
mid-burst, shots already playing keep their saved direction until they
finish. New shots use the full firing position.

**On · Waiting** means Enhanced has no recent motion reading. Spatial Audio
still works with a fixed listening direction. If access is denied, check
**System Settings → Privacy & Security → Motion & Fitness**. Turn Spatial
Audio off for speakers or to return to stereo. This also turns
off head tracking.

## Controls

The keyboard, mouse and first connected macOS extended gamepad share
GameCube port 1. Connect the controller before launch or during play.
Check its name under **F1 → Controller**. Settings and input hints show
PlayStation names for DualShock 4 and DualSense.

The game uses GameCube prompts. These actions assume the default in-game
preset. South, East, West and North refer to the bottom, right, left and
top face buttons.

| GameCube input | Keyboard and mouse | Controller |
| --- | --- | --- |
| Control stick | W A S D | Left stick |
| C-stick | Captured mouse or I J K L | Right stick |
| R / fire | Left click | Right trigger |
| L / aim | Right click | Left trigger |
| A / confirm, use or reload | E | South |
| B / back or crouch | C | East |
| X / change weapon | R | West |
| Y / jump | Space | North |
| Z / throw grenade | Middle click | Right bumper |
| D-pad / left for melee | Arrow keys | D-pad |
| Start | Return | Menu |

Use the mouse on the mode selection, single-player main, difficulty and
pause screens. Hover to highlight a row or switch pause tabs. Click to
confirm or resume, and right-click to go back. Use the keyboard or
controller for profiles, in-game save slots and confirmation dialogs.
Mouse buttons explicitly bound to menu actions keep those bindings.

### Remap controls

Open **F1 → Keyboard & Mouse** or **F1 → Controller**. Click a row or
select it and press Return. Then press the new key or controller button,
or click a mouse button. Release held buttons before starting a new
assignment. The Controller tab listens to the device named in the prompt.

| Settings action | Keyboard | Controller |
| --- | --- | --- |
| Switch tabs | Left / Right or Tab | D-pad left / right or bumpers |
| Jump to a section | Page Down / Page Up | North for next section |
| Select a row | Up / Down | D-pad up / down |
| Change a setting | Return or Space | South |
| Clear a binding before capture | Delete | West |
| Cancel or go back | Esc | East outside controller capture |
| Close settings | F1 or ⌘, | Back / Options |

- **Keyboard & Mouse** accepts one key or mouse button per action.
  Keys use physical US positions. The **Move & look** section covers
  movement and camera keys. Controller bindings are independent.
- **Swap** exchanges two bindings. **Replace** clears the previous
  assignment. An empty row can **Move** an input from another row.
  Click **Clear binding** to remove an assignment during capture.
- Changes save automatically. **Restore defaults** resets only the
  current tab, including its preferences.
- **Crouch behavior** defaults to **Toggle** on each device. Choose
  **Hold** to stand on release if the press made you crouch. Release
  both controls if both devices use Hold. A Toggle press takes priority.
- **Wheel changes weapon** is off by default. With the mouse captured,
  scrolling either way advances to the next weapon. A trackpad swipe
  counts once. Wheel and Hold apply on foot with a recognized solo preset.

### Aim and rumble

| Where | Setting | How to use it |
| --- | --- | --- |
| Keyboard & Mouse | Mouse aiming | The default emulates the C-stick. Choose **Direct** for mouse movement to control your aim directly on foot. Mounted weapons and scripted sequences keep C-stick aiming. |
| Keyboard & Mouse | Direct zoom sensitivity | Choose 25%, 50%, 75% or 100% of normal sensitivity. Starts at 50%. Direct also uses your sensitivity and Y inversion settings. |
| Controller | Look sensitivity | Start at 100%. Choose 50% to 200% to adjust small right-stick movements. Full travel still reaches the same maximum turn rate. |
| Controller | Rumble strength | Leave **Vibrate** on in the game. Choose Off, 25%, 50%, 75% or 100%. Starts at 50%. Requires a controller whose haptics macOS supports. |

Pausing, switching apps or loading a state stops the current vibration.
The next game cue can start it again. If an input seems stuck after
switching apps, reconnecting, closing settings or loading a state, release
the button or center the stick before using it again.

## Discs, settings and saves

Create an in-game profile for long-term progress. Wait for the save
indicator to clear before quitting with **⌘Q**. Rebuilding preserves
your virtual card and settings. [Update instructions](BUILD_YOUR_OWN.md#updating)

[Add Disc 2](BUILD_YOUR_OWN.md#adding-disc-2) if needed. With both images
selected, Enhanced switches automatically when the game requests the other
disc, including after *Singapore Sling* and when replaying earlier missions.
A disc prompt may appear briefly while the drive changes. You can still
use **Disc → Insert Disc 1** or **Insert Disc 2**. Hold **Option** while
opening from Finder to choose different images.

### Quick saves and slots

- **F5** replaces the quick save. **F8** loads it and replaces your
  current progress. Wait for the save notification before quitting.
- **F1 → Saves** also offers five numbered slots with timestamps and
  overwrite confirmation. You can save from a mission or its **Start**
  pause menu. A paused save returns to that menu. Press Return to resume.
  Finish any in-game profile or card operation first.
- F8 and numbered slots automatically use the disc shown next to the
  timestamp. For older states without a label, insert the correct disc
  manually first. If a disc change is already in progress, close Settings
  and wait for it to finish before loading.
- Use the same build and disc setup for quick saves. A state can include
  virtual card data. Save to your profile before updating.

Older states keep their original soldier limit, even after a pause-menu
restart. For [20 soldier slots](Behavior.md#soldier-capacity) in missions
that previously used 15, load the mission from the campaign menu or
continue to the next mission.

### Files and backups

Under `~/Library/Application Support/Rising Sun Enhanced/`, Enhanced keeps
the virtual card in `GC/USA/Card A/` and save states in `StateSaves/`.
Mac settings live separately in the app’s user defaults.

When replacing a state or card save, Enhanced keeps the previous file
as `.bak`. At startup it can recover a damaged card file from that backup
and preserve the damaged version as `.damaged` or `.damaged.1`. The check
catches short files and invalid headers. It can miss damage inside a
file. Deleted profiles stay deleted.

## Performance diagnostics

**⌘F** toggles the top-right counter. With Smooth Motion active, **Display**
includes intermediate frames and **Game** counts game frames. Seeing
60 display FPS and 30 game FPS is normal with Adaptive.

**F9** toggles the top-left panel. It shows game FPS, game speed, internal
width, active samples, frame interval, CPU time and the number of gameplay
intervals of at least 50 ms. Pauses and loads can add to that count.
**1× AA** means multisampling is off.

A sustained slowdown, major hitch or audio underrun can generate a
[performance report](Performance.md#when-play-slows-down) under
`~/Library/Application Support/Rising Sun Enhanced/Performance/`.
Enhanced rotates up to eight local CSVs. Each covers up to 90 frames
and includes timings, mission identifiers and display settings. Reports
exclude screenshots, input recordings and game memory.

## Classic proof of concept

`./scripts/run.sh --classic` launches the 1× comparison build. Use X / Z
to confirm / go back, Return for Start, arrows to move, I J K L to look,
C S D for X Y Z, Q W for L R and T G F H for the D-pad. Classic keeps
a separate card under `~/Library/Application Support/Rising Sun Classic/`.
