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
Grouped strips keep the existing distance, rotation and camera checks.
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
