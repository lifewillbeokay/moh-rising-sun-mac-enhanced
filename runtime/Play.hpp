// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Enhanced.hpp"
#include <cstring>

namespace enhanced::play {
inline Session *session = nullptr; // installed only for GR8E69 Enhanced, before core startup
struct Ratio {
    int w, h;
};
constexpr Ratio ratios[] = {{4, 3}, {16, 10}, {16, 9}, {21, 9}};
inline float widthFactor(int index) {
    const auto r = ratios[std::clamp(index, 0, 3)];
    return (3.f * r.w) / (4.f * r.h);
}
inline float halfAngle(float angle, float factor) {
    return factor == 1 ? angle : std::atan(std::tan(angle) * factor);
}

// Big-endian MEM1 fields in the supported US revision. Validate the whole
// record before accessing its fields.
struct Memory {
    unsigned char *ram;
    static bool contains(uint32_t address, unsigned size) {
        return address >= 0x80000000u && address <= 0x81800000u - size && !(address & 3);
    }
    uint32_t word(uint32_t address) const {
        uint32_t v;
        std::memcpy(&v, ram + (address - 0x80000000u), 4);
        return __builtin_bswap32(v);
    }
    float number(uint32_t address) const {
        const auto v = word(address);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    void put(uint32_t address, float value) const {
        uint32_t v;
        std::memcpy(&v, &value, 4);
        putWord(address, v);
    }
    void putWord(uint32_t address, uint32_t v) const {
        v = __builtin_bswap32(v);
        std::memcpy(ram + (address - 0x80000000u), &v, 4);
    }
    struct Progress {
        unsigned mission, level, shots, timer;
    };
    Progress progress() const {
        const auto profile = word(0x802f80c8); // g_GameSettings.profile
        if (!contains(profile, 0x31764))
            return {};
        // Live SSaveData.stats at +0xe0. The separate levelStats snapshot
        // is the previous baseline used when calculating cumulative results.
        const auto save = word(profile + 0x31664);
        return {save >> 24, (save >> 16) & 255, word(profile + 0x31744) >> 16,
                word(profile + 0x31760)};
    }
    uint32_t player() const {
        auto p = word(0x803e6d98); // g_scene.GetPlayer(0)
        return word(0x802c1b3c) == 1 && contains(p, 0x1e00) ? p : 0;
    }
    bool onFoot(uint32_t p) const {
        if (!p || word(p + 0x1c28) || number(p + 0xdc0) > 0)
            return false;
        auto flags = word(p + 0xd4c);
        return (flags & 0xa0000000u) == 0x80000000u && !(word(p + 0xd44) & 0x8200) &&
               !(word(p + 0x1d24) && number(p + 0x1d20) > 0);
    }
    // GR8E69 g_keymap has 16-bit action IDs and pad codes, updated
    // in place by CGameSettings::ButtonArrayToKeymap. Key IDs 6–22
    // occupy entries 1–17. Unknown layouts must not synthesize buttons.
    PlayerButtons playerButtons() const {
        auto binding = [&](unsigned id, bool analog = false) -> int {
            const unsigned pair = word(0x802c2f2c + (id - 5) * 4);
            if ((pair >> 16) != id)
                return Unbound;
            const unsigned code = pair & 0xffff;
            if (analog) {
                constexpr int events[]{LeftTrigger, RightTrigger, -1, -1, -1, -1,
                                       Z, A, B, X, Y, -1, -1, Left, Right};
                return code < std::size(events) ? events[code] : Unbound;
            }
            constexpr unsigned masks[Buttons]{0x100, 0x200, 0x400, 0x800, 16, 0, 64, 32, 8, 4, 1, 2};
            for (int i = 0; i < Buttons; ++i)
                if (code && code == masks[i])
                    return i;
            return Unbound;
        };
        return {binding(12), binding(14), binding(18), binding(11), binding(10),
                binding(15, true), binding(13, true), binding(22), binding(19)};
    }
    int ammo(uint32_t p) const {
        auto object = word(p + 0xe70);
        if (!contains(object, 0x2f0))
            return -1;
        auto weapon = word(object + 0x2ec);
        return contains(weapon, 0x310) ? int(word(weapon + 0x30c) & 0xffff) : -1;
    }
};

struct PlayState {
    uint32_t logical, shell, state;
    bool mission, paused;
};

inline PlayState readState(Memory mem) {
    if (!mem.ram)
        return {};
    const auto state = mem.word(0x802c5208);
    const auto logical = mem.word(0x802c526c);
    const auto shell = mem.word(0x802f9ce4);
    const bool level = !shell && (state == 2 || state == 3) && mem.word(0x803e7554) &&
                       !mem.word(0x802c51f0) && logical > 3 && logical < 1000000;
    // CPauseMenu::paused overlays the mission. Its separate inMenu flag
    // also covers saving and must not enable the gameplay camera by itself.
    const bool paused = level && mem.word(0x802f8050);
    return {logical, shell, state, level && !paused && !mem.word(0x802f8058), paused};
}

// Start suspends gameplay while leaving the mission loaded. The game's
// own card/profile menus share the pause flag and must stay excluded.
inline bool saveEligible(PlayState state, bool soloView, bool inMenu) {
    return !inMenu && (state.mission || (state.paused && soloView));
}

struct Hud {
    unsigned last = 0;
    int rounds = -1;
    bool hidden(unsigned tick, bool activity, int clip) {
        if (!last || tick < last || activity || clip != rounds || (clip >= 0 && clip <= 3))
            last = tick;
        rounds = clip;
        return tick - last >= 120;
    }
};
inline Hud hud;
enum Evidence : unsigned {
    World = 1,
    Weapon = 2,
    Aim = 4,
    Compass = 8,
    Ammo = 16,
    Ortho = 32,
    Zoom = 64
};
inline void mark(Session &s, unsigned bit) {
    if (s.featureTest)
        s.features.fetch_or(bit);
}

inline void facing(Session &s, Memory mem, uint32_t p) {
    if (!s.onFoot || !mem.onFoot(p))
        return;
    std::lock_guard lock(s.mutex);
    if (!s.input.native)
        return;
    const bool scoped = mem.word(p + 0xd44) & 0x08000000u;
    const double sample = s.input.arrived;
    auto [x, y] = s.input.aim(scoped);
    const float yaw = mem.number(p + 0x274), pitch = mem.number(p + 0x278);
    if (!std::isfinite(yaw) || !std::isfinite(pitch))
        return;
    // Two facing updates can precede a single Direct frame. Keep the
    // last actual mouse read when the next update has no new input.
    auto &read = s.input.facing;
    ++read.serial;
    read.epoch = s.motionEpoch.load();
    read.yaw = float(yaw + x);
    read.pitch = float(pitch + y);
    read.scoped = scoped;
    if (sample) {
        read.sample = sample;
        read.consumed = s.lookProfile ? Input::now() : 0;
    }
    if (!x && !y)
        return;
    mem.put(p + 0x274, float(yaw + x));
    mem.put(p + 0x278, float(pitch + y));
    mark(s, scoped ? Zoom : Aim);
}

// Called before the generated dispatch at verified cross-chunk boundaries.
// Return true only to return from one of two optional HUD draw calls.
template <class Guest> bool intercept(Guest &cpu) {
    auto *s = session;
    if (!s || (!s->logical && !(s->pausedView && cpu.pc == 0x8012c4dc)) || !cpu.ram ||
        cpu.ram_size < 0x1800000 || cpu.exception)
        return false;
    Memory mem{cpu.ram};
    auto p = mem.player();
    if (!p)
        return false;
    const auto lr = cpu.lr;
    if (cpu.pc == 0x800b0a70 && cpu.gpr[31] == p && lr == cpu.pc) {
        // AttemptUpdateFacing immediately after ShakeCamera. The original
        // integration, recoil, angle wrapping and pitch limits still run.
        facing(*s, mem, p);
    } else if (cpu.pc == 0x8012c4dc) {
        // SetPerspective takes half angles, not degrees. Preserve the
        // original zoom ratio and the size of the first-person weapon.
        const bool world =
            (lr == 0x8016ae8c || lr == 0x800b2050 || lr == 0x8016b4a8) && cpu.gpr[3] == p + 0x1150;
        const bool gun = lr == 0x800c8be4;
        if (!world && !gun)
            return false;
        const float width = s->wide ? widthFactor(s->activeAspect) : 1;
        const float fov = world ? s->fov / 100.f : 1;
        if (width == 1 && fov == 1)
            return false;
        if (!(cpu.fpr[1] > 0 && cpu.fpr[1] < 1.56 && cpu.fpr[2] > 0 && cpu.fpr[2] < 1.56))
            return false;
        cpu.fpr[1] = halfAngle(cpu.fpr[1], width * fov);
        cpu.fpr[2] = halfAngle(cpu.fpr[2], fov);
        mark(*s, world ? World : Weapon);
    } else if (s->dynamicHUD) {
        const bool ammo = cpu.pc == 0x80174930 && (lr == 0x80172f28 || lr == 0x80173394);
        const bool compass = cpu.pc == 0x80175944 && (lr == 0x80172f30 || lr == 0x8017339c);
        const auto display = cpu.gpr[3];
        if ((!ammo && !compass) || !Memory::contains(display, 0x844) ||
            mem.word(display + 0x840) != p)
            return false;
        bool show = s->activity.exchange(false);
        for (unsigned i = 0; i < 4; ++i)
            show |= mem.number(display + 0x7b0 + i * 4) > 0;
        if (hud.hidden(s->logical, show, mem.ammo(p))) {
            mark(*s, ammo ? Ammo : Compass);
            cpu.pc = lr;
            return true;
        }
    }
    return false;
}
// The pause screen draws a translucent shade and its icons with the same
// projection. Only expand the verified full-screen strip in the decoded
// Metal vertex buffer. Leave every other draw and guest RAM untouched.
inline bool widenPauseShade(const Session &s, unsigned char *vertices, int colorOffset) {
    constexpr int stride = 24;
    if (!s.pausedView || !s.wide || colorOffset < 8 || colorOffset > stride - 4)
        return false;
    for (int i = 0; i < 4; ++i) {
        const auto *v = vertices + i * stride;
        float xy[2];
        uint32_t color;
        std::memcpy(xy, v, sizeof(xy));
        std::memcpy(&color, v + colorOffset, sizeof(color));
        if (xy[0] != (i % 2 ? 640.f : 0.f) || xy[1] != (i < 2 ? 0.f : 448.f) ||
            color != 0x6effffffu)
            return false;
    }
    const float half = 320.f * widthFactor(s.activeAspect);
    for (int i = 0; i < 4; ++i) {
        const float x = 320.f + (i % 2 ? half : -half);
        std::memcpy(vertices + i * stride, &x, sizeof(x));
    }
    return true;
}

inline float orthoFactor(float depth) {
    if (depth >= 0)
        return 1;
    if (!session || !session->wide)
        return 1;
    mark(*session, Ortho);
    return 1.f / widthFactor(session->activeAspect);
}
} // namespace enhanced::play
