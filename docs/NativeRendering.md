# Native rendering in Enhanced

Choose **F1 → Display → Smooth Motion → Native** to try the experimental
scene renderer in solo play. Leave **Smooth Motion** off for the lowest
display overhead. Keep the **60 FPS** option for comparison with the
[earlier single-view renderer](SmoothMotion.md).

The target depends on the display. A 60 Hz Mac can show one extra view per
update. The targets on 90 Hz and 120 Hz displays are two and three extra
views. The renderer can skip extra work during a demanding scene. Resolution,
MSAA, gameplay timing, input sampling, damage and scoring keep their own
settings. **F9** shows the display and game rates separately.

## Where Metal takes over

Enhanced still runs the game, reads the GX stream and observes the original
framebuffer. The first three changes below are available even with Smooth
Motion off. The new scene worker runs only in Native mode. The current design
keeps the original animation uploads and graphics backend for verification,
game-visible results and unsupported draws. It still pays for guest logic
and command decoding.

### 1. Geometry

[Metal geometry submission](../runtime/GeometryMetal.hpp) stages supported
solo triangles and strips in CPU scratch space. Independent vertex and index
pools can reuse an index pattern while positions change. A fingerprint and
stride select candidates. A second sighting in a later update can allocate
a slice. Every reuse compares the complete bytes against the resident slice.
Invalid indices, oversize requests and allocation failures use streaming.

Pages are append-only. The cache owns up to 16 MiB of vertex data and 2 MiB
of indices. In-flight command buffers retain old pages after eviction. Loads,
device changes and history resets invalidate the cache. This removes repeated
uploads on hits. The game still generates the source geometry.

### 2. Materials

[Native Metal materials](../runtime/MaterialsMetal.hpp) use function constants
for solid, diffuse, decal and layered surfaces with optional fog, masks,
cutouts, brightness and fades. The full generated fragment program identifies
each supported variant at pipeline creation. The 22 variants preserve the
fixed-point texture coordinates, signed LOD bias, channel rounding and distinct
framebuffer and blend alpha. The existing particle program is separate.
Unknown state, an unavailable Metal function or pipeline failure retains a
working backend shader. The disk cache still holds the reference shaders.

### 3. Skinning

[Palette capture](../runtime/Skinning.hpp) reads EAGL's packed influences,
bone palette and model transform at two verified ARM64 dispatch boundaries.
It checks the complete position and normal uploads, including a partial
gather line or a wrap in the graphics FIFO. The capture never writes guest
memory. A bounded thread-local queue associates the data with matching draws.

[Two Metal vertex programs](../runtime/SkinMetal.hpp) blend up to three
influences per matrix slot, apply the model transform and calculate lighting.
A primary draw requires exact agreement with the original position rows.
A mismatch uses the uploaded rows for that slot. Additional views can
interpolate adjacent palettes after a small floating-point tolerance check.
Unmatched poses, jumps and camera cuts keep the current pose. Matching an
upload in the log counts a binding, even if a particular vertex takes the
precision fallback.

### 4. Scene rendering and presentation

[Scene capture](../runtime/SceneMetal.hpp) collects ordered draw state,
private color and depth attachments, immutable uniforms and adjacent camera,
object and skeleton poses. [Native passes](../runtime/NativeSceneMetal.hpp)
draw the geometry again at the requested fractions. Each view follows its
own multisample resolve and display-copy chain. HUD, effects and other
unmatched draws use current game state. Some effects therefore change only
at the game rate. Repeated objects may be matched incorrectly.

The scene worker queues the original retained-reference Metal command buffer
before asynchronously encoding the additional passes. This preserves order
and resource lifetimes while the game can continue. An intervening texture
write or a busy worker can force inline encoding. CPU readbacks wait for
submission. The [display worker](../runtime/DisplayMetal.hpp) owns drawables,
paces the resulting images and can drop late extras. A queue backlog reduces
the optional view count, then increases the time between retries. Sustained
headroom restores the higher target. A camera cut, load, broken pose history
or missing attachment can leave just the original frame.

## Testing and fallback

Run from the repository root after building. The Metal tests use generated
inputs. Campaign tests need [your own local checkpoints](Performance.md#build-a-local-library).
Keep the display awake and unlocked and run one trial at a time.

```sh
python3 -m unittest tests.test_geometry tests.test_materials tests.test_skinning tests.test_scene
python3 -m unittest tests.test_motion tests.test_benchmark_enhancements
python3 scripts/benchmark_enhancements.py deck-combat pearl-slot2 --stages 5 6
```

| Test | What it checks |
| --- | --- |
| [Geometry](../tests/geometry.mm) | Byte collisions, stream alignment, invalidation, eviction and GPU reads after reset |
| [Materials](../tests/materials.mm) | Metal output against a scalar reference for each variant, bindings and fallback |
| [Skinning](../tests/skinning.mm) | Packed weights, gather and FIFO boundaries, bad uploads, lighting, interpolation, draw and replay bindings |
| [Scene](../tests/scene.mm) | Cadence, backpressure, three separate pose renders and copies, dependency barriers, queue order and teardown |

For a process-wide comparison set `RISING_SUN_NO_NATIVE_RENDERER=1` before
launch. Native then uses the earlier **60 FPS** path. Alternatively disable
individual changes with `RISING_SUN_NO_NATIVE_GEOMETRY=1`,
`RISING_SUN_NO_NATIVE_MATERIALS=1` or `RISING_SUN_NO_NATIVE_SKINNING=1`.
These switches leave the older particle optimization in place. Classic has
no Enhanced session and uses its original paths.

Stage 5 is the earlier 60 FPS renderer. Stage 6 enables all four changes.
The JSON report separates windowed display statistics from `native_samples`,
the last available periodic counters for each subsystem. These counters can
include warm-up and shutdown. In the measured interval `scene_draws` counts
encoded additional 3D draws, `worker_draws` counts the subset encoded
asynchronously, and `middle` counts positive Metal presentation timestamps.
A presented frame can include stationary objects.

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
