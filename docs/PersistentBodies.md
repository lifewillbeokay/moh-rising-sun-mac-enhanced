# Persistent bodies in Enhanced

**Scope only.** A visual copy of a fallen enemy looks feasible in Direct.
Let the game finish every death, fade, script event and deallocation on its
normal schedule. Draw a frozen copy until its part of the level unloads.
It would have no script, AI, collision, loot, weapons or dynamic shadow.
Players could walk and shoot through it. Keep Classic unchanged.

The evidence below pairs Kyle's pinned reconstruction with instruction
addresses in the local GR8E69 revision 0 translation. This is a static
review. No mission or replay was run. The sequence used by individual
mission scripts and the last visible frame still need measurement.

## Why keeping the soldier alive is risky

| Guest path | Consequence |
| --- | --- |
| [Script status write][death] `0x800fd43c` | [Status][status] variable 11 at AI `+0x618` entering 15 invokes [OnDeath][notify]. Writes of 15 can change collision IDs 13 or 2 to 25. Other soldiers [clear threats][threat] and can send event 458. [Corpse searches][search] accept any nonzero value of variable 11. Neither search results nor health alone identify this transition. |
| [Script fade][fade] → [soldier fade][soldier] `0x800c0d38` | The script supplies duration. The soldier stops moving immediately. For positive durations [fading][manager] starts after half the interval and [weapon removal][weapon] can occur after three quarters. Fade update alone never destroys the object. |
| [Script destruction][destroy] → [delayed path][delay] `0x8012b3e8` | One path marks the node with count 2, invalidates the script queue identity and may fire event 380. [Marking][mark] requests scene removal, which can be [deferred][remove]. The [destructor queue][queue] counts executions independently of rendered frames. |
| [Soldier destruction][release] `0x8012af28` | The wrapper decrements the active count, unlinks the soldier, requests removal, releases its pool slot and destroys the script. [Spawn capacity][capacity] matters. [Pressure relief][pressure] can send event 42 without testing death. |

