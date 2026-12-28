# Native 60 for Enhanced

With the **Direct** renderer active, open **F1 → Display → Game timing**
and choose **Native 60 · Experimental**. If you just selected Direct, quit
and reopen Enhanced first. Existing timing preferences and Classic keep
their current behavior.

Native 60 targets one game update per video field in US single-player
missions, about 59.94 per second. The game can read controls, run simulation
and draw a new view on each update. **Adaptive** instead adds intermediate
views between the usual game updates. Selecting Native 60 disables Smooth
Motion. Turning Adaptive back on returns game timing to Performance.

## Timing and picture quality

- The video clock, audio clock and game time base stay unchanged. Enhanced
  credits the first ready retrace in the original end-of-frame callback
  and skips the redundant wait only after a successful disc status check.
  The game still owns the swap, drive errors and recovery.
- Normal timing applies outside active solo gameplay, including pauses,
  letterboxed scenes, death and mission exit. The Performance CPU and
  graphics allowances apply during solo views. No matching source or
  original game files change.
- The private Metal scene can step down from 4× to 3× or 2× under load.
  Two consecutive GPU samples over 13 ms trigger a reduction. A sample
  of at least 22 ms on the second frame can take 4× directly to 2×.
  Recovery takes 30 consecutive samples with a projected cost below
  11.5 ms at the next size. Output dimensions, MSAA and feedback passes
  retain the selected settings. The 1× and 2× choices stay fixed.
  **F9** shows the internal width and marks a reduction with an asterisk.
- US automatic weapons consume one update when firing before counting
  down to the next round. Enhanced accounts for the missing field, keeps
  the alternating rounding of odd intervals and handles occasional
  two-field updates. The empty-clip correction uses the observed hand
  and mounted reload handoffs. The game still changes ammo, spawns
  projectiles and runs weapon scripts.
- See [gameplay clocks](Native60Systems.md) for AI scoring, air steering,
  animation, physics, timers and cases where event ordering can differ.

## Repeatable comparisons

Register trusted local saves using the [checkpoint instructions](Performance.md).
The following examples use local registration names. Pick a checkpoint
in active gameplay for each mission.

```sh
python3 -m unittest discover -s tests -p '*native60*.py' -v
python3 scripts/benchmark_native60.py --onscreen deck-combat boat fall midnight pistol singapore gold kwai carrier
python3 scripts/benchmark_native60.py --track fire carrier idle-slot3-fire
python3 scripts/benchmark_native60.py --track jump carrier
```

The tool mutes the game, isolates storage, checks state digests and alternates
which mode runs first. It records raw logs and summaries under the local
build directory. Omit `--onscreen` to measure simulation and Metal submission
offscreen. Only a visible, unlocked display can provide presentation data.
The control uses Performance timing. Both runs use Direct, Smooth Motion
off, 16:9, 100% field of view, 2× MSAA, 16× anisotropic filtering and
persistent bodies. The default ceiling is 4×. Use `--scale` to change it.

After 60 warm-up fields, the measured interval spans 360 fields, about
6.006 seconds. Inputs use fields so both rates see the same command
durations. The action track walks, turns and fires. Pearl Harbor and
sustained-fire registrations use a held trigger. Overrides include
`move`, `fire`, `burst`, `jump` and `idle`. For the Guadalcanal mounted-gun
ending, `--track sweep` starts at restore, fires while alternating aim,
and checks for a win followed by at least 60 fields outside native timing.
The fixed-input sweep lasts through field 683. If the firefight continues,
a separate completion check uses the camera direction to steer the stick
across fixed elevation bands. This portion tests progression with aim
corrections. It does not compare identical stick input. The tool flags
win times more than two fields apart for review.

The comparison checks the mission and controller trace, unique render
serials, absence of interpolated views, game timers, ammunition, shots,
win flag, living and friendly actor counts, position and aim. Position
samples one field apart can use a recorded pose at the same level timer
to account for moving platforms. Review thresholds are 0.05 world units,
one degree, two timer fields, 58 native updates per second and 98–102% speed.
Missing display timestamps are reported separately on visible runs.
A short checkpoint comparison cannot establish identical AI behavior,
every weapon script or full mission completion.

## M1 campaign measurements

An initial on-screen pass on a 60 Hz M1 compared one muted checkpoint
per mission at a 4× ceiling. Both columns count game updates. Display
FPS uses Metal presentation times. Gaps count consecutive presentation
times more than 25 ms apart. All nine passed the gameplay comparison
above over the measured window. The last row failed the separate
presentation completeness check.

