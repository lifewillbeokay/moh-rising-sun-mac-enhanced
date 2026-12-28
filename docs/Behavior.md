# Enhanced campaign AI

[Behavior.hpp](../runtime/Behavior.hpp) runs on the game CPU thread in
single-player missions on GR8E69 revision 0. It complements the
[navigation fixes](Navigation.md). Classic, multiplayer, lockstep, host
calls and direct dispatch debugging bypass the changes. The matching
source, disc data and translated game module stay unchanged.

## 4. Delayed hearing

The original game stores a threat for each soldier immediately. It also
passes a pointer to a shared threat to a five-tick timer. A second noise
can overwrite the first one before scripts receive either event.

At the accepted timer's ownership check, Enhanced gives sound events 48
and 49 from `PropagateSoundToMe` a private copy of the threat. The original
timer still selects the earlier duplicate. Its normal reference counting
keeps the copy alive across the script queue and releases it on cancellation
or completion. A source object can disappear while the sound waits.
Enhanced checks the source's queue identity at delivery and again before
script execution. A stale source becomes null while the position survives.

The 32-byte event payload holds the source identity in the threat's final
padding word. A marker in the allocated block's unused free-list link
disappears on release. If the pool layout fails validation or at least
64 of the 128 blocks are busy, registration keeps the original shared
pointer. The profile counts these fallbacks. The timer change leaves
immediate threat ranking and listener selection to the game.

### Nearby gunfire

Some idle riflemen have a hearing distance of one unit. With a Thompson
noise multiplier of three, the original game discards a shot just three
units away, before it creates a threat or starts a timer.

Enhanced sets a four-unit minimum effective range for enemy soldiers
hearing the single player's unsuppressed gunfire. It checks the
`FireBullet` and `MakeNoise` callers, weapon holder, projectile type
and noise value. The Welrod, Sten, flares, tools, unknown bullet types,
NPC fire and other noises keep their original behavior. Zero hearing
and longer ranges are preserved. At `0x800f4294` only the return value
for this sound changes. The original test still requires a distance
strictly below the effective range, including height. Hearing a shot
doesn't force a target, turn or attack.

An isolated replay of slot 5 in Fall of the Philippines used the same
starting view and six updates of downward stick input, then tapped fire
at update 535. The left rifleman was about 3.62 units from the player.
With the minimum disabled he had no gunshot threat and ran for cover.
With it enabled he recorded the player's position at update 538, reacted
at 539 and faced the player by 582 before later taking cover. The right
rifleman died at 539 in both runs. With the same aim and no shot, both
stayed idle. A nine-round burst also made the left rifleman turn.
These checks used an offscreen test build with virtual pad input and
read-only logging of health, threats, position and facing.

## 5. Mounted machine gunners

In the hostile player loop of `ShouldILeaveMMG`, the original five-unit
test measured the distance from the world origin. Enhanced measures the
length of the same three-dimensional offset the game uses for direction.
The original comparison excludes exactly five units. The gunner still
uses the original cone, target, claim, forced-post, rear-hit and timer logic.

## 6. Overlapping buddy zones

The most recently entered active area wins. An exit removes the newest
entry with that ID. A duplicate entry needs a matching exit, and an
unmatched exit leaves other active areas alone. This affects the AI
buddy query only. Scripts still decide when to teleport.

The original query reads the active ID at offset `0x38`. Only enter and
exit use the count at `0x3c`. Mixed overlaps encode a tag, six previous
four-bit IDs and the current depth there. Single-area runs use the ordinary
count. IDs outside 1–15 and more than seven entries fall back to the
original count and last ID. Reconstructing the behavior clears both fields.
Checkpoint restores carry both the zone history and queued sound records
in guest RAM. Older checkpoints cannot recover history already lost.

## 7. Hotel tank in Fall of the Philippines

### Arrival and target selection

The tank finishes its route less than two units from its destination.
The town-square marker is 29.30 units from the endpoint, just inside
the 30-unit search range. In a local slot 4 checkpoint the tank stopped
1.80 units short, leaving the marker 31.09 units away. Classic also
missed the marker in this state and after restarting the final approach.
Placing the Classic tank at the endpoint let it acquire the marker.

Enhanced handles only the registered `AO_Location_Target_Town_Square_JPN`
location when `AO_Mech_JPN_Tank_Church` has stopped and cleared its path.
At `0x800db800`, the caller at `0x800db678` identifies a location search.
If the tank is strictly within two units of its destination and the marker
is outside the current radius but within 30 units of the destination,
Enhanced allows two extra units for this one distance check. The original
code still tests the viewing angle and line of sight from the actual turret.
The position, saved range, actor searches and firing logic stay unchanged.

### Turret aim

