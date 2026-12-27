# Guadalcanal combat and sightlines

Two private checkpoints in **Midnight Raid on Guadalcanal** show different
problems. In slot 4 Gunny stays turned away from live enemies for about
2.5 seconds before acquiring one. In slot 5 the rifleman near the mounted
gun's crosshair and the elevated rifleman both track Gunny. The clearest
case of a stalled walk belongs to a third soldier much farther away.

These observations apply to US Disc 1, GR8E69 revision 0, Enhanced at
`37dd028` (map 1, level 3). Slot numbers describe this pair of saves only.
Older slot 4 and 5 examples in [Behavior](Behavior.md) are from a different
mission. For the subsequent Enhanced change see [Turning toward incoming
fire](CompanionAwareness.md).

## Slot 4 · Gunny faces the player

At logical update 12232 Gunny is 2.86 units from the player. His body points
almost directly at the player (2° horizontally). Three live enemies lie
146–175° from his body facing. Sight tests use a different direction.
The game's look matrix puts the same enemies 107–135° off his horizontal
look direction, well outside his 50° half-angle.

| Rifleman | Distance to player | Distance to Gunny | Selected target at load | Motion over the next 300 updates |
| --- | ---: | ---: | --- | --- |
| `70_01` | 11.75 | 8.91 | Gunny | Stays within 0.01 of start |
| `70_02` | 14.21 | 11.36 | Gunny | Advances up to 11.95 from start |
| `70_04` | 9.08 | 6.52 | Player | Approaches Gunny, reaches zero health at 12339 |

A fourth rifleman, `70_03`, already has zero health. Gunny's object-mode
vision record still references him. The list search cycles through living
riflemen, while the selected target is empty, the last-seen flag is clear
and BuddyFollow is the previous behavior. His highest-ranked threat at
load is a reacted type 6 report from `70_02`. These fields describe
different stages of perception. A vision search candidate or threat
record alone does not establish an attack order.

On separate copies of the load state, all three enemies pass Gunny's
35-unit line-of-sight check. All three fail the field-of-view check
before it casts a ray. Extending the range to 70 changes none of these
results. Calling the soldier's target chooser directly at 35 selects
`70_04`. This establishes that an eligible target exists if the chooser
runs. It does not tell us when the mission script calls it.

With neutral input, Gunny has no active walk or target for the first
76 samples. The two far riflemen's reported positions are well beyond
his six-unit player-centered follow zone. His move-point type changes
to 11 at 12255. The player loses ten health at 12257. At 12308 Gunny
enters state 4, takes rifle behavior and targets `70_04`, now only 0.62
units away. His body is still 165° away from that enemy, then 14° away at
12330. Gunny selects `70_01` at 12339 and `70_02` at 12408. All live
soldiers start inside enabled cells. The only initial live A* walk,
`70_04` from cell 1030 toward 1046, has an ordinary connected route.

### What changed with the follow adjustment disabled?

A second run covered 180 updates from the same save with
`RISING_SUN_ORIGINAL_FOLLOW=1`. This keeps the other Enhanced changes.
The sampled AI records first diverge at 12255.

| Event | Enhanced | Original follow switch |
| --- | --- | --- |
| Gunfire reports at 12255 and 12264 | No walk. Two investigations rejected in the run. | Starts A* toward the first report, then retargets the walk to the second. |
| Gunny's body angle to `70_04` at 12264 | 156° | 63° |
| First selects `70_04` | 12308 | 12278 |
| `70_04` reaches zero health | 12339 | 12362 |
| Player health at 12412, from 89 | 79 | 69 |

[The companion tactics check](../runtime/Companions.hpp) rejects a new
investigation when even the nearest successful endpoint would be beyond
follow recall. These gunfire reports are 11.75 and 14.21
units from the player against a 6 + 1.2 + 0.5 = 7.7 allowance. The
comparison suggests a cost to rejecting the walk. Gunny loses an
opportunity to turn toward the sound. Earlier acquisition alone did
not improve the engagement here. The switch also affects follow braking
and cover scoring. A single pair of runs cannot isolate those effects.

