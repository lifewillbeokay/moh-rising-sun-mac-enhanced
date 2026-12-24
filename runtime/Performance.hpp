// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "MetalTiming.hpp"
#include <array>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

namespace enhanced::perf {
// AppKit can pause the host while the guest still reports active gameplay.
// The first frame on resume spans time spent in the overlay or out of focus.
inline std::atomic<bool> resumed{false};

struct Frame {
    unsigned update = 0, mission = 0, level = 0;
    uint64_t wall = 0, cpu = 0, guest = 0, underruns = 0;
    Activity metal{};
    unsigned draws = 0, width = 0, samples = 0, budget = 0, aspect = 0, fov = 0;
};

// One label for triage. The CSV retains overlapping costs and delayed GPU
// results. Compilation on a worker does not imply a stall on the game thread.
inline const char *signal(const Frame &f) {
    if (f.metal.compile >= 5000)
        return "shader";
    if (f.metal.waits >= 5000)
        return "metal-wait";
    if (f.metal.drawable >= 5000)
        return "drawable";
    if (f.guest > 41667 && f.wall <= f.guest + 3000)
        return "guest-retrace";
    if (f.cpu >= 30000)
        return "cpu";
    if (f.wall >= 41667)
        return "other-delay";
    return "normal";
}

struct History {
    std::array<Frame, 90> frames{};
    unsigned next = 0, count = 0, cooldown = 0;
    uint64_t window = 0;
    const Frame &ago(unsigned n) const {
        return frames[(next + frames.size() - 1 - n) % frames.size()];
    }
    void reset() { next = count = cooldown = window = 0; }
    bool add(const Frame &f) {
        if (!f.update) {
            reset();
            return false;
        }
        if (count &&
            (f.update < ago(0).update || f.mission != ago(0).mission || f.level != ago(0).level))
            reset();
        if (count >= 12)
            window -= ago(11).wall;
        window += f.wall;
        frames[next] = f;
        next = (next + 1) % frames.size();
        if (count < frames.size())
            ++count;
        if (cooldown) {
            --cooldown;
            return false;
        }
        if (f.wall < 100000 && !f.underruns && (count < 12 || window < 460000))
            return false;
        cooldown = 300;
        return true;
    }
};

// Single pending snapshot. A slow disk can drop a report, never block play.
// No RAM dumps, input stream, paths or screenshots are recorded.
class Writer {
    const std::filesystem::path directory;
    std::mutex mutex;
    std::condition_variable wake;
    History pending;
    bool stop = false;
    std::thread worker;

    void write(const History &report) const {
        namespace fs = std::filesystem;
        fs::create_directories(directory);
        fs::path file;
        for (int i = 0; i < 8; ++i) {
            auto candidate = directory / ("slow-" + std::to_string(i) + ".csv");
            if (!fs::exists(candidate)) {
                file = candidate;
                break;
            }
            if (file.empty() || fs::last_write_time(candidate) < fs::last_write_time(file))
                file = candidate;
        }
        std::ofstream out(file);
        out << "update,mission,level,wall_us,cpu_us,guest_us,underruns,wait_us,drawable_us,"
               "compile_us,gpu_completed_us,builds,draws,width,samples,budget_pct,aspect,fov,"
               "signal\n";
        for (unsigned i = report.count; i; --i) {
            const auto &f = report.ago(i - 1);
            out << f.update << ',' << f.mission << ',' << f.level << ',' << f.wall << ',' << f.cpu
                << ',' << f.guest << ',' << f.underruns << ',' << f.metal.waits << ','
                << f.metal.drawable << ',' << f.metal.compile << ',' << f.metal.gpu << ','
                << f.metal.builds << ',' << f.draws << ',' << f.width << ',' << f.samples << ','
                << f.budget << ',' << f.aspect << ',' << f.fov << ',' << signal(f) << '\n';
        }
    }
    void run() {
        for (;;) {
            std::unique_lock lock(mutex);
            wake.wait(lock, [this] { return stop || pending.count; });
            if (!pending.count)
                return;
            auto report = pending;
            pending.reset();
            lock.unlock();
            try {
                write(report);
            } catch (const std::filesystem::filesystem_error &) {
            }
        }
    }

  public:
    explicit Writer(const std::filesystem::path &path)
        : directory(path), worker([this] { run(); }) {}
    void submit(const History &report) {
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock || pending.count)
            return;
        pending = report;
        wake.notify_one();
    }
    ~Writer() {
        {
            std::lock_guard lock(mutex);
            stop = true;
        }
        wake.notify_one();
        worker.join();
    }
};
} // namespace enhanced::perf
