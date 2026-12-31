// SPDX-License-Identifier: GPL-3.0-or-later
#include "Classic.hpp"
#include "Dispatch.hpp"
#include "Eagl.hpp"
#include "EaglTexture.hpp"
#include "Common/Image.h"
#include "VideoCommon/TextureDecoder.h"
#include "Native.hpp"
#include "Native60.hpp"
#include "Native60Replay.hpp"
#include "Native60Flow.hpp"
#include "Native60Weapons.hpp"
#include "Presentation.hpp"
#include "UILayout.hpp"
#include "Worker.hpp"
#include "Navigation.hpp"
#include "Behavior.hpp"
#include "Progression.hpp"
#include "Companions.hpp"
#include "Campaign.hpp"
#include "CollisionProbes.hpp"
#include "PropProjectiles.hpp"
#include "PropMovement.hpp"
#include "CoverClearance.hpp"
#include "Scoring.hpp"
#include "Performance.hpp"
#include "Saves.hpp"
#include "VideoCommon/FrameDumper.h"
#include "VideoCommon/FramebufferManager.h"
#include "VideoCommon/AbstractGfx.h"
#include "VideoCommon/PerformanceMetrics.h"
#include "VideoCommon/VideoEvents.h"
#include "VideoCommon/CommandProcessor.h"
#include "VideoCommon/PixelEngine.h"
#include "VideoCommon/Present.h"
#include "EaglScanout.hpp"
#include "EaglLive.hpp"

#include <CommonCrypto/CommonDigest.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>
#include <pthread/qos.h>
#include <time.h>

#include "moderngekko/runtime.hpp"
#include "Common/Config/Config.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/StaticRecompSettings.h"
#include "Core/Core.h"
#include "Core/State.h"
#include "Core/CoreTiming.h"
#include "Core/HW/SystemTimers.h"
#include "Core/HW/Memmap.h"
#include "VideoCommon/VideoConfig.h"
#include "Core/HW/GCPad.h"
#include "Core/HW/DVD/DVDInterface.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/PowerPC/StaticRecomp/StaticRecompCore.h"
#include "Core/System.h"
#include "DiscIO/DiscExtractor.h"
#include "DiscIO/VolumeDisc.h"
#include "InputCommon/ControllerEmu/ControllerEmu.h"
#include "InputCommon/InputConfig.h"

unsigned enhanced::eagl::queuedBursts() {
    auto &fifo = Core::System::GetInstance().GetCommandProcessor().GetFifo();
    return fifo.CPReadWriteDistance.load(std::memory_order_relaxed) / 32;
}

void enhanced::eagl::liveBoundary(Session &s, play::Memory ram, unsigned context) {
    auto &owner = localCache();
    const auto tick = s.logical.load();
    const auto state = tick && s.single ? play::readState(ram) : play::PlayState{};
    const bool paused = s.pausedView || state.paused;
    const bool game = !paused && state.mission;
    if (!owner && !game)
        return;
    if (!owner)
        owner.reset(new(std::nothrow) Cache);
    if (!owner)
        return;
    auto &c = *owner;
    const auto progress = game ? ram.progress() : play::Memory::Progress{};
    const auto target = liveSurface(s, g_ActiveConfig.iMultisamples, g_ActiveConfig.bForceTrueColor);
    const LiveFrame frame{tick, s.motionEpoch.load(), context, progress.mission, progress.level, target,
        game && c.fifo.compatible(ram, context) && canScanOut(), s.activeAspect.load(),
        progress.won, game && (ram.leavingLevel() || ram.dying(ram.player()))};
    auto &run = c.stream;
    auto &parked = c.pausedBodies;
    if (parked.kept && (parked.surface != target || parked.restore != s.restoreEpoch ||
        (!paused && (!game || parked.mission != progress.mission || parked.level != progress.level))))
        parked = {};
    switch (nextFrame(c, frame)) {
    case Decision::Reference:
        if (c.live.cooldown)
            --c.live.cooldown;
        return;
    case Decision::Check: {
        // Prime the same resources while the reference renderer still
        // owns the screen. Do not start skipping bursts on a failed setup.
        c.sync(tick, frame.epoch);
        if (!livePreparation().poll(target, c.scene))
            return;
        c.target = target;
        if (!c.scene || !attachQueue(*c.scene, outputQueue())) {
            c.scene.reset();
            c.live.cooldown = 120;
            return;
        }
        armLive(c, frame, false);
        return;
    }
    case Decision::TakeOver: {
        const auto checked = drain(*c.scene);
        if (!checked.failed && checked.completed == run.submitted) {
            c.clearPending();
            armLive(c, frame, true);
            if (parked.kept)
                swapBodies(*c.scene, parked.kept);
            bodyFrame(*c.scene, ram, tick);
            c.fifo.boundary(true, queuedBursts());
            std::fprintf(stderr, "[eagl-live] begin=1 update=%u checked=%u width=%u height=%u samples=%u\n",
                         tick, checked.completed, target.width, target.height, target.samples);
            return;
        }
        ++run.failures;
        break;
    }
    case Decision::Continue:
        if (c.live.stage == Cache::Live::Playing)
            bodyFrame(*c.scene, ram, tick);
        return;
    case Decision::Release:
        if (run.direct && frame.levelWon) {
            // Direct left the reference EFB at its pre-takeover image.
            // Clear it before the first copy-only WaitScreen.
            if (g_framebuffer_manager && g_gfx->GetCurrentFramebuffer() == g_framebuffer_manager->GetEFBFramebuffer())
                g_framebuffer_manager->ClearEFB({0, 0, EFB_WIDTH, EFB_HEIGHT}, true, true, false,
                                                0xff000000, 0, bpmem.zcontrol.pixel_format);
            videoFrames().beginFade(tick, frame.epoch);
        }
        // Keep only the visual cache, never the previous camera history.
        if (c.scene && persistentBodies() && keepBodies(c, frame, paused)) {
            parked = {nullptr, c.target, c.live.mission, c.live.level, s.restoreEpoch.load()};
            swapBodies(*c.scene, parked.kept);
        }
        break;
    case Decision::Retire:
        break;
    }
    s.fittedWidth = 0;
    // A breakpoint can hold the last copy beyond this boundary. Keep
    // the scene alive for those bursts while admitting reference draws.
    if (c.fifo.active)
        c.fifo.boundary(false, queuedBursts());
    c.phase = Cache::Phase::Idle;
    c.live.stage = Cache::Live::Retiring;
    if (c.fifo.leaving || !c.fifo.events.empty())
        return;
    const auto gpu = drain(*c.scene);
    const unsigned errors = liveErrors(c, gpu);
    if (errors)
        parked = {};
    if (run.direct || errors)
        std::fprintf(stderr, "[eagl-live] begin=0 update=%u direct=%u frames=%u registered=%u errors=%u saves=%u\n",
                     tick, unsigned(run.direct), run.submitted, run.registered, errors, c.pendingSaves);
    c.clearPending();
    c.live = {};
    c.live.cooldown = errors ? 120 : 2;
    c.recording = 0;
    c.stream = {};
    c.scene.reset();
}

void enhanced::eagl::signal(unsigned pc, unsigned arg) {
    auto &system = Core::System::GetInstance();
    if (pc == DrawDone) {
        system.GetPixelEngine().SetFinish(500);
        return;
    }
    if (pc != CopyDisplay) {
        system.GetPixelEngine().SetToken(static_cast<u16>(arg), true, 500);
        return;
    }
    const auto address = arg & 0x3fffffffu;
    using F = FifoWindow;
    auto &cache = *localCache();
    if (canScanOut() && registerFrame(*g_texture_cache, cache, address)) {
        ++cache.stream.registered;
        ++cache.stream.outputs;
    } else {
        // A partial alias needs the original cache bookkeeping. Keep the
        // Metal output and report this separately from direct registration.
        publishing = &cache;
        g_texture_cache->CopyRenderTargetToTexture(address, EFBCopyFormat::XFB, F::Width, F::Height, F::Stride,
            false, {0, 0, F::Width, F::Height}, false, false, 1.f, 1.f, true, true, {0, 0, 21, 22, 21, 0, 0});
        publishing = nullptr;
    }
    if (directPlay() && play::session && play::session->testing) {
        auto &run = cache.stream;
        std::fprintf(stderr, "[eagl-play] update=%u submitted=%u registered=%u draws=%u views=%u moving=%u "
                     "quads=%u packets=%u packet_errors=%u xfb=%u history=%u requests=%u "
                     "copies=%u blends=%u bursts=%llu batched=%llu bridged=%u errors=%u\n",
                     play::session->logical.load(), run.submitted, run.registered,
                     run.draws, run.views, run.moving, run.quads, run.submittedPackets.count,
                     run.submittedPackets.errors, address, run.historyAddress, run.historyRequests,
                     run.copies, run.blends, (unsigned long long)run.bursts, (unsigned long long)run.batched,
                     cache.stats.submitted - run.submissionsAtStart,
                     run.failures + run.skipped + run.immediateMisses + cache.meshMisses +
                     cache.actorMisses + cache.particleMisses + run.differences);
    }
    system.GetVideoEvents().after_frame_event.Trigger(system);
    if (g_ActiveConfig.bImmediateXFB)
        g_presenter->ImmediateSwap(address, F::Width, F::Stride, F::Height);
}

