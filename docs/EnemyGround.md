# Why the distant rifleman stops on Guadalcanal

The [mounted-gun comparison](FieldAI.md#mounted-fire-comparison) shows
two separate problems. Gunny loses his target when the nearby rifleman
dies. The distant soldier `NPC_Rifle_Create36_HG07_06` already has a
movement order, but the part of the world that supplies his ground
collision is unloaded in slot 5.

## Movement and collision

In both slot 5 runs the soldier stayed at (93.024, 90.439, −3.349) for
all 301 samples, updates 8532–8832. The missed-progress counter reached
three and reset twice, at 8631 and 8755. The A* route from cell 1064 to
1059 has seven enabled links. At load his [locomotion objective][move]
and animation target agreed at (84.538, 90.864, −4.464). His animation
was `cycle_run_with_purpose`, with zero velocity and `hurtlingBlocked` set.

[DetectGround][ground] clears that flag, then tests a vertical segment
100 units above and below the actor when gravity and ground checking
are enabled and he is off the ground. A world miss sets the flag and
zeros his velocity. [CommitUpdate][commit] restores the previous position
on a miss and checks again. Navigation can still find a route while
the [streamer][stream] has removed collision for part of that route.

## Isolating the missing geometry

On private copies of the same Disc 1 checkpoints, call the translated
`CAnimObject::DetectGround` at `0x800a4270` with a soldier scene node
in `r3`. Start every call from a fresh copy. Enable gravity and ground
checking, clear `onGround` and set the test position to the slot 5
soldier's transform (93.024300, 90.439201, −3.349310). Repeat on an
11 × 11 grid with offsets of −0.5 through +0.5 on both horizontal axes
in 0.1 increments. Count calls that return with the flag clear.

| Collision available to the world test | Clear samples |
| --- | ---: |
| Slot 4 with compartments 25, 27, 28 and 33 | 121 / 121 |
| Slot 4 omitting just 27 from the collision list | 0 / 121 |
| Slot 4 omitting just 25, 28 or 33, tested individually | 121 / 121 each |
| Slot 5 with compartments 23, 24, 25 and 26 | 0 / 121 |

For each omission, unlink only the selected compartment's collision
volume in the scratch [world list](WorldLayout.md) and adjust its count.
One unit west, compartment 25 supplies a hit in both saves. At their own
positions the other four live slot 5 riflemen all pass the check.
The test measures world hits. It cannot establish whether any hit
is a safe landing point or whether this route will resume on approach.

Keep the original movement order, retry timer and collision checks.
Forcing another route leaves the missing ground unresolved. Moving the
soldier to the nearest hit would bypass collision and script triggers.
The [translated probe test](../tests/probes.cpp) supplies a sequence
of world hits, misses and recovery with Enhanced collision probes both
enabled and disabled. Run `python3 -m unittest discover -s tests -p test_probes.py`
after building the local module. No saves are required for that test.

## Enhanced walk recovery

[Walk recovery](../runtime/Navigation.hpp) checks the result of the
soldier's own world test before trying a steering offset. It requires
a live friendly or enemy soldier, matching physics and locomotion records,
the scene node's AI backlink, gravity and ground checking. Attached,
grounded and hurtling soldiers do not qualify. This distinguishes an
explicit miss from a walk that simply stopped making progress.

A miss skips only the optional detour. The next eligible update reads
the node again, including after a checkpoint load. Same-cell and cross-cell
walks retain the normal one-second checks and path retry after four
misses. Scripts still own their destinations, arrivals and failures.
This cannot restore unloaded geometry or guarantee progress while it
remains absent.

The navigation profile counts skipped steering attempts as `groundSkips`.
For a comparison with the previous steering, set
`RISING_SUN_ORIGINAL_GROUND_RECOVERY=1` alone. Turning off recovery as a
whole would also restore the original relocation. The [ground recovery
test](../tests/navigation.cpp) simulates a missing floor, returning support
beside a wall, stale actor references, arrival and a scripted crossing.

## Comparison with other games

The Call of Duty: Black Ops reconstruction in KisakBlack separates
[scripted targets][orders] and [current enemy retention][threat] from
the [ground trace used for movement][physics]. OpenMoHAA
[checks potential enemies before switching targets][mohaa] and allows
a new selection when the current target is gone. These distinctions
guided the separate targeting and ground tests. Rising Sun retains
its own perception ranges, target scoring and movement rules.

[move]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AISoldierObject.cpp#L99-L128
[ground]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L716-L742
[commit]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L846-L858
[stream]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L413-L439
[orders]: https://github.com/SwagSoftware/KisakBlack/blob/c2091160254ae56a16a296a0b2d49492362286d2/src/game/actor_threat.cpp#L210-L239
[threat]: https://github.com/SwagSoftware/KisakBlack/blob/c2091160254ae56a16a296a0b2d49492362286d2/src/game/actor_threat.cpp#L601-L644
[physics]: https://github.com/SwagSoftware/KisakBlack/blob/c2091160254ae56a16a296a0b2d49492362286d2/src/game/actor_physics.cpp#L209-L240
[mohaa]: https://github.com/openmoh/openmohaa/blob/a2f340195975f4f042e28a60b62561dd9a0b2700/code/fgame/actor.cpp#L6625-L6638
