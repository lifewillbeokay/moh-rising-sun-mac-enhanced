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
sidesteps for 350 ms each, staying within the current cell. After four
misses call the game's path retry routine. A retry replaces the automatic
jump at this check. The game still owns scripted teleports, arrivals and
failures. A permanently pinned actor can keep retrying. The fix has no
camera visibility test and never forces an off-screen relocation.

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
