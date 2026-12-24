// SPDX-License-Identifier: GPL-3.0-or-later
#include "Classic.hpp"
#include "Worker.hpp"

#include <CommonCrypto/CommonDigest.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <thread>

#include "moderngekko/runtime.hpp"
#include "Common/Config/Config.h"
#include "Core/Config/GraphicsSettings.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/StaticRecompSettings.h"
#include "Core/Core.h"
#include "Core/CoreTiming.h"
#include "Core/HW/SystemTimers.h"
#include "Core/HW/Memmap.h"
#include "Common/Swap.h"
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

// Diagnostic input goes through the ordinary pad interface, only in an
// isolated test run. No write to game memory or mission state is required.
struct Probe {
    std::atomic<bool> finished{false};
    std::atomic<unsigned> button{0};
    std::thread thread;
    void start(moderngekko::Runtime &runtime, unsigned duration) {
        const bool press = std::getenv("RISING_SUN_PRESS") != nullptr;
        const bool bench = std::getenv("RISING_SUN_BENCH") != nullptr;
        const bool move = bench && std::getenv("RISING_SUN_WALK");
        const auto play = std::make_shared<std::atomic<unsigned>>(0);
        worker::enabled = !(bench && std::getenv("RISING_SUN_BASELINE"));
        if (press)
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
        thread = std::thread([this, &runtime, duration, press, bench, play] {
            const auto start = std::chrono::steady_clock::now();
            unsigned last = 0;
            while (!finished.load()) {
                std::this_thread::sleep_for(100ms);
                auto elapsed = std::chrono::steady_clock::now() - start;
                const auto sec = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
                const auto ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
                if (sec >= duration) {
                    runtime.RequestStop();
                    return;
                }
                if (press && sec >= 4)
                    button = bench ? (ms % 1000 < 220 ? 2 : 0)
                                   : (ms % 2000 < 250 ? (sec % 4 == 0 ? 1 : 2) : 0);
                if (last == sec)
                    continue;
                last = sec;
                Core::QueueHostJob([sec, &runtime, start, bench, play](Core::System &system) {
                    if (Core::GetState(system) != Core::State::Running)
                        return;
                    bool capture = false;
                    {
                        const Core::CPUThreadGuard guard(system);
                        const auto stats = runtime.GetDiagnosticsSnapshot();
                        capture = stats.frame_count && sec % (bench ? 10 : 3) == 0;
                        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                                            std::chrono::steady_clock::now() - start)
                                            .count();
                        // Read-only GR8E69 markers distinguish a live mission from an FMV,
                        // the shell and a paused scene. Only used in disposable test runs.
                        const auto *ram = system.GetMemory().GetRAM();
                        const auto word = [ram](u32 offset) {
                            return Common::swap32(ram + offset);
                        };
                        const u32 state = word(0x2c5208);
                        const u32 logical = word(0x2c526c);
                        const bool mission = !word(0x2f9ce4) && (state == 2 || state == 3) &&
                                             word(0x3e7554) && !word(0x2f8050) && !word(0x2f8058) &&
                                             !word(0x2c51f0) && logical > 3 && logical < 1000000;
                        if (bench)
                            play->store(mission ? (1 + logical / 30) : 0);
                        std::fprintf(
                            stderr,
                            "[probe] t=%lld pc=%08x active=%d frames=%llu draws=%u audio=%llu "
                            "us=%lld ticks=%llu hz=%u idle=%llu underruns=%llu "
                            "mission=%d logical=%u shell=%u state=%u\n",
                            static_cast<long long>(sec), system.GetPPCState().pc,
                            g_static_recomp_core && g_static_recomp_core->IsModuleActive(),
                            static_cast<unsigned long long>(stats.frame_count), stats.draw_calls,
                            static_cast<unsigned long long>(stats.audio_nonzero_frames),
                            static_cast<long long>(us),
                            static_cast<unsigned long long>(system.GetCoreTiming().GetTicks()),
                            system.GetSystemTimers().GetTicksPerSecond(),
                            static_cast<unsigned long long>(system.GetCoreTiming().GetIdleTicks()),
                            static_cast<unsigned long long>(stats.dma_underruns), mission, logical,
                            word(0x2f9ce4), state);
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

int run(const std::vector<fs::path> &discs, const Options &options) {
    fs::create_directories(options.support);
    moderngekko::RuntimeConfig config;
    config.game_root = options.temporary;
    config.disc_image = discs.front();
    config.user_directory = options.support;
    config.module = moderngekko::ModuleSource::DynamicPath(options.resources.parent_path() /
                                                           "Frameworks/gGR8E69_recomp.dylib");
    config.window_title = "Rising Sun Classic";
    config.show_fps_in_title = false;
    config.graphics.backend = "Metal";
    config.graphics.internal_resolution_scale = 1;
    config.graphics.aspect_ratio_mode = 0;
    config.log_callback = log_message;
    auto created = moderngekko::Runtime::Create(std::move(config));
    if (!created)
        throw std::runtime_error(created.error->message);
    install_menu(discs);
    // The verified DVD ELF's SelectThread polls the empty run queue here.
    // Let CoreTiming advance to the next event while no guest thread can run.
    Config::SetBase(Config::MAIN_STATICRECOMP_IDLE_PC, 0x8025a250u);
    // Use the general pipeline while Metal builds a specialized one. Never
    // skip a draw or wait for the full shader set before booting the disc.
    Config::SetBase(Config::GFX_SHADER_COMPILATION_MODE,
                    ShaderCompilationMode::AsynchronousUberShaders);
    Config::SetBase(Config::GFX_SHADER_COMPILER_THREADS, 3);
    Config::SetBase(Config::GFX_WAIT_FOR_SHADERS_BEFORE_STARTING, false);
    Config::SetBase(Config::MAIN_AUTO_DISC_CHANGE, false);
    Config::SetBase(Config::MAIN_OVERCLOCK_ENABLE, false);
    Config::SetBase(Config::MAIN_EMULATION_SPEED, 1.0f);
    Config::SetBase(Config::GFX_WIDESCREEN_HACK, false);
    Config::SetBase(Config::GFX_MSAA, 1u);
    Config::SetBase(Config::GFX_SSAA, false);
    std::fprintf(stderr, "[classic] Metal 1x 4:3, %s audio, %zu disc(s)\n",
                 created.runtime->GetConfig().audio.backend.c_str(), discs.size());
    Probe probe;
    if (options.smoke_seconds)
        probe.start(*created.runtime, options.smoke_seconds);
    const auto result = created.runtime->Run();
    probe.stop();
    const auto stats = created.runtime->GetDiagnosticsSnapshot();
    std::fprintf(stderr, "[classic] stopped frames=%llu draws=%u\n",
                 static_cast<unsigned long long>(stats.frame_count), stats.draw_calls);
    if (result.error)
        throw std::runtime_error(result.error->message);
    return options.smoke_seconds && !stats.frame_count ? 2 : 0;
}
} // namespace classic