void enhanced::setDisplay(const Session &session) {
    Config::SetBase(Config::GFX_EFB_SCALE, session.scale.load());
    const int af = session.anisotropy.load();
    Config::SetBase(Config::GFX_ENHANCE_MAX_ANISOTROPY,
                    af ? AnisotropicFilteringMode(af) : AnisotropicFilteringMode::Default);
    Config::SetBase(Config::GFX_SHOW_FPS, session.showFPS);
    Config::SetBase(Config::GFX_MSAA, unsigned(session.samples));
}

void enhanced::pauseFor(Session &session, bool wanted) {
    auto &system = Core::System::GetInstance();
    auto state = Core::GetState(system);
    auto action =
        session.pause.update(wanted, state == Core::State::Running, state == Core::State::Paused);
    if (action == PauseOwner::Resume)
        perf::resumed = true;
    if (action != PauseOwner::None)
        ++session.motionEpoch;
    if (action != PauseOwner::None)
        Core::SetState(system,
                       action == PauseOwner::Pause ? Core::State::Paused : Core::State::Running,
                       false);
}

const char *enhanced::checkpointError(const Session &session, int slot, bool load) {
    if (saves::slotName(slot).empty())
        return "Invalid slot";
    if (!session.ready || !Core::IsRunning(Core::System::GetInstance()))
        return "Wait for the game to load";
    if (!saves::mountedDisc)
        return "Wait for disc insertion";
    if (load)
        return saves::loadError(saves::stateDisc(session.states / saves::slotName(slot)),
                                saves::mountedDisc, saves::discs);
    return session.canSave ? nullptr : "Save during play or from Start";
}

bool enhanced::checkpoint(Session &session, int slot, bool load) {
    if (const char *error = checkpointError(session, slot, load)) {
        Core::DisplayMessage(error, 3000);
        return false;
    }
    auto &system = Core::System::GetInstance();
    const auto path = session.states / saves::slotName(slot);
    if (load) {
        {
            std::lock_guard lock(session.mutex);
            session.input.reset();
            session.menus = {};
        }
        session.activity = true;
        ++session.motionEpoch;
        ++session.restoreEpoch;
        State::LoadAsWithoutRetainingUndo(system, path.string());
    } else if (eagl::sceneReplay()) {
        // Inspect the thread-local FIFO on its owner, never on AppKit.
        Core::RunOnCPUThread(system, [&system, path, slot] {
            auto &cache = eagl::localCache();
            if (cache && cache->deferSave(slot)) {
                std::fprintf(stderr, "[eagl-defer] slot=%d tick=%u\n", slot, cache->last);
                return;
            }
            State::SaveAs(system, path.string());
        });
    } else {
        State::SaveAs(system, path.string());
    }
    return true;
}

namespace classic {
namespace fs = std::filesystem;
using namespace std::chrono_literals;

static void write_file(const fs::path &path, const std::vector<u8> &data) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.write(reinterpret_cast<const char *>(data.data()), data.size());
    out.close();
}

static std::string sha256(const std::vector<u8> &data) {
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.data(), static_cast<CC_LONG>(data.size()), hash);
    constexpr char digits[] = "0123456789abcdef";
    std::string digest;
    for (auto c : hash) {
        digest += digits[c >> 4];
        digest += digits[c & 15];
    }
    return digest;
}

void verify(const fs::path &image, int number, const Options &options) {
    if (image.string().find_first_of("\r\n") != std::string::npos || !fs::is_regular_file(image))
        throw std::runtime_error(
            "Missing or invalid disc image. Select your original images again.");
    const auto disc = DiscIO::CreateDisc(image.string());
    if (!disc || disc->GetGameID() != "GR8E69" || disc->GetRevision() != 0 ||
        disc->GetDiscNumber() != number - 1)
        throw std::runtime_error("Expected GR8E69 US Disc " + std::to_string(number) +
                                 ", revision 0. Choose Disc 1 first.");
    const auto partition = DiscIO::PARTITION_NONE;
    const auto address = disc->ReadSwapped<u32>(0x420, partition);
    std::vector<u8> boot(206016), game(3628980), header(0x440);
    if (!address || !disc->Read(*address, boot.size(), boot.data(), partition) ||
        sha256(boot) != "f5e1182d41c11fcf14c13a9755cc2068e774fa63c09917c8a11f06c244783c85" ||
        DiscIO::ReadFile(*disc, partition, "MOH3RDVD.ELF", game.data(), game.size()) !=
            game.size() ||
        sha256(game) != "fc9aeb766e79f58d2db8e6bd205c76a385952eab7e532c2f13809d3371283073" ||
        !disc->Read(0, header.size(), header.data(), partition))
        throw std::runtime_error("The boot or game executable differs from the supported release.");
    if (number == 1) {
        // ModernGekko's metadata inspector requires this tiny directory tree.
        // The runtime boots the actual disc, including the original loader.
        fs::create_directories(options.temporary / "sys");
        fs::create_directories(options.temporary / "files");
        write_file(options.temporary / "sys/boot.bin", header);
        write_file(options.temporary / "sys/main.dol", boot);
    }
    std::fprintf(stderr, "[classic] GR8E69 rev 0 Disc %d verified\n", number);
}

static void log_message(moderngekko::RuntimeLogLevel, const char *category, const char *message,
                        void *) {
    std::fprintf(stderr, "[%s] %s\n", category, message);
}

// Read only on the CPU thread or with the CPU thread guard held.
using enhanced::play::PlayState;
static PlayState play_state(Core::System &system) {
    return enhanced::play::readState({system.GetMemory().GetRAM()});
}

// Only for an isolated --check-pointer run. Include rejected screens in
// diagnostics so a missing package or a disabled button is distinguishable
// from failure to deliver a mouse event. No player or profile text.
static void traceMenu(enhanced::play::Memory m) {
    namespace ui = enhanced::layout::ui;
    using ui::ButtonPrefix;
    using ui::EnginePrefix;
    using ui::PackagePrefix;
    const auto engine = m.word(ui::Shell + offsetof(ui::ShellPrefix, engine));
    if (!m.contains(engine, sizeof(EnginePrefix)))
        return;
    std::fprintf(stderr, "[pointer] engine=%u/%u pads=%x", m.word(engine + offsetof(EnginePrefix, executing)),
                 m.word(engine + offsetof(EnginePrefix, resetRequested)),
                 m.word(engine + offsetof(EnginePrefix, activeMask)) >> 16);
    auto pkg = m.word(engine + offsetof(EnginePrefix, firstPackage));
    // Diagnostics read the GUID with the original guard through flags. A click needs more data.
    constexpr auto guard = offsetof(ButtonPrefix, flags) + sizeof(ButtonPrefix::flags);
    for (unsigned i = 0; i < 16 && m.contains(pkg, sizeof(PackagePrefix));
         ++i, pkg = m.word(pkg + offsetof(PackagePrefix, next))) {
        const auto addr = m.word(pkg + offsetof(PackagePrefix, name));
        if (!m.contains(addr & ~3u, 44))
            break;
        const auto button = m.word(pkg + offsetof(PackagePrefix, currentButton));
        std::fprintf(stderr, " %.40s:mask=%x/buttons=%u/selected=%x",
                     reinterpret_cast<const char *>(m.ram + (addr - 0x80000000u)),
                     m.word(pkg + offsetof(PackagePrefix, controlMask)),
                     m.word(pkg + offsetof(PackagePrefix, buttonCount)),
                     m.contains(button, guard) ? m.word(button + offsetof(ButtonPrefix, guid)) : 0);
    }
    std::fprintf(stderr, "\n");
}

