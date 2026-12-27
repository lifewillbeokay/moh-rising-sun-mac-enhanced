# Animated object identity in Adaptive

The original skin matrix pointer identified shared scratch storage.
In the early Pearl Harbor replay the same palette covered several
characters. A single jump or strip change caused the renderer to hold
all of them. With fewer than one in three matching transforms, Adaptive
then withheld the whole intermediate frame. The two common values of
the incoming model transform also recurred across unrelated draws.

## Recovering the owner

In the US GR8E69 revision 0 executable, DrawMesh loads the scene node
into r31 at `0x800a3ce4`. It calls MeshCharacter::Draw at `0x800a3d60`.
The callee saves r30 and r31 at offsets 8 and 12 of its 16-byte frame.
It calls Model::Draw at `0x80081cd4`. Model::Draw creates a 128-byte
frame at `0x801da0ac` and has two primitive loops.

[actorOwner](../runtime/EaglSkin.hpp) verifies the stack bounds, both
backlinks, the three saved return addresses and the saved node address.
The addresses are identity tokens only. If validation fails, the
original pose still renders and the actor takes no part in matching.
Grouped strips share the distance, rotation and camera checks.
A failed joint still rejects every strip of that actor. Other characters
can continue to move independently. Game timing, the GPU budget,
real poses and the original executable are unchanged.

## Keeping equipment attached

Rigid weapons and headgear arrive through a different draw queue. In
the Singapore checkpoint, the actor-only prototype moved the soldier
while a rifle and headgear stayed at the destination pose. Matching by
the queued transform alone did not keep the pieces together.

[modelIdentity](../runtime/EaglDraw.hpp) checks the 128-byte model and
48-byte static mesh frames, including return addresses `0x8019f650`
and `0x8012ee84`. The executor at `0x8012ee70` passes the transform
at the start of the queue entry and the arguments at offset 76. For
`CStaticMesh::DrawMesh` (`0x8019f52c`), the third argument is the
lighting node. Shells can also carry this pointer. The renderer requires
a live matching attachment on that soldier, directly or via a weapon
object, before grouping its model matrix with the skin matrices. Other
rigid objects keep the original transform identity.

In a separate muted readback run, the Singapore real images bracketing
the intermediate pose showed the same soldier, with the rifle resting
on the hand and headgear on the head. The corrected intermediate image
kept both attached during the turn. This check used a close crop of
the near guard at the dock (capture labels 262 and 263). The Pearl
Harbor check covered the mounted guns and smoke at labels 899 and 900.
Readbacks pause the GPU queue and were disabled for timing.

## Fast turns in small skin regions

A joint's transform can change sharply while the skin close to its
pivot barely moves. In a Guadalcanal replay, this made Gunny jump to
his destination pose for one intermediate view while his surroundings
kept moving. All 287 skin slots and both pieces of equipment matched.

The [Metal upload](../apple/EaglScene.mm) now caches a local box and
vertex count per occupied skin slot, plus a signature of the decoded
positions and palette indices. Reusing an address for different skin
geometry breaks the match. The cache uses the same allocation as the
mesh buffers. The renderer never scans vertices again on a cache hit.

[ObjectHistory](../runtime/EaglObjects.hpp) keeps its ordinary fast
path. Only a complete pair with both camera observations can retry a
failed skin turn. The retry requires all of the following.

- Squared basis change above 1 and at most 1.75 on the affected slots.
  Their combined share must be at most 1/32 of the skin vertex records.
  Repeated palette entries count by the geometry each actually drives.
- Positive orientation throughout the linear blend. The four cubic
  determinant coefficients in Bernstein form must all lie between
  0.125 and 1.125. This includes both endpoints and guards all phases
  without assuming that weighted skin transforms are pure rotations.
- At most 0.5 units of travel for the body and every affected box corner
  in a common camera space. Body travel uses the vertex-weighted mean
  motion of the other box centers. Relative to this motion each corner
  can move up to 0.15 units at rest, increasing with movement up to
  0.32 units. Neither distance to the camera nor render scale changes
  these limits.

An unpaired strip, changed lens or owner, camera cut, load, teleport
or failed equipment check still holds the entire group. Vehicles,
equipment and ordinary rigid objects never get the wider turn limit.

### Muted quick-save check

US Disc 1, Midnight Raid on Guadalcanal, Direct, Adaptive, 16:9, 4×
and 2× MSAA. Restore a private checkpoint at update 15454. Hold the
left stick at (0, −1) for relative updates 3–69, then release. Repeat
with neutral controls. Compare movement in world units after removing
camera motion. Each row below uses 5,040 skin vertex records including
strip duplicates.

