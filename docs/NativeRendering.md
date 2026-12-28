# Native rendering in Enhanced

New installations use **Direct** with [Native 60](Native60.md) during
supported solo gameplay. Existing settings stay in place.

Choose **F1 → Display → Smooth Motion → Adaptive** to return to 30 game
updates per second with extra views between them. **Off** disables these
intermediate views.

The Adaptive target depends on the display. A 60 Hz Mac can show one extra view per
update. The targets on 90 Hz and 120 Hz displays are two and three extra
views. The renderer can skip extra work during a demanding scene.
On a 60 Hz screen Direct can also [adjust supersampling](#adaptive-supersampling).
MSAA, gameplay timing, input sampling, damage and scoring keep their own
settings. **⌘F** shows the display and game rates separately.

**F1 → Display → Renderer** selects how Enhanced draws the scene.
**Direct** is the [pre-GX renderer](#9-decoder-bypass-and-output-experimental).
It takes over eligible solo gameplay after two complete qualification
frames. Menus, transitions and unsupported scenes keep the reference
renderer. Reopen the app after changing the renderer. For the 60 Hz
Adaptive test configuration, use Direct, Adaptive, Performance timing,
3× resolution, 16:9 and 2× MSAA.

Switch to Reference if you see incorrect graphics. See the
[latest M1 checks](NativeRenderingValidation.md#integrated-direct-renderer-on-apple-m1)
for the scope of the on-screen, gameplay and save tests.

- [Sprite sampling](#sprite-sampling-on-apple-m1)
- [Native image selection](#native-image-selection-on-apple-m1)
- [Metal buffer reuse](#metal-buffer-reuse-on-apple-m1)
- [Additive particle edges](#additive-particle-edges-on-apple-m1)
- [Native aspect and timing checks](#native-window-layout-and-swap-timing-on-apple-m1)
- [Particle write timings and checks](#particle-writes-on-apple-m1)
- [Font and fog changes](#mission-titles-fogged-particles-and-early-metal-preparation)
- [Texture motion with a stationary camera](#texture-motion-with-a-stationary-camera)
- [Frame selection and texture reuse](#direct-vi-selection-and-metal-texture-reuse)
- [Continuous play results](NativeRenderingValidation.md#continuous-play-on-apple-m1)
- [All nine display measurements](NativeRenderingValidation.md#continuous-display-after-the-particle-uv-bounds-check)
- [Native screen composition](#native-screen-composition)
- [Earlier frame comparisons](NativeRenderingValidation.md#direct-play-after-the-framebuffer-and-blur-corrections)
- [What the decoder bypass still depends on](#9-decoder-bypass-and-output-experimental)
- [How to repeat the checks](#testing-and-fallback)
- [Slot 2 frame times](NativeRenderingValidation.md#slot-2-shading-and-display-timing-on-m1)
- [Save-state handoff](NativeRenderingValidation.md#saving-during-the-decoder-bypass)
- [Visible frame pacing on M1](NativeRenderingValidation.md#measured-frame-pacing-after-the-visual-fixes)
- [Slot 2 material coverage](NativeRenderingValidation.md#missing-materials-in-pearl-harbor)
- [Earlier render pass comparisons](NativeRenderingValidation.md#native-render-pass-validation)

## Where Metal takes over

In Reference mode Enhanced runs the game, reads the GX stream and observes the original
framebuffer. The first three changes below are available even with Smooth
Motion off. The scene worker runs only in Adaptive mode. The current design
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

### 5. EAGL geometry before GX (opt-in)

Enhanced can now prepare world and rigid model geometry directly from EAGL.
For GR8E69 revision 0, the [ARM64 callback](../apple/Eagl.cmake) and
[static dispatch hook](../apple/Classic.cmake) observe the return from
`ProcessPCode` before the guest sets up GX. Five rigid materials return
into statically translated code. The hook observes those parameters
without changing dispatch ranges or skipping the original method.
[Eagl.hpp](../runtime/Eagl.hpp) reads the stack record at `sp + 8`,
checks the parameter slots and expands the authored triangle strips into
Metal vertex data. This still reads the game’s indexed strip format. It
doesn't need Dolphin to interpret each command or convert each vertex.

The converter handles mixed 8-bit and 16-bit indices, unsigned compartment or signed model
positions, normals, RGBA and one to three UV sets. It keeps strip boundaries
and the additional position and normal lanes used by the original loader.
The 32 MiB cache budget covers strip records, source snapshots and expanded
vertices. A new epoch or rewind invalidates the cache. Only the originating
thread can consume a pending mesh. A cache miss can always fall back.

The [submission bridge](../runtime/EaglGX.hpp) still waits for the matching
GX display-list call. It checks the entire list and referenced array range,
addresses, formats, strides, projection and backend. A successful match
skips recursive list decoding, keeps the original cycle accounting and
feeds each strip to the existing batching and Metal submission path.
Unsupported draws, changed inputs and special debugging modes retain the
original loader. The game still issues GX commands for state, textures and
draw order.

[Draw state](../runtime/EaglDraw.hpp) includes a model-to-view matrix, the
active camera projection, texture transforms, sampler settings, depth, culling
and blend parameters. The first-person view can use a different viewport from
the world. A queue of 1,024 entries associates successive instances of a
mesh with draws in order. An update can occur between instances while
the FIFO is still behind. The queue keeps both the current and previous
update, discarding older entries even when a mesh stays in use. Gameplay
takes the native pose when all 12 matrix words match. An expired or
unpaired entry uses the reference pose.
The `material` counter checks texture descriptors, texture matrices, depth
and culling. It does not certify the pixel shader or final image.

| Launch setting | Behavior |
| --- | --- |
| Unset | Use the Renderer preference. Automated smoke runs ignore player preferences. |
| `RISING_SUN_EAGL=off` | Force the Enhanced reference path |
| `RISING_SUN_EAGL=native` | Use verified formats with fallback |
| `RISING_SUN_EAGL=direct` | Automatically qualify and render complete solo frames from EAGL, with the reference path available at frame boundaries |
| `RISING_SUN_EAGL=verify` | Also run the reference loader and compare every submitted mesh byte for byte, including cached positions and normals |

Verification also draws up to three captured meshes directly into a private
64×64 [Metal coverage mask](../apple/Eagl.mm) with three orthographic views.
This uses an independent buffer, shader and command queue before any GX
setup for that mesh. The run must confirm at least one of these same meshes
through the reference loader. During still capture, a separate check
compares the addresses, lengths and submission order of indexed textured
world and rigid lists with the reference stream. This catches materials
that no EAGL hook saw. It works even if a recorded mesh has since been
evicted. Actor and untextured geometry have separate checks. Gameplay
uses the bridge described above. Disable verification and screenshots
for timing runs.

### 6. Native Metal resources

The [independent Metal pass](../apple/EaglScene.mm) owns a command queue,
vertex and index buffers, textures, samplers, material pipelines and
color and depth attachments. Cached meshes own immutable buffers.
Particle batches, text and other immediate draws instead copy their
vertices and indices into separate ranges of a 2 MiB Metal buffer
per frame slot. Each draw starts on a 16-byte boundary. All views of
that frame share the data. Before writing into a slot again, the CPU
waits for its last command buffer to complete. Three slots cap this
storage at 6 MiB per scene. If a draw will not fit, or allocation fails,
that draw tries independent buffers. No mesh can cache a slot offset.

The [texture reader](../runtime/EaglTexture.hpp) validates the shape
header and tile extent. It expands intensity, direct
color, paletted and CMPR data to RGBA8, including padded mip tails. Every
cache hit compares the image description, source bytes and palette bytes.
A replacement allocates a fresh texture, leaving earlier commands intact.
The texture cache drops its entries under pressure at 64 MiB. An epoch
change or rewind discards the scene and cached resources.

During a visual replay, a separate reference callback compares the bytes
of each decoded mip. Only the EAGL pixels reach this pass. Its [shaders](../runtime/EaglShader.hpp)
use the game’s UV transforms, vertex colors, layered textures, falloff,
alpha tests, linear fog, depth and blending. Custom subtract uses destination
minus source. Other custom blends remain unsupported.

For block 4 world materials with a point light table, the vertex shader
uses up to four selected positions in view space and a transformed
normal. Each diffuse contribution uses the game's quadratic attenuation
coefficient of 12 divided by the squared reference distance. A negative
distance disables attenuation. Falloff variants with a different layout
use their own parameters. The two statically translated environment
materials both bind a single UV set. The rigid two-texture lightmap
uses three.

The following five GR8E69 methods have synthetic tests. The table
distinguishes authored texture coordinates from generated coordinates.
It does not establish that these variants ran at a campaign checkpoint.

| Material | Return after `ProcessPCode` | Native behavior |
| --- | --- | --- |
| Cpt_Texture1Envmap | `801bb46c` | Use one UV stream. Transform the normal with texture matrix 9 to sample a second, clamped texture. Saturate the sum before lighting. |
| Cpt_Texture2Envmap | `801c08a4` | Read two UV streams and both matrices. Block 4 looks up lights using parameter 14. |
| Msh_Falloff_Texture1 | `801d2c78` | Use the rigid transform for the camera light. Apply opacity twice even for block 4. |
| Msh_Falloff_Texture2 | `801d4930` | Apply the camera fade after the second layer. |
| Msh_Falloff_Texture1Envmap | `801d624c` | Use a single UV stream. Block 4 uses object lights. |

The gameplay emitter hook handles `CParticleSystem::Render`.
The separate [`RenderParticle` hook](../runtime/EaglImmediate.hpp) at
`801d951c` takes block zero from `ProcessPCode`. It reads float positions
and UVs, signed 2.14 normals and a single texture with white tint. It
supports sequential triangles and strips or independent 8-bit and 16-bit
indices per attribute. Each strip keeps its own start. The capture rejects
malformed or truncated groups, more than 4,096 vertices or an index list
larger than 48 KiB. Synthetic tests cover this method at 1× and 2× MSAA.
Its use in the nine measured campaign windows remains unconfirmed.

### 7. Scene submission

A request arms the next complete EAGL `BeginFrame` to `EndFrame` interval.
A display callback can occur partway through a scene. Starting submission
at that callback caused a skybox from the next frame to cover the boat.
A full-view depth clear uses a screen triangle with Z set to zero,
unconditional depth writes and color writes disabled. The Apple GPU can
keep depth and multisampled color on chip throughout each view. The
comparison encoder and the fallback for a missing depth pipeline split
the pass instead. They store the samples across each depth clear and
attach a resolve texture only for the final pass.

The projection accounts for the 1/12-pixel difference between the
reference rasterizer and Metal. The shift is scaled by clip W and the
native target dimensions on both axes. This applies to perspective and
orthographic geometry, including particles. The blur overlay is another
textured game quad and uses the same correction. The copy of the finished
frame uses Metal pixel centers.
With MSAA, the material and particle shaders use centroid interpolation
at outside edges. Within an additive billboard the two triangles share
a continuous texture and use the pixel center across the diagonal.

- [Scene submission](../apple/EaglScene.mm) records meshes, draw state,
  samplers, texture versions and depth clears in order. The Metal encoder
  submits this list without reading guest memory. Each of three in-flight
  buffers owns its constants until the GPU finishes. Verification submits
  the same list twice and requires identical RGB and draw counts.
  Adjacent draws can keep matching pipelines, textures, samplers, depth,
  cull and vertex bindings. Constants change per draw. A depth clear
  invalidates every binding. The comparison encoder rebinds every draw.
- [Actor capture](../runtime/EaglSkin.hpp) reads each material's weights,
  palette and directional lights before its matrix upload. The shader
  selects a blended pose per vertex for crew and first-person models.
- [Particle capture](../runtime/EaglParticles.hpp) reads the center, axes,
  UVs and tint at `80060e3c`, before the first particle store at `80060eb0`.
  Enhanced computes each corner with the original two single-precision
  operations and groups quads in emitter order. The independent path
  never decodes the FIFO or reruns simulation. Strict capture separately
  checks all 96 bytes per quad against the guest output. Each emitter
  captures the context's fog switch when its batch begins. The same
  texture can appear with and without fog in a single scene. For the
  campaign perspective lens the renderer derives the two truncated
  20-bit coefficients and integer depth divisor from the projection,
  then applies linear fog at 24-bit depth precision.
- The [particle shaders](../runtime/EaglShader.hpp) specialize single-layer
  particles with read-only depth, no fog or alpha test, and source-alpha
  blending where zero alpha leaves RGB unchanged. Readback paths that
  consume destination alpha keep the general shader for these particles.
  A mixed tint, non-quad strip, transformed UV or orthographic projection
  also excludes this optimization.
  The optimized vertex stage clips fully transparent quads. The fragment
  stage skips alpha zero and the special value one that the general
  shader maps to zero. For eligible additive particles the encoder marks
  four-corner strips with identity UV mapping. At scene creation the
  encoder reads the device’s sample positions for 2× or 4× MSAA.
  Both shaders project those offsets into the local quad with screen
  derivatives. They use the pixel center when all samples lie inside
  the billboard and the coverage centroid otherwise. This check works
  independently of texture wrapping and mirroring. Paired views use
  the same two positions per view as a single 2× render.
  The encoder checks every corner for UVs in [−32, 32]. Inside this
  conservative range even a 1024-pixel texture with seven fractional
  bits cannot wrap the signed 24-bit coordinate. For larger magnitudes
  the general shader applies the wrap. Both paths truncate toward zero.
  After texture filtering the Metal shader rounds the sampled UNORM
  channels with a multiply, a bias and a conversion to unsigned short.
  The bias is the largest float below 0.5. This preserves the first
  half-step, where adding exactly 0.5 can round a value just below the
  cut to 1. A Metal test compares each threshold and its two neighboring
  floats with the earlier rounding and 32-bit fog calculations.
  The shader keeps the multiply separate from the addition. A second
  test compares both particle blend modes with the general material on
  all 128 × 128 fractional positions of a filtered IA8 texture.
  Early depth testing is safe here because the material cannot write depth.
- Fogged single-layer emitters with read-only depth, no alpha test
  and source-alpha or additive blending use the full fog calculation.
  Metal compiles out the unused fragment discard for this case, including
  when drawing two views together. This improves coverage along thin
  rain streaks. Materials with an alpha test keep the discard.
- [Color, sprite and font capture](../runtime/EaglImmediate.hpp) reads
  signed Msh and translated Cpt color strips, triangle and strip arrays,
  and positioned glyphs. Colored strips have no normal index. Both lit
  variants inherit a normal only from the current scene. The translated
  world variant takes its point light indices from parameter 8 immediately
  after its position offset. The rigid variant uses object lights. Rigid
  textured meshes use their own vertex normals, the object transform
  and up to three lights from the material parameter table. Private
  color strips and `RenderParticle` arrays can exceed the reference
  mesh probe's 255-vertex limit.
- The viewport distinguishes perspective effects from screen coordinates.
  Compass anchoring, message panel margins and full-width flashes run on
  copies of the arrays. Font batches use the original glyph rectangles,
  signed bearings, C8 atlas, palette and tint. The font state accepts a
  fragment only when the modulated alpha exceeds 16 out of 255. This
  keeps faint atlas edges out of mission titles without changing sprite
  transparency. Unverified batch or texture formats fail the capture.
- Under MSAA, a uniformly tinted screen sprite can use the same sampling
  rule as an additive billboard. The [encoder](../apple/EaglScene.mm)
  checks a single four-vertex textured strip with an identity texture
  transform. The diagonals must share a midpoint in both position and
  texture space. This makes the two triangles agree on the texture
  mapping at the pixel center. At a partially covered outer edge, the
  [shader](../runtime/EaglShader.hpp) samples inside the covered triangle.
  Fonts, multi-strip batches and distorted sprites keep their previous
  sampling rules.

### 8. Framebuffer history

The [frame boundary](../runtime/Eagl.hpp) reads the motion-blur target,
amount, readiness and half-size bit at entry to `RenderContext::EndFrame`.
During a continuous run, Enhanced blends the previous native texture over
the current scene using the game's truncated alpha, then resolves MSAA.
A second Metal pass filters the result to full or half size. The reference
backend promotes the game's RGB565 copy to RGB8 when true color is enabled.
The native pass follows the same option. In true color it truncates the
filtered channels to eight bits. With true color off it keeps the original
RGB565 path. A precision change invalidates the previous history.

The overlay uses the game's 7/12 pixel center. It truncates UVs to seven
fractional bits at the guest texture dimensions, 640 × 448 or 320 × 224.
The filtered sample is rounded to eight bits before blending. The two
passes run on the scene queue. Neither reads the reference framebuffer
or writes guest memory.

The first frame seeds the history. A disabled effect, change of texture
or size, or a new save-state epoch prevents reuse. The texture identity
includes both the TAR and the address of its pixels. A shape swap can
keep the same TAR while replacing the backing store. Enhanced validates
the shape, its encoded RGB565 format, dimensions and complete range in
MEM1. Single still captures have no consecutive history. They continue
to show the unblended result.

In continuous play, Enhanced checks each expected copy against the
destination and clear flag at the call to `GXCopyTex` in
`GetEFBAsTAR` (US address `0x801dd3e0`). This observation happens
before command encoding and does not enqueue a pixel-engine event.
A missing, duplicate, clearing or misdirected request fails qualification
or triggers release at the next frame boundary. The call site covers
the known blur effect. It cannot detect arbitrary raw FIFO writes.

Direct output requires scaled, VRAM-only copies with guest framebuffer
access disabled. The reference path handles other configurations.
Enhanced watches the guest read and write entry points even when the
backend normally ignores them. An observed access fails qualification
or triggers the same boundary release. The guest operation still runs
with its original settings. This cannot reconstruct an already skipped
frame or serve CPU-visible color or depth from Metal.

### 9. Decoder bypass and output (experimental)

Both the bounded replay and continuous play use the pinned US
revision, a 640 × 448 game framebuffer and a VRAM-only Metal display
copy. In continuous play, the selected scale multiplies both dimensions.
At 3× this gives a 1920 × 1344 render target for every aspect ratio.
The lens and HUD use the selected aspect, and the VI scales the final
image to fit. A 16:9 replay capture is 2389 × 1344. Changing aspect
invalidates the previous view even though allocation sizes match.
The bounded probes still use a display-sized render target so they can
compare the raw resolve with a screenshot byte for byte.

The [continuous path](../runtime/EaglLive.hpp) qualifies the
renderer at the start of a frame in single-threaded solo gameplay.
In direct mode the first video field starts preparing the blank target
and pipelines on a worker while the reference path keeps running.
The CPU thread polls the same job at frame boundaries. A second request
cannot replace a pending or uncollected result. A stale size or sample
count discards the result and allows another attempt. The first two
complete scenes run alongside the reference renderer. Before switching,
Enhanced checks captured draws, missing resources and Metal completion.
Qualification does not compare pixels.

A pause, changed render context, new mission or level, target change,
missing draw or failed registration ends direct submission at a frame
boundary. If the field callback sees Start partway through a scene,
the material, sprite and glyph hooks finish the current frame. Handing
those draws back early can lose the last part of the gameplay image.
The old renderer can resume once the burst boundary is known.
Outstanding native transfers retain their resources until the final
signal. A state load replaces the video state and discards the old
scene. A failed qualification backs off for 120 frames before retrying.

The update loop can exit while the mission flag and logical update
still look like gameplay. Check the live win bit and the three game-flow
exit fields at BeginFrame. Also release Direct when the solo death timer
starts. The game's own death fade then runs on Reference, which rebuilds
the drawing state needed for the loading text and restart. Waiting until
the death timer reaches zero can leave the decoder without the vertex
format that text expects. Keep Direct off until gameplay qualifies again.

On a win, the epilogue calls `WaitScreen` three times without drawing.
Reference's embedded framebuffer (EFB) can still contain the camera view
from before Direct took over. Clear that background to black. On the first
two full-screen copies, [VideoFrames](../runtime/VideoFrames.hpp) supplies
the last native image with GX copy weights of 43/64 and 21/64. Select it
at copy time so a final queued native frame can arrive. The third copy
shows the cleared background. A real GX draw, unexpected copy geometry,
changed update, restore or cache reset cancels the fade. The original
movie, loading and mission code controls the transition timing.

The [FIFO overlay](../apple/Batch.cmake) advances
the command processor by 32-byte bursts without reading the command
payload or calling the opcode decoder. It batches adjacent lines up to
the next signal, breakpoint, ring wrap or cycle limit. It keeps the last
line in the original loop, preserving its normal pointer advance. Queued
work at handoff retains its original owner. The 64-bit cursor keeps signal
ordering past four billion bursts. Verification tracks total skipped lines
and the subset that required no separate iteration. The game still
generates commands and supplies authored strip indices. This does not
remove the guest CPU cost of producing those commands.

The [ARM64 hooks](../apple/Eagl.cmake) also reduce the cost of
producing particle commands in direct mode. Each quad still writes
96 bytes through a register-based port. The JIT can append a tint
byte or a byte-swapped float directly to the current gather line
when the store leaves it short of 32 bytes. A write that completes
or crosses the line goes through the original store path. This keeps
the burst, wrap, remaining bytes and interrupt checks at their original
instructions. The shortcut does not skip simulation or change the
number of scheduled guest instructions.

The [store filter](../runtime/Gather.hpp) restricts the shortcut to
non-updating stores with the expected base register and displacement
inside the particle loop. The JIT applies its existing translation and
watchpoint checks when compiling the block. A changed address,
inactive Enhanced dispatch, enabled data cache or invalid buffer
position selects the normal path at execution. Reference mode and
Classic retain their existing store handling.

The [call-site hooks](../apple/Eagl.cmake) observe the game requesting
draw completion, synchronization tokens and a display copy. Each request
is queued behind the bursts that were already waiting. Issuing these
signals immediately at the CPU call changed the carrier mission timer
and lost the last transfer. The [runtime](../runtime/Classic.cpp) now
delivers them as the command processor advances. The six-cycle charge
per skipped burst bounds each scheduling slice. It approximates GPU
time and does not reproduce the cycle cost of each skipped command.

The [Metal renderer](../apple/EaglScene.mm) draws into a 2D view of a
one-layer Metal array on the presentation queue. Each scene owns its
render target and up to three spare arrays. The video interface (VI)
takes the finished array once per submission. The
[compatibility wrapper](../runtime/ScreenOutput.hpp) returns it to
the same scene when its last reader releases it. A replaced texture
stays with the reference pool. The producer flushes prior reads on the
shared Metal queue before reuse. The renderer can still read the
finished image for tests after recording the next frame begins.

[Direct registration](../runtime/EaglScanout.hpp) gives a whole native
image to the VI without invoking the GX framebuffer copy routine. It
writes the same 640 × 448 guest memory marker, invalidates prior lookup
entries, marks dependent textures stale and publishes the new hash.
An older locked image stays with its current reader. For partial overlaps,
different strides and pending guest writes, the original copy routine
handles cache bookkeeping. The tests count that as a fallback.

[VI selection](../runtime/VideoFrames.hpp) tracks the three most recent
publications by guest address. The records hold weak references, so they
cannot delay recycling. Two requests for the same field can read the
same image. A newer publication at that address supersedes the old one.
The address, stride, dimensions, backing allocation and guest memory
hash must still match. Invalidations, outstanding writes, locked images,
partial rectangles, a changed motion epoch and frames older than two
updates all return to reference lookup. Clearing the cache also clears
the selection records.

Each Metal publication gets a serial number independent of both the
texture address and the reference cache ID. The VI selects it before
taking the content lock. The [presenter](../apple/Classic.cmake) uses
the serial only while it holds that exact image locked. The
[Metal output queue](../runtime/DisplayMetal.hpp) supplies the source
bounds, full-resolution image and extra views directly. Replacing an
image, consuming it, rewinding, resizing or requesting a partial field
invalidates the previous selection. The serial counter survives a
display reset so a new image cannot inherit an old selection.

The reference texture cache still tracks invalidation and saves. Its
entry wraps the same Metal array as a read-only source. Publishing a
whole native frame no longer creates a reference framebuffer, requests
a reference render target or queries the GX framebuffer for its layer
count. Only the mono mode qualifies. A partial alias can still require
the reference copy and its renderable destination. The shared presenter
still handles the clock, content locks, UI and frame events.

An unknown draw encountered after takeover can affect that frame.
The renderer cannot reconstruct commands that have already been skipped.

### Intermediate views from native draws

In the direct interval the CPU hands meshes to Metal immediately, without
putting new poses in the reference renderer's queue. Skinned geometry
can reuse its immutable buffers while the authored strip and attribute
bytes still match. Each actor instance gets fresh lighting and bones.

[Motion interpolation](../runtime/EaglMotion.hpp) matches rigid transforms and
skin slots by the authored strip, position stream, material and lens.
[Actor and vehicle groups](../runtime/EaglObjects.hpp) use the instance
bone palette or the validated model transform address. Within one group
all strips and slots must match in order. A missing strip, a material or
lens change, a large turn or a teleport holds the whole group at its
current pose. The travel limit is independent of depth and uses the
previous camera space where available. Anonymous geometry keeps the
nearest unused pose rule. A discontinuous tick,
camera cut, missing pose coverage or an unchanged scene
suppresses interpolation. A scrolling texture can supply movement even
when the camera and all model transforms are fixed. Two single-texture
world methods track a repeating texture's translation at a stable draw
index. Three consecutive observations must agree on material, geometry,
lens, Metal image and translation rate. A step greater than 1/32 of a
texture, rotation, a wrap, a replacement or a change of direction keeps
the current coordinates. The extra views interpolate only the first
texture matrix on eligible draws. The game frame keeps its original
matrix. Screen sprites and HUD geometry stay at game cadence.

[Particle and tracer history](../runtime/EaglEffects.hpp) tracks up to
8,192 world quads per update. Emitter address, birth time, the per-sprite
random seed, texture and UVs identify a particle even as older sprites
expire. The bullet renderer shares its vertex streams across shots. Its
strips must have a unique match in both directions, with compatible
width, direction, length and forward travel. Missing, ambiguous and
discontinuous matches keep the new positions. Only positions change in
the intermediate copies. Real vertices, UVs, tint and simulation are
untouched. If a whole packet's extra views cannot fit on the existing
transient upload page, all views use the game's vertices for that packet.

Run `python3 -m unittest discover -s tests -p test_eagl.py -v` for the
[synthetic motion tests](../tests/eagl_objects.hpp). They exercise swaps
between identical models, incomplete groups, particle birth and expiry,
ambiguous shots, independent and paired Metal pixels, and the real
resolve. Set `RISING_SUN_MOTION_REPORT=1` during Direct Adaptive
playback to log moving groups, groups held, matched/seen quads, actual
packet copies and whether each frame used the shared pass. A match
alone does not mean the GPU had budget for an intermediate view.

In muted Direct Adaptive replays on Apple silicon, the deck matched 311
of 1,160 tracer strips and slot 3 matched 13 of 21 across the full
runs. The original renderer rotates copies of its vertex streams. The
[DrawTextured layout](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLDraw.h#L147-L159)
and observed GR8E69 parameter, texture and state pointers identify it
across those copies. Unmatched shots stay at game cadence.

The deck rendered 293 additional views across 319 scene records and
copied 1,589 packets. Slot 3 recorded 260 actor and 903 rigid group
matches across 284 scenes. A rigid match alone cannot identify a particular
vehicle. The dense Pearl Harbor boat replay shared all 240 extra views
and made no separate particle copies. The deck and boat both matched
the original 151-update gameplay traces. The slot 3 replay matched the
181-update player and soldier traces recorded before tracer recognition.

At 60, 90 and 120 Hz, Metal can render one, two or three intermediate
views. Each has its own constants and full-size resolve. The real frame
keeps its original constants. All views use the selected MSAA, preserve
ordered depth clears and share immutable resources. During motion blur each
view reads the same previous game frame. Only the final resolve updates
the blur history, once per game tick. The first three submissions fill
the ring before any GPU timings are available. For independent passes,
the latest measured cost per view and its moving average determine
how many views fit in 30 ms.

On a 60 Hz screen the NTSC update rate produces about 59.94 images
per second with one midpoint. The gap adds up to one refresh in about
500 game updates. In Adaptive mode, the worker records the time
from submitting each pair to displaying its real image. Four recent
measurements below three refresh periods (50 ms) can request one extra pose. The correction
renders the scene at one-third and two-thirds of the interval before
the real view. It never repeats an image or ticks the game. A 180-update
cooldown limits how often the renderer adds a pose. Four observations
above five refresh periods (83.33 ms) drop one optional pose to reduce
queue depth. A 12-update pause lets prior submissions finish before
another adjustment. Old epochs, missing display timestamps, cuts,
verification runs and insufficient GPU headroom suppress the correction.
The independent path requires a per-view estimate of at most 8.5 ms.
The shared path requires the measured pair and estimated single-view
cost to fit in 27.5 ms.

A frame with at least 1,024 fast, unfogged particle quads can use a
shared pass at 2× MSAA. At 60 Hz the mounted gun on Guadalcanal can
exhaust the independent budget with only a few hundred overlapping
fogged quads. If a view costs more than 15 ms and at least 256 fogged
quads qualify, Adaptive can try the same shared pass. Independent
particle motion resumes when a whole pair fits in 15 ms. Deterministic
verification skips this timing decision.

The Apple GPU must support programmable sample positions, four samples
and an in-pass depth clear. A live history copy, other sample counts and devices
without these capabilities keep the independent passes. The first trial
requires a single view at or below 20 ms. Two consecutive shared
commands over 30 ms or one at or above 33,333 μs trigger six updates
without sharing. A single shorter spike can fit inside the 33.37 ms
game update. Independent passes and discontinuities clear the streak.
A shared command leaves the stored independent cost estimate intact.

For a single-layer fogged emitter, Direct checks that each quad has
one tint across its four corners, bounded texture coordinates, an
identity texture transform, a supported blend, no alpha test and no
depth writes. It can then simplify texture coordinate rounding and skip
fog math for transparent samples. The shader still rasterizes faded
quads. Clipping them in the vertex stage changed an additive edge at
2× MSAA in the full-size test. Other draws keep their previous paths.

After a spike the scheduler caps its estimate at the slowest of the last four
consecutive single views. Any extra view resets that sample window.
The safety thresholds and shared cooldown are unchanged.

#### Testing sustained load and recovery

Run the synthetic test on a Metal Mac from the repository root.

```sh
PYTHONPATH=tests python3 -m unittest test_eagl.EaglTests.test_synthetic_overdraw_and_adaptive_recovery
```

This renders 48 overlapping rotated sheets at 129 × 81 and 2560 × 1792
with 1×, 2× and 4× MSAA. It checks RGB against the previous shader,
including diagonal coverage, and checks fallback for a varying corner
tint. Set `RISING_SUN_STRESS_4X=1` to also print both GPU durations for
the large images. The test has no hardware-specific time limit.
A second fixture feeds the actual scheduler simulated GPU durations
at 60, 90 and 120 Hz, including 34, 75 and 160 ms spikes. Neither test
requires a save or disc image.

For a registered action replay, add `--max-without-extra 30` to
`scripts/benchmark_continuity.py` to fail when the candidate goes
more than 30 consecutive game updates without composing an extra view.
For example, recheck a saved comparison locally with

```sh
python3 scripts/benchmark_continuity.py --report-only --output .build/continuity-check --max-without-extra 30
```

Set the limit for the input and machine being tested. Static views and
camera cuts can legitimately have no extras. The check also works
offscreen. Check on-screen timestamps separately for actual display
cadence, and compare the input trace, game speed and audio underruns.

#### Shorter Adaptive queue on 60 Hz displays

Leave Adaptive at its default for normal play. To try a shorter wait
between submitting and displaying a game frame, select Direct and
Adaptive, quit the app, then launch it once with

```sh
RISING_SUN_SHORT_QUEUE=1 ./scripts/run.sh
```

The next regular launch uses the default. This experiment leaves the
game clock, the selected graphics settings and the three-refresh lower
threshold alone. A shorter queue leaves less time to absorb a slow frame.
It can introduce a visible hitch even when average FPS barely changes.

The renderer can omit one intermediate view after four distinct recent
measurements above 4.25 refresh periods (70.83 ms). It requires an estimated
independent view below 12 ms or a measured shared pair below 24 ms.
Loss of headroom clears the early count. The ordinary five-refresh
correction still works independently. Both use the same 12-update cooldown.

With the private boat and Philippines checkpoints registered, compare
the same executable in A/B then B/A order on an unlocked 60 Hz display.

```sh
bin=".build/Rising Sun Enhanced.app/Contents/MacOS/RisingSun"
python3 scripts/benchmark_continuity.py boat fall --scale 4 --repeat 2 \
  --before "$bin" --after "$bin" --short-queue --output .build/queue-comparison
```

Only B enables the experiment. The tool verifies the running mode, compares
recorded gameplay and controls, and counts early trims both before and
during the measured window. A trim just after loading can affect the
rest of a run. With no trims, differences between runs give an indication
of measurement noise. An incomplete timestamp series in either arm fails
the comparison and keeps the logs for diagnosis.

Compare median and 95th percentile time from worker enqueue to presentation
of the real frame alongside display gaps over 25 ms and the worst second
of display FPS. The timer starts after input sampling and ends at the
display callback's presentation timestamp. Input-to-screen latency requires
a separate measurement.

On an M1 at 60 Hz, the packaged build ran six muted pairs with Direct,
Adaptive, Performance timing, 16:9, 2× MSAA and 4× selected. The usual
adaptive raster changes remained enabled. Each arrow goes from default
to short queue regardless of run order. The last column counts only
early trims in B.

| Scene and order | Median (ms) | P95 (ms) | Gaps over 25 ms | Worst second (FPS) | Trims before + during |
| --- | ---: | ---: | ---: | ---: | ---: |
| Tank A/B | 68.21 → 55.43 | 73.43 → 77.54 | 0 → 0 | 60.00 → 60.00 | 1 + 1 |
| Tank B/A | 68.59 → 64.24 | 74.05 → 69.66 | 0 → 0 | 60.00 → 60.00 | 1 + 0 |
| Boat A/B | 65.12 → 60.27 | 71.28 → 66.44 | 2 → 2 | 58.00 → 58.03 | 0 + 0 |
| Boat B/A | 61.44 → 58.16 | 67.55 → 63.79 | 1 → 2 | 59.02 → 58.03 | 1 + 0 |
| Philippines A/B | 62.65 → 53.48 | 74.00 → 65.34 | 1 → 0 | 59.02 → 60.00 | 0 + 0 |
| Philippines B/A | 53.31 → 58.35 | 66.70 → 62.64 | 1 → 1 | 59.00 → 59.02 | 0 + 1 |

The boat (645–994) and Philippines (205–444) used the action replay.
The tank used a separate local Guadalcanal checkpoint with fire held
from update 24467 and measurements from 24485 through 24826. Two earlier
boat attempts had incomplete display timing and were excluded before
repeating the comparison. All six complete pairs matched gameplay and
controls at 29.97 game FPS with zero audio underruns.

The tank had a lower median in both orders, with mixed P95 results.
The boat lost one refresh in the pair where the policy acted. The
Philippines median also varied by several milliseconds without any early
trim. Two pairs per scene give too little evidence for a default change.

#### Adaptive supersampling

The game supplies a pose about every 33.37 ms. On a 60 Hz screen,
Adaptive usually renders two poses in that time. A 4× game frame is
2560 × 1792, or 16 times the original pixel count. Several hundred
transparent layers can touch the same pixels repeatedly. A short CPU
frame alone cannot tell us whether both images will reach the screen.

The [GPU timing policy](../runtime/EaglMotion.hpp) reads completed Metal
commands. Two consecutive estimates over 26.5 ms per pair trigger one
step down. A single-view command counts for twice its measured cost.
Commands with more than two poses and pending submissions from the
previous step do not drive this decision. Starting at 4×, try 3× first.
With continued pressure, fit the visible game rectangle, rounded up
to a 20 × 14 grid that preserves 640:448. Keep at least 2× and never
reduce a dimension below its visible pixel count. If the selected
resolution is already too small to do this, keep it. After 15 consecutive
estimates below 23.5 ms at the next larger size, restore one step.
The estimate scales with the pixel count. A fitted pair over 32 ms at
the last step also suppresses the next three eligible extra views.

Both poses use the same temporary render size and the selected MSAA.
Each resolves separately into its own full-sized output through a linear
filter. The image can soften, including the HUD. Feedback, cropped or
stale layouts, deterministic verification, other refresh rates and
missing Metal resources keep the selected raster. The policy has no
mission, save slot or explosion identifiers. **F9** marks a reduced
width with an asterisk. The log records each active size in `[eagl-raster]`.

The particle shader also bounds MSAA sample offsets for the interiors of
large quads. Near edges it retains the original per-sample test. The
[synthetic overdraw tests](../tests/eagl_objects.hpp) compare both paths
against the general shader with fog on and off. These comparisons run at
the same raster size. They do not establish pixel equality between scales.

#### Guadalcanal sustained fire at 4×

On the M1 with a 1440 × 810 game rectangle, the rebuilt app displayed
60.00 FPS in two muted replays of updates 24485–24826. Both held the
trigger from load, kept 2× MSAA, ran at 29.97 game FPS and reported zero
underruns. Each had 341 of 342 updates with an extra image, complete
display timestamps, a slowest second of 60.00 FPS rounded and no gaps
over 25 ms. The actual widths were 2560, then 1920, then 1440 during
the explosion. The no-fire control stayed at 2560 and displayed 60 FPS.
The pre-change build at fixed 4× showed 46.89 FPS firing, with two
underruns and one missing timestamp. Game and input traces matched
between builds. This result depends on having extra pixels to spare.

#### Earlier fixed-scale comparison

A private slot 3 replay used the mounted gun, Direct, Adaptive, Performance
timing, 16:9, 100% field of view, 4× resolution, 2× MSAA, 8× anisotropic
filtering selected and persistent bodies. The sampled texture had no
mipmaps, so it used 1× filtering. Muted on-screen runs held the trigger
from load and measured updates 24485–24826 after 18 warmup updates.
All seven runs matched for recorded controls and gameplay. The final
build adds the AppKit window ownership fix to the revised build.
There are no map, save or update checks in the optimization.

| Build | Game FPS | Display FPS | Updates with extra views | Longest run without extras | Audio underruns |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline 1 | 29.63 | 30.35 | 8/342 | 334 | 8 |
| Baseline 2 | 29.72 | 30.44 | 8/342 | 334 | 9 |
| Revised 1 | 29.97 | 47.17 | 197/342 | 84 | 2 |
| Revised 2 | 29.97 | 41.21 | 128/342 | 77 | 2 |
| Final 1 | 29.92 | 30.62 | 8/342 | 187 | 5 |
| Final 2 | 29.92 | 35.88 | 68/342 | 237 | 11 |
| Final 3 | 29.97 | 49.71 | 224/342 | 62 | 3 |

The last two runs had complete display timestamps. Revised 2 missed two
timestamps and the others missed one each. The longest run uses composition
logs, independent of those timestamps. The final build still spent 2.1–7.9
seconds at a time without extra views. Every run would fail the example
30-update limit. These runs predate Adaptive supersampling.

With no trigger input, the baseline and final build both displayed 60 FPS.
The first AI trace difference in that control run was at 24754. Enhanced
declined one mounted rifle advance. The renderer comparison above uses
the matching sustained-fire traces only.

#### Earlier comparisons

An offscreen mounted-gun replay on Guadalcanal held fire for 480 updates
at 3× resolution, 16:9 and 2× MSAA. The original renderer produced 20
intermediate views. The revised renderer produced 467, including 437
shared passes. Both runs recorded 238 updates with mounted fire and
identical [campaign traces](Campaign.md). The game ran at 29.97 and
29.96 updates/s respectively. CPU p95 increased from 18.14 to 22.00 ms
and the revised run had two intervals above 50 ms versus zero before.
These are single runs. The counts measure rendered views, independent
of how many images reach the display.

One complete **on-screen** replay with the settings and controller
changes also present increased displayed FPS from 31.25–31.32 in two
baseline runs to 59.44. Over updates [23680, 24160), the display showed
472 intermediate frames, up from 22. The game averaged 29.97 FPS with
the same campaign trace and 238 mounted firing updates. A second run
returned zero presentation timestamps and is excluded from this result.
This measures a 60 Hz display and one camera position under sustained fire.

The [scene encoder](../apple/EaglScene.mm) repeats the device's two
sample positions in a four-sample target. One pair stores the game
frame and the other stores the immediately preceding pose. The encoder
renders earlier poses separately in chronological order. The synthetic
60, 90 and 120 Hz tests compare the full resolve of every pose against
independent draws. A coverage mask selects one
pair for each pose. Eligible smoke billboards keep the game's positions
and tint in the shared pair, so their shader runs once with independent
depth tests and blending at all four samples. This preserves partial
occlusion at the ship and gun barrels. Keep early depth testing off
for shaders that return a sample mask. On M1 a read-only depth test
combined with that mask doubled an additive overlay in both views.
The paired regression compares both images against separate passes,
including a depth-writing cutout between two read-only draws.
The [resolve](../runtime/EaglShader.hpp)
averages each pair separately, rounding odd channel sums upward to
match hardware RGBA8 resolves. Neither image changes resolution.

### Native screen composition

The [display worker](../runtime/DisplayMetal.hpp) associates each game
frame and its optional extra views with the exact VI source texture.
It discards consumed, stale and pre-restore associations. When a camera
cut leaves just the game frame, the same scaler handles that frame.

Direct uses native composition with both Smooth Motion settings.
With motion off it encodes directly into the drawable, without a second
copy or a display worker. Adaptive selects a view count from panel
timing, motion history and recent GPU work. The [benchmark](SmoothMotion.md)
also tests the worker alone and a fixed midpoint between updates.

The [layout code](../runtime/Screen.hpp) starts with the selected Metal image bounds
and the actual drawable dimensions. Original mode uses the VI active
picture ratio, which can differ slightly from 4:3. The three wide modes
use the same aspect selection as the lens and HUD. The producer applies
the crop at the internal scale, fits and centers the picture, and clips
both sides against the original source extent. The viewport before
clipping and the controller scaling remain available for other clients.

The [screen producer](../runtime/ScreenOutput.hpp) obtains a display
slot or a drawable and snapshots the finalized ImGui draw lists once.
A mismatch between the layout and the target returns to the reference
path before drawing. The [Metal pass](../runtime/ScreenMetal.hpp)
clears the bars and scales the game image directly into each output.
The same encoder then applies the UI with the full output viewport,
per-command scissor rectangles and texture bindings. UI draws preserve
destination alpha and may extend into the bars. All views share the
same UI vertices and indices. The command buffer retains their resources.

With Off, Enhanced commits the drawable at the scheduled swap. With
a worker, it commits composition before the VI wait and hands the slot
to the worker at the scheduled swap. Both paths skip the backend
backbuffer bind, utility draw and reference presentation call.
Normal direct frames skip the reference vertex flush, draw rectangle,
swap time calculation and suggested window size callback. The Enhanced
host owns the window and ignores size suggestions. The native swap uses
the VI deadline and retains the early arrival offset across mode changes.
The clock tests cover immediate, early, smoothed and late arrivals.

The shared presenter still receives video interrupts, supplies the VI
timestamp, waits on the guest clock and notifies listeners. Enhanced
uses the backend's ImGui layout and textures and the same Metal queue.
Pending uploads and screenshots flush on that queue before submission.

Surface changes, stereo, custom post-processing, nondefault resampling,
color correction, unsupported overlays or formats, missing views and
unrecognized source textures use the reference path. A fallback can
reuse a slot already acquired for this frame without finalizing the
UI twice. Normal app launches retain the original rendering options.

At 60, 90 and 120 Hz a complete set of direct views uses
Metal's `afterMinimumDuration` to space each drawable from the previous
presentation. The interval is 99% of one refresh period to allow for
fractional refresh rates and timestamp rounding. When a complete set
gives way to a single image on the same screen, the first single image
keeps the relative spacing to protect the pending real drawable. Further
single images, other refresh rates and the reference renderer keep
absolute deadlines. Normal presentation does not read back pixels or
advance the game.

## Remaining work

| Phase | Next implementation and evidence |
| --- | --- |
| 5 | Cover remaining draw methods and validate clipping and draw ordering before removing the display-list rendezvous. |
| 6 | Cover remaining material and lighting variants, animated textures and render-to-texture dependencies. |
| 7 | Close lighting and temporal differences, verify scene boundaries in motion and reduce particle overdraw in slot 2. |
| 8 | Feed game-visible copies and reads from Metal and cover remaining overlays. Separate guest-visible VI scheduling from the remaining presenter callbacks. Compare pause, saves, movies and aspect changes at 60, 90 and 120 Hz. |
| 9 | Verify continuous play through full missions, transitions and state restores. Require matching gameplay and images plus sustained 60 FPS presentation at 3× and 2× MSAA on M1, including slot 2. |

## Testing and fallback

Run from the repository root after building. The Metal tests use generated
inputs. Campaign tests need [your own local checkpoints](Performance.md#build-a-local-library).
Run display benchmarks one at a time with the display awake and unlocked.
The EAGL visual comparison runs offscreen and needs no display timestamps.

```sh
python3 -m unittest tests.test_geometry tests.test_materials tests.test_skinning tests.test_scene
python3 -m unittest tests.test_motion tests.test_benchmark_enhancements tests.test_eagl
python3 scripts/benchmark_enhancements.py deck-combat pearl-slot2 --stages 5 6 7
python3 scripts/verify_eagl.py pearl-slot2
python3 scripts/verify_eagl.py --strict --continuous
python3 scripts/verify_eagl.py --isolated pearl-slot2
python3 scripts/verify_eagl.py --strict --blur-handoff
python3 scripts/verify_eagl.py --direct
python3 scripts/verify_eagl.py --strict --direct --blur-handoff
python3 scripts/verify_eagl.py --strict --views --blur-handoff
python3 scripts/verify_eagl.py --views carrier pearl-slot2
python3 scripts/verify_eagl.py --views pearl-slot2 --native-baseline .build/verify-eagl-EXAMPLE
python3 scripts/verify_eagl.py --profile-pairs pearl-slot2 --native-baseline .build/verify-eagl-EXAMPLE
python3 scripts/verify_eagl.py --save-handoff
python3 scripts/verify_eagl.py --present pearl-slot2
python3 scripts/verify_eagl.py --sustain carrier pearl-slot2
python3 scripts/verify_eagl.py --play
python3 scripts/verify_eagl.py --play --strict
python3 scripts/verify_eagl.py --play --motion off pistol
python3 scripts/verify_eagl.py --play --motion independent pistol
python3 scripts/verify_eagl.py --play --motion smooth pistol
python3 scripts/verify_eagl.py --play --sustain pearl-slot2
python3 scripts/smoke.py --enhanced --benchmark --filter-media --scale 3 --seconds 145 --check-layout
python3 scripts/smoke.py --enhanced --features --deck-state "$DECK_STATE" --scale 3 --seconds 42 --check-layout
```

For the last command, set `DECK_STATE` to a local deck combat checkpoint.
`--check-layout` uses the packaged app offscreen with direct rendering
and Adaptive motion. At the first frame for each aspect and MSAA combination
it computes the reference rectangles independently, draws the reference
output and checks every resulting surface, including intermediate views.
The fresh boot covers Original at 1× sampling. The deck run requires
16:10, 16:9 and 21:9 at 2× MSAA and 16:9 at 4×. These readbacks can affect
timing. Use separate runs for performance.

`--play` runs a reference process and a continuous direct process. It
compares the scripted gameplay trace and requires direct registration
and one independent screen submission per update, including one before
the measured window. Each composition must have a corresponding layout
and timed swap in order. The layout must use the requested 16:9 and 2×
MSAA, agree on size and view count and center the image in the window.
A reference layout may run only on the requested capture updates.
The verifier matches the cache ID and source tick of the last VI
request to the native publication. It also requires the same increasing
Metal serial at publication, VI selection and composition. It rejects
reference render targets and framebuffers on the direct path.
It checks composition and commit order, UI triangle counts and the
number of intermediate views. The `recycled` count records how often
a released array was ready for the next scene. For windows of at least
ten frames, the check requires reuse on at least 90% of submissions
to catch allocation churn. This threshold applies to test results only.
A fallback, unexpected reference replay, skipped draw, reused
source or missing view fails the run. Plain `--play` requests no screenshots
and records game timing under `metrics`. The `screen.coverage` result
counts distinct gameplay updates with an extra view and the longest
consecutive stretch without one. It excludes the leading frame. Extra
views on a later update cannot hide an earlier gap. Only the visible
test below checks what the display actually showed.

Each `--play` run requires the guest framebuffer monitor on both sides.
It compares one 640 × 448 display copy per measured update, including
the destination, and checks that direct play issues no reference copies.
It groups half-size RGB565 writes with the following display, starting
after the last warmup display. The reference destination and count
must agree with the pre-GX request and Metal copy. For these checkpoints,
only a target carried over from the previous frame should blend. A fresh
target should just seed the history. The standard deck window also
requires all 57 consecutive copies and blends, even if both logs were
to lose the same effect. The boot test checks that enabling blur again
after a gap never blends a stale texture.

With `--play --strict`, a test-only [particle hook](../runtime/EaglParticles.hpp)
reads the last 96 bytes at the loop branch, including the partial gather
line and any wrap in the FIFO ring. Each quad must contain the four
positions, colors and UV pairs in game order. Neither the native draw
nor the reference decoder supplies expected pixel data for this check.
At EndFrame the renderer records the packet counts alongside the
submitted quad count. Logging a live count at the later display-copy
callback could include particles from the next frame. The verifier
checks every submission and requires all 36 compiled sites (16 byte
and 20 float stores) at slot 2. Capture-free runs omit this hook.

The same command performs two pixel checks at six updates per checkpoint.

- Compare the game image from each process, before window scaling. The
  report records the number of changed pixels, the sum of absolute
  channel differences (`absolute_rgb`), the mean per channel without
  rounding and the largest single-channel difference. For a mismatch,
  `peak` locates the first such pixel and gives both RGB triplets. Any
  difference still fails the strict image check.
- In the direct process only, pass the same Metal textures through both
  screen paths in order on the same queue, using the same finalized
  UI. The `screen` report requires an exact match on all four channels
  of every sampled game and intermediate output, including bars and UI.
  `native_only` counts updates without a reference screen replay,
  `ui_frames` counts updates with UI geometry and `compared_ui` counts
  sampled surfaces with UI. This isolates composition from 3D shading
  differences. It cannot verify when macOS presented a drawable.

Use `--play --sustain` for a separate visible test without capture stalls.
It checks every intermediate timestamp against its native source and
adjacent real frames, including the real frame immediately before the
comparison if interpolation is already running. Warmup and shutdown
views receive no credit in the measured interval.

The visual comparison requires Pillow and the locally registered states.
Omit the names to compare one checkpoint per mission. The script runs each
checkpoint twice by default with separate cards and caches. It checks every recorded
update for input, ammo, shots, timer, field of view, map and level. It
requests three independent scenes 60 updates apart. The two complete
gameplay paths each capture six RGB images, one at every request and
another two updates later. Isolated visual replays use synchronous
specialized shaders on both sides to eliminate differences from pipeline
compilation timing. Gameplay and timing benchmarks retain asynchronous
compilation. A missing image or a blank reference fails the check. The
default tolerance permits one 8-bit level on up to 0.001% of pixels.
Use `--strict` to require exact RGB or
`--mode native` to exercise the path without the extra reference decode.
Logs, captures and a JSON report stay in a private directory under `.build/`.

The `frames` checks compare the two complete game outputs at identical
requested updates. In verify mode, `world_only` reports the separate Metal
images (`scene-*.png`) with per-channel mean absolute RGB error on a 0–255
scale. Each row records the original error and the fixed two-update
follow-up. Both are diagnostic. Neither can replace a failed complete
game frame comparison. The two paths have different latency and layer
coverage. A replay fails if the submitted mesh count differs from the
validated transform, projection, texture or material count. Missing or
blank captures, failed GPU submission, texture differences, rejected
mesh, actor, particle or immediate inputs and missing deck glyphs or
slot 2 particle, color or HUD work also fail the replay. A pass still
permits unhandled draw families and image differences in the independent pass.

With `--continuous`, verification starts a second independent scene target
130 logical updates after the first image request. It runs for 90 updates
and finishes the last complete EAGL frame. The target, MSAA color and
depth resources stay in private GPU storage. One queue orders the passes
and limits outstanding submissions to three. Each buffer must complete,
including the final partial group. No pixels from this interval are read
back. The JSON `stream` row includes frame counts, rejected work and Metal
GPU timestamps where available. Those timestamps exclude CPU work and
presentation. The reference renderer still runs during the test.

`--isolated` adds a third replay. During the 90-update interval it
suppresses the reference geometry on the same CPU and FIFO thread. A
matching strip-only list consumes its recorded cycle count. Other lists
still execute state commands and charge vertex cycles without loading or
submitting the geometry. The test requires observed bypasses and zero
draws through the display-list bridge. It also disables the reference
texture comparison callback and checks the decoded level counts. Both streams drain before copying
their last private color surface. Their RGB, draw counts, scene counts
and gameplay trace must agree. Two later screenshots check the restored
reference path against the original replay. No user setting enables this
experiment. GX state processing, framebuffer operations and display
scheduling still run.

`--direct` replaces the third replay with a full FIFO bypass. It requires
one token, display request, texture exchange, direct registration and
completed Metal submission per rendered frame, plus zero calls through
either geometry bypass.
At offsets 153 and 194 from the first request it compares the native
resolve to the game capture byte for byte. A separate mean absolute RGB
error in levels per channel measures the result against the original
game. The exact transport check does not imply matching shading. The
`--strict` switch applies to the reference and restored game images.
Raw captures, logs and states stay local.

For a change expected to preserve the native image, pass the printed
directory from an earlier successful run as `--native-baseline`. Replace
`.build/verify-eagl-EXAMPLE` with that directory. Use the same checkpoint
and the same `--direct`, `--views` and `--blur-handoff` options. The check
requires the same stream interval, number of views and capture updates.
It requires exact RGB on the native stills, the last resolve and both
output samples. A views run also checks each previous endpoint and
midpoint. Run the ordinary reference comparison separately when changing
the intended shading or pixel placement.

`--views` includes the direct comparison and requests one midpoint per
eligible update offscreen, ignoring the display time budget. At each of
the two transfer checks it reads the previous resolve, the midpoint and
the real resolve. Both comparisons against the midpoint must change RGB.
This rejects duplicate endpoints. Inspect the images for motion quality.
The normal control still checks the final resolve and gameplay outputs.

`--profile-pairs` adds GPU timing to `--views`. Run this alone on the
GPU. The test waits for earlier work on the Metal queue, submits each
scene once and waits for completion. The first scene seeds the poses.
The report separates it and any later single-view submissions from the
midpoint and real-frame pairs. It checks each timestamp against the
completed stream and counts pairs above the 30 ms budget. The slot 2
profile also requires a shared pass on every update after warmup.
Use ordinary `--views` to check devices without this capability. These waits
deliberately serialize the replay. Use the GPU durations to compare
shader changes. Wall time, audio and display FPS in this mode do not
represent normal play.

`--save-handoff` exercises the deck combat checkpoint with `--direct`.
After 32 updates the host requests a numbered save on a disposable
card. Both runs use the same request tick. The control runs for 33
frames. In the direct replay, requesting a save ends the bypass early.
The test requires a request inside the bypass, a queued slot and a
write after the handoff. It still checks the first direct transfer at
offset 153, the last resolve and the return to reference rendering.
Two fresh reference processes load the resulting states. The test
requires matching gameplay for 101 updates and exact RGB at four
capture points. The first two images must also match the uninterrupted
reference replay. Input
evidence accumulates from process start, so the test compares that mask
between processes with the same starting point. It compares the mission,
timer, shots, ammunition and field of view with uninterrupted play.
All cards, slots, images and logs remain in the local replay directory.

`--present` runs an offscreen gameplay reference followed by a visible
benchmark. The visible run disables comparison readbacks and uses the
playable geometry bridge outside the direct interval. Its offscreen
reference has EAGL capture disabled. Use a separate visual replay for
per-mesh reference loader comparisons. The visible run checks the same
transport counters and requires a timestamp for each real
frame through the final display copy. Intermediate views are counted
separately. Each presented intermediate callback must match a native
screen composition for the same update and fall between the surrounding
real frames. Source updates must advance and callbacks must have distinct
display timestamps. The check fails if the screen is locked or a real
callback is missing. The report distinguishes unshown views from actual display
timestamps. If the timestamp check fails, the raw counts stay in
`unverified_display` alongside the failure and gameplay measurements.

For sustained and unverified runs, `composed_unshown` counts updates
where the screen pass prepared at least one intermediate view but
no midpoint had a positive timestamp. The difference from `unpaired`
counts updates with no composed midpoint. The `longest_display_gap`
field identifies both ends of the worst interval by update and view.
Host wall and CPU times come from the update at the end of the gap
when a timing row exists. They help locate a stall without attributing
the whole interval to the GPU. The raw unverified interval includes
warmup, while the sustained interval uses the measured updates only.

The full checkpoint must also pass the normal game pacing, clock and
audio checks. A missing or unexpected pipeline preparation event fails
the test. Passing these checks alone does not establish 60 FPS.
Run it on an awake display without competing GPU work. This option
measures presentation and needs a separate `--direct` run to compare RGB.

`--sustain` extends the visible test to the entire registered gameplay
window. It starts pipeline preparation 16 updates before the window and
requests direct rendering eight updates before the first measured tick.
It checks every tick for a real presentation and at least one intermediate
view. It also requires a mean of at least 59.4 displayed FPS (99% of
60 Hz) and no interval above 25 ms. Clock, audio and gameplay checks
remain separate requirements. A checkpoint covers part of a mission.

`--blur-handoff` begins the stream earlier in deck combat. A suppressed
reference frame cannot supply valid input to a later blur pass. The
verification renderer keeps the native stream active until a frame stops
copying history. If the effect is still live at 210 updates, the check
fails. The control and isolated runs must release history together. The
original game is then run at the two exact post-release capture updates.

| Test | What it checks |
| --- | --- |
| [EAGL](../tests/eagl.mm) | Mixed-index strips, camera switches, pose queue, texture formats, palette replacement, MSAA depth clears, skinning, particle blending, output blits, malformed input and eviction |
| [EAGL handoff](../tests/eagl_transport.mm) | FIFO events and batching, video selection, deferred saves, qualification and release |
| [Geometry](../tests/geometry.mm) | Byte collisions, stream alignment, invalidation, eviction and GPU reads after reset |
| [Materials](../tests/materials.mm) | Metal output against a scalar reference for each variant, bindings and fallback |
| [Skinning](../tests/skinning.mm) | Packed weights, gather and FIFO boundaries, bad uploads, lighting, interpolation, draw and replay bindings |
| [Scene](../tests/scene.mm) | Cadence, backpressure, three pose renders, screen crop, filtering, borders, unpaired frames, dependency barriers, queue order and teardown |

For a process-wide comparison set `RISING_SUN_NO_NATIVE_RENDERER=1` before
launch. Adaptive then uses the fixed 60 FPS test path. Alternatively disable
individual changes with `RISING_SUN_NO_NATIVE_GEOMETRY=1`,
`RISING_SUN_NO_NATIVE_MATERIALS=1` or `RISING_SUN_NO_NATIVE_SKINNING=1`.
These switches leave the older particle optimization in place. Classic has
no Enhanced session and uses its original paths.

Benchmark stage numbers differ from the implementation phases. Stage 5 is
the earlier 60 FPS renderer. Stage 6 enables the first four changes.
Stage 7 adds EAGL geometry and requires submissions in the timed window.
Select it explicitly with `--stages 6 7` for a paired timing run.
The JSON report separates windowed display statistics from `native_samples`,
the last available periodic counters for each subsystem. These counters can
include warm-up and shutdown. In the measured interval `scene_draws` counts
encoded additional 3D draws, `worker_draws` counts the subset encoded
asynchronously, and `middle` counts positive Metal presentation timestamps.
A presented frame can include stationary objects.

## Apple M1 validation

See the [earlier M1 measurements](NativeRenderingValidation.md) for the
step-by-step comparisons of the mesh bridge, textures, lighting, particles,
screen output and display pacing. The runs below cover direct VI selection
and interpolation of animated materials.

### Direct VI selection and Metal texture reuse

The [selection test](../tests/eagl_transport.mm) requests an older address again,
overwrites it and expires the new owner. It checks that neither a lock
nor a memory change can resurrect the old frame. The Metal test holds
one image through seven renders at 1× and 2× MSAA. Both the retained
image and the newest one keep their expected colors after scene teardown.
The test also checks rejection of duplicate returns and invalid arrays.

The parallel `--play --strict` run on M1 used all nine campaign states
at 3×, 16:9 and 2× MSAA. All 2,579 scripted updates matched the reference.
Including the nine leading frames, all 2,588 VI selections matched their
native frame IDs and all 2,588 rotations reused a released Metal array.
This excludes the initial allocations before the measurement window.
The 2,534 unsampled updates ran without a reference screen draw.
The remaining 54 updates compared the same scene and UI through both
screen paths. All 103,777,920 pixels across 86 surfaces matched. The
parallel processes generated only 1,655 intermediate views during the
windows, so this run cannot establish sustained frame delivery.

**The 3D comparison still fails exact equality.** Before scaling, all 54
captures differed from the reference. A total of 1,409,213 of 173,384,064
pixels differed. Mean absolute RGB error averaged 0.0080 per channel
on a 0–255 scale. The largest channel difference was 98 in slot 2 at
update 6105.

Comparing native builds, 52 of 54 images matched the previous build.
Deck combat at 2155 and 2157 differed by at most one channel level.
The previous run began direct rendering at 2090. The new run started
at 2067. A disposable build delayed qualification to control the first
direct update. Starting at 2090 reproduced both previous images exactly.
Starting at 2067 reproduced the changes at 31,404 and 15,856 pixels,
respectively. The history available when motion blur starts affects
this comparison. Record the takeover tick when comparing builds.

The deck save at 2317 was written at 2320 after handoff. All 101
restored gameplay updates and all four images matched. Slot 2 also
passed a separate 90-frame test with 89 intermediate views and an
identical final resolve. The isolated slot 2 replay without capture
generated 482 real frames and 482 intermediate views including the
leading frame. Over 480 intervals it averaged 29.97 game FPS at 100%
speed with no audio underruns or intervals of 50 ms or more. The
locked display supplied no positive presentation timestamps.

The full suite passed 163 tests using both discs. The 83 focused tests
passed under Metal validation, AddressSanitizer and UndefinedBehaviorSanitizer.
The 145-second packaged boot created a profile on a disposable card. The
74-second gameplay window at 3×, 4:3 and 1× sampling averaged 29.97 game
FPS at full speed, with no audio underruns or intervals of 50 ms or more.
The log recorded 2,323 direct submissions with no bridge draws or
reported errors. The separate 42-second deck test exercised quick save,
slot 1, restore, pause, aim, zoom, controls, HUD, changes of aspect and
MSAA. Captures showed the title, card prompt, ship interior, deck,
objectives, 16:10, 21:9 and the pause menu. The feature run includes
deliberate pauses and state loads. Its 18 audio underruns and 21 intervals
of at least 50 ms are outside the uninterrupted gameplay measurements.

### Offscreen coverage before texture interpolation

Each checkpoint ran without image capture at 3×, 16:9, 100% field of
view and 2× MSAA. The eight new direct runs used the reference traces
from the same build above. Slot 2 used its separate capture-free run.
Each run used the checkpoint's scripted input. The counts exclude the
leading frame. The CPU column gives the 95th percentile of the recorded
game update cost.

| Checkpoint | Updates | Updates with an extra view | Game FPS | CPU p95 |
| --- | ---: | ---: | ---: | ---: |
| Carrier | 241 | 241 | 29.96 | 13.61 ms |
| Deck combat | 351 | 351 | 29.97 | 19.33 ms |
| Fall | 241 | 241 | 29.97 | 14.06 ms |
| Gold | 241 | 241 | 29.97 | 13.72 ms |
| Kwai | 241 | 240 | 29.98 | 18.60 ms |
| Midnight | 301 | 301 | 29.97 | 15.48 ms |
| Pearl Harbor slot 2 | 481 | 481 | 29.97 | 32.17 ms |
| Pistol | 241 | 241 | 29.96 | 14.19 ms |
| Singapore | 241 | 241 | 29.97 | 16.81 ms |

All 2,579 gameplay updates matched. The compositor received an extra
view on 2,578 updates. All nine ran at full game speed with no audio
underruns or intervals of 50 ms or more. No positive display timestamps
were available. These counts measure composition only. They leave
the visible frame rate, dropped drawables and presentation gaps unverified.

### Texture motion with a stationary camera

Kwai had one missing intermediate view, at update 318. The CPU took
12.80 ms. The native image reached the compositor. A temporary probe
associated this publication with render tick 316. All 1,124 transforms
matched the previous pose exactly. The camera was continuous and the
GPU estimate was under 10 ms. The renderer skipped the extra view
because it had no changing transforms.

Separate captures at 317 and 318 showed changes at 243,167 pixels
in the reference image and 243,178 in the native image. Across 965
draws, 114 meshes changed texture matrices. Particle vertices and
one orthographic batch also changed. The new
[texture history](../runtime/EaglMotion.hpp) handles steady translation
in `Cpt_Texture1` and `Cpt_Falloff_Texture1` block 3. The two steps must
agree within 0.1% of the largest current displacement. The renderer
does not synthesize new gameplay poses for this case.

The [Metal test](../tests/eagl.mm) holds the camera and mesh fixed,
then scrolls a filtered texture across a black and white boundary. At
1× and 2× MSAA the midpoint matched a separate draw at the halfway
coordinates. The game image matched a separate draw at the original
coordinates. An independent test checks discontinuities, wraps, large
steps, stops, camera cuts, lens changes, texture replacement, scaling,
clamp mode and HUD exclusion.

On a capture-free Kwai replay, the renderer interpolated 51 texture
matrices at update 318 and generated one intermediate view on every
one of the 241 measured updates. A separate diagnostic read back the
1920 × 1344 Metal textures for that interval. The midpoint differed
from the previous image at 193,605 pixels and from the current one
at 526 pixels. The two game frames differed at 194,112 pixels. Seven
pixels had three distinct RGB values. This is a small visible change.
Rotating textures, particles and HUD geometry still use the current
game frame. A midpoint submission alone cannot establish how much of
the picture is moving smoothly.

The new parallel nine-checkpoint replay passed all gameplay checks.
Each of the 54 native game images matched the corresponding capture
from the build before texture interpolation. **All 54 still differed
from the reference renderer** by the same amounts reported above.
Both screen paths matched on 85 sampled surfaces including UI and
bars. The new run delivered 1,528 extra views to the compositor
under parallel load. The nine windows again selected and recycled
all 2,588 eligible frames directly. The save handoff, 101 gameplay
updates, four restored images and the separate 90-frame slot 2 resolve
comparison passed. The suite passed 165 tests with both discs. All
85 focused tests passed under Metal validation and both sanitizers.

The packaged app booted with a fresh profile at 3×, 4:3 and 1× sampling.
Its 73-second gameplay window held 29.97 game FPS and full speed with
no audio underruns or 50 ms gaps. The log showed 2,311 direct submissions,
zero bridge draws and zero reported submission errors. The 42-second
feature test passed quick and numbered saves, restores, pause, telemetry,
controls, aim, zoom, HUD, aspect and MSAA checks. It recorded 21 audio
underruns and 22 intervals of 50 ms or more across the entire process,
including startup and transitions. One 253 ms interval coincided with
the switch to 4× MSAA. The reviewed captures covered the title, save
prompt, ship interior, deck, objectives, 16:10, 21:9 and pause.

### Offscreen coverage after texture interpolation

The final M1 runs used the same 3× resolution, 16:9 aspect, 2× MSAA,
100% field of view, scripted inputs and fixed comparison windows.
Slot 2 used the capture-free `--play` run. The other eight direct
replays ran individually without capture and used their corresponding
reference traces from this build. Each of the 2,579 gameplay updates
matched the reference and produced one extra view. No uninterrupted
window recorded an audio underrun or a frame interval reaching 50 ms.

| Checkpoint | Updates | Updates with an extra view | Game FPS | CPU p95 |
| --- | ---: | ---: | ---: | ---: |
| Carrier | 241 | 241 | 29.97 | 13.46 ms |
| Deck combat | 351 | 351 | 29.97 | 19.45 ms |
| Fall | 241 | 241 | 29.97 | 14.06 ms |
| Gold | 241 | 241 | 29.98 | 13.87 ms |
| Kwai | 241 | 241 | 29.98 | 18.38 ms |
| Midnight | 301 | 301 | 29.97 | 15.81 ms |
| Pearl Harbor slot 2 | 481 | 481 | 29.97 | 31.16 ms |
| Pistol | 241 | 241 | 29.97 | 14.42 ms |
| Singapore | 241 | 241 | 29.97 | 17.66 ms |

The Mac was locked and every display timestamp was zero. These results
cover game timing and Metal submission. They cannot establish 60 FPS
on screen or verify 90 or 120 Hz pacing. Repeat `--play --sustain`
on an unlocked display without concurrent replays. In particular,
check slot 2 for missed drawables during the first eight seconds.

### Mission titles, fogged particles and early Metal preparation

The reference font state at updates 218 and 219 used a strict alpha
threshold. The native font path had kept the sprite setting. After
restoring the threshold, Pistol Pete at update 220 went from 12,379
differing pixels to 1,590. Carrier at 255 went from 22,995 to 1,526.
A Metal regression checks alpha values 15, 16 and 17 after modulation.
Only 17 should survive at either 1× or 2× MSAA.

A separate fog shader avoids an unused discard on thin particles.
The largest channel difference across six Midnight images dropped
from 33 to 17. Tests cover both blend modes, a material that still
requires alpha testing, and 48 thin quads against a moving occluder
in paired and independent views. Applying the same change more
broadly increased the peak difference on Gold, so it stays limited
to eligible emitters.

The fog shader now evaluates just the single texture layer guaranteed by
the emitter checks. It uses the general material's UV quantization, tint
rounding, alpha correction and fog calculation. The [Metal fixture](../tests/eagl_objects.hpp)
compares RGBA against an always-passing alpha test in the general material
at 1×, with both blend modes, transformed coordinates and both fog formulas.
The 2× coverage checks remain separate because a discard can affect MSAA.

In the parallel replay Carrier previously began direct submission
at update 186, missing the required start at 180. With earlier
preparation it started at 161. This timing can vary under load.
All nine checkpoints reached the comparison windows in this run.

#### Image and gameplay comparisons

The before and after runs used the same six updates per window at 3×,
16:9 and 2× MSAA. The 54 pairs contain 173,384,064 pixels. Rechecking
the two sets of reference images found a one-level difference at two
pixels in slot 2 at update 5985. All other reference pixels agreed.

| Measure | Before | After |
| --- | ---: | ---: |
| Pixels with any RGB difference | 1,409,213 | 1,147,126 |
| Sum of absolute channel differences | 4,158,640 | 2,148,060 |
| Mean absolute error per channel on a 0–255 scale | 0.007995 | 0.004130 |
| Largest channel difference | 98 | 98 |

**All 54 scene images still fail exact comparison.** Total absolute
error fell 48.3%, with no improvement in the six slot 2 images. Its
largest difference remains at update 6105, pixel (717, 98) of the
2389 × 1344 image. The reference RGB was (116, 64, 27). Direct output
was (214, 107, 42). The 86 screen comparisons with identical inputs
matched exactly, including the UI. They test composition separately
from game rendering.

All 2,579 scripted gameplay updates matched. In a separate 90-frame
slot 2 comparison, 89 intermediate views accompanied 186,180 draws
and 1,026,975 particle quads. The final resolve matched its single-view
counterpart at every pixel. The deck save request at update 2317
completed at 2320. All 101 gameplay updates and four images after
restore matched the reference.

All 168 project tests passed with both discs. All 88 focused tests
passed with Metal validation, AddressSanitizer and UndefinedBehaviorSanitizer.
The packaged build saved a fresh profile to a disposable card and
ran 74 seconds of ship gameplay at 3×, 4:3 and 1× sampling. It measured
29.96 game FPS at full speed with no audio underruns or intervals
of 50 ms or more. The log recorded 2,326 direct submissions with
no bridge draws or submission errors. It exercised the keyboard,
mouse and virtual gamepad. A separate 42-second deck run passed quick
and numbered saves, restores, pause, controls, aim, zoom, HUD, aspect,
MSAA and telemetry checks. Across startup and feature changes that
process logged 21 audio underruns and 22 intervals of at least 50 ms.
Reviewed captures show the title, card save prompt, ship interior,
deck combat, objective panel and pause menu. Both the 16:10 and 21:9
deck captures keep the HUD inside the frame.

#### Capture-free timing after the font and particle changes

The same packaged executable ran each checkpoint separately on M1.
The comparison used the recorded reference inputs, mission timer,
shots and ammunition at every update. Each 3×, 16:9, 2× MSAA window
ran at full speed with zero audio underruns and zero intervals of
50 ms or more. The paired column counts updates with an intermediate
view submitted to the compositor. Times are in milliseconds and GPU
values come from the application's timing counters.

| Checkpoint | Paired / measured | Game FPS | CPU p95 | Wall p95 | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Carrier | 241/241 | 29.97 | 13.72 | 35.19 | 2.52 |
| Deck combat | 351/351 | 29.97 | 19.27 | 34.25 | 0.28 |
| Fall | 241/241 | 29.97 | 14.10 | 34.99 | 3.49 |
| Gold | 241/241 | 29.97 | 13.96 | 34.89 | 0.71 |
| Kwai | 241/241 | 29.98 | 18.21 | 34.46 | 1.82 |
| Midnight | 301/301 | 29.97 | 15.65 | 34.46 | 1.00 |
| Pearl Harbor slot 2 | 481/481 | 29.97 | 31.06 | 34.41 | 8.54 |
| Pistol Pete | 241/241 | 29.97 | 14.20 | 35.05 | 2.77 |
| Singapore | 241/241 | 29.97 | 16.98 | 34.56 | 0.24 |

Including the leading frame in each window, all 2,588 native frames
had matching VI selections, screen submissions and reused surfaces.
Slot 2 still has the least CPU headroom. Its longest interval took
43.56 ms at update 6161, including 39.86 ms on the CPU. The display
was locked. There were no positive presentation timestamps, so these
runs cannot verify sustained 60 FPS on screen or higher refresh rates.

### Particle writes on Apple M1

At Pearl Harbor slot 2 the game emits thousands of particle quads
per update. A six-second [CPU profile](../scripts/profile_cpu.py)
attributed 257 of 3,818 samples on the game thread to the byte and
word MMU write functions. With the shortcut for writes inside a
gather line, those functions accounted for 24 of 4,321 samples.
The profiler affects pacing. The timings below come from separate
runs without profiling or screenshots.

Each prototype ran twice over the same 481 updates at 3×, 16:9 and
2× MSAA, one process at a time. The run order was C, B, A, B, C, A.
Times are in milliseconds per game update.

| Build | Mean CPU, run 1 | Mean CPU, run 2 | CPU p95, run 1 | CPU p95, run 2 |
| --- | ---: | ---: | ---: | ---: |
| A. Existing direct renderer | 29.60 | 29.43 | 32.54 | 31.54 |
| B. Shortcut for partial writes | 28.12 | 28.12 | 30.20 | 29.98 |
| C. Also change the complete burst transfer | 28.21 | 27.72 | 30.38 | 29.73 |

B reduced average CPU time by 4.7% compared with A. C gave little
further improvement in p95 and required changes to the complete
burst path, so the implementation keeps that path intact. All six
runs held 29.97 game FPS with an extra view on every measured update,
zero audio underruns and zero intervals of 50 ms or more. The final
build also guards the shortcut against fast memory and data caching.

#### Interrupts and particle coverage

In Fall of the Philippines through update 519, the game wrote 997,925
complete particle packets. The direct renderer submitted only 997,887
quads. All 38 missed observations had an external interrupt pending at
`0x80060f54`. An interrupt can be pending while the guest continues to
produce the quad. The observer now accepts this single pending flag
and leaves interrupt delivery to the CPU. It still rejects mixed flags,
faults and an active data cache.

The same interval now accounts for all 997,925 quads. Extending the
run to update 527 verified 1,022,063 packets with no byte differences.
None of the six Fall snapshots changed. The packet check caught a
problem the image samples missed. Tests also exercise the interrupt
at the batch return, all 32 partial line lengths, ring wrap and
corruption at every byte of the packet.

Midnight showed the same count discrepancy. At update 575, 647,078
quads had been submitted for 647,118 packets. Repeating the test
with the new observer gave 647,118 of 647,118, with no packet errors.

#### Campaign comparisons after the interrupt fix

The [strict replay](#testing-and-fallback) verified all 36 store
sites in each of the nine checkpoints. In the measured windows, the
native quad counts agreed with all 8,098,248 checked packets, including
5,447,711 in slot 2. The 2,579 scripted gameplay updates matched the
reference. All 2,588 frames including the leading frame per checkpoint
used direct submission, VI selection and a recycled surface.

All three groups of strict replays **failed exact scene comparison**.
Their only failures were the same 54 scene images. Comparing each
renderer with its own earlier captures found no changed pixels. Between
renderers, 1,147,126 of 173,384,064 pixels differed. The table uses
the largest absolute RGB channel difference at each pixel.

| Difference on a 0–255 scale | Pixels |
| --- | ---: |
| 1 | 1,085,419 |
| 2–3 | 39,970 |
| 4–7 | 11,598 |
| 8–15 | 6,412 |
| 16–63 | 3,666 |
| 64 or more | 61 |

The last group comprises 30 pixels in slot 2, 17 in Gold and 14
in Fall. The largest difference is still 98 in slot 2. The separate
test that feeds identical textures to both screen compositors matched
all 103,777,920 pixels across 86 surfaces, including overlays.

The slot 2 view test completed 90 game images with 89 intermediate
views. The final resolved image matched the single-view control.
On the deck the save requested at update 2317 was written at 2320.
The 101 gameplay updates and four frames after loading it matched
the reference restore.

#### Packaged app and independent timing

All 171 tests passed with both discs. The 91 focused EAGL and scene
tests passed under Metal API validation, AddressSanitizer and
UndefinedBehaviorSanitizer. The signed executable used for the replays
matched the packaged executable byte for byte.

A 145-second offscreen boot with a fresh disposable card saved a
profile and entered the opening ship at 3×, 4:3 and 1× sampling. The
test exercised keyboard, mouse and virtual gamepad input, live display
settings, media filtering and the FPS counter. The renderer registered
2,294 consecutive frames with 738,101 draws, no bridge draws and no
submission errors. The 73-second unpaused window ran at 29.97 game
FPS and full speed with no audio underruns or intervals of 50 ms or
more. Including startup, the process logged 20 of each.

A separate 42-second deck test passed quick and numbered saves,
restores, pause and resume, controls, aim, zoom, HUD, telemetry, aspect
changes and 4× MSAA. It recorded 16 audio underruns and 22 intervals
of 50 ms or more across startup and the feature transitions. Captures
show the title, card prompt, ship interior, deck combat, objectives,
pause menu and 16:10 and 21:9 views. The pause screen retained 16:9
and the three objective lines fit inside the panel.

The final timing pass ran one checkpoint at a time without screenshots
or packet instrumentation. Each replay used 3×, 16:9 and 2× MSAA.
Input, map, level, timer, field of view, shot count and ammunition
matched the original trace at every update. The paired column counts
updates with an extra view. All percentiles are in milliseconds.

| Checkpoint | Paired / measured | Game FPS | CPU p95 | Wall p95 | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Carrier | 241/241 | 29.97 | 14.39 | 35.20 | 2.22 |
| Deck combat | 351/351 | 29.97 | 18.72 | 34.71 | 0.31 |
| Fall | 241/241 | 29.97 | 13.77 | 34.78 | 4.47 |
| Gold | 241/241 | 29.97 | 13.85 | 35.15 | 1.22 |
| Kwai | 241/241 | 29.97 | 18.43 | 34.90 | 0.86 |
| Midnight | 301/301 | 29.97 | 15.18 | 34.55 | 1.50 |
| Pearl Harbor slot 2 | 481/481 | 29.97 | 29.83 | 34.63 | 7.10 |
| Pistol Pete | 241/241 | 29.97 | 14.40 | 35.30 | 2.41 |
| Singapore | 241/241 | 29.97 | 16.55 | 34.46 | 1.00 |

Every measured window ran at full speed with zero audio underruns
and zero intervals of 50 ms or more. Slot 2 CPU time averaged 28.03 ms.
Four of its 480 intervals had more than 33.37 ms of CPU work. At
update 6025 the CPU took 40.30 ms and the whole interval took 45.42 ms.

The display was locked. All 2,579 measured updates had an extra screen
submission, but no positive display timestamp was available. The test
cannot establish sustained 60 FPS on screen or 90–120 Hz presentation.

### Native window layout and swap timing on Apple M1

The [scene tests](../tests/scene.mm) exercise all four aspects, an
odd number of border pixels, analog VI correction, source trimming,
clipping on both axes, the one-pixel snap threshold and invalid input.
Clock cases cover early, late, immediate and smoothed deadlines.
The [replay tests](../tests/test_eagl.py) reject missing or reordered
layout evidence, off-center content, extra reference calls, missing
surface comparisons and a swap without a VI deadline.

A separate local check compared one million generated layouts with
the pinned presenter's rectangle functions. The sample used a fixed
seed of 69, window sizes from 300–5100 by 200–3300, all four scales
and aspect modes, five VI ratios and both crop settings. Each edge
could lose up to 30 source pixels before scaling. The source rectangle,
unclipped viewport, clipped destination and controller adjustment all
matched. This was a CPU experiment with simulated window and video
inputs. The packaged tests below also used actual game frames.

#### Packaged display changes

On a 1440 × 838 surface the reference and native paths independently
selected the following rectangles. Positions are measured from the
upper left. The last column includes the game image and any extra views
on that update. Every comparison included the bars and UI.

| Mode | Sampling | Origin | Size | Matching surfaces |
| --- | ---: | --- | --- | ---: |
| Original | 1× | 175, 0 | 1091 × 838 | 1 |
| 16:10 | 2× | 50, 0 | 1341 × 838 | 2 |
| 16:9 | 2× | 0, 14 | 1440 × 810 | 1 |
| 21:9 | 2× | 0, 111 | 1440 × 617 | 2 |
| 16:9 | 4× | 0, 14 | 1440 × 810 | 2 |

The 145-second fresh boot created a profile on a disposable card and
entered the opening ship. Keyboard, mouse, virtual gamepad, media
filtering, display changes and FPS counter checks passed. The renderer
submitted 2,266 consecutive game images without bridge draws or errors.
The 72-second gameplay window at 3× averaged 29.97 game FPS with no
audio underruns or intervals of 50 ms or more. Across the full process
including startup, the counters recorded 17 underruns and 22 such
intervals.

The separate 42-second deck test exercised control settings, aim,
zoom, HUD, telemetry, pause, quick and numbered saves, restores and
the aspect and sampling changes above. Including startup and transitions
it recorded 19 underruns and 23 intervals of at least 50 ms. The eight
local captures showed the title, save prompt, ship interior, deck,
objectives, pause and wide views. The objective text stayed within
the panel and the pause capture retained 16:9.

#### Direct play and reference comparisons

The 172 project tests passed with both discs. The 92 focused tests
also passed with Metal validation and address and undefined behavior
sanitizers. All nine campaign windows matched the original gameplay
trace over 2,579 updates and verified 8,098,248 particle packets.
All 2,588 screen submissions including the leading frames had a
matching native layout and a scheduled swap. The 54 sampled layouts
also matched the reference presenter. Both compositors produced
identical output for the same input across 89 surfaces and 107,398,080
pixels. A separate 90-frame slot 2 replay produced 89 intermediate
views, and its last resolved frame matched the single-view control.
A deck save requested at update 2317 completed at 2320. After restore
all 101 gameplay updates and four captures matched.

**Strict scene equality still fails on all 54 images.** Neither
renderer changed any sampled scene pixels from the previous pass.
There are still 1,147,126 differing pixels between the two renderers
before window scaling. The largest channel difference remains 98 in
slot 2 at update 6105. Window layout cannot account for that error.

#### Timing with the native layout

The packaged executable ran the same nine checkpoints separately
at 3×, 16:9 and 2× MSAA without comparison readbacks. Each measured
update had an intermediate view and each native frame had a layout,
a VI deadline and a Metal submission. The game clock stayed within
0.02% of real time in each window. There were no audio underruns or
intervals of 50 ms or more. Times are in milliseconds.

| Checkpoint | Paired / measured | Game FPS | CPU p95 | Wall p95 | GPU p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Carrier | 241/241 | 29.97 | 13.90 | 34.81 | 2.46 |
| Deck combat | 351/351 | 29.97 | 18.85 | 34.27 | 0.28 |
| Fall | 241/241 | 29.97 | 14.26 | 34.92 | 4.16 |
| Gold | 241/241 | 29.97 | 13.69 | 35.14 | 1.25 |
| Kwai | 241/241 | 29.97 | 18.15 | 35.00 | 1.04 |
| Midnight | 301/301 | 29.97 | 14.93 | 35.06 | 1.18 |
| Pearl Harbor slot 2 | 481/481 | 29.97 | 29.69 | 34.26 | 6.72 |
| Pistol Pete | 241/241 | 29.97 | 14.16 | 35.01 | 2.56 |
| Singapore | 241/241 | 29.97 | 16.63 | 34.58 | 1.26 |

Slot 2 averaged 28.02 ms on the CPU. One interval used more than
33.37 ms of CPU time. Its longest wall interval was 35.47 ms at
update 6111. The locked display provided no positive presentation
timestamps in any measured window. Scheduling a swap and submitting
an extra view cannot establish on-screen 60, 90 or 120 Hz pacing.

#### Initial diagnostic of framebuffer traffic in the nine windows

A separate local diagnostic counted guest CPU reads and writes at
`EFB_Read` and `EFB_Write`, before the backend can skip access. The
normal backend read trace runs after that filter and access was disabled
in these replays. The diagnostic also logged texture and display copies
in the reference cache. For the direct renderer it recorded the display
address and native scene's cumulative history copies and blends at
publication. These probes were confined to disposable builds. Timings
above exclude them.

The first parallel run ended the slot 2 reference early. Two further
diagnostic runs for Fall and Gold ended before loading the checkpoint.
Repeating those three with less contention yielded complete traces.
For each completed case the input, map, level, field of view, timer,
shots and ammunition matched the uninstrumented reference.

- None of the nine windows requested a guest CPU read or write through
  either embedded framebuffer entry point.
- The reference requested one 640 × 448 display copy to video memory
  on each of the 2,579 measured updates. Each native publication used
  the same address. During those windows the direct process never
  called the reference render-target copy path.
- The only other reference copies were half-size RGB565 textures on
  the deck. Group copies with the **following** display publication.
  A history write can follow the previous display in the same update.
  Counting only writes stamped within the window misses the write at
  2139 for the first display at 2140. All 57 display publications from
  2140 through 2196 had exactly one reference history copy, one native
  history copy and one native blend. No other measured frame had one.

This verifies the observed requests, ordering and addresses. It does
not verify the contents of every intermediate texture or the handling
of guest reads, depth copies or writes absent from these checkpoints.

#### Guarded framebuffer copies on Apple M1

All 174 project tests passed with both discs. All 94 focused tests
passed with Metal validation, AddressSanitizer and UndefinedBehaviorSanitizer.
The pre-GX copy check and CPU read and write monitors now run in the
Enhanced build. The replay logs include the reference copy descriptors
and the native request, address, copy and blend counts. Both capture
and capture-free runs matched the reference destinations on all 2,579
measured updates. Deck combat contributed 57 history copies and 57
blends. No checkpoint issued a CPU framebuffer read or write during the
measured window. Synthetic tests exercised unexpected access, a target
outside MEM1, a shape swap, a different format, a clear request, and
duplicate, missing and misdirected copies.

A separate extension of the deck replay kept the same starting state
and action script and changed only the in-memory end update to 2910.
The 771 updates from 2140 through 2910 matched for gameplay and display
copies. The 209 history copies produced 205 blends. At 2647, 2740, 2758
and 2819 the first copy after a gap seeded a fresh texture. The gap at
2757 lasted just one frame. Neither the registered checkpoint nor its
manifest changed.

A 145-second fresh packaged boot at 3×, 4:3 and 1× sampling with
filtered media saved a profile to a disposable card. There were 1,931
direct submissions. The opening had 97 history copies and 95 blends.
At updates 68 and 362 the game enabled the effect after a gap. The
first copy each time seeded the texture without blending stale pixels.
The 61-second gameplay window averaged 29.97 game FPS at 99.99% clock
speed with no audio underruns or intervals of 50 ms or more. Startup
overlapped other tests and had 41 underruns before this window.

The separate 42-second deck test exercised quick and numbered saves,
restore, aim, zoom, pause, controls, telemetry, HUD, aspect and MSAA.
It logged 13 underruns and 22 intervals of 50 ms or more across startup
and transitions. The inputs were keyboard, mouse and a virtual gamepad.
The reviewed images covered the startup logo, title, ship interior,
deck combat, objectives, pause menu, 16:10 and 21:9. These were
offscreen tests.

All 2,579 gameplay records and 8,098,248 particle packets passed.
The save requested at 2317 completed at 2320. After restore all 101
gameplay updates and four images matched. A separate 90-frame slot 2
run produced 89 intermediate views and an exact final resolve against
its single-view control. With the same inputs, the compositors matched
on all 85 compared surfaces (102,571,200 pixels), including UI.

**All 54 strict scene comparisons still fail.** Before window scaling,
1,147,124 of 173,384,064 pixels differed. Every sampled native image
was unchanged from the preceding build. The reference changed by one
channel level at two pixels in slot 2 at update 6105. Its largest
difference from native remained 98 at (717, 98). In a separate
diagnostic, a small additive particle overlapped that point, and
another overlapped (616, 306). The projected bounds were about
10 × 6 and 10 × 5 pixels respectively on the 1920 × 1344 render
target. The bounds identify candidate draws, without establishing
the cause. The particle shader is unchanged in this pass.

At 3×, 16:9 and 2× MSAA the nine serial offscreen runs exercised
movement, a turn and firing in eight checkpoints. Slot 2 used neutral
input. The runs logged 26 shots. All 2,579 measured updates had
an intermediate view.
There were no 50 ms gaps or audio underruns in these windows. Slot 2
had the highest CPU p95 at 30.29 ms, with a 28.11 ms mean. Four of
480 intervals exceeded 33.37 ms of CPU time. The longest took 43.81 ms
at update 6404. No run had a positive display timestamp. These checks
establish offscreen coverage only. Visible 60–120 Hz pacing remains
unverified for this build.

### Additive particle edges on Apple M1

In a 2× MSAA test, a narrow billboard covered the pixel center and
only one of the two samples. Sampling the center gave a black pixel.
Sampling the covered part of the quad gave the expected half-white
result. The regression also checks mirrored texture coordinates,
1× and 4× sampling. A separate test covers the diagonal inside a quad.
The shader uses the center there to keep a narrow bright streak intact.
The sample offsets fit into the existing 1,024-byte constant block.

For the six slot 2 images, forcing the centroid everywhere raised the
number of pixels with a channel error above 32 from 224 to 2,143.
The new rule uses the centroid only at partially covered outer edges.
The table compares both native builds against the **same** reference
capture. The reference itself can vary by one level between replays.

| Image comparison | Before | With sample positions |
| --- | ---: | ---: |
| Slot 2 pixels with any RGB difference | 393,144 | 389,632 |
| Slot 2 pixels with a channel off by more than 16 | 905 | 600 |
| Slot 2 pixels with a channel off by more than 32 | 224 | 147 |
| Slot 2 pixels with a channel off by more than 63 | 30 | 23 |
| Different pixels across all nine checkpoints | 1,147,126 | 1,143,598 |
| Sum of absolute channel differences across all nine | 2,148,060 | 2,112,555 |

Deck combat and Fall had 15 and one fewer differing pixels respectively.
The counts and total absolute errors for the other six missions stayed
the same. **All 54 strict scene comparisons still fail.** The worst
channel difference remains 98 in slot 2 at update 6105.

All 175 project tests passed with both discs. The focused runs passed
95 tests with the Metal debug layer and address and undefined behavior
sanitizers. The capture runs matched all 2,579 gameplay records and
8,098,248 particle packets. The two compositors agreed on all 85 surfaces
when given identical input. The 90-frame slot 2 test produced 89 extra
views with an exact final resolve. The deck save requested at 2317
completed at 2320. After restore, 101 gameplay records and four captured
frames matched.

The 145-second offscreen boot of the packaged build at 3×, 4:3 and 1×
sampling with filtered media saved a profile on a disposable card.
It made 2,324 direct submissions, 97 history copies and 95 blends.
The 74-second gameplay window averaged 29.96 game FPS at 100% clock
speed with zero audio underruns or intervals of 50 ms or more.
There were 16 underruns and 21 such intervals outside that window.
Startup overlapped other checks.

The 42-second deck test covered saves and restores, pause, controls,
aim, zoom, HUD, telemetry, aspect and MSAA changes. The full test,
including startup and transitions, recorded 17 audio underruns and
22 intervals of at least 50 ms. The two runs used keyboard, mouse
and virtual gamepad input. Reviewed captures showed the title,
profile save, ship interior, deck combat, objectives, pause menu,
16:10 and 21:9 gameplay.

At 3×, 16:9 and 2× MSAA the nine serial offscreen runs generated a
second view for all 2,579 measured updates. Eight runs exercised movement,
turning and firing with 26 shots in total. The slot 2 boat used neutral
input. The capture and timing runs agreed on display addresses and the
57 deck history copies and blends. No measured interval reached 50 ms
and there were no audio underruns in these windows.

Slot 2 averaged 28.04 ms of CPU time and its 95th percentile was
29.93 ms. Two of 480 intervals exceeded 33.37 ms of CPU time. Update
6247 took 41.02 ms on the CPU and 43.34 ms overall. All nine checkpoints
reported zero for every display timestamp while the screen was locked.
This verifies the extra views offscreen. Sustained visible 60 FPS and
higher refresh rates still need a display test.

### Metal buffer reuse on Apple M1

Before the change, a separate instrumented build measured the CPU time
for preparing vertex and index buffers. Slot 2 averaged 1.64 ms per
update for 180.55 buffer pairs. On the deck it averaged 0.45 ms for
33.39 pairs. These include geometry that remains cached across frames.
A second probe counted uploads into the reusable buffers. The probes
add logging and ran alongside other checks, so use the separate serial
runs below for pacing.

| Checkpoint | Mesh uploads | Draws using frame storage | Maximum bytes in one slot |
| --- | ---: | ---: | ---: |
| Deck combat | 11,720 | 10,586 | 629,280 |
| Pearl Harbor slot 2 | 86,846 | 29,511 | 1,827,712 |

All 176 project tests passed with both discs. The 96 focused tests
passed under Metal validation and address and undefined behavior
sanitizers. The regression fills the buffer with 13 full particle
batches, submits a fourteenth in independent storage, then fits a
small draw into the remaining space. It checks the first and last
stripes after changing the CPU source and cycles through all three
slots twice.

The 54 native scene captures matched the previous build pixel for
pixel. **All 54 still differ from the reference** by the amounts in
the [particle comparison](#additive-particle-edges-on-apple-m1).
Gameplay matched on all 2,579 updates, as did 8,098,248 particle
packets. For the same input, all 86 compositor comparisons matched
(103,777,920 pixels). The slot 2 view test produced 89 intermediate
views and an exact final resolve. The deck save completed at 2320
after the request at 2317. All 101 gameplay records and four images
after restore matched.

In the 145-second packaged offscreen boot at 3×, 4:3 and 1× sampling
with filtered media, the game saved a new profile to a disposable
card. The first capture at 30 seconds was dark during startup. The
45-second capture showed the title. The next showed the ship interior.
The game made 1,859 direct submissions, 96 history copies and 94 blends.
The measured 59 seconds of gameplay averaged 30.01 game FPS at 100.14%
clock speed with no audio underruns or intervals of 50 ms or more.
Outside that window, startup overlapped other runs and logged 42
underruns and 25 such intervals.

A separate 42-second test used the deck state, keyboard, mouse and
virtual gamepad. It exercised saves and restores, aim, zoom, HUD,
telemetry, controls, pause, MSAA and aspect changes. The full run,
including transitions, recorded 18 underruns and 22 intervals of
50 ms or more. The five reviewed images showed combat, objectives,
the pause menu, 16:10 and 21:9.

The serial runs used 3× resolution, 16:9 and 2× MSAA. Eight checkpoints
exercised movement, turning and firing, with 26 shots in total. The
boat used neutral input. Gameplay, framebuffer destinations and history
copy counts matched the reference. Both builds produced a second view
for all 2,579 measured updates with no audio underruns or intervals
of 50 ms or more. All nine windows averaged 29.97 game FPS after the
change. Each column below comes from one run per build. Small timing
differences can vary between runs.

| Checkpoint | CPU mean before (ms) | CPU mean after (ms) | CPU p95 before (ms) | CPU p95 after (ms) |
| --- | ---: | ---: | ---: | ---: |
| Carrier | 12.27 | 12.38 | 13.82 | 13.71 |
| Deck combat | 17.17 | 16.59 | 18.95 | 18.26 |
| Fall | 12.67 | 12.57 | 13.61 | 13.78 |
| Gold | 12.56 | 12.65 | 13.86 | 14.00 |
| Kwai | 14.61 | 14.49 | 18.51 | 18.28 |
| Midnight | 12.92 | 12.89 | 14.94 | 15.04 |
| Pearl Harbor slot 2 | 28.04 | 27.65 | 29.93 | 29.46 |
| Pistol Pete | 13.25 | 13.03 | 14.41 | 14.32 |
| Singapore | 15.06 | 14.71 | 16.93 | 16.25 |

Two of the 480 slot 2 intervals still used more than 33.37 ms on the
CPU. The longest took 38.43 ms on the CPU and 41.43 ms overall at
update 6022. All display timestamps were zero while the Mac was
locked. The measurements establish offscreen coverage only.

### Native image selection on Apple M1

After removing the per-frame reference framebuffer, the 177 project
tests and 97 focused checks passed with both discs available. The
focused runs enabled Metal validation, AddressSanitizer and
UndefinedBehaviorSanitizer. Tests cover selecting an earlier frame,
changing its backing, losing its lock, a partial lookup, reuse at the same
texture address, consuming an image, resetting the display and rewinding.

In nine capture runs, the VI and the Metal compositor selected the same
publication on all 2,588 updates including the nine leading frames.
Every publication used an existing array and zero reference render
targets or framebuffers. The native and reference compositors agreed
on 81 full surfaces (97,744,320 pixels), including UI. All 2,579 gameplay
records and 8,098,248 particle packets matched. The slot 2 view test
produced 89 intermediate views over 90 updates with an identical final
resolve to the single-view control.

None of the 54 native scene images changed from the preceding build.
**All 54 still differ from the original renderer.** The reference
changed by one level at two pixels in slot 2 at 6105. In total,
1,143,596 of 173,384,064 pixels differed between native and reference.
The peak absolute channel difference remained 98.

The deck save requested at update 2317 completed at 2320. The restore
matched 101 gameplay records and four images. In separate offscreen
processes, the previous build also opened the new direct save and the
new build opened the previous direct save. Both directions matched
101 updates and four images against restores in the originating build.
The disposable saves stayed byte-identical after loading.

Two additional runs kept direct rendering on and set Smooth Motion
to Off. The original presenter read the same images without invoking
the native screen compositor. All 12 deck and slot 2 captures matched
the previous build’s direct output, as did gameplay and copy addresses.

A fresh 145-second offscreen boot of the packaged app used 3×, 4:3,
1× sampling and filtered media. It saved a profile to a disposable
card and reached the ship interior. There were 2,294 direct submissions,
97 history copies and 95 blends. The 73-second gameplay window averaged
29.96 game FPS, 29.98 updates per second and 100.00% speed, with no
audio underruns or intervals of 50 ms or more. Outside that window,
startup overlapped other tests and logged 25 underruns and 23 such
intervals.

A separate 42-second deck run exercised quick and numbered saves and
restores, pause, controls, zoom, aim, HUD, telemetry and changes to
aspect ratio and MSAA. It logged 16 audio underruns and 22 intervals
of 50 ms or more including startup and transitions. The two runs used
keyboard, mouse and virtual gamepad input. The eight reviewed captures
showed the title, profile prompt, ship interior, deck, objectives,
pause, 16:10 and 21:9. All eight final surfaces matched the reference
compositor on the same input.

In separate capture-free runs at 3×, 16:9 and 2× MSAA, eight checkpoints
used movement, turning and firing (26 shots in total). The boat used
neutral input. Each run measured 8 to 16 seconds. All 2,579 measured
updates had an intermediate view. Gameplay, 57 history copies and
57 blends matched the capture runs. There were no late updates, audio
underruns or intervals of 50 ms or more in the measured windows.
All nine averaged 29.97 game FPS.

| Checkpoint | Updates with an extra view | CPU p95 (ms) | GPU p95 (ms) | Wall p95 (ms) |
| --- | ---: | ---: | ---: | ---: |
| Carrier | 241/241 | 13.50 | 1.90 | 34.61 |
| Deck combat | 351/351 | 18.32 | 0.35 | 34.50 |
| Fall | 241/241 | 13.68 | 5.70 | 34.55 |
| Gold | 241/241 | 13.76 | 1.95 | 35.22 |
| Kwai | 241/241 | 18.28 | 1.31 | 34.94 |
| Midnight | 301/301 | 15.26 | 1.29 | 34.67 |
| Pearl Harbor slot 2 | 481/481 | 29.46 | 7.45 | 34.73 |
| Pistol Pete | 241/241 | 14.30 | 2.35 | 35.23 |
| Singapore | 241/241 | 16.45 | 1.60 | 34.70 |

Slot 2 used 27.72 ms of CPU time on average. One of its 480 intervals
exceeded 33.37 ms on the CPU (34.24 ms at update 6216). The longest
wall interval was 35.69 ms at update 6169. CPU p95 was unchanged to
two decimal places from the preceding run. The Mac was locked and
all presentation timestamps were zero. Generating a second image per
update establishes offscreen coverage only. Delivery at 60, 90 and
120 Hz still needs an unlocked display capable of each rate.

### Sprite sampling on Apple M1

In all six captures each of Fall, Gold, Kwai, Midnight and Pistol Pete,
two pixels on the grenade icon differed at (1342–1343, 1244) in the
2389 × 1344 image. At update 220 of Pistol Pete, a local probe identified
a single textured four-vertex strip at that position. Its 64 × 64
paletted texture covered 108 × 144 pixels before scaling. At (1343, 1244)
the native image had RGB (42, 41, 39). The reference had (50, 48, 48).

A trial that used the pixel center for all orthographic textures
corrected that pixel but increased the summed absolute RGB difference
for this frame from 4,730 to 13,118. The errors included ammo digits.
Limiting the change to eligible sprites reduced it to 4,580.

The [regression test](../tests/eagl.mm) uses a synthetic stripe across
a diagonal. It reproduced a dark seam before the fix. It checks both
strip orders at 1×, 2× and 4×, partial coverage at the outer edge
and a distorted texture mapping at 2×. All 178 project tests passed
with both discs. The 98 focused tests passed with Metal validation
and address and undefined behavior sanitizers.

At 3×, 16:9 and 2× MSAA, the two grenade pixels matched in all 30
affected images. The table uses the same reference run for both native
builds. The preceding reference replay had two one-level differences
at update 6105 in slot 2.

| Across 54 captures | Before | With sprite sampling |
| --- | ---: | ---: |
| Pixels with any RGB difference | 1,143,598 | 1,139,775 |
| Pixels with a channel difference above one | 58,801 | 58,192 |
| Sum of absolute channel differences | 2,112,555 | 2,102,645 |

Eight checkpoints improved in aggregate. Of 173,384,064 pixels, the
largest channel error at each pixel decreased in 3,829 cases and
increased by one level in four. Two were in deck combat at 2275 and
one each in Fall at 340 and 342. The slot 2 output was unchanged. Its
peak difference was 98 at (717, 98) at update 6105. **All 54 scene
captures still fail exact RGB comparison.**

The capture runs matched all 2,579 gameplay records and 8,098,248
particle packets. All 2,588 native publications were selected and
recycled. With identical scene inputs the compositors matched on
75 surfaces including UI (90,504,000 pixels). The slot 2 view probe
produced 89 intermediate views for 90 updates with an identical
final resolve to the control. The deck save requested at 2317 was
written at 2320. After restore, 101 gameplay records and four images
matched the reference.

The packaged app initially ran alongside other capture processes.
Its boot test logged seven audio underruns and 15 intervals of
50 ms or more in gameplay, including one of at least 100 ms. The
deck test logged a 1,771 ms gap at update 2455 when switching from
21:9 and 2× MSAA to 16:9 and 4× MSAA. Both failed their pacing
checks. The following runs used the same binary in isolation.

- The 145-second offscreen boot used 3×, 4:3, 1× sampling and filtered
  media. It saved a profile to a disposable card and reached the ship
  interior. Enhanced submitted 2,324 direct frames, copied 97 history
  images and blended 95. The 74-second gameplay window averaged
  29.96 game FPS and 29.98 updates per second at 100.00% clock speed.
  It had zero audio underruns and no intervals of 50 ms or more.
  Outside the window there were 16 underruns and 20 such intervals.
- The 42-second deck run passed quick and numbered save and restore,
  pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA checks.
  The transition at 2455 still took 257 ms. Across the whole run,
  including startup and settings changes, there were 19 underruns
  and 22 intervals of 50 ms or more.

The two isolated runs used keyboard, mouse and virtual gamepad input.
The eight reviewed captures showed the title, profile save, ship
interior, deck, objectives, pause, 16:10 and 21:9. The native and
reference compositors matched on all eight checked surfaces.

The nine capture-free replays then ran one at a time at 3×, 16:9
and 2× MSAA. Eight used movement, turning and firing (26 shots total).
Slot 2 used neutral input. In the 8–16 second windows, the game
averaged 29.97–29.98 FPS. All 2,579 measured updates matched the
reference gameplay trace and had a second rendered view. The 57 history
copies and 57 blends matched. No window had an audio underrun, a late
game update or an interval of at least 50 ms.

Slot 2 averaged 27.62 ms on the CPU with 29.38 ms at p95. Two of
480 intervals exceeded 33.37 ms on the CPU. The longest was 40.12 ms
on the CPU and 43.10 ms overall at update 6309. The Mac was locked.
All display timestamps were zero, so these results cannot establish
sustained on-screen frame rates.

## Reusing Metal pipelines

Direct keeps one Metal library and a bounded table of immutable pipeline
states for the current device. A size change can reuse them. A sample
count, blend operation, shader, history copy format or paired-pass change
uses its own entry. The table contains no meshes, textures or frames.
The app releases the cache on exit. The first use of a configuration can
still compile a shader. If the device changes, the next library request
discards the old entries. This cache is independent of Reference.

The transfer fixture in `tests/eagl.mm` counts pipeline builds and hits
when recreating a private target at different dimensions. Changing size
alone must generate hits with zero new builds. The fixture also exercises
true color, 1× and 2× surfaces. The settings tests cover the Retina scale
calculation, cap and all five stored filter options. During a disposable
Direct replay, pass `RISING_SUN_FILTER_TEST=3` through
`scripts.performance.launch` to request 8× filtering and log sampler
creation. The value is a power-of-two exponent from 1 to 4, or zero for
the original settings. Avoid comparing a diagnostic run with timings
collected without logging.

During an Apple silicon offscreen feature replay at 8× filtering, the first
Direct target compiled 37 pipelines. Five further preparations reached
185 cache hits with the build count still at 37. New sample counts may
still need a different set. Both the deck and the Pistol Pete replay
matched all 151 baseline gameplay updates with filtering selected. The
deck created 8× mipmapped samplers. Pistol Pete only created non-mipmapped
samplers in that window and kept their original filtering.

A separate 16× deck run created both mip filter variants at 16× and
matched the same 151 updates. The 8× feature replay also passed all seven
reference surface comparisons, including pause and the MSAA change.