// The controller lock serializes GCPad::GetInput. Its first channel is A.
// Cache one complete sample through the final analog trigger.
static void connect_input(enhanced::Session &session) {
    Pad::GetConfig()->GetController(0)->SetInputOverrideFunction(
        [&session, pad = enhanced::Pad{}](std::string_view group, std::string_view name,
                                          ControlState) mutable -> std::optional<ControlState> {
            if (group == "Buttons" && name == "A") {
                const auto now = std::chrono::steady_clock::now().time_since_epoch();
                std::lock_guard lock(session.mutex);
                auto &in = session.input;
                pad = in.poll(std::chrono::duration<double>(now).count(), session.onFoot, session.logical);
                enhanced::menuInput(session.menus, pad);
                if (session.profiling && enhanced::native60::flow::enabled(session.fieldReplay))
                    pad = enhanced::native60::flow::controls(session.fieldReplay, session.testField);
                else if (!session.fieldReplay.empty())
                    pad = enhanced::native60::controls(session.fieldReplay, session.testField);
                else if (session.profiling)
                    pad = enhanced::campaign::controls(session.logical, session.actionStart,
                                                       session.campaignSeed, session.sustainedFire);
                // Cross the topside trigger in the private first-person
                // fixture so the timed messages overlap on screen.
                if (session.featureTest && session.logical >= 2073 && session.logical < 2113)
                    pad.y = 0.75;
                if (session.stickTest) {
                    const auto [x, y] = in.stick(in.physical.cx, in.physical.cy, .53, in.lookGain);
                    pad.cx = x;
                    pad.cy = y;
                }
                if (session.dynamicHUD &&
                    std::any_of(pad.buttons.begin(), pad.buttons.end(),
                                [](double pressure) { return pressure > 0.15; }))
                    session.activity = true;
                if (session.benchmark) {
                    unsigned flags = 0;
                    if (pad.buttons[enhanced::A] && in.pressed(enhanced::A))
                        flags |= 1;
                    if (pad.y > 0.5 && in.pressed(enhanced::Forward))
                        flags |= 2;
                    if (pad.cx > 0.20 && in.mx > 0)
                        flags |= 4;
                    if (pad.x < -0.2 && in.physical.x < 0)
                        flags |= 8;
                    if (pad.cx < -0.2 && in.physical.cx < 0)
                        flags |= 16;
                    if (pad.buttons[enhanced::RightTrigger] && in.clicks[0])
                        flags |= 32;
                    if (pad.buttons[enhanced::LeftTrigger] > 0.3 &&
                        in.physical.buttons[enhanced::LeftTrigger])
                        flags |= 64;
                    if (pad.buttons[enhanced::A] && in.physical.buttons[enhanced::A])
                        flags |= 128;
                    session.evidence.fetch_or(flags);
                }
            }
            return pad.value(group, name);
        });
}

// Diagnostic input goes through the ordinary pad interface, only in an
// isolated test run. No write to game memory or mission state is required.
struct Probe {
    std::atomic<bool> finished{false};
    std::atomic<unsigned> button{0};
    std::thread thread;
    Common::EventHook fields;

    static void sample(Core::System &system, moderngekko::Runtime &runtime,
                       enhanced::Session *desktop, std::chrono::steady_clock::time_point start,
                       long long sec, std::atomic<unsigned> *play) {
        const auto stats = runtime.GetDiagnosticsSnapshot();

        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();
        const auto [logical, shell, state, mission, paused] = play_state(system);
        if (desktop && desktop->benchmark)
            std::fprintf(stderr,
                         "[enhanced] t=%lld width=%u counter=%d fps10=%d input=%u pad=%u cpu10=%d "
                         "budget=%.2f gx=%.2f\n",
                         static_cast<long long>(sec), desktop->width.load(),
                         desktop->counter.load(), desktop->fpsTenths.load(),
                         desktop->evidence.load(), desktop->gameInput.load(),
                         desktop->cpuTenths.load(), system.GetCoreTiming().GetOverclock(),
                         Config::Get(Config::MAIN_SYNC_GPU_OVERCLOCK));
        if (desktop && desktop->replay && mission &&
            (desktop->featureTest || desktop->profiling || desktop->requestedAspect)) {
            enhanced::play::Memory mem{system.GetMemory().GetRAM()};
            const auto p = mem.player();
            if (desktop->profiling) {
                if (desktop->campaignTrace)
                    enhanced::campaign::record(mem, p, logical, desktop->activeAspect, desktop->campaignSeed);
                const auto progress = mem.progress();
                std::fprintf(stderr,
                             "[scenario] update=%u map=%u level=%u shots=%u timer=%u ammo=%d "
                             "pad=%u fov=%d mountedShot=%u\n",
                             logical, progress.mission, progress.level, progress.shots,
                             progress.timer, p ? mem.ammo(p) : -1, desktop->actionEvidence.load(),
                             desktop->fov.load(), unsigned(mem.mountedShot(p)));
            }
            std::fprintf(
                stderr, "[features] t=%lld flags=%u foot=%d wide=%d samples=%d ratio=%d yaw=%.5f\n",
                sec, desktop->features.load(), desktop->onFoot.load(), desktop->wide.load(),
                desktop->activeSamples.load(), desktop->activeAspect.load(),
                p ? mem.number(p + offsetof(enhanced::layout::player::PlayerPrefix, yaw)) : 0);
        }
        if (play)
            play->store(mission ? (1 + logical / 30) : 0);
        std::fprintf(stderr,
                     "[probe] t=%lld pc=%08x active=%d frames=%llu draws=%u audio=%llu "
                     "us=%lld ticks=%llu hz=%u idle=%llu underruns=%llu "
                     "mission=%d logical=%u shell=%u state=%u gaps50=%llu gaps100=%llu\n",
                     static_cast<long long>(sec), system.GetPPCState().pc,
                     g_static_recomp_core && g_static_recomp_core->IsModuleActive(),
                     static_cast<unsigned long long>(stats.frame_count), stats.draw_calls,
                     static_cast<unsigned long long>(stats.audio_nonzero_frames),
                     static_cast<long long>(us),
                     static_cast<unsigned long long>(system.GetCoreTiming().GetTicks()),
                     system.GetSystemTimers().GetTicksPerSecond(),
                     static_cast<unsigned long long>(system.GetCoreTiming().GetIdleTicks()),
                     static_cast<unsigned long long>(stats.dma_underruns), mission, logical, shell,
                     state, static_cast<unsigned long long>(stats.frame_gaps_ge_50ms),
                     static_cast<unsigned long long>(stats.frame_gaps_ge_100ms));
    }

    void start(moderngekko::Runtime &runtime, unsigned duration, enhanced::Session *desktop) {
        const bool press = std::getenv("RISING_SUN_PRESS") != nullptr;
        const bool bench = std::getenv("RISING_SUN_BENCH") != nullptr;
        const bool move = bench && std::getenv("RISING_SUN_WALK");
        const auto play = std::make_shared<std::atomic<unsigned>>(0);
        worker::enabled = !(bench && std::getenv("RISING_SUN_BASELINE"));
        if (press && !(desktop && bench))
            Pad::GetConfig()->GetController(0)->SetInputOverrideFunction(
                [this, play, move](std::string_view group, std::string_view name,
                                   ControlState) -> std::optional<ControlState> {
                    const unsigned age = play->load();
                    if (move && age && group == "Main Stick" && name == "Y")
                        return age >= 10 && age < 13 ? 1.0 : 0.0;
                    if (move && age && group == "C-Stick" && name == "X")
                        return age >= 15 && (age - 15) % 16 < 5 ? 0.45 : 0.0;
                    if (group == "Buttons") {
                        if (age)
                            return 0.0;
                        const auto held = button.load();
                        return (held == 1 && name == "Start") || (held == 2 && name == "A") ? 1.0
                                                                                            : 0.0;
                    }
                    return std::nullopt;
                });
        const auto start = std::chrono::steady_clock::now();
        if (desktop && bench) {
            // The AppKit loop may be tracking a click or a menu. Sample on
            // the CPU at VI instead of stopping it and queuing late readings.
            fields = GetVideoEvents().vi_end_field_event.Register(
                [start, &runtime, desktop, last = 0LL, lastUpdate = 0u]() mutable {
                    const auto now = std::chrono::steady_clock::now();
                    const auto sec =
                        std::chrono::duration_cast<std::chrono::seconds>(now - start).count();
                    if (desktop->replay) {
                        const auto update = desktop->logical.load();
                        if (update != lastUpdate && update) {
                            lastUpdate = update;
                            sample(Core::System::GetInstance(), runtime, desktop, start, sec,
                                   nullptr);
                        }
                        return;
                    }
                    if (sec <= last)
                        return;
                    last = sec;
                    sample(Core::System::GetInstance(), runtime, desktop, start, sec, nullptr);
                });
        }
        thread = std::thread([this, &runtime, duration, press, bench, play, desktop, start] {
            unsigned last = 0;
            bool restoreQueued = false;
            const auto *end = std::getenv("RISING_SUN_PROFILE_END");
            const auto target =
                desktop && desktop->profiling && end ? std::strtoul(end, nullptr, 10) : 0;
            while (!finished.load()) {
                std::this_thread::sleep_for(100ms);
                auto elapsed = std::chrono::steady_clock::now() - start;
                const auto sec = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
                const auto ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
                const bool fieldReplay = desktop && !desktop->fieldReplay.empty();
                const unsigned limit = fieldReplay && enhanced::native60::flow::enabled(desktop->fieldReplay)
                    ? enhanced::native60::flow::limit(desktop->fieldReplay)
                    : fieldReplay && desktop->fieldReplay == "sweep" ? 2220 : 450;
                if (sec >= duration || (fieldReplay ? desktop->testField >= limit :
                                        target && desktop->logical.load() > target)) {
                    if (desktop && bench) {
                        // One-shot PNG dumping can wait for the encoder on
                        // the graphics thread. Request the final capture only
                        // after all timed samples have been collected.
                        fields.reset();
                        Core::QueueHostJob([](Core::System &system) {
                            if (Core::GetState(system) == Core::State::Running)
                                Core::SaveScreenShot("enhanced-gameplay");
                        });
                        wake_for_probe();
                        for (int i = 0; i < 15 && !finished.load(); ++i)
                            std::this_thread::sleep_for(100ms);
                    }
                    if (!finished.load() && desktop && desktop->featureTest) {
                        // Exercise AppKit's termination request with a loaded mission.
                        enhanced::testTermination();
                        for (int i = 0; i < 30 && !finished.load(); ++i)
                            std::this_thread::sleep_for(100ms);
                        if (!finished.load())
                            std::fprintf(stderr, "[options] termination timeout\n");
                    }
                    if (!finished.load())
                        runtime.RequestStop();
                    return;
                }
                if (press && sec >= 4)
                    button = bench ? (ms % 1000 < 220 ? 2 : 0)
                                   : (ms % 2000 < 250 ? (sec % 4 == 0 ? 1 : 2) : 0);
                if (last == sec)
                    continue;
                last = sec;
                if (desktop && bench) {
                    if (desktop->replay) {
                        if (desktop->featureTest && (sec == 15 || sec == 25 || sec == 28 || sec == 34)) {
                            Core::QueueHostJob([sec](Core::System &) {
                                Core::SaveScreenShot(sec == 15   ? "enhanced-objectives"
                                                     : sec == 34 ? "enhanced-paused"
                                                     : sec == 25 ? "enhanced-16x10"
                                                                 : "enhanced-21x9");
                            });
                            wake_for_probe();
                        }
                        if (!restoreQueued &&
                            (sec == 12 || (desktop->profiling && sec >= 7 && desktop->ready))) {
                            restoreQueued = true;
                            Core::QueueHostJob([](Core::System &system) {
                                if (Core::GetState(system) == Core::State::Running &&
                                    g_static_recomp_core && g_static_recomp_core->IsModuleActive())
                                    State::LoadAsWithoutRetainingUndo(
                                        system, std::getenv("RISING_SUN_DECK_STATE"));
                            });
                            wake_for_probe();
                        }
                        continue;
                    }
                    // Capture the title and profile menus before gameplay.
                    if (sec == 30 || sec == 45) {
                        Core::QueueHostJob([sec, desktop](Core::System &system) {
                            if (!desktop->logical && Core::GetState(system) == Core::State::Running)
                                Core::SaveScreenShot("enhanced-" + std::to_string(sec));
                        });
                        wake_for_probe();
                    }
                    continue;
                }
                Core::QueueHostJob([sec, &runtime, start, bench, play,
                                    desktop](Core::System &system) {
                    if (Core::GetState(system) != Core::State::Running)
                        return;
                    bool capture = false;
                    {
                        const Core::CPUThreadGuard guard(system);
                        sample(system, runtime, desktop, start, sec, bench ? play.get() : nullptr);
                        capture = sec % (bench ? 10 : 3) == 0;
                    }
                    if (capture)
                        Core::SaveScreenShot("classic-" + std::to_string(sec));
                });
                wake_for_probe();
            }
        });
    }
    void stop() {
        finished = true;
        if (thread.joinable()) {
            thread.join();
            fields.reset();
            Pad::GetConfig()->GetController(0)->ClearInputOverrideFunction();
        }
    }
};

