// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where arcade high scores live, and how they are cleared. Everything is in
// Saves/HighScores/, apart from console saves (Saves/), save states and
// settings, so a reset can never touch those:
//
//   <set>.hi      the score table of a game whose board had no battery memory
//   <set>.nv      the board's own battery RAM or EEPROM (Neo Geo, CPS)
//   Atomiswave/   Flycast's flash and SRAM files
//   System256/    Play!'s arcade backup RAM
//
// <set> is the MAME set name, which Zen1 takes from the ROMs' contents: it
// does not change when a zip is renamed or moved.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace zen1::scores {

std::filesystem::path directory(const std::filesystem::path& savesDir);
std::filesystem::path tableFile(const std::filesystem::path& savesDir, const std::string& set);
std::filesystem::path memoryFile(const std::filesystem::path& savesDir, const std::string& set);

// Writes next to the file, flushes to disk, then renames over it: after a
// crash or power cut the file holds the old contents or the new, never half.
bool writeFileSafely(const std::filesystem::path& file, const std::vector<std::uint8_t>& data);

// A score table file carries its length and a checksum. A damaged one, or one
// of another size than the game's table, is set aside as <name>.damaged.
bool writeTable(const std::filesystem::path& file, const std::vector<std::uint8_t>& table);
std::optional<std::vector<std::uint8_t>> readTable(const std::filesystem::path& file, std::size_t size);

// Removes one game's high scores (and, for a battery-backed board, the
// settings kept in the same memory). true: nothing of them is left.
bool reset(const std::filesystem::path& savesDir, const std::string& set);
// Removes every game's.
bool resetAll(const std::filesystem::path& savesDir);

}  // namespace zen1::scores