## Slot 5 · Player on the mounted gun

At update 8532 the player's mounted flag and weapon pointer are active.
The player's AI position and camera eye coincide here. The original
AI gunner's decision to leave a weapon does not control the human player.
The two closest living riflemen are using cover and rifle behavior,
respectively.

| Rifleman | Distance to player | At load and during 300 neutral updates |
| --- | ---: | --- |
| `75_04` | 18.66 | About 0.3° off the horizontal camera axis. Tracks Gunny (15.74 away) from cover in cell 1088. Health drops from 15 to 12 at 8722. Switches to a rifle advance at 8747, leaves the network briefly at 8783–8789 and moves up to 3.19 from start. |
| `36_06` | 31.15 | Elevated, about 38° horizontally off aim. Tracks Gunny (29.01 away) and stays within 0.02 of start. No current cell, goal or active walk. |
| `36_04`, `36_03` | 41.61, 53.39 | Face roughly toward the gun. Both retain threat reports and scan candidates but select no target. Both are outside all walkable polygons in XY with no active walk. Their stored cells 1055 and 1057 do not contain them. Maximum displacement is 0.24 and 0.10. |
| `36_HG07_06` | 62.92 | State 0, no target, active A* walk from cell 1064 toward 1059. Position is constant. The missed-progress count reaches three and resets at 8631 and 8755 despite connected cells. |

One additional soldier, `75_03`, already has zero health. Gunny has
`75_04` selected and moves up to 3.08 units in cover. His visibility flag
drops at 8778 and returns at 8792. The player stays at 89 health.

### Range, occlusion and target retention

The translated [player crouch query][crouch] returns true on the gun and false in
slot 4. For candidate checks the game scales range by 0.75 when the
candidate is crouched. The two active enemies' 25-unit field-of-view
range thus gives 18.75 against the player. Testing with their stored
30-unit object range gives 22.5 for a fresh line-of-sight check. These
are separate from checks on an already selected target.

- `75_04` passes both checks against the player. At load, a direct
  `ChooseTarget(30)` still keeps Gunny without a new ray. The soldier
  scorer favors the incumbent by two units. Gunny is already closer,
  and the player's close-range bonus applies only below ten units.
- `36_06` fails both range checks against the player before casting a
  ray. Even with a diagnostic range of 70, both sight rays hit the world
  before the static-object pass. Against Gunny, the same soldier fails
  the 25-unit field-of-view check but passes line of sight at 30.
- Rays from the player's camera to each enemy's torso clear the
  environment only for `75_04`. For `36_03` the hit occurs in the
  static-object pass. For the other three distant soldiers it occurs in
  the world pass. These are environment checks. Weapon trajectories,
  hit volumes and rendered visibility can differ.

### Mounted fire comparison

From the same view the test held only the right trigger for 30 updates. The
recorded pad showed pressure at 8563–8592 with no stick input. The
near rifleman reached zero health at 8566. The ordinary shot and ammo
readings stayed at 358 and 5, so these counters cannot verify mounted
fire here.

At 8566 Gunny cleared his target and left cover. Through 8832 he had
no selected target or walk. `36_06` still tracked him. Gunny's vision
list pointed at that soldier in 66 samples. His threat list held gunfire
reports from that source in 180 of 267 samples. The soldier remained at least
85° from Gunny's horizontal body facing. The initial sight check from
Gunny to that soldier passed, but his field-of-view check failed.
Those rays were sampled only at load, so we cannot assume a clear
sightline throughout this interval.

### Mounted gun and follow distance

