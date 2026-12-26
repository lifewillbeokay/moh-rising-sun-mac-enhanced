# Delayed hearing event storage

[EventLayout.hpp](../runtime/EventLayout.hpp) describes the event storage
used by the [hearing hooks](Behavior.md) on GR8E69 revision 0. These types
supply compile-time offsets and bounds for big-endian word access. Pointers
are 32-bit guest addresses. Opaque spans have no assigned meaning here.

The reference is [kyleckroeger's fork at
`0d49bf5cbf8bfd32357a7289de50552b5c204963`](https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963).
The relevant headers under `include/game/` are `ScriptPool.h`,
`ScriptEvents.h`, `ScriptTimers.h` and `CAIThreatEvaluation.h`.
The allocator and shared threat addresses follow
`config/GR8E69/script_bstimer.json` and `config/GR8E69/ai_AIThreats.json`.

## Ownership

The allocator at `0x80326d00` counts words. Each of the 128 blocks
holds 36 bytes of event storage and a four-byte free-list link.
`src/script/bsutil.cpp` advances the total allocation to the next 16-byte
boundary even when aligned. That gives 1,284 words. The existing bounds
check covers the 128 records and excludes the final alignment space.

| Block offset | Use |
| --- | --- |
| `0x00–0x1b` | Enhanced copies 28 bytes of the shared threat at `0x8031d040`, including the source pointer at `+0x14`. |
| `0x1c` | Enhanced stores the source object's queue identity in the copied threat's tail. |
| `0x20` | The game owns the reference count. Registration takes the first reference. |
| `0x24` | Enhanced marks allocated sound blocks with `0x534e4421`. Freeing a block replaces that tag with a link. |

The last two rows follow the allocation and release paths in
`src/script/bsevents.cpp` and `bsutil.cpp`. The saved identity and
sound tag belong only to Enhanced. Other event payloads remain opaque.

## Hook boundaries

The translated registration routine at `0x8011e034` saves its return
address at `r1 + 44`, within the caller's linkage area. The accepted
timer path at `0x8011e0c4` checks for the sound caller at `0x800f443c`.
The 24-byte timer passes its context from `+12` at `0x8011dfd4`.
Its ownership field is at `+16`. The 40-byte queued event instead holds
the event number in the high half of the word at `+16`, the context
at `+20` and ownership at `+32`. The translated handler reads the number
at `0x8011dcb0` and the context at `0x8011dd48`. These checks cover the
delayed hearing path only. Other call frames and event types are outside
this layout.

Run `python3 -m unittest discover -s tests -p test_behavior.py -v`.
The [fixtures](../tests/behavior.cpp) test invalid allocator metadata,
links and separate ownership gates using independent addresses. With
the local module they also run allocator initialization at `0x800f8370`,
timer registration, cancellation and queued delivery. The cancellation
check verifies the original free-list link replaces the tag. The inputs
are synthetic and no mission playback is required.
