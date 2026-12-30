# From a GameCube disc to the Mac

[Build guide](BUILD_YOUR_OWN.md) · [CPU dispatch](#enhanced-cpu-dispatch) · [Timing](#metal-and-scheduling) · [Mac app](#enhanced-frontend) · [Memory layouts](#gamecube-memory-layouts) · [All docs](README.md)

The build translates code from a verified disc into a private ARM64
module. Enhanced and Classic share that module. The Mac frontend connects
it to the runtime and the [Metal renderer](NativeRendering.md). This layout
follows Chris Sotraidis’s [BlueWake](https://github.com/chrissotraidis/bluewake)
and [MeleePad](https://github.com/chrissotraidis/meleepad) projects.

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

The time base and video rate stay at their original settings. At
`0x8025A250`, the DVD ELF's `SelectThread` polls an empty run queue with
interrupts enabled. The runtime's
idle setting lets CoreTiming advance to the next event while the CPU waits.
The game has another form of waiting. The background worker can remain
runnable when its queue is empty. The original scheduler therefore rarely
reaches its idle loop during gameplay.

The [matching worker](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/src/game/thread.cpp#L108-L132)
calls [the EA timer wrapper](https://github.com/lifewillbeokay/moh-rising-sun/blob/c19de51ca7673123585cc0ffeb1630dd6589e0c1/src/ea/threads.cpp#L123-L151)
even with no jobs. The wrapper creates a signal, starts an alarm, waits for
the signal and cancels the alarm. At the 40.5 MHz time base, ten ticks
represent about 0.25 microseconds before scheduler overhead. The retail
ELF and matching reconstruction agree on this behavior.

Chris Sotraidis's [RecompCore load-wait work](https://github.com/chrissotraidis/RecompCore/pull/71)
illustrates why a yield needs to be checked in its game-specific context.
The [worker rule](../runtime/Worker.hpp) recognizes the return from the
worker's ten-tick yield at `0x801A81CC`. It calls the same CoreTiming idle
operation only when all of these conditions hold.

- StaticRecomp has verified the destination code, and instruction lockstep
  checking is off.
- The PC, link register, object pointer, current thread and effective
  priority identify the background worker at its lowest priority.
- Interrupts are enabled. No exception is pending, the scheduler is enabled,
  no other thread is ready and the current slice has time left.
- The worker is initialized, is staying alive and has no active or queued job.

The runtime consumes only the rest of the current timing slice. CoreTiming
services the next event, then the game resumes at the original instruction.
The worker still observes its exit flag, queues and timers. No game instruction,
thread priority, timer value or memory location is patched. This changes how
often an otherwise idle worker can poll between events. Timing-sensitive bugs
should be compared with the [control run](Validation.md#measure-game-speed).

[Classic.cmake](../apple/Classic.cmake) extends a build-local copy of the
pinned runtime's dispatcher. The build rejects an unexpected source hash.
Recheck the hook when updating RecompCore and re-derive all addresses and
field offsets before supporting another release.

## Enhanced CPU dispatch

The opening explosions put sustained pressure on one CPU core. Sampling
showed substantial time in generated code for transforms, particles and GX
submission, including per-instruction bookkeeping and floating-point helpers.
The [deck replays](Validation.md#main-deck-replay) compare the same game
updates at a fixed render width.

Enhanced uses RecompCore's existing ARM64 just-in-time compiler for 174 of
the 655 translated chunks. The [range list](../runtime/Dispatch.hpp) covers
groups of nearby functions, including some outside the sampled hot paths.
The two chunks from
`0x800ea6a0` to `0x800ec6a0` (exclusive) stay on the static path to expose
the [navigation hooks](Navigation.md) to the dispatch loop. The packaged
static module is identical for both editions. The change is
local to the host's dispatch table. Before the first CPU burst, the host
checks the game ID and every selected 4 KiB chunk boundary. It marks the
selected entries as outside static coverage. Both directions of transfer
consult this table, so the CPU returns to verified static code on leaving
these ranges. The JIT reads the current guest instructions and receives
normal instruction cache invalidations. The scheduler and idle checks stay
on the static path. Sampling the later deck and boat also identified
collision queries, scene sweeps, trigonometry, sprite and audio work.
Additional samples exposed visibility checks, proximity volumes, lighting,
animation, object transforms and the cost of returning from ARM64. The
Enhanced yield check uses the existing RAM lookup table for the verified
DOL-only route. A routed destination stays on ARM64. Verified static chunks
return to the dispatcher. Unknown or invalidated code still takes the
normal verification path. REL modules, host calls, forced fallback ranges
and addresses outside main RAM bypass the shortcut.

### Reducing transfers between CPU backends

Profiling the deck showed repeated transfers between calls that work
on the same data. For example, a collision sweep could enter the ARM64
backend and return to static code for a projectile tracer. The selected
ranges now cover more of these calls together. They include textured
mesh passes, material animation, skeleton decoding and pose blending,
scene collision and proximity queries, soldier updates, path bounds,
AI physics transforms and projectile routines. They run the original
instructions in the original order. No simulation work moves to a job
queue or runs at a reduced frequency.

The pinned fallback normally sends every block exit through the dispatcher
so that static code can regain control. The Enhanced overlay in
[Classic.cmake](../apple/Classic.cmake) lets the existing ARM64 linker
connect direct exits **only when both addresses are in routed ranges**.
The emitter first writes a working dispatcher branch for every exit.
Before the block cache registers any links, `prepareLinks` removes the
records that would let it rewrite a branch to an outside destination.
An eligible block with no local exits can still receive incoming links.
The backend retains its cycle checks, slow exits at timing boundaries,
feature flag checks and unlinking on cache invalidation.

Global fallback linking stays off. The overlay respects the debugger,
JIT profiling and the runtime's block-linking disable flag. Activation
requires successful routing without host-call handlers or lookup callbacks.
The tests compare the link predicate to the dispatch table over the entire
synthetic text region, including the input, perspective, HUD and idle hooks.

Keep the chunk containing `THREAD_yieldticks` at `0x80217d48` static.
The idle check runs as the static dispatcher returns from this call.
Moving the return to ARM64 bypassed the check and consumed much of the
extra budget in an empty worker loop.

This requires the pinned ARM64 fallback. Classic, lockstep verification,
dispatch tracing, forced fallback ranges, host calls and unexpected layouts
keep ordinary dispatch. Set `RISING_SUN_STATIC_ONLY=1` for a diagnostic
launch with the previous policy. A fresh boot must reach the main menu
before accepting changes here. During development, restoring a checkpoint
skipped a hang on the way to the title screen. Failed speculative constants
or paired quantization assumptions can request recompilation through the
primary core while leaving the failing fallback block cached. A second
hash-checked build-local overlay selects the general ARM64 implementations
for those cases. It leaves the dependency checkout intact.

### Native engine queries

Enhanced runs [controller event lookups and trigger positions](NativeEngine.md)
in C++ at verified static dispatch boundaries. The runtime can defer each
boundary independently to the original module.

### Campaign CPU profiles

The [campaign measurements](Performance.md#campaign-cpu-profiling) identified
work common to both light and heavy scenes. The host applies five changes
through pinned build overlays. The translated library stays byte-identical.

* [Dispatch](../runtime/Dispatch.hpp) gives the ARM64 dispatcher a byte
  per 4 KiB chunk. An active, routed destination can skip the call to
  `StaticRecompShouldYieldAt`. The index is relative to the first chunk,
  whose start falls partway through a page. Other destinations retain
  the original return check, and both paths keep PC and cycle accounting.
* [Interrupts](../runtime/Interrupts.hpp) handles the three verified static
  OS interrupt entry points. It preserves the guest interrupt flag, return
  value, scratch registers, condition code, return PC and cycle costs.
  In-chunk returns stay with the translated function. A local differential
  test compares the full CPU state with the packaged module.
* [CodeRanges](../runtime/CodeRanges.hpp) skips static code lookup for
  aligned 32-byte data lines that cannot overlap a verified code range.
  The fallback JIT still sees the invalidation first. Aliases, relocated
  sections, debug mode and potential code writes retain the full lookup.
* [Gather](../runtime/Gather.hpp) appends big-endian payloads to the GX
  buffer only for the live, optimizable port mapping. The original MMU
  handles a store that reaches or crosses a burst boundary, watchpoints,
  data cache emulation and recorded writes.
* [Xfb](../runtime/Xfb.hpp) writes the original repeating YUV marker in
  64-byte groups plus a tail when a display copy stays in video memory.
  It leaves row padding untouched.

Classic bypasses the Enhanced shortcuts. Both editions share a Release
host built with `-O3` for five files covering dispatch, code invalidation,
register transfers and condition codes. This leaves floating-point rules
unchanged. The register tests use the host build flags and exercise signed
zeros, infinities, subnormals and NaN payloads.

## Metal and scheduling

Metal uses a general shader while three compiler threads prepare specialized
pipelines. Both editions default to the original aspect ratio. Enhanced
can expand the single-player view during play.
Classic begins immediately. Enhanced prepares the runtime’s known pipelines
at launch and still builds new ones in the background. The approach follows
Chris Sotraidis’s [BlueWake shader cache work](https://github.com/chrissotraidis/bluewake/pull/8)
and [KartPad launch experiment](https://github.com/chrissotraidis/kartpad/pull/621).
Enhanced uses the bundled Metal backend and the user’s local cache. The repo
ships no game-derived shader data.

Enhanced recognizes one dual-source particle shader by the length and SHA-256
of the pinned backend's generated Metal source. Only the matching GX pipeline
can use the smaller native fragment program in `ParticlesMetal.hpp`. It reads
one texture, keeps the projected fixed-point coordinates and LOD bias, and
computes the single texture/color stage with 16-bit integer arithmetic. The
output keeps separate framebuffer and blend alpha. The source cache stays
unchanged. A different shader, disabled native optimizations, a compile
failure or a rejected pipeline uses the original Metal function. The
offscreen test covers all byte pairs for the color product and both alphas.

The [timing policy](../runtime/Enhanced.hpp) controls how much work the
guest can finish between video interrupts. **Native 60** is the default
on a fresh Enhanced installation. The **Enhanced** row below refers to
one of the four **Game timing** choices inside that app.

| Game timing | Guest CPU | Graphics command throughput | Solo gameplay target |
| --- | ---: | ---: | ---: |
| Original | 100% | 1× | Original two-field minimum |
| Enhanced | 150% | 1× | 29.97 updates/s |
| Performance | 350% | 3× | 29.97 updates/s |
| Native 60 | 350% | 3× | 59.94 updates/s with Direct |

The host changes CoreTiming and `MAIN_SYNC_GPU_OVERCLOCK` at video field
boundaries. These settings leave the Mac hardware clocks and game time base
alone. The higher allowances require a solo view and validated ARM64 dispatch.
Other views and Classic use the original allowances. The `--original-budget`
replay keeps the ARM64 ranges on for comparison.

[Native 60](Native60.md#timing-and-picture-quality) also lets the game
finish a ready frame after one field. A missed field adds about 16.7 ms
at either update rate. Changes in timing can affect the order of game events.

StaticRecomp forces both fast memory modes off in `JitBase::RefreshConfig`.
Enhanced explicitly sets `MAIN_FASTMEM` and `MAIN_PAGE_TABLE_FASTMEM` to
false before boot. Otherwise `DoesConfigNeedRefresh` sees a mismatch at
every settings change and the CPU rebuilds the dispatcher even for a
change to the display or CPU budget. This configuration keeps the normal
cache invalidation checks in place.

With two verified images, Enhanced registers both paths with the virtual
DVD drive, starting with the mounted volume. The SDK stops the motor for
read retries as well as disc changes. At the delayed callback,
[DiscRequest.hpp](../runtime/DiscRequest.hpp) checks the stopped motor,
armed cover interrupt and the game's outstanding change request. The
GR8E69 revision 0 swap block at `0x802f43f0` supplies the command, status
and requested ID. Only the other US revision 0 disc qualifies. The SDK
disarms the interrupt if the player cancels. Manual insertion remains
available under the CPU thread guard. [Discs.hpp](../runtime/Discs.hpp)
opens the new volume and checks its ID before ejecting the old one.
The game handles the cover event, checks the disc and loads its file table.
Classic and single-image boots leave automatic switching off.

The Mac runtime draws on the same thread that runs the translated game.
Enhanced requests interactive scheduling for this thread while macOS reports
the game window as visible. When macOS reports the game window as occluded,
the thread restores its previous scheduling class. Keyboard and controller
input still require focus. This does not change the emulated CPU settings.

## Enhanced frontend

[Enhanced.mm](../apple/Enhanced.mm) owns the AppKit menus, event monitor and
Game Controller connection notifications. Live process samples showed
SDL repeatedly polling the same controllers on its hotplug thread.
Enhanced skips the duplicate SDL backend at initialization. Classic
retains it. Enhanced is the main bundle.
[package.sh](../scripts/package.sh) also packages the Classic reference with
a distinct bundle ID. Both use the same native module. Their preference
domains and memory cards are separate. Enhanced checks Classic's remembered
disc locations only when its own list is empty.

Settings follow the [BlueWake desktop menu](https://github.com/chrissotraidis/bluewake/blob/3ad2c9337626111aaf7c3dc064bef5567a0526b1/runtime/host/src/desktop_menu.cpp)
interaction model. An AppKit view sits inside the Metal game window with
Keyboard & Mouse, Controller, Display and Saves tabs. Keyboard & Mouse
stores one binding per action. Codes 0–127 identify physical keys and
128–132 identify the five mouse buttons. This lets a key and a mouse
button trade actions in the same conflict dialog. The input mixer and
on-screen hints use the same map. The controller has an independent map.
[Options.hpp](../runtime/Options.hpp)
keeps pending assignments separate from the live input map. Opening the
overlay releases mouse capture, clears held inputs and pauses a running
core. Focus loss can share that pause. Only the owner resumes it.
Back / Options opens the overlay. Menu still drives GameCube Start. Confirming a change updates the input map under the
pad lock. After focus loss, reconnect, state load or closing the overlay,
the first controller sample identifies held buttons and deflected sticks.
Each becomes available again independently on release or return to its
dead zone. Back is included so a held button cannot reopen Settings.
The keyboard uses side-specific flags for Shift, Option and Control when
available, including during binding capture. The app reads legacy key
and mouse arrays when the unified map is absent. A custom key wins over
a stock mouse button. A custom mouse button wins when both bindings
were customized. A sole assignment survives regardless of device.
Repeated unbound slots are valid, duplicate bindings are
rejected, and obsolete or invalid maps fall back to their defaults.

The app menu's Settings command and F1 use the same overlay. View opens
the Display tab directly and exposes FPS, performance, pointer capture
and full-screen commands. The controller name comes from the connected
device. Mouse and stick presets live in [Options.hpp](../runtime/Options.hpp)
so the overlay can cycle a value even when it falls between two presets.

The resolution row changes the Metal render target through the runtime's
EFB scale. At 1× the EFB is 640 × 528. A 4× target is 2560 × 2112 before
viewport cropping. Direct can draw a smaller scene under load in
[Native 60](Native60.md) or [Adaptive on a 60 Hz display](NativeRendering.md#adaptive-supersampling).
The output size stays fixed. The [boot benchmark](Validation.md#benchmark-enhanced)
checks 30 FPS separately from the [Native 60 comparisons](Native60.md#repeatable-comparisons).

[Enhanced.hpp](../runtime/Enhanced.hpp) combines the first extended gamepad,
keyboard and relative mouse input into a single GameCube pad. The controller
override reads a complete sample on the first channel of each pad poll and
keeps it through both triggers. It supplies neutral values for unassigned
channels to avoid firing Classic's keyboard shortcuts at the same time.
Movement and look use independent radial stick dead zones. In C-stick
mode, mouse movement accumulates between pad polls and decays across a short interval so the game
can see a flick between updates. The game still applies its own stick clamps,
options and camera limits. Bindings in the Mac UI refer to GameCube controls,
so an in-game preset change can change their meaning.

### Enhanced play options

[Classic.cmake](../apple/Classic.cmake) verifies the pinned source hashes and
builds local copies of the affected host files. The hooks in
[Play.hpp](../runtime/Play.hpp) require an Enhanced session and a live
single-player mission. The static dispatcher excludes lockstep, host
calls and relocatable modules. The translated library is shared with Classic.

| Boundary in US revision 0 | Enhanced behavior |
| --- | --- |
| VI end | Read player count at `0x802c1b3c` and the first scene player at `0x803e6d98`. Clear pending look when control changes. |
| `0x800b0a70` in AttemptUpdateFacing | After camera shake, consume captured displacement once into yaw and pitch at player offsets `0x274` and `0x278`. Preserve the game's integration, wrap, recoil and clamping. |
| `0x8012c4dc` in SetPerspective | Check the caller and world camera identity. Multiply horizontal tangent by target aspect divided by 4:3. Multiply both tangents by the field width setting for the world only. |
| Orthographic projection | Scale the horizontal coordinate and translation of text and sprites about the center. Leave the positive-depth full-frame clears alone. |
| `0x80174930` and `0x80175944` | Optionally skip only the ammo and compass draws from the HUD of player 1. Keep hit indicators, reticle, objective text and subtitles. Reset idle time on damage, button input, clip changes, three or fewer rounds, or time moving backward. |

The Start/Return menu is a guest overlay. `CPauseMenu::paused` at
`0x802f8050` keeps the single-player projection and aspect active while
the gameplay flag, on-foot input and HUD suppression are off. The CPU
publishes a separate save eligibility flag for the verified solo pause
view. The card/profile menu flag at `0x802f8058` blocks new checkpoints.
The menu text and icons still use the centered orthographic
transform. The dimmer shares that projection, so the host widens only
its verified four-vertex 640 × 448 strip with color `0x6effffff` in the
decoded draw buffer. An unexpected layout leaves the draw unchanged.

The compass and ammunition share one widescreen offset, half the extra
width in the original 640 × 448 HUD coordinates. The compass moves left.
The two 48-unit icon strips, three ammunition counts and weapon label move
right. [Presentation.hpp](../runtime/Presentation.hpp) checks each decoded
draw before shifting only its X coordinates. The font can submit two empty
quads before the reserve and grenade counts. Those vertices stay untouched.
The guard requires a live, unpaused solo view and a supported wide aspect.

The same file reads the upper message
slots via `0x80326390` and checks the original background bounds, vertex
layout and color. On a match it moves the strip's top to six units above
the first row and the bottom to three units below the last row. The separate
full-screen fade has four untextured XYZ vertices at depth 1 with identical
colors. Only an exact 640 × 448 strip in widescreen solo play is widened.
The fade keeps the game's current color and alpha. Guest memory stays unchanged.

For the optional media pass, the renderer recognizes a four-vertex
orthographic draw with the verified seven movie textures or a single
640 × 448 loading image. It excludes framebuffer copies, custom textures
and ordinary gameplay. [MediaMetal.hpp](../runtime/MediaMetal.hpp) enlarges
the three movie planes or the loading image using clamped Catmull–Rom
sampling before the draw. Each movie tap addresses the correct 8 × 4
tile. The filtered planes use ordinary image coordinates for one draw,
then the host restores the indirect lookups. If any plane fails, the
renderer binds all three originals. The image cache and the four
auxiliary textures stay intact. The compute encoder uses the current
command buffer. No CPU readback or synchronous GPU wait is needed.

The native quit request now uses the same platform stop path as Command-Q.
AppKit returns control to the runtime loop so it can finish state writes,
release audio and return from main before process exit.

Direct mouse input uses 0.002 radians per point at 100% sensitivity. The
player's current aiming bit selects the zoom multiplier. PAD polls leave the
pending delta alone on foot. Controller changes also feed the input mixer
from the Game Controller event handler, with the existing 120 Hz timer as a
fallback. A controller trigger and keyboard movement can still coexist.

The [rumble bridge](../runtime/Rumble.hpp) forwards changes in the original
port 1 motor signal to the [active controller](../apple/ControllerHaptics.hpp).
It discards stale signals on a pause, focus loss, controller change or
state restore. Smoke tests use virtual input and suppress physical vibration.
The [haptics tests](../tests/rumble.mm) exercise the Mac adapter with
simulated devices.

[Saves.hpp](../runtime/Saves.hpp) stages the GCI header and all blocks in the
destination directory, flushes and syncs the file, checks the game ID and
declared size, then links the old generation to a backup before the final
rename. Failed card writes stay dirty for retry. The runtime compresses state
files on its writer thread. Enhanced checks the write and close results
before replacing the slot. Loaded card filenames are resolved under the
active session’s card directory. Recovery keeps each damaged card file
under a separate name. A retry can reuse a hard link to the same file.

Both US discs share a game ID. The DVD thread serializes whether a disc
is present, but a restore keeps the currently mounted image. Enhanced
tracks the inserted volume and treats the drive as unavailable from the
start of a disc change until insertion. The CPU captures the disc number
with the snapshot, before the background writer runs. The writer puts
`RSD1` or `RSD2` in the existing four-byte `StateHeaderLegacy::reserved2`
field. The header size, payload offset and compressed data layout are
unchanged. Compile-time assertions check that field against the pinned
runtime. The UI checks the tag and image availability before resetting input.
After queued writes drain, the CPU thread checks the published file again
and opens the requested volume if necessary. A failed load discards the
candidate. A successful load replaces the volume before guest execution
resumes, keeping the restored drive registers and pending reads intact.
This works while Settings owns the pause and needs no timed eject event.
The mounted image becomes first in the automatic pair again. Untagged
snapshots keep the current disc. Classic does not tag or check snapshots.

## GameCube memory layouts

Enhanced uses [Kyle Kroeger's revision `0d49bf5cb`](https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963)
as a reference for GR8E69 revision 0. The build takes no dependency on the
fork. The links below lead to the field definitions, original code
locations, independent checks and known gaps.

| When changing | Start with |
| --- | --- |
| Controllers and triggers | [Device records and FlexProp](NativeEngine.md#guest-layouts) |
| Player, camera, profile, weapons and scoring | [Player layouts](PlayerLayout.md) |
| Companion decisions, avoidance and path networks | [AI and navigation](AILayout.md) |
| Delayed gunfire and event lifetimes | [Hearing and interrogation events](EventLayout.md) |
| Script dispatch, doors and vehicles | [Mission scripts](ScriptLayout.md) |
| Static obstacles, scenery and contacts | [World collision](WorldLayout.md) |
| Geometry, lighting, particles, view matrices and glyphs | [Render data](RenderLayout.md) |
| Menu selection, messages and video timing | [Frontend and movies](UILayout.md) |

### Adding a field or updating the reference

1. Locate the structure in the pinned source and check the field against
   the 32-bit ABI or an independent translated load, store or accessor.
   Keep the source revision and supporting evidence in the relevant note.
2. Describe only the bytes needed by the reader. Use fixed-width guest
   addresses, named fields, explicit byte gaps and compile-time checks for
   offsets and size. Keep the previous minimum readable length. A caller
   reading a prefix may succeed where a whole-object check would fail.
3. Validate the range before accessing RAM. Use big-endian loads and
   stores. Never cast a pointer into guest RAM to one of these structs.
   Keep subword shifts, masks and unrelated bytes intact.
4. Seed fixture bytes independently of the production layout. Cover the
   final valid record, a short record and the affected behavior. Where
   possible compare the translated routine on the same memory. Run the
   [validation checks](Validation.md) and compare muted replays with the
   previous build before adopting a new revision.

Several numbers have separate evidence. Hook addresses, PowerPC stack
slots, GX packet fields and mission-specific script variables depend on
their call sites or formats. Leave an unverified member opaque and record
the gap before changing a reader. The matching project remains independent.

### Checking for literal offsets

This search finds simple numeric additions in four common memory helpers.
It found 604 occurrences at `8e5a3a7` and 69 after the layout migration.
The remaining matches cover stack access, Enhanced's own mission receipts
and script-specific slots and properties. Treat this as a review aid.
It misses indirect arithmetic and other accessors, and repeated reads of
one field count separately.

```sh
pattern='\.(word|number|putWord|put)\([^()]*\+[[:space:]]*(0x[[:xdigit:]]+|[[:digit:]]+)[[:space:]]*[,)]'
git grep -nE "$pattern" HEAD -- 'runtime/*.hpp' 'runtime/*.cpp' 'runtime/*.mm'
```

Use `-hoE` instead of `-nE` and pipe to `wc -l` to count individual matches.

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
