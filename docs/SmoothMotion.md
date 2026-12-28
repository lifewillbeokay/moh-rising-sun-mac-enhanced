# Smooth Motion and performance measurements

Choose **F1 → Display → Smooth Motion → [Adaptive](NativeRendering.md)**
to draw additional frames in solo play at up to 120 FPS. **Off** is the
default. Selecting Adaptive while Native 60 is active switches game timing
to Performance. For a fixed render scale choose Performance and Off.
Direct with Adaptive can [adjust supersampling](NativeRendering.md#adaptive-supersampling)
on a 60 Hz display.

The [benchmark](../scripts/benchmark_enhancements.py) retains two test modes
outside the player menu. Independent (stage 4) runs the display worker at
the game rate. Fixed 60 FPS (stage 5) requests one intermediate view per
update. These isolate the cost of presentation and interpolation.

## What changes in each stage

| Stage | Change added in this stage | Validation |
| --- | --- | --- |
| 0 | Direct presentation with all three new CPU and draw changes disabled | Same executable, checkpoint, controls and timing as the other stages |
| 1 | [Group adjacent GX draws](../runtime/BatchGX.hpp) that differ only in their position matrix. Use up to ten entries in the vertex shader's matrix table. | [Batch fixture](../tests/batch.cpp) checks vertex strides, matrix and normal rows, shader state restoration, flushes and state boundaries. |
| 2 | [Calculate verified chunk indices](../runtime/Dispatch.hpp) after checking the complete table. [Transfer paired registers](../runtime/DispatchMemory.hpp) with ARM64 zip and unzip operations. | [Dispatch fixture](../tests/dispatch.cpp) compares routing and invalidation with the original table, including holes. Register tests compare the raw bits of both lanes. |
| 3 | [Use native code](../runtime/Native.hpp) for selected system time, camera vector and aligned memory fill operations. Specialize one [particle program](../runtime/ParticlesMetal.hpp) on Metal. | [Native fixture](../tests/native.cpp) checks registers, RAM, cycle accounting, yields and rejected calls against the locally built module. The [Metal test](../tests/motion.mm) checks the color and alpha outputs and original-pipeline retry. |
| 4 | [Present from a serial Metal worker](../runtime/DisplayMetal.hpp). Keep the game thread responsible for the guest and GX commands. | [Metal fixture](../tests/motion.mm) verifies all 4,096 pixels of a test pattern, backpressure and worker teardown. |
| 5 | [Draw an intermediate view](../runtime/SceneMetal.hpp) with interpolated camera and object transforms. | The same fixture checks instancing, visibility, camera cuts, cadence and a solid triangle moving through an empty region between its endpoints. |
| 6 scene | [Native geometry, materials, skinning and scene scheduling](NativeRendering.md) with up to three additional 3D views | The runner requires recorded scene transforms and actually presented extra views. Stages 0–5 disable these four changes for comparison. |

The first three changes are on in Enhanced by default. The build applies
the hooks to hash-checked copies of the host files. Classic keeps the
original execution paths. The matching project, generated module and
disc data do not need changes.

## How the extra view works

The worker handles drawable acquisition, final copying and presentation
on the same ordered Metal command queue. Three private texture slots
keep a producer from overwriting an image before the worker submits it.
The worker has no access to guest RAM. The game continues to own input,
audio, AI, timers, hit detection and scoring.

In the fixed 60 FPS test, Enhanced records supported draws for the duration of a
render pass and replays them into separate color and depth targets.
[Pose history](../runtime/Motion.hpp) matches nearby instances across
consecutive updates using the pipeline, material, vertex layout and lens.
The world camera helps place newly visible tiles. Each intermediate view
uses the current HUD, colors and effects. The game only sees its original
framebuffer, including for readbacks and saves. On the first update after
a reset, the renderer collects poses and initializes its private color and
depth targets from the completed frame. This avoids replaying the entire
scene before a second set of poses exists. An unpaired scene skips the
extra display copy.

This is experimental. Some skinned models, particles, texture animations
and UI still move at game speed. Repeated objects can be mismatched.
Intermediate views can add latency and use more GPU time. Expect gaps in
the extra views after loads, at camera cuts, when too few poses match or
when the previous producer is still waiting on the GPU. After a backlog,
the renderer waits for six clear submissions before trying again. A late worker
can skip an extra view. Choose **Off** for the lowest overhead.

## Direct mouse preview

With the native renderer, **Adaptive** and **Mouse aiming → Direct**,
Enhanced [samples pending mouse movement](../runtime/FreshLook.hpp)
just before uploading the scene to Metal. Only the first world viewport
rotates. The weapon and HUD keep their own positions. Intermediate views
carry the previous preview until the next game pose takes over. The
normal facing update still consumes each displacement once. Recoil, hit
tests, camera limits and game timing remain under game control.

This applies to solo play on foot. Scopes, camera cuts, heavy camera roll,
steep pitch, mismatched scripted views, blur feedback and discontinuous
frames skip preview. The most recent input must be under 50 ms old. A
turn beyond 0.04 radians (about 2.3°) continues on the next game update
because the scene was already culled. Near a screen edge this can briefly
reveal missing geometry. During a turn, dense billboards use separate
passes so views with different angles cannot share their positions.

For a controlled comparison, use the same muted on-foot replay twice via
`scripts.performance.launch`. Set `RISING_SUN_EAGL=direct`,
`RISING_SUN_PRESENTATION=3` and `RISING_SUN_LOOK_TEST=1` in `extra_env`.
Add `RISING_SUN_NO_FRESH_LOOK=1` for the control run. The test injects
small pans, stops and reversals once per eligible scene only during
profiling replays. Use `RISING_SUN_LOOK_PROFILE=1` alone to record real
Direct mouse movement without injecting anything.

Each eligible `[fresh-look]` record reports the latest input age at
pose sampling (`age_us`), age at gameplay consumption (`consumed_us`)
and how far the prior preview preceded consumption of that same input
(`lead_us`). `residual_urad` measures the angular difference between the
prior rendered target and the next camera, including recoil and other
camera motion. A value of −1 means no matching sample. These are host
timings from input delivery, excluding display and device latency.

On an Apple silicon slot 3 replay, both arms produced identical player,
soldier and scenario traces over updates 25,200–25,380. Across the full
run, 138 injected turns paired with the next game read. The median lead
at pose upload was 3.51 ms. Median angular error fell from 12,649 to 0
microradians. Nineteen samples retained one step of error, primarily at
the start of turns. These offscreen measurements use synthetic delivery
at submission. They do not measure physical mouse-to-screen latency.

## Reproduce the measurements

Build Enhanced, then [register trusted checkpoints](Performance.md#build-a-local-library).
The names below refer to private local states. Substitute your own names.
Run one benchmark at a time with the test window visible.

```sh
python3 -m unittest discover -s tests -v
python3 tests/test_dispatch.py --bench
python3 tests/test_native.py --benchmark
python3 scripts/benchmark_enhancements.py deck-combat pearl-boat-20fps
python3 scripts/benchmark_enhancements.py deck-combat --stages 0 3 4 5 --repeat 2
```

The [runner](../scripts/benchmark_enhancements.py) creates a private
directory under `.build/` with a JSON report and one log per run.
It checks the binary digest between runs and compares each stage to
the lowest selected stage. Even repetitions reverse the order. Use
`--compare path/to/report.json` to compare a prior run of the same
state, input, window, settings and repetition. Keep those files local.

Game FPS comes from the game frame counter. Display FPS uses Metal's
presentation timestamps, including only frames with positive timestamps.
A missing callback and a callback with a zero timestamp are tracked
separately. Extra views are counted only if presented. GPU measurements
cover completed producer commands. They can straddle updates and exclude
the independent worker's final display copy. Draw counts cover original
game submissions and exclude the additional Metal replay.


## Apple M1 results

The dispatch benchmark alternates the order over nine samples. The native
comparisons use seven samples per path and a verified local game module.
Times below are medians in nanoseconds. These measurements isolate small
operations. Their effect on a complete frame depends on call frequency,
GPU load and the rest of the game thread.

| Operation | Before | After |
| --- | ---: | ---: |
| Chunk verification lookup, uniform addresses | 4.025 | 1.292 |
| Round trip of all 32 paired registers | 22.411 | 14.800 |
| System time, three entry points | 10.67–16.61 | 2.86–3.57 |
| Camera vector, four entry points | 55.34–55.90 | 10.82–10.88 |
| 256-byte fill, two entry points | 132.94–137.43 | 5.63–6.02 |

Each of the nine native entry points also passed 4,096 comparisons
against the translated implementation. The fixture compares the entire
CPU state and affected memory on each call, then all RAM after each group.

### Matched gameplay windows

Both scenes used US Disc 1 and the earlier Performance timing (225% CPU, 2× GX),
3× internal resolution, 16:9, 100% field width and 2× MSAA. The first
scene covers 350 updates on the California deck (2,140–2,490), with
scripted input. The second covers 240 updates on the Pearl Harbor boat
(2,757–2,997), with neutral input during heavy spray. A row includes the
changes from all preceding rows. Compare adjacent rows within one scene.
CPU and GPU columns are milliseconds per game update. CPU p95 is the
95th percentile. The final two columns give the number of intermediate
views actually shown and the number of zero-time Metal callbacks.

#### California deck

| Stage | Draws | CPU mean | CPU p95 | GPU mean | Game FPS | Display FPS | Gap p95 (ms) | Audio underruns | Extra | Dropped |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 baseline | 926.3 | 21.22 | 23.84 | 7.95 | 29.97 | 30.04 | 49.52 | 0 | 0 | 0 |
| 1 batch | 701.9 | 21.17 | 23.91 | 7.38 | 29.97 | 29.97 | 39.61 | 0 | 0 | 0 |
| 2 dispatch | 701.9 | 21.48 | 23.61 | 7.06 | 29.97 | 29.96 | 39.71 | 0 | 0 | 0 |
| 3 native | 701.9 | 20.09 | 22.63 | 7.67 | 29.97 | 29.97 | 39.72 | 0 | 0 | 0 |
| 4 independent | 701.9 | 19.84 | 22.06 | 10.54 | 29.97 | 29.96 | 33.33 | 0 | 0 | 0 |
| 5 smooth | 701.9 | 20.13 | 21.92 | 13.76 | 29.97 | 60.00 | 16.67 | 0 | 350 | 0 |

Batching saved 24.2% of game draw calls. Dispatch alone added 0.31 ms of
mean CPU time in this window despite a faster isolated lookup. With all
three default changes the mean fell by 1.13 ms relative to the baseline.
The independent worker reduced the 95th percentile presentation gap from
39.72 to 33.33 ms while adding GPU work. Smooth Motion displayed 700
views across 350 updates. The largest observed gap was 16.67 ms. All
six runs fired five rounds, changed the clip from 20 to 15 on the same
updates and advanced the level timer by 700 ticks.

In a separate mounted gun comparison, four warmed captures at updates
9,605, 9,620, 9,630 and 9,894 matched the original draws byte for byte.
The first cold comparison at 9,605 differed while the runs had different
numbers of shader builds. It matched on the warm replay. The runner's
shutdown screenshots can land on different updates. Avoid comparing
them as if they were synchronized.
#### Pearl Harbor boat

| Stage | Draws | CPU mean | CPU p95 | GPU mean | Game FPS | Display FPS | Gap p95 (ms) | Audio underruns | Extra | Dropped |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 baseline | 2221.7 | 29.78 | 32.16 | 14.96 | 29.97 | 29.99 | 36.35 | 0 | 0 | 0 |
| 1 batch | 1658.2 | 29.26 | 31.65 | 14.99 | 29.97 | 29.99 | 37.58 | 0 | 0 | 0 |
| 2 dispatch | 1658.2 | 29.56 | 31.91 | 15.31 | 29.97 | 30.00 | 37.51 | 0 | 0 | 0 |
| 3 native | 1658.2 | 29.73 | 32.78 | 16.51 | 29.97 | 29.89 | 38.37 | 0 | 0 | 1 |
| 4 independent | 1658.2 | 29.66 | 32.94 | 14.46 | 29.97 | 30.00 | 33.33 | 1 | 0 | 0 |
| 5 smooth | 1658.2 | 31.27 | 34.36 | 26.09 | 29.97 | 51.82 | 33.33 | 0 | 173 | 0 |

The boat saved 25.4% of game draw calls. Mean CPU time with all three
default changes was within 0.05 ms of baseline. The direct path dropped
one presentation in that configuration. Independent recorded one audio
underrun, which failed the audio check for this run. The CPU took
50.31 ms at update 2,781 just before the underrun. The trace alone
cannot identify its cause.

Smooth Motion delivered 173 extra views in 240 updates. It preserved
the full game rate with no audio underruns, with an average of 51.82
display FPS and a longest gap of 66.67 ms. GPU time increased by 11.63 ms
per update relative to Independent. All six runs advanced the level
timer by 480 ticks with the same neutral input, shot count and ammo trace.

An earlier pass, before the final Metal state reuse and vertex compiler
changes, also ran at 60.00 display FPS on deck. On the boat it recorded
one audio underrun each at stages 2 and 4. Stage 4 ran at 98.5% clock
speed. Stage 5 showed 48.60 FPS with 35.91 ms p95 CPU time, exceeding
the CPU regression threshold. Timing varies between passes. These short
windows do not establish sustained 60 FPS across the campaign.

### Follow-up tests

Two more boat comparisons alternated Direct and Independent, then
Independent and Direct. All four held 29.97 game FPS at 100% speed, with
zero dropped presentations, zero audio underruns and matching counters.
Independent lowered p95 CPU time from 33.05 to 29.82 ms in the first pair
and from 31.29 to 29.83 ms in the second. The earlier underrun remains
a reason to test longer sessions.

```sh
python3 scripts/benchmark_enhancements.py pearl-boat-20fps --stages 3 4 --repeat 2
```

### Integration and campaign checks

With the updated app and View menus, a fresh-card boot reached Day of
Infamy. At 3× resolution, 64 seconds of gameplay averaged 29.97 game FPS
and 29.97 updates per second at 100% speed. The 1,918 measured intervals
included no interval of 50 ms or longer and no audio underruns. This test
used keyboard, mouse and a virtual controller. Physical controller testing
was outside this pass.

The six-stage measurements above preceded the AppKit menu cleanup. An
additional campaign pass used Performance timing, the three default
optimizations, direct presentation and scripted input. Fall of the
Philippines, Pistol Pete Showdown, Singapore Sling, In Search of
Yamashita's Gold and A Bridge on the River Kwai ran at 29.96–29.97 FPS
with zero audio underruns and the same shot, clip, input and timer traces
as a previous local benchmark. Kwai went from 1,185.8 to 330.1 draws
per update. Several other scenes showed no draw reduction.

Two checks warranted a repeat. Midnight Raid completed its measured
window without the required final screenshot. Supercarrier recorded
16.48 ms p95 CPU time against 13.82 ms in the earlier report. To
control for differences between runs, compare stages 0 and 3 on one
build using the same two checkpoints.

```sh
python3 scripts/benchmark_enhancements.py carrier midnight --stages 0 3
```

On the final menu build both pairs passed, including the captures, with
matching gameplay counters. Supercarrier p95 CPU time went from 14.15
to 13.41 ms, and Midnight Raid from 17.27 to 16.97 ms. Both held
29.97 game FPS and had zero audio underruns. Together these checks
cover one scene in each solo mission. Only the deck and boat were tested
across all six stages.

## Controller preview

Direct + Adaptive samples the latest macOS gamepad state at the same
point as the mouse preview. It previews one nominal 60 Hz step of stick
turn, bounded to 0.04 radians. A stick reports a rate, so a held direction
keeps turning as long as controller snapshots stay fresh. The world turns
visually before the next poll. Only the normal game update changes facing,
aim assist, recoil and shot direction. A fast reversal can briefly lead
the actual aim point. The usual camera and continuity checks still apply.

The game can update facing twice for one Direct frame. Compare the
submitted camera to the first and last facing samples from that update.
Never relax the tolerance to accept a scripted camera. Apply the same
host dead zone and look sensitivity as normal polling, then estimate the
game's stick clamp, event dead zones, sensitivity curve, turn rate and
vertical inversion. Unknown profiles and nonstandard look axes skip the
estimate. A keyboard look command or mouse movement takes priority.

The layouts and response are based on the pinned GR8E69 reconstruction
of the [device manager](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/devicemgr.cpp#L58-L94),
[input events](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/input.cpp#L87-L151)
and [player turn rates](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/player/player.cpp#L1307-L1325).
The estimate omits game-side acceleration, aim assist and recoil.

For a muted test use the mouse comparison above with
`RISING_SUN_LOOK_TEST=pad` instead of `1`. Use a neutral on-foot checkpoint
and add `RISING_SUN_CAMPAIGN_RATIO=2` to both runs. Compare
`scripts.campaign.trace` at every update, including both sticks, shots,
player facing and actors. The synthetic stick changes after scene
submission and before Metal upload, in both runs. Check for previews
during onset and sustained turns and none during rests or in the disabled
control. The stick trace reports the camera, player and proposed turn.
Mouse consumption and residual fields do not measure controller latency.

A muted slot 4 replay in Midnight Raid on Guadalcanal covered updates
12292–12492 inclusive on Direct with Adaptive, 3× and 2× MSAA. With
simulated mouse aiming selected, all 100 nonzero stick samples produced
previews and all 101 rest samples stayed still. The disabled control
produced none. Both runs returned the same 19 campaign fields at every
update. This checks synthetic input and rendering behavior. Measuring
Bluetooth or physical input-to-display latency requires a hardware test.
