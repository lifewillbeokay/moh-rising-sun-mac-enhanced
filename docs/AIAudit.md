# Campaign AI audit

US GR8E69 revision 0 · Enhanced · both discs · original baseline `6b320f2`

The five changes are in Enhanced. The [sprint results](#sprint-results)
compare them with the pre-sprint build. The original audit below describes
that baseline, including behaviors reproduced before the fixes.

## Sprint results

| Change | What the game still controls |
| --- | --- |
| [Recheck a sidestep](Navigation.md) when the game asks for its destination. Cancel stale reservations on foot and at mounted weapons. | Orders, cover, targets and the original retreat if the new point is unsafe. |
| [Count real movement](Navigation.md) before applying the cooldown. Allow one retry after another obstruction check. | When a rifle burst ends and when a follower can start walking. |
| [Skip optional steering on a confirmed ground miss](EnemyGround.md#enhanced-walk-recovery). Check for support again at the next opportunity. | Arrival, timeout, path retry and scripted crossing. |
| [Check lower body and torso](ObstacleAvoidance.md) on short detours and recheck delayed steps. | Collision shapes, weapon rays and authored routes. |
| [Validate gunfire consistently](CompanionAwareness.md#validating-an-investigation-and-a-turn) before intervening in either reaction. | Hearing range, line of sight, target selection and the order of reaction events. |

The 28 muted, offscreen replay pairs matched across 9,969 logical
updates. They include one checkpoint in each of nine missions and 19
targeted windows. The comparison covered recorded controls, player pose
and health, shots and ammo, soldier samples, living counts, decision and
position hashes, and mission results. A private observer also compared the
identity and primary thread state of Flex trigger scripts and their
validated children. All 818 observed changes after the initial samples
matched in order and update number.

- Harrison left the ramp cell after 34 updates with or without aim. The
  third gun and `ObjectiveSequence01` changed at 32513 on both approaches.
  The bridge trigger fired at 32780 with normal departure and 32699 with
  early departure. Each matched the corresponding baseline.
- An extra pair extended the overlapping slot 4 sweep through 25849.
  `Objective__Bonzai_GroupDeath` changed at 25848. The end trigger and
  win flag followed at 25849 in both builds.
- In the extended mounted burst, four grants led to two distinct walks
  and two expirations. One retry occurred. The longest camera alignment
  stayed at 143 updates. The distant rifleman still lacked a floor.
  The synthetic tests exercise a returning floor and a safe retry.

These checkpoints cannot establish full campaign completion or detect
every callback between samples. A sightline overlap does not prove a shot
was blocked. Saves, game data and trace builds stay local.

### Frame cost checks

With the regular profiler and no private observer, run the baseline,
the new build twice and the baseline again. These checks used 3× resolution
and neutral input, allowing 30 updates to settle after restore. Values are
the median of two per-run 95th percentiles. Other muted replays were
running, so small differences should be treated as noise.

| Scene | Timed intervals per run | CPU before → after | Wall time before → after |
| --- | ---: | ---: | ---: |
| Slot 1 ramp | 214 | 13.04 → 12.99 ms | 33.59 → 33.58 ms |
| Slot 5 mounted | 334 | 15.92 → 16.37 ms | 33.62 → 33.67 ms |

Both were within the [CPU regression threshold](../scripts/performance.py).
The packaged app's muted 3× boot benchmark measured 68 seconds of gameplay
at 29.97 game FPS with no intervals of 50 ms or longer.

## Original audit

| Priority | Finding at baseline | Evidence | First change to test |
| ---|---|---|---|
| 1 | A stale sidestep can compete with new orders or use invalid terrain. | Synthetic hook calls | Recheck authority and the whole step at handoff. |
| 2 | A granted sidestep can expire while a buddy keeps firing. | Two expirations in the long mounted replay | Track actual movement and allow a bounded retry at a safe break. |
| 3 | A valid path can lead across unloaded ground. | Same rifleman stationary for 840 updates, 8.57-unit jump with recovery off | Distinguish missing ground from an ordinary obstruction. |
| 4 | Movement and cover use different clearance tests. | Synthetic suspended panel | Add a torso check to optional detours, with posture and slope controls. |
| 5 | Two reactions to a gunshot disagree about malformed reports. | Synthetic report values and source review | Share validation, preserve separate reaction rules. |

Before changing path recovery, make encounter timing a regression check.
Slot 2 shows why. A successful rescue can change when enemies arrive and
how much damage the player takes.

### What was measured

70 muted, offscreen runs covered 26,568 logical updates across 28 scenarios.
Each scenario had an Enhanced run. The 42 comparisons, including a repeat,
had matching button, stick and trigger samples on all 16,599 paired updates.
These are short replays, including overlapping windows from the same save.
They do not establish full campaign completion, population-wide rates or
performance at display resolution.

The nine [campaign checkpoints](Campaign.md) used their registered inputs,
seed zero and the same settings across each pair. The other runs used
private copies of saves and scripted pad input. Direct renderer, 16:9, 1×,
2× MSAA, Performance timing, Smooth Motion off and persistent bodies on.
A private observer sampled the player, actor list, script identity, health,
positions, walk, behavior, target and selected counters once per logical update.
Only the requested intervals count. Logs, observer builds and saves stay local.

**Comparison** means the same Enhanced build loading the same state with
specific hooks disabled. The broad comparison used the
`RISING_SUN_ORIGINAL_` switches for gunfire, hearing, gunner, zones, tank
arrival, tank aim, probes, cover clearance, bump, aim yield, follow,
awareness, retreat, recovery and routes. The buddy group disabled only bump,
aim yield, follow and awareness. Individual comparisons below name their
switch. Disabling follow also bypasses the awareness turn. Save history
survives changing a switch. These runs cannot determine how the player
reached a state or substitute for a clean Classic playthrough.

### Campaign controls

The decision and position columns in the replay log are aggregate hashes.
A difference calls for inspection of the underlying behavior. A match
covers only the sampled fields.

| Registered checkpoint | Updates | Enhanced vs broad comparison |
| ---|---:|---|
| Pearl Harbor deck combat | 350 | Same decision, position and living-count samples |
| Boat | 350 | Same, including the ride with three friendlies |
| Fall of the Philippines | 240 | Same, including a scripted Gunny |
| Midnight Raid | 300 | Same during the boat approach |
| Pistol Pete | 240 | Two enabled followers. 6 decision and 175 position samples differed. Both runs ended at 100 player health. |
| Singapore | 240 | Same. A neutral boatman shares the friendly soldier type. |
| Yamashita's Gold | 240 | Same |
| River Kwai | 240 | Same |
| Supercarrier | 240 | Same |

### Buddy movement and combat

**Slot 5, mounted gun.** The near soldier `75_04` died at update 8567.
Gunny acquired the elevated `36_06` at 8702, versus 8870 with awareness
alone disabled. With aim yield disabled he still acquired at 8702.
Acquiring the enemy and clearing the player's aim are separate decisions.

The sightline measure uses the existing [camera test](../runtime/Companions.hpp)
on the actor's feet with a 5.5-unit limit. It estimates intersection with a
standing body. It does not check occlusion every tick, account for all poses
or count bullets stopped. The delayed burst ended before the long overlaps.
Assuming 30 updates per second, 143 samples span about 4.8 seconds.

| Replay | Enhanced | Aim yield disabled |
| ---|---:|---:|
| Slot 1, hold aim, longest alignment in 245 updates | 142 | 185 through the end |
| Slot 3, sustained fire, total aligned in 330 | 28 | 54 |
| Slot 5, delayed burst, longest alignment in first 410 | 140 | 140 |
| Same burst, longest alignment in 840 | 143 | 448 through the end |
| Same 840, total aligned | 420 | 632 |

In the long run, requests at 8725 and 8947 expired at 8773 and 8995.
Gunny stayed in rifle behavior with no walk. Requests at 9049 and 9145
were followed by BuddyFollow walks at 9058 and 9170. He travelled 8.9
units but ended 1.4 from where he started. An earlier burst produced
only eight consecutive aligned samples at most. Shot timing matters.
The existing sidestep helps, but granting it is an unreliable success metric.
On foot, slot 1 logged 15 redirects for two grants. A redirect counter
counts hook calls, which can repeat during a single request.

**Keep the fast turn.** In an older Guadalcanal crossfire save, Enhanced
turned Gunny at 12266–12280. With and without the awareness turn he
selected `70_04` at 12308 and the player ended at 79 health. The broad
comparison selected it earlier at 12278 and ended at 69. In current slot 3
without input the player ended at 53 with Enhanced or with recovery alone
disabled, versus 43 with the buddy group disabled. Sustained fire ended
at 53 in both the Enhanced and broad runs. A faster acquisition or a
stationary ally alone is a poor quality measure.

**Keep the doorway and ramp handling.** In the quick save Gunny travelled
13.2 units and finished 2.3 from the player. The buddy group disabled gave
21.5 and 1.9, and the broad comparison gave 31.7 and 10.6. These are path
length and final separation, not proof of where a doorway was crossed.
In slot 1 Harrison left his initial ramp cell after 34 updates, including
with the buddy group disabled. Avoid changing follow distances globally.

### Escort timing and other friendlies

Slot 2 started with Harrison already pinned on the scripted approach.
At update 31945 Enhanced changed his local steering goal after the second
failed progress check. His position first differed at 31948. He left the
cell at 31967 versus 32039 with only recovery disabled. His first walk
ended at 32240 versus 32315. The same pair of cave enemies first appeared
75 updates earlier, before either replay moved the player.

| Same input within each pair | First cave pair | First player damage | Final health | First Keip, Selas and Clemens sample |
| ---|---:|---:|---:|---:|
| Enhanced, normal departure | 32315 | 32382 | 40 | 32786 |
| Recovery disabled | 32390 | 32528 | 60 | 32776 |
| Enhanced, depart 75 updates earlier | 32315 | 32382 | 30 | 32705 |
| Recovery disabled | 32390 | 32528 | 50 | 32704 |

The normal Enhanced repeat matched throughout. Disabling the buddy group
also preserved the normal Enhanced outcome. Recovery changes exposure in
these saves. The traces do not prove a difficulty bug or a new spawn rule.
Both groups still appeared in order. Do not delay a trigger by 75 updates,
weaken weapons or roll back the [ramp fix](Navigation.md). Compare future
builds with current Enhanced at both departure times. Record event IDs,
owner, order, count, first damage and health at the same objective as
well as the same elapsed time.

**Ordinary allies have their own jobs.** Slot 4 itself was in the outro.
Its pre-outro backup allowed neutral, held fire and sweeping fire tests.
Gunny had follow disabled throughout the sweep but acquired enemies and
changed targets. For all three inputs the broad comparison matched
decision, position, living-count and player pose samples. The sweep ended
before the movie. On the Midnight Raid boat, scripted Gunny aligned with
the camera for 57 samples. A forced sidestep here could break the ride.
Team code `0x0104`, a name such as Gunny, and proximity are insufficient
to authorize a follow or shooting-lane adjustment.

### Enemies, cover and vehicles

- **Stalled distant walk.** In five slot 5 Enhanced windows the only live
  soldier with at least 60 consecutive walking samples and under 0.2 units
  of total travel during that walk was `NPC_Rifle_Create36_HG07_06`.
  In the 840-update run the blocked-ground flag stayed set, the soldier
  remained at the same position to 0.001 and the global retry count reached
  six. He had no selected target. The elevated `36_06` was a different
  soldier. In both neutral and early-fire controls, turning off just recovery
  produced an 8.57-unit position change from 8631 to 8632 and cleared the
  flag. The earlier [ground investigation](EnemyGround.md) isolated missing
  collision in compartment 27. This run did not reload the compartment or
  demonstrate a progression block.
- **Target lifetime.** Across 166 positive-health soldier records grouped by
  actor address and script identity within each of the 28 Enhanced windows,
  no selected AI target resolved to another recorded soldier with zero
  health at sample time. These are repeated observations across saves.
  The check excludes unresolvable targets, intra-update transitions and
  remembered reports. The near enemy's death and subsequent reacquisition
  do not justify clearing all threat memory on death.
- **Hearing.** In the older Fall schoolhouse pair, the right rifleman died
  at 539 with or without the minimum. The left one changed state at 539
  in both. With the minimum, he turned and started walking at 657. Without
  it he started walking at 539. The same aim without fire left both idle.
  Retain the [four-unit minimum](Behavior.md) and the guest's choice of
  reaction. Turning a report into an automatic attack would change stealth.
- **Cover.** Across the 28 Enhanced windows the [clearance filter](../runtime/CoverClearance.hpp)
  checked 198 candidates and vetoed none. No checks ran in the long slot 5
  window. Gunny's scripted active and pending fields were populated even
  while rifle and follow behaviors ran. Those fields alone exclude the
  extra clearance check. This says nothing about the number of guest cover
  candidates, their protection or whether the rock is authored as cover.
  Trace original candidate availability, score and rejection reason before
  adjusting any weights. Preserve forced cover and occupied points.
- **Vehicles.** In an older Fall hotel replay, the arrival correction logged
  one arrival and subsequent tank aim calls. With only the arrival correction
  disabled, both counters stayed zero. Both ended at nine player health.
  Aim calls do not prove firing or damage. Keep the named event guard.
  A universal distance tolerance could complete an unrelated script early.

## Reproduced edge cases before the fixes

These use synthetic big-endian memory, including intentionally inconsistent
transitions. They show which branches accept an input. They do not establish
that the guest normally schedules that combination.

| Probe | Result at `6b320f2` |
| ---|---|
| Idle, clear view after dwell | Both on-foot aim and mounted sight reserve a step. Both decline active cover, a queued behavior and a nearer live soldier. |
| Add a walk, movement cookie, scripted target or another zone owner individually | On foot still reserves, mounted declines. |
| Set forced cover or a cover claim without making it current, or set the buddy's health to zero | Both still reserve. |
| A nearer zero-health soldier is still on the actor list | Suppresses the request just like a live soldier. This is a guest actor test, separate from visual body copies. |
| Change state 0.1 seconds after reserving | New wall, occupant, reload, expired request or recycled identity prevent redirection. A disabled cell, loss of network, floor raised four units, cover, script target, queued behavior, cleared enable bit or zero health still allow it. The enable-bit probe bypasses the normal disable callback. |
| Repeat the same move call | Redirects again while the reservation is valid. A guest retry may require this. |
| Suspended obstacle 0.75–1.5 units above the floor | The lower sweep clears. A torso sweep at 0.95 catches it. Both reject a full wall and pass an empty segment and high lintel. |
| Type 6 sound report | `investigating` tests the high byte. It rejects a distant walk for flags 0, 1 and malformed 2, but allows it for 0x01000000. [Awareness](../runtime/CompanionAwareness.hpp) validates the entire word as 0 or 1. |

Two additional local stress probes held a walking fixture against a sealed
wall for 720 updates and filled all eight [observation slots](../runtime/Avoidance.hpp).
The first requested six retries without steering. It held the obstacle and
walk state fixed rather than running the guest's retry routine. A ninth
distinct observation evicted a live reservation in the second. We did not
see nine active companions in play. Instrument eviction before increasing
capacity or changing the save format.

The [earlier turn notes](CompanionAwareness.md) describe a foot-only
investigation filter. Current `playing` also recognizes a validated mounted
camera. The early slot 5 burst logged two declined investigations. Investigating
a sound, turning in place and selecting a target are distinct operations.

## Original proposals across missions

1. **Check who owns the movement twice.** At scoring and again before
   redirecting, require a live, enabled player-owned follower, a valid session,
   the same actor identity and the expected order. Validate both camera modes.
   Allow the guest's own transition into the expected retreat. Cancel on a
   competing walk, forced or claimed cover, scripted target, queued order,
   loss of network, death, menu, cutscene, player takeover or new epoch.
   Use actual behavior and order ownership. Treating every nonzero script
   field as a veto would also disable normal support. Drop only Enhanced's
   reservation. Leave the guest's callback, movement and timers intact.
2. **Measure whether the buddy moved.** Separate requests, walk starts,
   displacement, lane clearance and expiry in the counters. Make repeats of
   one request idempotent. Keep a short attempt limit, apply the full cooldown
   after real movement and permit at most one retry at a normal rifle break
   while the same visible obstruction persists. Prefer the clear side that
   stays out of aim. Preserve active bursts, existing targets, teammate
   collision, nearby enemies and script priority. If neither side is safe,
   keep the current behavior. No forced prone, arbitrary cover or teleport.
3. **Classify a stall before steering.** Distinguish loaded ground, an
   actor blocking the way, a closed route, known missing ground and unknown
   geometry. For confirmed unloaded ground, stop proposing local detours.
   Recheck on streaming changes or a bounded timer. Resume through the
   original path search once support and links are valid. Preserve failure
   events and deadlines. Test approaching and withdrawing, reload during
   the wait, and an objective dependent on that actor. Never wait indefinitely
   for a region the player cannot reach until the actor progresses.
4. **Use one clearance check for optional movement.** At handoff validate
   the connected cells, endpoint height, current occupancy and the segment
   at the lower body and torso. Respect scale, slope and posture. Ignore
   visual copies. Exclude a dead actor only after confirming it no longer
   participates in gameplay collision. Skip the optional move on ambiguous
   data. Keep guest collision, hitboxes and path costs unchanged.
5. **Validate the same report before different reactions.** Accept either
   legitimate network flag. Check source identity, freshness, finite position
   and the slot's owner. Pass malformed records back to the original logic.
   Let a credible sound suggest a direction. Leave sight, attack choice,
   hearing thresholds, suppressed weapons and scripted alerts with their
   existing owners.

### Release checks for each change

Ship one independently switchable rule at a time. Compare against current
Enhanced and the same build with just that rule disabled. Require matching
controls, no skipped or duplicate objective callbacks, no new large jumps,
no stranded escort and no changes to neutral, ride or forced sequences.
Check both the order of events and time from the preceding player action.
Investigate any change in damage, ammunition, mission result or encounter
activation independently of improved movement. Retest both discs, script
cancellation, save reload, doors, stairs, sloped floors and a blocked escape.
Record p95 frame cost on a normal build before enabling any extra queries.
This audit did not time the instrumented builds for release decisions.

## Reproduction

Run from the repository root. The [behavior tests](../tests/behavior.cpp)
exercise 2,160 combinations of listener type, projectile, volume and hearing
range, plus all 279,936 seven-event sequences over three area IDs and their
exits against a stack model. The [movement diagnostic](../tests/navigation.cpp)
asserts the updated guards on both camera modes and prints each result.

```sh
python3 -m unittest discover -s tests -v
mkdir -p .build
c++ -std=c++17 -O1 -g -fsanitize=address,undefined tests/navigation.cpp -o .build/ai-audit
.build/ai-audit ai-audit
```

The game replays require the matching private states. Slot numbers can
change. Match by logical update and scene. Offsets below are inclusive
pad injection times relative to the start. The recorded pad sample changes
one update later. Leave inputs neutral outside the specified intervals.

| Scene | Start | Updates | Input variants |
| ---|---:|---:|---|
| Quick, doorway | 15454 | 330 | Left stick (0, −1) at +3–69 |
| 1, Harrison ramp | 30842 | 245 | Neutral or aim from +64 |
| 2, Harrison charge | 31908 | 935 | Left stick (0.95, −0.30) at +799–849 then (1, 0) at +850–891. Repeat 75 updates earlier. |
| 3, bulldozer | 24467 | 330 | Neutral or fire from +3 |
| 4, pre-outro backup | 25514 | 235 or 329 | Neutral or fire from +3 for short runs. For 329 hold fire from +0 and [sweep](Validation.md#mission-win-and-movie-handoff). |
| 5, mounted gun | 8532 | 365 | Neutral or fire +3–31 |
| 5, delayed fire | 8532 | 410 or 840 | Fire +31–60 or +31–66. Extend the latter for the long pair. |
| Archived Guadalcanal crossfire | 12232 | 300 | Neutral |
| Archived Fall schoolhouse | 505 | 160 | Look down at 75% +5–10, with and without firing +30–31 |
| Archived Fall hotel | 13256 | 370 | Neutral |

The nine other inputs are the registered windows above. The ordinary
campaign runner exposes aggregate hashes. To repeat the actor-level
diagnosis, sample [AI state](AILayout.md) and the camera at each campaign
sample, key by address and script identity, and start a new interval on
identity change, a missing update or death. Compare movement and selected
targets alongside the counters. Keep local data out of Git.
