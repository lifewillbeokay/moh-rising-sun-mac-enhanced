# Native 60 campaign checks

[The paired replay tool](../scripts/native60_flow.py) checks selected mission
scripts and objective transitions. It runs Enhanced in Performance timing
and Native 60 with Direct rendering, no interpolation, 1× resolution, no
audio output, and separate temporary user directories. A video field is
1,001/60,000 of a second at either update rate. Each pair starts from the
same trusted local state and uses the same field clock for controls.

[The observer](../runtime/Native60Flow.hpp) reads the game's root script
states and a named Singapore POW counter. It only runs in profiled
controller replays. The game still handles movement, objectives, death,
reloading and exits. The observer cannot advance a script or write game
memory. Use the [separate timing runs](Native60.md) for performance numbers
because the script scan adds overhead.

## Running a pair

Prepare the local installation and register checkpoints using the
[performance guide](Performance.md). Names below are examples. Use the
mission number in campaign order, including the boat as mission 2.

```sh
python3 -m unittest discover -s tests -p test_native60_flow.py -v
python3 scripts/native60_flow.py 1 flow-walk --checkpoint deck-combat
python3 scripts/native60_flow.py 5 flow-bridge --checkpoint charge
python3 scripts/native60_flow.py 6 flow-sampan --checkpoint singapore
python3 scripts/native60_flow.py 6 flow-rescue --checkpoint first-pow
python3 scripts/native60_flow.py 9 flow-carrier --checkpoint carrier
python3 scripts/native60_flow.py 4 sweep --checkpoint final-gun
python3 scripts/native60_flow.py 4 flow-death --checkpoint final-gun
```

To review existing logs, replace `--checkpoint NAME` with two paths to
`boot.log`, control first. Keep the logs and states in `.build/`. Logs
from different saves can have the same level and script states, so use
the registered checkpoint runner for a controlled comparison.

Each run needs a continuous sequence of field records and script changes,
the right mission and timing mode, and ordered evidence for its route.
The checker ignores extra fields recorded while the host saves its final
screenshot. Independent actors may take different decisions, and a passing
route can finish at different times. Inspect the reported field numbers
when evaluating timing. These checkpoints sample campaign behavior. They
do not establish that a complete playthrough or every branch is identical.

## Campaign samples

The opening checkpoints use `flow-walk` with the forward stick held at
75% from field 20 until 660. Singapore uses `flow-sampan` with no input.
For the carrier, `flow-carrier` follows the
first passage and turns across the crew encounter. The table gives the
observed fields for each required step in execution order. Repeated events
on the same field are grouped. These measurements span development builds.
The ramp and death fixes reuse controls recorded on the same checkpoint
before the fixes. The table covers individual script steps, with at most
four fields of difference across the nine opening samples.

| Mission | Milestones | Performance | Native 60 |
| --- | --- | --- | --- |
| Day of Infamy | Reach the deck, receive the gun prompt | 69, 109 | 67, 108 |
| Pearl Harbor | Spray, boat ambience, Oklahoma sequence | 46, 134, 474 | 44, 133, 473 |
| Fall of the Philippines | Three aircraft pass | 281, 345, 353 | 280, 344, 352 |
| Midnight Raid | Burke and Gunny speak, Gunny moves, two landing paths activate | 43, 209, 361, 485 | 41, 207, 358, 483 |
| Pistol Pete | Pickups activate, five swamp riflemen spawn | 27, 161 | 24, 158 |
| Singapore Sling | Sampan arrives | 918 | 916 |
| In Search of Yamashita’s Gold | First infantry pair appears | 135 | 131 |
| A Bridge on the River Kwai | Two ambush cues and the corresponding foxhole covers | 186, 262, 490, 504 | 185, 258, 489, 501 |
| Supercarrier Sabotage | First lower-deck crew encounter activates | 189 | 185 |

In Gold the two cover points changed at 139 and 245 in Performance and at
65 in Native 60. The spawn occurred in both runs. Individual AI decisions
remain variable.

## Targeted regressions

- **Pistol Pete**. Start from Harrison's stalled approach to the third gun.
  Wait until field 1,598 and move to the doorway. The test requires charge
  placement, escort progression, removal of the charge, and Harrison's
  bridge trigger. A broken turn produced none of those four events. After
  the [navigation fix](Navigation.md) the control reached them at 784,
  1,210, 1,212, 1,744 and Native 60 at 780, 1,202, 1,203, 1,715.
- **Singapore Sling**. Approach the first prisoner, turn, then walk into
  rescue range and retreat. No gunfire or Use input. Both prisoner scripts
  must change state in order and the POW counter must advance exactly once,
  from zero to one, and stay there. The control reached these milestones
  at 218, 350 and 352, and Native 60 at 216, 348 and 349.
- **Guadalcanal victory**. Start on the mounted gun at the end of Midnight
  Raid. The sweep uses the existing gun replay. Check the enemy group death
  trigger, followed within two fields by victory and level exit. Timing must
  leave Native 60 for the outro and the win must persist. The control saw
  group death at 668 and victory at 670. Two Native 60 candidates missed
  the group kill within 2,220 fields with the fixed sweep. A separate
  private test began with the same sweep and then aimed at individual
  soldiers. That reached group death at 1,538 and exited at 1,539 with
  native timing disabled. This confirms the handoff can work. The fixed
  sweep remains a combat discrepancy.
- **Guadalcanal death**. Remain idle on the same gun. Require active play,
  death, a reload, a new gameplay clock in the same mission and sustained
  updates after re-entry. Native timing must remain off throughout the
  handoff, including the gap between the death timer and the exit flag.
  Death occurred at 2,690 in Performance and 3,024 in Native 60. Play
  resumed at 3,056 and 3,389 respectively. The two handoffs took 366 and
  365 fields. In Native 60 the timer cleared at 3,203 and the exit flag
  appeared at 3,205. A one-field guard had leaked a native update in this
  gap. With the two-field guard native timing stayed off until play resumed.