| Mission | Performance | Native 60 | Display FPS | Timestamps / frames | Gaps |
| --- | ---: | ---: | ---: | ---: | ---: |
| Day of Infamy | 29.97 | 59.94 | 59.86 | 360/360 | 26 |
| Pearl Harbor | 29.97 | 59.61 | 59.67 | 358/358 | 47 |
| Fall of the Philippines | 29.97 | 59.94 | 59.93 | 360/360 | 36 |
| Midnight Raid on Guadalcanal | 29.97 | 59.61 | 59.58 | 358/358 | 3 |
| Pistol Pete Showdown | 29.97 | 59.95 | 59.92 | 360/360 | 1 |
| Singapore Sling | 29.97 | 59.94 | 59.95 | 360/360 | 2 |
| In Search of Yamashita's Gold | 29.97 | 59.93 | 59.92 | 360/360 | 11 |
| A Bridge on the River Kwai | 29.97 | 59.77 | 59.75 | 359/359 | 4 |
| Supercarrier Sabotage | 29.97 | 59.44 | 58.91 | 354/357 | 17 |

Near-60 average rates can still include unevenly spaced frames. The
boat spent the whole window at 2×, while the deck kept 4×. The initial
pass preceded the final scheduling, shake, mixed-field weapon, HUD and
body settling adjustments.

A second muted pass repeated the native side after the adjustments,
using the same Performance traces as controls. The camera direction
check before firing passed on all action tracks. On the deck the turn
ended at the same angle in both runs. After eleven shots the horizontal
angle differed by 0.025 radians (1.43°), above the one-degree review
threshold. The game applies a random horizontal kick when firing.
Shot counts, ammo, friendly and living counts, movement endpoints and
game timers stayed within the comparison limits in all nine windows.

| Mission | Updates/s | Display FPS | Timestamps / frames | Gaps |
| --- | ---: | ---: | ---: | ---: |
| Day of Infamy | 60.41 | 59.85 | 356/360 | 16 |
| Pearl Harbor | 59.24 | 59.21 | 358/359 | 28 |
| Fall of the Philippines | 59.94 | 59.74 | 360/360 | 30 |
| Midnight Raid on Guadalcanal | 59.61 | 59.34 | 358/358 | 19 |
| Pistol Pete Showdown | 58.81 | 57.78 | 354/360 | 30 |
| Singapore Sling | 59.94 | 58.79 | 355/360 | 51 |
| In Search of Yamashita's Gold | 59.96 | 58.60 | 351/360 | 48 |
| A Bridge on the River Kwai | 60.03 | 59.34 | 355/359 | 29 |
| Supercarrier Sabotage | 59.44 | 56.46 | 339/357 | 39 |

Measurements cover short windows on one machine. A small timing
difference at either endpoint can move the measured rate above or
below the video refresh rate. Missing presentation callbacks prevent
confirmation of a displayed frame for every update. Background load
varied between runs, including a build during the Gold checkpoint.
These figures do not guarantee uninterrupted 60 Hz presentation.

### Combat checks

- Both rates produced 89 mounted firing updates during a six-second tank
  replay. The native run measured 59.70 updates/s and 59.72 displayed
  FPS with two missing timestamps. At a second tank checkpoint, the same
  89 firing updates left four actors alive in Native 60 versus three in
  Performance. This also occurred offscreen.
- Sustained fire on the carrier credited 23 shots in both modes. Horizontal
  aim after recoil differed by 0.018 radians (1.03°) in the repeat.
  Separate reload and burst replays matched the 202-field reload
  interval and nine pistol shots. These tests check firing cadence.
  The extra opportunities to move, aim and advance random effects can
  change which shot hits a target.
- At the Guadalcanal mounted-gun ending, Performance won at field 670.
  Native 60 still had an active firefight there. Over the measured
  interval both produced 89 mounted firing updates and advanced the level
  timer by 360, with eight actors alive in Performance and seven in
  Native 60 at the end of that interval. A separate local test aimed at
  individual soldiers with controller inputs after field 683. Native 60
  won at field 1314, switched to ordinary timing on that field and kept
  the win through the outro. This verifies progression with adjusted aim.
  The original fixed sweep still differs in hits and time to victory.
  The repeatable test uses fixed aim directions after the initial sweep
  and does not read enemy positions. In the local 2× offscreen replay
  it reached the win at field 1587, dropped native timing immediately
  and retained the win through field 2403. The benchmark reports the
  difference in living actors and win timing for review.
