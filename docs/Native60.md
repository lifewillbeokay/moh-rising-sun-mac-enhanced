# Native 60 for Enhanced

New Enhanced installations use **Direct** and **Native 60** with Smooth
Motion off. Existing preferences and Classic stay unchanged. To switch an
existing installation, choose **F1 → Display → Renderer → Direct** and
relaunch if the renderer changed. Then choose **Game timing → Native 60**.

Native 60 targets one game update per video field in US single-player
missions, about 59.94 per second. The game can read controls, run simulation
and draw a new view on each update. **Adaptive** instead adds intermediate
views between the usual game updates. Selecting Native 60 disables Smooth
Motion. Turning Adaptive back on returns game timing to Performance.

Use **Game timing → Performance** with Smooth Motion off to return to
30 updates per second. Our checks cover [selected mission events](Native60Flow.md)
and [short on-screen replays](#pacing-on-60-hz-displays) on a 60 Hz M1.
Aiming after a burst, individual kills and AI decisions can vary. Long
sessions and other displays need additional testing.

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
  11.5 ms at the next size. The same rules apply during motion blur.
  The scene may soften briefly during an explosion. Metal blends the
  previous frame at the current scene resolution, then expands the result
  before saving it for the next frame. Output dimensions and MSAA stay
  unchanged. The 1× and 2× choices stay fixed.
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

## Pacing on 60 Hz displays

When a visible solo scene is running at Native 60 on a reported 60 Hz
screen, Enhanced asks Metal to keep each frame on screen for at least
16.5 ms and allows up to two pending presentations. Waiting for the first
of two callbacks leaves a refresh for uneven workloads. A missing signal
after 26 ms or a zero timestamp releases the wait and skips pacing for
60 submissions. This keeps a locked or disconnected display from stalling
the game. Other refresh rates, hidden windows, offscreen tests and Adaptive
Smooth Motion use their existing paths.

Add `--require-paced` to the on-screen command on a 60 Hz display. The
extra checks flag a missing or duplicate submission, an unmatched timestamp,
fewer than 95% paced submissions, under 58 displayed FPS or a 95th percentile
above 20 ms between consecutive game frames. The benchmark checks display
times in presentation order even when Metal delivers callbacks out of order.
Gaps over 25 ms include holes in the trace. The consecutive interval
percentile excludes pairs with missing frames.

### M1 measurements with pacing

One paired, muted pass used the settings and field window above. Rates are
frames per second. Shown is the number of distinct Metal timestamps over
real submissions. Paced counts frames submitted through the new queue.
The last two time columns measure the 95th percentile between consecutive
frames and the median from final submission to presentation, in milliseconds.
Submission time excludes input sampling, simulation and most scene rendering.

| Mission | Performance | Native 60 | Display | Shown | Paced | Gaps | p95 interval | Median wait | Review |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Day of Infamy | 29.97 | 59.70 | 59.67 | 360/360 | 360 | 2 | 16.67 | 32.8 | — |
| Pearl Harbor | 29.97 | 56.65 | 56.68 | 359/359 | 359 | 16 | 16.67 | 32.8 | display pacing, performance |
| Fall of the Philippines | 29.97 | 59.81 | 59.84 | 360/360 | 360 | 1 | 16.67 | 32.7 | yaw |
| Midnight Raid on Guadalcanal | 29.97 | 60.03 | 60.00 | 358/358 | 358 | 0 | 16.67 | 32.7 | — |
| Pistol Pete Showdown | 29.92 | 59.97 | 60.00 | 360/360 | 360 | 0 | 16.67 | 32.8 | — |
| Singapore Sling | 29.97 | 60.02 | 59.65 | 360/360 | 353 | 3 | 16.67 | 32.7 | — |
| In Search of Yamashita’s Gold | 29.16 | 59.64 | 59.34 | 359/359 | 352 | 4 | 16.67 | 32.7 | — |
| A Bridge on the River Kwai | 29.97 | 59.89 | 59.84 | 359/359 | 359 | 1 | 16.67 | 32.7 | — |
| Supercarrier Sabotage | 29.97 | 58.70 | 58.69 | 359/359 | 359 | 8 | 16.67 | 32.7 | — |

Metal reported all 3,234 real frames, including 14 submitted without
pacing. There were 35 gaps over 25 ms across the nine checkpoints,
compared with 290 in the earlier second pass below. These were separate
runs on one Mac, with other gameplay fixes between builds. This measures
visible cadence and cannot establish controller latency.

The queue length is a compromise. In separate six-second checks, allowing
one pending frame gave about 16 ms from final submission to presentation
in Singapore but dropped the boat to 50.5 displayed FPS. Two pending frames
kept the median near 33 ms. The change prioritizes even spacing at the cost
of extra time in the queue.

Two results needed review.

- In Fall of the Philippines, both modes started firing at the same
  angle, fired 17 times, had three rounds left and ended with the same
  actor counts. Horizontal aim differed by 0.028 radians (1.6°) after
  the burst. The one-degree flag stays in place. Matching recoil with
  controlled random draws does not reproduce the order of all other
  random events during a mission.
- On the boat, one 112 ms field coincided with a 117 ms presentation
  gap. The CPU thread used 19.7 ms and spent under 0.1 ms acquiring the
  drawable on that update. The trace does not identify the source of
  the rest of the delay.
  A second muted pair using `--require-paced` passed with 29.96 and
  59.82 updates/s respectively. Metal reported all 359 frames at
  59.84 displayed FPS with one gap over 25 ms.

A separate sustained-fire check at the Guadalcanal tank showed 57.7
displayed FPS, one missing timestamp and 14 long gaps. The repeat showed
60.0 displayed FPS, all 358 timestamps and zero long gaps. Both runs
recorded 89 mounted firing updates. The 4× selection is a ceiling.
These checks used mostly 2× scene rendering.

## Earlier M1 campaign measurements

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
