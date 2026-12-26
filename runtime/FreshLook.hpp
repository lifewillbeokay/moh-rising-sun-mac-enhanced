// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Eagl.hpp"
#include "EaglShader.hpp"
#include <tuple>

namespace enhanced::eagl {
// An angular correction in eye space. Yaw is about world Z, pitch about
// the player's right axis. In GR8E69 positive pitch looks down. Form
// newView * transpose(oldView) for the rotation, keeping the eye fixed.
struct EyeTurn {
    float r[3][3];
    EyeTurn(float pitch, float dx, float dy) {
        const float c = std::cos(dx), s = std::sin(dx);
        const float u = std::cos(pitch), v = std::sin(pitch);
        const float a = std::cos(pitch + dy), b = std::sin(pitch + dy);
        r[0][0] = c;      r[0][1] = s*v;          r[0][2] = -s*u;
        r[1][0] = -s*b;   r[1][1] = c*b*v + a*u;  r[1][2] = a*v - c*b*u;
        r[2][0] = s*a;    r[2][1] = b*u - c*a*v;  r[2][2] = c*a*u + b*v;
    }

    void rotate(float &x, float &y, float &z) const {
        const float a = x, b = y, c = z;
        x = r[0][0]*a + r[0][1]*b + r[0][2]*c;
        y = r[1][0]*a + r[1][1]*b + r[1][2]*c;
        z = r[2][0]*a + r[2][1]*b + r[2][2]*c;
    }
    void rotate(Matrix &m) const {
        for (unsigned j = 0; j < 4; ++j)
            rotate(m[j], m[j+4], m[j+8]);
    }
    // Keep lighting in the same coordinates as the geometry. The
    // inherited mesh normal in mask 64 is still in object space.
    void rotate(Uniforms &p) const {
        if (p.mask & 4) {
            for (auto &m : p.actor.rows)
                rotate(m);
        } else {
            rotate(p.model);
        }
        if (p.mask & (4 | 64 | 128))
            for (auto &v : p.actor.directions)
                rotate(v[0], v[1], v[2]);
        if (p.points.count || (p.mask & 2))
            rotate(p.normal);
        for (unsigned i = 0; i < p.points.count; ++i) {
            auto &v = p.points.positions[i];
            rotate(v[0], v[1], v[2]);
        }
    }
};

// Direct builds its private scene on the game thread. Take one immutable
// sample immediately before uploading the view constants. Never consume
// the pending displacement, turn the guest, or expose RAM to Metal.
struct FreshLook {
    struct Frame {
        unsigned tick{}, serial{}, epoch{};
        float yaw{}, pitch{}, x{}, y{};
        double arrived{}, sampled{};
        bool moved() const { return x || y; }
    } current{}, prior{};
    std::vector<unsigned> world;
    bool collecting = false;

    void begin(bool adaptive) {
        world.clear();
        collecting = false;
        auto *s = play::session;
        if (s && adaptive && directPlay() && s->presentation == motion::Native &&
            s->single && s->onFoot && s->logical && (s->freshLook || s->lookProfile)) {
            std::lock_guard lock(s->mutex);
            collecting = s->input.native || s->input.padTime || s->stickTest;
        }
    }

    // World and gun can have identical lenses. Only the active first
    // viewport owns world geometry. Later viewports draw the gun and UI.
    void record(unsigned index, const Draw &d, Bytes ram) {
        if (!collecting || d.orthographic || ram.size() < 0x1800000)
            return;
        const auto word = [&](unsigned offset) {
            uint32_t raw;
            std::memcpy(&raw, ram.data() + offset, 4);
            return __builtin_bswap32(raw);
        };
        const auto first = word(0x2d2a4c);
        if (play::Memory::contains(first, sizeof(guest::Viewport)) &&
            word(first - Base + offsetof(guest::Viewport, active)))
            world.push_back(index);
    }

    static float angle(float v) { return std::atan2(std::sin(v), std::cos(v)); }

