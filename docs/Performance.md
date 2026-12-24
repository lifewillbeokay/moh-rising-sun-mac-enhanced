# Performance in Rising Sun Enhanced

Run the [fresh-card boot test](Validation.md#reproduce-a-boot) for startup,
loading, menus and controller integration. Use the campaign suite below for
repeatable gameplay. The target is 29.97 rendered frames and logical updates
per second at real-time game speed. A host can deliver the correct clock
while the guest misses every third video field. Track both.

## When play slows down

Open the newest CSV under
`~/Library/Application Support/Rising Sun Enhanced/Performance/`.
Read the last few rows alongside the preceding frames. The final row is
the trigger. A normal frame is about 33,367 microseconds. The CPU column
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
python3 scripts/performance.py run --repeat 3
```

Both binaries need the same replay probes. The fixed configuration is
3× (1,920 pixels wide), 16:9, 100% field width, 2× MSAA and a 150% guest
CPU budget. `--original-budget` measures a 100% control with the same
checks, so a slow control exits nonzero. It is a separate experiment.
The comparison command requires identical manifests, including the
checkpoint digest, window, input script, settings and repetition number.

By default the pad is neutral. `--action` pushes forward on relative
updates 10–49, aims right on 55–76 and holds the right trigger on 85–109.
The test reads the game's processed pad for all three actions. The report
also records the live shots-fired delta, clip counts and level timer from
the game. A trigger can reach the pad while a weapon is unavailable.
A clip count of −1 means unavailable. Shots do not establish hits, damage
or medal credit. Use a scripted on-foot test alongside mounted sequences.

The test requires verified native dispatch, rendering, audio, a capture
after the window, continuous update numbers, the requested display mode,
99–101% clock speed and no DMA underruns in the measured interval.
It inherits the [deck pacing limits](Validation.md#main-deck-replay).
CPU p95 above 25 ms warns about limited headroom. Comparison fails if
p95 rises by both more than 10% and more than 1 ms, shots or clip counts
differ, or the level timer delta changes by more than one unit. Review
any difference with a repeat and a process sample. An input script cannot
eliminate all timing variability.

Repeated launches measure reproducibility. For a thermal test, use one
uninterrupted 30-minute play session on the target machine and review the
local reports. Include mission transitions, heavy action, native mouse
input, pause/resume and a disc swap. Short replays do not cover that test.

## Local campaign measurements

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
