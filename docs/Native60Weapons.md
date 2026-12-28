# Native 60 weapon timing and recoil

A muzzle flash consumes random numbers from the same generator as horizontal
recoil and helmet deflection. With a four-field flash, the original weapon
update rolls the angle on the shot and again after two, four and six fields.
The last roll expires the flash. At one field per update the same isolated
shot used six rolls instead of four. That changed later combat rolls even
with the same initial seed and the same number of bullets.

In active Native 60 solo play, Enhanced lets the original shot run, holds
the last flash angle for one field, then lets the game roll and advance
the flash by two fields. Pairing is limited to the player's selected
weapon and the regular selected-weapon update for each soldier. A change
of weapon or actor, a restore or a gap in the updates breaks a pending
pair. The game controls flash expiry, recoil strength, helmet probability
and damage. No seeds or damage values are overwritten during gameplay.

The deck firefight also exposed a second source of extra random draws.
In one replay, 419 of 426 soldier flash calls came from the regular
`BeginUpdate` call returning to `0x800bd934`. The other seven came from
`SetCurrentWeapon`. Only the first path qualifies. It must match a live
soldier pool record and the selected weapon slot. A scripted flash that
starts without a shot gets its first roll immediately and advances by two
fields. Calls from weapon switches, secondary weapons and duplicate
updates on the same tick keep the original behavior.

The ARM64 JIT can follow a call while compiling its caller. Enhanced
therefore keeps both the `CWeapon::Update` chunk and the `MathFunRandomReal`
chunk on static dispatch. The adjustment is limited to the flash call at
`0x8014c208`. Other users of the random function run unchanged.

## Reproduce the comparison

Run `python3 -m unittest discover -s tests -p test_native60_weapons.py -v`.
The synthetic tests cover hand and mounted cooldowns, reloads, missed
retraces, invalid memory, restores and unrelated calls. They interleave
all 64 soldier slots and check reuse, repeated updates and weapon changes.
With the local US game module built, the second test runs translated
GR8E69 routines against synthetic records. It checks soldier shot and
scripted flash expiry, ammo and final random state before running the
player comparison. It skips when the module is absent.

Each weapon gets the same 3,072 starting seeds in three runs. The reference
updates every two video fields. Both one-field runs use the Enhanced
cooldown correction. Only one pairs the flash updates. Each trial lasts
360 fields starting on the first shot.

- The hand weapon uses a 20-round clip and a five-field refire interval.
  Its measured reload takes 202 fields from the last round to the next shot.
  Aligning on the first shot yields 24 rounds here. A live test that starts
  on the trigger press can still be waiting for that last shot at field 360.
- The mounted gun starts with 13 rounds, refills to 50 and uses a two-field
  refire interval. It fires 89 times. Mounted camera shake is tested
  separately in [gameplay clocks](Native60Systems.md).
- The fixture runs the translated weapon update and cooldown addition.
  It supplies successful shots and models the reload script. On foot,
  it calls `FireMyWeapon` once per shot and runs the recoil portion of
  `AttemptUpdateFacing` once per physics field. The test uses synthetic
  yaw and pitch kicks of 0.025 and 0.030 radians and a recovery scale of 1.
- Each shot gets a fixed contact. Head, limb and torso contacts have equal
  counts across trials. The soldier collision code scales a base damage
  of 12 and runs its original helmet roll. The fixture gives every head
  contact a fresh helmet, a threshold of 40 on the inclusive 0–100 roll,
  and a damage scale of 0.25 on successful ejection. It stops at the
  damage event before the mission script runs.

## Results

Each run covered 347,136 contacts. With pairing enabled, **all 6,144 trials**
matched the reference on shot fields, pre-shot yaw and pitch, damage per
contact, final aim, helmet saves and final random state.

| Measurement | Reference and paired Native 60 | Native 60 without pairing |
| --- | ---: | ---: |
| Hand weapon mean final yaw, radians | 0.000603 | 0.000771 |
| Hand weapon final yaw standard deviation, radians | 0.035435 | 0.035685 |
| Hand weapon trials differing by over 1° | 0 | 2,153 |
| Hand weapon trials with different total damage | 0 | 2,465 |
| Mounted trials with different total damage | 0 | 2,744 |
| Hand weapon mean damage per contact | 14.441 | 14.423 |
| Mounted mean damage per contact | 14.443 | 14.436 |

Mean damage was similar even before pairing. The improvement is that
individual outcomes agree under controlled conditions. The test isolates
one consumer of the random stream. It does not simulate aiming at a
moving enemy, projectile flight, other actors drawing random numbers or
mission logic. Live kills and objective timing can still vary.
