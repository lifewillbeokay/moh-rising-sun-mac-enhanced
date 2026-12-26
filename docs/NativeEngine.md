# Native engine queries

[NativeEngine.hpp](../runtime/NativeEngine.hpp) implements two groups of
gameplay queries for Enhanced on GR8E69 revision 0. These functions read
the events already mapped by the game and the positions used by mission
scripts and AI. They preserve the original game clock, controller polling
and movement decisions. Classic leaves the native dispatch path disabled.

## Source and boundaries

The local translated module defines the observable CPU and memory effects.
The names and field meanings below were checked against Kyle's
[reference tree at 0d49bf5cb](https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963).
The build has no dependency on that tree.

| Verified entry | Reference | What the native code does |
| --- | --- | --- |
| `800d66b8`, `800d6840` | [CDeviceManager::GetNumDevices and GetPortNum](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/devicemgr.cpp#L368-L409) | Read the count at manager offset `0x23b0` or the unsigned port byte at device offset zero. Each of four slots occupies `0x8ec` bytes. |
| `800d6f08` | [CInputManager::GetValue](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/input.cpp#L179-L186) | Build both guest stack frames, including the same-chunk call to the const CDeviceManager::GetEventTable at `800d67e8`. Yield at the device function exactly as the module does. |
| `800d5d38`, `800d6800` | [CGcDevice::GetEventTable](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/game/devicemgr.cpp#L129-L133) and [event layout](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/Shell.h#L7-L74) | Interpret port byte `0xff` as disconnected. For a connected device, return the table at `+0x60`. On the known manager return, read the word at `event + 8` and restore both frames. Each event occupies 12 bytes. Only IDs 0–180 are eligible because the last 16 bytes of each slot hold other fields. |
| `80122c4c`, `80122c6c` | [TriggerObject::GetPosition](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/bpd/propdat.cpp#L1629-L1636), [flags and union](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/TriggerObject.h#L10-L31) and [legacy position](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/BPD.h#L60-L65) | Read X, Y and Z at `+0x10`, `+0x14`, `+0x18` through the legacy pointer at `+8`. Bit 30 selects an inline FlexProp. Delegate that position to the existing FlexProp::GetPosition at `801267d8`, then resume at the return boundary. |

Each successful entry retains the translated dispatch's next PC, link
register, counted cycles, stack writes and condition flags. The position
path also preserves both paired-single lanes and overlapping vectors.
[Native.hpp](../runtime/Native.hpp) retains the common runtime guards.
Unrecognized returns, out-of-range indices, unsafe memory, disabled
floating-point access and exceptional position values leave the original
module in charge. A fallback performs no guest writes before dispatch.

## Maintaining a native entry

1. Pin the reference commit and link the type definition and implementation.
   Check the US revision, offsets, calling convention and any inferred fields
   against the translated code. Avoid importing entire headers into the host.
   A 32-bit guest pointer must remain a guest address on the Mac.
2. Keep each new query in Enhanced. Check the dispatch and data boundaries
   before writing any state. Retain an ordinary module path for unsupported
   callers or layouts.
3. Exercise the original entry and the native path with the same registers
   and memory. Compare the return PC, cycles, both floating-point lanes,
   condition flags, stack and memory writes. Include invalid inputs and
   verify that rejecting them leaves the original state intact.
4. Replay both paths with the same [campaign inputs](Campaign.md). Confirm
   actual dispatch hits and a matching gameplay trace. Rerun the comparison
   when changing a hook, the translator or the pinned reference revision.

The normal [build](BUILD_YOUR_OWN.md) uses verified disc executables.
If you also have a locally rebuilt DOL, the optional `--rebuilt` check in
[prepare.py](../scripts/prepare.py) validates its pinned digest and program
text. A reference refactor alone should never require changing a disc hash.

## Validation and diagnostics

Run `python3 tests/test_native.py -v`. With a local game module, the
[differential fixture](../tests/native.cpp) compares the full CPU state
and affected memory after each entry and the entire RAM image after
each group. The local module passed 4,096 randomized comparisons for
each of the seven new entries, 28,672 in total. Tests without a module
also exercise all four device slots, both event table endpoints,
disconnected controllers, signed zero, FlexProp delegation and rejection
without mutation.

`python3 tests/test_native.py --benchmark` times repeated individual
dispatches. One local run measured 17.27 ns in the module and 10.92 ns
in C++ for GetValue entry, 31.70 ns and 10.23 ns for its nested return,
and 28.70 ns and 15.10 ns for a legacy GetPosition. These medians exclude
most game work and do not establish a frame rate improvement.

For a muted replay, pass `RISING_SUN_ENGINE_STATS=1` in
`scripts.performance.launch`'s `extra_env`. Repeat the same copied save
and inputs with `RISING_SUN_NO_NATIVE_ENGINE=1` added. Compare the action,
ammo, shot, timer and AI traces. The shutdown line `[native-engine]`
counts device count and port reads, value entries, device lookups and
value results separately. `positions` counts legacy vectors, `delegated`
counts calls to FlexProp and `returns` counts verified continuations.
`fallback` counts engine candidates deferred after the common guards.
These totals cover the whole session, including menus and loading.

## Campaign check on Apple silicon

The signed Enhanced app ran muted and offscreen with Direct, Adaptive
and 16:9. Each mission used a private checkpoint and the first 151 updates
of the [campaign replay](Campaign.md). Pearl Harbor used neutral input on
the boat. The other eight missions used the registered action sequence.
All 1,359 updates matched the earlier reference renderer baseline for
player, controls, timing, ammo, shots and soldier state. Repeating the
deck, Guadalcanal and Kwai windows with the new queries disabled also
matched both the baseline and the enabled runs.

Across the nine enabled sessions, the runtime completed 39,789 input
value lookups. All 21,898 FlexProp calls returned through the expected
continuation. The original module handled 2,362 other dispatches that
didn't meet the native guards. These short replays do not measure frame
rate gains or establish that complete missions play identically.

A concurrent 55-second fresh boot stayed on the loading screens and
failed the scene check. In a separate 85-second run the first qualifying
scene appeared at 41 seconds. The smoke test recorded 2,142 frames and
26 captures, including the main menu. That run also exercised 1,366
device count queries. Coverage of the legacy position vector still
comes solely from standalone and differential tests.

## Guest layouts

[InputLayout.hpp](../runtime/InputLayout.hpp) describes the event, controller
slot and the readable prefix of the manager at the revision linked above.
The count check covers the four bytes through the end of the containing
word. The slot stride includes the 16 bytes following the last event.
[TriggerLayout.hpp](../runtime/TriggerLayout.hpp) supplies the shared record
for native dispatch, network crossings and mission progression. The
[FlexProp format](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/FlexProp.h#L23-L38)
stores a transform after three words.
[GetPosition](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/flexprop/flexprop.cpp#L259-L265)
uses the last three transform components. Dispatch still hands off the
address of the inline wrapper. Navigation follows its pointer to the format.

These types describe byte positions. Only fixed-width fields, byte gaps
and nested records contribute to the layout. Use the existing big-endian
helpers to access memory. Keep guest stack frames, code addresses and
mission-specific values separate. Check record sizes and offsets at compile
time and populate test memory independently from the production types.
The controller fixture tests both ends of the event table, a manager
ending exactly at the end of RAM and a truncated manager. The navigation
fixture switches position formats without changing the pointer and tests
a truncated FlexProp.

After the layout change, muted offscreen replays of the deck and Fall of
the Philippines each matched all 151 registered action updates at 16:9
with Direct and Adaptive. The independent fresh-card boot recorded 1,392
frames and 19 captures. These checks used the signed Enhanced app.
