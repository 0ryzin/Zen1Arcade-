// SPDX-License-Identifier: GPL-3.0-or-later
//
// The battery-backed memory of an arcade board at the start of a game: loads
// it, and clears the scores in it (only those) when a reset asked for it or
// when the game starts for the first time.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace zen1::emu {

class Machine;

// Before the first frame. Afterwards the machine holds Saves/HighScores/<set>.nv.
void loadScoreMemory(const std::filesystem::path& savesDir, const std::string& set, Machine& m);

// A Neo Geo game's 4 KB block as the game set it up, with the scores of a ranking Zen1 recognises at 0
// (Metal Slug 1 to 5). true: a ranking was recognised.
bool emptyNeoGeoRanking(std::vector<std::uint8_t>& block);

}  // namespace zen1::emu