void insert_disc(const fs::path &path) {
    auto &system = Core::System::GetInstance();
    if (!Core::IsRunning(system))
        return;
    const Core::CPUThreadGuard guard(system);
    system.GetDVDInterface().ChangeDisc(guard, path.string());
}

// An oracle for diagnostic replays only. Never substitute its pixels for
// a failed EAGL decode or consult the live texture cache.
bool compareLevel(const enhanced::eagl::Image &image, unsigned mip, enhanced::eagl::Bytes source,
                  enhanced::eagl::Bytes palette, enhanced::eagl::Bytes pixels) {
    const auto level = enhanced::eagl::texture::level(image, mip);
    std::vector<uint8_t> reference(pixels.size());
    TexDecoder_Decode(reference.data(), source.data(), level.paddedWidth, level.paddedHeight,
                      TextureFormat(image.format), palette.data(), TLUTFormat(image.paletteFormat));
    const bool same = std::ranges::equal(reference, pixels);
    if (!same)
        std::fprintf(stderr, "[eagl-texture] format=%u mip=%u size=%ux%u differs\n",
                     image.format, mip, level.width, level.height);
    return same;
}

// The CPU thread owns the history and samples live counters at the same
// boundary as the panel. Exclude the first interval after a restore or menu.
struct Monitor {
    enhanced::perf::History history;
    enhanced::perf::Writer writer;
    unsigned lastUpdate = 0;
    uint64_t lastTicks = 0, lastUnderruns = 0;
    // Isolated visual replays only. Never request readback in a timed benchmark.
    fs::path captureDirectory;
    unsigned firstCapture = 0, restoreCapture = 0, lead = 130, window = 90;
    bool continuous = false, isolated = false, checkRestore = false, direct = false;
    bool displayProbe = false, verifyViews = false, saveTest = false;
    enhanced::eagl::Surface preparing{};
    std::future<std::shared_ptr<enhanced::eagl::Scene>> prepared;
    std::future<void> retiring;
    explicit Monitor(const fs::path &directory) : writer(directory) {
        if (const auto *first = std::getenv("RISING_SUN_CAPTURE_UPDATE")) {
            captureDirectory = directory.parent_path();
            firstCapture = std::strtoul(first, nullptr, 10);
            const char *stream = std::getenv("RISING_SUN_EAGL_STREAM");
            const bool offscreen = std::getenv("RISING_SUN_OFFSCREEN") != nullptr;
            const std::string_view value(stream ? stream : "");
            // The bounded display probe never requests image readback.
            // Continuous direct play selects its target at BeginFrame.
            displayProbe = enhanced::eagl::displayTest();
            if (const char *until = std::getenv("RISING_SUN_EAGL_UNTIL"); displayProbe && until) {
                const auto end = std::strtoul(until, nullptr, 10);
                if (firstCapture && end < 1000000 && end > firstCapture && end - firstCapture >= 158) {
                    lead = 8;
                    window = end - firstCapture - lead + 1;
                }
            }
            if (offscreen || displayProbe) {
                verifyViews = offscreen && value == "views" && enhanced::eagl::mode() == enhanced::eagl::Mode::Verify;
                direct = displayProbe || verifyViews || value == "direct";
                isolated = direct || value == "isolated";
                checkRestore = isolated || value == "control";
                continuous = checkRestore || value == "1";
                saveTest = offscreen && (value == "direct" || value == "control") &&
                           std::getenv("RISING_SUN_EAGL_SAVE_TEST") && std::getenv("RISING_SUN_TEST_DIR");
                if (saveTest && !direct)
                    window = 33; // Control ends one tick after the save request.
            }
        }
    }

    static bool outputSample(unsigned offset) { return offset == 153 || offset == 194; }
    bool saveResolve(enhanced::eagl::Cache &cache, const std::string &name, bool middle = false) {
        const auto w = cache.target.width, h = cache.target.height;
        std::vector<uint32_t> pixels(w * h);
        return copyResolved(*cache.scene, pixels, middle) &&
            Common::ConvertRGBAToRGBAndSavePNG((captureDirectory / name).string(),
                reinterpret_cast<const uint8_t *>(pixels.data()), w, h, w * 4, 2);
    }

