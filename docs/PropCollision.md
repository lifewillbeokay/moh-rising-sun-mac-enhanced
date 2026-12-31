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
