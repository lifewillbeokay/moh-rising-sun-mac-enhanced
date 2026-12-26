# GR8E69 render records

[RenderLayout.hpp](../runtime/RenderLayout.hpp) describes the game data read by
the [Enhanced renderer](NativeRendering.md) for US revision 0. The layouts
supply offsets, array strides and bounds. Each record has compile-time checks
for standard layout, size and field positions. Guest addresses and target
Boolean fields occupy four bytes. Unused bytes carry no assumptions about
their meaning.

The readers still check each memory range and use big-endian loads. The
read-only motion and Fresh Look paths use byte copies and swaps. Glyphs can
start on a non-word boundary, so their byte and halfword reads follow a
separate range check. No record is constructed over guest RAM.

## Evidence and limits

All reference links below use [Kyle Kroeger's pinned checkout][revision].
The names describe the fields Enhanced consumes. A size can be the shortest
prefix the existing reader accepts, even when a larger allocation is known.
All offsets in the table are decimal bytes from the start of the named record.

| Data | Reference and boundary | Independent checks |
| --- | --- | --- |
| Draw and array inputs | [Material interpreter][material] and [draw objects][draw]. The 192-byte PCode record ends with the array flag at 188. Each parameter has a count and a value pointer, eight bytes in total. The 220-byte textured draw has parameters at 88 and state at 144. | Mixed index widths, list rejection, sprites and tracer identity |
| Matrices and vertex streams | [Transforms][transforms] and [RenderParticle][geometry]. A matrix contains sixteen single-precision values. The particle geometry method binds positions, packed normals and UVs with strides of 12, 6 and 8. | Actor transforms, immediate particle geometry, view history |
| Viewport selection | [Viewport][viewport], [context base][base] and [private base][private]. The projection starts at 344. Active and full-screen words follow at 408 and 412. The viewport reader keeps its 424-byte guard within the 428-byte allocation. The clear hook first checks through byte 415. | World and weapon switching, perspective and orthographic lenses, Fresh Look |
| Frame and fog state | [Frame context][frame] and [fog extension][fog]. Frame hooks read the embedded private data at 56 through the half-size word at 216. Fog follows the extension pointer and checks 24 bytes. | Framebuffer compatibility, blur history, per-emitter fog |
| Materials and lighting | [Primitive state][state], [material flags][flags], [point lights][point] and [directional lights][directional]. Primitive state spans 60 bytes. The renderer checks the first 12 bytes of the flags, 32 bytes per point light and 108 bytes through the ambient channels of the directional block. | Blend overrides, environment layers, light attenuation, actor and rigid lighting |
| Textures | [TAR][tar], [SHAPE][shape] and [packed texture words][gx]. The texture record spans 88 bytes. SHAPE has a 16-byte header. The TAR reader checks one more word for inline pixels or a relative offset. | Palette, sampler, format and mismatched pixel-address checks |
| Skinning | [Skin material][skin] and [matrix loads][matrices]. Slot 2 supplies the count and pointer for 16-byte weight records. Only the first three words supply weights and palette indices. | Palette capture, blending and replay |
| Emitters | [Particle system][system] and [definition][definition]. The definition pointer ends at 324. The optional tick value ends at 336 and its raw bits identify a birth. UVs begin at 16 in each 32-byte vertex. | Particle inputs, wrapped FIFO comparisons and emitter lifetime |
| HUD glyphs | [Font data][font], [driver][driver], [atlas state][atlas] and [draw setup][fontdraw]. The 128-byte font prefix reaches the state pointer. Each queued entry occupies 12 bytes. The decoder needs only the first 12 glyph bytes, including signed offsets. | Glyph placement, palette, tint and HUD margins |

[Raw boundary tests](../tests/test_render_layout.py) write big-endian bytes at
literal offsets independently of the header. The fixture checks the last valid
stack record, a truncated viewport and state, optional emitter ticks and a
relative SHAPE with a palette. [EAGL tests](../tests/eagl.mm),
[transport tests](../tests/eagl_transport.mm), [object tests](../tests/eagl_objects.hpp)
and [skinning tests](../tests/skinning.mm) cover the consumers listed above.

The signed app passed a muted fresh boot and an offscreen deck checkpoint
run. All seven final surfaces matched the reference pixel for pixel at
16:9, 16:10 and 21:9 with 2× MSAA and at 16:9 with 4× MSAA. The run also
checked pause menu hover and click, saves, aim, zoom and HUD placement.

The [global view matrix](https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/config/GR8E69/eagl_model.json#L188)
at `0x803ff1f4` is separate from the player's camera. Both [native motion](../runtime/EaglMotion.hpp)
and the [Metal fallback](../runtime/SceneMetal.hpp) transpose the first
three columns into the host pose. The raw fixture checks all twelve cell
offsets, including the translation row. The [Fresh Look test](../tests/fresh_look.hpp)
exercises the view with and without a turn.

## Outside the layout

Other global addresses, hook PCs, CPU register numbers and stack locations
remain in the capture code. These include the PCode record at stack offset 8 and
the temporary tint and axes in the particle loop. Material-specific parameter
order remains in each reader. GX packet widths, register masks, texture tile
formats and host Metal vertex and uniform layouts stay with their decoders.
Unobserved fields, other revisions and other draw methods remain unverified.

[revision]: https://github.com/kyleckroeger/moh-rising-sun-decomp/tree/0d49bf5cbf8bfd32357a7289de50552b5c204963
[material]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLMaterial.h#L89-L126
[draw]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLDraw.h
[transforms]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLTransform.h
[geometry]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eagl/Particle.cpp#L90-L116
[viewport]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLViewPort.h
[base]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLRenderContextBase.h
[private]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLRenderContextPrivateBase.h
[frame]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLRenderContext.h
[fog]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLRenderContextExtensionBase.h
[state]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLGeoPrimState.h
[flags]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eagl/Moh3_Cpt_Texture2Lightmap.cpp#L37-L49
[point]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLPointLighting.h
[directional]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLMaterialLighting.h
[tar]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/TARExtension.h
[shape]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAShape.h
[gx]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/dolphin/gx/GXTexture.c#L6-L35
[skin]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eagl/Moh3_Skin_LitTextureObjectFog.cpp#L32-L44
[matrices]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eagl/eagl_skin_matrices.s#L59-L68
[system]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/ParticleSystem.h
[definition]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/ParticleDef.h
[font]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/FontLibrary.h
[driver]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/FontDriver.h
[atlas]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/include/game/EAGLFont.h
[fontdraw]: https://github.com/kyleckroeger/moh-rising-sun-decomp/blob/0d49bf5cbf8bfd32357a7289de50552b5c204963/src/eagl/fonteagl.cpp#L122-L164
