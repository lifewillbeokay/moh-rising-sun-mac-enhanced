# Turning toward incoming fire

[Guadalcanal baseline](FieldAI.md) records two ways an idle follower can
face away during combat. Both saves already contain working hearing and
targeting. The missing step is a turn after hearing a credible shooter.

- In slot 4 at update 12232, `70_02` is 175° behind Gunny and 11.36 units
  away. Gunny's highest-ranked threat is gunfire from that rifleman. He
  received the report before the save. At 12255 and 12264 Enhanced
  declines walks that would take him beyond the player's follow zone.
  Disabling the older follow changes restores the walk and the turn,
  but leaves the player with ten fewer health points at 12412. The
  initial delay before 12255 also occurs with those changes disabled.
- In slot 5, firing the mounted gun at 8563–8592 kills `75_04` at 8566.
  At 8653, Gunny hears `36_06` at 28.95 units, 178° behind him. A type 1
  report sourced by Gunny ranks higher (2.50 versus 2.07), giving no
  useful direction to the shooter. The walk filter also runs with a validated mounted camera. It can
  decline a distant walk while leaving a turn available.

The [game's noise handler][noise] checks hearing and team before creating
a type 6 report. It passes the source's walkable-network membership in
the word called `directed` in the reconstructed layout. The word is 1 for
the first rifleman and 0 for the elevated second one. Both are valid for
a turn in place. [Initial scoring][score] caps the second report's base
score at 2 and adds a distance term. The [evaluation step][decay] removes 0.01 per update. Enhanced estimates
the initial score from the current distance and ignores a report if it
has lost over 0.45. This approximates 45 AI updates while stationary.
Movement can change that estimate. Enhanced leaves the scores intact.

## What changes

[CompanionAwareness.hpp](../runtime/CompanionAwareness.hpp) runs at the
[soldier's animation update][soldier]. It checks the active player-owned
BuddyFollow zone and the idle alert state. After leaving cover in slot 5
the animation name stays `AI/HitsDeaths/HitReactions` for several seconds.
A second case admits that state only with the completion flag set and the
idle or forward-facing path callback active. Movement, cover, a pending turn,
scripted behavior, remembered targets and combat take priority. The
player may be on foot or on a mounted weapon.

The normal choice is the highest-ranked report already delivered to the
buddy. Only a type 1 report sourced by that buddy within two units permits
checking secondary gunfire reports. A living enemy soldier must still
have this buddy as a visible target, and be within two units of the
reported position. This limits stale sounds from moving shooters. The
reported point must fit the buddy's existing sight-list range.

Enhanced supplies the **heard position** to the [path callback][turn].
The game limits the turn to 12° per update at 30 Hz and clears the
request. Enhanced stops requesting once the bearing is within 5°.
The game's own sight checks, target selection, firing and pathfinding still
run. There is no new target lock, path order or persistent host state.

Two public projects informed these boundaries. [KisakBlack's Call of Duty
Black Ops reconstruction][cod] checks high-priority scripted targets and
skips candidates the actor knows nothing about. [OpenMoHAA][mohaa] checks
whether the actor is idle or curious before acting on a sound and retains
the sound origin. Rising Sun supplies its own report, eligibility rules
and animation callback.

## Muted replay results

The baseline and candidate runs covered the same 301 samples per scene.
All ten logs confirmed muted game audio, with identical button, stick and
pressure readings in each group. The body angle measures the horizontal
difference between Gunny's forward direction and the shooter. The game
also uses an animated look matrix for sight. A small body angle alone
cannot establish visibility.

| Slot 4, neutral input | Baseline | Turn toward report |
| --- | ---: | ---: |
| First within 50° of `70_02` | 12323 | 12278 |
| First target `70_04` | 12308 | 12308 |
| `70_04` reaches zero health | 12339 | 12338 |
| Player health at 12532, from 89 | 79 | 79 |

Gunny ignored the stale report at load. He started turning at 12266
after a fresh report and the hit reaction. His body faced the shooter
45 updates sooner. The first target and time to acquisition were unchanged.
The order of subsequent engagements can differ.

| Slot 5, mounted burst | Baseline | Turn toward report |
| --- | ---: | ---: |
| `75_04` reaches zero health | 8566 | 8566 |
| Body angle to `36_06` at 8673 | 178° | 0° |
| First selects `36_06` | None by 8832 | 8696 |
| Player health at 8832 | 89 | 89 |

The original combat logic later selected cover and turned Gunny away
while retaining `36_06`. The helper stops once the game owns a target.

Four alternatives informed this choice.

- Turning immediately on the old report at load acquired `70_04` at
  12292. The enemy lived until 12408 and the player finished at 69
  health. Requiring recent evidence avoided that extra hit.

- An idle-alert-only turn stopping within 20° first acquired `70_04` at
  12295 and left the player at 49 health. It missed the completed hit
  reaction in slot 5.
- Limiting that version to reports about one second old, stopping within
  45°, made no requests in either replay. In slot 4, by the time the
  fresh reports arrived, the game had started its own turning animation.
- Stopping within 45° of the shot left 59 health in slot 4 and acquired
  `70_04` at 12297. In slot 5, allowing a completed hit reaction with the
  short report window and that same tolerance first acquired `36_06`
  at 8830. Facing the sound more closely helped in slot 5. The combat results describe these checkpoints only.

## Checks

Run `python3 -m unittest discover -s tests -p test_navigation.py`. Synthetic cases compare
all guest memory before and after the hook. The only permitted changes
are the three position components and the pending flag. When the local
game module is available the test also follows the translated soldier
call and checks both path callbacks for turn limits and flag consumption.

Replay copies as described in [FieldAI](FieldAI.md#reproduction-and-next-tests).
Use `RISING_SUN_ORIGINAL_AWARENESS=1` for a matched comparison while keeping
other Enhanced follow improvements enabled. A profiling run emits
`[awareness]` for each request. Check actual facing and target changes in
the AI samples independently of that log.

[noise]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIThreats.cpp#L245-L318
[decay]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIThreats.cpp#L68-L76
[score]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIThreats.cpp#L143-L177
[soldier]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L549-L558
[turn]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L251-L275
[cod]: https://github.com/SwagSoftware/KisakBlack/blob/c2091160254ae56a16a296a0b2d49492362286d2/src/game/actor_threat.cpp#L196-L232
[mohaa]: https://github.com/openmoh/openmohaa/blob/main/code/fgame/actor.cpp#L8876-L8938

## Validating an investigation and a turn

The walk filter and the turn share the same checks for a used slot owned
by this listener, a valid network word, finite coordinates and score, a
recent report and a live enemy soldier still linked to the source script.
If validation fails, Enhanced leaves the original walk decision alone.
The two actions have different timing. The guest issues a sound event
before it sets the reacted flag. A walk can be considered during that
event. A turn requires a reacted primary report and the existing attack
and visibility checks. Neither action writes a target or changes hearing.

In muted offscreen replays at 1×, the [audit](AIAudit.md) crossfire, ramp
with aim, early mounted burst and long delayed burst matched the baseline
for 1,750 updates. The comparison covered controls, script state changes,
player pose and health, actor samples and living counts. Synthetic cases
cover both valid network values, malformed words, stale and detached
sources, mismatched owners and nonfinite data.
