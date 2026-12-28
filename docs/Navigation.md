# Enhanced campaign navigation

Enhanced enables three changes in single-player missions on GR8E69 revision 0.
[Navigation.hpp](../runtime/Navigation.hpp) runs on the game CPU thread.
Classic, multiplayer, paused gameplay, lockstep and host calls keep the original
behavior. The matching project, disc data, generated game module and save
formats are unchanged.

## What changes

**Companions at doors.** For a six-unit, option-zero scripted retreat from
the player, search up to 64 connected active cells on the same network.
Compare distances in the horizontal plane. Move each candidate inward from
a vertex toward the cell center, interpolating the height as well. Check
the partition tree and prefer clearance to the side of the player. In tight
spaces a shorter step is allowed if it increases separation. If the search
finds no safe point, return failure to the script. The guest still places
the move point, starts the walk and handles physical collision.

**Blocked walkers.** The original one-second check could accumulate four
separate pauses across periods of progress. It also missed walks within
one cell. Reset the streak when the walker closes more than 0.05 units
toward the waypoint. At two and three consecutive misses, try opposite
sidesteps for 350 ms each, staying within the current cell. If neither
works and a nearby waypoint is blocked, check a wider turn around the
wall. The walker can start in contact with the edge of its current cell.
Only the starting point uses the original edge tolerance, capped at
0.05 units from the edge. Both turn points must be on the floor in that
cell. Check all three legs for scenery, actors and reserved positions
before requesting the first step. Re-evaluate on the next update.
After four misses call the game's path retry routine. A retry replaces the automatic
jump at this check. The game still owns scripted teleports, arrivals and
failures. A permanently pinned actor can keep retrying. The fix has no
camera visibility test and never forces an off-screen relocation.

A soldier whose [ground check missed the world](EnemyGround.md) skips
those optional turns. Enhanced checks the live result again at each
eligible step. Arrival, scripted crossings, progress checks and the
four-miss retry keep their usual timing.

**Disconnected areas.** When a destination requires a network crossing,
search the active directed cell graph and the game's currently registered
trigger pairs. Dijkstra's algorithm compares estimated full walks through
cell centers, entrances and exits. A shared network ID can span disconnected
pieces. Preserve ordinary walks on connected pieces, and allow leaving and
re-entering the network when necessary. Hand only the first crossing to
the original A* walker and let it choose again after crossing. A missing
trigger half or inactive cell cannot supply a new route. Geometry estimates
cannot predict every dynamic collision or script change.

## Runtime boundaries

The [build overlay](../apple/Classic.cmake) checks the pinned runtime source.
[CPU dispatch](../runtime/Dispatch.hpp) keeps the following boundaries in the
static module. Each return hook checks the link register. All movement state
lives in the original guest records, so loading a checkpoint restores the
streak, deadline, goal and current leg together.

| Guest PC | Context and continuation |
| --- | --- |
| `0x800ebab8` | Greedy search called by FindRunAwayPoint. Verify the saved script caller, source, distance and option. Return through the existing success or failure branch. |
| `0x800eaab0` | DistanceSquared has returned in the walk update. Resume at the timer update or the original RetryPath call. |
| `0x800eaf1c`, `0x800eaf30` | Back from the 3D or horizontal distance call in WalkAStarPath. Handle same-cell progress and temporary steering before the original arrival check. |
| `0x800ec54c`, `0x800ec564` | The destination routine has resolved the target volume and looked up a cell. Keep ordinary results or return the chosen trigger pair and entrance cell through its epilogue. |

For A/B checks, set any of these variables before launching. Omit a variable
to re-enable that change. Use the same checkpoint and inputs for both runs.

```sh
RISING_SUN_ORIGINAL_RETREAT=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_RECOVERY=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_GROUND_RECOVERY=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_ROUTES=1 ./scripts/run.sh
```

## Verification

