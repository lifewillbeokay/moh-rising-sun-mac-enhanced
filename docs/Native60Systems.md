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
- **Scripted checks.** `BSSchedule::Update` counts calls. Target checks run
  every seven calls and corpse searches every 29. At one field per update
  this would double the frequency. Enhanced uses the script timer just
  before it advances to run those schedules once per two elapsed fields.
  A two-field update always advances them, even after a missed retrace.
  The game still handles all registrations, checks and events. Target
  acquisition, range and position checks continue to run every update.
  The adjustment stops when leaving gameplay or winning the mission.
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
a wheel wrap and the scene collision schedule. A separate test runs the
script update through all eleven built-in schedules for 120 updates at a
time. It counts target and corpse callbacks after each update at both
rates and with a mix of one-field and two-field updates. The tests stub
external callbacks and use an empty scene for the collision schedule.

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
