// SPDX-License-Identifier: GPL-3.0-or-later
// Namco System 256 module entry points (see sys256_module.cpp).
#pragma once

#include "zen1/emu/games.hpp"
#include "zen1/emu/ps2.hpp"

#include <array>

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

// A PlayStation 2 disc image on the same core, with Play!'s built-in BIOS (no BIOS file needed).
// Memory cards and Play!'s settings go in <saves>/PS2.
std::unique_ptr<emu::Machine> createPs2Disc(const std::filesystem::path& image, const std::filesystem::path& saves,
                                            const std::array<emu::ps2::Profile, 2>& pads, std::string* error);
}  // namespace zen1::sys256