Run `python3 -m unittest discover -s tests -p 'test_navigation.py' -v`.
The [C++ fixture](../tests/navigation.cpp) calls the production hooks with
synthetic big-endian memory, including two-byte-aligned links, a sloped
floor, disabled cells, an incomplete trigger pair, a cycle and a simulated
obstacle. With a local build it also runs translated calls for the retreat,
network lookup, same-cell walk and cross-cell walk. The walk test supplies
a square root and checks that both distance calls expose the steering hook.
An earlier hook at the return from UpdateAStarPathWalk could be skipped
because the translation handles some returns within a single chunk.

For a separate local check, the [original PowerPC campaign
probes](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/docs/research/mac-port-pathing.md)
supplied the two US disc layouts and controlled positions. A disposable
Unicorn harness placed its synthetic objects in MEM1, shared its RAM with
the compiled Enhanced hooks and resumed the original routines at the PCs
they returned. The table compares those probes with the original baseline.

| Case | Original | Enhanced |
| --- | --- | --- |
| Supercarrier, seven doors | 8 of 49 path starts succeeded | 49 of 49 succeeded |
| All tested doors, both discs | 69 points proposed in 72 directions | 72 paths started on the source network, plus 72 vertically translated controls |
| Pistol Pete caves | Three single requests failed | All three arrived in both registration orders, including the same-network detour |
| Intermittent progress across cells | Relocation after seven seconds | No relocation at 30 or 60 updates per second |
| Fixed obstruction within one cell | No checks for 60 seconds | Repeated retries without moving the pinned actor |
| Short synthetic barrier on three routes | Additional Enhanced test | Six arrivals at 30 and 60 updates per second, no relocation |

These cases isolate route decisions and waypoint following. Path startup
does not prove a player can pass through a crowded doorway. Use the
[campaign replay suite](Performance.md) to check pacing and startup. Its
`[navigation]` log reports active walk samples, corrected retreats, retries
and selected crossings. A zero count means that replay provides no evidence
for the corresponding intervention. For gameplay checks, bump a companion
near Supercarrier LD06, backtrack through the Pistol Pete caves and watch
Bromley around the River Kwai obstacles. Check both approach directions,
a locked gate and checkpoint reloads for unexpected mission progression.

### Pistol Pete ramp regression

Two snapshots of the same corner cover different orders. In the first,
Harrison is following the player. In the second, the player has already
cleared the enemies and the script has sent Harrison to plant a charge.
In both, the game still assigned him to the ramp cell. His feet were about
0.022 units past its edge, so the stricter sidestep check rejected him.
A short wall also blocked the original two-leg detours. Each retry led
back to the same corner.

In muted Direct replays, switching off the Enhanced buddy changes alone
left the first walk pinned. Switching off only Enhanced recovery freed
both via the game's short relocation. These captures start after contact
with the wall, so they isolate the failure to recover.

With the wider turn and neutral input, Harrison exited the cell after 34
updates on follow and 59 on the scripted walk. He completed all three
scripted walks, destroyed the third gun and completed the escort objective.
No teleport was requested. Moving the player to the doorway then activated
the bridge objective. The second replay used left stick (0.95, −0.30) on
relative updates 799–849 and (1, 0) on 850–891. The mission script still
waits for the player before proceeding.

The synthetic ramp test mirrors the geometry and checks the floor,
occupancy, partition, closed wall, clear approach and unchanged destination.

At Native 60 an intermediate stride on the scripted walk put the 0.9-unit
turn outside the polygon. Eight path retries left Harrison pinned to the
same wall. When he is inside the cell and that turn falls outside,
Enhanced tries a 0.8-unit turn with the same floor, occupancy and collision
checks. The fix keeps the original step and requested destination. A
mirrored regression test checks the intermediate stride and rejects an
occupied return leg.