The enemy tank can select a fixed point in the town square. The game
sets both aim positions for that point and clears the actor pointer.
`CAITankObject::Update` then checks for an actor and skips copying either
position to the turret. The turret can keep aiming at a previous position.

Enhanced handles only `AO_Mech_JPN_Tank_Church` when it has selected
`AO_Location_Target_Town_Square_JPN`. After `UpdateStatus` at
`0x800de51c`, a valid location goes through the game's flag check at
`0x800de540` and both original position copies. No target is assigned
by the hook. The game still controls sight, target changes and firing.

The earlier aim test placed the tank at the endpoint, so it exercised
the position copies without testing early arrival. In a separate search
facing the player at the gate, the game acquired the player and produced
identical aim with the aim correction on and off.

### Slot 4 replay

Two offscreen runs loaded a copy of the same US Disc 1 checkpoint with
the player already on the rooftop gun. Both used neutral input and the
aim correction. Only the arrival correction varied. Over updates
13256–13665 the original search selected no target and neither weapon
fired. With the correction the tank selected the marker at update 13270,
fired its machine gun and detonated shells 3.12 and 2.68 units from the
marker. It never selected the player. Player health remained at nine
in both runs. These results come from read-only weapon and explosion
logging. The packaged build also recorded one arrival adjustment and
subsequent marker aim updates. The checkpoint starts after the drive
into the square.

## Soldier capacity

In the Burma temple battle, a reinforcement can displace a soldier who
still belongs to an active wave. The mission can then request another
replacement almost immediately. Allies and soldiers waiting for cleanup
also count toward the limit.

[SoldierCapacity.hpp](../runtime/SoldierCapacity.hpp) gives solo levels
that request 15 soldiers room for 20. The game still decides when to
spawn or remove actors. Its original creation queue, removal priorities,
mission timers and per-actor threat histories stay in place. The extra
space can still fill up.

### Level setup and saves

Three allocations must agree before the original creator can admit a
sixteenth soldier.

- The animation factory reserves five more soldier objects.
- The grenade response list registers every soldier, even outside of
  grenade combat. The original allocator gets space for 20 nodes and
  the list constructor links all 20.
- Soldiers, tanks and animated objects share a script allocator. Its
  capacity rises from 25 to 30 to preserve the room available for other
  objects. Both passes that measure the script memory, the allocator
  setup and the start of the next pool must agree.

Enhanced checks the completed allocations before raising the active
limit. No change is written to the level resource. A restored state keeps
its own allocations. A quick restart reuses that storage, even when
the old script allocator still counts actors during sizing. A full mission
load creates the new pools. Classic and multiplayer retain original setup.

### Burma replay

The muted offscreen comparison started from a copy of a Disc 2 state,
reloaded the mission checkpoint and used a local test route to move the
player to the temple. Both runs mounted the gun and used the same aiming
routine. Targets diverged as reinforcements arrived.

| Measurement | Original capacity | Expanded capacity |
| --- | ---: | ---: |
| Peak soldier slots in use | 15 | 18 |
| Peak pending creations | 14 | 0 |
| Short-lived enemy identities | 708 | 0 |
| Mounted shots | 725 | 725 |
| Credited kills | 22 | 28 |
| Player hits taken | 0 | 1 |
| Main objectives completed at the end | 5 | 5 |
| Mission clock at victory | 112707 | 112707 |

A short-lived identity appeared for fewer than seven updates and
disappeared with health remaining. This counts rapid replacements in
the simulation. It does not measure the number of visible flashes.
The gun sequence, plane, bomb and blast also triggered at the same game
clock values. Tanaka and the rescued prisoner remained present until
the end of the expanded replay. A second expanded run mounted the gun
without firing and reached victory at the same clock value. Individual
combat outcomes can change.

A separate stress replay queued four requests with 17 slots occupied.
At both 30 and 60 updates per second, three soldiers filled the remaining
slots and the game queued the fourth. The queue drained and the soldier,
response and shared script pools passed allocation and free-list checks.

### Capacity checks

Run `python3 -m unittest discover -s tests -p 'test_soldier_capacity.py' -v`.
The [fixture](../tests/soldier_capacity.cpp) covers the setup calls, short
allocations, mode guards and both generations of save states.

The local replay checks used copies of private states. A full reload of each
of the nine solo missions produced 20 soldier slots, 20 response nodes and
30 shared script records. Checks of the first 225–252 sampled updates per
mission found no inconsistent links, allocation counts or out-of-range
accesses. These are opening checks only. Separate direct restores and
quick restarts preserved the original 15-slot capacity in an older Burma
state and 20 in a new state saved with 17 slots occupied.

## Verification