| Update | Records over turn limit | Largest squared turn | Actual step on affected vertices | Box bound | Bound relative to body |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15463 | 37 | 1.675 | 0.120 | 0.134 | 0.101 |
| 15509 | 52 | 1.060 | 0.399 | 0.446 | 0.290 |

An offline comparison moved the whole previous pose by half the
estimated body displacement. At 15509 that left up to 0.330 units
of movement for the second half of the interval. Blending the matched
poses split the maximum step evenly at 0.200 units per half. The
renderer keeps the current pose whenever the blend fails validation.

The instrumented offscreen replay accepted all 289 samples together
at 15463, 15509, 15694 and 15839 on the movement route and at 15519,
15664 and 15749 on the neutral route. The renderer generated an extra
view at each event.

In an initial comparison, adaptive supersampling changed the raster
size under load. To isolate pose changes, a diagnostic build held the
raster at 4× for both routes. All 776 original frame checksums agreed
across the baseline, the candidate and Adaptive Off. Of 764 intermediate
images, only the four movement and three neutral events above changed.
At presentation 15511 (pose 15509), all 12,964 changed pixels fell
within Gunny’s region. The surrounding original frames were identical.

A separate on-screen movement replay with readback disabled recorded
display timestamps for all four corrected views. Across 381 timed scene
command buffers per build, GPU p95 was 15.19 ms before and 15.24 ms
after. The observed display rates were 60.00 and 59.92 FPS respectively.
Neither build reduced the raster size during this sample.

### Campaign check for bounded turns

The comparison against `86eed08` used the nine muted action checkpoints
with Direct, Adaptive, 4× selected, 2× MSAA, 16:9 and Performance timing.
Each checkpoint ran once per build, baseline first, without pixel capture.
Controls and gameplay traces agreed on all nine pairs.

| Across 2,440 updates per build | Before | With bounded turns |
| --- | ---: | ---: |
| Updates with at least one extra view | 2,435 | 2,438 |
| Moving actor groups, summed over updates | 5,267 | 5,270 |
| Held groups, including rigid objects | 866 | 863 |
| CPU p95 | 22.07 ms | 21.14 ms |
| Game intervals of 50 ms or longer | 1 | 0 |
| Audio underruns | 1 | 0 |
| Observed display rate | 59.91 FPS | 59.95 FPS |

One baseline boat presentation lacked a timestamp. The candidate had
complete display timestamps. Adaptive used 3× for 885 baseline and 645
candidate updates and 4× for the rest. The difference was the Kwai
checkpoint. This single pass tests continuity and gameplay parity.
It cannot establish a throughput gain or cover every encounter.

## Reproducing the comparison

