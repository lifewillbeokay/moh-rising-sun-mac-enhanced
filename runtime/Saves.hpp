// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

namespace enhanced::saves {
namespace fs = std::filesystem;
inline bool enabled = false;
constexpr int Slots = 5;
inline std::string slotName(int slot) {
    if (slot < 0 || slot > Slots)
        return {};
    return slot ? "GR8E69-slot-" + std::to_string(slot) + ".sav" : "GR8E69-quick.sav";
}
inline std::string localCardPath(const fs::path &active, const fs::path &saved) {
    const auto name = saved.filename();
    return name.extension() == ".gci" ? (active / name).string() : std::string{};
}
inline bool regular(const fs::path &file) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(file, ec));
}
// The two US discs share GR8E69. The runtime restores the drive's state,
// but leaves the mounted image alone. Zero denotes an empty or changing drive.
inline std::atomic<unsigned> mountedDisc{0};
constexpr size_t DiscOffset = 12; // StateHeaderLegacy::reserved2 in the pinned runtime.
inline std::array<char, 4> discTag(unsigned disc) {
    return {'R', 'S', 'D', char('0' + disc)};
}

enum class StateDisc { Invalid = -1, Legacy = 0, First = 1, Second = 2 };
inline StateDisc stateDisc(const fs::path &path) {
    std::error_code ec;
    if (!regular(path) || fs::file_size(path, ec) < 1024 || ec)
        return StateDisc::Invalid;
    std::array<char, DiscOffset + 4> header{};
    auto *file = std::fopen(path.c_str(), "rb");
    if (!file)
        return StateDisc::Invalid;
    const bool read = std::fread(header.data(), header.size(), 1, file) == 1;
    std::fclose(file);
    if (!read || std::memcmp(header.data(), "GR8E69", 6))
        return StateDisc::Invalid;
    const auto *tag = header.data() + DiscOffset;
    if (!std::memcmp(tag, discTag(1).data(), 4))
        return StateDisc::First;
    if (!std::memcmp(tag, discTag(2).data(), 4))
        return StateDisc::Second;
    return std::memcmp(tag, "RSD", 3) ? StateDisc::Legacy : StateDisc::Invalid;
}
// Frozen before boot. Paths are in disc-number order even when a replay
// starts on the second image. The DVD interface starts each list at index 0.
struct DiscPair {
    std::array<std::string, 2> images{};
    bool available() const {
        return !images[0].empty() && !images[1].empty() && images[0] != images[1];
    }
    std::vector<std::string> startingWith(unsigned disc) const {
        if (!available() || (disc != 1 && disc != 2))
            return {};
        return {images[disc - 1], images[2 - disc]};
    }
    unsigned number(const std::string &path) const {
        return available() ? (path == images[0] ? 1u : path == images[1] ? 2u : 0u) : 0u;
    }
};
inline DiscPair discs;

inline const char *loadError(StateDisc required, unsigned mounted, const DiscPair &pair = {}) {
    if (required < StateDisc::Legacy || required > StateDisc::Second)
        return "No usable Rising Sun state in this slot";
    if (mounted != 1 && mounted != 2)
        return "Wait for disc insertion before loading";
    if (required == StateDisc::Legacy || unsigned(required) == mounted)
        return nullptr;
    if (pair.available()) {
        std::error_code ec;
        if (fs::is_regular_file(pair.images[unsigned(required) - 1], ec))
            return nullptr;
        return "Disc image missing. Reopen with Option to select both discs.";
    }
    if (required == StateDisc::First)
        return "Insert Disc 1 before loading this state";
    return "Insert Disc 2 before loading this state";
}

inline bool validCard(const fs::path &path) {
    if (!regular(path))
        return false;
    std::array<unsigned char, 64> header{};
    auto *file = std::fopen(path.c_str(), "rb");
    if (!file)
        return false;
    const bool read = std::fread(header.data(), 1, header.size(), file) == header.size();
    std::fclose(file);
    const unsigned blocks = header[56] * 256u + header[57];
    std::error_code ec;
    return read && !std::memcmp(header.data(), "GR8E69", 6) && blocks && blocks <= 2043 &&
           fs::file_size(path, ec) == 64 + 8192 * blocks;
}

// Same-volume links keep the old generation in place until the final rename.
// Never follow an existing link or replace the last good backup with a short write.
inline bool publish(const fs::path &temp, const fs::path &path, bool card) {
    if (!regular(temp) || (card && !validCard(temp)))
        return false;
    std::error_code ec;
    auto status = fs::symlink_status(path, ec);
    if (status.type() != fs::file_type::not_found) {
        if (ec || !fs::is_regular_file(status) || (card && !validCard(path)))
            return false;
        const auto backup = path.string() + ".bak";
        if (!regular(backup) || !fs::equivalent(path, backup, ec)) {
            auto link = temp.string() + ".old";
            if (::link(path.c_str(), link.c_str()) != 0)
                return false;
            if (std::rename(link.c_str(), backup.c_str()) != 0) {
                ::unlink(link.c_str());
                return false;
            }
        }
    }
    return std::rename(temp.c_str(), path.c_str()) == 0;
}

template <class Write> bool writeCard(const fs::path &path, Write write, bool repairing = false) {
    auto temp = path.string() + ".XXXXXX";
    const auto fd = ::mkstemp(temp.data());
    if (fd < 0)
        return false;
    auto *file = ::fdopen(fd, "wb");
    bool ok = file && write(file) && !std::fflush(file) && !::fsync(fd);
    if (file)
        ok = !std::fclose(file) && ok;
    else
        ::close(fd);
    if (ok && (repairing ? (validCard(temp) && !std::rename(temp.c_str(), path.c_str()))
                         : publish(temp, path, true)))
        return true;
    ::unlink(temp.c_str());
    return false;
}

// Only repair structurally broken existing Rising Sun files. A missing file
// can mean the user deliberately deleted a profile. Keep that decision.
inline bool repair(const fs::path &path) {
    const auto backup = path.string() + ".bak";
    if (!regular(path) || validCard(path) || !validCard(backup))
        return false;
    auto damaged = path.string() + ".damaged";
    std::error_code ec;
    for (unsigned suffix = 0;; ++suffix) {
        const auto copy = suffix ? damaged + "." + std::to_string(suffix) : damaged;
        if (::link(path.c_str(), copy.c_str()) == 0)
            break;
        if (errno != EEXIST)
            return false;
        // A prior attempt may have archived this very file before failing.
        if (regular(copy) && fs::equivalent(path, copy, ec))
            break;
    }
    return writeCard(
        path,
        [&](FILE *out) {
            auto *in = std::fopen(backup.c_str(), "rb");
            if (!in)
                return false;
            std::array<unsigned char, 8192> block{};
            bool ok = true;
            while (auto n = std::fread(block.data(), 1, block.size(), in))
                if (std::fwrite(block.data(), 1, n, out) != n) {
                    ok = false;
                    break;
                }
            ok = ok && !std::ferror(in);
            std::fclose(in);
            return ok;
        },
        true);
}
inline int recover(const fs::path &dir) {
    std::error_code ec;
    int count = 0;
    if (!fs::is_directory(fs::symlink_status(dir, ec)))
        return 0;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const auto &p = it->path();
        if (p.extension() == ".gci" && p.filename().string().find("69-GR8E-") == 0 && repair(p))
            ++count;
    }
    return count;
}
} // namespace enhanced::saves
