# Menu, message and movie layouts

[UILayout.hpp](../runtime/UILayout.hpp) describes the fields Enhanced
uses on GR8E69 revision 0. The reference is [kyleckroeger's fork at
`0d49bf5cbf8bfd32357a7289de50552b5c204963`](https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963).
Header names below are relative to `include/game/` at that revision.

All pointers occupy four bytes. The runtime computes offsets and checked
lengths at compile time and continues to read big-endian words from MEM1.
A prefix ends at the existing bounds check. Opaque bytes carry no field
interpretation.

## Menu selection

[MenuPointer](../runtime/MenuPointer.hpp) follows the engine at
`g_Shell + 0x40` and checks the execution flags and first pad's bit in the
high half of the active-mask word. See `config/GR8E69/mainloop.json`,
`ShellManager.h`, `FEngine.h` and `src/frontend/FEngine.cpp`.

`FEMinList.h`, `FEMinNode.h`, `FEList.h`, `FEPackage.h` and `FEButtonMap.h`
establish the list links, package name, control mask, current selection
and button array. The name at package offset `0xc` belongs to the list
node. The package's separate file-name pointer is at `0x38`.
`FEObject.h`, `FEngMath.h` and `src/frontend/FEButtonMap.cpp` identify the
button GUID, disabled flag, data length and local position. Enhanced
continues to use local X and Y for the existing page list. Other render
contexts can transform these positions and remain unsupported.

## Messages and playback

[Presentation](../runtime/Presentation.hpp) reads four 80-byte messages
in group 4 for prompts and group 1 for subtitles. Prompt lookup only
requires the `0x640` bytes of messages. Panel and subtitle checks keep the
`0x6c8` span through line height. See `PopUpMessage.h`, `Objectives.h`,
`src/ui/popup.cpp` and the screen and handler symbols in
`config/GR8E69/pumhandler.json`.

[MovieClock](../runtime/MovieClock.hpp) uses the RCMP player described by
`AvPlayer.h` and `src/ea/avplayer.cpp`. The translated first-frame path
at `0x801b2b08` reads the bus clock from low memory at `+0xf8`
(`OSLowMem.h`) and elapsed ticks as high and low words at timer offsets
8 and 12. The timer check ends after speed at byte 20. Decoder and audio
objects remain opaque. Only the existing clock correction writes guest
memory.

Run `python3 -m unittest discover -s tests -p test_enhanced.py -v`.
[Independent fixture bytes](../tests/enhanced.cpp) exercise menu clicks,
truncated position data, packed message fields, scrolling subtitles and
clock repair at the end of MEM1. These checks use synthetic input.

A muted offscreen run with the signed app passed a fresh boot and
verified hover and click on the deck pause menu through the game's
own selection path. The pointer diagnostic in the shared host now uses
the same menu definitions. It still needs only the first 32 bytes of
a button to report its GUID. Mouse input checks the full 52-byte prefix.
