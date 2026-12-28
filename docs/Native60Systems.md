# Native 60 gameplay clocks

One field means one GameCube video retrace, about 16.68 ms for US GR8E69.
At full speed the original game normally updates every two fields. Native
60 can update every field. A logical update ID counts calls, while elapsed
fields measure game time. Both remain available to the game.

## Changes in Enhanced

The adjustments in `runtime/Native60Systems.hpp` run only during active
single-player Native 60 gameplay. They use the game's existing clocks and
add no state to saves.

- **AI decisions.** `CBehavior::Update` adds elapsed fields, evaluates when
  the total is *greater than* the threshold, then resets the counter. With
  two-field updates, thresholds 10 and 60 become 12 and 62 fields. A raw
  one-field update would evaluate after 11 or 61 fields. At the frequency
  return (`0x800e2898`), Enhanced defers that early comparison by one field.
  This includes buddy follow and weapon scoring. Forced state changes bypass
  the query. A threshold of 1 still evaluates every two fields.
- **Threat memory.** `CAIThreatEvaluation::Update` subtracts 0.01 from
  each score per call regardless of the supplied time. That makes soldiers
  forget a report twice as quickly at 60 Hz. At `0x800f3ad4` Enhanced
  lets the original decay run once per pair of fields, using the script
  clock after it advances. This applies only to the soldier's own list.
  New threats, reactions and script events still run immediately.
- **Scripted checks.** `BSSchedule::Update` counts calls. Single-player
  target acquisition tests up to five registrations per call, so raw
  one-field updates double the number of sight checks and opportunities
  to request a reaction. Target checks run every seven calls and corpse
  searches every 29. Enhanced uses the script timer just before it advances
  to run these three schedules once per two elapsed fields. A two-field
  update always advances them, even after a missed retrace. The game owns
  the queue, visibility tests and random reaction delays. Proximity,
  range and position checks continue to run every update.
- **Ramp recovery.** A [narrower turn](Navigation.md#pistol-pete-ramp-regression)
  lets a soldier finish a sidestep when an intermediate one-field position
  pushes the original turn outside the navigation polygon.
- **Mounted camera shake.** A mounted weapon samples random camera offsets
  once in each player update. At one field per update, Enhanced holds the
  last offsets between two-field boundaries and gives the original shake
  function both fields on the next boundary. This preserves the impulse
  cadence and fade time. The script timer has already advanced when the
  camera runs. Two-field updates pass through unchanged. The on-foot
  camera already runs in one-field physics slices and stays unchanged.
- **Air steering.** `CPlayerObject::BeginUpdate` adds a horizontal steering
  impulse each time it runs in the air. On a one-field update, Enhanced
  halves both axis contributions at `0x800af480` before the game caps the
  resulting speed. Ground movement, ladder movement, forced movement,
  vertical jump impulse and collision handling retain their original paths.

## Clocks checked without retiming

- The AI filter advances in seconds using elapsed fields divided by 60.
  Enhanced navigation and follower recovery use this clock. The filter
  also retains the distinct update ID for each call.
- In muted River Kwai replays, one soldier fired six fields apart
  within bursts at both rates. Burst starts and lengths varied. Across
  the local combat and route probes, 126 observations of the soldier's
  fired flag all showed shoot mode 1 after the shot. The automatic
  player cadence correction stays limited to player weapons. These
  observations cannot identify the pre-shot mode of a scripted shot.
- Animated objects pass elapsed fields divided by 60 to pose evaluation.
  Material and mesh updates use a unique update ID to avoid duplicate
  work within one update. Reusing the same ID for adjacent native frames
  could suppress animation.
- Scene physics limits ordinary motion to one-field slices and gives
  projectile collision checks the complete update interval. Two native
  calls produce the same total interval as a two-field call. Moving
  obstacles and projectiles can be sampled at different instants.
- The script timer wheel visits every whole field crossed. For example, a
  timer due on field 121 can now run on 121 instead of waiting until 122.
  The script event pump also has more opportunities to run. A direct
  script read of `GetCurrentFrameNumber` still returns the logical ID.
  The short aim and tank probes did not observe that built-in being called.

## Verification and limits

Run `python3 -m unittest discover -s tests -p test_native60_systems.py -v`.
The guard tests use synthetic records. With a locally built US game module,
the translated tests also run the original comparison and movement code,
the AI filter clock, the call up to pose evaluation, a script timer across
a wheel wrap and the scene collision schedule. The scene schedule uses
an empty scene. A separate translated projectile case moves a synthetic
bullet through its local and world collision segments, checks the swept
bounds and repeats the move at a fractional contact time. The projectile
reaches a test plane at field 5.75 at steady and mixed rates. The test
supplies the plane intersection. It does not simulate damage or ricochets.

The translated threat loop clears a score of 2 on field 402 at both
reference and corrected rates. Raw one-field updates clear it on field
201. A mixed run that jumps from 401 to 403 clears it on 403. A second
test runs all eleven built-in schedules for 120 updates at each rate.
Eight guards share five sight checks per batch. Stubbed sight results
let the eighth guard acquire a target in the second batch. The original
script code requests the same 12-field reaction delay and removes the
one-shot registration. The test checks rotation, callback counts and the
remaining queue on every update.

In the muted Singapore rescue replay, the first 60 fields gave 150 actual
target search callbacks in both Performance and Native 60. The rescue
counter rose on field 350 and 348 respectively. The next 60 fields gave
133 and 135 callbacks as the number of registered guards changed.

For a steady mounted shake over 60 fields, the translated test counts
60 random values in the reference and 120 with raw one-field updates.
The adjusted path consumes 60 at both steady and mixed rates. The test
uses a fixed value within the requested random range and checks both
output angles and effect timers. Live combat can still change which
random values reach the camera.

In muted local replays, sustained tank fire exercised 277 early decision
comparisons, all deferred. A jump with lateral movement in the aim scene
applied the adjustment on 46 airborne updates and left all 586 grounded
updates unchanged. That jump reached the speed cap immediately. The
translated test separately checks both axes below the cap, where the raw
one-field impulse doubled and the corrected total matched the reference.

These checks cover timing at specific boundaries. They cannot establish
identical AI choices, animation events, projectile hit order or completion
of every mission. Compare objective transitions, movement, firing and
timers over equal elapsed fields in muted campaign runs as well.
