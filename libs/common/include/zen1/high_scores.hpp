// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where high scores live, and how they are cleared. Everything is in
// Saves/HighScores/, apart from console saves (Saves/), save states and
// settings, so a reset can never touch those:
//
//   <set>.hi      the score table of a game whose board had no battery memory
//   <set>.factory that table as the game sets it up by itself (no scores in it)
//   <set>.nv      the board's own battery RAM or EEPROM (Neo Geo, CPS):
//                 scores AND operator settings
//   <set>.clean   a Neo Geo game's score block as the game first set it up
//   <set>.reset   the scores in <set>.nv are to be cleared at the next start
//   Atomiswave/   Flycast's flash and SRAM files
//
// A reset clears scores only: coinage, difficulty and the other operator
// settings in the same battery memory stay as they are.
//
// <set> is the MAME set name, which Zen1 takes from the ROMs' contents, or
// <system>-<crc> for a console cartridge: neither changes when a file is
// renamed or moved.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace zen1::scores {

std::filesystem::path directory(const std::filesystem::path& savesDir);
std::filesystem::path tableFile(const std::filesystem::path& savesDir, const std::string& set);   // <set>.hi
std::filesystem::path memoryFile(const std::filesystem::path& savesDir, const std::string& set);  // <set>.nv
std::filesystem::path cleanFile(const std::filesystem::path& savesDir, const std::string& set);   // <set>.clean
std::filesystem::path factoryFile(std::filesystem::path tableFile);  // <set>.hi -> <set>.factory
std::filesystem::path resetMark(const std::filesystem::path& savesDir, const std::string& set);   // <set>.reset
std::filesystem::path atomiswaveSram(const std::filesystem::path& savesDir, const std::string& set);

// Writes beside the file and renames: a crash or power cut leaves the old file or the new one, never half of one.
bool writeFileSafely(const std::filesystem::path& file, const std::vector<std::uint8_t>& data);
// Runs a write beside the game: waiting for a slow SD card would show as a stutter. One at a time; false: the last
// one is still running (try again later). finishBackground() waits for it.
bool inBackground(std::function<void()> work);
void finishBackground();
std::vector<std::uint8_t> readFile(const std::filesystem::path& file);  // empty when missing

struct Block {
    std::uint32_t address, length;
    bool operator==(const Block&) const = default;
};
// A saved score table. It says which memory it is, so a later Zen1 whose
// definition of the game changed can still use it.
struct Table {
    std::vector<Block> where;           // empty: written by the first version
    std::vector<std::uint8_t> scores;   // the blocks, one after the other
    std::vector<std::uint8_t> factory;  // the same memory as the game itself set it up ("" = not known)
};
// The previous file is kept as <file>.bak.
bool writeTable(const std::filesystem::path& file, const Table& table);
// The table for these blocks. A damaged file is set aside as .damaged and the .bak is used; one for other
// blocks is converted when it covers them, else set aside as .previous.
std::optional<Table> readTable(const std::filesystem::path& file, const std::vector<Block>& where);

// The Neo Geo BIOS gives the cartridge a 4 KB block of the backup RAM, where the game keeps its ranking. The
// soft DIPs, coinage and book-keeping are outside it. Offset of the block; nothing if the BIOS has not set one up.
inline constexpr std::size_t kNeoGeoBlock = 0x1000;
std::optional<std::size_t> neoGeoBlock(const std::vector<std::uint8_t>& backupRam);
// Puts the clean block in place of the played one. false: not a Neo Geo backup RAM.
bool cleanNeoGeo(std::vector<std::uint8_t>& backupRam, const std::vector<std::uint8_t>& cleanBlock);

// Clears the ranking in an Atomiswave game's SRAM (scores 0, names AAA) and nothing else. false: not a layout
// Zen1 knows, nothing changed.
bool cleanAtomiswave(const std::string& set, std::uint8_t* sram, std::size_t size);

// Clears one game's scores / every game's. The engine must not be running that game.
bool reset(const std::filesystem::path& savesDir, const std::string& set);
bool resetAll(const std::filesystem::path& savesDir);

}  // namespace zen1::scores
