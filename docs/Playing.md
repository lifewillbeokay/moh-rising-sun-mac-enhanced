# Playing Rising Sun Enhanced

[Build the app](BUILD_YOUR_OWN.md) first. Launch it with `./scripts/run.sh`
from the checkout or open `.build/Rising Sun Enhanced.app` in Finder.

[Display](#display) · [Controls](#controls) · [Disc changes and saves](#discs-settings-and-saves) · [Performance](#performance-diagnostics)

## Shortcuts

- Use **E** to confirm, **C** to go back, and **Return** for Start or pause.
- Click during play to capture the mouse. **Esc** releases it. **⌘L** toggles capture.
- Hover and click on the campaign mode screen and Start menu. Right-click goes back.
- **F1**, **⌘,** or controller **Back** opens settings over the game.
  **⌘F** toggles FPS. **⌃⌘F** toggles full screen.
- **F5** quick saves, **F8** quick loads and **F9** toggles performance details.
  On a Mac keyboard you may need to hold **fn** with these keys.
- Choose **Rising Sun Enhanced → Settings…** for controls, display and saves.
  **View → Display Settings…** jumps to the resolution row. View also has
  quick commands for FPS, the performance panel, mouse capture and full screen.

## Display

Enhanced starts at **3×** (1,920 pixels wide). Select **1×**, **2×**, **3×**
or **4×** in the Display tab. These settings multiply each dimension of the
internal GameCube framebuffer. The visible image depends on the game’s
viewport and the size of your Mac window. The highest setting renders
16 times as many pixels as native. The menus, movies
and textures still use the original assets.

For a 16:9 display on the M1 MacBook Air, try **16:9, 3×, 100% field
of view, 2× MSAA and Performance timing**. Leave Smooth Motion off for
the most consistent pacing in heavy effects. Enable it for extra views
when the GPU has time. Bicubic filtering can soften movies and loading art.
The wider camera already adds horizontal coverage. The performance panel
shows 1× AA when multisampling is off.

Open **F1 → Display** and scroll through **Screen**, **Quality**,
**Interface** and **Timing**. Hover over a setting or select it with the
keyboard or controller to see what it does. Page Up and Page Down jump
between sections.

| Setting | Effect |
| --- | --- |
| Render resolution | Cycle through 1×, 2×, 3× and 4×. |
| Fit resolution to window | Applies the lowest 1×–4× scale that covers the selected game aspect in the current window, up to the 4× cap. This one-time choice uses Retina pixels and stays fixed until you change it. |
| Full screen | Switch between a window and full screen. |
| Game aspect | Original 4:3, 16:10, 16:9 or 21:9. Single-player gameplay shows more at the sides. The compass keeps its original left margin. Ammo, grenades and the weapon name keep their original right margins. Start or Return keeps the same view behind centered pause text. The front end and split screen stay in 4:3. |
| World field of view | Adjust the width and height of the view from 90% to 130% in 5% steps. 100% uses the original lens. The weapon has its own lens. |
| Anti-aliasing | Off, 2× or 4× Metal MSAA. Switching can briefly stall the game as Metal builds pipelines. Higher settings cost GPU time and memory. |
| Anisotropic filtering | Original, 2×, 4×, 8× or 16×. Try 8× for angled surfaces such as floors and roads. Direct applies the override to filtered textures with mipmaps. Reference uses the backend setting. |
| Movies & loading art | Choose Bicubic to smooth supported movie frames and loading art at the selected scale. Original keeps the standard filter. |
| Persistent bodies | Off by default. Keep fallen enemies visible with Direct after they leave play. Restart to apply. |
| Ammo and compass | Hide after four seconds of inactivity. Button presses, changes in ammunition, low ammo or damage bring them back. |
| Input hints | Briefly show the current keyboard, mouse or controller bindings in menus and on foot. Show the matching binding for ACTION, JUMP, CROUCH, AIM and FIRE tutorial messages. |
| Pause on focus loss | Pause while another app has focus. Settings always pause play. |
| Show FPS · ⌘F | Show the frame rate. |
| Performance panel · F9 | Show FPS, game speed, internal width, active samples, frame interval, CPU time on the game thread and the count of gameplay intervals of at least 50 ms. Pauses and state loads can add to that count. |
| Game timing | Native 60 is the fresh-install default with Direct. Performance and Enhanced target 30 FPS. Original restores GameCube timing. |
| Smooth Motion | Off by default. Adaptive adds frames up to 120 FPS. With Direct on a 60 Hz screen, it can trade a little fine detail for steadier motion. |
| Renderer | Direct by default. Use Reference for compatibility. Quit and reopen Enhanced to apply a change. |

**Direct** draws supported solo gameplay scenes in Metal without decoding
the GameCube graphics commands. Enhanced keeps the reference path for
menus, transitions and unsupported scenes. Direct works with both **Off**
and **Adaptive**. If you see missing geometry or
other visual issues, switch back to **Reference** and relaunch.

**Persistent bodies** is a [Direct renderer experiment](PersistentBodies.md).
Under **Timing**, choose **Renderer → Direct**. Under **Quality**, turn
on **Persistent bodies**, then quit and reopen Enhanced. The game remembers
this choice. Switching back to Reference disables the effect.
Enhanced remembers up to 32 fallen soldiers across loaded areas and
draws up to 16 at once, closest first. Turn around and earlier bodies
can come back into view. At capacity, a new copy can replace an older,
distant one outside the camera view. If all 32 are in view, Enhanced
skips the new copy. Copies have no collision, items or AI. Unloading an
area clears its copies. Loading a save clears them all. Launch normally
to turn the experiment off.

New installs use **[Native 60](Native60.md)**. Existing preferences are
preserved. Native 60 targets 59.94 game updates per
second. Choose **Renderer → Direct** and restart Enhanced if needed. Then
cycle **Game timing** past **Performance** to **Native 60**. Selecting
Native 60 switches Smooth Motion off. Selecting Adaptive switches game
timing back to Performance. To return to the previous game rate without
interpolation, cycle Game timing back to Performance.

Busy scenes can temporarily render at 2× or 3× when you select 4×.
**F9** shows the actual width with an asterisk during a reduction.
Menus, movies and transitions retain their own timing. Use Performance
if you see unusual mission behavior or prefer consistent detail.

**Performance** gives the game more time to finish CPU and graphics commands
between video updates. The timing setting itself leaves resolution and anti-aliasing alone.
It can cost more CPU time on the Mac. If a mission behaves differently, try
**Enhanced** or **Original**. The separate **Performance panel · F9** row toggles
the on-screen measurements.

**Bicubic** preserves the game's framing. Text, progress indicators and
icons draw separately. Low-resolution footage still has the detail limits
of the source. In-engine scenes use the ordinary 3D resolution setting.
In solo play, the black panels behind objectives and dialogue fit the
visible lines. A single subtitle takes up one row. The yellow flash after
defending the California covers the full widescreen view.

**Smooth Motion** has two settings. **Off** shows only game frames.
[Adaptive](NativeRendering.md) adds intermediate frames to target 60, 90
or 120 FPS on a 60, 90 or 120 Hz screen. This feature is experimental.
Old Smooth Motion preferences migrate to Off for Independent or Adaptive
for the former 60 FPS and Native options. They never enable Native 60 game timing.

With **Direct** on a **60 Hz** screen, Adaptive treats the selected resolution
as a ceiling. If drawing the scene twice takes too long, it can draw both
frames at a lower internal resolution. The performance panel (**F9**) shows
the actual width, for example `1440px*`. The asterisk means Adaptive has
reduced the extra detail above the window's pixel count. Thin lines and
text can look softer. The window size, aspect ratio and anti-aliasing stay
the same. Detail returns in steps when the scene gets cheaper to draw.
Choose **Off** for a fixed render resolution. In a large or full-screen
window there may be no extra pixels to spare, so frame rate can still dip.

With **Direct** rendering and **Adaptive**, a recent right-stick movement
can turn the world view before the next gameplay update. This is automatic
in solo play on foot with the standard look axes. The mouse aiming setting
is independent. Scopes, mounted guns and scripted views retain their usual
timing. [How the controller preview works](SmoothMotion.md#controller-preview)

With Adaptive the game continues to process input and simulate the world at about
30 updates per second. Some characters, effects and UI elements
still move at that rate. The app skips intermediate views during heavy
GPU load or scene changes. If motion looks uneven or controls feel late,
choose **Off**. See the [measurements and limits](SmoothMotion.md).

The top-right counter shows the game frame rate, including in full screen.
With Smooth Motion active it also shows the rate of frames presented by
Metal. The top-left panel still measures the game. Loading screens and
movies can run at other rates.
The [benchmark](Validation.md#benchmark-enhanced) checks the clock,
rendered frames and logical updates independently. The
[main deck test](Validation.md#main-deck-replay) covers the explosions
in the opening mission and the boat in Pearl Harbor. Enhanced uses the
runtime's ARM64 compiler for [selected routines](Architecture.md#enhanced-cpu-dispatch).

## Controls

The keyboard, mouse and first connected macOS extended gamepad share GameCube
port 1. **F1 → Controller** shows the current controller. Connect it before
launch or during play. The game still draws its original GameCube prompts.
Enhanced adds a temporary guide using the last device you used and your
current bindings. Both the guide and Settings show PlayStation button
names for DualShock 4 and DualSense. Other pads use button positions.

On the mode selection, single-player main and difficulty screens, move the
mouse over a row to highlight it and click to confirm. In single-player
pause, hover over a tab to change pages or click **Press START to resume
mission**. If the mouse was captured before pausing, it returns to aiming
on resume. Switching apps or opening Mac settings cancels capture.

Keep using the keyboard or controller for profiles, save slots, confirmation
dialogs and other unsupported screens. Mouse buttons assigned explicitly
to Start, Confirm, Back or a D-pad direction keep that binding in menus.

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

The actions assume the default in-game preset. Choose **Rising Sun Enhanced →
Settings…** or press **F1** (fn-F1 on some keyboards). **Esc** releases
mouse capture first. With the pointer free, **Esc** opens settings.
Closing settings resumes a game paused by the overlay. Click to recapture.

| Settings action | Keyboard | Controller |
| --- | --- | --- |
| Switch tabs | Left / Right or Tab | D-pad left / right or bumpers |
| Jump to a section | Page Down / Page Up | North for next section |
| Select a row | Up / Down | D-pad up / down |
| Change a setting | Return or Space | South |
| Clear a binding before capture | Delete | West |
| Cancel or back out | Esc | East outside controller capture |
| Close settings | F1 or ⌘, | Back / Options |

**Keyboard & Mouse** has one binding per action. Click a row or select it
and press Return, then press a key or click one of five mouse buttons.
For example, binding Fire to T releases left click for another action.
Keys use physical US positions. Mouse motion still controls the camera.
During single-player missions the action names follow the game's current
control preset. The GameCube button names stay visible to help you match
the original menu prompts.

Both input tabs group settings under inline headings, just like Display.
**Buttons** lists the bindings. **Keyboard & Mouse** adds **Move & look**
for movement and camera keys. **Preferences** groups each device's settings.
Scroll through the list or use the section shortcuts above.

**Crouch behavior** is saved separately under **Keyboard & Mouse** and
**Controller**. Both default to **Toggle**. Press once to crouch and again
to stand. Choose **Hold** to stand on release after your press caused a
crouch. An existing crouch stays intact. If both devices use Hold, release
both controls to stand. A Toggle press takes priority over a pending stand.

**Keyboard & Mouse → Wheel changes weapon** is off by default. When enabled
with the mouse captured, scrolling either way advances to the next weapon.
A trackpad swipe counts once and momentum events are ignored.

Hold and wheel changes apply on foot in single-player missions. If the
game assigns more than one action to a button or the mapping is unknown,
the original button behavior stays in effect.

When importing older settings, a custom key takes priority over a default
mouse button. If both bindings were customized, the mouse button wins.
The previous T, Q and F alternatives are available to assign.

In **Controller**, select an action and press a fresh button on the
controller named in the prompt. East and West are both valid bindings.
If you switch apps, return to the game and release held buttons first.
The prompt stays open. During capture on either input tab, click
**Clear binding** to remove the assignment, Esc to cancel or Back to close.
For an occupied input, **Swap** trades bindings and **Replace** clears
the previous owner. An empty row can **Move** the input from another row.
**Restore defaults** resets only that tab's bindings and preferences,
including its crouch behavior. Changes save automatically.

**Controller → Look sensitivity** changes right-stick response from 50%
to 200%. Start at 100%. Lower values help with small aiming adjustments.
Higher values turn faster with less stick travel. Full deflection still
reaches the same maximum turn rate. Movement and mouse aim are independent.

**Controller → Rumble strength** starts at 50%. Choose **Off**, 25%, 50%,
75% or 100%. Leave **Vibrate** enabled in the game's own options. Enhanced
uses the game's vibration cues on the controller shown for port 1 when
macOS supports its haptics. Pausing, switching apps or loading a state
stops the current vibration. It takes a fresh cue to start another one.

Choose **Keyboard & Mouse → Preferences** for sensitivity, Y inversion
and aiming options. Choose **Mouse aiming → Direct** for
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

Enhanced keeps its virtual memory card under
`~/Library/Application Support/Rising Sun Enhanced/GC/USA/Card A/`.
Create a profile in the original menus. Wait for the save indicator to clear
before quitting with Command-Q. The Mac menu preferences are saved separately
in the app's user defaults.

### Quick saves and slots

During a mission, press **F5** to replace the quick state. **F8** restores it.
You can also save while the single-player **Start / Return** pause menu
is on screen. A state made there restores to that same menu. Press Start
or Return to resume. Finish any in-game profile or card operation first.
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

Older states keep the soldier capacity they had when you saved. Restarting
from the pause menu also reuses that capacity. To get the
[20-soldier limit](Behavior.md#soldier-capacity), load the mission from the
game's campaign menu or continue into the next mission.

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

The [performance suite](Performance.md) measures fixed sections of
your own checkpoints at 3× resolution, 16:9, 100% field width and 2× MSAA.
Use `python3 scripts/performance.py list` to check local coverage and
`python3 scripts/performance.py run` to test every registered scene.

## Classic proof of concept

`./scripts/run.sh --classic` launches the 1× boot reference with its original
keyboard layout and separate card. Classic uses X / Z to confirm / go back,
Return for Start, arrows to move, I J K L to look, C S D for X Y Z, Q W for
L R and T G F H for the D-pad. Its saves remain under
`~/Library/Application Support/Rising Sun Classic/`.
