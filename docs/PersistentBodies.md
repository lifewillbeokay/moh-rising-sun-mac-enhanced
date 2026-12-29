# Persistent bodies in Enhanced

Enhanced can keep a **visual copy** of a fallen enemy in Direct while the
supporting compartment remains loaded. In **F1 → Display**, choose
**Renderer → Direct** and turn on **Persistent bodies** under **Quality**.
Quit and reopen Enhanced to apply the saved choice. The default is Off.
For testing, `RISING_SUN_PERSISTENT_BODIES=1` or `0` overrides that choice
for one launch. This setting has no effect in Classic.
You can walk or shoot through a copy. There is no weapon, loot, shadow,
AI, collision object or extra script identity attached to it.

The observer supports US GR8E69 revision 0. It reads the final pose without
writing game memory or delaying removal. The game still handles health,
events, loot, despawning and reuse of soldier slots. Visual copies take
no [active soldier slots](Behavior.md#soldier-capacity). The renderer
keeps them out of memory cards and save states.

## Why keeping the soldier alive is risky

| Guest path | Consequence |
| --- | --- |
| [Script status write][death] `0x800fd43c` | [Status][status] variable 11 at AI `+0x618` entering 15 invokes [OnDeath][notify]. Writes of 15 can change collision IDs 13 or 2 to 25. Other soldiers [clear threats][threat] and can send event 458. [Corpse searches][search] accept any nonzero value of variable 11. Neither search results nor health alone identify this transition. |
| [Script fade][fade] → [soldier fade][soldier] `0x800c0d38` | The script supplies duration. The soldier stops moving immediately. For positive durations [fading][manager] starts after half the interval and [weapon removal][weapon] can occur after three quarters. Fade update alone never destroys the object. |
| [Script destruction][destroy] → [delayed path][delay] `0x8012b3e8` | One path marks the node with count 2, invalidates the script queue identity and may fire event 380. [Marking][mark] requests scene removal, which can be [deferred][remove]. The [destructor queue][queue] counts executions independently of rendered frames. |
| [Soldier destruction][release] `0x8012af28` | The wrapper decrements the active count, unlinks the soldier, requests removal, releases its pool slot and destroys the script. [Spawn capacity][capacity] matters. [Pressure relief][pressure] can send event 42 without testing death. |

## From a live actor to a copy

1. [Track an allocation](../runtime/BodyTracking.hpp) by world, pool slot,
   allocation serial and matching actor, scene and script pointers. Only
   ordinary enemy soldiers qualify. Require dead status, zero or negative
   health, stable position and ground contact. An already dead soldier at
   state load can qualify if still present. Ignore live despawns, revived
   actors, teleports, attached actors and unsupported poses.
2. [Identify each draw](AnimatedContinuity.md) and capture only the opaque
   skinned world passes of a supported actor. The [shared matrix
   storage][scratch] is temporary. The [scene encoder](../apple/EaglScene.mm)
   stores immutable Metal geometry and textures plus copies of the final
   uniforms. It checks consecutive strip sets and [compares each joint
   in world space](../runtime/FrozenPose.hpp). Missing or changing
   geometry fails the stability check. A death entirely off camera leaves
   no copy.
3. Require a request for removal by the destruction path, followed by
   confirmed [scene unlink][unlink] after the successful membership test.
   The [ARM64 observer](../apple/Eagl.cmake) observes removal at
   `0x80146e9c` and both cleared links at `0x801473d8`. Losing sight
   of the soldier never qualifies as a removal.
4. After unlink, combine adjacent strips with identical shader, lighting,
   texture, sampler, depth and culling state. Transform their positions
   and normals into one mesh relative to the soldier's origin. Preserve
   triangle order and leave the original strips intact if allocation or
   validation fails. No compaction runs on live actors.
5. Apply the current camera and projection to visible copies, before
   transparent effects and the weapon viewport. Use the prior camera for
   the extra Adaptive poses. In-flight command buffers keep their own
   resources alive.

## Which bodies stay

The [renderer](../apple/EaglScene.mm) keeps **32 confirmed copies** across
all loaded compartments. Up to eight captures can be in progress separately.
Each may hold two poses during the stability check. Each pose is limited
to 96 strips and 4 MiB of mesh and texture allocations. Failed captures
never displace confirmed copies.

At capacity the [selection code](../runtime/FrozenPose.hpp) waits for a
valid world camera. It protects every copy whose bounds intersect the
view, including copies outside the draw limit. Among off-screen copies
within three world units of the farthest distance, it replaces the oldest.
The incoming copy counts in that distance comparison if it is off screen.
If no stored copy qualifies, Enhanced discards the incoming copy. Either
way the discarded pose releases its tracking slot.

Each frame, Enhanced draws at most **16** copies whose bounds intersect
the view. It selects the nearest soldier origins in 3D, breaking ties by
admission order, and keeps the original submission order. Changing the
camera can bring previously skipped copies back. Walls can still hide
submitted copies. This test uses the camera without a GPU depth readback.

## What counts as leaving an area

Use one **loaded compartment generation**. [WorldSlot](../runtime/WorldLayout.hpp)
points to the world. [GetCompartment][lookup] (`0x800c4eb8`) walks its loaded
list at `+0x50`, separate from the collision subvolume list at `+0xe4`.
[Four slots][slots] are recycled. Assign a new generation on [insertion][insert]
after `InitCDB`, even for the same address and index (`+0xa0`).

[Event 51][pending] and `releasePending` (`+0xb8`) indicate intent.
Retire copies when [eviction][evict] clears `drawEnabled` (`+0xb4`,
`0x800c5700`) and detaches collision, before the slot returns to the pool.
[Visibility][visibility] can change every frame. Observe insertion, cancellation
and removal directly since polling can miss a reload. Flush on [ReleaseAll][all],
world change, restart, state load, rewind, renderer teardown or lost tracking.
Taking a checkpoint or pausing with Start can release the Direct scene.
Keep the visual cache across that release when the surface, mission,
level and restore generation still match. Continue watching the area
while paused. Keep copies out of saves.

[The soldier overlap query][overlap] cannot pick the supporting floor.
The tracker checks each loaded compartment's [primary mesh][volume] with
a bounded, read-only contact test using the original foot radius and
recorded ground material. Only an unambiguous match qualifies. An actor
on a seam can be omitted. There is no universal water classification.

## Reproducing the comparison

Use a [registered local campaign library](Performance.md#build-a-local-library)
and a single Enhanced executable with the observer available. This runner
mutes both sides, requests the observer on B only, and checks for its
presence in the log. The report separates death, capture, unlink and
visible-copy counters. In the log, `cached` includes captures in progress,
`frozen` counts retained copies and `visible` counts submissions on the
previous frame. These are samples every 30 updates. A positive
visibility count indicates a submission inside the camera frustum,
which can still be occluded. Zero samples do not rule out a shorter
appearance.

```sh
python3 scripts/benchmark_continuity.py --before "$APP" --after "$APP" \
  --bodies --output .build/body-campaign
```

### Field check on Disc 1

A private Fall of the Philippines replay started at update 505. Tilt the
right stick to −0.75 on Y at updates 510–515, hold the trigger at 535–563
and release it. Move forward with Y at 0.85 at 866–886 and look down
with right Y at −0.70 at 898–908. Leave the remaining inputs neutral.
The death, removal request and scene unlink left a frozen pose of 37
strips. Compaction reduced it to 14 draws. In both the real and Adaptive
captures at 939, six pixels changed by one color level compared with the
uncompacted copy. The first prototype drew before the sky pass cleared depth.
The corrected version waits for world geometry or a skinned draw.

In separate image checks at 900 without the walk, the raised porch hid
all but 18 changed pixels. After the walk, the image at 939 showed the
soldier beyond the edge of the porch. The enabled and disabled images
differed in 8,988 pixels, all in the soldier's region. A synthetic Metal
test covers camera movement, texture replacement, resume and eviction.

Before compaction, a private input driver repeated the walk with the
same binary and no readback in off, on, on, off order. The input and gameplay traces matched
from 534 to 1200. In the 290 intervals from 910 to 1200 per run, both
configurations maintained 29.97 game FPS, produced 580 / 580 intermediate
poses across their two runs and recorded zero underruns. Display timing
was complete. The M1 at 1920 px and 2× MSAA with Adaptive showed 59.95
FPS off and 60.00 on. CPU p95 was 17.68 ms off and 17.54 ms on. Mean
CPU time was 16.03 ms off and 16.26 ms on. These observations cover one
body.

### 32 stored, 16 drawn

The Metal test in [eagl_objects.hpp](../tests/eagl_objects.hpp) reuses
one synthetic soldier slot with new serials to fill two groups of 16. It
pans between them, rejects 33 consecutive handoffs while both groups are
in view, rejects a capture with only one pose, admits a replacement when
only one group is in view, then unloads the area. Each copy has two
draws. The test checks the draw count throughout and the empty image
after unloading.

In the muted Disc 1 walk above, both views at update 939 matched the
previous eight-copy build pixel for pixel with one fallen soldier. For
load testing, a private build placed copies of that pose on a grid
**before** selection. These share meshes, textures and a tracker key.
This measures selection and submission cost. It cannot predict memory
use for 32 different outfits or performance during simultaneous deaths.

On an M1 at 1920 px with 2× MSAA and Adaptive, the final build repeated
the same walk in the order below. Each run measured 290 intervals
between updates 910 and 1200. The input and gameplay traces matched from
534 through 1200. All runs held 29.97 game FPS with zero audio underruns
in the measured window.

| Stored / submitted | Mean CPU ms | CPU p95 ms | Extra poses | Display FPS |
| --- | ---: | ---: | ---: | ---: |
| 8 / 8 | 15.44 | 16.16 | 290 | 60.00 |
| 32 / 16 | 15.58 | 16.46 | 290 | 60.00 |
| Off | 15.07 | 15.77 | 290 | 60.00 |
| 32 / 16 | 15.14 | 15.76 | 290 | 60.00 |

All four runs had complete display timestamps and no gaps over 25 ms. An
earlier version of the selection code recorded one such gap in each of
two full-cache runs at about 59.9 displayed FPS. The short trials show
timing variation and do not guarantee the same result in other scenes.

### Earlier draw tests

For a synthetic draw stress test, a private build replayed the same
settled pose at several positions in a grid. This exercises submission
and shading. The copies share textures and the test does not simulate
simultaneous deaths, independent outfits or 16 soldiers in an actual
encounter. All runs used the same walk and measurement window as above,
matched the gameplay trace and held 29.97 game FPS with no underruns.

| After compaction, in run order | Mean CPU ms | CPU p95 ms | Extra poses | Display FPS |
| --- | ---: | ---: | ---: | ---: |
| Off | 15.78 | 16.93 | 290 | 60.00 |
| 16 copies | 16.28 | 17.55 | 289 | 59.79 |
| One copy | 15.63 | 16.47 | 290 | 60.00 |
| Off | 15.58 | 16.68 | 290 | 60.00 |
| 16 copies | 15.53 | 16.23 | 290 | 60.00 |
| Eight copies | 15.41 | 15.99 | 290 | 60.00 |
| Off | 15.46 | 16.40 | 290 | 59.90 |
| Eight copies | 15.43 | 16.27 | 290 | 60.00 |

The earlier uncombined 16-copy pass took 16.91 ms mean CPU with a
20.19 ms p95 versus 15.69 and 16.64 ms disabled. One compacted 16-copy
pass still missed a pose. Eight copies preserved every intermediate pose
in both trials. These results informed the original eight-copy limit.

### Campaign cost

A second comparison ran each of the nine campaign action checkpoints on
both US discs, disabled then enabled. This used the integrated Enhanced
build before the additional pause, same-tick replay and rejected-pose
guards. The runner confirmed mute and matched all 2,440 updates of input
and gameplay per configuration. No checkpoint sampled a frozen copy.
This comparison measures observation overhead.

| Measure | Off | On |
| --- | ---: | ---: |
| Updates with extra poses | 2,436 | 2,436 |
| Displayed FPS | 59.90 | 59.94 |
| Missing presentation timestamps | 1 | 0 |
| CPU p95 | 21.11 ms | 21.08 ms |
| Gaps over 25 ms | 8 | 5 |
| Audio underruns | 0 | 2 |

Both underruns were in Midnight Raid. After the additional guards, a
reverse-order replay of that scene ran at 60 displayed FPS on both
sides, with 300/300 intermediate poses, matching traces, complete
timestamps and zero underruns. The mixer continues to report timing
while muted.

[death]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L1791-L1806
[status]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIObject.h#L141-L155
[notify]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AISoldierObject.cpp#L289-L295
[threat]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIThreats.cpp#L52-L64
[search]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIObject.cpp#L618-L635
[fade]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L7168-L7180
[soldier]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L1672-L1677
[manager]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objectfade.cpp#L9-L62
[weapon]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L921-L928
[destroy]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L2673-L2695
[delay]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L1022-L1034
[mark]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L991-L996
[remove]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/scene.cpp#L184-L193
[queue]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/destructor_queue.cpp#L15-L38
[release]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L929-L942
[capacity]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L517-L541
[pressure]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L1064-L1105
[serial]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/GameObjectFactory.h#L43-L66
[pose]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L671-L741
[draw]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L537-L549
[scratch]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eala/SkeletonData.cpp#L24-L33
[skin]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eala/SkeletonData.cpp#L138-L140
[unlink]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/scene.cpp#L313-L348
[lookup]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L278-L284
[slots]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L41-L84
[insert]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L577-L612
[pending]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L225-L238
[evict]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L406-L451
[visibility]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L787-L795
[all]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L256-L276
[overlap]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L2064-L2079
[volume]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/geometry/compartment.cpp#L1466-L1474
