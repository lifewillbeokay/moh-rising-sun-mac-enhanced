# From a GameCube disc to the Mac

The layout follows Chris Sotraidis's [BlueWake](https://github.com/chrissotraidis/bluewake)
and [MeleePad](https://github.com/chrissotraidis/meleepad) projects. The owner builds a
private game module from a verified disc. A small Apple frontend connects it
to a shared runtime. The Mac runs the module on its CPU and uses Metal for
the GameCube graphics interface.

## Code and data

1. [prepare.py](../scripts/prepare.py) checks GR8E69, revision 0, disc number,
   GameCube magic and the four executable sizes and SHA-256 values in
   [the input manifest](../config/GR8E69.json). The checks identify supported
   executables. They do not certify every sector of a dump.
2. The boot DOL is an EA loader. Compiling that program alone misses the
   actual game. The preparer packs the loader's two text ranges and the main
   ELF's two executable sections into a local DOL **for translation only**.
   It verifies their addresses, checks for overlap and pins the final digest.
3. [DolRecomp](https://github.com/chrissotraidis/DolRecomp/tree/448e98f2caa4cec7938dedd3fd43448d5a348004)
   generates split C for Gekko. [module.sh](../scripts/module.sh) compiles
   the chunks with Apple Clang and the runtime's module template, with its
   dispatch table, guarded code ranges and CPU helpers. The result is a local
   ARM64 dynamic library. Treat it and the generated C as private game code.
4. [Main.mm](../apple/Main.mm) handles disc selection and the Mac menus.
   [Classic.cpp](../runtime/Classic.cpp) checks the selected images again
   through the runtime's own reader. It creates temporary boot metadata,
   opens the module and asks the runtime to boot Disc 1. This keeps the
   original loader in charge of loading the game, including initialized data.
   Selecting the other disc changes the virtual DVD drive. The game still
   decides which disc it wants and whether to accept it.
5. [ModernGekko](https://github.com/chrissotraidis/ModernGekko/tree/e98ae7ee1e76b3a0447eccdc86c313f9866bb3b1)
   and [RecompCore](https://github.com/chrissotraidis/RecompCore/tree/1a25df2187e86531f4d25fa11ed98855b6af1665)
   provide the Dolphin-derived machine services, including DVD, video, pad,
   audio and memory cards. Code outside verified module ranges, including
   the disc apploader and some low-level system code, can run via the
   runtime's CPU fallback. The Mac app has no external emulator dependency.

| Code | Start | End, exclusive |
| --- | --- | --- |
| Main ELF startup | `0x80035300` | `0x8003568C` |
| Main ELF text | `0x800356A0` | `0x80295994` |
| Boot DOL startup | `0x80500000` | `0x805003A0` |
| Boot DOL text | `0x805003A0` | `0x8052B7E0` |

The code map covers the ordinary DVD path. The other ELF variants are
identity checks. Alternate debug and restart paths have no separate native
module. DolRecomp labels some words inside executable sections as data.
Two such words at `0x801B0C64` and `0x801DC998` correspond to
[SN debugger breaks](https://github.com/lifewillbeokay/moh-rising-sun/blob/c2ed80648898efb7d56c7af74014503206fa84dc/docs/research/sn-io.md).
Their exceptional paths have not been exercised here.

## Runtime choices

The game clock runs at its normal setting. At `0x8025A250`, the DVD ELF's
`SelectThread` polls an empty run queue with interrupts enabled. The runtime's
idle setting lets CoreTiming advance to the next event while the CPU waits.
The address belongs to this hash-checked release. Recheck it before adding
another region or revision.

Metal compiles shaders on demand, synchronously. A new shader can stall the
frame that first needs it. The renderer uses standard aspect and 1× scale.
The app requests no code mods or game patches and disables overclocking.
Automatic disc switching is off. Selecting a disc in the menu calls the
runtime's DVD interface under its CPU thread guard.

## Matching project

The [matching decompilation](https://github.com/lifewillbeokay/moh-rising-sun)
is maintained independently. Both discs have the same main ELF. To use
code linked from the verified reconstruction, build that project normally,
then pass the resulting local DOL along with your images.

```sh
./scripts/build.sh --rebuilt "/path/to/build/reconstruction/rebuilt.dol" \
  "/path/to/Disc 1.nkit.iso" "/path/to/Disc 2.ciso"
```

The optional path verifies the entire DOL, checks the linked code against the
disc ELF and omits only DOL section padding. Both paths must produce identical
translation input. The build never edits the matching checkout. For future
diagnosis, isolate the first difference between the retail bytes, the linked
DOL and the native module before attributing a defect to the decompilation.
Gameplay proposals in the matching project's Mac port notes remain out of scope
for Classic.