    void sampleScene(const enhanced::Session &desktop, unsigned update, bool request) {
        using namespace enhanced::eagl;
        auto &cache = localCache();
        if (!cache || !sceneReplay())
            return;
        if (!directPlay())
            cache->sync(update, desktop.motionEpoch);
        // After the three isolated images, keep submitting complete EAGL
        // scenes. Never interrupt a draw or a queued transfer to stop the run.
        auto &run = cache->stream;
        const unsigned offset = update - firstCapture;
        // Run on the update after teardown. A complete reference
        // frame now separates the snapshot from the skipped FIFO.
        if (auto slots = cache->releaseSaves()) {
            Core::QueueHostJob([slots, epoch = desktop.restoreEpoch.load()](Core::System &) {
                auto *session = enhanced::play::session;
                if (!session || session->restoreEpoch != epoch)
                    return;
                for (int slot = 0; slot <= enhanced::saves::Slots; ++slot) {
                    if (!(slots & (1u << slot)))
                        continue;
                    const bool ok = enhanced::checkpoint(*session, slot, false);
                    std::fprintf(stderr, "[eagl-resume-save] slot=%d tick=%u accepted=%u\n",
                                 slot, session->logical.load(), unsigned(ok));
                }
            });
            wake_for_probe();
        }
        if (directPlay())
            return;
        if (run.active) {
            // Exercise the normal host save entry point on a disposable
            // replay card. Never replace a slot or save from a VI callback.
            if (saveTest && offset == 162 && run.submitted && desktop.profiling) {
                Core::QueueHostJob([direct = run.direct, root = captureDirectory](Core::System &) {
                    auto *session = enhanced::play::session;
                    if (!session || !session->testing || !session->replay ||
                        session->states.parent_path() != root)
                        return;
                    const auto slot = session->states / enhanced::saves::slotName(1);
                    std::error_code error;
                    if (fs::symlink_status(slot, error).type() != fs::file_type::not_found)
                        return;
                    const auto tick = session->logical.load();
                    const bool ok = enhanced::checkpoint(*session, 1, false);
                    std::fprintf(stderr, "[eagl-save] direct=%u tick=%u after=%u accepted=%u\n",
                                 unsigned(direct), tick, session->logical.load(), unsigned(ok));
                });
                wake_for_probe();
            }
            if (!displayProbe && run.direct && (outputSample(offset) ||
                (verifyViews && outputSample(offset + 1)))) {
                drain(*cache->scene);
                const auto name = std::to_string(update) + ".png";
                if (!saveResolve(*cache, "output-" + name))
                    ++run.failures;
                if (verifyViews && outputSample(offset) && !saveResolve(*cache, "middle-" + name, true))
                    ++run.failures;
            }
            if (!run.done(update - cache->recording) || cache->phase == Cache::Phase::Drawing ||
                (run.direct && run.outputs < run.submitted))
                return;
            Completions gpu{};
            if (!displayProbe)
                gpu = drain(*cache->scene);
            if (checkRestore) {
                if (run.historyLive)
                    ++run.failures;
                // Preserve the ordinary fixed pair. For an extended blur
                // interval, allow three updates for reference presentation.
                restoreCapture = std::max(firstCapture + 224, update + 3);
                if (!displayProbe && !saveResolve(*cache, "resolved.png"))
                    ++run.failures;
                if (run.isolated)
                    cache->clearPending();
            }
            auto report = [run, update, first = cache->recording, target = cache->target,
                           actorMisses = cache->actorMisses, particleMisses = cache->particleMisses,
                           meshMisses = cache->meshMisses, restore = restoreCapture,
                           bridged = cache->stats.submitted - run.submissionsAtStart](Completions gpu) {
                if (run.direct)
                    std::fprintf(stderr, "[eagl-output] outputs=%u copies=%u tokens=%u finishes=%u bursts=%llu published=%u registered=%u\n",
                                 run.outputs, run.copiesRequested, run.tokens, run.finishes, (unsigned long long)run.bursts,
                                 gpu.published, run.registered);
                std::fprintf(stderr, "[eagl-stream] first=%u end=%u begun=%u submitted=%u failures=%u "
                             "draws=%u triangles=%u reused=%u hits=%u skipped=%u differences=%u "
                             "actors=%u hud=%u quads=%u fast_quads=%u actor_misses=%u particle_misses=%u "
                             "immediate_misses=%u mesh_misses=%u completed=%u failed=%u "
                             "copies=%u blends=%u levels=%u comparisons=%u restore=%u "
                             "isolated=%u lists=%u primitives=%u vertices=%u bridged=%u "
                             "views=%u moving=%u paired=%u timed=%u total_us=%llu peak_us=%u over_budget=%u width=%u height=%u samples=%u\n",
                             first, update, run.begun, run.submitted, run.failures,
                             run.draws, run.triangles, run.reused, run.hits, run.skipped, run.differences,
                             run.actors, run.hud, run.quads, run.fastQuads, actorMisses, particleMisses,
                             run.immediateMisses, meshMisses, gpu.completed, gpu.failed,
                             run.copies, run.blends, run.levels, run.comparisons, restore,
                             unsigned(run.isolated), run.lists, run.primitives, run.vertices,
                             bridged, run.views, run.moving, run.paired,
                             gpu.timed, static_cast<unsigned long long>(gpu.totalUs), gpu.peakUs,
                             gpu.overBudget, target.width, target.height, target.samples);
            };
            if (displayProbe) {
                // The VI already owns the final output texture on the same
                // queue. Retire its producer independently. Capture counts
                // by value so the worker never touches the next frame.
                retiring = std::async(std::launch::async,
                    [scene = std::move(cache->scene), report]() mutable {
                        report(drain(*scene));
                        scene.reset();
                    });
            } else {
                report(gpu);
            }
            run = {};
            cache->phase = Cache::Phase::Idle;
            cache->recording = 0;
            cache->scene.reset();
            return;
        }
        if (cache->phase == Cache::Phase::Ready) {
            cache->phase = Cache::Phase::Idle;
            const auto tick = std::exchange(cache->recording, 0u);
            const auto [w, h, samples, trueColor] = cache->target;
            std::vector<uint32_t> pixels(w * h);
            SceneStats stats;
            const auto path = captureDirectory / ("scene-" + std::to_string(tick) + ".png");
            const bool ok = finish(*cache->scene, stats, pixels) &&
                Common::ConvertRGBAToRGBAndSavePNG(path.string(),
                    reinterpret_cast<const uint8_t *>(pixels.data()), w, h, w * 4, 2);
            std::fprintf(stderr, "[eagl-scene] update=%u draws=%u skipped=%u triangles=%u "
                         "meshes=%u reused=%u uploads=%u hits=%u levels=%u differences=%u "
                         "width=%u height=%u samples=%u saved=%d clears=%u actors=%u actor_misses=%u "
                         "quads=%u particle_misses=%u "
                         "colors=%u arrays=%u hud=%u glyphs=%u immediate_misses=%u mesh_misses=%u "
                         "unclaimed=%u static_draws=%u fast_quads=%u replay_draws=%u changed_rgb=%u general_us=%u optimized_us=%u\n",
                         tick, stats.draws, stats.skipped,
                         stats.triangles, stats.meshes, stats.reused, stats.uploads, stats.hits,
                         stats.levels, stats.differences, w, h, samples, ok, stats.clears,
                         stats.actors, cache->actorMisses, stats.quads, cache->particleMisses,
                         stats.colors, stats.arrays, stats.hud, stats.glyphs, stats.immediateMisses,
                         cache->meshMisses, cache->audit.differences(), cache->staticDraws, stats.fastQuads,
                         stats.replayDraws, stats.changedRGB,
                         stats.generalUs, stats.optimizedUs);
        }
        const bool stream = continuous && offset == lead;
        const bool prepare = displayProbe && update == firstCapture;
        if ((!request && !stream && !prepare) || cache->phase != Cache::Phase::Idle)
            return;
        // Bounded diagnostics compare the raw resolve to a display-size
        // screenshot without resampling. Continuous play uses liveSurface.
        const auto ratio = enhanced::play::ratios[std::clamp(desktop.activeAspect.load(), 0, 3)];
        const unsigned h = 448 * desktop.scale;
        const Surface size{(h * ratio.w + ratio.h / 2) / ratio.h, h, unsigned(desktop.activeSamples),
                           g_ActiveConfig.bForceTrueColor};
        if (prepare) {
            preparing = size;
            prepared = std::async(std::launch::async, prepareDisplay, size);
            return;
        }
        if (stream || !cache->scene || cache->target != size) {
            cache->target = size;
            if (displayProbe && prepared.valid() && preparing == size) {
                cache->scene = prepared.get();
                if (cache->scene)
                    std::fprintf(stderr, "[eagl-display] prepared=1 update=%u\n", update);
            } else {
                cache->scene = makeScene(size, stream && isolated ? nullptr : compareLevel,
                                         stream ? Output::Private : Output::CompareRGB);
            }
        }
        if (cache->scene) {
            run.active = stream;
            run.window = window;
            run.isolated = stream && isolated;
            run.checkRestore = stream && checkRestore;
            run.verifyViews = stream && verifyViews;
            if (stream && direct) {
                run.direct = canScanOut() && attachQueue(*cache->scene, outputQueue());
                if (!run.direct)
                    ++run.failures;
            }
            run.submissionsAtStart = cache->stats.submitted;
            cache->audit = {};
            cache->staticDraws = 0;
            cache->meshMisses = cache->particleMisses = cache->actorMisses = 0;
            cache->recording = update;
            cache->phase = Cache::Phase::Waiting;
        }
    }

