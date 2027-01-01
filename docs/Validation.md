# Validating Rising Sun Enhanced

[Build and boot](#reproduce-a-boot) · [Benchmark](#benchmark-enhanced) · [Controls and saves](#enhanced-play-options) · [Diagnostics](#diagnostics) · [All docs](README.md)

Start with a [fresh card](#reproduce-a-boot) to exercise startup, menus,
profile creation and initial loading. A checkpoint skips those steps.
The boot benchmark checks the 30 FPS path. Use the [Native 60 comparison](Native60.md#repeatable-comparisons)
for the default single-player timing on new installations.

For changes to gameplay, use [campaign replays](Campaign.md) and
[mission objective checks](Native60Flow.md). For movement and combat, see
the [obstacle and sightline tests](ObstacleAvoidance.md). The
[performance guide](Performance.md) covers checkpoint registration,
build comparisons and local slowdown reports.

## Rapid in-game pause

In Singapore Sling, replay the hotel stairs and the hallway after the
summit with Direct, Native 60, 16:9 and 2× MSAA. Use the game's Start
button. Beginning at field 60, hold it for five fields every 49 fields
at the stairs and every 21 fields in the hallway. Compare the images
submitted during the switch to the pause menu with Direct's submitted
and registered counts.

In muted offscreen runs at 2× resolution, sampling five rows per image
found two solid magenta frames in 11 pauses at the stairs and eight in
41 pauses in the hallway. Each coincided with a missing registration.
After preserving the pending image, the same inputs produced zero such
frames and zero registration errors. The hallway also passed at 4×.
The readback probe was local. These checks measure image content only.

The Metal test `delayed-copies` submits two and then three distinct
frames before requesting their display copies. It verifies pixel order,
the corresponding intermediate views and completion counts across a
slot wrap with both 1× and 2× sampling.

## Mission win and movie handoff

The current slot 4 state was already in the outro. A private backup at
update 25514 still had the mounted gun. For the muted offscreen replay,
hold fire, pan right at 60% stick deflection for 19 updates, then reverse
direction every 38 updates. Observe the live save flag and sample color
from the images submitted to the display worker. The logical counter
stops advancing during the movie, so inspect successive images at the
same update. Readbacks are for diagnosis only.

The original Direct failure presented a magenta clear at 1×, 2× and
4×. Releasing on the win bit alone removed that clear but exposed the
last Reference view from before takeover. Check the camera as well as
the color. In the mounted-gun replay the player did not move at the win,
yet three copies showed the older view while the movie loaded.

At 1× and 4× with 2× MSAA and Adaptive, the win still arrived at update
25849. Direct registered all 333 gameplay frames without errors. Compare
the two transition images against the last real image scaled by 43/64
and 21/64. Across the central 1440 × 752 pixels the mean absolute RGB
channel error was below 0.52 on a 0–255 scale. The third image was black
there, then movie pixels appeared on the next image at the same update.
At 2× with Smooth Motion off, all 333 frames registered without errors.
That run checked the handoff counters only.

## Death and restart

Leave the same mounted-gun replay idle. Health reached zero and the
game started its own fade. Before the fix, at update 26949 Direct had
1436 submissions, 1435 registrations and three errors. One sampled
frame showed scenery again after the screen had gone black. This run
did not reproduce the reported magenta color. Releasing only at the
level-ending flag also produced unknown FIFO opcodes on restart, so
check the decoder log and the new playable scene in addition to the
Direct totals.

With the death-timer guard, Direct released at 26860 with zero errors
at 1× and 4×. The central color samples remained black through all 85
outputs at 26949. Direct qualified again at update 6 and gameplay
resumed.

A separate slot 3 diagnostic temporarily lowered health to 1 in a
disposable replay at update 24990 so the next hit would trigger death.
The original handoff again exposed one scenery frame after black, with
635 submissions, 634 registrations and three errors. The revised run
registered all 542 frames, kept the central samples black for all 87
outputs at 25101 and returned to Direct after restart. The health override
and readbacks were local diagnostics. These muted offscreen replays check
submitted images and do not measure physical display timing.

The portable player fixture checks the win bit, timer and exit fields.
The Metal transport fixture covers release, re-entry guards, delayed
publication, repeated addresses, expired images, movie draws and restores.

## Audio output

Run `python3 -m unittest discover -s tests -p test_enhanced.py -k audio -v`
for the audio tests. The portable fixture in `tests/audio_output.cpp`
checks quiet passages, both polarities, a sustained tone above full scale,
peaks at block boundaries, gain recovery and channel balance. It also
simulates a delayed batch at two callback sizes and checks the original
reserve after starvation. The Mac fixture checks Classic bypass, clearing
the limiter on restore and draining the last spatial filter on silence.

The Enhanced output stage runs after AX effects returns. It delays both
ears by 32 samples at 32 kHz, holds peak reductions for 10 ms and recovers
with an 80 ms time constant. Check the wide signal just before the final
16-bit conversion. Also check the DMA signal at the 48 kHz quantizer.
Existing save states can contain full-scale audio from an older build.

On an M1, five muted offscreen comparisons used Native 60, Direct,
2× resolution, 2× MSAA and Spatial Audio. Compare 448 updates after
loading each checkpoint. Use scripted movement, turning and fire on
the deck gun, on foot on the deck and at River Kwai. Hold fire on the
Pearl Harbor boat and in the Guadalcanal firefight. The campaign and
control traces matched, as did the pre-spatial mix energy on every block.
At AX conversion, 54,242 of 2,396,800 channel samples exceeded range
before peak control and zero after. Across the full five replays the
output guard left zero overshoots in 7,773,184 DMA channel samples.
These are numerical checks. Listen at matched loudness for speech clarity
and abrupt changes in volume during a burst.

### Playback latency

The default 32 kHz DMA stream advances about 4 ms per 128 samples.
The GameCube clock actually supplies 108 MHz divided by 3372. A check
for exactly 32,000 Hz will miss this path. For the standard 48 kHz
output and callbacks up to 12 ms, the queue starts at a 64 ms target.
After half a second of steady supply it moves toward 36 ms over a second.
At 20 ms or less it targets the original reserve again. It accepts a
burst up to 88 ms and limits catch-up speed to 1% above normal. Other
sample rates and larger callbacks keep the runtime policy.

An M1 comparison used the same peak control and spatial positioning in
both builds. Run the three Pearl Harbor cases above at 4× selected
resolution, allowing automatic scale adjustments. Alternate the order
of the two builds across three rounds. Sample queued hops once per
active callback over the same 448 updates. The table gives medians of
the three per-run medians and 95th percentiles, plus total DMA underrun
counter increments. Each cell shows the original and revised policies.

| Scene | Median (ms) | 95th percentile (ms) | Underruns |
| --- | ---: | ---: | ---: |
| Deck gun | 60 → 56 | 68 → 76 | 8 → 4 |
| Deck on foot | 56 → 40 | 68 → 60 | 1 → 3 |
| Boat | 68 → 44 | 76 → 68 | 1 → 1 |

All 18 input and gameplay traces matched within each scene. Long waits
at the gun and refills on foot remain worth checking. The extra underrun
counts on foot came from one run. A count does not identify a distinct
audible gap. Queue depth excludes peak lookahead, device buffering and
Bluetooth delay. Measure acoustic latency separately.

## Ambient fades

The Mac audio fixture in `tests/spatial_audio.cpp` checks spheres,
cylinders and rotated boxes, including low ceilings, a floor at the
source and boundaries where distance already silences the sound. It
also checks channel reuse, restoring a save, stereo output, headphone
input, mixer failure and unchanged guest memory. Only fixed, looping
`SoundDefTrigger` sources enabled at level start qualify. One-shots,
initially disabled cues and triggers that ignore proximity bypass the fade.

To check a crossing, walk across the bridge in Fall of the Philippines.
Compare the same fire voice by placement and handle, since two fires
overlap. In muted Native 60 replays, the game kept that voice active
for the same 444 five-millisecond blocks. Its first and last volume
targets went from 72.09% and 71.68% of its configured level to 0.18%
and zero. Stereo and Spatial Audio gave the same fade before headphone
processing.

The campaign check paired one muted, offscreen checkpoint per mission
with a pre-change replay at 1× resolution, Direct, Native 60 and Spatial
Audio. Use `flow-sampan` in Singapore, `flow-carrier` on the carrier and
`flow-walk` elsewhere. All 8,196 overlapping gameplay updates, 28 milestones
and 137 recorded state changes matched. Only the bridge replay exercised
the new fade directly. A separate geometry sweep checked 101 eligible loop
placements, including 62 with abrupt radial cutoffs.

## Headphone audio

The headphone test in `tests/test_enhanced.py` uses synthetic voices and
impulses. It renders to memory through Apple's Spatial Mixer and checks
left/right separation, front/rear and height differences, simulated head
turns, recentering, stale motion and exact stereo recovery on render failure.
It never opens the microphone or requests motion access.
The gunfire fixtures check both firing paths, overlapping voices, camera
movement and pitch, invalid positions, player fire and save restoration.

To exercise the mixer in a muted session with a local combat state, run

```sh
RISING_SUN_SPATIAL_TEST=1 RISING_SUN_OFFSCREEN=1 RISING_SUN_TEST_MUTE=1 \
  python3 scripts/smoke.py --features --deck-state /path/to/combat.sav --seconds 42
```

Look for `[test-audio] muted=1` and the final `[spatial]` line in the boot log.
Each count of `audible` is one 5 ms voice block with signal before muting.
The deck should have nonzero `above` and `below` and `failed=0`. The mixer
has one input per game driver channel. The peak count is at most 48.
Effects with no verified position use their original horizontal direction.
Classic, co-op, streamed audio and menu playback bypass spatial positioning.

For fixed and moving emitters, compare the position projected into the
camera basis with the direction sent to the mixer before head tracking.
Moving emitters must identify a supported `ISceneNode::GetPosition`
implementation at virtual slot 21 with zero adjustment. The fixture puts
two positions at the same distance to check that the correct transform
wins. It also exercises independent camera yaw, pitch, invalid transforms
and an expired node.

In the five replays above, a separate distance check accepted positions
within 0.02 game units of the scheduled distance with no alternative
within 0.1. Of 28,739 qualifying nonzero 5 ms voice blocks, 4,534
disagreed with camera projection by more than 10 degrees before the
change and zero afterward. These counts include successive blocks from
the same sound. No position qualified at River Kwai.

Eleven muted checkpoint replays across all nine missions used Native 60
and the same scripted fire input before and after the gunfire change.
The instrumented build matched all 279 new aircraft shots and 154 new
soldier shots to firing positions. Seventeen more were playing when their
saves loaded and kept their saved bearings. All 269 player shots bypassed
the spatial mixer. The tank shot used its existing position. The two deck
replays, the boat, the Philippines and the Guadalcanal firefight covered
incoming fire. The remaining checkpoints exercised player fire. Across
the shared replay windows, the same events produced a signal before muting
and the recorded gameplay updates matched.

In three further muted runs per version on the deck gun, the share of
audible 5 ms voice blocks more than five degrees above or below the
camera's horizontal plane rose from about 38% to 84%. This counts all
spatial effects. Both versions recorded audio buffer underruns in this
scene. These measurements do not establish how pronounced the difference
sounds on headphones.

Head tracking is disabled during automated runs. For a hardware check,
follow the [audio setup](Playing.md#audio), pick a stationary sound,
turn each way, recenter, then disconnect the headphones. Check that the
direction follows the camera alone after motion updates stop.

## Reproduce a boot

Run the source tests from the repository root with `python3 -m unittest discover -s tests -v`.
The image readers, invalid inputs, code map, boot evidence and Git checks use
synthetic fixtures. The worker test compiles the production idle check with
a small C++ fixture and verifies when the CPU must keep running. A second
fixture exercises the production input mixer, remaps, stick dead zones,
mouse decay, pressure thresholds and focus reset. The
personal-image test skips unless you supply a path.

```sh
export RISING_SUN_DISC1="/path/to/Disc 1.iso"
export RISING_SUN_DISC2="/path/to/Disc 2.iso"
# Optional comparison with an existing matching build
# export RISING_SUN_REBUILT="/path/to/build/reconstruction/rebuilt.dol"
python3 -m unittest discover -s tests -v

./scripts/build.sh "$RISING_SUN_DISC1" "$RISING_SUN_DISC2"
app=".build/Rising Sun Enhanced.app"
codesign --verify --deep --strict "$app"
"$app/Contents/MacOS/RisingSun" --verify "$RISING_SUN_DISC1" "$RISING_SUN_DISC2"
RISING_SUN_TEST_MUTE=1 python3 scripts/smoke.py --benchmark --seconds 145
RISING_SUN_TEST_MUTE=1 python3 scripts/smoke.py --benchmark --filter-media --seconds 145
```

The app’s `--verify` checks the selected discs without starting the CPU
or saving preferences. Reversing the two command-line paths must fail.
The optional matching build is only used by the comparison test.

Each smoke test opens a window and uses its own settings, virtual card,
log and screenshots under a fresh `.build/boot-*/` directory. The commands
above mute Enhanced while it processes audio. Omit `RISING_SUN_TEST_MUTE=1`
to listen. Use `RISING_SUN_OFFSCREEN=1` for muted Enhanced checks without
a visible window. Offscreen runs cannot measure display presentation times.

A bare smoke run takes no automated input. The legacy `--press` flag selects
Classic and alternates Start and A on port 1. Increase the duration on a
slower Mac. Use [normal launch](BUILD_YOUR_OWN.md#3-play) to play.

The checker requires a clean exit and all of the following evidence.

- The native module ran, with a sampled dispatch in the main game ELF.
- The frame count progressed with the module active, reaching at least 30.
- A scene reached 100 or more draw calls, audio frames included nonzero
  samples and a local screenshot was written.
- With `--press`, `--baseline` or `--benchmark`, the disposable Card A folder
  contains a new GCI with the correct game ID and declared block count.

These checks cannot identify a mission or assess image and sound quality.
Inspect the local `ScreenShots/GR8E69/` captures for the menus and ship
scene. Keep the whole test directory private.

## Benchmark Enhanced

Run one test at a time with the Mac otherwise idle. Pick a scale from 1 to 4.
Each run starts with a new card and shader cache. An explicit scale overrides
the preference only for the test. Omitting `--scale` checks the built-in 3×
default independently of any saved preferences.

```sh
python3 scripts/smoke.py --benchmark --seconds 130
python3 scripts/smoke.py --benchmark --scale 1 --seconds 130
python3 scripts/smoke.py --benchmark --scale 2 --seconds 130
python3 scripts/smoke.py --benchmark --scale 4 --seconds 130
```

The optional `--filter-media` check requires allocations for all three
movie planes and the full loading image at the requested scale. The 1×
loading image needs no extra pass. The Metal unit test uses synthetic
color ramps to check individual pixels, edge clamping and texture reuse.
It also compares tiled and linear inputs across both axes. Inspect the
opening movie for stripes along the top and bottom of the picture.

The benchmark takes screenshots in the front end and one last screenshot
after the timing hook disconnects. The runtime can wait for the PNG encoder
before shutting down the frame dumper. Taking these screenshots inside
a measured play interval can add stalls. The final capture can add about
1.5 seconds to the requested duration. A regular launch never takes these
screenshots.

Before the first confirmation the test opens settings with F1, checks the
view belongs to the game window, and saves a local view capture in
`settings.png`. It checks legacy defaults, key and mouse conflicts,
cancellation, rebinding Fire to T, a preferences round trip, clearing
the same row and restoring left click. The controller check opens capture,
simulates both focus notifications and verifies a held West is ignored.
A fresh West must propose a swap. It confirms the swap, changes look
sensitivity and rumble strength, then restores the controller tab. The
test checks the saved settings without vibrating a physical controller.
It cycles timing and filtering before checking for a neutral pad and
closing with Back. Inspect the capture for clipped labels. This view
capture alone cannot show a compositor issue over Metal.
On a Mac, check F1 in full screen too.

The Enhanced test uses AppKit key events, relative mouse events handled by
the local monitor's input function, and Apple's writable extended gamepad
snapshot. The benchmark keeps its synthetic mouse events inside the app and
leaves the system cursor alone. It alternates E and the south face button to
create a profile, walks forward with W, strafes with the left stick and sweeps
the camera in opposite directions with the mouse and right stick. It exercises
both triggers. The player is unarmed here, so this checks trigger input only.

Two observations must agree. The Mac pad override must see each input source.
The CPU-side probe must also observe forward motion, strafing, both signs of
camera movement and both trigger pressures in the game's own clamped
`gPadStatus[0]` at `0x8040F398`. These checks run in disposable tests only.
The snapshot exercises the gamepad path without requiring a paired device.
Physical connection, hotplug, latency and controller-specific layouts still
need hardware tests.

The test changes resolution and toggles **View → Show FPS** during startup.
It then restores the requested scale and FPS overlay. It checks
the active framebuffer width on the graphics thread, the overlay flag and the
frame rate used by the renderer for the display. Every sampled gameplay frame
must use the requested scale. At least 85% of counter samples must be within
28–32 FPS. Inspect the live window for the counter. The runtime's captured
game frames omit the overlay.

In addition to the [clock checks](#measure-game-speed), both the frame rate
and the game's update rate must average 29.5–30.5 per second. Each rolling
window must stay between 28.5 and 31.5. At most 1% of frame intervals may
reach 50 ms and none may reach 100 ms. These are regression thresholds for
the opening route. The fresh campaign must also switch from the original
CPU budget to the Enhanced budget without rebuilding the ARM64 dispatcher.
A settings mismatch caused four rebuilds and a 134 ms hitch at update 176
during development. Loading a mid-mission checkpoint skips this transition.

[RecompCore PR 77](https://github.com/chrissotraidis/RecompCore/pull/77) measures
how long frames stay on a display even when the game is running at full
speed. This Mac test measures the renderer's frame intervals. A compositor
can still display those frames unevenly. Measuring the time each frame is
visible on the panel would require separate display timing data.

## Enhanced play options

The C++ fixture in [enhanced.cpp](../tests/enhanced.cpp) exercises the same
save writer and dispatch functions as the app. Its temporary card covers a
failed write, a short write, replacement, backup recovery, deletion and a
symbolic link. An isolated memory fixture checks player identity, scripted
and mounted controls, split screen, both camera lenses, all four aspect
ratios, positive-depth clears, zoom, inversion, HUD idle timing, low ammunition,
damage and state rewind. The pause test checks that an externally owned
pause survives opening and closing settings.

Use trusted local US Disc 1 states from the [deck replay](#main-deck-replay).
The commands below use the first-person checkpoint at update 2063 and the
opening checkpoint at 1673. Never commit these files.

```sh
python3 scripts/smoke.py --features --deck-state /path/to/combat.sav --seconds 40
python3 scripts/smoke.py --wide --deck-state /path/to/action.sav --seconds 34
python3 scripts/smoke.py --wide --deck-state /path/to/combat.sav --seconds 34
```

The feature run simulates a focus change with the right trigger and Back
held. It requires both controls to stay inactive until released, then
checks the trigger works on the next press. It also checks a left Shift
release while right Shift remains held. These are synthetic events.
Physical controller disconnect and focus transitions still need a manual
check on each controller model.

The fresh-card benchmark exercises the application menu's Settings command,
opens **View → Display Settings…** from the front end and from another
tab, and tests mouse capture, FPS and performance toggles. It checks
sensitivity, inversion, stick dead zone, controller name, restore defaults
and the round trip between Off and Adaptive in the Smooth Motion row.
Use the [presentation benchmark](SmoothMotion.md) to
exercise actual on-screen motion. The feature run also checks the controller
callback before the timer can poll, F9, the mapped input guide, captured
mouse motion, right click to aim, F5, F8 and slot 1 through Settings. The
test checks logical time before and after both loads, a stable update
while Settings owns the pause and resumption afterward. Both new files must identify Disc 1. In a separate disposable
Supercarrier Sabotage replay, quick and numbered slots recorded Disc 2
and both restored. The original untagged checkpoints remained usable.
The card recovery test truncates the same synthetic card twice and
checks that both damaged copies survive.

**Automatic disc switching.** The C++ tests exercise pair ordering, both
requested IDs, cancellation, repeats, wrong regions and revisions, read
retries, invalid pointers, missing images and untagged states. To exercise
the packaged app, set `RISING_SUN_DISC1` and `RISING_SUN_DISC2` as above
and supply ordinary single-player gameplay states with the corresponding
disc labels. The tests use temporary copies, offscreen rendering and
muted audio.

```sh
export RISING_SUN_STATE1="/path/to/Disc 1 gameplay.sav"
export RISING_SUN_STATE2="/path/to/Disc 2 gameplay.sav"
python3 -m unittest discover -s tests -p test_discs.py -v
```

For the game-driven case, select a mission on the other disc and wait
through the prompt. Check for one new `[disc]` mount with `restore=0`
and advancing gameplay, then repeat in reverse. A local muted test used
an isolated build to select *In Search of Yamashita’s Gold* in the
next-level path and *Singapore Sling* after a Disc 2 menu boot. The
original game requested the swaps and checked the inserted volumes.
A separate run alternated a paused Disc 2 slot and a live Disc 1 quick
save twice, recording four in-place mounts with `restore=1`.

The Enhanced desktop controls use the single-player key map at
`0x802c2f2c`. The original controller configuration labels and the preset
conversion identify event 18 as Change Weapon and 11 as Crouch.
In a muted disposable slot 3 probe, pressing X on updates 25231–25233
changed the current weapon at 25242. B at 25291 set the crouched and
transition flags. A second B at 25321 cleared the crouch flag and the
transition finished by 25330. This probe checked the original pad actions.
A second local build injected a wheel gesture and held the default C
binding through the desktop mixer. The active preset selected X and B.
The wheel switched weapons at update 25242. Crouch stayed active through
25319 and the player stood fully by 25330 after release. Neither diagnostic
wrote to the source save. The AppKit fixture exercises scroll delivery
separately from this game check.

Run `python3 -m unittest discover -s tests -p test_enhanced.py -v` to
check remapped prompts, preference persistence, a synthetic AppKit wheel
event, repeated pad polling, trackpad inertia, pause and capture guards,
and stand-on-release following an observed crouch. For a play test, use a
disposable on-foot state with two weapons. Enable both options, capture
the mouse, scroll one notch, then hold and release the crouch binding.
Confirm the next weapon appears and the player stands. Repeat from a
crouched start and confirm the existing crouch remains.

Add `--check-pointer` for a disposable test of the original game's menus.

```sh
RISING_SUN_OFFSCREEN=1 python3 scripts/smoke.py --benchmark --check-pointer --seconds 140
RISING_SUN_OFFSCREEN=1 python3 scripts/smoke.py --features --check-pointer --deck-state /path/to/combat.sav --seconds 42
```

The fresh boot test suspends its usual confirm loop, hovers over the
two-player row and clicks single player. The pause test visits Notes and
clicks Objectives. Both use local AppKit events and check the game's selected
button or active package on the CPU thread. Inspect `[pointer]` in the
disposable log. Unknown packages, disabled rows and confirmation dialogs
block synthetic clicks. The host reads the US FEng package and button lists
and sends normal port 1 D-pad and button presses. It never writes the
selection or invokes a menu handler. The standalone tests cover these
guards, pointer coordinates, input cancellation and remapped prompt labels.

The feature run also presses Menu on the virtual controller to enter the
game's pause menu and saves slot 2 there. It resumes with Return, reloads
the paused state and resumes again. During the earlier walk across the
topside trigger it checks that the host adjusted the objective background.
Inspect `enhanced-objectives.png` for space above the first line and below
the last. Finally it issues an AppKit termination request and requires
normal runtime shutdown.

The pause and resume transitions must preserve 16:9, and the paused
capture must keep that ratio. Check for continuous
dimming at the edges, centered text and an unchanged world camera.
The packaged test captured 2389 × 1344 both during pause and after
resuming. The full shade and centered labels were visible on the deck.
The game must turn 0.014 radians for seven points of motion and
0.007 when aimed. The test checks the world and weapon camera hooks, text
and sprite correction, both optional HUD draws, live 2× and 4× sample
counts and PNG dimensions for 16:10, 21:9 and 16:9. Inspect the local
captures for full-width geometry, aligned digits and a circular compass.
State I/O, screenshots and changing sample counts deliberately interrupt
the feature run. Keep it separate from timing comparisons.

For the compass, compare the same solo camera at equal picture height.
The 640-unit HUD places the pivot 72 units from the left edge and 64
from the bottom. Rotate the view, lose health and check the damage wedges.
The C++ fixtures cover all three wide ratios, 4:3, a non-solo session,
pause and unrelated draws. In a neutral 16:9 Pearl Harbor boat replay
at 3× and 2× MSAA, RGB differences at updates 5960, 6015, 6100, 6310
and 6400 stayed within the old and new compass area.

For the right edge, compare the grenade and ammo icons, counts and
weapon label against 4:3 at equal HUD scale. Change weapons and fire to
check shorter numbers and fading text. The C++ fixtures check both icon
strips, padded and unpadded glyph runs, the weapon label and rejection of
malformed draws, paused views and non-solo sessions. A neutral Fall of the
Philippines replay at update 134, 3× and 2× MSAA produced identical 4:3
RGB captures before and after the change. At 16:10, 16:9 and 21:9 the only
differences were in the original and shifted ammo and grenade areas.
A second 16:9 replay used Z, the right trigger and X. At update 268 the
M1911 label, 19 grenades, seven rounds and 92 in reserve moved together.
The recorded shot, timer and clip values matched the baseline. A 16:9
Pistol Pete replay also checked single-digit counts while firing.

Both renderers use the [same HUD placement rules](../runtime/Presentation.hpp).
Run `python3 -m unittest discover -s tests -p test_eagl.py -k ammo -v`
to compare Direct's sprite and font readers with the decoded Reference
vertices. These tests also check the original edge margins independently,
so disabling placement in both renderers fails. They need no save or disc.

A local schoolhouse replay in Fall of the Philippines used neutral input,
16:9, 3× and 2× MSAA. At updates 580, 582, 640, 642, 700 and 702, the
rightmost white reserve digit ended 93 pixels from the edge in both
2389 × 1344 captures. Direct previously left 392 pixels. Only the old and
new ammo region changed in Direct. Reference stayed pixel-identical to its
earlier captures. Strict full-frame RGB comparison between renderers still
found differences. In the ammo region the largest channel difference was
one level out of 255. A separate 145-second fresh-card boot exercised the
first mission, keyboard, mouse, virtual controller and display toggles.

The 42-second Enhanced replay restored all three test states, including
the Start menu, and exited through AppKit. The three-line topside capture
kept the descenders on the last row inside the background. The fresh
boot test exercised the remap prompt with synthetic input. A Bluetooth
DualSense previously reproduced focus loss in an isolated settings
window. A physical retest of the integrated change and a DualShock 4
test remain outstanding.

Both timed widescreen replays on the 16 GB M1 MacBook Air used 3× resolution,
16:9, 110% field width and 2× MSAA. Each measured 29.97 FPS, 29.97 logical
updates/s and 100% clock with zero DMA underruns and zero frame intervals
of 50 ms or longer inside the measurement windows. The feature run also
exercised 4× MSAA. Switching samples can cause a one-time stall while Metal
prepares shaders. These results cover the first mission only.

The packaged fresh-card run at the original 4:3 aspect and 3× resolution
measured 29.98 FPS and 29.96 updates/s over 54 seconds of gameplay. None
of the 1,619 frame intervals reached 50 ms. A separate startup recovery
test truncated a disposable profile to 100 bytes, retained a full backup
and booted Enhanced. The recovered 65,600-byte profile and backup both
matched the original byte-for-byte. The truncated copy survived as
`.damaged`. Keep this test confined to disposable card directories.

For a manual check, start a mission, capture the mouse, hold W and switch
apps. On return the player should have stopped moving and the cursor should
be free. Repeat while Settings is open and check that focus alone cannot
resume play. Verify the preferred key names after remapping and plug in a
physical controller to check the transition back to gamepad prompts.

### Full-screen flashes and fades

For the mission-end fade, finish defending the California in 16:9. Watch
both edges during the yellow flash. The entire view should change color
together. The objective text should stay centered. A local comparison
at update 9,955 showed the old 4:3 strip and the corrected full-width
flash at the same point in the fade. Local deck captures also covered
three and four simultaneous messages. The geometry fixture checks 16:10,
16:9 and 21:9 and rejects gradients, partial strips and other depths.

The table lists other places to check. A read-only audit of 1,076 compiled
scripts on both US discs mapped calls through each level's built-in function table
and checked the corresponding placed objects. Script slots 318–320 call
the same drawing routine for flash, fade-in and fade-out. These locations
are test candidates. Only the California flash was checked on screen.

| Level | Scene or trigger | Expected effect |
| --- | --- | --- |
| Day of Infamy (1_1) | California ejection camera | White into yellow |
| Pearl Harbor (1_11) | PT boat stall, transition and three trigger volumes | White |
| Singapore Sling (1_5) | Rickshaw crash | White |
| In Search of Yamashita's Gold (1_7) | Falling through the floor | White |
| A Bridge on the River Kwai (1_8) | Elephant mortars, fuel cars and train crash | White flashes and a black end fade |
| Supercarrier Sabotage (1_9) | Carrier slow motion, Bromley, gas and Tanaka | White flash and white or black fades |

The five later levels have 15 placed white flash actions in total, plus
the three Pearl Harbor volumes. No direct calls to these slots appeared
in 1_2, 1_3 or 1_4. The solo death sequence also fades to black through
the same renderer across the campaign. Check a death in addition to
scripted events. Other effects using a textured or partial overlay are
outside this fix.

### Gameplay subtitles

Replay the Guadalcanal boat landing with neutral input. Check the lower
dialogue as the squad disembarks, then let the line expire. In both Direct
and the reference renderer, compare the same updates with and without the
change. One line at Y 401 should shade only Y 393–425 in the original
448-unit view. The text, HUD and scene should stay fixed.

In the offscreen landing replay at 3× and 2× AA, four matching frame
pairs per renderer differed only in the removed shading. Two more pairs
per renderer were identical after the subtitle expired. The automated
tests cover one through four lines, pending scrolls, expired rows,
unrecognized layouts and the original and widescreen projections.

### Companion cover and pursuit

Enhanced uses the mission's own follow distances. For a control, launch
with `RISING_SUN_ORIGINAL_FOLLOW=1`. This disables the changes below and
the [doorway and through-wall contact checks](Navigation.md#doorway-replay).
It leaves the separate bump retry and aim-yield fixes enabled.

- **Cover.** On entering combat, cover can score before BuddyFollow updates
  its player-centered zone. On Guadalcanal that left a radius of 6 instead
  of 10. Use the combat radius for the first search. Candidates at 7.16
  and 8.11 units then reach the original protection checks. A point can
  still fail for the current enemy. Forced choices, occupied cover and
  custom zones retain the game's rules.
- **Pursuit.** A stationary player's companion could investigate a shot
  28.73 units away, then turn back after 6. Before a new walk, allow for
  the full arrival distance plus the game's extra 0.5 units. If even the
  nearest acceptable endpoint would trigger recall, return the normal
  failed-walk result to the script. This applies to an idle investigation
  matching the top enemy gunfire report, a search at the exact last seen
  enemy position and a rifle advance. Live tracking, directed reports,
  scripted targets, active walks and moving players keep their usual paths.
- **Arrival.** Allow one observed closing stride for braking during ordinary
  follow, capped at 0.9 units or half the stop-to-restart interval. The
  first score after a retreat gets no special treatment. Only the score
  sees a shorter distance. The actor and its path stay under game control.

For a replay, use a copy of the on-foot Midnight Raid on Guadalcanal
checkpoint by the bulldozer. Load during Gunny's retreat, stand still for
about 49 seconds, then reload and strafe left for nearly three seconds.
Check that he follows, reengages and returns when appropriate. Keep saves
and position traces local.

Local slot 3 comparisons ran muted and offscreen. The neutral run covered
every update from 25188 through 26669. Travel is the sum of horizontal
distances between successive positions, in game units.

| Neutral input | Control | Enhanced |
| --- | ---: | ---: |
| Gunny's travel | 49.87 | 25.01 |
| Closest separation | 1.39 | 1.72 |
| Extra retreats after loading | 1 | 0 |
| First update in cover behavior | 25571 | 25483 |
| Target health reached zero | 26412 | 25703 |

Gunny fired three rounds in the Enhanced replay. The target's health
reached zero on the same update he dropped it. This explains the shorter
engagement in this sample. The timing and damage outcome can vary.

For the moving comparison, use horizontal input −0.8 for 86 updates
starting at 25230, then neutral through 26449. The player moved about
11 units. Gunny traveled 55.60 units in the control and 46.95 in Enhanced.
He followed the player and reengaged. Enhanced declined a walk to a
last seen position 22.31 units from the player with a combat limit of 10.
Short movement, aim and fire replays also ran at checkpoints in all six
[BuddyFollow missions](Navigation.md). These do not cover whole missions.

Run `python3 -m unittest discover -s tests -p test_navigation.py -v`.
With the local game module present this also exercises the translated
follow priority, the 3D cover radius check and the script stack after
a declined walk. Profile counters `braked`, `coverZones`, `investigations`,
`pursuits` and `advances` count decisions, including repeat requests.

## Main deck replay

A below-deck pass misses the most expensive opening scene. Run the
fresh-card benchmark first. It exercises startup, menus, profile creation
and the transition into the mission. A restored state skips all of these.

The optional second test uses a local RecompCore checkpoint from the same
build family and US disc. Keep it private. Supported fixtures are the
opening explosion at logical update 1673, first-person combat at 2063,
the late deck at 9599 and the Pearl Harbor boat at 619. Timing checks
require those specific mission updates. You can still use other
snapshots from F1 → Saves for manual play testing.
A GCI profile stores progress separately from the machine state.

```sh
python3 scripts/smoke.py --deck-state /path/to/action.sav --seconds 35 --static-only
python3 scripts/smoke.py --deck-state /path/to/action.sav --seconds 35
python3 scripts/smoke.py --deck-state /path/to/action.sav --seconds 35 --scale 4
python3 scripts/smoke.py --deck-state /path/to/combat.sav --seconds 35 --static-only
python3 scripts/smoke.py --deck-state /path/to/combat.sav --seconds 35
```

Each command starts a fresh process and disposable card, restores once at
12 seconds, and leaves the virtual controller neutral. The probe samples
each distinct mission update at video retrace. The first retrace can see
the saved update or its successor. The opening uses updates 1710–1920
and the fixed first-person camera uses 2140–2490. The late deck uses
9640–9990 and the boat uses 645–995, including the explosion.
The intervals exclude the restore and initial pipeline preparation.
The final capture happens after sampling. The test checks the actual EFB width throughout the
window, elapsed wall time, rendered frames, game updates, the 486 MHz
clock, renderer gaps and audio DMA underruns. It reuses the frame pacing
limits with rolling 150-update windows, requires 99–101% clock speed
and allows zero new underruns. It also counts updates longer than
41.67 ms in guest time, halfway between two and three NTSC fields.
The replay fails if more than 1% of updates are late, even when catch-up
hides the loss in the average. The `--static-only` control reports
performance without enforcing those targets. Both modes check for
continuous game updates and the expected CPU dispatch policy. A restore
can cause a visible hitch before measurement. For example, the packaged
3× opening replay logged a 102 ms gap at update 1674.

### Late deck and Pearl Harbor

Run these checks on a quiet Mac with the two private checkpoints.
`--widescreen` selects 16:9, 100% field width and no MSAA.
`--wide` still exercises 110% and 2× MSAA. `--original-budget` reports
the comparison without enforcing the performance thresholds.

```sh
python3 scripts/smoke.py --deck-state /path/to/late-deck.sav --widescreen --seconds 32
python3 scripts/smoke.py --deck-state /path/to/boat.sav --widescreen --seconds 32 --original-budget
python3 scripts/smoke.py --deck-state /path/to/boat.sav --widescreen --seconds 32
```

On the 16 GB M1 MacBook Air the following 350-update windows used 3×
resolution (1,920 pixels), 16:9, 100% field width and MSAA off. The
control used the previous dispatch ranges and SDL polling at 100% budget. The
first Enhanced runs preceded the fix for cache rebuilds on settings changes.

| Checkpoint and build | FPS | Clock | Late updates | Host gaps ≥50 ms | DMA underruns |
| --- | ---: | ---: | ---: | ---: | ---: |
| Late deck, control | 29.72 | 99.16% | 0 | 0 | 3 |
| Late deck, Enhanced | 30.00 | 100.09% | 0 | 0 | 0 |
| Boat, control | 28.47 | 100.00% | 37 | 34 | 0 |
| Boat, Enhanced with Original CPU budget | 28.46 | 100.00% | 37 | 30 | 0 |
| Boat, Enhanced | 29.97 | 100.00% | 0 | 0 | 0 |

The boat average hides a distinct slowdown. Between updates 650 and 687
the control took 1.852 seconds to draw 37 frames (19.98 FPS). All 37
updates took three video fields. Enhanced at the original CPU budget
also measured 19.98 FPS. The packaged Enhanced build with the 150%
budget drew those frames in 1.234 seconds (29.99 FPS). The game clock
stayed within 0.1% of real time in all three runs. The 350-update
packaged boat replay also passed at 29.97 FPS with no late updates,
long frames or DMA underruns.

Separate 3× runs at 110% field width and 2× MSAA measured 29.97 FPS at
the opening explosion and 30.06 FPS on the late deck. Both had zero
late updates, gaps of 50 ms or more and DMA underruns.

A packaged late-deck repeat at 100% field width with MSAA off measured
29.97 FPS and zero late updates. It failed the audio check with one DMA
underrun at update 9708 during a 42.9 ms interval. The same build
passed on repeat at 29.97 FPS, 100.00% speed, zero late updates, zero
long frames and zero underruns.

A separate fresh campaign run failed when it lost focus at update 1089.
That frame took
1,027 ms with 25.5 ms of game-thread CPU time. The trace cannot identify
the cause of the wait. A fresh-profile repeat at 3× and 4:3 completed
52 seconds of active play at 29.97 FPS and 100.00% speed. It had zero
long frames, DMA underruns or dispatcher rebuilds at the CPU budget
transition. The repeated run did not exercise the same focus change.

The late-deck save starts on foot beside the mounted gun. Neither
neutral replay reproduces the lowest live readings or exercises
sustained aiming and firing. These
numbers describe short windows after loading, with no claim about the
whole mission, controller hardware or thermal behavior over a long session.

### Earlier opening benchmarks

On a 16 GB M1 MacBook Air, the original opening measured 20.01–20.90
FPS at 3× and 20.00–21.21 FPS at 1×. At both scales the CPU thread was
nearly saturated. These initial estimates interpolated one-second samples
across the same logical endpoints. A split CPU and video thread trial
reached 21.95–22.39 FPS at 3×. The shipping configuration keeps the
original single thread, 3× default and normal guest clock.

The packaged Enhanced app gave the following results on the same machine
using the per-update test, one new process per row. The original dispatch
rows use `--static-only`. Both configurations loaded the same module and
used the same disc and checkpoint for each scene.

| Scene at 3× | Dispatch | FPS | Updates/s | Clock | ≥50 ms | ≥100 ms | Audio DMA underruns |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Opening explosions | Original | 21.40 | 21.40 | 71.40% | 3 | 0 | 41 |
| Opening explosions | Enhanced | 29.97 | 29.97 | 100.00% | 0 | 0 | 0 |
| First person | Original | 26.22 | 26.22 | 87.47% | 1 | 0 | 28 |
| First person | Enhanced | 29.97 | 29.97 | 100.00% | 0 | 0 | 0 |

A separate opening replay at 4× confirmed a 2,560-pixel render width.
It recorded 29.97 FPS, 29.97 updates/s and 100.01% clock speed with
no 50 ms gaps or DMA underruns during the measured interval.

The 125-second fresh-card test at 3× also passed. It exercised the new
settings overlay, created a profile, and recorded 55.0 seconds of active
play below deck at 29.96 FPS, 29.98 updates/s and 100.00% guest speed.
No frame interval reached 50 ms and no audio underruns occurred during
that window. The capture showed the ship passageway. The input checks
used the app's virtual gamepad. The test window lacked keyboard focus.
A separate 55-second boot at 3× without scripted input passed the intro
and exited normally. The 54-second capture showed the main menu with
Single Player Campaign highlighted.

These replays cover the opening camera and a stationary player on deck.
They do not test sustained aiming, firing, later missions, physical
controllers or a full campaign. Measure normal play separately from
the costs of loading a state.

### Enhanced M1 results in Day of Infamy

The following historical runs predate the in-window menu and new CPU
dispatch. They used the same native game module on a 16 GB M1 MacBook Air.
The 125-second tests entered the mission from a fresh card.
Only continuous, unpaused play below deck counts toward the results. At
each scale, the test switched to 1× in the front end and restored the
selected scale before gameplay. The table counts intervals of at least
50 ms and at least 100 ms separately. A 100 ms gap counts in both columns.

The current build requests interactive scheduling for the drawing thread
while the game window is visible. The benchmark started at 3× when run
without `--scale`. The on-screen counter was visually checked during an
earlier 2× run. A separate 55-second boot at the 3× default reached the
main menu with no simulated input or connected controller. The final
capture showed Single Player Campaign selected.

| Scale | Active play | Clock | FPS | Updates/s | ≥50 ms | ≥100 ms | Audio DMA underruns | Result |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 2× | 54.0 s | 100.00% | 29.96 | 29.98 | 0 | 0 | 0 | Pass |
| 3× default | 55.0 s | 100.00% | 29.97 | 29.97 | 0 | 0 | 0 | Pass |
| 4× | 55.0 s | 100.00% | 29.98 | 29.96 | 0 | 0 | 0 | Pass |

During the 2× test, **⌘,** opened Input Bindings. Assigning North to
GameCube X moved the previous West assignment to Y. Assigning Space to X
similarly moved R to Y. Restore Defaults returned both pairs to their
original assignments. The panel kept keyboard focus while the game remained
visible behind it. Only the disposable benchmark sends input in this state.
At 3× and 4× the game had focus throughout gameplay. Across all three runs,
rolling frame and update rates ranged from 29.84 to 30.05 per second. The
3× capture showed the passageway outside the bunks. The 3× default provides
a 1,920-pixel render width while leaving room for more demanding scenes.
The 4× option also passed this route. Neither result predicts performance
in combat.

#### Earlier focus-related stalls

The previous build tied interactive scheduling to keyboard focus.

| Scale | Active play | Clock | FPS | Updates/s | ≥50 ms | ≥100 ms | Audio DMA underruns | Result |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 2× | 55.0 s | 99.99% | 29.97 | 29.97 | 1 | 1 | 3 | Fail |
| 2× repeat | 55.0 s | 99.99% | 29.97 | 29.97 | 3 | 1 | 6 | Fail |
| 3× | 55.0 s | 100.00% | 29.97 | 29.97 | 0 | 0 | 0 | Pass |
| 4× | 55.0 s | 100.00% | 29.96 | 29.98 | 0 | 0 | 0 | Pass |

Both 2× runs lost focus before gameplay. At update 464 of the first run,
the frame callback recorded a 139 ms interval with about 37 ms of CPU time
on that thread. The repeat had a 121 ms interval at update 293. In both
runs the five-second rate checks passed and the pacing check failed.
The 3× and 4× runs stayed in front. The 2× and 4× captures showed the
passageway outside the bunks. System load and focus varied between
runs, so these measurements cannot isolate the cause of the hitches or rank
the scales by performance. A lower resolution alone did not prevent it.

Earlier diagnostics also caught gaps over 100 ms at 4× while taking
periodic screenshots. Keep the benchmark's final capture outside the
measurement interval. Check combat on deck, later missions and physical
controllers separately before extrapolating to a full playthrough.

## Measure game speed

Use Classic for the worker comparison. Run these commands separately on an
otherwise idle Mac. Each run starts with a blank card and shader cache.
The first one disables the additional worker idle check for a control sample.
Both use the production CPU clock,
renderer, module, disc checks and input path.

```sh
python3 scripts/smoke.py --classic --baseline --seconds 145
python3 scripts/smoke.py --classic --benchmark --seconds 145
```

A presses take the default menu choices. Once the mission is active, the
test releases A, pushes the control stick forward and turns the camera
periodically. The game's logical update number drives the input sequence.
Inspect the private screenshots to confirm what the player saw. Timing
differences can put the player in different positions, so the inputs alone
do not establish identical camera paths.

The Enhanced benchmark samples the clock and frame counters on the CPU
thread at the first video field in each wall-clock second. This keeps AppKit
mouse tracking and menu waits out of the sample queue. The Classic probe
wakes the AppKit event loop and uses the runtime's CPU thread guard. Both
read the following US revision 0 fields as whole big-endian words, including
the original compiler's four-byte shell flag.

| Address | Signal |
| --- | --- |
| `0x802F9CE4` | Game-flow shell flag, excludes profile and front-end screens |
| `0x802C5208` | Loop state 2 or 3, updating or waiting for presentation |
| `0x802C526C` | Logical update number |
| `0x803E7554` | First player pointer |
| `0x802F8050`, `0x802F8058`, `0x802C51F0` | Pause, menu and stopped simulation flags |

For the longest continuous active mission interval, divide the change in
guest ticks by 486,000,000 and then by elapsed monotonic seconds. A value of
1.0 means one second on the GameCube clock per second on the Mac. Frames
presented, logical updates and audio DMA underruns are reported separately.

The benchmark requires at least 30 seconds of gameplay. It checks the
configured clock, progressing frames and updates, and active audio.
Repeated clock readings or sample gaps over 2.5 seconds invalidate the run. Its
regression thresholds are 99–101% across the interval and 95–105% over
each rolling window of at least five seconds. The control prints the same
measurements without requiring real time. Brief stutters can still occur
within a passing window. The speed test does not certify every frame.

### Classic M1 results in Day of Infamy

On an M1 MacBook Air, macOS `sample` showed heavy CPU activity in native
dispatch and the alarm and scheduler paths. An initial 135-second diagnostic
run counted 50,748,495 instruction fallbacks at `PPCMtdec` (`0x80231648`),
where the game programs its timer. That count includes startup. The retail
worker polls even with no work, as described in [Architecture](Architecture.md).
The matching source agrees with the disc.

The two 145-second runs below used the same signed app, Metal at 1×,
asynchronous shader compilation and a 486 MHz GameCube clock with
overclocking disabled. Only the worker idle check differed. A byte comparison
confirmed the translated game library was unchanged from the first build.

| Worker idle check | Active play | Clock speed | Rolling range | FPS | Updates/s | Audio DMA underruns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Disabled | 68.0 s | 73.16% | 68.12%–77.48% | 21.93 | 21.93 | 249 |
| Enabled (default) | 74.0 s | 100.01% | 99.86%–100.20% | 29.97 | 29.96 | 0 |

Each run created a profile and entered the ship. The control took longer
to reach gameplay, which left a shorter interval to measure. Captures
showed movement from the bunk area into the passageway and changes in
camera direction. The result covers the opening below deck. Combat on deck,
later levels and multiplayer still need separate measurements.

## Classic proof of concept

| Check | Observation |
| --- | --- |
| Machine | Apple M1 MacBook Air, macOS 26.7.3, Xcode 27.3 |
| Tools | CMake 4.4.3, Ninja 1.13.2, Python 3.14.5 |
| Personal inputs | US revision 0 Disc 1 NKit ISO and Disc 2 CISO. Both passed. The app rejected reversed arguments. |
| Translation | The disc and verified reconstruction produced identical input. DolRecomp generated 655 chunks across four ranges with zero unknown instructions. |
| Package | ARM64 host and module. Ad hoc signature verified. No external Homebrew runtime libraries linked by the host. |
| 210-second run | 4,030 frames at shutdown, 67 local captures, 4,640,057,201 native dispatches. The test created a 65,600-byte PLAYER1 save. |
| Disc-only build | An incremental build without the reconstructed DOL reached the animated main menu without injected input. |
| Visual checks | Startup video, profile creation and save, mission map, Day of Infamy, crew animation, the Get Topside objective, pause and resume. |

The original build counts include movies, loading and pauses. They are observations from
one run, unsuitable as a gameplay frame-rate benchmark. Frame pacing was
uneven. The test injects pad inputs below the keyboard layer. Manual keyboard
and physical pad testing, save reload, mission completion, disc change and
later missions still need independent checks.

## Diagnostics

- **Crash in `usbi_create_event` before the first frame.** A preview built
  with the newer SDK weak-linked `pipe2` on a Mac where it resolved to null.
  [host.sh](../scripts/host.sh) sets `HAVE_PIPE2=OFF` to use libusb's portable
  path. Packaging rejects a remaining import. Rebuild the app with the current
  scripts and launch the newly signed bundle.
- **Disc rejected.** Check the region, revision and disc order. The manifest
  identifies a precise release. A file extension alone cannot establish it.
  Keep the original images outside the checkout.
- **First frame takes time.** The original loader runs before the game
  executable. Metal may still be preparing pipelines. Check `boot.log` for
  increasing frame counts, the active module and native dispatches at exit.
- **Chunk verification messages.** During the first run, the guarded ranges
  starting at `0x805223A0` and `0x802616A0` temporarily differed from the
  static input. The runtime can fall back for changed code and revalidate it.
  The final failed-chunk count was zero. Leave the guards enabled. The cause
  of those transient differences has not been isolated.
- **Keys do nothing.** Give the window focus. Use Return for Start and E for
  GameCube A in Enhanced. Classic uses X for A. Close Game Settings and
  return focus to the game. Check that the selected key is still assigned.
- **Clean build.** With the app closed, move `.build` out of the checkout
  and rebuild. This also retires local test cards and captures. Ordinary saves
  live in Application Support and are independent of the build directory.

Before publishing changes, review `git diff --cached`, run
`git diff --cached --check` and `python3 scripts/check_tree.py`. The last
command examines staged and tracked bytes, including force-added files.
It checks paths, file modes, size, UTF-8, binary markers, local user paths
and LFS pointers. Human review still matters for text containing game data.
