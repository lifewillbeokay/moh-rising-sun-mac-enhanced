// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>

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
    if (::link(path.c_str(), damaged.c_str()) != 0 &&
        !(regular(damaged) && fs::equivalent(path, damaged, ec)))
        return false;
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