    void record(const enhanced::Session &desktop, Core::System &system,
                moderngekko::Runtime &runtime, uint64_t wall, uint64_t cpu) {
        const auto metal = enhanced::perf::activity();
        const auto update = desktop.logical.load();
        const auto previous = std::exchange(lastUpdate, update);
        // The next full EAGL scene leads the displayed game image. Capture
        // the request and a fixed two-update follow-up on both replay paths.
        const bool sampling = desktop.profiling && firstCapture && update != previous;
        const auto offset = update - firstCapture;
        const bool capture = sampling && !displayProbe && offset <= 120 && offset % 60 == 0;
        const bool followUp = sampling && offset <= 122 && offset % 60 == 2;
        if (sampling || enhanced::eagl::directPlay())
            sampleScene(desktop, update, capture);
        const unsigned restore = enhanced::eagl::mode() == enhanced::eagl::Mode::Off ?
                                 firstCapture + 224 : restoreCapture;
        const bool restored = sampling && checkRestore && restore && (update == restore || update == restore + 2);
        const bool output = sampling && checkRestore && outputSample(offset);
        if (!displayProbe && (capture || followUp || restored || output) && g_frame_dumper) {
            const auto name = "frame-" + std::to_string(update) + ".png";
            g_frame_dumper->SaveScreenshot((captureDirectory / name).string());
        }
        if (!update) {
            history.reset();
            return;
        }
        const auto stats = runtime.GetDiagnosticsSnapshot();
        const auto ticks = system.GetCoreTiming().GetTicks();
        const auto before = std::exchange(lastTicks, ticks);
        const auto underruns = std::exchange(lastUnderruns, stats.dma_underruns);
        if (!previous || update < previous || update > previous + 2 || ticks < before ||
            stats.dma_underruns < underruns) {
            history.reset();
            return;
        }
        const auto progress = enhanced::play::Memory{system.GetMemory().GetRAM()}.progress();
        const auto guest =
            (ticks - before) * 1000000 / system.GetSystemTimers().GetTicksPerSecond();
        enhanced::perf::Frame f{update,
                                progress.mission,
                                progress.level,
                                wall,
                                cpu,
                                guest,
                                stats.dma_underruns - underruns,
                                metal,
                                stats.draw_calls,
                                desktop.width.load(),
                                unsigned(desktop.activeSamples.load()),
                                unsigned(system.GetCoreTiming().GetOverclock() * 100),
                                unsigned(desktop.activeAspect.load()),
                                unsigned(desktop.fov.load())};
        if (history.add(f))
            writer.submit(history);
        if (desktop.profiling)
            std::fprintf(stderr,
                         "[timing] update=%u wall=%llu cpu=%llu guest=%llu wait=%llu drawable=%llu "
                         "compile=%llu gpu=%llu builds=%llu draws=%u\n",
                         update, f.wall, f.cpu, f.guest, metal.waits, metal.drawable, metal.compile,
                         metal.gpu, metal.builds, f.draws);
    }
};