Run `python3 -m unittest discover -s tests -p 'test_behavior.py' -v`.
The [fixture](../tests/behavior.cpp) uses synthetic guest records. With a
local game module, it also runs the translated calls with each change
disabled and enabled. It supplies square root, cosine and game state,
and inspects the arguments at entry to the script interpreter. For tank
visibility it supplies the view direction and environment ray results
while the translated code makes the range, cone and occlusion decisions.

| Controlled case | Original | Enhanced |
| --- | --- | --- |
| Unsuppressed shot at 3.62 units, base range 1 and volume 3 | Reject | Reach team check |
| Same shot at 4 units, or Sten at 3.62 units | Reject | Reject |
| Listeners A and B hear X=2 and X=32, respectively | Both get the last position | A gets 2 and B gets 32 in both orders |
| Player one unit behind a gun at Y=3, then Y=103 | Leave, then stay | Leave in both locations |
| Player behind the gun at distances 4.99, 5 and 5.01 far from the origin | Stay at all three | Leave only at 4.99 |
| Enter 1, enter 2, exit 2 | Query reports 2 | Query reports 1 |
| Hotel tank stopped 1.8 units short, clear view, marker 31 units away and 29.2 from endpoint | Reject | Accept |
| Same geometry with blocked view or turret facing away | Reject | Reject |
| Tank still moving, exactly two units short, or marker beyond 30 units from endpoint and tank | Reject | Reject |
| Hotel tank with attack flag and town square marker | Keep stale aim | Copy both aim positions |
| Same marker without attack flag | Keep previous aim | Keep previous aim |
| Player or allied soldier selected with attack flag | Track actor | Track actor |