In a muted slot 2 replay, Harrison left the ramp at script field 61963
versus 61962 in Performance. The charge, escort and bridge transitions
fired at relative fields 780, 1202 and 1715 in Native 60, compared with
784, 1210 and 1744 in Performance. The corrected run had zero path retries.

## Follow companions and sustained aim

[Companions.hpp](../runtime/Companions.hpp) runs in the six solo missions
with the BuddyFollow script (1_3, 1_4, 1_5, 1_7, 1_8 and 1_9). Only
friendly soldiers with the expected behavior and a live script qualify.

- Contact while follow is disabled no longer leaves a pending retreat.
  A new bump checks expiry before the original timer can be extended.
  After 1.25 seconds of repeated contact with less than 0.35 units of
  progress, try up to two short steps per stall. An active retreat uses
  BuddyFollow event 297 only in its two retreat states (cookies 7 and 8).
  An idle soldier gets the ordinary reconsideration event 268. The game's
  path failure cooldown still applies.
- On foot, a buddy can follow through a [nearby doorway](#doorway-replay)
  even when straight-line distance says to stay put. Two consecutive
  checks must find solid scenery between the two of you at both hip
  and chest height. Enhanced checks up to 48 connected navigation cells
  for nearby walkable floor. The original game chooses the route. While
  rounding the corner, its usual stopping distance can take effect again
  as soon as the obstruction clears or after two seconds.
- A collision reported through the same obstacle can start an unnecessary
  six-second retreat. At follow scoring, a stopped buddy within two units
  can discard a new request less than 0.35 seconds old. Active retreats,
  combat, mounted play, forced cover and scripted orders keep their rules.
- While aiming on foot, an idle companion across the near part of the
  camera ray can request a step after 0.4 seconds of obstruction. A nearer
  soldier takes precedence. The original environment visibility test checks
  the line from the camera to the companion's torso. The screen test uses
  an approximate standing body, so crouching and partial cover can affect
  the result. This feature leaves weapon spread and damage unchanged.
- A [mounted gun](FieldAI.md#mounted-gun-and-follow-distance) counts as
  aimed while you control it. A stopped follower can also sidestep during
  ordinary rifle behavior. Active cover, walks and scripted orders still
  take priority.
- For an aimed sidestep, check where the buddy would **finish** relative
  to the camera. At a mounted gun the player's feet can be off to one
  side. Reject a landing still in the shot, including after a pan before
  the first handoff. Given equal room, stay on the same side of the
  reticle. Within 0.05 units of center keep the original tie order.
  Ordinary bump retreats use their existing rules.
- When choosing fresh standing cover against a visible enemy, a follower
  can keep a previously accepted point outside your sights if a closer
  one would block your shot and save at most one unit of travel. This
  needs a clear camera ray and verified space at the earlier peek.
  Keep the game's choice for a sole option, low cover, uncertain geometry,
  forced orders and scripts. The collision profile counts eligible
  replacements in `coverAlternatives` and actual holds in `laneHolds`.
- The candidate must lie in the current walkable polygon or a linked neighbor.
  The search considers both sides, ground height, nearby actors and destinations
  already reserved by other companions. The game retains control of movement.
  Enhanced checks the follower, player, weapon, target, orders and terrain
  again when the game asks where to step. A changed order or unsafe route
  cancels only the Enhanced destination. The game keeps its own retreat.
- A request can expire after 1.5 seconds while a buddy finishes a burst.
  Enhanced can ask once more after another 0.4 seconds of obstruction
  at a normal break. A blocked retry uses that chance. Only a stride
  of at least 0.35 units after the destination was handed to the game
  activates the usual 2.5-second spacing from the initial request.
  Ordinary follow briefly waits near a successful step while the player
  keeps aiming. Combat and other active behaviors take priority.
- Observations and reservations are temporary. A load or pause generation
  change, a recycled actor or a clock rewind discards the relevant history.
  The original movement flags and routes travel with the guest state.

To test this in **Pistol Pete Showdown** on Disc 1, wait until Brooks
is following you on foot and has stopped in an open area. Stand a few
paces away with room for him to step sideways. Center your sights on his
torso and hold Aim (right mouse button or left trigger by default) for
about a second without firing or touching him. Watch for a step to either
side. Try the same spot with a brief tap of Aim as a control. An active
fight, an intervening soldier or a blocked destination can prevent the step.

For separate comparisons launch with `RISING_SUN_ORIGINAL_BUMP=1` or
`RISING_SUN_ORIGINAL_AIM_YIELD=1`. Run
`python3 -m unittest discover -s tests -p test_navigation.py -v` for the
contact, obstruction, visibility return, destination and session tests.
A built game module also checks the translated distance return.

The Enhanced profile line counts grants (`yields`) and distinct destinations
handed to the game (`steps`, including contact retreats). Repeat calls for
one destination count once. For aimed steps, `yieldStarts` samples the
game's follow or retreat walk, `yieldMoves` measures horizontal displacement,
`yieldTimeouts` counts expirations without a stride and `yieldRetries`
counts second visibility tests. `yieldClears` records when the buddy
leaves the estimated camera ray. The player can also turn away. These
samples cannot tell whether a bullet would have struck the buddy.

In controlled copies of the Pistol Pete checkpoint, aiming the camera at
Brooks for half a second raised his follow priority from 0 to 90. Starting
the original behavior consumed the reserved destination and issued a walk.
Thomason had an occupied side and an out-of-bounds side, so no step was
issued. Simulated repeated contact during a stalled retreat reissued Brooks'
move after 1.25 seconds. These checks exercise the original translated logic
and real geometry. They do not establish arrival in every doorway.

### Doorway replay

A muted offscreen replay used a private copy of the Guadalcanal quick
save at update 14751, Direct, Adaptive, 1×, 2× MSAA and Performance timing.
Gunny began outside. Both runs strafed left for 16 updates. One continued
straight down the corridor. The other walked forward for 16 updates and
strafed right along the wall. Timings below refer to game updates at 30 Hz.

| Route | Original follow logic | Enhanced |
| --- | --- | --- |
| Straight, 355 updates | Gunny stayed outside for the full window. | Follow began at +15. Body-height probes cleared by +50. Gunny reached the interior cell by +60 and settled about 3.1 units away. |
| Turn right, 305 updates | A retreat started at +42 and was still active six seconds later. | Follow began at +15. Gunny approached the doorway and settled about 4.3 units away with clear probes and no retreat. |

An instrumented control disabled only the doorway restart on the second
route. Four fresh contact reports at distances of 1.46 to 1.75 units
were discarded before the movement script could start a retreat. These
checks cover two approaches to one doorway. They do not establish behavior
at every entrance or a path through a closed door.

Use `RISING_SUN_ORIGINAL_FOLLOW=1` to disable both changes with the other
follow adjustments. `RISING_SUN_ORIGINAL_BUMP=1` also disables the
through-wall contact check but keeps doorway following.

### Verifying aimed positions

Against `f7f80b5`, six muted offscreen comparisons covered 3,089 updates
on Direct at 1× with Performance timing. Use the [audit inputs](AIAudit.md)
for the Quick doorway, Harrison ramp with aim, Harrison charge with the
later stick input, pre-outro gun sweep, and the 410- and 840-update
mounted-gun runs. Controls, player and soldier samples, decisions, health,
shots, ammo and observed script transitions matched. Harrison's bridge run
still began at update 32780. In the longer gun run the game started two
sidesteps and both moved.

These are regression checks. None of the 105 cover checks in these
windows involved replacing a friendly's previous choice. To exercise the
actual choice, run `test_cover_clearance.py` with the local game module
built. The translated search retains the earlier marker when the new peek
would block a clear shot. The `aimed-landing` fixture in
`test_navigation.py` exercises both sides, a reserved landing, an offset
gun and a pan before the destination is requested.