int run(const std::vector<fs::path> &discs, const Options &options) {
    fs::create_directories(options.support);
    enhanced::Session desktop;
    enhanced::dispatch::enabled = options.enhanced && !std::getenv("RISING_SUN_STATIC_ONLY");
    enhanced::native::enabled = enhanced::dispatch::enabled && !std::getenv("RISING_SUN_NO_NATIVE_OPT");
    enhanced::perf::enabled = options.enhanced;
    desktop.testing = options.smoke_seconds != 0;
    desktop.benchmark = desktop.testing && std::getenv("RISING_SUN_BENCH");
    desktop.replay = desktop.benchmark && std::getenv("RISING_SUN_DECK_STATE");
    if (options.enhanced) {
        desktop.featureTest = desktop.replay && std::getenv("RISING_SUN_FEATURE_TEST");
        desktop.menuTest = desktop.benchmark && std::getenv("RISING_SUN_MENU_TEST") &&
                           std::getenv("RISING_SUN_TEST_DIR");
        desktop.profiling =
            desktop.replay && !desktop.featureTest && std::getenv("RISING_SUN_PROFILE");
        if (desktop.profiling) {
            if (const auto *track = std::getenv("RISING_SUN_FIELD_REPLAY"))
                desktop.fieldReplay = track;
            if (const auto *start = std::getenv("RISING_SUN_ACTION_START"))
                desktop.actionStart = std::strtoul(start, nullptr, 10);
            desktop.sustainedFire = desktop.actionStart && std::getenv("RISING_SUN_HOLD_FIRE");
            desktop.campaignTrace = desktop.sustainedFire || !desktop.fieldReplay.empty();
        }
        desktop.states = options.support / "StateSaves";
        fs::create_directories(desktop.states);
        enhanced::saves::enabled = true;
        if (discs.size() == 2)
            enhanced::saves::discs.images = {discs[0].string(), discs[1].string()};
        for (const char *name : {"Card A", "Card B"})
            if (auto restored = enhanced::saves::recover(options.support / "GC/USA" / name))
                std::fprintf(stderr, "[enhanced] recovered %d card files\n", restored);
        enhanced::configure(desktop);
        if (desktop.profiling) {
            if (const auto *mode = std::getenv("RISING_SUN_NATIVE60");
                mode && std::string_view(mode) == "1" && desktop.timing == enhanced::Timing::Performance)
                desktop.timing = enhanced::Timing::Native60;
            if (const auto *ratio = std::getenv("RISING_SUN_CAMPAIGN_RATIO")) {
                desktop.campaignTrace = true;
                desktop.requestedAspect = desktop.aspect = std::clamp(std::atoi(ratio), 0, 3);
                if (const auto *seed = std::getenv("RISING_SUN_CAMPAIGN_SEED"))
                    desktop.campaignSeed = std::strtoul(seed, nullptr, 10);
            }
        }
        enhanced::native::engine::enabled = !std::getenv("RISING_SUN_NO_NATIVE_ENGINE");
        enhanced::native::engine::measure = std::getenv("RISING_SUN_ENGINE_STATS") != nullptr;
        enhanced::native::engine::counters = {};
        enhanced::scoring::counters = {};
        enhanced::scoring::enabled = !std::getenv("RISING_SUN_ORIGINAL_HIT_CREDIT");
        enhanced::behavior::counters = {};
        enhanced::behavior::gunfireEnabled = !std::getenv("RISING_SUN_ORIGINAL_GUNFIRE");
        enhanced::behavior::hearingEnabled = !std::getenv("RISING_SUN_ORIGINAL_HEARING");
        enhanced::behavior::gunnerEnabled = !std::getenv("RISING_SUN_ORIGINAL_GUNNER");
        enhanced::behavior::zonesEnabled = !std::getenv("RISING_SUN_ORIGINAL_ZONES");
        enhanced::behavior::tankArrivalEnabled = !std::getenv("RISING_SUN_ORIGINAL_TANK_ARRIVAL");
        enhanced::behavior::tankAimEnabled = !std::getenv("RISING_SUN_ORIGINAL_TANK_AIM");
        enhanced::progression::counters = {};
        enhanced::progression::gatesEnabled = !std::getenv("RISING_SUN_ORIGINAL_GATES");
        enhanced::progression::escortEnabled = !std::getenv("RISING_SUN_ORIGINAL_ESCORT");
        enhanced::progression::doorsEnabled = !std::getenv("RISING_SUN_ORIGINAL_KITCHEN");
        enhanced::progression::fireEnabled = !std::getenv("RISING_SUN_ORIGINAL_COOK");
        enhanced::progression::interrogationEnabled = !std::getenv("RISING_SUN_ORIGINAL_INTERROGATION");
        enhanced::probes::counters = {};
        enhanced::prop_projectiles::counters = {};
        enhanced::props::movementCounters = {};
        enhanced::probes::flights = {};
        enhanced::probes::enabled = !std::getenv("RISING_SUN_ORIGINAL_PROBES");
        enhanced::cover::counters = {};
        enhanced::cover::enabled = !std::getenv("RISING_SUN_ORIGINAL_COVER_CLEARANCE");
        enhanced::companions::squad = {};
        enhanced::companions::counters = {};
        enhanced::companions::retryEnabled = !std::getenv("RISING_SUN_ORIGINAL_BUMP");
        enhanced::companions::yieldEnabled = !std::getenv("RISING_SUN_ORIGINAL_AIM_YIELD");
        enhanced::companions::followEnabled = !std::getenv("RISING_SUN_ORIGINAL_FOLLOW");
        enhanced::navigation::counters = {};
        enhanced::navigation::retreatEnabled = !std::getenv("RISING_SUN_ORIGINAL_RETREAT");
        enhanced::navigation::recoveryEnabled = !std::getenv("RISING_SUN_ORIGINAL_RECOVERY");
        enhanced::navigation::groundRecoveryEnabled = !std::getenv("RISING_SUN_ORIGINAL_GROUND_RECOVERY");
        enhanced::navigation::routesEnabled = !std::getenv("RISING_SUN_ORIGINAL_ROUTES");
        enhanced::play::session = &desktop;
    }
    moderngekko::RuntimeConfig config;
    config.game_root = options.temporary;
    config.disc_image = desktop.replay && options.enhanced && std::getenv("RISING_SUN_SECOND_DISC")
                            ? discs.at(1)
                            : discs.front();
    config.user_directory = options.support;
    config.module = moderngekko::ModuleSource::DynamicPath(options.resources.parent_path() /
                                                           "Frameworks/gGR8E69_recomp.dylib");
    config.window_title = options.enhanced ? "Rising Sun Enhanced" : "Rising Sun Classic";
    config.show_fps_in_title = false;
    config.graphics.backend = "Metal";
    config.graphics.internal_resolution_scale = options.enhanced ? desktop.scale.load() : 1;
    config.graphics.aspect_ratio_mode = 0;
    config.log_callback = log_message;
    auto created = moderngekko::Runtime::Create(std::move(config));
    if (!created)
        throw std::runtime_error(created.error->message);
    install_menu(discs);
    // The verified DVD ELF's SelectThread polls the empty run queue here.
    // Let CoreTiming advance to the next event while no guest thread can run.
    Config::SetBase(Config::MAIN_STATICRECOMP_IDLE_PC, 0x8025a250u);
    // Draw with general shaders while Metal builds specialized pipelines.
    // Enhanced prepares known pipelines before the first frame.
    // In isolated image comparisons, a pipeline finishing one frame
    // earlier can change the reference itself. Use the specialized shader
    // from the first draw on both sides. Timed replays keep normal behavior.
    const bool compareFrames = options.enhanced && desktop.profiling &&
                               std::getenv("RISING_SUN_CAPTURE_UPDATE");
    Config::SetBase(Config::GFX_SHADER_COMPILATION_MODE,
                    compareFrames ? ShaderCompilationMode::Synchronous :
                                    ShaderCompilationMode::AsynchronousUberShaders);
    if (compareFrames)
        std::fprintf(stderr, "[capture] synchronous pipelines\n");
    Config::SetBase(Config::GFX_SHADER_COMPILER_THREADS, 3);
    Config::SetBase(Config::GFX_WAIT_FOR_SHADERS_BEFORE_STARTING, options.enhanced);
    if (desktop.testing && options.enhanced &&
        (std::getenv("RISING_SUN_OFFSCREEN") || std::getenv("RISING_SUN_TEST_MUTE"))) {
        Config::SetCurrent(Config::MAIN_AUDIO_MUTED, true);
        std::fprintf(stderr, "[test-audio] muted=%u\n", unsigned(Config::Get(Config::MAIN_AUDIO_MUTED)));
    }
    Config::SetBase(Config::MAIN_AUTO_DISC_CHANGE, options.enhanced && enhanced::saves::discs.available());
    Config::SetBase(Config::MAIN_OVERCLOCK_ENABLE, false);
    Config::SetBase(Config::MAIN_EMULATION_SPEED, 1.0f);
    Config::SetBase(Config::GFX_WIDESCREEN_HACK, false);
    Config::SetBase(Config::GFX_MSAA, 1u);
    Config::SetBase(Config::GFX_SSAA, false);
    std::unique_ptr<Monitor> monitor;
    if (options.enhanced)
        monitor = std::make_unique<Monitor>(options.support / "Performance");
    Common::EventHook field, frame, priority;
    if (options.enhanced) {
        // StaticRecomp forces both fastmem modes off in JitBase::RefreshConfig.
        // Match those effective values so unrelated display and timing changes
        // do not make DoesConfigNeedRefresh invalidate both CPU caches.
        Config::SetBase(Config::MAIN_FASTMEM, false);
        Config::SetBase(Config::MAIN_PAGE_TABLE_FASTMEM, false);
        Config::SetBase(Config::MAIN_SYNC_GPU_OVERCLOCK, 1.f);
        enhanced::setDisplay(desktop);
        connect_input(desktop);
        // On macOS the runtime draws and executes the game on the same
        // thread. A visible window still needs timely frames without
        // keyboard focus. Drop the request when the game is occluded.
        priority = GetVideoEvents().before_frame_event.Register(
            [&desktop, normal = QOS_CLASS_UNSPECIFIED, drawing = false]() mutable {
                const bool visible = desktop.visible.load();
                if (visible == drawing)
                    return;
                if (visible)
                    normal = qos_class_self();
                const auto target =
                    visible ? QOS_CLASS_USER_INTERACTIVE
                            : (normal == QOS_CLASS_UNSPECIFIED ? QOS_CLASS_DEFAULT : normal);
                const int result = pthread_set_qos_class_self_np(target, 0);
                if (desktop.testing)
                    std::fprintf(stderr,
                                 "[scheduling] visible=%d previous=%d active=%d status=%d\n",
                                 visible, int(normal), int(qos_class_self()), result);
                drawing = visible;
            });
        // The CPU owns guest state. Keep presentation in the original aspect
        // outside single-player missions, including the front end and movies.
        {
            field = GetVideoEvents().vi_end_field_event.Register([&desktop, aspect = 0, menuFields = 0u,
                    weapons = enhanced::native60::WeaponClock{},
                    death = enhanced::native60::DeathHandoff{},
                    prime = enhanced::eagl::directPlay(), current = enhanced::Budget{1, 1}]() mutable {
                // Start on the CPU thread during boot. The first eligible
                // BeginFrame still checks the target and qualifies two scenes.
                if (prime) {
                    prime = false;
                    const auto size = enhanced::eagl::liveSurface(desktop, g_ActiveConfig.iMultisamples,
                                                                  g_ActiveConfig.bForceTrueColor);
                    enhanced::eagl::livePreparation().start(size);
                }
                auto &system = Core::System::GetInstance();
                desktop.ready = g_static_recomp_core && g_static_recomp_core->IsModuleActive();
                auto play = desktop.ready ? play_state(system) : PlayState{};
                desktop.logical = play.mission ? play.logical : 0;
                enhanced::play::Memory mem{system.GetMemory().GetRAM()};
                const auto player = (play.mission || play.paused) ? mem.player() : 0;
                const bool view = player && !mem.letterboxed(player);
                const bool wasPaused = desktop.pausedView;
                desktop.pausedView = play.paused && view;
                const bool wasShell = desktop.shell.exchange(play.shell != 0);
                desktop.startMenu = desktop.pausedView;
                desktop.promptAction = play.mission && player ? enhanced::presentation::promptAction(mem)
                                                               : enhanced::Unbound;
                if (wasPaused || wasShell || play.shell || desktop.pausedView) {
                    auto page = enhanced::menu::read(mem, play.shell != 0, desktop.pausedView);
                    if (desktop.menuTest && (play.shell || desktop.pausedView) && !(menuFields++ % 30))
                        traceMenu(mem);
                    std::lock_guard lock(desktop.mutex);
                    if (wasPaused != desktop.pausedView || wasShell != (play.shell != 0))
                        desktop.input.releaseMouse();
                    if (desktop.menuTest && (page.screen != desktop.menus.page.screen ||
                                             page.selected != desktop.menus.page.selected))
                        std::fprintf(stderr, "[pointer] screen=%d selected=%d\n",
                                     int(page.screen), page.selected);
                    desktop.menus.field(page);
                }
                desktop.canSave = desktop.ready && mem.ram &&
                    enhanced::play::saveEligible(play, view, mem.inMenu());
                // A missed retrace costs the original game an extra 16.7 ms.
                // Allow more guest work between retraces only in single player.
                // Keep the video rate, real-time throttle and time base unchanged.
                const auto target = enhanced::budget(desktop.timing, view, enhanced::dispatch::active);
                if (target.graphics != current.graphics)
                    Config::SetCurrent(Config::MAIN_SYNC_GPU_OVERCLOCK, target.graphics);
                if (target.cpu != current.cpu) {
                    if (target.cpu != 1)
                        Config::SetCurrent(Config::MAIN_OVERCLOCK, target.cpu);
                    Config::SetCurrent(Config::MAIN_OVERCLOCK_ENABLE, target.cpu != 1);
                }
                current = target;
                desktop.single = play.mission && player;
                const bool handoff = death.hold(mem, player, desktop.restoreEpoch);
                desktop.native60Active = !handoff && enhanced::dispatch::active &&
                    enhanced::native60::eligible(desktop, mem, player, enhanced::eagl::directPlay());
                if (desktop.native60Active)
                    weapons.update(mem, player, play.logical, desktop.restoreEpoch);
                else
                    weapons = {};
                if (!desktop.fieldReplay.empty() && mem.ram && (desktop.single || desktop.testField)) {
                    enhanced::native60::record(desktop, mem, play.logical,
                                                clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000);
                    enhanced::native60::flow::record(desktop, mem);
                }
                enhanced::presentation::panel = desktop.single ? enhanced::presentation::popup(mem)
                                                               : enhanced::presentation::Panel{};
                enhanced::presentation::dialogue = desktop.single && view
                    ? enhanced::presentation::subtitle(mem) : enhanced::presentation::Subtitle{};
                const bool foot = play.mission && mem.onFoot(player);
                {
                    std::lock_guard lock(desktop.mutex);
                    desktop.input.observe(player ? mem.playerButtons() : enhanced::PlayerButtons{},
                                          foot, foot && (mem.pathFlags(player) & 0x400000));
                    if (desktop.onFoot.exchange(foot) != foot)
                        desktop.input.dx = desktop.input.dy = desktop.input.mx = desktop.input.my = 0;
                }
                const int next = view ? desktop.requestedAspect.load() : 0;
                if (next != aspect) {
                    const auto ratio = enhanced::play::ratios[next];
                    Config::SetBase(Config::GFX_CUSTOM_ASPECT_RATIO_WIDTH, ratio.w);
                    Config::SetBase(Config::GFX_CUSTOM_ASPECT_RATIO_HEIGHT, ratio.h);
                    Config::SetBase(Config::GFX_ASPECT_RATIO,
                                    next ? AspectMode::CustomStretch : AspectMode::ForceStandard);
                    desktop.activeAspect = next;
                    desktop.wide = next != 0;
                    aspect = next;
                }
                if (desktop.featureTest && wasPaused != desktop.pausedView)
                    std::fprintf(stderr, "[menu] paused=%d ratio=%d foot=%d playing=%d\n",
                                 desktop.pausedView, aspect, foot, desktop.logical.load() != 0);
                if (!play.mission || !desktop.benchmark)
                    return;
                // Check the game's own port 1 PADStatus after PADClamp, in
                // addition to checking that each host device supplied input.
                const auto *pad = system.GetMemory().GetRAM() + 0x40f398;
                if (pad[10])
                    return;
                const auto n = play.logical;
                if (desktop.profiling && desktop.actionStart) {
                    const auto expected = enhanced::campaign::controls(n, desktop.actionStart,
                                                                         desktop.campaignSeed, desktop.sustainedFire);
                    unsigned evidence = 0;
                    if (expected.y && s8(pad[3]) > 0)
                        evidence |= 1;
                    if (expected.cx && s8(pad[4]) > 0)
                        evidence |= 2;
                    if (expected.buttons[enhanced::RightTrigger] && pad[7] > 0)
                        evidence |= 4;
                    desktop.actionEvidence.fetch_or(evidence);
                }
                unsigned bits = 0;
                if (n >= 270 && n < 355 && s8(pad[3]) > 0)
                    bits |= 1;
                if (n >= 370 && n < 389 && s8(pad[2]) < 0)
                    bits |= 2;
                if (n >= 400 && n < 430 && pad[7] > 0)
                    bits |= 4;
                if (n >= 450 && n < 600 && s8(pad[4]) > 0)
                    bits |= 8;
                if (n >= 610 && n < 650 && pad[6] > 0 && pad[6] < 255)
                    bits |= 16;
                if (n >= 690 && n < 840 && s8(pad[4]) < 0)
                    bits |= 32;
                desktop.gameInput.fetch_or(bits);
            });
            frame = GetVideoEvents().after_frame_event.Register(
                [&desktop, &monitor, &created, previous = std::chrono::steady_clock::now(),
                 lastCPU = uint64_t{0}](Core::System &system) mutable {
                    const auto now = std::chrono::steady_clock::now();
                    const auto gap =
                        std::chrono::duration_cast<std::chrono::milliseconds>(now - previous)
                            .count();
                    const auto cpuTime = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
                    const auto wall =
                        std::chrono::duration_cast<std::chrono::microseconds>(now - previous)
                            .count();
                    const auto cpu = (cpuTime - lastCPU) / 1000;
                    if (enhanced::perf::resumed.exchange(false)) {
                        monitor->lastUpdate = 0;
                        previous = now;
                        lastCPU = cpuTime;
                        enhanced::perf::activity();
                        return;
                    }
                    desktop.frameTenths = wall / 100;
                    previous = now;
                    if (lastCPU)
                        desktop.cpuTenths = (cpuTime - lastCPU) / 100000;
                    if (gap >= 50 && desktop.logical)
                        ++desktop.hitches;
                    if (desktop.benchmark && gap >= 50 && desktop.logical.load())
                        std::fprintf(stderr, "[pacing] update=%u gap=%lldms cpu=%.2fms\n",
                                     desktop.logical.load(), static_cast<long long>(gap),
                                     (cpuTime - lastCPU) / 1e6);
                    lastCPU = cpuTime;
                    auto &metrics = system.GetPerfMetrics();
                    desktop.width = metrics.GetEFBWidth();
                    const double speed = metrics.GetSpeed();
                    desktop.speed = speed >= 0 && speed < 100 ? int(speed * 100 + 0.5) : 0;
                    desktop.activeSamples = g_ActiveConfig.iMultisamples;
                    desktop.counter = g_ActiveConfig.bShowFPS;
                    monitor->record(desktop, system, *created.runtime, wall, cpu);
                    const double fps = metrics.GetFPS();
                    desktop.fpsTenths = fps >= 0 && fps < 1000 ? int(fps * 10 + 0.5) : 0;
                });
        }
        enhanced::install(desktop);
    }
    std::fprintf(stderr, "[%s] Metal %dx 4:3, %s audio, %zu disc(s)\n",
                 options.enhanced ? "enhanced" : "classic", options.enhanced ? desktop.scale.load() : 1,
                 created.runtime->GetConfig().audio.backend.c_str(), discs.size());
    Probe probe;
    if (options.smoke_seconds)
        probe.start(*created.runtime, options.smoke_seconds, options.enhanced ? &desktop : nullptr);
    const auto result = created.runtime->Run();
    probe.stop();
    if (options.enhanced) {
        priority.reset();
        field.reset();
        frame.reset();
        Pad::GetConfig()->GetController(0)->ClearInputOverrideFunction();
        enhanced::shutdown();
        if (desktop.profiling) {
            const auto &score = enhanced::scoring::counters;
            std::fprintf(stderr, "[scoring] shells=%u contacts=%u restored=%u suppressed=%u untracked=%u\n",
                         score.shells, score.contacts, score.restored, score.suppressed, score.untracked);
            const auto &behavior = enhanced::behavior::counters;
            std::fprintf(stderr, "[behavior] snapshots=%u fallbacks=%u staleSources=%u "
                                 "distances=%u overlaps=%u tankAims=%u gunfire=%u tankArrivals=%u\n",
                         behavior.snapshots, behavior.fallbacks, behavior.staleSources,
                         behavior.distances, behavior.overlaps, behavior.tankAims, behavior.gunfire,
                         behavior.tankArrivals);
            const auto &mission = enhanced::progression::counters;
            std::fprintf(stderr, "[progression] duplicates=%u gates=%u resumes=%u grazes=%u tracks=%u "
                                 "doors=%u interrogation=%u\n",
                         mission.duplicates, mission.gates, mission.resumes, mission.grazes,
                         mission.tracks, mission.doors, mission.interruptions);
            const auto &squad = enhanced::companions::counters;
            std::fprintf(stderr, "[companions] expired=%u retries=%u checks=%u yields=%u steps=%u hazards=%u "
                                 "braked=%u coverZones=%u investigations=%u pursuits=%u advances=%u "
                                 "yieldStarts=%u yieldMoves=%u yieldClears=%u yieldTimeouts=%u yieldRetries=%u\n",
                         squad.expired, squad.retries, squad.checks, squad.yields, squad.steps, mission.hazards,
                         squad.braked, squad.coverZones, squad.investigations, squad.pursuits, squad.advances,
                         squad.yieldStarts, squad.yieldMoves, squad.yieldClears, squad.yieldTimeouts, squad.yieldRetries);
            const auto &movement = enhanced::props::movementCounters;
            std::fprintf(stderr, "[prop-movement] clear=%u contacts=%u\n", movement.clear, movement.contact);
            const auto &shots = enhanced::prop_projectiles::counters;
            std::fprintf(stderr, "[prop-shots] checks=%u gaps=%u hits=%u\n", shots.checked, shots.gaps, shots.hits);
            std::fprintf(stderr, "[collision] lower=%u mixed=%u coverChecks=%u coverRejected=%u coverAlternatives=%u laneHolds=%u "
                                 "muzzleChecks=%u muzzles=%u hitChecks=%u blockedHits=%u\n",
                         enhanced::probes::counters.lower, enhanced::probes::counters.mixed,
                         enhanced::cover::counters.checked, enhanced::cover::counters.rejected,
                         enhanced::cover::counters.alternatives, enhanced::cover::counters.laneHolds,
                         enhanced::probes::counters.muzzleChecks, enhanced::probes::counters.muzzles,
                         enhanced::probes::counters.hitChecks, enhanced::probes::counters.blockedHits);
            const auto &ai = enhanced::navigation::counters;
            std::fprintf(stderr, "[navigation] walks=%u retreats=%u retries=%u crossings=%u groundSkips=%u\n",
                         ai.walks, ai.retreats, ai.retries, ai.crossings, ai.groundSkips);
        }
        if (enhanced::native::engine::measure) {
            const auto &n = enhanced::native::engine::counters;
            std::fprintf(stderr, "[native-engine] active=%u counts=%u ports=%u actions=%u devices=%u "
                                 "results=%u positions=%u delegated=%u returns=%u fallback=%u\n",
                         unsigned(enhanced::dispatch::active && enhanced::native::enabled &&
                                  enhanced::native::engine::enabled),
                         n.counts, n.ports, n.actions, n.devices, n.results, n.positions,
                         n.delegated, n.returns, n.fallback);
        }
        enhanced::play::session = nullptr;
        enhanced::saves::enabled = false;
    }
    const auto stats = created.runtime->GetDiagnosticsSnapshot();
    std::fprintf(stderr, "[%s] stopped frames=%llu draws=%u\n",
                 options.enhanced ? "enhanced" : "classic",
                 static_cast<unsigned long long>(stats.frame_count), stats.draw_calls);
    if (result.error)
        throw std::runtime_error(result.error->message);
    return options.smoke_seconds && !stats.frame_count ? 2 : 0;
}
} // namespace classic