A longer muted replay from the same slot exposed a second problem. At
8532 Gunny has already picked a cover point near (96.31, 149.51).
With no player input he reaches it by 8712 and fires at `75_04`.
With the trigger held, that soldier dies at 8571. Losing the target ends
the cover behavior. Gunny selects the elevated `36_06` at 8795. The
original rifle pursuit heads for a point about 28 units from the player.
BuddyFollow calls him back at 10. He returns across the gun and
eventually stays in front of it. The cover point alone cannot establish
that the rock in the player's view offers a shot at the second soldier.

Enhanced now recognizes the mounted camera as aimed while the player
controls a valid weapon. A stopped, autonomous rifleman or idle follower
can request the existing sidestep after 0.4 seconds of obstruction.
The usual visibility, floor, route and occupancy checks still apply.
The request does not cancel an animation, active cover or a scripted walk.

The moving follow zone also constrains new movements while mounted.
In addition to the existing checks on fixed goals, the rifle's direct
chase binding at `0x800fb320` can return its normal failure result
at `0x800fb330`. This requires a stationary player and a stopped
follower inside that player's zone, with an identified live hostile
target beyond twice the combat radius. If the target is hidden, only
its last seen position counts. Scoring follow twice in the same update
preserves a previous observation of a stationary player. It cannot
establish stationarity by itself. The target, damage, stance and
choice of cover remain under the game's control.

In the 3× Direct, 2× MSAA, 16:9 Adaptive replay with sustained fire,
the two chase requests at 8794 and 9523 were declined. From 8571 through
9741 the follower's feet stayed at least 0.50 units horizontally off the
original firing line. The obstruction check uses a 0.34-unit radius.
The packaged 4× build reproduced the same recorded controls and
gameplay over 1,192 measured updates. Both runs rejected two advances.
The replay did not establish that Gunny fired at the distant enemy.
A separate burst ending at 8598 still produced roughly 5.6 seconds
of overlap while the rifle behavior held priority. Extending the
sidestep timeout alone did not resolve it.

## Reproduction and next tests

Use copies of these states with the [performance replay](Performance.md)
in an isolated, muted offscreen Enhanced build. The runs used direct
rendering, 16:9, FOV 100 and neutral controls except for the trigger
comparison. A private CPU-thread logger sampled once per logical update.
Compare inclusive windows 12232–12532 and 8532–8832, shortening the
original-follow comparison to 12232–12412. Match the actor's script name
and health on each load. Table labels omit the `NPC_Rifle_Create` prefix.
Distances use 3D AI positions except for the follow radius and stated
horizontal checks. Displacement is the maximum distance from the start.

For the independent checks, reset a scratch copy of guest memory before
each translated call. Read the [AI records](AILayout.md) in guest byte
order. Compare [look direction and target selection][soldier]
(`0x800de1d8`, `0x800ddb88`), [candidate field of view and line of
sight][vision] (`0x800dcd0c`, `0x800dcdc8`) and the [environment
ray][ray] (`0x800d88a4`). Count entry to the static visitor
(`0x80147a1c`) after each world check. The probe supplied host square
root and cosine. It used the saved geometry and the game's collision
responses. Check XY containment separately from the stored cell, then
traverse enabled same-network links with [Navigation](Navigation.md).

1. Trace the script event and vision decision immediately after a rejected
   investigation. Test whether an idle companion can briefly look toward
   a valid hostile sound within the existing follow rules. Keep occlusion,
   team, death, cover and scripted-order checks. Compare acquisition time,
   player damage and return to follow in both scenes.
2. Repeat slot 5 with samples of the actual look matrix, cover override
   and ray results after 8566. Distinguish head direction, stale targets
   and blocked rays before changing any vision ranges.
3. [The ground check for `36_HG07_06`](EnemyGround.md) fails while
   compartment 27 is unloaded. On approach, check when it streams back
   in and whether the soldier then resumes the original seven-link walk.

[soldier]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AISoldierObject.cpp#L165-L283
[vision]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIObject.cpp#L43-L62
[ray]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIFilter.cpp#L120-L141
[crouch]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/player/player.cpp#L3135-L3139
