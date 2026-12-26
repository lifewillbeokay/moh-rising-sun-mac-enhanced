# Script objects, messages and moving scenery

[ScriptLayout.hpp](../runtime/ScriptLayout.hpp) describes the GR8E69 revision 0
records used by Enhanced mission recovery. All pointers are 32-bit game
addresses. Reads and writes use aligned big-endian words. The build needs no
headers from the reference checkout.

* [ScriptRuntime.h](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/ScriptRuntime.h#L69-L164)
  distinguishes the 48-byte object, 32-byte machine thread and 28-byte code
  level. A thread's state is the upper half of a word. Registration and
  linked-list states occupy the lower half of two different words.
* [The message implementation](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/script/bsmessage.cpp#L232-L263)
  records both receiver and identity. Enhanced snapshots the values before
  filling a 36-byte row, then advances the queue tail. The script VM still
  validates and delivers the message.
* [StaticObject.h](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/StaticObject.h#L162-L210)
  locates the transform, path state, owner, path position, rotation time,
  flags and previous speed. The door check ends at the flags. Only the
  escort check requires the longer prefix through previous speed.
  A transform row occupies 16 bytes while a [FlexProp](NativeEngine.md)
  row occupies 12.

The [independent fixture](../tests/progression.cpp) sets conflicting state
and flag bytes, exercises thread 2 and compares every word of a queued
message and its neighbors. It also covers queue wraparound, escort
movement, gate recovery, kitchen doors and fire cleanup. Run
`python3 -m unittest discover -s tests -p test_progression.py -v` with the
local game module for the translated continuation checks.

Level-specific global variable slots, property payloads, Enhanced receipt
storage, PowerPC stack slots and dispatch addresses retain their existing
checks. The reference tree does not establish a single layout for them.

## Shared readers

The companion and tank checks use the same script identity and trigger
members as the mission code. The cover style accessor checks the declared
FlexProp length before reading its variable payload.
[Weapon.h](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Weapon.h#L12-L76)
places the weapon properties before the ammo and the holder farther
along the object. [PlayerLayout.hpp](../runtime/PlayerLayout.hpp) defines
a short ammo prefix and a longer holder prefix. The hearing hook uses
the latter and checks the projectile, sound type and noise in the
properties record. The [hearing fixture](../tests/behavior.cpp) sets
those bytes independently and checks suppressed shots, the flare,
mismatched owners and invalid property pointers.

The signed app passed a muted fresh boot. The deck combat and Fall of the
Philippines checkpoints each matched the reference for 151 scripted updates
at 16:9 with Direct rendering and Adaptive motion. The fixtures exercise the
message queue and door conditions separately.
