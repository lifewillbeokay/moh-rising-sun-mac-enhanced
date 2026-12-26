# Enhanced AI memory layout

[AILayout.hpp](../runtime/AILayout.hpp) describes the GR8E69 revision 0
fields that Enhanced reads or writes for navigation, companions, campaign
sampling, behavior, cover and collision probes. The reference is
[kyleckroeger's fork at `0d49bf5`][revision]. The table links to the
specific revision used to compare the existing hooks with the guest ABI.

| Region | Reference | How Enhanced uses it |
| --- | --- | --- |
| AI base | [Object][object], [physics][physics], [targeting][targeting], [target][target], [zone][zone] | Walk the global list, sample position and check the target, state, zone and behaviors. The word at `+0x598` contains team, kind and a 16-bit ID in guest byte order. |
| Movement | [Locomotion][move], [area path][path], [mesh][mesh] | The embedded walk starts at `+0x230`. Navigation also receives a pointer directly to this walk. Mesh nodes, links, BSP trees and branches have separate strides. |
| Soldier AI | [Soldier AI][soldierai], [behavior][behavior], [follow][follow], [scripted][scripted], [cover][cover], [threats][threat] | Follow, scripted and cover behavior objects are embedded. The threat list holds fifteen 64-byte slots. |
| Soldier scene node | [Animated object][anim], [soldier][soldier], [sphere][sphere] | Read scale and the first world radius and second world center. The pointer at `+0x15a8` leads back to the soldier AI. |
| Tank | [Tank AI][tankai], [tank][tank], [static object][static], [traversal][traversal] | The AI and scene node have distinct bases. The tank's path pointer is inside its spline traversal. |
| Collision | [Collision][collision], [checker][checker], [line test][line] | Read world depth and the checker's distance and nearest hit relative to two different stack objects. |

## Limits and evidence

The structures provide compile-time offsets and sizes. Guest addresses occupy
four bytes. All accesses still use the big-endian `play::Memory` helpers.
A gap represents bytes outside the chosen fields, including members the
hook does not use. The game can own additional bytes after each prefix.
For example, the path guard checks through `+0xbb`. Soldier radius and
center checks require `0x1000` and `0x1050` bytes respectively. Requiring the
entire soldier object there would change fallback behavior.

`XYZ` covers only three floats. The fourth word of a guest vector remains
untouched. A mesh link may be aligned to two bytes, so the existing
halfword extraction stays in place. The name `kind` describes the observed
values at `+0x599`. The original name is unknown. The investigation filter
still checks just the high byte of the threat's directed word. The game
stores a word at `0x800f38d8`. Changing that predicate would need a separate
gameplay test. Stack locations, call sites, vtable values, script queues
and the STL network registry remain outside these object descriptions.

Selected instruction checks against the local translated game are
reproducible by guest program counter.

| PC | Evidence |
| --- | --- |
| `0x800dd988`, `0x800dd9b8` | Separate byte reads of kind and team. |
| `0x800dd410` through `0x800dd438` | Rifle, follow, scripted and cover addresses use `+0xc10`, `+0xc68`, `+0xcb0` and `+0xd10`. |
| `0x800bc48c`, `0x800be2e8`, `0x800be2f0` | Soldier AI lookup and the two world spheres at `+0xff0` and `+0x1030`. |
| `0x800eaab0`, `0x800eaabc`, `0x800ec51c` through `0x800ec524` | Walk progress, stall count and crossing fields. |
| `0x800d8c88`, `0x800d8d38`, `0x800d8d7c`, `0x800d8dac` through `0x800d8dbc` | Collision at stack `+0x48`, checker at `+0xc0`, depth at `+0x54` and distances at `+0x128` and `+0x12c`. |

[The navigation fixture](../tests/navigation.cpp) uses literal guest offsets
to check end-of-MEM1 bounds, packed identity bytes, radius fallback and
adjacent words during a progress update. Run the focused checks with

```sh
python3 -m unittest tests.test_navigation tests.test_behavior tests.test_cover_clearance \
    tests.test_probes tests.test_campaign tests.test_enhanced tests.test_scoring -v
```

The translated continuation cases use synthetic inputs and skip when the
local game module is absent. They do not exercise a live mission.

[revision]: https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963
[object]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIObject.h
[physics]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIPhysics.h
[targeting]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAITargeting.h
[target]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAITarget.h
[zone]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIActivityZone.h
[move]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAILocomotion.h
[path]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIAreaPathFinding.h
[mesh]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/AreaPathNode.h
[soldierai]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAISoldierObject.h
[behavior]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CBehavior.h
[follow]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CBuddyFollowBehavior.h
[scripted]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CScriptedBehavior.h
[cover]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CCoverpointBehavior.h
[threat]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIThreatEvaluation.h
[anim]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/AnimObject.h
[soldier]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/SoldierObject.h
[sphere]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Sphere.h
[tankai]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAITankObject.h
[tank]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/TankObject.h
[static]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/StaticObject.h
[traversal]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAISplinePathModule.h
[collision]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Volume.h
[checker]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/MechanicCollisionChecker.h
[line]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIFilter.cpp#L169-L200
