# Enhanced world collision layouts

[WorldLayout.hpp](../runtime/WorldLayout.hpp) describes the GR8E69 revision 0
records used by [scenery sweeps](../runtime/Scenery.hpp) and
[static prop checks](../runtime/StaticProps.hpp). It builds on the player
scene prefix, AI packed triples and script matrix rows. The layout types
supply sizes and offsets only. All reads still use big-endian `play::Memory`.
Addresses occupy four bytes. Byte gaps skip fields outside these queries.

## Sources and checks

The references below use [kyleckroeger's pinned fork][revision]. The program
counters identify independent checks in the local translated game.

| Reference | Observed guest layout |
| --- | --- |
| [Scene][scene], [static object][prop] | The scene's world and first static pointers are at `+0x18` and `+0x24`. The static visitor reads the head at `0x80147a2c` and follows `+0x48` at `0x80147a68`. The type-zero world volume at `+0x13c` and collision ID at `+0x20c` match `0x800a6330` and `0x800a8d38`. |
| [Live box][box] | At `0x8013cbcc` through `0x8013cc24`, three half lengths precede three basis rows and a center. Each row spans 16 bytes. The query reads XYZ and validates all 80 bytes. |
| [World object][world], [volume][volume], [list][list] | `0x800c6b10` returns the embedded volume at `+0xd0`. The subvolume count and list sentinel are at world offsets `+0xd4` and `+0xe4`. Each list link holds two addresses and one object pointer. |
| [Subvolume][object], [collision database][cdb] | `0x80073ab0` and `0x80073ae0` read the lower and upper bounds at `+16` and `+32`. The packed box inside a leaf uses 12-byte rows. The group count, pointer array and signed group mark match `0x8007458c`, `0x8007459c` and `0x800745a8`. |
| [Surface lookup][surface], [triangle selection][triangles] | `0x8005cdfc` and `0x8005ce10` through `0x8005ce1c` establish count, 12-byte stride, table pointer and pass-through bit. A triangle's signed flags and unsigned surface index share one big-endian word. |

## Guard behavior

The static check needs only `0x210` bytes of the shared
[static object](../runtime/ScriptLayout.hpp). The world, subvolume and
database checks keep their previous minimum lengths of 240, 44 and 56 bytes.
The database's leading word must still equal 14. Its original meaning is
unresolved. The two vtable addresses and traversal budgets remain local
to these hooks.

The variable-length group and leaf headers exclude the trailing pointer
arrays. Each count is checked against the remaining budget before sizing
or reading the array. The query leaves guest visit marks unchanged.
Malformed geometry stops a new detour. Only confirmed obstacles can veto
a cover candidate.

The [scenery](../tests/scenery.cpp) and [prop](../tests/props.cpp) fixtures
use numeric guest offsets. They check nonzero surface indices, a truncated
pointer array, the selected volume slot and exact MEM1 boundaries. Run them
with the navigation and cover callers using

```sh
python3 -m unittest tests.test_scenery tests.test_props tests.test_navigation \
    tests.test_cover_clearance tests.test_probes tests.test_progression -v
```

The translated continuation cases require a locally built module. The
fixtures use synthetic geometry and do not launch a mission.

[revision]: https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963
[scene]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Scene.h
[prop]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/StaticObject.h
[box]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Box.h
[world]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/WorldObject.h
[volume]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/WorldVolume.h
[list]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/DwiContainers.h
[object]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CDBObject.h
[cdb]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CDB.h
[surface]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/surfacetype.cpp#L55-L60
[triangles]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/geometry/cdbobject.cpp#L148-L190

## Escort collision

The [collision and contact records](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Volume.h#L10-L60)
use the same 16-byte depth prefix as the [AI checks](AILayout.md). The
escort hook needs 32 bytes through the contact pointer and 48 bytes
through each contact's next link. The [fixture](../tests/progression.cpp)
rejects a truncated contact and a second link, accepts a collision ending
at the last byte of MEM1 and exercises the translated collision exit.

The [script-side tank](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/BSGameObjects.h#L76-L91)
holds an observer at `+0xe4`. Its subject is the scene node at `+0xf8`.
The same fixture compares the Enhanced lookup against the game's
`BSGO_Tank::GetSceneNode` at `0x8012ba0c`. The level-specific variables
and checkpoint property payloads still depend on the mission script.

## Integrated replay check

The signed Enhanced app passed a muted fresh boot. A separate offscreen
check compared 151 updates from each of nine mission checkpoints at 16:9
with Direct rendering and Adaptive motion. All 1,359 updates matched the
previous gameplay traces across all 19 recorded fields. The Pearl Harbor
boat used neutral input. The other eight used the registered action
sequence. These are short windows. The contact, event and path network
edge cases above have dedicated fixtures.
