// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Eagl.hpp"

namespace enhanced::eagl {
// GR8E69 CParticleSystem::Render. Both emitter paths converge at
// ParticleVertex with the scaled axes on the stack, before any corner
// or FIFO writes. The game still owns simulation and random numbers.
constexpr unsigned ParticleEnd = 0x80060ffc;
constexpr unsigned ParticleReturn = 0x80061094;
constexpr uint32_t ParticleVertices = 0x802fb110;

struct ParticleBatch {
    Mesh mesh;
    Draw draw{};
    uint32_t owner = 0;
    std::array<uint32_t, MaxVertices / 4> seeds;
    struct Corner {
        float position[3], normal[3];
        std::array<uint8_t, 4> tint;
        float uv[2];
    };
    static constexpr unsigned Stride = sizeof(Corner);
    static_assert(Stride == 36 && offsetof(Corner, tint) == 24 && offsetof(Corner, uv) == 28);

    bool start(play::Memory m, uint32_t system) {
        using guest::ParticleSystem;
        using guest::ParticleDefinition;
        // Require the definition pointer even when the optional birth time is out of range.
        constexpr unsigned required = offsetof(ParticleSystem, definition) + sizeof(ParticleSystem::definition);
        if (!m.contains(system, required))
            return false;
        const auto def = m.word(system + offsetof(ParticleSystem, definition));
        draw = {};
        draw.method = ParticleVertex;
        draw.count = 1;
        draw.layers[0].uv = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        if (!m.contains(def, sizeof(ParticleDefinition)) || !perspective(m, draw.projection) ||
            !transpose(m, 0x803ff274, draw.model) || !renderState(m, m.word(0x802c1c04), draw, false, true) ||
            !readImage(m, m.word(def + offsetof(ParticleDefinition, texture)), draw.layers[0]))
            return false;
        if (!mesh.storage || !mesh.strips) {
            mesh.src.format = {4, false};
            mesh.storage.reset(new(std::nothrow) uint8_t[MaxVertices * Stride]);
            mesh.strips.reset(new(std::nothrow) Strip[MaxVertices / 4]);
            if (!mesh.storage || !mesh.strips)
                return false;
        }
        owner = system;
        draw.motionOwner = system;
        if (m.contains(system, sizeof(ParticleSystem)))
            draw.birth = m.word(system + offsetof(ParticleSystem, startTicks));
        return true;
    }

    bool append(play::Memory m, uint32_t sp) {
        if (!owner || mesh.vertices + 4 > MaxVertices || !m.ram || !m.contains(sp, 796))
            return false;
        std::array<uint8_t, 4> tint;
        for (unsigned i = 0; i < 4; ++i) {
            const float value = m.number(sp + 720 + i * 4);
            // fctiwz truncates toward zero. The following byte store
            // keeps only the low bits, even outside the usual 0..255.
            if (!(value >= -0x1p31f && value < 0x1p31f))
                return false;
            tint[i] = uint8_t(int32_t(value));
        }

        // Expand directly in Metal strip order (1,2,0,3), keeping the
        // guest diagonal (0,2). Preserve both single-precision roundings.
        Corner strip[4]{};
        for (unsigned axis = 0; axis < 3; ++axis) {
            const float center = m.number(sp + 752 + axis * 4);
            const float a = m.number(sp + 768 + axis * 4);
            const float b = m.number(sp + 784 + axis * 4);
            const float plus = center + a, minus = center - a;
            strip[0].position[axis] = plus + b;
            strip[1].position[axis] = plus - b;
            strip[2].position[axis] = minus + b;
            strip[3].position[axis] = minus - b;
        }
        constexpr unsigned order[]{1, 2, 0, 3};
        for (unsigned i = 0; i < 4; ++i) {
            // Only the pre-existing UVs of m_PVerts are inputs.
            const auto p = ParticleVertices + order[i] * sizeof(guest::ParticleVertex);
            auto &corner = strip[i];
            corner.tint = tint;
            corner.uv[0] = m.number(p + offsetof(guest::ParticleVertex, uv.u));
            corner.uv[1] = m.number(p + offsetof(guest::ParticleVertex, uv.v));
            if (!std::isfinite(corner.position[0]) || !std::isfinite(corner.position[1]) ||
                !std::isfinite(corner.position[2]) || !std::isfinite(corner.uv[0]) ||
                !std::isfinite(corner.uv[1]))
                return false;
        }
        std::memcpy(mesh.storage.get() + mesh.vertices * Stride, strip, sizeof(strip));
        mesh.vertices += 4;
        // Render rebuilds each particle from a repeatable random stream.
        // The seed follows a sprite even as older particles expire.
        seeds[mesh.runs] = m.word(0x802c1c00);
        mesh.strips[mesh.runs++].count = 4;
        return true;
    }

