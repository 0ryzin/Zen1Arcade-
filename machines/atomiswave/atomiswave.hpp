// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sammy Atomiswave (Metal Slug 6) on Flycast's core (flyinghead/flycast,
// GPL-2.0-or-later for its own files; see THIRD_PARTY.md and docs/ATOMISWAVE.md),
// run inside Zen1's engine through the libretro interface: the core is a
// library (flycast_libretro.so, built from a pinned commit) that the engine
// loads; nothing else is started. Linux only for now (EGL + OpenGL ES 3).
#pragma once

#include "zen1/emu/games.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace zen1::atomiswave {
std::vector<emu::GameInfo> moduleGames();
std::vector<emu::RomFile> moduleRomFiles(const std::string& set);
std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error);
std::vector<std::string> moduleMissing(const std::string& set, const std::filesystem::path& gamesDir);
}  // namespace zen1::atomiswave
