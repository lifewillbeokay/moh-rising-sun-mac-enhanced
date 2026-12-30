// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Saves.hpp"
#include "Core/HW/DVD/DVDInterface.h"
#include "Core/System.h"
#include "DiscIO/VolumeDisc.h"

namespace enhanced::saves {
// The app checked both executables at launch. Recheck the opened volume
// because the image can be removed or replaced during a session.
inline bool matches(const DiscIO::VolumeDisc &disc, unsigned number) {
    return (number == 1 || number == 2) && disc.GetGameID() == "GR8E69" &&
           disc.GetRevision() == 0 && disc.GetDiscNumber() == number - 1;
}

// Open before ejecting the old volume. The normal timed insertion consumes
// this handle on the CPU thread. Checkpoints are blocked during the swap.
inline std::unique_ptr<DiscIO::VolumeDisc> pendingDisc;
inline bool stageInsertion(const std::string &path) {
    const unsigned number = discs.number(path);
    if (!number)
        return false;
    auto volume = DiscIO::CreateDiscForCore(path);
    if (!volume || !matches(*volume, number))
        return false;
    pendingDisc = std::move(volume);
    return true;
}

// State loads run on the CPU thread, including while the settings UI owns
// the pause. Open the candidate first. Publish it only if deserialization
// succeeded, before the CPU can issue another DVD read.
class DiscRestore {
    std::unique_ptr<DiscIO::VolumeDisc> volume;

public:
    const char *prepare(const std::string &filename) {
        const auto required = stateDisc(filename);
        const unsigned mounted = mountedDisc;
        if (const auto *error = loadError(required, mounted, discs))
            return error;
        if (required == StateDisc::Legacy || unsigned(required) == mounted)
            return nullptr;
        volume = DiscIO::CreateDiscForCore(discs.images[unsigned(required) - 1]);
        if (!volume || !matches(*volume, unsigned(required)))
            return "Wrong or unreadable disc. Reopen with Option to select both discs.";
        return nullptr;
    }

    void commit(Core::System &system) {
        if (volume)
            system.GetDVDInterface().SetDisc(std::move(volume), std::nullopt);
    }
};
} // namespace enhanced::saves