    void flush(Scene &scene, Bytes ram) {
        if (mesh.runs) {
            mesh.seeds = {seeds.data(), mesh.runs};
            encode(scene, mesh, draw, ram);
            mesh.seeds = {};
        }
        // Each batch needs its own immutable range, even when the emitter
        // is the same and the previous GPU work is still in flight.
        mesh.gpu.reset();
        mesh.runs = mesh.vertices = owner = 0;
    }
};

// Capture tests only. At the loop branch all 36 writes have retired.
// Independently check both the guest's final registers and vertices
// and the actual Metal strip built before the first of those writes.
inline bool packetMatches(const Mesh &mesh, const uint8_t *vertices, std::array<uint8_t, 4> tint,
                          const uint8_t *ram, unsigned base, unsigned last, unsigned write,
                          const uint8_t *gather, uintptr_t spill) {
    if (!mesh.storage || mesh.vertices < 4 || mesh.vertices > MaxVertices)
        return false;
    uint8_t data[96];
    if (spill >= 32 || !skin::tail(ram, base, last, write, gather, unsigned(spill), data, sizeof(data)))
        return false;
    constexpr unsigned index[]{2, 0, 1, 3}; // GX vertex number to Metal strip corner
    for (unsigned i = 0; i < 4; ++i) {
        using guest::ParticleVertex;
        const auto *v = vertices + sizeof(ParticleVertex) * i, *p = data + 24 * i;
        if (std::memcmp(p, v + offsetof(ParticleVertex, position), sizeof(ParticleVertex::position)) ||
            std::memcmp(p + 12, tint.data(), 4) ||
            std::memcmp(p + 16, v + offsetof(ParticleVertex, uv), sizeof(ParticleVertex::uv)))
            return false;
        const auto *corner = mesh.data() + (mesh.vertices - 4 + index[i]) * ParticleBatch::Stride;
        if (std::memcmp(p + 12, corner + 24, 4))
            return false;
        for (unsigned offset : {0u, 4u, 8u, 16u, 20u}) {
            uint32_t bits;
            std::memcpy(&bits, corner + (offset < 12 ? offset : offset + 12), 4);
            bits = __builtin_bswap32(bits);
            if (std::memcmp(p + offset, &bits, 4))
                return false;
        }
    }
    return true;
}

template<class System> void checkPacket(System *system) {
    auto &c = localCache();
    if (!c || c->phase != Cache::Phase::Drawing || !c->stream.direct)
        return;
    const auto &cpu = system->GetPPCState();
    auto &fifo = system->GetProcessorInterface();
    auto &memory = system->GetMemory();
    const auto &r = cpu.gpr;
    if (memory.GetRamSizeReal() < 0x1800000 || r[24] != ParticleVertices ||
        !c->particles || c->particles->owner != r[31] ||
        !packetMatches(c->particles->mesh, memory.GetRAM() + (ParticleVertices - Base),
                       {uint8_t(r[8]), uint8_t(r[10]), uint8_t(r[11]), uint8_t(r[9])},
                       memory.GetRAM(), fifo.m_fifo_cpu_base, fifo.m_fifo_cpu_end,
                       fifo.m_fifo_cpu_write_pointer, cpu.gather_pipe_base_ptr,
                       uintptr_t(cpu.gather_pipe_ptr) - uintptr_t(cpu.gather_pipe_base_ptr)))
        ++c->stream.writing.errors;
    ++c->stream.writing.count;
}

template<class System, unsigned ExternalInterrupt> void particles(System *system, unsigned pc) {
    auto &cache = localCache();
    if (!cache || cache->phase != Cache::Phase::Drawing)
        return;
    auto &cpu = system->GetPPCState();
    auto &memory = system->GetMemory();
    // A pending external interrupt does not invalidate the inputs.
    // Leave its delivery to the guest. Reject faults and mixed flags.
    if (memory.GetRamSizeReal() < 0x1800000 || cpu.m_enable_dcache ||
        (cpu.Exceptions && cpu.Exceptions != ExternalInterrupt) ||
        !play::session || (cache->live.stage == Cache::Live::Off &&
                           cache->epoch != play::session->motionEpoch))
        return;
    const Bytes ram{memory.GetRAM(), 0x1800000};
    auto &batch = cache->particles;
    if (pc == ParticleReturn) {
        if (batch)
            batch->flush(*cache->scene, ram);
        return;
    }
    auto &r = cpu.gpr;
    if (r[24] != ParticleVertices) {
        ++cache->particleMisses;
        return;
    }
    if (!batch)
        batch = std::make_shared<ParticleBatch>();
    if (batch->owner != r[31] || batch->mesh.vertices == MaxVertices)
        batch->flush(*cache->scene, ram);
    const play::Memory m{memory.GetRAM()};
    if ((!batch->owner && !batch->start(m, r[31])) ||
        !batch->append(m, r[1]))
        ++cache->particleMisses;
}
} // namespace enhanced::eagl
