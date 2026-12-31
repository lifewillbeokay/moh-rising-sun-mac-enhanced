# Collision on irregular props

In Enhanced single player, the generator in Midnight Raid on Guadalcanal
and the Kate and Zero wings, propellers and tail assemblies in Supercarrier
Sabotage have large empty spaces inside their original collision boxes.
The original boxes still identify potential contacts. Enhanced refines
those contacts only for these seven static models.

## Which objects qualify

The GR8E69 reader checks the level, live object and script, original
volume, transform, model name, active groups and primitive tables. The
object must be a stationary `TweakableExplodingMech` with one visible
part. The reader obtains the current object each time so a script swap
or state load cannot leave an old mesh in use.

The bridge gate, roadblock, cargo net, deck hatch and other barriers
keep their original collisions. So do unidentified or moving objects,
transitions, Classic, co-op and multiplayer. The hook leaves the
original object, script, broad-phase list and contact allocator intact.

## Projectiles

After the game reports a box hit, Enhanced intersects the projectile
segment with the part's visible triangles. A clear gap lets the scene
consider later targets. A solid hit supplies the nearest point, normal
and depth before the game compares obstacles. The original game handles
damage, effects and script events.

Only supported triangle strips are read. Malformed data, unsupported
draw commands, excessive counts, empty geometry or unexpected contact
records leave the original result intact. The smoke log reports completed
checks, gaps and solid hits under `[prop-shots]`.

## Movement and obstacle avoidance

A player capsule and a soldier sphere need a stable solid surface to
slide against. For each of the seven parts, Enhanced uses a handful of
overlapping boxes that follow the object's orientation. The generator
base, for example, leaves an open corner below the exhaust. The boxes
are constrained to the original volume. The model and the original
half lengths must match before using these shapes.

A player or soldier contact keeps the game's radius and prediction
margin. If no piece touches the actor, the scene drops that contact.
Otherwise the deepest contact supplies the surface point, outward
normal and separation. The game still performs its original response
and contact cleanup. The smoke log reports these as `[prop-movement]`.

[Obstacle avoidance](ObstacleAvoidance.md) uses the same pieces for
path sweeps and cover checks. A soldier can step away from an initial
overlap, but moving away from one box cannot excuse stepping into a
different one. Ordinary scenery retains its original sweep.

## Validation

Run `python3 -m unittest discover -s tests -p 'test_prop*.py' -v`.
Synthetic fixtures include hidden groups, swapped scripts, invalid indices,
corner and seam hits, both collision orders and original contact cleanup.
With a local translated module the tests also run the game's scene sweep
with a competing obstacle in front of and behind the prop.

Local probes paired the original and Enhanced routines on saved objects.
All 71 audited gap rays cleared in both orders. Separate probes verified
70 solid hits, 70 clear gaps and 80 unchanged barrier results. Another
140 scene tests covered obstacle order, continuing through a gap and
segments that begin inside the box.

Muted Native 60 checkpoint replays used `flow-walk` in Midnight Raid on
Guadalcanal and `flow-carrier` in Supercarrier Sabotage. The mission
markers matched the original build. These are short mission-flow checks.
The geometry probes above test the individual objects directly.

The same probes passed with ordinary and mounted projectile pools.
Two extra local replays used a test-only stick track for 450 fields,
alternating ten fields of fire with ten at rest after field 65. At the
Guadalcanal mounted gun, aim moved from yaw −124.4°, pitch 1.5° to
−126°, 0.5°. Five box contacts cleared gaps and six reached solid
surfaces. On the carrier, the track moved from 101° to 98° at pitch
0.15°. There were 142 gaps and 29 solid contacts. These counts refer
to collision tests, not distinct shots or enemy kills.

### Movement checks

The tests include a standing player, a soldier, escape from overlap,
floor and side normals, a hidden prop, rotated aircraft pieces and
both orders of the original contact allocator and destructor.

Local checks used 63 campaign snapshots with 470 distinct prop
placements. Of 15,812 translated collision probes, 14,758 used the
original fallback. The approved props had 214 box hits in empty
space, 564 solid contacts and 276 original misses. All 592 approach
probes on the bridge gate, roadblock, cargo net and deck hatch still
blocked. Path and cover checks cleared the generator corner and the
Zero tail gap while retaining all four barriers.

Across 129 observations of the approved models, every one of the
74,865 nondegenerate triangles fit entirely inside at least one
movement box. These boxes conservatively cover the solid surfaces.
A narrow opening that admits a bullet can still stop an actor.

A separate muted gameplay test placed the player at (76.99, 110.31,
−3.16) in a disposable Guadalcanal session and steered toward (74.73,
113.11), then (73, 113.2). The original box stopped the player at
x = 76.02. With the new contact handler, the player entered the empty
corner and stopped against the base at x = 74.71. This was a controlled
placement test. The campaign replays used normal checkpoint positions.

### Mission flow

Before and after the changes, local muted, offscreen replays used Direct,
Native 60, 1× resolution, 2× MSAA, 16:9, Performance timing and the same
checkpoint and seed per pair. Seven missions used `flow-walk` for 900
fields each. Singapore Sling used `flow-sampan` for 1,000 fields and
Supercarrier Sabotage used `flow-carrier` for 900. All nine matched on
initial state, all 28 milestone fields and the 137 recorded script
changes. These windows sample mission progression across both discs.
They do not cover every encounter or a complete playthrough.

The combined build also repeated the two mounted-fire checks. Counts
can vary with the firing sequence. This run recorded five gap contacts
and six solid contacts on Guadalcanal, and 154 gaps and 29 solid
contacts on the carrier.
