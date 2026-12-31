# Player and scoring fields on GR8E69 revision 0

[PlayerLayout.hpp](../runtime/PlayerLayout.hpp) describes the guest bytes
used by [Play](../runtime/Play.hpp), its callers in
[Classic.cpp](../runtime/Classic.cpp) and [Scoring](../runtime/Scoring.hpp).
The structs supply compile-time offsets and bounds. All reads and writes
still go through the big-endian memory accessors. Pointers occupy four
bytes. The hooks use masks on 32-bit words for flags and packed fields.

The replay recorder and companion steering read the world-space position
from the last row of the player's [local-to-world matrix](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/PlayerObject.h#L312).
[GetPos](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CMatrix.h#L61-L64)
uses row 3. The separate player position at +0x260 is a different field.

## Evidence

The reference is [kyleckroeger's fork at
`0d49bf5cbf8bfd32357a7289de50552b5c204963`](https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963).
The following paths are relative to that revision. The field names here
describe their use by Enhanced.

| Guest data | Evidence under `include/game/` | Cross-check |
| --- | --- | --- |
| Pause, saving and shell | `PauseMenu.h`, `GameSettings.h` | Loads at `8016c310`, `8016c31c` and `8016c510` distinguish two pause-screen words and a game-flow word. Saving can set inMenu alone. |
| Leaving gameplay | `GameSettings.h` | `GameFlowView` and the loop in `src/game/moh_main.cpp` test the ending word at +8, the byte at +12 and the same-level load word at +16. `src/player/PlayerDeath.cpp` starts the death timer at 180 before the ending word changes. |
| Simulation and player list | `src/game/mainloop.cpp` and `config/GR8E69/{mainloop,PauseMenu,shell_GameSettings}.json` from the repository root | The loop state and logical frame are separate globals. The player list used in the level check differs from the scene's first player pointer. |
| Current mission, level, shots and timer | `GameSettings.h` | The settings pointer leads to live save data at `+0x31664`. Its stats start at `+0xe0`. The baseline at `+0x31fb8` stays separate. |
| Scene player, camera, facing, movement guards and HUD | `Scene.h`, `PlayerObject.h`, `HeadsUpDisplay.h` | HUD base `+0x1410` plus letterbox state `+0x818` gives player `+0x1c28`. The death timer and look-at gating agree with `src/player/player.cpp`. |
| Controller binding and clip count | `GameSettings.h`, `PlayerWeaponObject.h`, `Weapon.h` | Each binding spans two halfwords. The clip occupies the low half of the ammo word, after reserve ammo. |
| Allocation, type and shooter | `AnimObjectFactory.h`, `BulletFactory.h`, `GameObjectFactory.h`, `IGameObject.h`, `Bullet.h` | A 16-byte record precedes each 448-byte ordinary projectile. The record points to the subobject at `+0x38`. See `docs/Bullets.md` and `src/bullets/bulletfactory.cpp`. |
| Hit source, damage and credit | `SoldierObject.h`, `CAIObject.h`, `HitByBulletInfo.h` | The soldier points to AI at `+0x15a8`. Team is the first byte at AI `+0x598`. The hit begins with the source script pointer and float damage at `+4`. The hit count is signed at `+0x14`. |

Global addresses come from `config/GR8E69/shell_GameSettings.json`,
`scene_objcreate.json` and `projectilebullet.json`. The soldier pool
starts 16 bytes into the animated-object factory. The ordinary projectile
pool starts 32 bytes into the object referenced by the bullet factory pointer.
The second projectile pool starts at `+0x60`. The factory sends collision
ID 3 there for mounted fire. Both pools have 64 slots and use the same
record format. Only [prop collision](PropCollision.md) looks up both
pools. Scoring and muzzle checks keep using the ordinary pool.

### Enemy projectile starts

At the ordinary factory return, the projectile's collision class is at
`+0x40`. `CProjectileBullet::Init` sets the current and previous positions
at `+0x50` and `+0x60`, the forward vector at `+0x80` and the transform
translation at `+0xa0`. The world collision line starts with identical
endpoints at `+0x170` and `+0x180`. A local translated factory check and
a live crossfire trace verified those five positions against the caller's
start point. The forward vector can differ slightly because Init normalizes
it again. [Enemy fire checks](ObstacleAvoidance.md#enemy-fire-and-solid-walls)
require all five copies to agree before moving the projectile.

## Limits and checks

Each prefix preserves the extent already checked by Enhanced. For example,
the player check covers `0x1e00` bytes of a `0x1f20` allocation and the
hit check covers 24 bytes of a 32-byte event. Opaque regions have no new
interpretation. The last 12 bytes after the projectile trail pointer hold
[Enhanced's existing shot and target bookkeeping](Scoring.md). These
fields have no assigned meaning in the original game. Instruction
addresses and save serialization remain outside these records.

The player's [embedded camera](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/PlayerObject.h#L439-L441)
starts at `+0x1150`. Within that [camera](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Camera.h#L24-L33)
the local-to-world matrix begins at `+0x50`. The [forward and eye vectors](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/camera/camera.cpp#L83-L93)
occupy rows 1 and 3. [Companion sightlines](../runtime/Companions.hpp)
read those rows and pass the same eye address to the visibility test.
The [translated fixture](../tests/navigation.cpp) gives the rows different
values and compares each component to the original `CCamera::GetForward`
at `0x8012be90` and `CCamera::GetPosition` at `0x8012bdf0`.

The [native accessor](../runtime/Native.hpp) uses the same camera definition
for position, right, forward and up. Each matrix row has four lanes. Only
XYZ goes to the caller. The [native fixture](../tests/native.cpp) seeds
the fourth lane and the word after the destination with different values,
then verifies both remain intact while the two stack copies get the
original padding constant.

The translated factory wrapper at `0x80150154` saves its link register
at `r1 + 12` after reserving eight bytes. The 16-byte stack check includes
the caller's linkage area. The module fixture runs the wrapper with a
synthetic allocation and checks the saved return and restored stack pointer.

[Input fixtures](../tests/enhanced.cpp) supply raw big-endian bytes at
the MEM1 boundary. [Scoring fixtures](../tests/scoring.cpp) build the
pools independently and check both target words and neighboring data.
Run `python3 -m unittest discover -s tests -p test_enhanced.py -v` and
`python3 -m unittest discover -s tests -p test_scoring.py -v`. With the
local GR8E69 module, the latter also exercises translated hit credit,
shot location, ratings, medals and cumulative statistics. These checks
use synthetic inputs without launching a mission.

## Integration check

With the [AI layouts](AILayout.md) in place, the signed Enhanced app
verified both discs and completed a muted fresh boot with 1,256 frames
and 18 captures. Private Fall of the Philippines, Guadalcanal and Pistol
Pete checkpoints each matched 151 action updates against the earlier
baseline using 16:9 Direct and Adaptive. This comparison includes
position, facing, player input, ammo, shots, timer and soldier state.
The replay windows do not establish final medal outcomes.

After switching the camera readers, both original accessors passed the
translated comparison. The camera, companion sightline, collision and
render fixtures passed AddressSanitizer and UndefinedBehaviorSanitizer.
The signed app reached the main menu from a fresh card and repeated the
[nine checkpoint comparison](WorldLayout.md#integrated-replay-check)
with all 1,359 updates matching.
