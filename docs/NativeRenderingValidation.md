# Native rendering measurements on Apple M1

[Current implementation and results](NativeRendering.md) · [Replay commands](NativeRendering.md#testing-and-fallback)

The measurements below follow the development builds in chronological
order. They preserve the results of earlier experiments, including changes
that were subsequently removed. For the current implementation, see
[the integrated renderer results](#integrated-direct-renderer-on-apple-m1)
and the [renderer guide](NativeRendering.md#apple-m1-validation).

## Apple M1 validation

The first campaign pass sampled one private checkpoint per solo mission
on a 60 Hz screen, at 3× internal resolution, 16:9, 100% field width, 2× MSAA
and Performance timing. All nine held 29.97 game updates per second in
the measured windows. Eight used the forward, aim and fire sequence from
the [campaign benchmark](Performance.md). Slot 2 used neutral input during
the boat ride. These are short windows, each 8–16 seconds of game time.

| Checkpoint | Updates | Display FPS | Display gap p95 (ms) | Audio underruns |
| --- | ---: | ---: | ---: | ---: |
| Deck combat | 350 | 59.23 | 16.67 | 0 |
| Pearl Harbor boat, slot 2 | 480 | 30.63 | 33.33 | 2 |
| Fall | 240 | 59.00 | 16.67 | 0 |
| Midnight | 300 | 58.90 | 16.67 | 0 |
| Pistol | 240 | 60.00 | 16.67 | 0 |
| Singapore | 240 | 59.00 | 16.67 | 0 |
| Gold | 240 | 60.00 | 16.67 | 0 |
| Kwai | 240 | 59.75 | 16.67 | 0 |
| Carrier | 240 | 55.13 | 33.33 | 0 |

Every checkpoint recorded vertex reuse, native material draws, matched
skinning palettes and asynchronous scene draws. For example, the deck
window recorded 241,496 extra 3D draw submissions on the worker and 342
intermediate images shown. The final geometry sample for that process
reported 326,931 vertex hits and 372,696 index hits in 375,844 draws.

In separate capture runs the original and native game frames matched in
RGB at deck updates 2200 and 2300 and Fall updates 301, 359 and 410.
At deck update 2150, 1,969 of 3,210,816 pixels differed by at most one
8-bit level per channel. These comparisons cover the real frame only.

The boat window exposed two gaps above 100 ms while the renderer was
already skipping extra views. This failed both the pacing and audio checks.
The subsequent queue fix waits for the specific display slot to become
reusable while later slots can still be busy.

A fresh boot with Native and bicubic media filtering created a disposable
profile and reached Day of Infamy at 3×. During 74 seconds of gameplay
it recorded 29.96 FPS, 29.98 updates per second, no audio underruns and
no intervals at or above 50 ms. The run exercised keyboard, mouse, virtual
gamepad, the FPS counter and live display settings. Menu and startup time
are outside this measurement.

### Final display queue retest

With the narrower wait, the same deck and slot 2 windows both passed the
pacing and audio checks. The deck displayed 59.83 FPS, with 348 extra views
presented and one zero-time drawable callback. Slot 2 displayed 30.31 FPS,
with four extra views, zero intervals at or above 50 ms and no underruns.
Both measured 29.97 game FPS. One repeat cannot establish that intermittent
stalls are gone. Slot 2 still lacks the headroom for consistent 60 FPS.

A separate instrumented Fall replay requested three extra views on the
60 Hz Mac. At updates 446–453, Metal readbacks from the central 1024×640
region returned four distinct pixel checksums per update, including the
original view. This verifies independent render outputs. Checking actual
90 or 120 Hz presentation still requires a suitable display.

A final 42-second feature test from deck combat exercised the four Smooth
Motion choices, quick and numbered save restores, pause and resume,
controls, aiming, zoom, HUD, aspect and MSAA changes, and orderly shutdown.
It used a disposable test directory.

### First pre-GX geometry comparison on Apple M1

At 3×, 16:9, 2× MSAA and Performance timing, stage 6 and the opt-in
geometry path produced identical gameplay traces across 2,579 updates
including both endpoints of each window above. Eight replays exercised
movement, aim and fire. Slot 2 used neutral input. Across the nine processes,
including warm-up and shutdown, the bridge submitted 3,022,922 meshes
containing 29,025,975 strips. These totals count repeated submissions of
the same meshes. They don't measure the fraction of the whole frame that
can run independently of GX.

The first pass captured 26 pairs of original game frames. All 24 pairs
outside slot 2 matched exactly. One slot 2 capture was missing because its
output directory did not exist yet. After moving the captures to the
existing test directory, the repeat compared all three slot 2 pairs.
Updates 5985 and 6045 matched exactly. At update 6105, two of 3,210,816
pixels differed by one 8-bit level, the same difference as in the first
pass. This falls within the default tolerance and fails strict RGB equality.

In that repeat, verification independently drew a 132-vertex, 30-strip
mesh before GX setup and observed 1,579 covered pixels in the 64×64 mask.
The same mesh passed the loader comparison. All 1,305,631 submitted meshes
during the process matched the reference vertices and saved position and
normal data. The screen was locked and presentation timestamps were zero.
The comparisons validate original game frames and sampled gameplay only.
They do not establish a frame-rate improvement or validate intermediate views.

With `RISING_SUN_EAGL=native`, a 145-second boot from a fresh card created
a profile and reached the ship’s bunk room. The 73-second gameplay sample
ran at 29.96 game FPS and 100% game speed with zero audio underruns.
The test exercised keyboard, mouse, virtual gamepad, media filtering and
display changes at 3×. A separate 42-second deck replay checked quick and
numbered save restores, pause and resume, aiming, zoom, HUD, aspect and MSAA.
Both tests used disposable cards and state directories.

### Independent scene captures before HUD support on Apple M1

An earlier offscreen pass compared stage 6 with EAGL verification in the
same Enhanced build at 3×, 16:9, 100% field width, 2× MSAA and Performance
timing. Slot 2 used neutral input. The other eight cases used the campaign
movement, aim and fire sequence. Each replay had a disposable card and
state directory.

All 2,579 sampled updates matched on the recorded gameplay fields. All 54
pairs of complete game frames matched exactly in RGB, covering 173,384,064
pixels. The last counters across the nine verification processes included
warm-up and shutdown. All 3,031,249 bridge submissions matched the loader
and the original transform. The bridge still depends on GX state and
display-list calls.

The 27 independent Metal scenes contain 20,769 draw calls, including
1,708 actor draws. They include 61,091 particle quads. All 1,197 checked
texture mip levels matched the reference decoder. The last two columns
show mean absolute error per RGB channel, on a 0–255 scale, for each of
the three scene requests. Those errors include the missing HUD and effects.

| Checkpoint | Gameplay updates (inclusive) | Scene requests | Error at request | Error two updates later |
| --- | --- | --- | --- | --- |
| Deck combat | 2140–2490 | 2155, 2215, 2275 | 14.634, 38.496, 24.239 | 4.934, 17.295, 14.749 |
| Pearl Harbor boat, slot 2 | 5970–6450 | 5985, 6045, 6105 | 6.117, 6.412, 5.926 | 2.238, 3.139, 3.042 |
| Fall | 205–445 | 220, 280, 340 | 20.922, 34.353, 6.465 | 3.603, 2.964, 2.646 |
| Midnight | 275–575 | 290, 350, 410 | 3.075, 3.575, 2.662 | 2.538, 0.920, 0.949 |
| Pistol | 205–445 | 220, 280, 340 | 6.920, 7.262, 1.288 | 1.260, 1.081, 1.064 |
| Singapore | 205–445 | 220, 280, 340 | 4.581, 6.422, 1.854 | 0.915, 0.736, 0.797 |
| Gold | 205–445 | 220, 280, 340 | 10.827, 10.762, 1.416 | 1.985, 1.339, 1.255 |
| Kwai | 205–445 | 220, 280, 340 | 10.461, 10.418, 1.338 | 1.749, 1.172, 1.109 |
| Carrier | 180–420 | 195, 255, 315 | 5.568, 8.379, 1.439 | 0.985, 1.086, 1.215 |

Zero rejected submissions only covers hooked methods. A separate trace
of all known render methods returning from `ProcessPCode` on the boat
at 5985 and 6045 showed six further calls per scene. These comprised one
`Cpt_Color`, two `Msh_Color` and three direct `Draw_Texture` calls.
The second family included a 492-vertex strip. The color and array
readers now cover all six calls. This trace does not measure all HUD
or framebuffer operations.

### Frame alignment and pose lifetime

The first pass recorded 432 transform fallbacks in Singapore. A video
field interrupted a four-instance draw. Two of the instances were still
waiting for the FIFO. Resetting the queue at each update paired them with
subsequent transforms. The new test splits the same sequence across updates
and checks expiry both on capture and on consumption. The repeated
Singapore replay had zero transform fallbacks.

Separate reference replays on the deck, in Fall and on the boat requested
the frame at offsets of 0, 1, 2 and 3 updates. All nine samples were closest
at +2. The same fixed offset is now reported across every mission. This
does not alter the game clock, buffer additional frames in gameplay or
select the best image per sample.

An expanded comparison initially failed the deck pixel-count check.
Two original-path replays of update 2155 differed from each other on
9,964 pixels by up to two 8-bit levels. Requiring specialized pipelines
from the first draw made both paths repeatable in the deck retest.
The pixel limits stayed unchanged.

Two further replays with `--mode native --strict` bypassed the extra
verification work. Singapore matched exactly. Slot 2 matched on all
481 gameplay updates. One pixel at (1014, 599) differed by one level per
channel at update 5987. Strict equality failed for that pair. The native
pixel matched the separate reference run from the verification batch.
This passes the default tolerance and leaves a repeatability question.
Offscreen readback cannot establish display pacing or the performance
of continuous independent rendering.

With the opt-in geometry path enabled, a 145-second offscreen boot at
3× created a new profile on a disposable card and reached Day of Infamy.
The final 73-second gameplay sample ran at 29.96 game FPS, 29.98 updates
per second and 100% clock speed. One interval reached 50 ms and none
reached 100 ms. It recorded no audio underruns. An earlier run recorded
one underrun. These runs exercised keyboard, mouse, virtual gamepad,
media filtering, the frame counter and live display changes.

A separate 42-second replay from deck combat checked quick and numbered
saves and restores, pause and resume, controls, aiming, zoom, HUD, aspect
and MSAA. It used the same staged binary and a fresh test directory.

### HUD, lighting and continuous submission on Apple M1

The next run added color meshes, directional lighting on rigid meshes,
live screen and effect arrays, and positioned lettering. It repeated the
same nine cases, settings, inputs and six complete frame comparisons per
case. The test runs the reference alongside verification and uses separate
local save directories. It never writes the source checkpoint.

The gameplay fields agreed on all 2,579 updates. At shutdown the bridge
reported 3,004,673 verified submissions across the nine runs, with no
differences in vertex data or transform fallbacks. In a previous run,
the reference screenshot for Carrier at 257 had shown an adjacent view.
The capture worker now finishes a pending offscreen comparison before the
next frame can enqueue a second readback for the same screenshot request.
Carrier matched on all six pairs in the repeat.

The repeat passed the default RGB thresholds. Under `--strict`, 53 of
54 complete frame pairs matched. Two pixels in the boat frame at 5985
differed by one level. Keep strict equality open. Earlier runs also showed
variation at 5985 and 6105, including a difference of eight levels at
5985. The latter exceeded both thresholds.

The independent images are a separate comparison. The 27 images include
21,063 draws, 254 HUD draws and 764 glyphs. All 1,265 checked texture
levels matched. At the requested updates the mean error was 7.577.
At the fixed two-update offset it fell from 2.843 before HUD support to
0.847 after the HUD and lighting changes. The worst case was 3.798 on
the deck, where the two views have different motion blur. The boat's
gun barrels still lose surface detail. The independent results do not
establish visual parity.

| Checkpoint | Mean RGB error per capture at +2 | Stream start | Draws | Particle quads | Completed frames |
| --- | --- | ---: | ---: | ---: | ---: |
| Deck combat | 3.798, 0.682, 0.674 | 2285 | 82,255 | 194,130 | 90 |
| Pearl Harbor boat, slot 2 | 1.784, 2.687, 2.572 | 6115 | 185,280 | 1,026,975 | 90 |
| Fall | 1.688, 1.298, 1.247 | 350 | 18,673 | 262,890 | 90 |
| Midnight | 0.247, 0.307, 0.313 | 420 | 26,521 | 166,050 | 90 |
| Pistol | 0.434, 0.286, 0.247 | 350 | 84,780 | 470 | 90 |
| Singapore | 0.311, 0.159, 0.149 | 350 | 49,950 | 306,060 | 90 |
| Gold | 1.002, 0.444, 0.381 | 350 | 20,880 | 0 | 90 |
| Kwai | 0.795, 0.368, 0.311 | 350 | 85,410 | 235 | 90 |
| Carrier | 0.178, 0.253, 0.250 | 325 | 21,240 | 0 | 90 |

The private-target runs completed 810 command buffers containing 574,989
draws and 34,466,817 triangles. They reused 507,361 mesh buffers and
recorded 738,683 texture hits. The hooks reported no rejected inputs or
failed draws. The first test harness could wait indefinitely for an idle
interval when every video callback interrupted a scene. The test now
stops accepting new frames at the EAGL boundary and drains the queue
after the current scene finishes.

Two batches ran concurrently on the same GPU. Their GPU timestamps
include interference between queues. These counts establish continuous
submission and resource reuse. They do not measure sustainable frame
rates, display timing or the cost of a build with GX disabled.

The same staged build with `RISING_SUN_EAGL=native` created a new
profile and reached Day of Infamy in a 145-second offscreen boot. Its
74-second 3× gameplay window measured 29.96 game FPS, 29.98 updates per
second and 100% clock speed, with no intervals at or above 50 ms and no
DMA underruns. The test exercised the keyboard, mouse, virtual controller,
media filtering and display changes. A separate 42-second deck replay
verified quick and numbered saves and restores, pause, resume, controls,
aim, zoom, HUD, aspect and MSAA. These are checks of the playable path.

### Slot 2 particle isolation

An isolated repeat with the same binary and neutral input reproduced all
three independent boat images byte for byte in RGB. All 481 gameplay
updates matched. Two pixels on the complete frame at 6105 differed by
one level, while 5985 now matched. This passed the default thresholds
and failed strict equality at a different update.

At 3× and 2× MSAA, 90 private Metal scenes from update 6115 submitted
185,280 draws, including 1,026,975 particle quads. All 90 completed and
all 90 exceeded 16.67 ms between their recorded GPU start and end times.
These intervals overlap with other queued work. The numbers below use
mean host time between updates 6116–6205, with the original renderer,
verification, and private scene submission all running. Each row used
a separate process on the M1 with no other game process running.

| Private Metal pass | Mean wall time per update | Mean CPU time per update |
| --- | ---: | ---: |
| Full materials | 90.20 ms | 44.80 ms |
| Dedicated single-texture particle fragment shader | 68.38 ms | 42.11 ms |
| Diagnostic run omitting particle submissions | 35.96 ms | 35.92 ms |

The last two rows were temporary local experiments. The dedicated
shader omitted the generic material branches when fog and alpha testing
were disabled. Its three independent captures changed 19, 31 and 21
pixels by one level compared with the full shader. The omission probe
kept the reference effects and particle simulation intact. Neither
experiment changes the app or qualifies as a playable performance result.

To localize the cost, a separate probe projected the four corners of
each particle and summed the screen-clipped bounding box areas by batch.
This estimates overlap before depth and alpha tests. It does not count
actual fragment invocations. At 5985 the 395- and 722-quad alpha-blended
batches together covered 135.40 screen areas out of 143.88 across all
11,403 quads. At 6045 the same two batches covered 132.85 out of 140.97.
Zero vertex alpha accounted for only about 12% of total estimated area.

### Recorded Metal draws and particle optimization on Apple M1

In a repeat of the nine cases above, all 27 frozen scenes matched their
earlier Metal images exactly. The optimized and general shaders produced
identical RGB across 21,063 draws including 61,091 particle quads. On
the three slot 2 images, GPU times fell from 64.3, 63.0 and 63.1 ms to
36.7, 38.8 and 39.3 ms. These pairs use the same recorded resources and
command order without advancing gameplay.

The separate complete game replays agreed on 2,579 gameplay updates and
53 of 54 image pairs. Two pixels differed by one level in slot 2 at
5985. This passed the default tolerance and failed strict equality.
Comparing the independent scene with the game still gave a mean absolute
RGB error of 7.577 levels at the request and 0.847 at the fixed +2 offset.

All 810 continuous frames completed. With both paths active, all 720
frames outside slot 2 took under 16.67 ms of GPU time. All 90 boat frames
exceeded that threshold. During slot 2 updates 6116–6205 the mean wall
time per update fell from 90.20 to 52.62 ms. These are offscreen checks
with no display timing and include verification overhead.

### Suppressing reference geometry across the campaign

The next run used `--isolated` at the same nine checkpoints. Both
verification streams ran for 90 frames per checkpoint. In the isolated
stream the CPU skipped 523,053 known strip lists as units and consumed
3,134,953 other primitive commands without loading their vertices.
The display-list bridge submitted zero draws during these windows.
The independent pass submitted 574,989 draws and decoded 1,079 texture
levels without calling the reference texture decoder. The matched
control called it for every level.

The last private image in each window matched its control exactly. This
checks one resolved image per checkpoint across 810 completed frames. All 2,579
sampled gameplay updates agreed across the three paths. The 36 comparisons
after restoring the reference renderer were exact. Of the 54 earlier
complete game comparisons, one pixel at 5987 and two at 6105 in slot 2
differed by one level. This passes the default threshold. Repeating
reference captures across builds also produced two differing pixels at
6105. The independent Metal image is still distinct from the game image.

In slot 2, updates 6116–6205 averaged 34.41 ms of host time with reference
geometry suppressed. The Metal command buffers averaged 29.10 ms of GPU
time and peaked at 35.15 ms. All 90 exceeded 16.67 ms. The CPU and GPU
overlap, so these durations cannot be added. Some other replays overlapped
unrelated work on the host. Use those runs to check output and coverage
only. GX state commands, guest rendering code, copies and synchronization
remain active. This is an offscreen experiment and the app default is
unchanged.

### Switching back during the deck explosion

A separate replay started the private stream at update 2090, 50 updates
before the scripted deck input. An experimental return to the reference
renderer at 2181 left a stale blur texture. The two independent Metal
outputs agreed, but 2,252,529 pixels differed in the reference image
at 2184, with a maximum channel difference of 10. At 2186 the counts
were 734,409 pixels and two levels.

With the handoff guard, both streams rendered 106 frames, made 105
history copies and blended 104 times. The last frame had no history
dependency. The isolated run bypassed 91,150 strip lists and 463,963
primitive commands. It decoded 276 texture levels with no reference
texture calls. The private results matched exactly. At 2200 and 2202
both complete images matched the original replay pixel for pixel.
All 351 gameplay updates agreed, including movement, aim and fire.
The test covers the timing of the return to the reference renderer.
It does not establish pixel parity with the original during the blur.

### Packaged app checks

On the build used for the nine isolation checks, a 145-second offscreen
boot from a disposable card saved a new profile. During the 74-second
Day of Infamy gameplay window the playable path averaged 29.97 game FPS
at 100% clock speed. No DMA underruns or intervals of at least 50 ms
occurred across 2,218 frames in the measured window. The run used 3×
scale, media filtering, the native geometry bridge and Smooth Motion's
Adaptive setting (then called Native). It exercised keyboard, mouse,
virtual gamepad, the FPS counter and display changes. Display refresh
timing was not measured.

A 42-second deck-combat replay checked quick and numbered saves and
restores, pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA.
The original disc images and registered save states were read-only inputs.
The signed build with the blur handoff guard passed the same 42-second
replay and the separate strict explosion replay. All 113 automated tests
passed, including the checks against both local discs.

### Direct output on Apple M1

The three-way `--direct` comparison used one local state per mission,
3× internal scale, 2× MSAA and the Performance CPU setting. The control
rendered both paths. The candidate supplied the same Metal scene while
skipping the GX command payload. Every run used a separate card and
config directory. The deck case included scripted movement, aim and
fire. The boat replay used neutral input.

All 810 scenes reached the game output, including 574,989 draws and
1,956,810 particle quads. The command processor advanced over 14,713,185
bursts. The test observed zero bridge submissions, primitive callbacks
or display-list substitutions during the direct intervals. The
offscreen reference, control and candidate agreed at all 2,579 sampled
gameplay updates. The last Metal resolve in each window matched the
control, and all 36 post-restore comparisons were exact.

The two transfers per mission sampled below were byte-identical to their
source resolves. The last two columns compare those same game captures
against the original renderer, in mean absolute 8-bit RGB levels. Slot 2
in this earlier build shows a darker hull and less detail on the mounted guns.

| Replay | Gameplay updates | Native frames | First error | Second error |
| --- | ---: | ---: | ---: | ---: |
| Deck combat | 351 | 90 | 0.692 | 0.710 |
| Pearl Harbor slot 2 | 481 | 90 | 3.179 | 2.807 |
| Fall | 241 | 90 | 1.274 | 1.209 |
| Midnight | 301 | 90 | 0.320 | 0.355 |
| Pistol | 241 | 90 | 0.247 | 0.246 |
| Singapore | 241 | 90 | 0.164 | 0.141 |
| Gold | 241 | 90 | 0.382 | 0.382 |
| Kwai | 241 | 90 | 0.311 | 0.312 |
| Carrier | 241 | 90 | 0.249 | 0.250 |

Two original-versus-control captures in slot 2, at 6105 and 6179,
differed by one channel level on two pixels each. These pass the normal
tolerance and fail strict equality. The independent shading differences
above are much larger. The campaign replays shared the GPU at times
and should only be used for correctness.

The particle clipping retest covered all nine candidates.
Three stills, two in-stream transfers and the final resolve per case
matched the previous native images exactly, 54 comparisons in total.
Both restored images per case also matched the original. A separate
strict deck explosion test bypassed decoding for 106 frames, with
105 history copies and 104 blends. All 106 blits completed, all 351
gameplay updates matched and the two post-release images matched.

### Display and save checks

Separate visible slot 2 runs with no competing replays measured 30.63
displayed FPS both with the normal scene worker and with the pre-GX
mesh bridge. Both displayed six additional views over 480 updates,
with zero lost callbacks or DMA underruns. Game rates were 29.97 and
30.06 FPS respectively. These two modes still use the GX decoder.

In the first direct presentation test, all 90 real views from updates
6117–6206 had display timestamps. The display averaged 30.51 FPS, with
no intermediate views. Metal scene draws averaged 22.05 ms, peaking at
23.98 ms. All exceeded 16.67 ms. The broader 5970–6250 window matched
281 gameplay samples but had four audio underruns and a 275 ms host
interval at 6116. The display probe now prepares a private scene and
its pipelines on a background thread, then validates the surface size
before attaching the presentation queue. On the next test the 6116
interval fell to 39 ms. The return to the reference renderer still
needed attention.

Three visible retests sampled the same 481 updates, 5970–6450. Each
matched the gameplay trace and delivered all 90 direct frames, with
no intermediate views. The display column covers the 90 frames. Game
rate, clock and underruns cover the full window, including both transitions.

| Slot 2 test | Display FPS | Game FPS | Clock | DMA underruns |
| --- | ---: | ---: | ---: | ---: |
| Prepare pipelines early, verify vertices outside the interval | 30.17 | 29.24 | 97.6% | 6 |
| Use playable bridge outside the interval | 30.00 | 30.05 | 100.3% | 1 |
| Also retire the last copy on a background thread | 29.67 | 28.10 | 93.8% | 21 |

All three failed the full performance check. The second run had a
single underrun at 6210 after returning to the reference path. In
the last build the background worker takes ownership of the finished
scene and reports completions from a snapshot of its counters. The
6207 handoff interval fell from 49 to 40 ms, but stalls also occurred
before the stream began on the last run. Free disk space was below
1 GiB. These runs do not isolate the cause of the broader regression.
The latest scene pass averaged 23.94 ms on the GPU. Retest under
stable host conditions before drawing a performance conclusion or
enabling the direct path for players.

A separate 145-second offscreen cold boot with the bridge saved a profile
on a disposable card. Day of Infamy averaged 29.97 game FPS and 100%
speed for 73 seconds. There were no audio underruns or 50 ms intervals
in those 2,188 frames. The feature test hit a 1,206 ms interval while
other replays were running. Repeating it alone passed quick and numbered
saves and restores, pause, telemetry, controls, aim, zoom, HUD, aspect and
MSAA. Those are playable-path tests. The direct experiment starts from
a save and has no coverage for writing a state mid-bypass.

### First sustained presentation test on Apple M1

These measurements used a 60 Hz display, 3× scale, 2× MSAA and the
Performance CPU setting. Each visible replay ran alone, with the game
and display clocks measured separately. All 2,579 gameplay samples
agreed with the offscreen control. The test recorded 2,651 direct
frames including eight warmup frames per case. There were no audio
underruns or lost real frames in the measured windows. Every game
clock ran at 100% to the nearest percent.

| Checkpoint | Updates | Game FPS | Display FPS | Without midpoint | Longest gap (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Deck combat | 351 | 29.97 | 54.96 | 58 | 33.33 |
| Pearl Harbor slot 2 | 481 | 30.10 | 30.13 | 481 | 50.00 |
| Fall | 241 | 29.97 | 59.88 | 0 | 33.33 |
| Midnight | 301 | 29.97 | 59.90 | 0 | 33.33 |
| Pistol | 241 | 29.97 | 59.87 | 0 | 33.33 |
| Singapore | 241 | 29.97 | 60.00 | 0 | 16.67 |
| Gold | 241 | 29.97 | 60.00 | 0 | 16.67 |
| Kwai | 241 | 29.97 | 59.75 | 1 | 33.33 |
| Carrier | 241 | 29.97 | 59.87 | 0 | 33.33 |

Gold and Singapore passed the full timing check. A single missed refresh
can fail the 25 ms interval check even if every update has a midpoint.
90 and 120 Hz have synthetic tests only. GPU work in slot 2 averaged
21.01 ms for one scene. The timing guard declined a second full scene.

The deck explosion previously suppressed extra views during motion blur.
After sharing the last real frame's history across all its views, deck
combat delivered all 351 pairs at 59.91 displayed FPS and 29.97 game FPS
with no audio underruns. A 33.33 ms gap remained. The separate strict
`--views --blur-handoff` test completed 106 real frames and 105 extra
views, with 105 history writes and 104 blends. The two sampled midpoints
each differed from both endpoints. Both restored renderers matched the
reference images at updates 2200 and 2202.

### Missing materials in Pearl Harbor

The first timing build missed ten textured lists in the slot 2 still at
5985. The comparison checked only recognized draws. Eight lists used the
rigid lightmap material, and two used the single-texture environment
material. The static dispatch hook restored hull and gun detail. With
the same camera and inputs the native draw count rose from 1,991 to
2,001 and the triangle count from 105,662 to 107,909. Against the fixed
two-update reference, mean absolute RGB error fell from 1.784 to 0.466
at 5985 and from 2.687 to 0.446 at 6045. Shading differences remain.

### Native render pass validation

After restoring the static materials, the two direct transfers in slot 2
had mean RGB errors of 0.451 and 0.429. The first run had a separate
three-pixel difference between the original and verification renderers at
6138, with a maximum difference of 18. This failed the ordinary reference
check. An immediate repeat on the same binary matched at 6138. At 6105
two pixels differed by one level. The larger difference has not been
explained. No image tolerance was relaxed.

The visible repeat after restoring materials delivered 481 real frames
and two midpoints. The game averaged 29.97 FPS at full speed with no
audio underruns. Display output averaged 30.13 FPS with a maximum gap of
50 ms. Real and extra passes combined averaged 18.63 ms on the GPU per
update over the 489 submitted frames including warmup. A test with
in-pass depth clears delivered nine midpoints at 30.56 displayed FPS,
with 19.05 ms per update. The runs do not establish a speedup.

With the binding reuse and depth changes together, all 90 native
comparisons matched the prior build exactly across the nine missions.
Each checkpoint supplied three frozen scenes, two triplets of previous,
interpolated and current poses, and the last resolve. The Metal API
validation layer caught an invalid deferred store on the split-pass
reference during development. The fixed reference attaches the resolve
texture only on its last pass. Tests compare overlapping quads across
multiple depth clears on an odd-sized surface at 1×, 2× and 4× MSAA
when supported. A separate test changes the sampler and palette on a
reused mesh and checks the result against a full rebind.

A subsequent image change applied the pixel-center correction to
scene vertices. Three frozen scenes were submitted at the same poses
while varying only that correction. The reference was always the
capture two updates after the request. Moving by 1/12 of a native
pixel reduced the mean error at all three locations. Reversing both
axes increased it. The tests also check coverage at subpixel edges
on a 64 × 32 target with clip W of 1 and 4.

| Checkpoint and update | No shift | Corrected | Opposite direction |
| --- | ---: | ---: | ---: |
| Fall 220 | 1.688 | 1.454 | 2.021 |
| Deck combat 2155 | 3.798 | 3.704 | 3.918 |
| Pearl Harbor slot 2 5985 | 0.466 | 0.392 | 0.580 |

The corrected build passed `--views` at all nine checkpoints. The 27
still comparisons saw 47 draws from statically translated materials
and no missing textured lists. Average error against the fixed
two-update follow-up fell from 0.636 to 0.547. Error improved in
every still and in all 18 direct samples, whose mean fell from 0.451
to 0.368. These are separate comparisons against the reference renderer.
All 18 output transfers preserved every RGB byte of the Metal resolve.

| Direct replay | First error | Second error |
| --- | ---: | ---: |
| Deck combat | 0.501 | 0.524 |
| Pearl Harbor slot 2 | 0.379 | 0.358 |
| Fall | 1.078 | 1.010 |
| Midnight | 0.248 | 0.281 |
| Pistol | 0.211 | 0.211 |
| Singapore | 0.141 | 0.118 |
| Gold | 0.324 | 0.324 |
| Kwai | 0.256 | 0.256 |
| Carrier | 0.202 | 0.204 |

Over nine 90-frame intervals the independent renderer completed 810
real frames with 576,339 recorded draws, including 1,956,810 particle
quads. It produced 801 midpoints, skipping the first frame of each
interval to acquire the previous pose. No scene used the mesh bridge
while the decoder was bypassed. Each sampled midpoint differed from
both real endpoints. All 2,579 gameplay samples agreed between the
original, verification and direct replays. The inputs were the registered
scripts described in [Performance](Performance.md), including neutral
input for slot 2 and movement, aim and fire on deck.

The complete original and verification captures differed at 6179 in
slot 2 on two pixels by one level. This passes the normal tolerance.
All 36 post-restore comparisons were exact. A separate strict deck
explosion test also passed. Its 106 direct frames and 105 midpoints
used 105 history writes and 104 blends. The four post-restore checks
at 2200 and 2202 were exact. These offscreen runs shared the GPU and
cannot establish frame pacing.

### Measured frame pacing after the visual fixes

On a 60 Hz M1 Mac, the same signed binary ran each `--sustain`
checkpoint separately at 3×, 16:9, 2× MSAA and the Performance CPU
setting. The renderer produced 2,651 real images including warmup and
transferred all 2,651. The mesh bridge submitted zero draws in the
direct intervals. All 2,579 measured updates matched the gameplay
control. The clock ran at 100% to the nearest percent in each case.
No real presentations were lost and no audio underruns were recorded.

CPU times are per measured game interval. GPU times include **all**
views in a game update, including eight warmup updates per case.
The GPU figure covers the scene command buffer. It excludes subsequent
display work. The CPU and GPU overlap.

| Checkpoint | Updates | Game FPS | Display FPS | Without midpoint | Longest gap (ms) | CPU mean (ms) | GPU mean (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Deck combat | 351 | 29.97 | 59.91 | 0 | 33.33 | 17.96 | 13.49 |
| Pearl Harbor slot 2 | 481 | 29.98 | 30.19 | 478 | 50.00 | 29.31 | 18.67 |
| Fall | 241 | 29.97 | 59.50 | 3 | 33.33 | 13.58 | 13.61 |
| Midnight | 301 | 29.97 | 60.00 | 0 | 16.67 | 12.96 | 13.41 |
| Pistol | 241 | 29.97 | 60.00 | 0 | 16.67 | 13.12 | 13.41 |
| Singapore | 241 | 29.97 | 60.00 | 0 | 16.67 | 15.56 | 13.66 |
| Gold | 241 | 29.97 | 60.00 | 0 | 16.67 | 12.33 | 13.23 |
| Kwai | 241 | 29.97 | 59.87 | 1 | 33.33 | 15.05 | 14.22 |
| Carrier | 241 | 29.97 | 59.88 | 0 | 33.33 | 11.53 | 13.31 |

Four checkpoints passed all timing requirements. Deck combat and
Carrier delivered every pair with one missed refresh each. Kwai
and Fall missed one and three pairs. The deck gap occurred at 2193
and the carrier gap at 315. A game clock of 29.97 Hz produces 59.94
images per second with one midpoint per update. Record the phase
against actual display callbacks before attributing isolated gaps
to a GPU stall.

Slot 2 delivered just three midpoints in 481 updates. Its 489 recorded
scenes contained 5,525,844 particle quads. The GPU timing rule leaves
30 ms for a pair. The average of 18.67 ms per update with almost no
extras leaves too little room to repeat the full scene. The earlier
[particle measurements](#slot-2-particle-isolation) identify the two
large smoke batches as the first place to test a cheaper second view.
Keep the real frame intact and check occlusion at railings, ship edges
and both gun barrels. The direct renderer remains experimental.

### Packaged build after the visual fixes

All 132 project tests passed, including both disc checks. All 51 focused
EAGL tests passed again with Metal validation, AddressSanitizer and
UndefinedBehaviorSanitizer enabled. The 60, 90 and 120 Hz test cases
exercise synthetic poses and intermediate resolves. Only 60 Hz has
measurements from a physical display.

The staged app also passed a 145-second offscreen boot from a fresh
card, saved a new profile and entered Day of Infamy. The run used the
playable `RISING_SUN_EAGL=native` bridge, Adaptive motion (then called
Native), media filtering and 3× graphics. Keyboard, mouse, virtual gamepad, counter and
display toggles were exercised. The 74-second gameplay window averaged
29.98 game FPS at 100% speed with no audio underruns or intervals of
50 ms or more in 2,218 frames.

A separate 42-second deck replay passed quick and numbered saves
and restores, pause, telemetry, controls, aim, zoom, HUD, aspect and
MSAA checks. The five captures covered objectives, gameplay, pause,
16:10 and 21:9. Both app tests used disposable data. That run did
not cover a save request during the experimental decoder bypass.

### Particle shading and isolated pair timings on Apple M1

The particle program now truncates scaled UVs toward zero and folds them
into the same signed 24-bit range using floating-point operations. It
rejects a zero sampled alpha before applying the tint. Read-only depth,
flat tint and the two supported RGB blend equations remain prerequisites.
The general material keeps its separate integer implementation. Metal
tests compare negative fractions, both sides of the signed wrap, clamp,
repeat, mirror, transparent texels and filtering against that material.

On slot 2, alternating the shaders on a single recorded pair of views
identified the coordinate conversion as a measurable cost. A longer
comparison used the same timing instrumentation on both builds. Both
runs used neutral input at 3× and 2× MSAA, warmed up at 6115 and measured
89 forced view pairs at 6116–6204.

| GPU work per pair | Mean | 95th percentile | Maximum | Over 30 ms |
| --- | ---: | ---: | ---: | ---: |
| Previous shader | 38.65 ms | 47.77 ms | 50.27 ms | 89 |
| Revised shader | 36.67 ms | 44.10 ms | 47.38 ms | 89 |

The complete offscreen comparison repeated at 36.76 ms per pair. At
all nine checkpoints, all 90 native images matched the previous build
byte for byte. The three replays agreed at 2,579 gameplay updates.
The 810 real and 801 intermediate views used the existing campaign
inputs. Reference and verification captures differed by one level on
two pixels at 5985, one at 5987 and two at 6105 in slot 2. Every other
reference comparison was exact. The other eight visual checks shared
the GPU and are excluded from timing results.

Separate diagnostics tried shading the largest smoke layers only once
per pair. The two real captures were unchanged, but reusing their
visibility after moving the camera changed ship edges in both midpoints.
Clipping billboards to their alpha footprint also changed interpolation
at surviving pixels. Neither experiment is enabled.

In a separate unlocked 60 Hz replay, slot 2 delivered all 481 game
frames, 65 intermediate frames and no audio underruns. Game speed was
100% at 29.99 game FPS. Display output measured 34.06 FPS, up from
30.19 with three intermediate frames in the earlier run. CPU time
averaged 31.41 ms and reached 33.37 ms at the 95th percentile.
The longest display gap was 50 ms. The sustained test failed because
416 updates lacked a midpoint, the rate was below 59.4 FPS and a gap
exceeded 25 ms. The game frame rate and displayed rate measure
different work.

The improvement was concentrated near the end. The new
`longest_unpaired` report field records the first and last update of
the longest stretch without an intermediate image. Zero-time callbacks
do not count. On this run the stretch was 5970–6362, all 393 updates
at the start. No intermediate frames appeared in the expensive
6115–6204 interval. The 65 extras came at 6363–6406, 6417–6436 and
6450. The remaining problem is the sustained cost of rendering the
two views in the smoke, even after the shader change.

### Saving during the decoder bypass

The original save-state format has no representation of an outstanding
native FIFO window or its queued Metal work. In an initial local test,
a save at 2330 reloaded successfully. Repeating the experiment on
deck at 2317 left the reference decoder reading invalid opcodes. The
restored process stalled on that update. A successful save at a single
point did not show the entire interval was safe.

The [CPU-side cache](../runtime/Eagl.hpp) now records pending slots
and requests the end of direct rendering at the next frame boundary.
It respects the existing blur handoff and waits for queued signals and
old bursts. [Enhanced](../runtime/Classic.cpp) sends the normal save
request to the host after reference rendering resumes. Repeated requests
for the same slot coalesce. Loading another state cancels requests from the
previous timeline. A host pause invalidates motion history while retaining
deferred saves. The save format is unchanged.

On the deck fixture both processes requested slot 1 at update 2317.
The reference control saved immediately. The direct interval ended at
2318 with 33 completed transfers. The stream retired at 2319. The host
issued the deferred write at 2320, about 100 ms after the request.
Loading each file in a fresh process reproduced those respective ticks.
The two restores agreed on 101 updates from 2379 through 2479 and on
every RGB byte at 2379, 2381, 2439 and 2441. The first two restored images
also matched uninterrupted play. This is one live save on deck after
movement, aiming and firing. It does not cover a save during an active
blur, game pause, cinematic or mission transition.

The combined build passed 139 project tests with both local discs.
All 58 focused tests also passed with Metal validation, AddressSanitizer
and UndefinedBehaviorSanitizer. A fresh 145-second offscreen packaged
boot using the native bridge saved a profile. Its 74-second gameplay
sample held 29.98 game FPS at full speed with no audio underruns and
no intervals of 50 ms or more. The separate 42-second packaged deck
test passed quick and numbered saves and restores, pause, controls,
telemetry, aiming, zoom, HUD, aspect changes and MSAA. These two app
checks used the bridge outside the experimental direct interval.

### Direct VI registration and shared particle rendering on M1

The native renderer can exchange its final Metal texture with the VI
pool and register it directly. A synthetic test retains the original
image through seven more submissions at 1× and 2× MSAA. It checks both
images after the ring wraps and rejects incompatible replacements.
A second test compares both views byte for byte with independent passes
on a 65 × 33 target. It moves an occluder across smoke, clears depth and
draws a textured overlay. The same comparison exercises independent
passes at 1× and with motion blur active.

Sharing particle color still requires independent depth. In four local
captures at updates 6118, 6137, 6178 and 6201, only 41–48% of the depth
samples agreed between the two views. The shared pass tests all four
samples independently. Rounding the resolve as two normalized floats
also changed edges by one channel level. The integer rounding rule
removed those differences in the sampled images.

The following runs used the Pearl Harbor boat checkpoint, neutral input,
3× resolution and 2× MSAA. The offscreen timing runs serialized GPU
commands for updates 6116–6204. Each row covers 89 pairs after one
warmup update. The previous run predates the output exchange. These
are measurements of successive builds.

| GPU time per pair | Mean | 95th percentile | Maximum | Over 30 ms |
| --- | ---: | ---: | ---: | ---: |
| Independent passes | 36.76 ms | 44.32 ms | 46.47 ms | 89 |
| Shared particles | 31.26 ms | 38.47 ms | 42.81 ms | 64 |

The 60 Hz display runs below used updates 5970–6450. Both builds
exchanged and registered 489 textures directly including warmup.
All 481 measured game frames reached the display in each run. Neither
run had an audio underrun.

| Presentation | Game FPS | Display FPS | Midpoints shown | Longest gap | Mean CPU |
| --- | ---: | ---: | ---: | ---: | ---: |
| Independent passes | 30.10 | 32.10 | 31 | 50.00 ms | 29.67 ms |
| Shared particles | 30.07 | 48.05 | 288 | 33.33 ms | 29.58 ms |

With sharing, 42 midpoints appeared in the 89-update smoke interval,
up from zero. The first 153 updates, 5970–6122, had none. The run
still failed sustained presentation on 193 unpaired updates, display
rate and maximum gap. A second run with per-command logging reached
46.77 display FPS and showed 266 midpoints. Single-view GPU time
averaged 21.42 ms at 5990–6019, above the 20 ms trial threshold.

A disposable diagnostic build forced a midpoint whenever poses
were available. It reached 56.29 display FPS with two audio underruns
and a 66.67 ms gap. That override is excluded from Enhanced. Reducing
the cost of the first part of the scene remains necessary.

The standard offscreen comparisons used the nine registered checkpoint
scripts. All three modes agreed on 2,579 updates. All 108 sampled
full-game comparisons matched and the 90 native images matched the
prior native build byte for byte. The full-game checks include reference
frames before and after handoff. They do not establish pixel equivalence
between every native scene and the reference renderer. All 810 direct
registrations succeeded. Of 801 midpoints, 445 used the shared pass
across deck combat, Pearl Harbor, Fall, Midnight and Singapore. The other
356 used separate passes. These parallel replays test correctness only.

A separate deck explosion run registered 106 direct frames, copied
105 history images and blended 104. Only one pair used the shared pass.
All four full-game captures agreed with the reference. The deck save
test repeated the write at 2320, the 101-update restore comparison and
all four image comparisons successfully.

### Campaign display check with direct registration

The same signed binary ran the nine checkpoints serially on a 60 Hz
M1 display at 3× and 2× MSAA. The first pass matched all 2,579 gameplay
updates against the offscreen controls. Including warmup, it registered
2,651 direct frames and shared particles on 1,330 pairs. The bridge
submitted zero draws inside the direct intervals.

The first carrier run failed. Update 257 took 351.22 ms of wall time
and reported 14.50 ms of CPU work. The display gap was 350 ms. Metal
reported zero for the midpoint timestamps at 257 and 258. The audio
counter recorded three underruns during the measurement. The timing
log identifies the stall but does not establish its cause. This run
has no verified display FPS.

The isolated carrier repeat delivered all 241 game frames and all
241 midpoints without an audio underrun. It still had a 33.33 ms gap.
The table uses this repeat for carrier. A pass requires the gameplay,
clock and audio checks, at least 59.4 displayed FPS, a midpoint on each
update and no gap above 25 ms.

| Window | Updates | Game FPS | Display FPS | Unpaired | Max gap, ms | Sustained |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Deck combat | 351 | 29.97 | 59.83 | 0 | 33.33 | Fail |
| Boat, slot 2 | 481 | 30.07 | 48.05 | 193 | 33.33 | Fail |
| Fall | 241 | 29.97 | 60.00 | 0 | 16.67 | Pass |
| Gold | 241 | 29.97 | 59.88 | 0 | 33.33 | Fail |
| Kwai | 241 | 29.97 | 59.50 | 1 | 33.33 | Fail |
| Midnight | 301 | 29.97 | 59.90 | 0 | 33.33 | Fail |
| Pistol | 241 | 29.97 | 59.63 | 1 | 50.00 | Fail |
| Singapore | 241 | 29.97 | 59.88 | 0 | 33.33 | Fail |
| Carrier (repeat) | 241 | 29.97 | 59.88 | 0 | 33.33 | Fail |

In the nine runs with valid timestamps, 193 of 195 missing midpoints
came from slot 2. All 195 lacked a composed intermediate image. The
pistol replay missed its first measured midpoint at 205. The interval
from the real image at 205 to the midpoint at 206 was 50 ms. Deck
combat, Gold, Midnight, Singapore and the carrier repeat delivered
every midpoint but had at least one long interval. Future timing work
needs to address both scene cost and presentation cadence. These
measurements cover short windows at 60 Hz only.

The staged package used the benchmarked executable. A fresh 145-second
offscreen boot saved a profile on a disposable card. The 74-second
gameplay sample ran at 100% clock and 29.97 game FPS. All 2,218 frame
intervals were under 50 ms and there were no audio underruns in that
sample. The separate 42-second deck test passed quick and numbered
saves and restores, controls, pause, telemetry, aim, zoom, HUD, aspect
and MSAA. The captures showed the title, save prompt, first mission,
deck objectives, pause menu and 16:10 and 21:9 views. Both packaged
tests used the playable bridge. They do not exercise continuous
decoder bypass across an entire mission.

All 144 project tests passed with both local discs. All 63 focused
renderer tests passed again with Metal validation, AddressSanitizer
and UndefinedBehaviorSanitizer. The display tests reject repeated
sources and simultaneous timestamps and preserve diagnostics for
failed runs.

### Continuous play on Apple M1

These tests use `RISING_SUN_EAGL=direct` and a separate reference
process. For every checkpoint, the two processes agreed on map, level,
update, field of view, input evidence, shots, ammo and timer across the
whole window. All 2,579 measured updates and nine preceding frames
registered directly. These are short scripted sequences from local
states. Full mission playthroughs still need verification.

The strict run captured six frames per checkpoint **during takeover**.
The table reports mean absolute error in 8-bit RGB levels against each
build's own reference at the same update. Both runs used 3×, 16:9 and
2× MSAA. The second run used coverage centroids, quantized fog and
per-emitter fog selection. Every image improved, but all 54 still
failed exact equality. The largest residuals in Fall include the bridge
girders. Timing from these parallel capture runs is excluded.

| Checkpoint | Updates | Before | After |
| --- | ---: | ---: | ---: |
| Deck combat | 351 | 0.624 | 0.586 |
| Pearl Harbor slot 2 | 481 | 0.379 | 0.348 |
| Fall | 241 | 1.190 | 0.913 |
| Gold | 241 | 0.533 | 0.521 |
| Kwai | 241 | 0.429 | 0.422 |
| Midnight | 301 | 0.227 | 0.192 |
| Pistol | 241 | 0.284 | 0.280 |
| Singapore | 241 | 0.169 | 0.160 |
| Carrier | 241 | 0.179 | 0.173 |

A separate 60 Hz slot 2 run at the same settings showed 481 game frames
and all 263 composed midpoints. It averaged 29.97 game FPS at 100% speed
with zero audio underruns. Presentation averaged 46.25 FPS. The longest
display gap was 50 ms. Of the 218 unpaired updates, 172 were consecutive
at the start, from 5970 to 6141. This fails the sustained test.

The Settings test now waits for the renderer to resume direct play
after a quick restore. It exposed a lost slot request when closing
Settings changed the motion generation. With the fix, the app deferred
slot 1 at update 2213, retired the native frame at 2215 and accepted
the write at 2216. Loading that slot rewound the game and resumed play.
The feature test checks both deferred writes, the files on the disposable
card, the actual restores, the Start menu, live aspect changes and 4× MSAA.

### Fresh campaign and slot 2 retest on M1

A fresh profile exposed 13 missed draws in the first mission. All came
from the untextured world color material with point lights. The renderer
now reads its light list and normal transform separately from those of a
rigid mesh. Tests check empty and invalid lists, lit pixels, and resetting
the inherited normal on the next frame. Preparing Metal targets on a
worker also removed the long first-use pause in this retest.

The 145-second packaged boot used the direct path, a disposable card,
3× resolution, 4:3 and 1× sampling. It registered 2,310 consecutive
game frames after qualification, with 742,607 native draws, no missed
draws and no bridge submissions. The 74-second gameplay sample ran at
29.97 game FPS and 100% speed. All 2,218 intervals were under 50 ms
with no audio underruns. Captures showed the title, save prompt and
opening ship interior. This boot test covers a different aspect and
sample count from the widescreen campaign tests.

A separate unlocked run of slot 2 at 3×, 16:9 and 2× MSAA agreed
with reference gameplay on all 481 updates. The screen showed all
481 game frames and all 281 generated intermediate views at 47.51 FPS
with a maximum gap of 33.33 ms. The game ran at 100% speed without
audio underruns. The 200 missing intermediate views included updates
5970–6117 in a single stretch. This still fails sustained 60 FPS.

### Continuous display after the particle UV bounds check

The 60 Hz M1 display runs below used `--play --sustain` one at a time.
Each run compared gameplay with a separate reference process and used
3× resolution, 16:9 and 2× MSAA. These results include the UV bounds
check and precede the five additional material hooks listed in phase 6.
No visual comparison ran during these timing measurements.

| Checkpoint | Game frames | Display FPS | Missing midpoints | Longest interval (ms) | Sustained |
| --- | ---: | ---: | ---: | ---: | --- |
| Deck combat | 351 | 59.83 | 0 | 33.33 | Fail |
| Pearl Harbor slot 2 | 481 | 51.78 | 130 | 50.00 | Fail |
| Fall | 241 | 56.63 | 27 | 33.33 | Fail |
| Gold | 241 | 60.00 | 0 | 16.67 | Pass |
| Kwai | 241 | 59.75 | 1 | 33.33 | Fail |
| Midnight | 301 | 60.00 | 0 | 16.67 | Pass |
| Pistol | 241 | 59.75 | 0 | 33.33 | Fail |
| Singapore | 241 | 59.75 | 0 | 33.33 | Fail |
| Carrier | 241 | 58.88 | 8 | 33.33 | Fail |

All nine ran at 29.97 game FPS and 100% speed with zero audio underruns.
The screen showed all 2,579 game frames and 2,413 generated midpoints.
The 166 missing midpoints were never generated. On the boat, the longest
stretch at game cadence fell from 148 updates to 23. The comparison is
between single runs, so the magnitude of that change may vary. Deck
combat, Pistol and Singapore failed only the 25 ms maximum interval.
This is a pacing issue even when every generated view reaches the display.

All 130 absent midpoints in slot 2 fell in the first 240 updates,
5970–6209. Only six of those 130 updates recorded more than 33.37 ms
of CPU time. Updates 6210–6450 produced all 241 midpoints despite
higher mean CPU time in that interval. An average across the entire
boat replay hides the difference. Check GPU cost and view admission
during the first eight seconds separately from delivery to the screen.

A separate trial with early depth testing in the masked shader reached
52.80 FPS on the boat. It also had one audio underrun, three unshown
midpoints and incorrect additive blending in the paired regression.
That shader change was removed.

### Verification with five additional material hooks

The continuous renderer agreed with the reference on 2,579 gameplay
updates across nine checkpoints after the environment, second UV and
rigid fade additions. Each replay compared six images at fixed game
updates. Eight checkpoints completed in the parallel run. Carrier
qualified at update 187, after the required start at 180. Repeating
Carrier alone qualified at 162 and covered the original window.

All 54 images failed strict RGB equality. Across 173,384,064 pixels,
34.69% differed in at least one channel. The mean absolute channel
error was 0.399 on a scale of 0 to 255. At 0.088% of pixels a channel
differed by more than 32 levels. The largest error was 217 at pixel
(1189, 379) in slot 2, update 6047. Fall had the largest mean error
at 0.914. These figures describe the differences and do not change
the pass criteria.

Against the earlier continuous Metal build, 50 of the 54 captures were
byte-identical. Four deck combat images changed by at most four levels
per channel. Mean error on deck against the game reference fell from
0.5855 to 0.5785. This comparison measures how the native implementation
changed. It does not establish equivalence with the original game.

A subsequent on-screen slot 2 run overlapped another game replay and
compilation. It recorded 22.70 display FPS and 107 audio underruns.
It failed the speed check and is excluded from the isolated timing
comparison above.

### Start during a native frame

The packaged deck test caught a pause during the 4× MSAA segment. Both
save requests were accepted and both loads rewound the game, but one
rendering error occurred while switching to the Start menu. The field
callback had cleared the gameplay flags while the native renderer still
owned the draw. The regression test now changes the flags mid-frame
during qualification and direct submission and checks that capture stops
at the frame boundary.

The same packaged test passed after the fix. All 62 frames in the 4×
segment reached the video interface before the handoff, with zero
errors. The test used a disposable card and covered quick save, slot 1
in Settings, both restores, Start and resume, several aspect ratios and
the MSAA change. The five captures showed the gameplay HUD, objective
text, two aspect changes and the pause menu. The full suite passed 152
tests with both local discs available. A separate run of the 71 EAGL
tests passed with Metal validation, AddressSanitizer and
UndefinedBehaviorSanitizer.

A second 145-second packaged test started with a fresh card and the
opening mission at 3×, 4:3 and 1× sampling. The native path registered
2,298 consecutive frames with 742,527 draws, zero bridge submissions
and zero reported draw errors. During the measured 73 seconds of
gameplay it maintained 29.97 game FPS at 100% speed. None of the 2,188
intervals reached 50 ms. There were no audio underruns in that window.
The test also exercised the keyboard, mouse and virtual gamepad. The
offscreen test cannot establish a display rate.

### Back-to-back slot 2 runs

The 60 Hz display retest used the same neutral boat replay, 3× resolution,
16:9 and 2× MSAA. It ran the build with the Start fix first and the
earlier build from the nine-checkpoint table second, then repeated the
build with the Start fix. All three runs agreed with the reference
on all 481 measured updates and displayed all 481 game frames. None
met the sustained target.

| Build | Game FPS | Display FPS | Midpoints shown | Longest gap (ms) | Mean CPU (ms) | Audio underruns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Five material hooks and Start fix | 29.97 | 43.14 | 211 | 66.67 | 30.57 | 2 |
| Earlier UV bounds check | 29.97 | 51.59 | 348 | 50.00 | 30.34 | 0 |
| Start fix repeat | 29.93 | 48.03 | 294 | 50.00 | 31.99 | 1 |

The first run of the newer build showed 12 intermediate views in the
first 240 updates and 199 in the remaining 241. Its first 162 updates
ran without a midpoint. The repeat showed 65 and 229 respectively.
Both newer runs underperformed the earlier build and had audio
underruns. Keep direct play opt-in. Isolate GPU time and the decisions
to skip views in the first eight seconds before attributing the
difference to any individual change.

### Slot 2 shading and display timing on M1

These measurements precede the framebuffer sizing and blur fixes below.
The direct path rendered to a 2389 × 1344 target.

At 3×, 16:9 and 2× MSAA, a trace of the boat replay before the shader
changes showed 307 of 481 midpoints. All 174 omissions fell in the first
240 updates. A single-view cost above 20 ms accounted for 79 decisions,
and the six-update cooldown accounted for 93. Two more updates lacked a
midpoint in that window. Of 68 paired GPU measurements, 33 exceeded 30 ms.

At update 5985, repeatedly drawing the same pair took a median of
32.58 ms on the GPU. Omitting particles for diagnosis took 15.56 ms.
Omitting everything except particles took 22.87 ms. Both measurements
include setup and resolve. The release renderer keeps all draws, both
samples and the selected resolution.

The faster channel conversion and fog calculations left two isolated
overruns at 30.529 and 30.224 ms in a trial. The old policy dropped six
midpoints after each. After the cooldown change, the normal timing test
showed 481 game frames and 481 intermediate views at 59.82 display FPS,
29.97 game FPS and zero audio underruns. Gameplay matched all 481
reference updates. Three 33.33 ms display gaps failed the 25 ms limit.

Two separate instrumented runs recorded the time of each drawable
request, GPU completion and actual presentation. Each showed all 962
views. The absolute clock run sometimes missed a refresh even though
the GPU finished every frame at least 16.67 ms before it appeared.
The second run used relative timing throughout. Times in the last
two columns are medians measured from the first drawable request
of each pair. They exclude input and simulation.

| Timing experiment | Display FPS | Longest gap (ms) | Midpoint (ms) | Game frame (ms) |
| --- | ---: | ---: | ---: | ---: |
| Absolute | 59.88 | 33.33 | 41.82 | 58.55 |
| Relative | 60.00 | 16.67 | 28.48 | 45.15 |

Both traces used neutral input on a 60 Hz screen with zero audio
underruns. They ran without the separate reference process. The
relative trace is a single experiment. The release path restricts
relative timing to complete sets of direct views. It still needs a
full on-screen campaign retest. Higher rates have synthetic coverage.

With the new shading and cooldown, the offscreen comparison matched
2,579 gameplay updates across the nine checkpoints. All 54 images
failed strict comparison with the reference. The mean absolute RGB
channel error was 0.399 on a scale of 0 to 255.

### Separating internal resolution from output aspect

The reference draws on a 640 × 448 grid multiplied by the render scale.
The previous direct path used the aspect-corrected screenshot dimensions
instead. At 3× and 16:9 the two paths sampled different horizontal
positions even when the scene, field of view and final image size agreed.
The correction renders the same 1920 × 1344 samples per view as the
reference at 3×. This removes the extra horizontal samples at 16:9 and
increases the width at 4:3 from 1792 to 1920. The selected scale stays
fixed during play. Both views keep 2× MSAA in the campaign tests.

Changing only that grid reduced the mean absolute error across all 54
captures from 0.399 to 0.033. At Fall update 220 it fell from 0.829 to
0.009. At boat update 5985 it fell from 0.360 to 0.017. The two deck
explosion frames still had errors above 0.67. Filtering a lower precision
history image repeatedly was most apparent there.

The following offscreen deck tests used the same 3× grid and 2× MSAA.
The blur was active at half size with alpha 89. Each row records mean
absolute RGB channel error against the reference on a 0–255 scale.

| History calculation | Update 2155 | Update 2157 |
| --- | ---: | ---: |
| RGB565 | 0.672 | 0.675 |
| RGB8 with automatic rounding on write | 0.195 | 0.198 |
| RGB8 with truncation on write | 0.108 | 0.111 |
| Also round the filtered sample before blending | 0.077 | 0.076 |
| Also apply the game pixel center | 0.040 | 0.040 |
| Also truncate UVs on the guest texture grid | 0.023 | 0.023 |

The last four deck captures, after the effect ended, stayed within
0.010–0.011 mean error in those runs. The separate handoff test rendered
106 frames, compared 351 gameplay updates and returned to the reference
renderer. All four captures at 2200 and 2202 matched the reference
exactly. This checks the transition, independently of the errors during
the effect.

### Initial investigation of filtered particle colors during save verification

Two attempts at the deck save test stopped during the image checks
before the restore comparison. At update 2275, the general and optimized
materials disagreed by one blue level at (1615, 629) in the 2389 × 1344
resolve. Substituting integer UV conversion or changing tint rounding
did not remove it. Explicitly rounding sampled texture channels did.
Keeping the multiply and add separate in the faster conversion also
passed that run. The shader disables floating-point contraction in
`channel8`. Later repeated draws showed that rounding alone could not
explain the mismatch. See [the mip selection test](#mip-selection-at-msaa-edges).

A Metal test covers a synthetic 512 × 512 projection of a bilinearly
filtered 4 × 4 IA8 texture in both blend modes. That case passed before
and after the change. An individual successful deck replay cannot
establish repeatability.

On the initial retest, `--save-handoff` matched the shaders at 2155,
2215 and 2275 in both processes. The control and direct runs each
accepted a slot request at 2317. The direct run wrote it after release
at 2320. Two fresh processes restored the disposable saves with the
reference renderer. All 101 updates agreed and the images at 2379,
2381, 2439 and 2441 matched exactly. The first two also matched the
uninterrupted reference.

### Direct play after the framebuffer and blur corrections

The offscreen `--play --strict` runs used 3× resolution, 16:9, 2× MSAA,
100% field of view and neutral replay inputs. The reference and direct
processes agreed on the tracked gameplay fields for all 2,579 updates.
The direct windows, including one extra update per checkpoint for the
presentation boundary, registered 2,588 frames with 2,308,532 draws.
There were no bridge submissions or reported draw errors in those windows.

The parallel run of Carrier began direct rendering at update 184,
after the required start at 180. Repeating it alone began at 162 and
covered the original window. The table uses that repeat. The comparison
uses six captures per checkpoint on the same 2389 × 1344 output grid.
The two mean columns are absolute RGB errors per channel on a 0–255
scale, before the framebuffer correction and after the final shader
change. The last column is the worst single channel in the final run.

| Checkpoint | Gameplay updates | Earlier mean | Final mean | Maximum |
| --- | ---: | ---: | ---: | ---: |
| Pearl Harbor slot 2 | 481 | 0.3483 | 0.0187 | 220 |
| Deck combat | 351 | 0.5785 | 0.0150 | 58 |
| Fall | 241 | 0.9135 | 0.0058 | 85 |
| Midnight | 301 | 0.1917 | 0.0098 | 33 |
| Pistol | 241 | 0.2797 | 0.0038 | 25 |
| Singapore | 241 | 0.1600 | 0.0033 | 26 |
| Gold | 241 | 0.5213 | 0.0088 | 89 |
| Kwai | 241 | 0.4218 | 0.0047 | 45 |
| Carrier | 241 | 0.1725 | 0.0092 | 43 |

All 54 images still failed strict equality. Across 173,384,064 pixels,
the count with any channel difference fell from 60,138,774 (34.69%)
to 1,414,314 (0.82%). Mean absolute RGB error fell from 0.3986 to
0.0088. Peak error increased from 217 to 220. These runs measure
image and gameplay agreement. They do not measure live display speed.

### Bright subpixel particles in slot 2

The worst channel difference at 5985 occurred at (896, 321) in the
2389 × 1344 output. The reference pixel was (254, 159, 100), and the
direct pixel was (34, 24, 15). The corresponding native position was
near (720, 321). A diagnostic projected particle corners at the source
update 5983. Draw 1969, quad 346 covered that position with a 3.63 × 1.41
pixel bounding box, additive blending and a single 32 × 32 texture
level. The short lifetime and size of these particles make a frame
average a poor indicator of their brightness.

A scratch build sampled all optimized particles at the pixel center.
On the first boat capture mean absolute RGB error fell from 0.017 to
0.008, and the maximum channel error fell from 220 to 76. The change
failed the partial coverage test. One covered sample at 2× MSAA should
resolve to 128 next to a solid pixel at 255. Center sampling returned 0
and disagreed with the general shader on 32 pixels. The release path
keeps centroid interpolation. The later additive particle test below
checks the two triangles of the same tiny quad.

### Packaged app checks after the framebuffer corrections

The 145-second offscreen test started with a fresh disposable card at
3×, 4:3 and 1× sampling. Enhanced created a profile and reached the
opening mission. The direct path registered 2,311 consecutive frames
and 769,081 draws with no reported errors or bridge submissions. The
74-second gameplay sample averaged 29.97 game FPS and 100% speed with
zero audio underruns. None of the 2,218 measured intervals reached
50 ms. The run included keyboard, mouse, virtual gamepad, display
toggles, the FPS counter and media filtering. The three captures showed
the title, save prompt and opening ship interior.

The full test suite passed 156 tests with both discs available. The
75 EAGL tests also passed with Metal API validation, AddressSanitizer
and UndefinedBehaviorSanitizer.

A separate 42-second packaged replay used the deck combat checkpoint.
Quick save and slot 1 were each deferred until native submission ended
and both restores rewound the game. The run exercised pause and resume,
aim, controls, zoom, HUD options, multiple aspects and 4× MSAA.
The five captures showed gameplay, objectives, 16:10, 21:9 and the
pause menu. Both packaged tests used disposable data. The display was
locked for the final build, so its on-screen pacing is unverified.

### Mip selection at MSAA edges

The deck save verification stopped twice before the restore check. At
update 2275 the same 2389 × 1344 scene differed by one blue level at
(1593, 631) or (1615, 629). Replaying the same draw packets ten times
without advancing gameplay reproduced the variation within each shader
path. Explicit channel rounding still varied. So did forcing all
particles to sample level zero. Forcing every texture to level zero
stabilized the probe but discarded the authored mipmaps.

In a local experiment, computing the base texture footprint from pixel
centers for multilayer surfaces stabilized all ten repetitions. Doing
that for single-layer surfaces alone still varied. The
[shader](../runtime/EaglShader.hpp) keeps the actual sample at the
coverage centroid, so partially covered pixels still sample inside the
triangle. It uses the difference between adjacent pixel centers to pick
the detail level of mipmapped base textures on non-particle geometry.
Multiplying the gradients by `exp2(bias)` preserves the material's
level-of-detail offset. Particles keep their original sampler.

The [Metal regression test](../tests/eagl.mm) draws a half-covered
column with 1.6 texels per pixel. With nearest mip selection it expects
the black coarse level across the edge and interior. With bias −1 it
expects the white fine level, half intensity at the edge. The previous
shader selected white along part of the unbiased edge. The new one
passed both cases, along with the test for sampling inside a triangle.

### Earlier screen comparison before UI and save retest on M1

The offscreen `--play --strict` run used 3×, 16:9, 2× MSAA and neutral
input. The two processes agreed on all 2,579 measured gameplay updates.
Native composition covered 2,588 game frames including the update
before each window. It consumed all 2,225 intermediate views produced
in those windows. Carrier began takeover at update 182 in parallel,
too late for the window starting at 180. Its isolated repeat started
at 162 and supplies the Carrier row below.

| Checkpoint | Game frames | Extra views | Surfaces compared | Changed screen pixels |
| --- | ---: | ---: | ---: | ---: |
| Carrier | 242 | 242 | 12 | 0 |
| Deck combat | 352 | 344 | 12 | 0 |
| Fall | 242 | 123 | 8 | 0 |
| Gold | 242 | 242 | 12 | 0 |
| Kwai | 242 | 222 | 12 | 0 |
| Midnight | 302 | 302 | 12 | 0 |
| Pearl slot 2 | 482 | 266 | 7 | 0 |
| Pistol | 242 | 242 | 12 | 0 |
| Singapore | 242 | 242 | 12 | 0 |

Across the 54 game frames and 45 extra views sampled, both scalers
produced identical output on all 119,465,280 pixels at 1440 × 838.
The test includes the bars and excludes the later diagnostic UI. The
number of views generated depends on GPU contention. These parallel
checks with readback cannot establish a displayed frame rate.

**Exact scene comparison still fails.** Before scaling, all 54 native
images differed from their reference images. On the previous shader
the same test found 1,370,126 different pixels out of 173,384,064.
With the new gradients it found 1,495,533. Mean absolute channel error
increased from 0.0087 to 0.0091 on the 0–255 scale. Deck combat and
slot 2 accounted for the increase. The largest channel difference
remained 220 in the spark at slot 2 update 5985. The changes include
different takeover times during the deck blur. Keep the direct path
opt-in while evaluating this tradeoff.

Both shader paths agreed at 2155, 2215 and 2275 in both deck save
runs. The save requested at 2317 was written at 2320 after direct
rendering ended. Restoring the control and direct saves in fresh
processes gave identical gameplay over 101 updates and identical RGB
at 2379, 2381, 2439 and 2441. The first two also matched uninterrupted
play. All 158 project tests passed with both discs. All 78 focused
tests passed with Metal validation, AddressSanitizer and
UndefinedBehaviorSanitizer.

The updated 145-second packaged boot used a disposable card, 4:3, 3×,
1× sampling and media filtering. It reached the ship interior and
exercised the FPS counter, display toggles, keyboard, mouse and virtual
gamepad. All 2,310 direct frames registered with zero reported errors
and no bridge draws. Across 74 gameplay seconds it averaged 29.97 game
FPS at 100% speed, with four intervals of at least 50 ms and three audio
underruns. The underruns clustered in the first measured second after
takeover. This run did not establish hitch-free playback.

The separate 42-second deck replay passed the save, pause, telemetry,
controls, aim, zoom, HUD, aspect and MSAA checks. The captures showed
the title, card save, ship interior, deck combat, objectives, 16:10,
21:9 and the Start pause menu. The display was locked throughout these
checks. A visible timing run is still required.

A separate isolated `--play pearl-slot2` run on the same signed binary
used 3× and 2× MSAA with screenshots disabled. It matched 481 gameplay
updates and composed 482 game frames and 482 intermediate views,
including the leading frame. The 480 measured intervals averaged 29.97
game FPS at full speed with zero audio underruns and none reaching
50 ms. Both processes reported zero positive display timestamps.
Composition counts alone cannot establish 60 FPS on screen.

### Direct screen submission and overlay checks on M1

The nine offscreen `--play --strict` replays at 3×, 16:9 and 2× MSAA
matched all 2,579 gameplay updates. The new path composed and committed
2,588 game frames, including one leading frame per checkpoint, and all
2,215 extra views produced. All 2,588 updates included UI geometry.
Of these, 2,534 ran without a reference screen pass. On the other 54,
both paths drew the same game textures and UI. The comparison covered
54 game frames and 48 intermediate views at 1440 × 838. All 123,085,440
pixels matched in all four channels. The parallel processes compete for
GPU time, so these counts measure coverage only.

The separate exact scene check **failed on all 54 images**. Before
scaling, 1,454,918 of 173,384,064 pixels differed from the reference.
Mean absolute channel error was 0.009 on the 0–255 scale. The highest
difference was still 220 at slot 2 update 5985. Comparing direct output
with the previous build, 52 captures were identical. The first two deck
captures differed by at most one level during the blur.

The save handoff at deck update 2317 completed at 2320. Fresh processes
agreed on 101 updates and four images after restore. All 158 project
tests passed with both discs. The 78 focused tests passed under Metal
validation and both sanitizers. The overlay test checks 16-bit and
32-bit indices, multiple vertex bases, clipping across the bars, RGB
blending and destination alpha. Invalid geometry and unsupported
textures exercise rejection before drawing.

An isolated slot 2 replay with capture disabled matched all 481 gameplay
updates. The window and its leading frame had 482 native submissions,
each with an intermediate view and UI. Across the 480 measured intervals
Enhanced averaged 29.97 game FPS at full speed with two intervals at
least 50 ms and no audio underruns. The reference averaged 29.96 game
FPS with seven such intervals and three underruns. The locked display
returned zero timestamps. These are game and submission measurements
only.

### Additive particles at the triangle diagonal on M1

The slot 2 spark at (896, 321) changed from (254, 159, 100) to
(34, 24, 15) in the old direct pass. Instrumenting the fragment programs
showed one coverage bit per triangle at native pixel (720, 321).
The two UVs sampled texels with alpha 15 and 4 on opposite sides of
the bright center. Writing the shader observations to a buffer also
changed the reference result. The instrumented shader therefore cannot
serve as the color oracle. These observations do not establish how
the GPU optimized the original shader.

Reversing the quad diagonal, changing the index topology and removing
early depth tests individually failed to recover the spark. Restoring
centroid color interpolation **and** allowing transparent fragments
through to the blend unit recovered its original color. The same change
across all particles raised mean reported GPU time in an isolated
slot 2 replay from 5.39 ms to 10.59 ms. These counters include other
GPU work and are not an isolated particle timing.

Applying that experiment only to additive draws recovered the spark,
but the final slot 2 resolve differed by 114 pixels between the single
and paired passes. The largest channel difference was 131. That version
was rejected. The current [encoder](../apple/EaglScene.mm) retains
early depth testing and transparent fragment rejection. It signals
eligible additive quads to both the general and optimized shaders.
They use the pixel center inside the quad, including on the shared
diagonal, and the centroid when the center is outside. Smoke keeps
its previous sampling rule.

A new [Metal test](../tests/eagl.mm) draws a 4 × 1.5 pixel quad at
2× MSAA. The top and bottom texels are black and the center stripe
is white. The old shader left a black pixel between two white pixels.
The new shader fills the stripe using both nearest and linear filtering.
A separate test still requires half intensity on a partially covered
outside edge.

The paired view regression includes 48 additive quads at multiple
subpixel offsets and angles. It compares both complete outputs against
two independent passes, including a white-pixel assertion for the
diagonal. The separate slot 2 replay exercises the original geometry
and textures. These checks supplement the optimized versus general
shader comparison, since the two shaders share the coordinate rule.
All 159 project tests passed with both discs. The 79 focused tests passed
with Metal validation, AddressSanitizer and UndefinedBehaviorSanitizer.

The slot 2 `--views` run compared 481 gameplay updates. Direct
rendering began at 6115, submitted 186,180 draws over 90 frames and
processed 1,026,975 particle quads. It produced 89 paired views
without reference draws. The last resolve matched all 3,210,816 pixels
of the independent single-view run. The outputs at 6138 and 6179 also
matched their source textures exactly in transit. Both intermediate
images differed from both adjacent game images. These are offscreen
correctness checks.

At (896, 321) in the first boat capture, the final shader now produces
the reference RGB (254, 159, 100). Across six slot 2 captures mean
absolute channel error decreased from 0.0190 to 0.0103. Peak difference
decreased from 220 to 98. None of the six complete scene images was
pixel identical. The exact screen and transport tests compare the
**same inputs** on both paths and therefore cannot detect this shading
difference.

In the separate slot 2 run without screenshots, the leading frame and
481 measured updates each had an independent screen commit, UI and one
extra view. The 480 intervals averaged 29.97 game FPS at 100% speed
with no audio underruns. Mean reported GPU time was 6.11 ms. The
longest interval, at update 6391, took 51.39 ms with 44.52 ms CPU and
5.09 ms reported GPU time. The reference process in this run had 13
audio underruns and averaged 29.04 game FPS at 96.9% speed. This
single run does not establish a typical speedup. No display timestamps
were positive while the Mac was locked.

### Campaign and packaged retest after the particle correction

At 16:9, 3× and 2× MSAA, Carrier began native submission at update
197 under parallel load, missing the start of the window at 180. On
its own it began at 162. The totals use the isolated Carrier run and
the eight other checkpoints from the parallel run.

- All 2,579 scripted gameplay updates matched. The native screen path
  submitted 2,588 game frames including the nine leading frames. It
  included UI on all of them and consumed all 1,709 extra views created
  during the windows. The adaptive view budget reduced the number
  generated under load. The earlier slot 2 run without capture checked
  a complete set separately.
- 2,534 game updates ran without any reference screen draw. At the
  remaining 54 updates, both screen paths drew the same inputs. All
  115,845,120 pixels across 96 surfaces matched including UI and bars.
- **Strict scene equality still failed on all 54 game images.**
  Before window scaling, 1,454,114 of 173,384,064 pixels differed.
  The mean of the reported image errors was 0.0081 per channel on
  the 0–255 scale. The largest difference was 98 at slot 2 update 6105.
  The renderer remains opt-in. Sustained presentation at 60–120 Hz
  still needs an unlocked display.

The deck save requested at 2317 was written at 2320 after handoff.
Fresh restores matched for all 101 gameplay updates and all pixels
at 2379, 2381, 2439 and 2441.

The 145-second packaged boot used a fresh profile on a disposable card,
4:3, 3×, 1× sampling and filtered media. It registered 2,310 direct
frames with no reported errors or bridge draws. The 74-second gameplay
window averaged 29.98 game FPS at full speed with no audio underruns
and no intervals reaching 50 ms. The 42-second deck replay passed the
save, pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA checks.
The reviewed captures covered the title, card prompt, ship interior,
deck gameplay, objectives, 16:10, 21:9 and pause menu. These checks used
keyboard, mouse and a virtual gamepad.

## Integrated Direct renderer on Apple M1

Direct is available in Enhanced under **F1 → Display → Renderer**. It
uses the reference renderer until the scene qualifies. The results below
apply to the recorded solo windows. They do not cover every draw in a
full campaign playthrough.

### Independent rendering checks

Nine replay pairs used Performance timing, 3× resolution, 16:9, 100°
field of view and 2× MSAA. The mounted boat gun in slot 2 used neutral
input. The other eight replays exercised movement, turning and firing.
The reference and Direct runs matched all 2,579 gameplay records.
Direct submitted 2,308,532 draws with no reference bridge draws in the
checked windows. It preserved all 57 history copies and blends.

The FIFO counters include one leading update per checkpoint. Of
61,037,174 skipped 32-byte lines, 57,918,999 needed no separate
command-processor iteration. A synthetic test compared the batched
and scalar loops over 1,768 cases. The packet audit checked the
original 96 bytes against the independently constructed geometry for
all 8,098,248 quads.

| Check | Result |
| --- | --- |
| Native scene against the pre-sprint native build | All 54 PNGs identical. The 54 corresponding reference PNGs were unchanged too. |
| Native scene against Reference | All 54 failed exact RGB. Of 173,384,064 pixels, 1,139,775 differed (0.66%). The largest channel error was 98/255 in slot 2 at update 6105. |
| Final window composition from the same inputs | Exact on all 81 checked surfaces, including the overlay and bars, across 97,744,320 pixels. |
| Slot 2 view isolation | 89 intermediates in 90 updates. The final real image matched the single-view resolve on all 3,210,816 pixels. |
| Deck save and load | Accepted at update 2317 and written at 2320. All 101 restored gameplay records and four restored captures matched the control. |

The scene and compositor checks answer different questions. Identical
scaling and UI do not remove the scene differences. The preceding build
checked 86 surfaces, also exact. Extra view counts depend on GPU load.

At 1,081,583 of the changed pixels, the maximum channel difference was
one level. At 574 pixels it exceeded 32 levels. Gold (210), Fall (201)
and slot 2 (147) account for 558 of those 574 pixels. These are the
first scenes to inspect for high-contrast errors. Keep the original
RGB threshold and the selectable reference path.

### Motion and presentation checks

Pistol Pete ran separately at each of the three other motion settings
for 241 measured updates. Off used immediate presentation. Independent
sent only real frames to the worker. The 60 FPS setting emitted a midpoint
on all 241 updates. All three matched the gameplay trace. The native
scene tests also render the 60, 90 and 120 Hz pose sets and compare each
image with independent Metal passes. The physical screen ran at 60 Hz.

A trial that delayed the first midpoint increased submission-to-display
time and lost a real drawable during a transition in Fall. It was removed.
The worker now starts composition before the VI wait and keeps relative
spacing through the first switch to a single image. The session can also
request a third distinct pose as the NTSC and display clocks drift apart.

### Visible display results at 60 Hz

The M1 ran each checkpoint alone with the display unlocked and no image
readback. The windows lasted 8–16 seconds. **Display FPS** uses Metal's
actual drawable presentation timestamps. The game remained at about
29.97 updates per second. CPU p95 is the 95th percentile of CPU time
per game update. The longest gap is between successive displayed images.

| Checkpoint | Updates | Displayed images | Display FPS | CPU p95 (ms) | Longest gap (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pearl Harbor, slot 2 | 481 | 962 | 59.94 | 29.56 | 33.33 |
| Deck combat | 351 | 703 | 60.00 | 18.77 | 16.67 |
| Fall | 241 | 482 | 60.00 | 13.57 | 16.67 |
| Midnight | 301 | 602 | 60.00 | 15.09 | 16.67 |
| Pistol Pete | 241 | 482 | 59.88 | 14.22 | 33.33 |
| Singapore | 241 | 483 | 60.00 | 16.70 | 16.67 |
| Gold | 241 | 483 | 60.00 | 13.75 | 16.67 |
| Kwai | 241 | 482 | 60.00 | 18.73 | 16.67 |
| Carrier | 241 | 484 | 60.00 | 12.54 | 16.67 |

The final run showed all 2,579 real and 2,584 intermediate frames. Every
update in the measured windows had at least one intermediate view. No
audio underruns, late game updates or game intervals of 50 ms or more
occurred in those windows. A missed refresh can still leave an image on
screen too long even if no drawable disappears. The 25 ms limit failed
once at slot 2 update 6055 and once at Pistol Pete update 242.

The pre-sprint run had eight intervals over 25 ms across seven checkpoints.
An intermediate build had two, on the boat and deck. The location of a
gap varies between runs. Seven of nine passed the final run. This is
insufficient evidence of uninterrupted 60 FPS throughout a mission.

During a burst of short updates after a restore, the worker could queue
several views. The final build limits queue depth using measured presentation
times. Across the nine windows the 95th percentile from worker enqueue to
display of the real image fell from 104.1 ms in the preceding build to
65.5 ms. Median times in Singapore, Kwai and Carrier went from 93.8, 99.4
and 104.4 ms to 52.4, 57.6 and 52.9 ms respectively. These measurements
exclude input and simulation. They compare two runs, and include the
display server's scheduling variability.

### Packaged app and test isolation

The signed test bundle used disposable cards, profiles and save slots.
Boot and feature tests ran separately from other replays. Offscreen
output cannot provide valid display timestamps.

- The 145-second boot test used 3× resolution, 4:3, 1× sampling and
  filtered media. It created a profile and reached the ship interior.
  The 73-second gameplay window averaged 29.97 FPS, 29.97 updates per
  second and 100.00% game speed, with no DMA underruns or intervals of
  50 ms or more. The whole run including startup logged 13 underruns
  and 21 intervals of at least 50 ms.
- The 42-second deck test exercised quick and numbered saves, restores,
  pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA. It logged
  18 underruns and 21 intervals of at least 50 ms across the full run,
  including startup, a 546 ms gap around the slot restore and a 262 ms gap
  during a switch to 4× MSAA. These transitions still need work.
- Inputs included keyboard, mouse and virtual gamepad. The eight reviewed
  images showed the title, profile prompt, ship interior, deck, objectives,
  pause, 16:10 and 21:9. All eight layout-test surfaces matched the
  reference composition.

All 181 unit and integration tests passed with both disc inputs. The
100 focused renderer and scene tests also passed with Metal API
validation, AddressSanitizer and UndefinedBehaviorSanitizer. The strict
scene RGB comparisons are separate and remain failing as described above.
