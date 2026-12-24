# Enhanced hit credit, accuracy and medals

In solo campaign play, an enemy hit can trigger damage and still go missing
from the player's accuracy statistics. The [original collision
handler](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/src/scene/SoldierBulletHit.cpp#L75-L140)
uses a quarter-second timer on the soldier to group shotgun pellets. While
it runs, even another shooter's hit can join the group. At expiry, a stale
count can suppress a later shell or give several credits for one shell.

## What Enhanced changes

[Scoring.hpp](../runtime/Scoring.hpp) intervenes after the soldier has
received event 40. An eligible ordinary player projectile keeps its own
hit credit. A player shotgun shell earns one credit per eligible enemy,
even if its pellets arrive in a different order or span a timer change.
The first qualifying pellet supplies the location. Another soldier can
earn a separate entry for the same shell.

The game still handles aim, collision detection, damage, script events
and reactions for every pellet. It also retains the original player,
mounted-weapon and enemy-team checks. The same hit and location setters
feed the results screen, mission totals and medal logic. The game still
rounds accuracy down to a whole percentage, applies the mission's star
thresholds and requires gold in all three categories. Existing medals
stay earned. Previously completed missions are never rescored.

This applies to Enhanced on GR8E69 revision 0. Classic, multiplayer,
lockstep, host calls and direct boundary debugging bypass these hooks.
For an original-behavior comparison, set
`RISING_SUN_ORIGINAL_HIT_CREDIT=1` before launching `./scripts/run.sh`.

## How a shell is tracked

* In the ordinary projectile factory, the first player pellet's allocation
  serial identifies the shell. Later pellets inherit it from the preceding
  projectile in the same `CWeapon::FireBullet` loop. The factory clears
  each 448-byte projectile on reuse. The three words after the trail pointer
  at offsets `0x1b4–0x1bf` hold the serial and a 64-bit set of soldier slots.
* On the first contact with a soldier, mark its slot on all live pellets of
  that shell and shooter. The record survives destruction of the first
  pellet and travels with guest RAM through quick saves. Reusing a soldier
  slot clears its bit. An unrecognized pool, an out-of-range slot or an
  untagged shell already in flight at upgrade keeps the original decision.
* The host checks the factory return and the last virtual AI lookup
  before the credit test. Only a changed decision redirects execution to
  the original hit setter or the subsequent effects. No change to the
  translated module, ARM64 routing or profile layout is necessary.

## Validation

Run `python3 -m unittest discover -s tests -p 'test_scoring.py' -v`.
The [fixture](../tests/scoring.cpp) exercises mixed shooters, overlapping
shells, multiple targets, slot reuse, restore and the session guards.
With a local game module, it runs the translated collision handler after
the event, then the hit and location setters, rating, medal and cumulative
statistics routines. The fixture supplies contacts, level tuning and
objective counts. It checks both sides of the cutoffs, a missing bonus,
the exact hits-taken limit, an existing medal and repeated totals.

A separate local comparison used the [original two-disc
probes](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/docs/research/mac-port-hit-credit.md).
A disposable harness ran all 57 cases with the compiled Enhanced hooks,
the original PowerPC weapon loop and projectile pool, and synthetic
projectile initialization and contacts. It checked event 40, screen
values, star ratings, in-memory medal flags and the cumulative totals.

| Controlled contact sequence | Original | Enhanced |
| --- | --- | --- |
| Player hits Gunny's target 100 ms after an ally pellet | 74/100, silver | 75/100, gold |
| Two shells on one enemy, timer lands at exactly zero | 84/100, silver | 85/100, gold |
| Three pellets arrive while the timer is negative | 75/100, unearned gold | 73/100, silver |
| Four-shot control with one lost player hit | 2/4 | 3/4 |

These checks establish credit once contact reaches a soldier. They do
not measure how often the conditions arise during play. The controlled
medal tests use in-memory profiles, without a memory-card round trip.

The packaged app passed a 145-second isolated boot through Day of Infamy
with keyboard, mouse and virtual gamepad inputs. Eleven checkpoint windows
across nine missions ran at 29.96–29.98 FPS. Deck explosion and deck gun
used neutral controls. Deck combat, boat, Fall, Midnight, Pistol Pete,
Singapore, Kwai, Gold and Supercarrier used the movement, turn and fire
sequence. None of those short windows reached the enemy scoring gate.

A disposable replay build with additional input and logging exercised
Fall of the Philippines and Midnight Raid on Guadalcanal. Turning right
and firing the rifle from the boat in Midnight Raid produced one enemy
contact and one credited hit in five shots. The hook left that ordinary
hit unchanged. The player shotgun and overlapping hits were exercised
in the controlled tests above.

For diagnostics, the profile log's `[scoring]` line counts tagged shells,
eligible contacts, restored credits, suppressed duplicate credits and
untracked shotgun contacts. The verified campaign levels configure 15
soldier slots apiece. The implementation supports up to 64.
