# Obstacle avoidance in Enhanced

These changes extend [campaign navigation](Navigation.md) for single-player
GR8E69 revision 0. They run on the game CPU thread. Classic, disc data,
the translated game module and the save format stay unchanged.

## Four changes

1. **Walk around solid scenery.** A stalled walker compares left and right
   within the current walkable cell. It checks the full sidestep and up to
   0.75 units of the next stride toward the goal. Soldiers sweep both the
   lower body and torso against loaded world triangles and ordinary static
   boxes, including rotated boxes. Both sweeps use the scaled lower sphere's
   width and follow the floor grade. The vertical distance between the two
   current world sphere centers sets the torso offset. The same check runs
   when a buddy picks a sidestep and when the game requests that point.
   Walkable slopes and pass-through surfaces stay available.
   If neither side clears, the original route and retry remain in control.
2. **Give squadmates room.** Check the segment against other actors and
   companions' short-lived destinations. Allow a crowded soldier to move
   away. A companion retry skips the failed side. A recovering walker must
   improve its best distance by more than 0.10 units to reset the stall
   count, up from 0.05 during ordinary movement. A cross-cell retreat
   checks the landing and leaves the route around corners to the game.
3. **Correct two collision distances.** When the high ray misses, the
   lower ray in two-height tests now uses its own segment length. The
   separate downward probe keeps its signed range. If a wall and a prop
   both register, compare their distances on the original segment. This
   prevents applying the wall fraction twice to a prop hit.
4. **Check room at cover.** When an allied or enemy soldier chooses new
   cover autonomously, check the adjusted position before ranking it.
   Side peeks need torso and standing clearance. Upward peeks need torso
   room so the soldier can crouch behind low cover. Only a confirmed
   obstruction vetoes the point. Forced cover, scripts and occupied
   positions retain the original rules.

These checks approximate the soldier with spheres. Moving vehicles,
weapon tips, limbs and other animated parts can still overlap scenery.

## Regression checks

Run from the project root after a local build. The translated probe and
cover search checks use the local game module when available.

```sh
for suite in navigation scenery props probes cover_clearance; do
    python3 -m unittest discover -s tests -p "test_${suite}.py" -v || exit 1
done
```

The fixtures cover mirrored barriers at 30 and 60 Hz, corners, gaps between
cells, crowded starts, reservations, failed retries, floor probes, overlapping
wall and prop hits, low cover, adjusted soldier sizes and scripted choices.
A raised panel test exercises both the first step and the return leg. A
second test changes the floor grade, body height and shoulder clearance.
Set `RISING_SUN_ORIGINAL_TORSO=1` to compare against lower-body sweeps alone.
For a comparison, launch with `RISING_SUN_ORIGINAL_PROBES=1` or
`RISING_SUN_ORIGINAL_COVER_CLEARANCE=1` to disable that adjustment.
The smoke log's `[collision]` line counts lower-ray corrections, mixed-hit
corrections, eligible cover evaluations and rejected evaluations. Repeated
evaluations can refer to one point.

## Local replay evidence

A fresh disposable card reached the main menu. Copies of three Disc 1
saves then ran muted and offscreen. Each had a neutral comparison against
the previous build and a separate 289-update [action run](Performance.md)
starting 12 updates after load. The action moved forward, aimed right and
fired. These slot numbers describe the local saves used for this check.

| Slot | Scene | Neutral updates | Cover checks / rejections, neutral | Checks / rejections, action | Shots fired, action |
| --- | --- | --- | --- | --- | --- |
| 3 | Bulldozer | 25188–26669 | 14 / 0 | 1 / 0 | 3 |
| 4 | Boat | 1461–1910 | 13 / 5 | 13 / 5 | 1 |
| 5 | Boat | 10932–11400 | 0 / 0 | 0 / 0 | 1 |

All 2,401 neutral samples matched on update, map, level, timer, shots,
ammo, pad and field of view. A diagnostic run in slot 4 traced the five
rejections to two enemies evaluating the same obstructed point. Neither
distance correction triggered in these windows. Controlled hits in the
translated routines verified a low-only obstacle at 0.5 and a wall at
0.4 with a prop at either 0.8 or 0.2. The nearest distances were 0.5,
0.4 and 0.2 respectively.

A separate stress test forced stall recovery for 5,478 combinations of
recorded positions and test headings using the three scenes' collision
data. Of 109 previous sidesteps that intersected a solid, 57 found a
clear detour and 52 retained the original movement objective. These
counts describe candidate choices in the stress test. They do not
measure how often soldiers get stuck during play.

## Campaign checks for ground and torso clearance

Ten muted, offscreen comparisons used the [audit inputs](AIAudit.md) for
Pistol Pete, the quick save, both ramp runs, both charge runs, bulldozer
fire, the pre-outro sweep and the short and extended mounted bursts.
The 4,794 paired updates matched the pre-sprint build on sampled script
transitions, player and soldier state, and decision and position hashes.
The mounted runs logged 88 and 165 skipped turns respectively. Path retries
stayed at three and seven. The raised panel and returning floor are synthetic
tests. The mounted replay does not show the missing floor returning.

## Narrow posts in a single navigation cell

A stalled enemy can have space to walk past a post even when a normal
0.65-unit sidestep lands outside the navigation polygon. After two or
three failed progress checks on an ordinary local A* walk, Enhanced can
shorten that step on the rejected side. This requires a confirmed lower
body obstruction within the next 0.75 units and floor, actor and scenery
clearance for both legs through to the goal. The original destination
survives. Links, scripts, attachments and forced cover are excluded.

The narrow-post simulation varies three speeds, three aisle widths, three
post widths, mirrored or symmetric clearance and 30 or 60 updates per
second. The previous steering failed to clear the post before retry in
all 162 cases. The new steering reached the arrival radius within 4.9
seconds in all 162. These are simulated obstacles. In nine on-foot
Singapore Sling probes before the rickshaw, most guards followed scripted
patrols. None of the 81 sampled enemy A* updates reached the two-miss
threshold. The exact reported pole remains unidentified.

Across the positioning and navigation changes, 34 muted Direct replays
at 1× and Performance timing matched the pre-sprint build over 18,030
updates, including player and soldier samples, decision and position
hashes and script transitions. Windows included all nine mission samples
in [the audit](AIAudit.md), doorway and ramp following, both bridge
timings, bulldozer fire, mounted bursts, a sweep through the mission win,
the rickshaw, Guadalcanal and the Singapore foot routes. The longest
foot route started at update 144 and ran 1,015 updates with the following
left-stick inputs (relative start, exclusive end, X, Y), otherwise neutral.

```text
15,160,-1,0.45;161,330,1,0.2;331,366,0,1;367,574,1,-0.08;575,756,0,1;757,880,1,-0.25
```

Both bridge triggers and the observed mission win occurred on the same
updates. The runs sample mission flow and do not cover every branch.
