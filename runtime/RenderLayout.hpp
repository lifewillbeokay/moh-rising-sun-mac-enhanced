// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// GR8E69 revision 0. These records describe offsets and validated extents
// only. Keep big-endian reads and range checks in the consumers.
// See docs/RenderLayout.md for the source and scope of each slice.
namespace enhanced::layout::render {
using Word = std::uint32_t; // Includes target bools, which occupy a word.
static_assert(sizeof(float) == 4);

struct Point3 {
    float x, y, z;
};
struct TexCoord {
    float u, v;
};
struct PackedNormal {
    std::int16_t xyz[3];
};
struct Matrix4 {
    float cells[16];
};
static_assert(std::is_standard_layout_v<Point3> && sizeof(Point3) == 12);
static_assert(offsetof(Point3, x) == 0 && offsetof(Point3, y) == 4 && offsetof(Point3, z) == 8);
static_assert(std::is_standard_layout_v<TexCoord> && sizeof(TexCoord) == 8);
static_assert(offsetof(TexCoord, u) == 0 && offsetof(TexCoord, v) == 4);
static_assert(std::is_standard_layout_v<PackedNormal> && sizeof(PackedNormal) == 6);
static_assert(offsetof(PackedNormal, xyz) == 0);
static_assert(std::is_standard_layout_v<Matrix4> && sizeof(Matrix4) == 64);
static_assert(offsetof(Matrix4, cells) == 0);
constexpr unsigned matrixCell(unsigned index) {
    return offsetof(Matrix4, cells) + index * sizeof(float);
}

// Both render paths take a transpose of the same row-vector matrix.
constexpr Word GlobalView = 0x803ff1f4;
constexpr unsigned viewCell(unsigned row, unsigned column) {
    return matrixCell(4 * column + row);
}
static_assert(viewCell(0, 3) == 48 && viewCell(2, 3) == 56);

// GR8E69 Model::Draw saves 128 bytes. MeshCharacter::Draw saves
// the calling DrawMesh's r31 (the animated node) in its 16-byte frame.
// Each saved return address lives in the caller's linkage area.
struct ModelDrawFrame {
    Word parent, materialLink;
    std::byte rest[120];
};
struct CharacterDrawFrame {
    Word parent, modelLink, savedR30, node;
};
struct DrawMeshLinkage {
    Word parent, characterLink;
};
static_assert(sizeof(ModelDrawFrame) == 128 && offsetof(ModelDrawFrame, materialLink) == 4);
static_assert(sizeof(CharacterDrawFrame) == 16 && offsetof(CharacterDrawFrame, node) == 12);
static_assert(offsetof(CharacterDrawFrame, modelLink) == 4 && offsetof(DrawMeshLinkage, characterLink) == 4);

// CDrawContext::ExecCommands uses the start of the queue entry as the
// transform and passes the four parameters at +76 to CStaticMesh::DrawMesh.
struct StaticMeshFrame {
    Word parent, modelLink;
    std::byte rest[40];
};
struct StaticMeshCommand {
    Matrix4 transform;
    Word sortKey, secondKey, data;
    Word mesh, mode, node, part, execute;
};
struct AttachSlot {
    Word object;
    std::byte rest[0x54];
    Word active, keepObject;
    std::byte tail[0x10];
};
struct SoldierAttachments {
    std::byte beforeSlots[0xba0];
    AttachSlot slots[8];
};
struct AttachedObject {
    std::byte beforeMesh[0x4c];
    Word mesh;
};
static_assert(sizeof(StaticMeshFrame) == 48 && offsetof(StaticMeshFrame, modelLink) == 4);
static_assert(sizeof(StaticMeshCommand) == 96 && offsetof(StaticMeshCommand, mesh) == 76);
static_assert(offsetof(StaticMeshCommand, mode) == 80 && offsetof(StaticMeshCommand, node) == 84);
static_assert(offsetof(StaticMeshCommand, part) == 88 && offsetof(StaticMeshCommand, execute) == 92);
static_assert(sizeof(AttachSlot) == 0x70 && offsetof(AttachSlot, active) == 0x58 &&
              offsetof(AttachSlot, keepObject) == 0x5c);
static_assert(sizeof(SoldierAttachments) == 0xf20 && offsetof(SoldierAttachments, slots) == 0xba0);
static_assert(sizeof(AttachedObject) == 0x50 && offsetof(AttachedObject, mesh) == 0x4c);

struct Parameter {
    Word count;
    std::uint32_t value;
};
static_assert(std::is_standard_layout_v<Parameter> && sizeof(Parameter) == 8);
static_assert(offsetof(Parameter, count) == 0 && offsetof(Parameter, value) == 4);

constexpr unsigned parameterCountOffset(unsigned slot) {
    return slot * sizeof(Parameter) + offsetof(Parameter, count);
}
constexpr unsigned parameterValueOffset(unsigned slot) {
    return slot * sizeof(Parameter) + offsetof(Parameter, value);
}

// ProcessPCode result. Only the index widths used by Enhanced are named.
struct PCode {
    std::uint32_t parameters;
    std::byte gap04[8];
    Word block;
    std::uint32_t streams;
    std::byte gap14[4];
    Word streamCount;
    std::byte gap1c[12];
    std::uint32_t displayList;
    Word displayBytes;
    std::byte gap30[72];
    Word narrowPosition, narrowNormal;
    std::byte gap80[8];
    Word narrowColor;
    std::byte gap8c[4];
    Word narrowUV[3];
    std::byte gap9c[32];
    Word drawArrays;
};
static_assert(std::is_standard_layout_v<PCode> && sizeof(PCode) == 192);
static_assert(offsetof(PCode, parameters) == 0 && offsetof(PCode, block) == 12);
static_assert(offsetof(PCode, streams) == 16 && offsetof(PCode, streamCount) == 24);
static_assert(offsetof(PCode, displayList) == 40 && offsetof(PCode, displayBytes) == 44);
static_assert(offsetof(PCode, narrowPosition) == 120 && offsetof(PCode, narrowNormal) == 124);
static_assert(offsetof(PCode, narrowColor) == 136 && offsetof(PCode, narrowUV) == 144);
static_assert(offsetof(PCode, drawArrays) == 188);

struct PrimitiveState {
    Word primitive, depth, blend, alphaRef, alphaFunc, transparency, customMode;
    std::byte gap1c[12];
    Word direction, depthWrites, testAlpha, cull;
    std::byte gap38[4];
};
static_assert(std::is_standard_layout_v<PrimitiveState> && sizeof(PrimitiveState) == 60);
static_assert(offsetof(PrimitiveState, primitive) == 0 && offsetof(PrimitiveState, depth) == 4);
static_assert(offsetof(PrimitiveState, blend) == 8 && offsetof(PrimitiveState, alphaRef) == 12);
static_assert(offsetof(PrimitiveState, alphaFunc) == 16 && offsetof(PrimitiveState, transparency) == 20);
static_assert(offsetof(PrimitiveState, customMode) == 24 && offsetof(PrimitiveState, direction) == 40);
static_assert(offsetof(PrimitiveState, depthWrites) == 44 && offsetof(PrimitiveState, testAlpha) == 48);
static_assert(offsetof(PrimitiveState, cull) == 52);

struct MaterialFlags {
    float fog;
    std::byte gap04[4];
    float layerMode;
};
static_assert(std::is_standard_layout_v<MaterialFlags> && sizeof(MaterialFlags) == 12);
static_assert(offsetof(MaterialFlags, fog) == 0 && offsetof(MaterialFlags, layerMode) == 8);

// DrawTextured embeds a GeoPrim and its seven parameter slots.
struct TexturedDraw {
    std::byte gap00[24];
    std::uint32_t primitive;
    std::byte gap1c[52];
    std::byte primitiveHeader[8];
    Parameter parameters[7];
    PrimitiveState state;
    std::byte tail[16];
};
static_assert(std::is_standard_layout_v<TexturedDraw> && sizeof(TexturedDraw) == 220);
static_assert(offsetof(TexturedDraw, primitive) == 24 && offsetof(TexturedDraw, primitiveHeader) == 80);
static_assert(offsetof(TexturedDraw, parameters) == 88 && offsetof(TexturedDraw, state) == 144);

// Viewport includes its private data at +12. The existing guard ends
// before the final owner pointer. Projection indices are row-major.
struct Viewport {
    std::byte gap00[12];
    std::uint32_t context;
    Word projectionType;
    std::byte gap14[324];
    Matrix4 projection;
    Word active, fullScreen;
    std::byte tail[8];
};
static_assert(std::is_standard_layout_v<Viewport> && sizeof(Viewport) == 424);
static_assert(offsetof(Viewport, context) == 12 && offsetof(Viewport, projectionType) == 16);
static_assert(offsetof(Viewport, projection) == 344 && offsetof(Viewport, active) == 408);
static_assert(offsetof(Viewport, fullScreen) == 412);
constexpr unsigned projectionCell(unsigned index) {
    return offsetof(Viewport, projection) + matrixCell(index);
}
static_assert(projectionCell(14) == 400 && projectionCell(15) == 404);

struct ContextBase {
    std::uint32_t extension;
    std::byte gap04[4];
    std::uint32_t privateData;
};
struct ContextPrivateBase {
    std::byte gap00[8];
    std::uint32_t currentViewport;
};
static_assert(std::is_standard_layout_v<ContextBase> && sizeof(ContextBase) == 12);
static_assert(offsetof(ContextBase, extension) == 0 && offsetof(ContextBase, privateData) == 8);
static_assert(std::is_standard_layout_v<ContextPrivateBase> && sizeof(ContextPrivateBase) == 12);
static_assert(offsetof(ContextPrivateBase, currentViewport) == 8);

struct FogSettings {
    Word enabled;
    float start, end;
    Word mode, rgba;
    std::byte gap14[4];
};
static_assert(std::is_standard_layout_v<FogSettings> && sizeof(FogSettings) == 24);
static_assert(offsetof(FogSettings, enabled) == 0 && offsetof(FogSettings, start) == 4);
static_assert(offsetof(FogSettings, end) == 8 && offsetof(FogSettings, mode) == 12);
static_assert(offsetof(FogSettings, rgba) == 16);

// The frame hooks receive the concrete RenderContext, with private data
// embedded at +56. The viewport path above follows pointers instead.
struct FrameContext {
    std::byte gap00[56 + 28];
    float width, height;
    std::byte gap5c[92];
    std::uint32_t framebuffer;
    std::byte gapbc[16];
    std::uint32_t blurTexture;
    float blurAmount;
    Word blurReady, halfSize;
};
static_assert(std::is_standard_layout_v<FrameContext> && sizeof(FrameContext) == 220);
static_assert(offsetof(FrameContext, width) == 84 && offsetof(FrameContext, height) == 88);
static_assert(offsetof(FrameContext, framebuffer) == 184 && offsetof(FrameContext, blurTexture) == 204);
static_assert(offsetof(FrameContext, blurAmount) == 208 && offsetof(FrameContext, blurReady) == 212);
static_assert(offsetof(FrameContext, halfSize) == 216);

struct ShapeHeader {
    Word typeAndLink, dimensions;
    std::byte gap08[4];
    Word flags;
};
static_assert(std::is_standard_layout_v<ShapeHeader> && sizeof(ShapeHeader) == 16);
static_assert(offsetof(ShapeHeader, typeAndLink) == 0 && offsetof(ShapeHeader, dimensions) == 4);
static_assert(offsetof(ShapeHeader, flags) == 12);

// Stored GX image and palette words remain packed. Their bitfields are
// decoded at the point of use, independently of the TAR layout.
struct Tar {
    std::byte gap00[4];
    std::uint32_t shape;
    Word levels, format, filter, mip;
    float bias;
    Word wrapU, wrapV;
    std::byte gap24[8];
    Word image0, image3;
    std::byte gap34[16];
    Word tlut, loadTlut, paletteCountAndPadding;
    std::byte gap50[4];
    Word usesPalette;
};
static_assert(std::is_standard_layout_v<Tar> && sizeof(Tar) == 88);
static_assert(offsetof(Tar, shape) == 4 && offsetof(Tar, levels) == 8 && offsetof(Tar, format) == 12);
static_assert(offsetof(Tar, filter) == 16 && offsetof(Tar, mip) == 20 && offsetof(Tar, bias) == 24);
static_assert(offsetof(Tar, wrapU) == 28 && offsetof(Tar, wrapV) == 32);
static_assert(offsetof(Tar, image0) == 44 && offsetof(Tar, image3) == 48);
static_assert(offsetof(Tar, tlut) == 68 && offsetof(Tar, loadTlut) == 72);
static_assert(offsetof(Tar, paletteCountAndPadding) == 76 && offsetof(Tar, usesPalette) == 84);

struct PointLight {
    float rgb[3], radius, position[3];
    std::byte gap1c[4];
};
static_assert(std::is_standard_layout_v<PointLight> && sizeof(PointLight) == 32);
static_assert(offsetof(PointLight, rgb) == 0 && offsetof(PointLight, radius) == 12);
static_assert(offsetof(PointLight, position) == 16);

struct LightVector {
    float components[3];
    std::byte gap0c[4];
};
struct DirectionalLights {
    LightVector directions[3], colors[3];
    float ambient[3];
};
static_assert(std::is_standard_layout_v<LightVector> && sizeof(LightVector) == 16);
static_assert(offsetof(LightVector, components) == 0);
static_assert(std::is_standard_layout_v<DirectionalLights> && sizeof(DirectionalLights) == 108);
static_assert(offsetof(DirectionalLights, directions) == 0 && offsetof(DirectionalLights, colors) == 48);
static_assert(offsetof(DirectionalLights, ambient) == 96);

struct SkinWeights {
    Word packed[3]; // Each float's low byte also selects a palette matrix.
    std::byte gap0c[4];
};
static_assert(std::is_standard_layout_v<SkinWeights> && sizeof(SkinWeights) == 16);
static_assert(offsetof(SkinWeights, packed) == 0);

struct ParticleSystem {
    std::byte gap00[320];
    std::uint32_t definition;
    std::byte gap144[8];
    float startTicks;
};
struct ParticleDefinition {
    std::byte gap00[16];
    std::uint32_t texture;
};
struct ParticleVertex {
    Point3 position;
    std::byte gap0c[4];
    TexCoord uv;
    std::byte gap18[8];
};
static_assert(std::is_standard_layout_v<ParticleSystem> && sizeof(ParticleSystem) == 336);
static_assert(offsetof(ParticleSystem, definition) == 320 && offsetof(ParticleSystem, startTicks) == 332);
static_assert(std::is_standard_layout_v<ParticleDefinition> && sizeof(ParticleDefinition) == 20);
static_assert(offsetof(ParticleDefinition, texture) == 16);
static_assert(std::is_standard_layout_v<ParticleVertex> && sizeof(ParticleVertex) == 32);
static_assert(offsetof(ParticleVertex, position) == 0 && offsetof(ParticleVertex, uv) == 16);

struct Font {
    std::byte gap00[28];
    Word shapeOffset, rgba;
    std::byte gap24[4];
    float depth;
    std::byte gap2c[4];
    float offsetY, offsetX, scaleX, scaleY, invHeight, invWidth;
    Word linearFilter, keepDepth;
    std::byte gap50[44];
    std::uint32_t states;
};
struct FontStates {
    std::byte gap00[72];
    std::uint32_t palette, shape;
};
struct GlyphEntry {
    std::uint32_t glyph;
    float x, y;
};
struct Glyph {
    std::byte gap00[2];
    std::uint8_t width, height;
    std::uint16_t u, v;
    std::byte gap08[1];
    std::int8_t x, y;
    std::byte gap0b[1];
};
static_assert(std::is_standard_layout_v<Font> && sizeof(Font) == 128);
static_assert(offsetof(Font, shapeOffset) == 28 && offsetof(Font, rgba) == 32 && offsetof(Font, depth) == 40);
static_assert(offsetof(Font, offsetY) == 48 && offsetof(Font, offsetX) == 52);
static_assert(offsetof(Font, scaleX) == 56 && offsetof(Font, scaleY) == 60);
static_assert(offsetof(Font, invHeight) == 64 && offsetof(Font, invWidth) == 68);
static_assert(offsetof(Font, linearFilter) == 72 && offsetof(Font, keepDepth) == 76);
static_assert(offsetof(Font, states) == 124);
static_assert(std::is_standard_layout_v<FontStates> && sizeof(FontStates) == 80);
static_assert(offsetof(FontStates, palette) == 72 && offsetof(FontStates, shape) == 76);
static_assert(std::is_standard_layout_v<GlyphEntry> && sizeof(GlyphEntry) == 12);
static_assert(offsetof(GlyphEntry, glyph) == 0 && offsetof(GlyphEntry, x) == 4 && offsetof(GlyphEntry, y) == 8);
static_assert(std::is_standard_layout_v<Glyph> && sizeof(Glyph) == 12);
static_assert(offsetof(Glyph, width) == 2 && offsetof(Glyph, height) == 3);
static_assert(offsetof(Glyph, u) == 4 && offsetof(Glyph, v) == 6);
static_assert(offsetof(Glyph, x) == 9 && offsetof(Glyph, y) == 10);
} // namespace enhanced::layout::render
