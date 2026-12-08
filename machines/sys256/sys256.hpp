// SPDX-License-Identifier: GPL-3.0-or-later
// Namco System 256 module entry points (see sys256_module.cpp).
#pragma once

#include "zen1/emu/games.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace zen1::sys256 {
std::vector<emu::GameInfo> moduleGames();
std::vector<emu::RomFile> moduleRomFiles(const std::string& set);
std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error);
std::vector<std::string> moduleMissing(const std::string& set, const std::filesystem::path& gamesDir);
}  // namespace zen1::sys256