A separate local test used the [original Guadalcanal
probe](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/docs/research/mac-port-pathing.md#overlapping-buddy-zones-on-guadalcanal)
with the compiled Enhanced enter and exit hooks. It used the original
point-in-trigger and buddy query routines and the US Disc 1 geometry.
Backtracking through 326–222, 339–340, 2640–2639 and 2502–2639 restored
IDs 1, 2, 9 and 10 respectively. All four original returns reported
an exited ID. These checks establish script inputs and area queries.
A visible change in guard movement or a specific scripted warp depends
on the mission.

For comparisons, start a fresh mission with one switch at a time. Existing
snapshots still validate their sources and mixed overlaps still unwind.

```sh
RISING_SUN_ORIGINAL_HEARING=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_GUNFIRE=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_GUNNER=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_ZONES=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_TANK_ARRIVAL=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_TANK_AIM=1 ./scripts/run.sh
```

[Checkpoint replays](Performance.md) print a `[behavior]` line at shutdown.
`snapshots` counts accepted private sound copies, `fallbacks` counts failed
allocations and `staleSources` counts cleared source pointers. `distances`
counts corrected range checks and `overlaps` counts entries into mixed
zones. `gunfire` counts listener range adjustments, including listeners
still too far away. `tankArrivals` counts adjusted location checks before
the sight tests. `tankAims` counts updates routed through the hotel marker
aim check. Neither counts shots. A zero counter gives no coverage for that branch.

The local 145-second boot test reached the first mission after saving to
a disposable card and exercised keyboard, mouse and virtual gamepad input.
Eleven checkpoint replays covered scenes in all nine missions. Deck explosion
and deck gun used neutral input. Deck combat, boat, Fall, Midnight, Pistol
Pete, Singapore, Kwai, Gold and Supercarrier replayed movement, turning and
the right trigger. These windows recorded 306 private sound copies and zero
pool fallbacks. None reached a stale source, a gunner range check or a mixed
buddy entry. The controlled cases above cover those paths separately.

## Mission progression

[Progression.hpp](../runtime/Progression.hpp) handles three single-player
cases in the US revision. The hooks check the level, trigger addresses,
names and active script objects. The game still executes the mission scripts.

### Fall of the Philippines

- **Town square gates.** The objective counts seven deaths. Enhanced filters
  repeated notifications for the six infantry triggers and the enemy tank.
  A small record in the unused tail of the objective class's name buffer is
  keyed to the script instance and its queue identity. It travels with instant
  states. An in-game checkpoint retains the original remaining count and starts
  a fresh notification history. If a gate appears late, only its missing open
  message is queued. A subsequent relock takes precedence. An old instant state
  with closed gates and no evidence of when they closed is left alone.
  Pressing Use at a locked gate with the objective still active shows a
  three-second rooftop reminder when **Input hints** is enabled.
- **Allied tank.** When a player checkpoint has been consumed but the escort
  is still waiting there, the next idle message pump can retry just that
  tank's resume message. The route and waiting state must agree. Checkpoint 9
  has no matching player trigger and remains a scripted stop. A single shallow
  contact alongside the middle of the moving hull can slide past. Front and
  multiple contacts keep their normal collision response. During path travel,
  the tank's own start and stop events keep the tracks in sync with its speed.

### Singapore Sling

At the first interrogation doorway and on the rooftop, shots could count
as hits while the guards ignored the damage. A direct hit on either waiting
guard now starts that encounter's usual fight. Both guards leave the
interrogation and the game processes the shot once. Misses and ordinary
detection keep their existing behavior. Approach each prisoner for rescue
credit. The third prisoner has a separate closet encounter.

The two hotel kitchen doors use an original in-game save format that stores
only changed transform components. Enhanced decodes them against the map's
original transform, settles a partial swing to the nearer endpoint, and
reinitializes interaction handlers if they disagree with the result. The game
then rebuilds the orientation and collision bounds. Locked and relocking
states are excluded. This runs on in-game checkpoint load. Loading an
instant state does not run that serializer.

### Validation and comparisons

Run `python3 -m unittest discover -s tests -p test_progression.py -v`.
The fixture checks the production hooks, including disabled settings and
unrelated game modes. A local game module enables translated return checks.
Use one comparison switch per fresh run.

```sh
RISING_SUN_ORIGINAL_GATES=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_ESCORT=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_KITCHEN=1 ./scripts/run.sh
RISING_SUN_ORIGINAL_INTERROGATION=1 ./scripts/run.sh
```

Muted, offscreen slot 1 checks used a copy of a Singapore Sling instant
state on Disc 1 with Direct, 1× resolution, 16:9 and Performance timing.
Slot numbers refer to local test states. The fix pairs each set of named
guards with its own waiting interrogation script.

- From the hall, stop just short of the doorway. Fire one suppressed
  pistol shot at either guard in separate runs. Each took 10 damage
  (17 to 7), the other targeted the player and the stats gained one
  shot and one hit. The rescue count stayed at zero. Disabling only
  the fix counted the same hit but left both guards at 17 health.
- Walk up to the prisoner after a body shot, a lethal shot or no shot.
  The game displayed “POW Rescued” and counted one rescue. The same
  approach worked with repeated Use presses and with no Use input.
  In the matched runs the prisoner's prompt activated at update 33838
  and the objective at 33906 regardless of the earlier guard alert.
- Repeat with a miss, with no shot, and by walking through the doorway
  before firing. Only the last case started combat, through the normal
  doorway trigger. All three logged `interrogation=0`.

Muted rooftop checks used a later slot 2 state with the first POW rescued.
Fire once without moving, then reload, strafe right and fire at the other
guard. In each run the hit took the intended guard from 17 health to zero
and the other targeted the player. Each shot added one hit and left the
rescue count at one. Walking up to the prisoner after firing advanced the
count to two after either shot and on an approach without firing. A miss
and a no-input replay both logged `interrogation=0`. In a delayed shot
test, the second guard still took damage after the first spotted the player.
The later slot 3 state near Tanaka already had all three rescues credited.

Controlled local checks ran the translated game routines against copies of
Philippines and Singapore gameplay memory. The gate test delayed the second
gate's creation until after seven death messages, then sent a relock.
Checkpoint tests removed the tank's notification at stops 5 through 8 and
compared both normal arrival orders. Injected side and front contacts tested
travel, stopping and track changes. The hotel test passed closed, open and
partly rotated doors through the in-game serializer, then activated the
restored closed doors. These checks isolate failure conditions. They do not
establish how often a normal playthrough encounters them.

### Day of Infamy kitchen fires

The two fires by the cook start with 999 health and ignore extinguisher
hits during his scripted sequence. The cook takes the tool, releases the
protection at action 18 and later clears two fires and a separate damage
volume. Losing the unlock alone does not prevent the scripted removals.

[Progression.hpp](../runtime/Progression.hpp) observes the cook's actual
handoff message and subsequent cleanup actions. Only after the normal
message queue drains can Enhanced send a missing removal to the corresponding
active fire (thread 2, message 43) or disable the remaining damage volume
(thread 1, message 52). The original script executes the handler. Other
fires, optional rescues and the cook's approach and animation waits stay intact.

A receipt keyed to the handoff script and its queue identity occupies unused
padding after the Action_Message class name. An instant state carries it with
the guest queue. Recovery requires an observed handoff and a matching cleanup
stage. It cannot infer missing progress in older snapshots or advance a cook
who never reaches cleanup. Set `RISING_SUN_ORIGINAL_COOK=1` to compare.

The progression tests cover partial completion, queue draining, thread
registration, reset and instant-state rewind. In an isolated copy of the
ship checkpoint, the original script handlers accepted two targeted repairs
after we withheld the first removal and damage shutdown. The remaining
fire entered its removal state, damage became inactive and the ordinary
fire retained its health. Particle, sound and destruction effects were
stubbed. A spontaneous soft lock was not reproduced in a full playthrough.