    bool sample(const motion::History &history, unsigned tick, bool ready) {
        prior = {};
        const auto last = std::exchange(current, {});
        auto *s = play::session;
        const auto &camera = history.camera;
        if (!collecting || world.empty() || !ready || !s || !s->onFoot || !s->single ||
            !s->logical || s->presentation != motion::Native || !camera.seen ||
            !camera.known || !history.continuous(tick))
            return false;

        const auto &view = camera.current;
        const float yaw = std::atan2(view[0][1], view[0][0]);
        const float pitch = std::atan2(view[2][2], view[1][2]);
        Input::Facing read;
        double dx, dy, arrived, now;
        {
            std::lock_guard lock(s->mutex);
            auto &in = s->input;
            // Profile replays inject once per scene, after gameplay input,
            // independent of whether the preview itself is enabled.
            if (s->lookTest || s->stickTest) {
                const int phase = tick % 32;
                const int direction = phase < 8 ? 1 : phase >= 16 && phase < 24 ? -1 : 0;
                if (s->stickTest) {
                    in.physical.cx = .67 * direction;
                    in.physical.cy = .54 * direction;
                    in.padTime = Input::now();
                } else {
                    in.motion(6 * direction, 2 * direction);
                }
            }
            read = in.facing;
            if (s->stickTest) {
                const auto trial = in.pendingStick(read.curve);
                std::fprintf(stderr, "[stick-look] tick=%u yaw=%.5f pitch=%.5f player=%.5f,%.5f prediction=%.5f,%.5f\n",
                             tick, yaw, pitch, read.yaw, read.pitch, trial.first, trial.second);
            }
            // Reject scripted cameras, scene changes, rolls, extreme
            // pitch and scopes. The original handles all these inputs.
            if (!read.serial || read.scoped || read.epoch != s->motionEpoch ||
                !(std::abs(view[0][2]) < .01f && std::abs(pitch) < 1.f))
                return false;
            const auto matches = [&](float x, float y) {
                return std::abs(angle(yaw - x)) < .02f && std::abs(pitch - y) < .02f;
            };
            const bool mouse = in.native && in.arrived;
            const bool stick = !mouse && in.padTime && read.curve.valid();
            if ((!in.native && !stick) || (!matches(read.yaw, read.pitch) &&
                !(stick && matches(read.firstYaw, read.firstPitch))))
                return false;
            if (stick) {
                std::tie(dx, dy) = in.pendingStick(read.curve);
                arrived = in.padTime;
            } else {
                std::tie(dx, dy) = in.pendingAim(false);
                arrived = in.arrived;
            }
            now = Input::now();
        }
        current = {tick, read.serial, read.epoch, yaw, pitch, 0, 0, arrived, now};
        // Bound the extra angle because the game already culled this
        // scene. A large flick still reaches the next update in full.
        if (s->freshLook && arrived > 0 && now >= arrived && now - arrived < .050) {
            const double scale = .04 / std::max(.04, std::hypot(dx, dy));
            current.x = float(dx * scale);
            current.y = float(dy * scale);
        }
        if (last.tick && last.tick + 1 == tick && read.serial > last.serial &&
            read.serial - last.serial <= 2 &&
            last.epoch == read.epoch)
            prior = last;
        if (s->lookProfile) {
            // A residual includes any further input, recoil or camera
            // motion since the preview. Pair only identical sample times.
            const bool same = prior.arrived > 0 && prior.arrived == read.sample;
            const double error = std::hypot(angle(yaw - prior.yaw - prior.x),
                                            pitch - prior.pitch - prior.y);
            std::fprintf(stderr, "[fresh-look] tick=%u world=%zu preview=%u age_us=%.0f "
                         "consumed_us=%.0f lead_us=%.0f residual_urad=%.0f\n", tick, world.size(),
                         unsigned(current.moved()), arrived ? (now - arrived) * 1e6 : -1.,
                         read.sample ? (read.consumed - read.sample) * 1e6 : -1.,
                         same && prior.moved() ? (read.consumed - prior.sampled) * 1e6 : -1.,
                         same ? error * 1e6 : -1.);
        }
        return prior.moved() || current.moved();
    }

    template <class Parameters> void rotate(Parameters *poses, float phase) const {
        // Carry the portion of the last preview still missing from the
        // interpolated pose. Otherwise a stopped mouse snaps backwards
        // halfway when the next update takes the motion already shown.
        if (!current.moved() && !prior.moved())
            return;
        const float x = prior.x * (1 - phase) + current.x * phase;
        const float y = prior.y * (1 - phase) + current.y * phase;
        if (!x && !y)
            return;
        const float pitch = prior.tick ? prior.pitch * (1 - phase) + current.pitch * phase : current.pitch;
        const EyeTurn turn(pitch, x, y);
        for (unsigned i : world)
            turn.rotate(poses[i].value);
    }
};
} // namespace enhanced::eagl