Changing fade duration, bypassing destruction or increasing the active cap
could change combat or later spawns. There is no verified universal corpse
timer here. Even the point of disappearance needs a trace. [DrawMesh][draw]
passes a fade value to lighting, but the [Enhanced actor shader](../runtime/EaglShader.hpp#L124-L136)
sets vertex alpha to one.

## Proposed first experiment

1. **Identify one death.** Start with ordinary solo campaign enemy soldiers
   (team and kind `0x0204`). Require the observed transition above, reciprocal
   [AI and soldier pointers](../runtime/AILayout.hpp) at `+8` and `+0x15a8`
   and a [validated pool slot](../runtime/Scoring.hpp#L92-L109). Key by
   world epoch, slot and nonzero [allocation serial][serial] at record `+8`.
   Reject changed identities, revived or teleported actors, story sequences,
   attachments, water and unsupported poses. Use bounded big-endian reads only.
2. **Capture before removal.** [Soldier drawing][pose] queues body and optional
   head separately. At `0x800a3ccc`, `r4` points to node, mesh and pass.
   Test whether the call at `0x800a3d60` through return at `0x800a3d64`
   brackets all matching [EAGL packets](../runtime/EaglSkin.hpp#L79-L102)
   under both static translation and [ARM64 dispatch](../runtime/Dispatch.hpp).
   The [skinning buffer][scratch] is [shared][skin]. Its address in `motionOwner`
   cannot identify a soldier. Require a settled pose and every expected pass
   from the same update and world view. Discard incomplete captures.
   Deaths entirely off camera will have no copy.
3. **Hand off once.** Match a destruction mark or direct destroy call for
   that identity to a [successful scene unlink][unlink] (`0x80147364`).
   The unlink can precede final release. Never infer removal from
   culling or a missed draw. Check for an already submitted live draw to
   avoid duplicates. If a visible fade or gap precedes handoff, stop and
   investigate before enabling that case.
4. **Draw independently.** Verify the [EAGL view](RenderLayout.md) against
   the captured pose, then remove the view transform to freeze the pose
   in world space. Own immutable geometry, textures and material state.
   [Frame packet](../apple/EaglScene.mm#L145-L158) offsets expire.
   Rebuild view-relative matrices, lighting and fog for the current camera.
   Start with opaque, depth-tested world draws before particles and weapon
   depth clear. Skip unsupported passes and unverified Adaptive views.
   Restrict this to opt-in [live Direct gameplay](../runtime/EaglLive.hpp#L69-L101)
   with separate history, outside qualification and reference comparisons.
   Bound both bytes and body count, declining new captures at capacity.
   Release GPU resources after the last submission completes.

## What counts as leaving an area

Use one **loaded compartment generation**. [WorldSlot](../runtime/WorldLayout.hpp)
points to the world. [GetCompartment][lookup] (`0x800c4eb8`) walks its loaded
list at `+0x50`, separate from the collision subvolume list at `+0xe4`.
[Four slots][slots] are recycled. Assign a new generation on [insertion][insert]
after `InitCDB`, even for the same address and index (`+0xa0`).

[Event 51][pending] and `releasePending` (`+0xb8`) indicate intent.
Retire copies when [eviction][evict] clears `drawEnabled` (`+0xb4`,
`0x800c5700`) and detaches collision, before the slot returns to the pool.
[Visibility][visibility] can change every frame. Observe insertion, cancellation
and removal directly since polling can miss a reload. Flush on [ReleaseAll][all],
world change, restart, state load, rewind, renderer teardown or lost tracking.
Keep copies out of saves.

**Open question.** [The soldier overlap query][overlap] only answers whether
another compartment intersects. Test for exactly one loaded compartment whose
[primary collision mesh][volume] supports the settled pose. Use a bounded
read-only floor test. [Scenery sweeps](../runtime/Scenery.hpp) skip walkable
faces. Skip seams, moving supports, shared geometry and ambiguous ownership.

## Validation before enabling

- Trace one encounter without drawing copies first. Record death, fade,
  final body and head passes, unlink, release, slot reuse and compartment
  generations by update. Turn away and back, force spawn pressure, then
  cross a streaming boundary and revisit it. Count missed and ambiguous cases.
- Test synthetic guest records for duplicate events, living despawns, malformed
  links, reused slots, cancelled unloads, same-index reloads and memory limits.
  Assert identical guest bytes before and after each observer.
- Check camera motion, occlusion, appearance at handoff, unload, save/load and
  bounded GPU memory. Compare identical inputs with the feature off and on
  across [all nine missions](Campaign.md). Require all 19 trace fields to match
  each update. Also compare ordered script events, triggers, spawns, kills and
  objective progression through the next checkpoint. Existing hashes alone
  cannot establish script parity.

[death]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L1791-L1806
[status]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/CAIObject.h#L141-L155
[notify]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AISoldierObject.cpp#L289-L295
[threat]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIThreats.cpp#L52-L64
[search]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/ai/AIObject.cpp#L618-L635
[fade]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L7168-L7180
[soldier]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L1672-L1677
[manager]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objectfade.cpp#L9-L62
[weapon]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L921-L928
[destroy]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsbifunc.cpp#L2673-L2695
[delay]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L1022-L1034
[mark]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L991-L996
[remove]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/scene.cpp#L184-L193
[queue]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/destructor_queue.cpp#L15-L38
[release]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L929-L942
[capacity]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L517-L541
[pressure]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/objcreate.cpp#L1064-L1105
[serial]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/GameObjectFactory.h#L43-L66
[pose]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L671-L741
[draw]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/anim_obj.cpp#L537-L549
[scratch]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eala/SkeletonData.cpp#L24-L33
[skin]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eala/SkeletonData.cpp#L138-L140
[unlink]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/scene.cpp#L313-L348
[lookup]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L278-L284
[slots]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L41-L84
[insert]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L577-L612
[pending]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L225-L238
[evict]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L406-L451
[visibility]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L787-L795
[all]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/world_object.cpp#L256-L276
[overlap]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/scene/Soldier_object.cpp#L2064-L2079
[volume]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/geometry/compartment.cpp#L1466-L1474
