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
| Simulation and player list | `src/game/mainloop.cpp` and `config/GR8E69/{mainloop,PauseMenu,shell_GameSettings}.json` from the repository root | The loop state and logical frame are separate globals. The player list used in the level check differs from the scene's first player pointer. |
| Current mission, level, shots and timer | `GameSettings.h` | The settings pointer leads to live save data at `+0x31664`. Its stats start at `+0xe0`. The baseline at `+0x31fb8` stays separate. |
| Scene player, camera, facing, movement guards and HUD | `Scene.h`, `PlayerObject.h`, `HeadsUpDisplay.h` | HUD base `+0x1410` plus letterbox state `+0x818` gives player `+0x1c28`. The death timer and look-at gating agree with `src/player/player.cpp`. |
| Controller binding and clip count | `GameSettings.h`, `PlayerWeaponObject.h`, `Weapon.h` | Each binding spans two halfwords. The clip occupies the low half of the ammo word, after reserve ammo. |
| Allocation, type and shooter | `AnimObjectFactory.h`, `BulletFactory.h`, `GameObjectFactory.h`, `IGameObject.h`, `Bullet.h` | A 16-byte record precedes each 448-byte ordinary projectile. The record points to the subobject at `+0x38`. See `docs/Bullets.md` and `src/bullets/bulletfactory.cpp`. |
| Credit gate | `SoldierObject.h`, `CAIObject.h`, `HitByBulletInfo.h` | The soldier points to AI at `+0x15a8`. Team is the first byte at AI `+0x598`. The hit count is signed at event `+0x14`. |

Global addresses come from `config/GR8E69/shell_GameSettings.json`,
`scene_objcreate.json` and `projectilebullet.json`. The soldier pool
starts 16 bytes into the animated-object factory. The ordinary projectile
pool starts 32 bytes into the object referenced by the bullet factory pointer.

## Limits and checks

Each prefix preserves the extent already checked by Enhanced. For example,
the player check covers `0x1e00` bytes of a `0x1f20` allocation and the
hit check covers 24 bytes of a 32-byte event. Opaque regions have no new
interpretation. The last 12 bytes after the projectile trail pointer hold
[Enhanced's existing shot and target bookkeeping](Scoring.md). These
fields have no assigned meaning in the original game. Instruction
addresses, save serialization and the camera's internal layout remain
outside these records.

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
