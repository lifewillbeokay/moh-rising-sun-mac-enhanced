# Performance in Rising Sun Enhanced

[Read the counters](Playing.md#performance-diagnostics) · [Register checkpoints](#build-a-local-library) · [Compare builds](#compare-changes) · [All docs](README.md)

Choose a test that matches what you want to measure.

| Test | What it measures |
| --- | --- |
| [Native 60](Native60.md#repeatable-comparisons) | Compares the new-install target of 59.94 game updates per second with Performance timing on the same checkpoints. |
| [Fresh-card boot](Validation.md#reproduce-a-boot) | Checks startup, loading, menus, input and 29.97 FPS gameplay with a disposable profile. |
| [Campaign suite](#build-a-local-library) | Compares repeatable gameplay at 29.97 updates per second across builds. |
| [Adaptive Smooth Motion](SmoothMotion.md) | Measures extra frames presented between game updates and the work needed to draw them. |

Check game speed, game updates and displayed frames separately. A game can
keep real time while missing frames. A display can show 60 FPS with only
30 game updates per second when interpolation is active.

## When play slows down

Open the newest CSV under
`~/Library/Application Support/Rising Sun Enhanced/Performance/`.
Read the last few rows alongside the preceding frames. The final row is
the trigger. At the target rate, one game update takes about 16.7 ms in
Native 60 or 33.4 ms in Performance. The CPU column
measures time running the combined game and graphics thread. Subtracting
CPU time from wall time alone cannot distinguish a wait from pacing.

| Signal | What to check |
| --- | --- |
| `guest-retrace` | Guest time rose past 41.67 ms while wall time kept up. Compare video fields and CPU budgets. |
| `cpu` | At least 30 ms on the game thread. Sample the process and compare the same scene before changing dispatch. |
| `metal-wait` or `drawable` | At least 5 ms waiting for existing command completion, readback or the next drawable. Check presentation, display load and visibility. |
| `shader` | At least 5 ms in a library or pipeline build on this thread. Compare cold and warm runs. |
| `other-delay` | Long wall interval without a matching measured cause. Check scheduling, I/O, focus and background work. |

The label is a clue. Multiple costs can overlap. The CSV keeps individual
durations, draw calls, resolution, MSAA, field width, aspect index, CPU
budget, logical update, live mission and level, and audio underrun deltas.
`gpu_completed_us` sums execution durations reported by completed render
command buffers since the previous sample. It can arrive late or span
several frames. `builds` includes work on compiler threads. Neither proves
a stall. The probes introduce no GPU synchronization.

The [monitor](../runtime/Performance.hpp) stores 90 frames in a fixed ring.
It requests a report when 12 frames take at least 460 ms, any frame takes
at least 100 ms, or the audio DMA underrun count rises. After a trigger it
waits 300 frames before requesting another. Menu transitions, host resume
and discontinuities such as a rewind break the history. An off-thread
writer has one pending slot and rotates eight files. Busy or unwritable
storage can lose a report. It never automatically saves a state, takes a
screenshot or uploads anything. Classic does not enable these diagnostics.

## Check the movie after Pearl Harbor

The clock percentage can read 100% while the player skips from one
keyframe to the next. The gameplay update counter stays still during a
movie. Check rendered intervals and decoded frame numbers separately.

1. Load a copy of a late boat checkpoint. Let the mission finish with
   neutral controls. Leave the movie running for at least 15 seconds.
2. Repeat from a state captured during the stutter, if available. Keep
   the same display settings. Look for continuous motion after the audio
   catches up.
3. For a local trace, record the current frame and target at offsets
   0x44 and 0x48 from the player in r3 on entry to the
   [decode check](../runtime/MovieClock.hpp). Expect consecutive frames
   once playback settles. Keep the trace and checkpoints outside Git.

In a replay from the boat, the second timer reading came back 29 ticks
earlier than the first. Unsigned conversion to milliseconds gave the
movie an offset of −1,824,459,688 ms. Enhanced clamps an initial negative
interval of up to one millisecond to zero. For existing states it checks
for an offset below −2 seconds, a target over 60 frames ahead and agreement
between the raw timer and played audio within one second. It restores
the offset and clears stale drift in memory. The original decoder still
decides when to advance. The saved file and global clock stay unchanged.

The transition replay rendered at 29.97 FPS for 35 seconds with the fix.
In a separate trace of the affected state the decoder was already at
frame 401. It held that image for 1.08 seconds as the audio caught up,
then advanced 650 times without a skip at 29.97 FPS. The same state
previously advanced ten frames at a time.

Two packaged builds replayed the same affected state at 1920px, 16:9,
2× MSAA, Performance timing, Smooth Motion and bicubic filtering. For
complete render intervals between seconds 1 and 16 after restore, the
previous build averaged 2.98 FPS with a 449.9 ms 95th percentile. The
updated build averaged 29.97 FPS with a 33.6 ms 95th percentile and
zero intervals over 50 ms. Original timing with Smooth Motion and
filtering off also went from 2.98 to 29.97 FPS. The longer replay
reached the mission results screen without input.

## Build a local library

Use the same US revision, runtime state format and disc as the checkpoint.
Use only states from a trusted local app. The header and SHA-256 checks
detect obvious mistakes and later changes. They cannot establish the
safety of a downloaded snapshot. A GameCube memory card file (`.gci`) is
a profile. Use it on an isolated card to select missions, then capture a
local gameplay state. Never replace a player's card to run a test.

In active gameplay, save to an unused numbered slot using **F1 → Saves**.
Omit both update numbers to let the importer run a short disposable
replay. It checks the mission, skips 60 updates after the restore and
selects the next 240 for measurement. Use `--start` and `--end` together
to include a specific event. Allow time for restore and shader warm-up,
then measure at least 150 updates. The live CSV and the local replay log
both record update numbers.

For example, with the local boat checkpoint saved at update 619 and a
carrier checkpoint saved shortly before update 180, run these commands
from the repository root. Substitute the actual paths and update numbers.

```sh
python3 scripts/performance.py add jungle /path/to/jungle.sav --mission 5 --action
python3 scripts/performance.py add boat /path/to/boat.sav --mission 2 --start 645 --end 995 --action
python3 scripts/performance.py add carrier /path/to/carrier.sav --mission 9 --disc 2 --start 180 --end 420 --action
python3 scripts/performance.py list
python3 scripts/performance.py run boat carrier
python3 scripts/performance.py run --all-missions
```

Names are immutable. Import creates a private copy under
`.build/checkpoints/` and pins its digest in a local manifest. Saving over
the original slot cannot silently change the benchmark. A clean checkout
contains no checkpoints. Each run opens Enhanced in smoke mode with its
own temporary card, state directory and settings. The report, logs and
final screenshots go in a fresh `.build/perf-*/` directory. Close other
copies of the game first. Do not commit or share state files or captures.

The runner verifies the live US campaign level. Mission select uses
levels 1, 11, 2, 3, 4, 5, 7, 8 and 9 in that order. Use Disc 1 for campaign
positions 1–6 and Disc 2 for 7–9. An unmeasured mission is listed even
when other scenes pass. `--all-missions` makes missing coverage an error.

## Compare changes

```sh
python3 scripts/performance.py run --binary "/path/to/previous.app/Contents/MacOS/RisingSun" boat
python3 scripts/performance.py run --compare .build/perf-EXAMPLE/report.json boat
python3 scripts/performance.py run --original-budget boat carrier
python3 scripts/performance.py run --performance --all-missions
python3 scripts/performance.py run --repeat 3
```

Both binaries need the same replay probes. The fixed configuration is
3× (1,920 pixels wide), 16:9, 100% field width, 2× MSAA and a 150% guest
CPU budget. `--performance` requires 350% guest CPU and 3× graphics
command timing in every measured update. It overrides settings in the
report for that run and leaves registered checkpoints unchanged.
`--original-budget` measures a 100% control with the same
checks, so a slow control exits nonzero. It is a separate experiment.
The comparison command requires identical manifests, including the
checkpoint digest, window, input script, settings and repetition number.

By default the pad is neutral. `--action` pushes forward on relative
updates 10–49, aims right on 55–76 and holds the right trigger on 85–109.
The test reads the game's processed pad for all three actions. The report
also records the live shots-fired delta, clip counts and level timer from
the game. The `events` list starts at the first update and records changes
as [logical update, cumulative pad evidence, shots since start, clip].
The pad evidence records the first observation of each scripted action.
It does not count releases or individual button repeats. A trigger can
reach the pad while a weapon is unavailable.
A clip count of −1 means unavailable. Shots do not establish hits, damage
or medal credit. Use a scripted on-foot test alongside mounted sequences.

The report includes means as well as percentiles. With a recent baseline,
the comparison prints the mean reported draw count and completed GPU time
alongside CPU p95. Check both when moving work off the game thread. GPU
durations include zero-completion intervals and batches of late completions.
Buffers can overlap, so summing their execution times can double-count
elapsed time. Compare whole-window averages at a fixed submission policy.
Use a presentation trace to measure when the result reaches the screen.

The test requires verified native dispatch, rendering, audio, a capture
after the window, continuous update numbers, the requested display mode,
99–101% clock speed and no DMA underruns in the measured interval.
It inherits the [deck pacing limits](Validation.md#main-deck-replay).
CPU p95 above 25 ms warns about limited headroom. Comparison fails if
p95 rises by both more than 10% and more than 1 ms, shots or clip counts
differ, or the level timer delta changes by more than one unit. New
baselines also require identical `events` so a late shot or a temporary
ammo change cannot hide behind the same final count. Older reports
without this trace still use the original endpoint checks. Review
any difference with a repeat and a process sample. An input script cannot
eliminate all timing variability.

Repeated launches measure reproducibility. For a thermal test, use one
uninterrupted 30-minute play session on the target machine and review the
local reports. Include mission transitions, heavy action, native mouse
input, pause/resume and a disc swap. Short replays do not cover that test.

## Pearl Harbor boat under heavy particle effects

The neutral Disc 1 replay used updates 5970–6450 at 3×, 16:9, 100% field
width and 2× MSAA on the M1 MacBook Air. The old Performance setting
reached 100% game clock but took a third video field on 360 of 480 updates.
This explains why a normal speed reading could coexist with sustained
20 FPS gameplay. The optional Performance mode now allows 350% guest CPU
and 3× graphics command throughput. Original, Enhanced and the Mac's
hardware clocks are unchanged.

| Build and presentation | Game FPS | Display FPS | CPU p95 (ms) | Late updates | Display gap p95 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Previous, direct | 21.80 | 21.78 | 37.92 | 360 | 55.82 |
| Revised, direct | 30.06 | 30.15 | 30.59 | 0 | 37.00 |
| Previous, Smooth Motion | 21.80 | 31.98 | 38.04 | 360 | 100.00 |
| Revised, Smooth Motion | 29.97 | 31.60 | 31.74 | 0 | 66.67 |

Reproduce with `python3 scripts/benchmark_enhancements.py pearl-slot2 --stages 3 5`
after registering a local checkpoint with this window. Both revised runs
had zero audio underruns in the window. Smooth Motion presented 25 extra
views, well below its 60 FPS target. Direct presentation had the most
consistent display intervals here. Metal reported one zero-time callback
in each direct run. Earlier trials had intermittent audio underruns.

The level timer advanced 960 fields instead of 1,320 for 480 updates.
Input, shots and ammo were constant. This replay measures pacing with
no firing input. The two builds use different guest timing, so this comparison
cannot establish identical gameplay or assign the FPS gain to a shader.
Changing timing alone eliminated the late guest updates in a separate
trial, with four audio underruns and 29.62 game FPS.

The native Metal path targets one particle program that accounted for
57,397 of 228,880 submitted indices in a sampled frame. Index counts
measure draw volume. The GPU cost depends on overdraw and other work. With timing and HUD fixed, offscreen
captures of the boat at updates 5960, 6015, 6100, 6310 and 6400 matched
the original shader pixel for pixel in RGB. Keep capture runs separate
from timed trials.

A separate `python3 scripts/performance.py run --performance --all-missions`
pass on the same build covered 13 checkpoints across all nine solo
missions. The 3,720 measured updates averaged 29.97–30.00 FPS per
checkpoint. None missed a guest deadline, spanned 50 ms on the host
or recorded an audio underrun. The two heavy Pearl Harbor windows were
above the 25 ms CPU headroom target at 30.46 and 30.36 ms p95. In the
12 windows shared with the earlier Performance run, the input evidence,
shot and ammo events, frame counts and level timer deltas matched. These
were short neutral and scripted replays. Longer play and mission
transitions still need separate checks.

## Earlier Performance timing at 225% CPU and 2× graphics

In the second Pearl Harbor boat replay (updates 2757–2997), the original
Enhanced setting needed three fields per update at both 3× and 1×. That
produced 19.98 FPS at a real-time game clock. In the timing experiments,
225% CPU alone reached 28.32 updates/s and doubling graphics command
throughput alone stayed at 19.98. Combining them reached 29.97 FPS at
3×, 16:9, 2× MSAA and 100% field width. The level timer advanced 480
ticks across those 240 updates, down from 720 with the slower cadence.

The integrated Performance option passed 12 short replays on the M1
MacBook Air. The test covered the opening deck explosion, combat and gun,
two Pearl Harbor boat scenes and one checkpoint in each remaining solo
mission. All 12 windows measured 29.97 FPS, with no audio underruns or
late guest updates in 3,240 frames. One host interval in Midnight Raid
reached 50 ms. None reached 100 ms.

The 11 other scenes matched their earlier Enhanced runs on inputs, shots,
ammunition, frames and timer deltas. Their CPU p95 increased by 0.2 to
3.8 ms. The new boat scene reached 32.42 ms CPU p95, close to the
33.37 ms budget. Performance stays optional. These checks sample short
parts of each mission. Full mission scripting and long sessions still
need coverage.

## Common routines on Apple silicon

The [dispatch changes](Architecture.md#reducing-transfers-between-cpu-backends)
were measured against the 129-chunk build at `15b2778`. Both runs used
the same 16 GB M1, 3× resolution (1,920 pixels), 16:9, 2× MSAA,
100% field width and 150% guest CPU budget. The paired windows below
contain 3,000 intervals across nine missions. Each column is in milliseconds.

| Checkpoint | Previous CPU p95 | New CPU p95 | Previous wall p99 | New wall p99 |
| --- | ---: | ---: | ---: | ---: |
| Opening explosion | 26.65 | 23.87 | 35.39 | 36.84 |
| Deck combat | 25.01 | 21.78 | 35.02 | 35.95 |
| Beside the mounted gun | 28.21 | 24.70 | 35.35 | 36.35 |
| Pearl Harbor boat | 26.12 | 24.13 | 35.85 | 36.72 |
| Fall of the Philippines | 18.29 | 16.35 | 35.41 | 35.98 |
| Midnight Raid | 19.33 | 17.86 | 35.82 | 36.39 |
| Pistol Pete | 18.45 | 17.28 | 35.65 | 36.10 |
| Singapore Sling | 21.13 | 19.73 | 35.53 | 36.35 |
| Yamashita’s Gold | 18.95 | 17.64 | 34.85 | 35.55 |
| River Kwai | 21.29 | 19.39 | 36.46 | 35.98 |
| Supercarrier | 14.73 | 14.05 | 36.80 | 36.85 |

Across the pooled intervals, mean CPU time fell from 19.94 to 18.05 ms.
CPU p95 fell from 26.97 to 23.83 ms. Wall p99 rose from 35.64 to 36.39 ms
including pacing. The average completed GPU time was 8.85 and 8.88 ms
per interval respectively. CPU time exceeded 16.68 ms on 1,680 intervals,
down from 2,220. These are 30 FPS tests. They measure CPU savings and
provide no evidence of smoother display cadence.

All 11 windows passed the same clock and pacing tests with zero late
updates, gaps of 50 ms or more and audio DMA underruns. Reprocessing the
logs from both builds with the same parser showed identical input
evidence, shots, ammo and level timers at each update. Camera yaw also
matched at the precision logged. This checks the exercised paths only.
It cannot establish equivalent AI decisions or collision outcomes in
every encounter.

### Campaign CPU profiling

Use the [checkpoint library](#build-a-local-library) for two separate
passes. The first ranks code on the combined CPU and graphics thread.
The second measures performance without the macOS sampler attached.
Supply the report from an earlier unprofiled run with the same settings.

```sh
python3 scripts/profile_cpu.py --all-missions
python3 scripts/performance.py run --all-missions --compare .build/perf-EXAMPLE/report.json
```

The profiler waits for the first measured update of each replay, then
asks `sample` for up to six seconds at 1 ms intervals on that process.
It subtracts immediate child counts to avoid counting the same sample
at each level of the stack. The per-scene stacks and `profile.json` stay
in a new private `.build/cpu-*/` directory. A sample is a snapshot,
including periods when a thread sleeps or yields. Unknown addresses
remain unattributed. A translated chunk can contain several functions.

The baseline above with 176 routed chunks produced 49,447 samples. Of
these, 20,256 were in `__semwait_signal`, 1,674 in `swtch_pri` and 6,796
unresolved. The leading named work included the main dispatcher, cache
and interrupt handling, register transfers and graphics writes. The
[host changes](Architecture.md#campaign-cpu-profiles) preserve the guest
clock, graphics settings, simulation order and shared translated module.

A second pass collected 49,545 samples from the same 11 scenes. The
following counts group related symbols so an inlined check or a write
moving to its caller is less likely to look like eliminated work.

| Self samples on the combined thread | Before | After |
| --- | ---: | ---: |
| Main loop and translated dispatcher | 2,774 | 2,675 |
| MMU writes, memory checks and gather writes | 1,336 | 1,104 |
| Translated chunk containing the cache loops | 1,162 | 1,039 |
| Translated chunk containing the interrupt routines | 984 | 682 |
| Register transfers and synchronization | 864 | 728 |
| ARM64 return check and wrapper | 673 | 34 |
| FIFO decoder | 523 | 519 |
| Static code invalidation and address resolution | 403 | 101 |
| Render target copy including the XFB fill | 231 | 6 |

The dispatch loop remains the largest named cost. Within that first
row, `StaticRecompCore::Run` rose from 1,865 to 1,919 while
`chassis_dispatch` fell from 909 to 756. Unresolved samples rose to
7,385. Compiler inlining can move attribution across rows. Use the
unprofiled timings below to estimate the actual saving.

To screen candidates, a private build alternated complementary sets of
six changes on neighboring updates at the gun, on the boat and at Kwai.
Skipping partial FIFO decoding showed no consistent benefit and was
omitted. A separate first trial of the GX buffer change alone beside the
gun recorded two audio underruns, two gaps of at least 50 ms and CPU
p95 of 29.31 ms. A repeat measured 23.77 ms with no underruns or gaps
that long. The cause of the outlier is unknown. The table uses the
complete Release build in separate processes.

Another prototype shortened the loop after each cache operation.
It matched 60,000 randomized CPU and callback comparisons. Alternating
it on and off in adjacent updates gave mean CPU changes of +0.063 ms
beside the gun (175 pairs) and +0.159 ms at Kwai (119 pairs). Median
changes were −0.029 and +0.006 ms respectively. There was no consistent
saving, so both loops stay in the translated module.

The figures below compare one paired window per checkpoint on the same
M1 and settings as above. Each cell gives the previous and new times
in milliseconds. These are 11 short scenes from both discs covering all
nine missions. The explosion and gun use neutral input. The other nine
run the movement, aim and trigger script.

| Checkpoint | Mean CPU | CPU p95 | Wall p99 |
| --- | ---: | ---: | ---: |
| Opening explosion | 23.03 → 21.99 | 23.87 → 23.37 | 36.84 → 37.12 |
| Deck combat | 20.16 → 18.35 | 21.78 → 20.41 | 35.95 → 36.11 |
| Beside the mounted gun | 22.83 → 21.61 | 24.70 → 23.32 | 36.35 → 36.11 |
| Pearl Harbor boat | 21.69 → 19.63 | 24.13 → 21.54 | 36.72 → 36.97 |
| Fall of the Philippines | 15.02 → 13.53 | 16.35 → 14.51 | 35.98 → 35.10 |
| Midnight Raid | 14.67 → 13.66 | 17.86 → 15.96 | 36.39 → 36.99 |
| Pistol Pete | 15.63 → 14.55 | 17.28 → 15.99 | 36.10 → 35.41 |
| Singapore Sling | 18.17 → 16.46 | 19.73 → 18.16 | 36.35 → 36.40 |
| Yamashita’s Gold | 14.05 → 13.40 | 17.64 → 16.25 | 35.55 → 36.13 |
| River Kwai | 16.92 → 15.67 | 19.39 → 18.54 | 35.98 → 36.81 |
| Supercarrier | 13.02 → 12.92 | 14.05 → 13.92 | 36.85 → 36.28 |
| **3,000 intervals pooled** | **18.05 → 16.78** | **23.83 → 22.66** | **36.39 → 36.60** |

Mean CPU time fell 7.0% and CPU p95 fell 4.9%. CPU time exceeded
16.683 ms in 1,384 intervals, down from 1,680. Mean completed GPU time
changed from 8.88 to 8.85 ms. CPU savings leave more headroom for the
original 29.97 FPS target. Wall p99 including pacing rose 0.22 ms before
rounding. Small per-scene changes may be run-to-run variation. These
measurements cannot establish 60 FPS or cover complete playthroughs.

All measured windows passed with zero late updates and zero audio
underruns. The runtime's after-frame counter recorded one gap of at
least 50 ms in Gold, up from zero. A separate Gold repeat had no such
gap, CPU p95 of 14.76 ms and wall p99 of 35.68 ms. The table retains the
first result. The two builds matched on every logged scenario row,
camera yaw at logged precision and draw count per interval. Screenshots
are requested asynchronously after measurement and can show different
updates. These checks do not prove identical pixels or NPC behavior.

A separate fresh-card boot recorded 55 seconds at 29.97 FPS with no
audio underruns or gaps of 50 ms or more during gameplay. The deck
feature replay also passed saves, pause, telemetry, controls, aim,
zoom, HUD, aspect and MSAA checks.

Run `python3 -m unittest discover -s tests -v` after building the host
and local module for full coverage. The portable tests check the
dispatch table, cache-line overlap, interrupt results, GX stores and
XFB bytes. The Mac tests also execute the emitted ARM64 guard across
4,972,592 cases, round-trip 4,096 register sets and compare 24,576
interrupt calls byte for byte with the translated module. Tests that
need local build products can skip when those products are absent.

### CPU and GPU scheduling experiments

Private builds compared the same gun and River Kwai windows with three
changes to scheduling. None of these modes is enabled in the app.

**Separate CPU and graphics threads.** With the same 176-chunk routing
and local links, the combined thread used 25.01 ms at p95 beside the gun
and 19.47 ms at Kwai in the experimental control. With the runtime's
`MAIN_CPU_THREAD` enabled, CPU-thread p95 fell to 20.88 and 14.87 ms.
The graphics thread also used 15.03 and 10.82 ms at p95 respectively.
These threads can overlap. Adding the two percentiles would misstate
elapsed time. The final screenshots matched the control byte for byte.
Reported draws per interval rose from about 1,226 to 2,759 beside the gun
and from 1,186 to 1,298 at Kwai. The [follow-up](#graphics-queue-and-checkpoint-restores)
counts indexed draws at the Metal encoder and checks restore ordering.

In the split build the CPU probe measured thread time at the video field
that first observed each update. The renderer timed frame callbacks
separately. The regular combined-thread monitor reads live guest RAM
and timing state, so the experimental build skipped that monitor on the
graphics thread. Any permanent split needs CPU-owned snapshots and
a frame identifier to join renderer completions to those snapshots.

**Deterministic graphics thread.** A second split trial selected
`MAIN_GPU_DETERMINISM_MODE` set to `fake-completion`. Restoring the
existing deck state triggered a FIFO overflow in `GatherPipeBursted`.
The Kwai trial was stopped after it stayed on the first restored update
without reaching the measurement window. These results rule out using
this mode with the current checkpoint suite. They say nothing about
a new game started and saved entirely in this mode.

**Earlier Metal submission.** In a separate single-thread trial,
`VertexManagerBase::OnDraw` issued one extra flush at draw 512 when
background execution was allowed. Both builds recorded command buffer
GPU start and end timestamps in the completion handler. Neither waited
for completion. The mean time from entering presentation to GPU completion
of its buffer fell from 9.12 to 8.02 ms on the deck and 9.41 to 8.96 ms
at Kwai. Render submissions rose from 350 to 684 and 240 to 480 in those
windows. Counting overlapping GPU timestamp ranges only once gave
8.73 versus 8.47 ms per interval on the deck and 9.03 versus 8.98 ms at
Kwai. These spans are approximate and include gaps within a buffer.

The background window returned zero for the drawable presentation time.
The next useful test is a visible-window comparison measuring the
time between a mouse movement and the first displayed frame showing
its effect. Test on slower and faster panels before adopting an extra
submission or a fixed draw threshold.

The packaged build also saved a fresh profile on a disposable card and
ran 1,648 gameplay intervals in 55 seconds at 29.97 FPS, 29.97 updates/s
and 100.00% clock speed. The window showed zero gaps of 50 ms or more
and zero audio underruns. A separate deck combat feature run passed
quick and numbered restores, focus and virtual controller checks, mouse
aim and zoom, HUD and display changes and Menu/Return pause and resume.

### Graphics queue and checkpoint restores

These were private experiments on the same M1 and settings. The packaged
app keeps game execution and graphics command decoding on one thread.
Metal still executes asynchronously on the GPU.

**Why the split issued more draws.** The emulated CPU publishes graphics
commands in 32-byte chunks. In Dolphin at `1a25df2`, the split path in
`VideoCommon/Fifo.cpp` calls `VertexManagerBase::Flush` when the worker
finishes draining the queue. The next chunk may extend the same batch.
`RunGpuOnCpu` can keep that batch open. A flush with buffered geometry
can turn a brief gap between chunks into an extra draw.

The first probe counted indexed draws in `Metal::StateTracker::DrawIndexed`
and counted the subset issued inside the drain flush. Over 350 intervals
beside the gun, the combined thread averaged 1,225 draws and the split
averaged 2,759. Of those, 1,762 occurred inside the drain flush. Some
would have happened at the next state change anyway. Suppressing the
eligible drain flushes entirely brought the mean back to 1,225. This
diagnostic can leave work pending and is unsuitable for play.

For a bounded alternative, the worker polled for up to 1 µs per eligible
drain with pending vertices. It kept the batch only if more commands
arrived. The test excluded interrupts, disabled reads, breakpoints and
GPU throttling. Explicit event and state-change flushes stayed in place.
The deck mean fell to 1,250 draws, but the worker retried about 7,900
times per interval. A 4 µs limit yielded 1,244 draws. All five runs still
submitted one timed Metal command buffer per interval.

**Restore ordering.** The split path can resume the video worker too soon.
`State::LoadAsWithoutRetainingUndo` uses `Core::RunOnCPUThread`. From
a host job, this queues the load and unlocks the adjacent systems. The
load restores video state before the hardware step copies guest RAM.
One River Kwai launch trapped in `OpcodeDecoder::RunFifo` with unknown
opcodes while the CPU stack was in `MemoryManager::DoState`. Two other
trials stopped progressing at update 143, before the measured window.
One ended early. The trap is direct evidence of overlapping operations.
The stalls alone do not establish the same cause.

In the next private build the host replay job held a `Core::CPUThreadGuard`
across the whole load. This makes the call synchronous while command
decoding is paused. The video worker can still service the blocking
video-state request. This approach requires taking the guard on the host
before calling the load function. Constructing it inside the CPU job is
a no-op.

**Controlled comparison.** Each cell below shows the combined thread,
the split with normal flushing and the split with 1 µs batching, in
that order. Each configuration ran once per scene with the second set
of probes. Both split modes used the guarded restore. Draws include the
host UI. Total CPU work sums mean thread times across game and graphics
threads. Their work can overlap. GPU spans use Metal completion
timestamps, counting overlapping time once. Times are in ms.

| Scene | Mean indexed draws | Mean CPU work | Game thread p95 | Mean GPU span |
| --- | ---: | ---: | ---: | ---: |
| Deck, neutral | 1,225 / 2,747 / 1,253 | 22.51 / 31.57 / 31.71 | 24.34 / 20.68 / 21.09 | 8.60 / 8.68 / 8.51 |
| Boat, action | 1,109 / 2,105 / 1,133 | 21.05 / 31.15 / 30.94 | 23.10 / 21.00 / 20.88 | 9.19 / 9.19 / 9.19 |
| Kwai, action | 1,184 / 1,296 / 1,188 | 16.65 / 20.23 / 20.32 | 19.19 / 14.45 / 14.66 | 8.89 / 8.86 / 8.86 |

**Checks.** Including the sleep trials and a repeat of the normal split
at Kwai, the second build completed 15 launches and 4,700 measured
intervals. All 12 guarded restores completed, including four at Kwai.
The worker probe saw no command decoding during those loads. Each
window had one frame callback per logical update, zero late updates,
zero gaps of 50 ms or more and zero audio underruns. Boot and restore
are outside these windows.

Input evidence, ammo, shots, level timer and logged yaw matched the
packaged run at every sampled update. The boat trigger pulse still
credited zero shots. Vertex counts and index totals excluding
`OnScreenUI` matched the instrumented combined run. At deck update
9660 the overlay alone accounted for a difference of 732 indices.
Those checks cannot verify pixel identity, input latency or long-term
stability. The final screenshot is requested asynchronously after
the window and can land on different frames.

**What waiting costs.** Letting the worker sleep immediately after
draining the queue cut its deck CPU p95 from 14.85 to 9.98 ms. However,
CPU notifications to a sleeping worker went from 19 to 993 per interval.
Mean wall time signaling those events rose from 0.05 to 2.99 ms. Game
thread CPU p95 rose from 20.68 to 23.09 ms. Time inside
`FifoManager::FlushGpu` averaged about 1.27 ms in both cases. This
measures the CPU waiting for the decoder and excludes other waits,
including GPU completion.

Combining 1 µs batching with a 2 µs idle delay reduced notifications to
506 per interval on the deck. The two threads still used 29.45 ms of
CPU work on average compared with 22.51 ms in the combined build.
The split game thread alone exceeded 16.68 ms in 318 of 350 intervals
with that policy. With batching alone, 309 deck intervals and 235 boat
intervals exceeded the same budget.

Keep the combined thread as the default. For a 60 Hz display prototype,
keep game logic at 29.97 Hz and measure the cost of presenting an
intermediate view from two completed snapshots. Test camera motion,
occlusion and HUD stability in a visible window. If a separate decoder
is revisited, test repeated quick and numbered saves and restores,
paused loads, focus changes and shutdown with work outstanding before
considering it for play.

## Earlier campaign measurements

On a 16 GB Apple M1, one run of the 11 checkpoints below covered 3,000
frame intervals with clock speeds between 99.97% and 100.02%. Every
measured window had zero missed guest updates, zero gaps of 50 ms or
longer and zero DMA underruns. Boot, state restore and the final screenshot
are outside the measurement. The CPU metric is thread time and the wall
metric includes pacing. Both are in milliseconds.

| Scene | Logical updates | Pad | FPS | p95 CPU | p99 wall | Shots credited |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| Day of Infamy, explosion | 1710–1920 | Neutral | 29.97 | 26.55 | 35.67 | 0 |
| Day of Infamy, on foot | 2140–2490 | Action | 29.97 | 25.18 | 34.68 | 5 |
| Day of Infamy, beside the gun | 9640–9990 | Neutral | 29.97 | 28.11 | 35.10 | 0 |
| Pearl Harbor, boat | 645–995 | Action | 29.97 | 25.40 | 36.04 | 0 |
| Fall of the Philippines | 205–445 | Action | 29.97 | 18.48 | 35.62 | 7 |
| Midnight Raid on Guadalcanal | 275–575 | Action | 29.97 | 19.43 | 35.55 | 1 |
| Pistol Pete Showdown | 205–445 | Action | 29.97 | 18.12 | 36.88 | 3 |
| Singapore Sling | 205–445 | Action | 29.97 | 21.54 | 35.02 | 1 |
| In Search of Yamashita’s Gold | 205–445 | Action | 29.97 | 18.85 | 35.04 | 1 |
| A Bridge on the River Kwai | 205–445 | Action | 29.96 | 21.13 | 36.50 | 1 |
| Supercarrier Sabotage | 180–420 | Action | 29.97 | 14.83 | 34.74 | 7 |

The three deck checkpoints and the boat came from local play. For missions
3–9 a disposable card loaded the converted US profile listed on
[GC Saves](https://gc-saves.com/container/277). Mission select and the
in-game disc prompt led to new local gameplay states. The profile unlocks
bonuses, so use a fresh card to test progression and scoring. These
measurements say nothing about earning unlocks. No profile, state or
disc content is part of the repository.

All nine action replays registered forward, aim and trigger input in
the processed pad. The boat recorded no new shots during its trigger
pulse. The on-foot deck clip dropped from 20 to 15, and the carrier
clip from 20 to 13. The explosion camera recorded no increase in the
level timer. The level timer can pause independently of the game clock.
The late deck starts beside the mounted weapon. A sustained live
turret fight and long thermal runs are still separate tests.

The fresh-card boot also ran 54 seconds of active gameplay at 29.96 FPS,
29.98 updates per second and 100.00% speed. There were no 50 ms intervals
or audio underruns in that gameplay window. The feature exercise used
the deck combat state for the quick and numbered slots, controller,
mouse, HUD, display toggles and Start/Return pause and resume.

### Dispatch and guest timing controls

For a second comparison, a local reference build used the previous 98
ARM64 chunks and original return check with the new probes. The updated
build used 129 chunks and the verified RAM shortcut. With identical states,
inputs and 150% CPU budget, game-thread p95 changed from 27.23 to 25.87 ms
on the boat and from 31.18 to 28.85 ms beside the gun. Both averaged
29.97 FPS, with matching ammo, shot counts and level timer deltas.

The updated late-deck comparison **failed the audio check**. At update
9780 the automatic report recorded 84.60 ms of wall time, 27.66 ms of
thread CPU time, 33.37 ms of guest time, 0.027 ms acquiring a drawable,
no timed Metal wait or foreground shader build, and one DMA underrun.
The same update took 33.00 ms during the campaign run. The trace leaves
the cause of the off-CPU delay unresolved. Keep the audio failure visible
even when the average frame rate passes. An isolated repeat passed at
29.97 FPS with a 28.10 ms CPU p95, unchanged game counters and zero
underruns.

The feature exercise exposed a separate issue. The first monitor counted
time inside the Mac options overlay as a gameplay stall. After resetting
timing on host resume, the repeat excluded both long pauses. Switching
from 2× to 4× MSAA while also changing aspect still coincided with a
266 ms interval, 244 completed builds and one underrun. The feature
check verifies the settings took effect. It does not promise seamless
pipeline changes. This transition is outside the fixed 2× MSAA tests.

Changing only the guest CPU budget to 100% caused 37 late updates in
the 350-update boat window. The control averaged 28.47 FPS at 100%
clock speed and the level timer advanced 737 units. The 150% run took
700 units over the same updates. The difference matched the 37 extra
video fields. On the carrier both budgets advanced the timer by 480 units,
credited seven shots and left 13 rounds. This checks two sequences.
It cannot establish gameplay equivalence across the campaign.
