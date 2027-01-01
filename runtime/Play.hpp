// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Enhanced.hpp"
#include "PlayerLayout.hpp"
#include <cstring>

namespace enhanced::play {
namespace guest = layout::player;
using guest::PlayerPrefix;
inline Session *session = nullptr; // installed only for GR8E69 Enhanced, before core startup

template <class Guest> bool ready(const Guest &cpu) {
    return session && cpu.ram && cpu.ram_size >= 0x1800000 && !cpu.exception;
}
template <class Guest> bool logicalFrame(const Guest &cpu) {
    return ready(cpu) && session->logical;
}
template <class Guest> bool nativeFrame(const Guest &cpu) {
    return ready(cpu) && session->native60Active && !cpu.host_call;
}

// Return a skipped translated call to its caller, charging one instruction.
template <class Guest> bool skipCall(Guest &cpu) {
    cpu.pc = cpu.lr;
    --cpu.downcount;
    return true;
}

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
    // Same exit conditions as the solo update loop. startingMP is a
    // single big-endian byte and also covers returning to the shell.
    bool leavingLevel() const {
        return word(guest::GameFlow + offsetof(guest::FlowPrefix, levelEnding)) ||
               (word(guest::GameFlow + offsetof(guest::FlowPrefix, startingMP)) >> 24) ||
               word(guest::GameFlow + offsetof(guest::FlowPrefix, reload));
    }
    struct Progress {
        unsigned mission, level, shots, timer;
        bool won;
    };
    Progress progress() const {
        const auto profile = word(guest::GameSettings + offsetof(guest::SettingsPrefix, profile));
        if (!contains(profile, sizeof(guest::ProfilePrefix)))
            return {};
        // Use the live save. The separate levelStats snapshot is the
        // previous baseline used when calculating cumulative results.
        const auto save = word(profile + offsetof(guest::ProfilePrefix, save.mission));
        return {save >> 24, (save >> 16) & 255,
                word(profile + offsetof(guest::ProfilePrefix, save.stats.shotsFired)) >> 16,
                word(profile + offsetof(guest::ProfilePrefix, save.stats.levelTimer)),
                (save & guest::SavePrefix::LevelWon) != 0};
    }
    uint32_t soloPlayer() const { return word(guest::Multiplayer) ? 0 : player(); }
    uint32_t player() const {
        const auto p = word(guest::Scene + offsetof(guest::ScenePrefix, players));
        return word(guest::PlayerCount) == 1 && contains(p, sizeof(PlayerPrefix)) ? p : 0;
    }
    uint32_t pathFlags(uint32_t p) const {
        return word(p + offsetof(PlayerPrefix, pathFlags));
    }
    bool inMenu() const {
        return word(guest::PauseScreen + offsetof(guest::PausePrefix, inMenu)) != 0;
    }
    bool letterboxed(uint32_t p) const {
        return word(p + offsetof(PlayerPrefix, hud.letterboxState)) != 0;
    }
    bool dying(uint32_t p) const {
        return p && number(p + offsetof(PlayerPrefix, deathTimer)) > 0;
    }
    bool onFoot(uint32_t p) const {
        if (!p || letterboxed(p) || dying(p))
            return false;
        auto flags = word(p + offsetof(PlayerPrefix, flags));
        return (flags & 0xa0000000u) == 0x80000000u && !(pathFlags(p) & 0x8200) &&
               !(word(p + offsetof(PlayerPrefix, lookAtActive)) &&
                 number(p + offsetof(PlayerPrefix, lookAtTime)) > 0);
    }
    Input::StickCurve stickCurve() const {
        using Manager = guest::InputManagerPrefix;
        using Settings = guest::ControllerSettings;
        const auto base = word(guest::GameSettings + offsetof(guest::SettingsPrefix, profile));
        const auto map = word(guest::InputManager + offsetof(Manager, keymap));
        // Only the normal C-stick yaw/pitch assignments. An alternate
        // layout may be using one or both axes for locomotion.
        if (!contains(base, sizeof(Settings)) || map != guest::Keymap ||
            word(map + 3 * sizeof(guest::KeyBinding)) != 0x0008000f ||
            word(map + 4 * sizeof(guest::KeyBinding)) != 0x00090010)
            return {};
        const auto index = word(base + offsetof(Settings, index)) >> 24;
        if (index >= 4)
            return {};
        const auto profile = base + offsetof(Settings, players) + index * sizeof(guest::ControllerProfile);
        const float gain = number(profile + offsetof(guest::ControllerProfile, sensitivity));
        const float rate = number(profile + offsetof(guest::ControllerProfile, turnSpeed));
        const auto x = word(guest::InputManager + offsetof(Manager, events[8]));
        const auto y = word(guest::InputManager + offsetof(Manager, events[9]));
        const auto invert = word(guest::InputManager + offsetof(Manager, invert));
        const int dx = (x >> 16) & 255, dy = (y >> 16) & 255;
        if (!(gain >= 0 && gain <= 1 && rate >= 0 && rate <= 1) || invert > 1 ||
            (x >> 24) != 13 || (y >> 24) != 13 || dx >= 127 || dy >= 127)
            return {};
        return {std::max(.01f, gain), rate < .5 ? rate + .5 : 3 * rate - .5, dx, dy, bool(invert)};
    }
    // GR8E69 g_keymap has 16-bit action IDs and pad codes, updated
    // in place by CGameSettings::ButtonArrayToKeymap. Key IDs 6–22
    // occupy entries 1–17. Unknown layouts must not synthesize buttons.
    PlayerButtons playerButtons() const {
        auto binding = [&](unsigned id, bool analog = false) -> int {
            const unsigned pair = word(guest::Keymap + (id - 5) * sizeof(guest::KeyBinding));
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
    bool mountedShot(uint32_t p) const {
        if (!p || !(pathFlags(p) & 0x8000))
            return false;
        const auto gun = word(p + offsetof(PlayerPrefix, mountedWeapon));
        return contains(gun, sizeof(guest::FiringWeaponPrefix)) &&
               (word(gun + offsetof(guest::FiringWeaponPrefix, status)) & 0x40000000);
    }
    int ammo(uint32_t p) const {
        auto object = word(p + offsetof(PlayerPrefix, currentWeapon));
        if (!contains(object, sizeof(guest::WeaponObjectPrefix)))
            return -1;
        auto weapon = word(object + offsetof(guest::WeaponObjectPrefix, weapon));
        if (!contains(weapon, sizeof(guest::WeaponPrefix)))
            return -1;
        // The loaded count occupies the low half of the aligned ammo word.
        return int(word(weapon + offsetof(guest::WeaponPrefix, reserveAmmo)) & 0xffff);
    }
};

struct PlayState {
    uint32_t logical, shell, state;
    bool mission, paused;
};

inline PlayState readState(Memory mem) {
    if (!mem.ram)
        return {};
    const auto state = mem.word(guest::LoopState);
    const auto logical = mem.word(guest::LogicalFrame);
    const auto shell = mem.word(guest::GameFlow + offsetof(guest::FlowPrefix, levelIsShell));
    const bool level = !shell && (state == 2 || state == 3) && mem.word(guest::Players) &&
                       !mem.word(guest::StopSimulation) && logical > 3 && logical < 1000000;
    // CPauseMenu::paused overlays the mission. Its separate inMenu flag
    // also covers saving and must not enable the gameplay camera by itself.
    const bool paused = level && mem.word(guest::PauseScreen + offsetof(guest::PausePrefix, paused));
    return {logical, shell, state, level && !paused && !mem.inMenu(), paused};
}

// Start suspends gameplay while leaving the mission loaded. The game's
// own card/profile menus share the pause flag and must stay excluded.
inline bool saveEligible(PlayState state, bool soloView, bool inMenu) {
    return !inMenu && (state.mission || (state.paused && soloView));
}

struct Hud {
    unsigned last = 0;
    int rounds = -1;
    bool fields = false;
    bool hidden(unsigned tick, bool activity, int clip, bool fieldClock = false) {
        if (!last || tick < last || fields != fieldClock || activity || clip != rounds ||
            (clip >= 0 && clip <= 3))
            last = tick;
        fields = fieldClock;
        rounds = clip;
        return tick - last >= (fields ? 240u : 120u);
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
    const bool pad = s.input.padTime && s.single && s.presentation == motion::Native &&
                     (s.freshLook || s.lookProfile);
    if (!s.input.native && !pad)
        return;
    const bool scoped = mem.pathFlags(p) & 0x08000000u;
    const double sample = s.input.native ? s.input.arrived : 0;
    auto [x, y] = s.input.native ? s.input.aim(scoped) : std::pair<double, double>{};
    const float yaw = mem.number(p + offsetof(PlayerPrefix, yaw));
    const float pitch = mem.number(p + offsetof(PlayerPrefix, pitch));
    if (!std::isfinite(yaw) || !std::isfinite(pitch))
        return;
    // Two facing updates can precede a single Direct frame. Keep the
    // last actual mouse read when the next update has no new input.
    auto &read = s.input.facing;
    const auto epoch = s.motionEpoch.load(), frame = s.logical.load();
    // Direct can submit the camera from the first of two facing steps.
    // The second already includes half a turn, outside the camera guard.
    if (!read.serial || read.epoch != epoch || read.frame != frame || read.scoped || !read.curve.valid()) {
        read.firstYaw = yaw;
        read.firstPitch = pitch;
    }
    ++read.serial;
    read.frame = frame;
    read.epoch = epoch;
    read.yaw = float(yaw + x);
    read.pitch = float(pitch + y);
    read.scoped = scoped;
    read.curve = pad && !scoped ? mem.stickCurve() : Input::StickCurve{};
    if (sample) {
        read.sample = sample;
        read.consumed = s.lookProfile ? Input::now() : 0;
    }
    if (!x && !y)
        return;
    mem.put(p + offsetof(PlayerPrefix, yaw), float(yaw + x));
    mem.put(p + offsetof(PlayerPrefix, pitch), float(pitch + y));
    mark(s, scoped ? Zoom : Aim);
}

// Called before the generated dispatch at verified cross-chunk boundaries.
// Return true only to return from one of two optional HUD draw calls.
template <class Guest> bool intercept(Guest &cpu) {
    auto *s = session;
    if (!ready(cpu) || (!s->logical && !(s->pausedView && cpu.pc == 0x8012c4dc)))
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
        const bool world = (lr == 0x8016ae8c || lr == 0x800b2050 || lr == 0x8016b4a8) &&
                           cpu.gpr[3] == p + offsetof(PlayerPrefix, camera);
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
        if ((!ammo && !compass) || !Memory::contains(display, sizeof(guest::HudPrefix)) ||
            mem.word(display + offsetof(guest::HudPrefix, player)) != p)
            return false;
        bool show = s->activity.exchange(false);
        const auto hits = display + offsetof(guest::HudPrefix, hitStatus);
        for (unsigned i = 0; i < std::extent_v<decltype(guest::HudPrefix::hitStatus)>; ++i)
            show |= mem.number(hits + i * sizeof(float)) > 0;
        // Four seconds of inactivity, including native frames that span
        // more than one field. Preserve the original update clock elsewhere.
        const bool native = s->native60Active;
        const auto tick = native ? mem.progress().timer : s->logical.load();
        if (hud.hidden(tick, show, mem.ammo(p), native)) {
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