Build two copies of Enhanced. For the baseline at `3ae3258`, apply just
the test mute change to `runtime/Classic.cpp` before building. Register
the local [campaign checkpoints](Performance.md#build-a-local-library).
Use the [runner](../scripts/benchmark_continuity.py) with a visible display.

```sh
python3 scripts/benchmark_continuity.py --before "$BEFORE" --after "$AFTER" \
  --output .build/continuity/campaign --stress idle-slot3-fire pearl-slot2
python3 scripts/benchmark_continuity.py --report-only --output .build/continuity/campaign
```

The binary paths refer to each app’s `Contents/MacOS/RisingSun`. The
runner checks mute in both logs, hashes both executables and the private
states, uses temporary cards, and compares the input and gameplay trace
throughout each interval. Use `--repeat 2` to add a second pass in reverse
order. Use `--offscreen` for coverage checks without display timing.
Use `--scale 4` to compare both builds with 4× selected. The default
is 3×. The checkpoint manifests stay unchanged. For builds that log
the active raster, each run's `renderer.raster_widths` counts updates
by actual width. Older builds omit this field.

### Check for sustained drops

For a moving scene on a 60 Hz display, check a saved run against a
minimum of 59.4 displayed FPS in the candidate's slowest second.

```sh
python3 scripts/benchmark_continuity.py --report-only --output .build/continuity/campaign --min-rolling-fps 59.4
```

The runner checks every displayed frame with at least a second of history
in that replay. It counts intervals back to the last frame at or before
the one-second boundary and divides by the actual elapsed time.
`worst_second` includes the first and last game updates so a dip can be
located in the log. Check `gap_max_ms` and `gaps_over_25ms` for short stalls.

The optional limit requires a full second of complete, distinct display
timestamps. Missing or zero timestamps, including those from a locked
screen, make the run inconclusive. The report still shows what it observed.
`longest_without_shown_extra` counts consecutive game updates with no
confirmed intermediate frame. Compare with `longest_without_extra`, which
checks composition and works offscreen with `--max-without-extra`.

### Sustained fire sprint at 4×

On a 60 Hz M1 MacBook Air, the muted action replays covered 2,440 updates
per build in nine missions, baseline first in each pair. The selected
settings were Direct, Adaptive, Performance timing, 4×, 2× MSAA, 16:9
and 100% field width. The game occupied 1440 × 810 pixels. All nine
control and gameplay traces matched. These checkpoints were mostly
smooth already. See [adaptive supersampling](NativeRendering.md#adaptive-supersampling)
for the separate stress case.

| Measure | Before | With adaptive supersampling |
| --- | ---: | ---: |
| Display FPS | 59.94 | 59.95 |
| Slowest second, FPS | 58.03 | 58.03 |
| Display gaps over 25 ms | 4 | 3 |
| Missing timestamps | 1 | 0 |
| CPU p95, ms | 20.95 | 21.15 |
| Queued to displayed p95, ms | 69.30 | 79.23 |
| Audio underruns | 0 | 0 |

The baseline boat replay lost one display timestamp. Treat its rate as
an estimate. Time from enqueue to display increased in this pass. This
interval excludes earlier input and game processing. Further repeated,
reversed-order runs would help separate queue phase from a latency change.
The new build used 1920 pixels for 295 deck updates and all 350 boat
updates. The remaining 1,795 updates used 2560 pixels.

Six of nine candidate windows passed the 59.4 FPS rolling threshold.
The boat composed no extra view at updates 858–859 in both builds and
had a 50 ms gap. Fall had one 33 ms gap between two images from update
363. Pistol had one 33 ms gap in both builds as update 242 took about
43 ms. Neither Fall nor Pistol omitted an intermediate image.

## Muted campaign comparison

One action replay per mission on both US discs, in baseline then candidate
order, covered 2,440 game updates per build. The M1 ran macOS 26.7.3 at
60 Hz with Direct, Adaptive, 1920 px, 2× MSAA, 16:9, 100° field of view
and the 350% CPU setting. Controls and gameplay traces matched for all
nine pairs. This samples the campaign at checkpoints. It does not cover
every encounter.

| Measure | Baseline | Verified owners and attachments |
| --- | ---: | ---: |
| Updates with an extra pose | 2,288 (93.8%) | 2,432 (99.7%) |
| Moving actor groups summed across updates | 2,260 | 5,267 |
| Pearl Harbor boat updates with an extra pose | 229 / 350 | 348 / 350 |
| Singapore updates with an extra pose | 219 / 240 | 240 / 240 |
| CPU time, 95th percentile | 22.86 ms | 21.78 ms |
| Game update intervals ≥50 ms | 11 | 6 |
| Audio underruns | 7 | 1 |

The actor count is a diagnostic. Separating unrelated soldiers can
increase it by itself. Extra poses and the visual checks above are the
evidence for continuity. The game still targets 30 updates per second.

Display callbacks were missing for 235 presentations on the new build
in Midnight Raid and 282 on the baseline in Pistol Pete. Excluding
both scenes from both sides **only for display timing** leaves 1,900
updates and one missing timestamp each. Across these seven checkpoints
observed display rate rose from 57.62 to 59.80 FPS and gaps over 25 ms
fell from 149 to 11. Boat improved from 49.60 to 59.66 FPS. Carrier fell
from 59.88 to 59.38 FPS. The reverse-order checks for Midnight Raid,
Pistol Pete and Carrier gave 59.70 to 60.00, 59.63 to 58.26 and 59.63
to 58.63 FPS respectively. A higher average does not guarantee a faster
result in each scene.

### Longer stress checks

The two 480-update stress inputs were evaluated separately. In an
additional pass in each order, controls and game traces matched. The
host had substantial background activity. The same baseline executable
varied from 29.95 to 59.44 displayed FPS under sustained fire.

| Scene and order | Display FPS baseline → change | CPU p95 in ms baseline → change |
| --- | ---: | ---: |
| Slot 3 sustained, B first | 29.95 → 31.87 | 48.22 → 48.76 |
| Slot 3 sustained, A first | 59.44 → 57.07 | 18.63 → 24.48 |
| Slot 2 neutral, B first | 52.36 → 36.80 | 40.26 → 46.43 |
| Slot 2 neutral, A first | 58.28 → 59.88 | 39.70 → 32.19 |

The initial sustained run also fell from 59.25 to 55.19 FPS. Two other
loaded comparisons gave 31.92 to 30.38 and 49.10 to 32.57. The runner
rejected incomplete boat intervals. The longer watchdog allows slow runs
to finish without shortening the required sample. The stress runs
do not establish a throughput gain. The reason to use the new identity
is the improved campaign continuity and attachment behavior.
